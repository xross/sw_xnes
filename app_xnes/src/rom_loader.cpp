#include <stdint.h>
#include <string.h>
#include "InfoNES.h"
#include "InfoNES_System.h"

#if XNES_FLASH_LIBRARY
#include <xcore/channel.h>
#include "cartridge_library.h"

static uint32_t rom_words[XNES_ROM_MAX_BYTES / sizeof(uint32_t)];
static unsigned rom_size;
static BYTE *const rom_image = reinterpret_cast<BYTE *>(rom_words);

bool xnes_receive_rom(chanend_t cartridge, unsigned size)
{
    rom_size = 0;
    // The sender validates size before accepting the selection.
    if (size > sizeof rom_words || size % sizeof(uint32_t) != 0)
        return false;
    for (unsigned offset = 0; offset < size;) {
        if (!chan_in_word(cartridge))
            return false;
        const unsigned left = size - offset;
        const unsigned bytes = left < XNES_ROM_CHUNK_BYTES ? left : XNES_ROM_CHUNK_BYTES;
        chan_in_buf_word(cartridge, rom_words + offset / sizeof(uint32_t), bytes / sizeof(uint32_t));
        offset += bytes;
    }
    rom_size = size;
    return true;
}
#else
extern "C" {
    extern BYTE xnes_rom[];
    extern const unsigned xnes_rom_size;
}

#define rom_image xnes_rom
#define rom_size xnes_rom_size
#endif

static_assert(sizeof(NesHeader) == 16, "iNES header size");

int InfoNES_ReadRom(const char *)
{
    if (rom_size < sizeof NesHeader || memcmp(rom_image, "NES\x1a", 4) != 0)
        return -1;

    memcpy(&NesHeader, rom_image, sizeof NesHeader);
    if ((NesHeader.byInfo2 & 0x0c) == 8 || NesHeader.byRomSize == 0)
        return -1;

    const unsigned trainer = (NesHeader.byInfo1 & 4) ? 512 : 0;
    const unsigned prg = NesHeader.byRomSize * 16384u;
    const unsigned chr = NesHeader.byVRomSize * 8192u;
    if (sizeof NesHeader + trainer + prg + chr > rom_size)
        return -1;
    unsigned mapper = NesHeader.byInfo1 >> 4;
    if (!(NesHeader.byReserve[4] | NesHeader.byReserve[5] |
          NesHeader.byReserve[6] | NesHeader.byReserve[7]))
        mapper |= NesHeader.byInfo2 & 0xf0;
    if ((mapper == 3 && chr == 0) || (mapper == 7 && prg % 32768u != 0))
        return -1;

    memset(SRAM, 0, SRAM_SIZE);
    if (trainer)
        memcpy(SRAM + 0x1000, rom_image + sizeof NesHeader, trainer);
    ROM = rom_image + sizeof NesHeader + trainer;
    VROM = chr ? ROM + prg : nullptr;
    return 0;
}

void InfoNES_ReleaseRom() { ROM = VROM = nullptr; }
