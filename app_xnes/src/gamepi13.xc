#include <stdint.h>
#include <platform.h>
#include <print.h>
#include <timer.h>
#include "lcd_spi.h"
#include "gamepi13.h"

#if XNES_FLASH_LIBRARY
void gamepi_flash_menu(client spi_master_if spi, out port p_dc, lcd_spi_t &lcd, chanend cartridge);
#endif

on tile[0]: out port p_dc = PORT_LCD_DC;
on tile[0]: out port p_reset = PORT_LCD_RESET;
on tile[0]: in port p_down = PORT_PAD_DOWN;
on tile[0]: in port p_right_start = PORT_PAD_RIGHT_START;
on tile[1]: in port p_a = PORT_PAD_A;
on tile[1]: in port p_b = PORT_PAD_B;
on tile[1]: in port p_up = PORT_PAD_UP;
on tile[1]: in port p_left = PORT_PAD_LEFT;
on tile[1]: in port p_select = PORT_PAD_SELECT;

static unsigned frames[2][LCD_FRAME_BYTES / 4];

void gamepi_pad0(chanend c
#if XNES_TILT
                 , chanend tilt
#endif
                 )
{
    set_port_pull_up(p_down);
    set_port_pull_up(p_right_start);
#if XNES_TILT
    const int dead_zone = 2300; // About 0.14 g at 16384 counts/g.
    timer sample_timer;
    unsigned sample_deadline = 0;
    int sample_valid = 0, calibrated = 0;
    int x = 0, y = 0, neutral_x = 0, neutral_y = 0;
#endif
    while (1) {
        unsigned request;
        select
        {
        case c :> request:
            unsigned down, right_start;
            p_down :> down;
            p_right_start :> right_start;
            unsigned buttons = ((down & 4) ? 0 : NES_PAD_DOWN) |
                               ((right_start & 8) ? 0 : NES_PAD_RIGHT) |
                               ((right_start & 4) ? 0 : NES_PAD_START);
#if XNES_TILT
            if (request && sample_valid)
            {
                if (!calibrated)
                {
                    neutral_x = x;
                    neutral_y = y;
                    calibrated = 1;
                }
                // With +X right and +Y up, a positive reading means that edge is high.
                const unsigned directions =
                    (x - neutral_x > dead_zone ? NES_PAD_LEFT : 0) |
                    (neutral_x - x > dead_zone ? NES_PAD_RIGHT : 0) |
                    (y - neutral_y > dead_zone ? NES_PAD_DOWN : 0) |
                    (neutral_y - y > dead_zone ? NES_PAD_UP : 0);
                buttons |= directions << XNES_PAD_TILT_SHIFT;
            }
            else
            {
                calibrated = 0;
            }
#endif
            c <: buttons;
            break;
#if XNES_TILT
        case tilt :> unsigned sample:
            int sample_x = (int16_t)(sample >> 16);
            int sample_y = (int16_t)sample;
#if XNES_TILT_SWAP_XY
            const int sensor_x = sample_x;
            sample_x = sample_y;
            sample_y = sensor_x;
#endif
#if XNES_TILT_ROTATE_180
            sample_x = -sample_x;
            sample_y = -sample_y;
#endif
            x = sample_valid ? (3 * x + sample_x) / 4 : sample_x;
            y = sample_valid ? (3 * y + sample_y) / 4 : sample_y;
            sample_valid = 1;
            sample_timer :> sample_deadline;
            sample_deadline += XS1_TIMER_HZ / 20;
            break;
        case sample_valid => sample_timer when timerafter(sample_deadline) :> void:
            sample_valid = calibrated = 0;
            break;
#endif
        }
    }
}

void gamepi_pad1(chanend c)
{
    set_port_pull_up(p_a);
    set_port_pull_up(p_b);
    set_port_pull_up(p_up);
    set_port_pull_up(p_left);
    set_port_pull_up(p_select);
    while (1) {
        unsigned request, a, b, up, left, select_button;
        c :> request;
        p_a :> a;
        p_b :> b;
        p_up :> up;
        p_left :> left;
        p_select :> select_button;
        c <: ((a ? 0 : NES_PAD_A) | (b ? 0 : NES_PAD_B) |
              (up ? 0 : NES_PAD_UP) | ((left & 0x80) ? 0 : NES_PAD_LEFT) |
              (select_button ? 0 : NES_PAD_SELECT));
    }
}

static void receive_frames(streaming chanend video, chanend ready)
{
    unsigned slot, initialized;
    ready :> initialized;
    video <: initialized;
    slot = 0;
    while (1) {
#if XNES_FLASH_LIBRARY
        unsigned marker;
        video :> marker;
        if (marker == XNES_VIDEO_MENU) {
            ready <: XNES_VIDEO_MENU;
            continue;
        }
#endif
        unsafe {
#if XNES_LCD_RGB444
            uint8_t * unsafe frame = (uint8_t * unsafe)frames[slot];
            for (unsigned i = 0; i < LCD_FRAME_BYTES; i += 3) {
                unsigned packed;
                video :> packed;
                // Each input halfword holds RG in its low byte and B in
                // bits 11:8. Ignore the PPU tag in bit 13.
                frame[i] = packed;
                frame[i + 1] = ((packed >> 4) & 0xf0) | ((packed >> 20) & 0x0f);
                frame[i + 2] = ((packed >> 12) & 0xf0) | ((packed >> 24) & 0x0f);
            }
#else
            unsigned * unsafe frame = frames[slot];
            for (unsigned i = 0; i < LCD_HEIGHT * LCD_ROW_WORDS; ++i) {
                unsigned packed;
                video :> packed;
                frame[i] = packed & ~(LCD_PIXEL_TAG | (LCD_PIXEL_TAG << 16));
            }
#endif
        }
        // The presenter accepts a new slot only after it releases the old one.
        ready <: slot;
        slot ^= 1;
    }
}

static void present_frames(client spi_master_if spi, chanend ready
#if XNES_FLASH_LIBRARY
                           , chanend cartridge
#endif
                           )
{
    static const lcd_spi_config_t config = LCD_SPI_CONFIG_ST7789_240X240(0, XNES_LCD_SPI_KHZ, 1, 0);
    lcd_spi_t lcd;

    // J3 pin 13 is bit 0. The other three bits are unbonded on the AIV's TQ128.
    p_reset <: 1;
    delay_milliseconds(50);
    p_reset <: 0;
    delay_milliseconds(50);
    p_reset <: 1;
    lcd_spi_init(spi, p_dc, lcd, config, LCD_ROTATION_0);
#if XNES_LCD_TEST
    lcd_spi_fill_rect(spi, p_dc, lcd, 0, 0, 80, LCD_HEIGHT, LCD_RGB565(255, 0, 0));
    lcd_spi_fill_rect(spi, p_dc, lcd, 80, 0, 80, LCD_HEIGHT, LCD_RGB565(0, 255, 0));
    lcd_spi_fill_rect(spi, p_dc, lcd, 160, 0, 80, LCD_HEIGHT, LCD_RGB565(0, 0, 255));
    delay_seconds(3);
#endif
    ready <: 1u;

    unsigned displayed = 0;
    unsigned first_start = 0, transfer_ticks = 0;
    timer frame_timer;
    while (1) {
        unsigned slot, start = 0;
        ready :> slot;
#if XNES_FLASH_LIBRARY
        if (slot == XNES_VIDEO_MENU) {
            gamepi_flash_menu(spi, p_dc, lcd, cartridge);
            displayed = transfer_ticks = 0;
            continue;
        }
#endif
        if (displayed < 60)
            frame_timer :> start;
        if (displayed == 0)
            first_start = start;
        unsafe {
            const uint8_t * unsafe pixels = (const uint8_t * unsafe)frames[slot];
#if XNES_LCD_RGB444
            lcd_spi_write_rect_rgb444(spi, p_dc, lcd, 0, 0, LCD_WIDTH, LCD_HEIGHT,
                                      (const uint8_t *)pixels);
#else
            lcd_spi_write_rect(spi, p_dc, lcd, 0, 0, LCD_WIDTH, LCD_HEIGHT,
                               (const uint8_t *)pixels);
#endif
        }
        if (displayed < 60) {
            unsigned end;
            frame_timer :> end;
            transfer_ticks += end - start;
            if (++displayed == 60) {
                printstr("GamePi13: 60 frames sent in ");
                printuint((end - first_start) / (XS1_TIMER_MHZ * 1000));
                printstr(" ms; average LCD transfer ");
                printuint(transfer_ticks / (60 * XS1_TIMER_MHZ));
                printstrln(" us");
#if XNES_TIMING_REPORTS
                displayed = transfer_ticks = 0;
#endif
            }
        }
    }
}

void gamepi_display(client spi_master_if spi, streaming chanend video
#if XNES_FLASH_LIBRARY
                    , chanend cartridge
#endif
                    )
{
    chan ready;
    par {
        receive_frames(video, ready);
#if XNES_FLASH_LIBRARY
        present_frames(spi, ready, cartridge);
#else
        present_frames(spi, ready);
#endif
    }
}
