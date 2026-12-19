#if XNES_FLASH_LIBRARY
#include <stdint.h>
#include <quadflash.h>
#include <xcore/channel.h>
#include "cartridge_library.h"

unsigned xnes_read_catalog(xnes_game_t games[])
{
    const unsigned capacity = fl_getDataPartitionSize();
    unsigned header[2];
    if (capacity < sizeof header || fl_readData(0, sizeof header, (uint8_t *)header) != 0 ||
        header[0] != XNES_LIBRARY_MAGIC || header[1] > XNES_LIBRARY_MAX_GAMES)
        return 0;

    const unsigned count = header[1];
    const unsigned directory_bytes = count * sizeof *games;
    if (!count || directory_bytes > capacity - sizeof header ||
        fl_readData(sizeof header, directory_bytes, (uint8_t *)games) != 0)
        return 0;

    unsigned end = sizeof header + directory_bytes;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned offset = games[i].offset;
        const unsigned size = games[i].size;
        if (offset < end || offset > capacity || size > capacity - offset ||
            size < 16 || size > XNES_ROM_MAX_BYTES || ((offset | size) & 3))
            return 0;
        games[i].title[XNES_TITLE_BYTES - 1] = '\0';
        end = offset + size;
    }
    return count;
}

int xnes_send_rom(chanend_t cartridge, unsigned offset, unsigned size)
{
    uint32_t words[XNES_ROM_CHUNK_BYTES / sizeof(uint32_t)];
    chan_out_word(cartridge, size);
    for (unsigned sent = 0; sent < size;) {
        const unsigned left = size - sent;
        const unsigned bytes = left < sizeof words ? left : sizeof words;
        const int ok = fl_readData(offset + sent, bytes, (uint8_t *)words) == 0;
        chan_out_word(cartridge, ok);
        if (!ok)
            return 0;
        chan_out_buf_word(cartridge, words, bytes / sizeof(uint32_t));
        sent += bytes;
    }
    return 1;
}
#endif
