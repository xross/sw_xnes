#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <platform.h>
#include <print.h>
#include <xcore/channel.h>
#include <xcore/channel_streaming.h>
#include <xcore/hwtimer.h>
#include "gamepi13.h"
#include "InfoNES.h"
#include "InfoNES_System.h"

extern "C" {
    extern BYTE xnes_rom[];
    extern const unsigned xnes_rom_size;
    void gamepi_queue_audio(unsigned count, const BYTE *pulse1, const BYTE *pulse2,
                            const BYTE *triangle, const BYTE *noise, const BYTE *dpcm);
}

static_assert(sizeof(NesHeader) == 16, "iNES header size");
static_assert(sizeof(DWORD) == 4, "InfoNES DWORD must be 32 bits");

static chanend_t video_channel;
static chanend_t pad_channels[2];
static hwtimer_t frame_timer;
static uint32_t next_vblank;
static uint32_t started;
static unsigned vblanks;
static unsigned max_render_ticks;
static unsigned max_skipped_ticks;
static uint32_t previous_vblank;

// Use native LCD byte order in the palette; leave one green bit clear for
// the PPU's transparency tag, which tile 0 strips after each transfer.
static_assert(LCD_PIXEL_TAG == NES_BG_TRANSPARENT, "Pixel tag must match the renderer");
#define RGB555(r, g, b) (((r) & 0xf8) | ((g) >> 5) | (((g) & 0x18) << 11) | (((b) & 0xf8) << 5))
WORD NesPalette[64] = {
    RGB555(112,112,112), RGB555(32,24,136), RGB555(0,0,168), RGB555(64,0,152),
    RGB555(136,0,112), RGB555(168,0,16), RGB555(160,0,0), RGB555(120,8,0),
    RGB555(64,40,0), RGB555(0,64,0), RGB555(0,80,0), RGB555(0,56,16),
    RGB555(24,56,88), 0, 0, 0,
    RGB555(184,184,184), RGB555(0,112,232), RGB555(32,56,232), RGB555(128,0,240),
    RGB555(184,0,184), RGB555(224,0,88), RGB555(216,40,0), RGB555(200,72,8),
    RGB555(136,112,0), RGB555(0,144,0), RGB555(0,168,0), RGB555(0,144,56),
    RGB555(0,128,136), 0, 0, 0,
    RGB555(248,248,248), RGB555(56,184,248), RGB555(88,144,248), RGB555(64,136,248),
    RGB555(240,120,248), RGB555(248,112,176), RGB555(248,112,96), RGB555(248,152,56),
    RGB555(240,184,56), RGB555(128,208,16), RGB555(72,216,72), RGB555(88,248,152),
    RGB555(0,232,216), 0, 0, 0,
    RGB555(248,248,248), RGB555(168,224,248), RGB555(192,208,248), RGB555(208,200,248),
    RGB555(248,192,248), RGB555(248,192,216), RGB555(248,184,176), RGB555(248,216,168),
    RGB555(248,224,160), RGB555(224,248,160), RGB555(168,240,184), RGB555(176,248,200),
    RGB555(152,248,240), 0, 0, 0,
};
#undef RGB555

int InfoNES_ReadRom(const char *)
{
    if (xnes_rom_size < sizeof NesHeader || memcmp(xnes_rom, "NES\x1a", 4) != 0)
        return -1;

    memcpy(&NesHeader, xnes_rom, sizeof NesHeader);
    if ((NesHeader.byInfo2 & 0x0c) == 8 || NesHeader.byRomSize == 0)
        return -1;

    const unsigned trainer = (NesHeader.byInfo1 & 4) ? 512 : 0;
    const unsigned prg = NesHeader.byRomSize * 16384u;
    const unsigned chr = NesHeader.byVRomSize * 8192u;
    if (sizeof NesHeader + trainer + prg + chr > xnes_rom_size)
        return -1;
    const unsigned mapper = (NesHeader.byInfo2 & 0xf0) | (NesHeader.byInfo1 >> 4);
    if ((mapper == 3 && chr == 0) || (mapper == 7 && prg % 32768u != 0))
        return -1;

    memset(SRAM, 0, SRAM_SIZE);
    if (trainer)
        memcpy(SRAM + 0x1000, xnes_rom + sizeof NesHeader, trainer);
    ROM = xnes_rom + sizeof NesHeader + trainer;
    VROM = chr ? ROM + prg : nullptr;
    return 0;
}

void InfoNES_ReleaseRom() { ROM = VROM = nullptr; }
int InfoNES_Menu() { return -1; }
void InfoNES_LoadFrame() {}
void InfoNES_Wait() {}
void InfoNES_SoundInit() {}
void InfoNES_SoundClose() {}
int InfoNES_SoundOpen(int, int) { return 1; }

void *InfoNES_MemoryCopy(void *dest, const void *src, int count)
{
    return memcpy(dest, src, count);
}

void *InfoNES_MemorySet(void *dest, int value, int count)
{
    return memset(dest, value, count);
}

void InfoNES_DebugPrint(char *message) { printstrln(message); }

void InfoNES_MessageBox(char *message, ...)
{
    va_list args;
    va_start(args, message);
    // The core reports a decimal mapper ID or a hexadecimal opcode.
    const char *format = strchr(message, '%');
    if (format != nullptr) {
        for (const char *p = message; p != format; ++p)
            printchar(*p);
        const unsigned number = va_arg(args, int);
        if (format[1] == 'd') {
            printuint(number);
            printstr(format + 2);
        } else {
            printhex(number);
            printstr(format + 4);
        }
    } else {
        printstr(message);
    }
    va_end(args);
}

void InfoNES_OutputScanline(unsigned, const WORD *pixels)
{
    // Centre crop 256 to 240 while retaining every row and avoiding scaling.
    pixels = static_cast<const WORD *>(
        __builtin_assume_aligned(pixels + (NES_DISP_WIDTH - LCD_WIDTH) / 2, 4));
    for (unsigned x = 0; x < LCD_WIDTH; x += 2) {
        unsigned packed;
        memcpy(&packed, pixels + x, sizeof packed);
        s_chan_out_word(video_channel, packed);
    }
}

void InfoNES_SoundOutput(int count, BYTE *pulse1, BYTE *pulse2, BYTE *triangle,
                         BYTE *noise, BYTE *dpcm)
{
    if (vblanks < 180) {
        const unsigned work = hwtimer_get_time(frame_timer) - previous_vblank;
        // InfoNES advances FrameCnt before calling the audio hook.
        unsigned &maximum = FrameCnt == 1 ? max_render_ticks : max_skipped_ticks;
        if (work > maximum)
            maximum = work;
    }
    // Publish at VBlank deadlines so a skipped video frame cannot feed
    // the audio queue early. A late frame proceeds without a delay.
    next_vblank += PLATFORM_REFERENCE_HZ / 60;
    previous_vblank = hwtimer_wait_until(frame_timer, next_vblank);
    // If we are still behind after a non-rendered frame, skip the next
    // render as well. CPU, input and audio still advance on that frame.
    const int32_t late_ticks = static_cast<int32_t>(previous_vblank - next_vblank);
    if (FrameCnt == 0 && late_ticks > static_cast<int32_t>(PLATFORM_REFERENCE_HZ / 1000))
        FrameCnt = FrameSkip;
    gamepi_queue_audio(count, pulse1, pulse2, triangle, noise, dpcm);
}

void InfoNES_PadState(DWORD *pad1, DWORD *pad2, DWORD *system)
{
    chan_out_word(pad_channels[0], 0);
    const unsigned low = chan_in_word(pad_channels[0]);
    chan_out_word(pad_channels[1], 0);
    *pad1 = low | chan_in_word(pad_channels[1]);
    *pad2 = *system = 0;
    if (++vblanks == 180) {
        printstr("InfoNES: 180 emulated frames in ");
        printuint((hwtimer_get_time(frame_timer) - started) / (PLATFORM_REFERENCE_HZ / 1000));
        printstr(" ms; max render/skip work ");
        printuint(max_render_ticks / (PLATFORM_REFERENCE_HZ / 1000));
        printstr("/");
        printuint(max_skipped_ticks / (PLATFORM_REFERENCE_HZ / 1000));
        printstrln(" ms");
    }
}

extern "C" void xnes_emulate(chanend_t video, chanend_t pad0, chanend_t pad1)
{
    video_channel = video;
    pad_channels[0] = pad0;
    pad_channels[1] = pad1;
    InfoNES_Init();
    if (InfoNES_Load(nullptr) != 0) {
        printstrln("InfoNES: cannot load cartridge");
        return;
    }

    printstr("InfoNES: mapper ");
    printuintln(MapperNo);
    FrameSkip = XNES_LCD_FRAME_SKIP;
    (void)s_chan_in_word(video_channel);
    frame_timer = hwtimer_alloc();
    next_vblank = started = previous_vblank = hwtimer_get_time(frame_timer);
    InfoNES_Cycle();
    hwtimer_free(frame_timer);
    InfoNES_Fin();
}
