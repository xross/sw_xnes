#ifndef XNES_CARTRIDGE_LIBRARY_H
#define XNES_CARTRIDGE_LIBRARY_H

// The flash data partition starts with two little-endian words (magic and
// entry count), followed by these entries. Payload offsets are partition-relative.
#define XNES_LIBRARY_MAGIC 0x31534e58u // "XNS1"
#define XNES_LIBRARY_MAX_GAMES 128
#define XNES_TITLE_BYTES 48
#define XNES_ROM_MAX_BYTES (384 * 1024 + 16 + 512)
#define XNES_ROM_CHUNK_BYTES 1024

typedef struct {
    unsigned offset;
    unsigned size;
    char title[XNES_TITLE_BYTES];
} xnes_game_t;

#endif
