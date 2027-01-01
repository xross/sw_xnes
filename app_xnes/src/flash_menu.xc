#if XNES_FLASH_LIBRARY
#include <stdint.h>
#include <platform.h>
#include <timer.h>
#include <quadflash.h>
#include <print.h>
#include "cartridge_library.h"
#include "gamepi13.h"
#include "lcd_spi.h"

extern "C" {
    unsigned xnes_read_catalog(xnes_game_t games[]);
    int xnes_send_rom(chanend cartridge, unsigned offset, unsigned size);
}

on tile[0]: fl_QSPIPorts flash_ports = {
    PORT_SQI_CS, PORT_SQI_SCLK, PORT_SQI_SIO, XS1_CLKBLK_1
};

static xnes_game_t games[XNES_LIBRARY_MAX_GAMES];
static unsigned selection;

static unsigned choose_demo(unsigned count, unsigned now)
{
    static unsigned random_state;
    static unsigned last_demo = XNES_LIBRARY_MAX_GAMES;
    if (!random_state)
        random_state = now | 1u;
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;

    if (count > 1 && last_demo < count) {
        const unsigned index = random_state % (count - 1);
        last_demo = index + (index >= last_demo);
    } else {
        last_demo = random_state % count;
    }
    return last_demo;
}

#define ROW_HEIGHT 16
#define MENU_ROWS (LCD_HEIGHT / ROW_HEIGHT - 2)

// Five columns per glyph, least significant bit at the top.
static const uint8_t glyphs[36][5] = {
    {0x7e,0x11,0x11,0x11,0x7e}, {0x7f,0x49,0x49,0x49,0x36}, // A B
    {0x3e,0x41,0x41,0x41,0x22}, {0x7f,0x41,0x41,0x22,0x1c}, // C D
    {0x7f,0x49,0x49,0x49,0x41}, {0x7f,0x09,0x09,0x09,0x01}, // E F
    {0x3e,0x41,0x49,0x49,0x7a}, {0x7f,0x08,0x08,0x08,0x7f}, // G H
    {0x00,0x41,0x7f,0x41,0x00}, {0x20,0x40,0x41,0x3f,0x01}, // I J
    {0x7f,0x08,0x14,0x22,0x41}, {0x7f,0x40,0x40,0x40,0x40}, // K L
    {0x7f,0x02,0x1c,0x02,0x7f}, {0x7f,0x04,0x08,0x10,0x7f}, // M N
    {0x3e,0x41,0x41,0x41,0x3e}, {0x7f,0x09,0x09,0x09,0x06}, // O P
    {0x3e,0x41,0x51,0x21,0x5e}, {0x7f,0x09,0x19,0x29,0x46}, // Q R
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7f,0x01,0x01}, // S T
    {0x3f,0x40,0x40,0x40,0x3f}, {0x1f,0x20,0x40,0x20,0x1f}, // U V
    {0x7f,0x20,0x18,0x20,0x7f}, {0x63,0x14,0x08,0x14,0x63}, // W X
    {0x03,0x04,0x78,0x04,0x03}, {0x61,0x51,0x49,0x45,0x43}, // Y Z
    {0x3e,0x51,0x49,0x45,0x3e}, {0x00,0x42,0x7f,0x40,0x00}, // 0 1
    {0x62,0x51,0x49,0x49,0x46}, {0x22,0x41,0x49,0x49,0x36}, // 2 3
    {0x18,0x14,0x12,0x7f,0x10}, {0x27,0x45,0x45,0x45,0x39}, // 4 5
    {0x3e,0x49,0x49,0x49,0x32}, {0x01,0x61,0x19,0x05,0x03}, // 6 7
    {0x36,0x49,0x49,0x49,0x36}, {0x26,0x49,0x49,0x49,0x3e}, // 8 9
};

static unsigned glyph_column(char letter, unsigned column)
{
    if (letter >= 'A' && letter <= 'Z')
        return glyphs[letter - 'A'][column];
    if (letter >= '0' && letter <= '9')
        return glyphs[26 + letter - '0'][column];
    if (letter == '-')
        return 8;
    if (letter == '.')
        return column == 2 ? 64 : 0;
    return 0;
}

static void label(client spi_master_if spi, out port p_dc, lcd_spi_t &lcd,
                  unsigned row, const char text[], uint16_t background)
{
    uint8_t pixels[LCD_WIDTH * ROW_HEIGHT * 2];
    for (unsigned p = 0; p < sizeof pixels; p += 2) {
        pixels[p] = background >> 8;
        pixels[p + 1] = background;
    }
    for (unsigned i = 0, x = 6; x + 5 < LCD_WIDTH - 6 && text[i]; ++i, x += 6) {
        for (unsigned column = 0; column < 5; ++column) {
            const unsigned bits = glyph_column(text[i], column);
            for (unsigned y = 0; y < 14; ++y) {
                if (bits & (1u << (y / 2))) {
                    const unsigned p = 2 * ((y + 1) * LCD_WIDTH + x + column);
                    pixels[p] = 0xff;
                    pixels[p + 1] = 0xff;
                }
            }
        }
    }
    lcd_spi_write_rect(spi, p_dc, lcd, 0, row * ROW_HEIGHT, LCD_WIDTH, ROW_HEIGHT, pixels);
}

static void draw_list(client spi_master_if spi, out port p_dc, lcd_spi_t &lcd,
                      unsigned count)
{
    const unsigned first = selection >= MENU_ROWS ? selection - MENU_ROWS + 1 : 0;
    for (unsigned i = 0; i < MENU_ROWS; ++i) {
        const unsigned index = first + i;
        if (index < count)
            label(spi, p_dc, lcd, i + 1, games[index].title,
                  index == selection ? LCD_RGB565(16, 82, 140) : 0);
        else
            label(spi, p_dc, lcd, i + 1, "", 0);
    }
}

void gamepi_flash_menu(client spi_master_if spi, out port p_dc, lcd_spi_t &lcd,
                       chanend cartridge)
{
    const int connected = fl_connect(flash_ports) == 0;
    const unsigned count = connected ? xnes_read_catalog(games) : 0;
    if (selection >= count)
        selection = 0;
    printstr("GamePi13: flash games ");
    printuintln(count);

#if XNES_TILT
    const unsigned play_buttons = NES_PAD_A | NES_PAD_START | NES_PAD_B;
    const char controls[] = "A OR START - PAD   B - TILT";
#else
    const unsigned play_buttons = NES_PAD_A | NES_PAD_START;
    const char controls[] = "UP DOWN - A OR START TO PLAY";
#endif
    label(spi, p_dc, lcd, 0, "XNES GAME LIBRARY", LCD_RGB565(16, 82, 140));
    draw_list(spi, p_dc, lcd, count);
    label(spi, p_dc, lcd, MENU_ROWS + 1, count ? controls : "NO FLASH LIBRARY", 0);

    const uint64_t idle_limit = (uint64_t)XNES_MENU_IDLE_SECONDS * XS1_TIMER_HZ;
    uint64_t idle = 0;
    timer menu_timer;
    unsigned last;
    menu_timer :> last;
    unsigned previous = ~0u;
    while (1) {
        unsigned pad, now;
        cartridge :> pad;
        menu_timer :> now;
        // Sampled every menu poll, so subtraction works across timer wrap.
        idle = pad ? 0 : idle + (unsigned)(now - last);
        last = now;
        const unsigned pressed = pad & ~previous;
        previous = pad;

        const int demo = idle >= idle_limit;
        if (count && (demo || (pressed & play_buttons))) {
            if (demo)
                selection = choose_demo(count, now);
            label(spi, p_dc, lcd, MENU_ROWS + 1, demo ? "LOADING DEMO" : "LOADING", 0);
            if (xnes_send_rom(cartridge, games[selection].offset, games[selection].size)) {
                unsigned loaded;
                cartridge :> loaded;
                if (loaded) {
                    printstr(demo ? "GamePi13: demo " : "GamePi13: playing ");
                    printstrln(games[selection].title);
                    fl_disconnect();
                    unsigned mode = demo ? XNES_GAME_DEMO : 0;
#if XNES_TILT
                    if (!demo && (pressed & play_buttons) == NES_PAD_B)
                        mode = XNES_GAME_TILT;
#endif
                    cartridge <: mode;
                    return;
                }
                label(spi, p_dc, lcd, MENU_ROWS + 1, "INVALID CARTRIDGE", 0);
            } else {
                label(spi, p_dc, lcd, MENU_ROWS + 1, "FLASH READ FAILED", 0);
            }
            idle = 0;
            menu_timer :> last;
            continue;
        }

        cartridge <: 0u;
        if ((pressed & NES_PAD_UP) && selection > 0) {
            --selection;
            draw_list(spi, p_dc, lcd, count);
        } else if ((pressed & NES_PAD_DOWN) && selection + 1 < count) {
            ++selection;
            draw_list(spi, p_dc, lcd, count);
        }
    }
}
#endif
