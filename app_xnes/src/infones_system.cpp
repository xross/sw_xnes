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

constexpr unsigned strip_rows = 2;
static_assert(LCD_HEIGHT % strip_rows == 0, "Whole video strips must fit the panel");
static uint32_t video_strips[2][strip_rows * LCD_ROW_WORDS];
static unsigned strip_slot;
static chanend_t strip_channel;
static chanend_t pad_channels[2];
static hwtimer_t frame_timer;
static uint32_t next_vblank;
static uint32_t started;
static unsigned vblanks;
static unsigned max_render_ticks;
static unsigned max_skipped_ticks;
static uint32_t previous_vblank;
static bool rendered_frame;

// Encode the palette for the display path. Bit 13 stays clear for the PPU's
// transparency tag, which the display receiver strips.
static_assert(LCD_PIXEL_TAG == NES_BG_TRANSPARENT, "Pixel tag must match the renderer");
#if XNES_LCD_RGB444
#define LCD_COLOUR(r, g, b) (((r) & 0xf0) | ((g) >> 4) | (((b) & 0xf0) << 4))
#else
#define LCD_COLOUR(r, g, b) (((r) & 0xf8) | ((g) >> 5) | (((g) & 0x18) << 11) | (((b) & 0xf8) << 5))
#endif
WORD NesPalette[64] = {
    LCD_COLOUR(112,112,112), LCD_COLOUR(32,24,136), LCD_COLOUR(0,0,168), LCD_COLOUR(64,0,152),
    LCD_COLOUR(136,0,112), LCD_COLOUR(168,0,16), LCD_COLOUR(160,0,0), LCD_COLOUR(120,8,0),
    LCD_COLOUR(64,40,0), LCD_COLOUR(0,64,0), LCD_COLOUR(0,80,0), LCD_COLOUR(0,56,16),
    LCD_COLOUR(24,56,88), 0, 0, 0,
    LCD_COLOUR(184,184,184), LCD_COLOUR(0,112,232), LCD_COLOUR(32,56,232), LCD_COLOUR(128,0,240),
    LCD_COLOUR(184,0,184), LCD_COLOUR(224,0,88), LCD_COLOUR(216,40,0), LCD_COLOUR(200,72,8),
    LCD_COLOUR(136,112,0), LCD_COLOUR(0,144,0), LCD_COLOUR(0,168,0), LCD_COLOUR(0,144,56),
    LCD_COLOUR(0,128,136), 0, 0, 0,
    LCD_COLOUR(248,248,248), LCD_COLOUR(56,184,248), LCD_COLOUR(88,144,248), LCD_COLOUR(64,136,248),
    LCD_COLOUR(240,120,248), LCD_COLOUR(248,112,176), LCD_COLOUR(248,112,96), LCD_COLOUR(248,152,56),
    LCD_COLOUR(240,184,56), LCD_COLOUR(128,208,16), LCD_COLOUR(72,216,72), LCD_COLOUR(88,248,152),
    LCD_COLOUR(0,232,216), 0, 0, 0,
    LCD_COLOUR(248,248,248), LCD_COLOUR(168,224,248), LCD_COLOUR(192,208,248), LCD_COLOUR(208,200,248),
    LCD_COLOUR(248,192,248), LCD_COLOUR(248,192,216), LCD_COLOUR(248,184,176), LCD_COLOUR(248,216,168),
    LCD_COLOUR(248,224,160), LCD_COLOUR(224,248,160), LCD_COLOUR(168,240,184), LCD_COLOUR(176,248,200),
    LCD_COLOUR(152,248,240), 0, 0, 0,
};
#undef LCD_COLOUR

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
void InfoNES_LoadFrame() { rendered_frame = true; }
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

void InfoNES_OutputScanline(unsigned y, const WORD *pixels)
{
    // Centre crop 256 to 240 while retaining every row and avoiding scaling.
    pixels = static_cast<const WORD *>(
        __builtin_assume_aligned(pixels + (NES_DISP_WIDTH - LCD_WIDTH) / 2, 4));
    const unsigned row = y % strip_rows;
    memcpy(video_strips[strip_slot] + row * LCD_ROW_WORDS, pixels, LCD_WIDTH * sizeof *pixels);
    if (row == strip_rows - 1) {
        // The sender accepts this slot only after it has finished reading
        // the other one. Keep memory accesses on their side of the handoff.
        asm volatile("" ::: "memory");
        chan_out_word(strip_channel, strip_slot);
        asm volatile("" ::: "memory");
        strip_slot ^= 1;
    }
}

extern "C" void xnes_send_video(chanend_t video, chanend_t strips)
{
    chan_out_word(strips, s_chan_in_word(video));
    while (true) {
        const unsigned slot = chan_in_word(strips);
        asm volatile("" ::: "memory");
        s_chan_out_buf_word(video, video_strips[slot], strip_rows * LCD_ROW_WORDS);
        asm volatile("" ::: "memory");
    }
}

void InfoNES_SoundOutput(int count, BYTE *pulse1, BYTE *pulse2, BYTE *triangle,
                         BYTE *noise, BYTE *dpcm)
{
    if (vblanks < 180) {
        const unsigned work = hwtimer_get_time(frame_timer) - previous_vblank;
        // FrameCnt has already advanced. A no-skip render can only leave
        // FrameCnt at zero, so remember whether the frame was produced.
        unsigned &maximum = rendered_frame ? max_render_ticks : max_skipped_ticks;
        if (work > maximum)
            maximum = work;
    }
    // Publish at VBlank deadlines so a skipped video frame cannot feed
    // the audio queue early. A late frame proceeds without a delay.
    next_vblank += PLATFORM_REFERENCE_HZ / 60;
    previous_vblank = hwtimer_wait_until(frame_timer, next_vblank);
    // At full display rate, let a short render overrun recover on the next
    // frame. The audio queue has two frames of pre-roll. If the delay
    // grows, skip video so the CPU, input and audio can catch up.
    const int32_t late_ticks = static_cast<int32_t>(previous_vblank - next_vblank);
    const int32_t late_limit = (FrameSkip ? 1 : 4) * (PLATFORM_REFERENCE_HZ / 1000);
    if (FrameCnt == 0 && late_ticks > late_limit)
        FrameCnt = FrameSkip ? FrameSkip : 1;
    rendered_frame = false;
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
#if XNES_TIMING_REPORTS
        vblanks = max_render_ticks = max_skipped_ticks = 0;
        started = hwtimer_get_time(frame_timer);
#endif
    }
}

extern "C" void xnes_emulate(chanend_t strips, chanend_t pad0, chanend_t pad1)
{
    strip_channel = strips;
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
    (void)chan_in_word(strip_channel);
    frame_timer = hwtimer_alloc();
    next_vblank = started = previous_vblank = hwtimer_get_time(frame_timer);
    InfoNES_Cycle();
    hwtimer_free(frame_timer);
    InfoNES_Fin();
}
