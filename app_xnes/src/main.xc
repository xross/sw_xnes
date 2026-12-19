#include <platform.h>
#include <spi.h>
#include <xs1.h>

extern "C" {
#if XNES_FLASH_LIBRARY
    void xnes_emulate(chanend strips, chanend pad0, chanend pad1, chanend cartridge);
#else
    void xnes_emulate(chanend strips, chanend pad0, chanend pad1);
#endif
    void xnes_send_video(streaming chanend video, chanend strips);
    void gamepi_audio(void);
}

#if XNES_FLASH_LIBRARY
void gamepi_display(client spi_master_if spi, streaming chanend video, chanend cartridge);
#else
void gamepi_display(client spi_master_if spi, streaming chanend video);
#endif
void gamepi_pad0(chanend c);
void gamepi_pad1(chanend c);

on tile[1]: out buffered port:32 p_sclk = PORT_LCD_SCLK;
on tile[1]: out buffered port:32 p_mosi = PORT_LCD_MOSI;
on tile[1]: out port p_cs = PORT_LCD_CS;
on tile[1]: clock spi_clock = XS1_CLKBLK_1;

int main(void)
{
    streaming chan video;
    chan strips, pad0, pad1;
#if XNES_FLASH_LIBRARY
    chan cartridge;
#endif
    interface spi_master_if spi[1];
    par {
#if XNES_FLASH_LIBRARY
        on tile[0]: gamepi_display(spi[0], video, cartridge);
#else
        on tile[0]: gamepi_display(spi[0], video);
#endif
        on tile[0]: gamepi_pad0(pad0);
        on tile[1]: spi_master(spi, 1, p_sclk, p_mosi, null, p_cs, 1, spi_clock);
        on tile[1]: gamepi_pad1(pad1);
        on tile[1]: gamepi_audio();
        on tile[1]: xnes_send_video(video, strips);
#if XNES_FLASH_LIBRARY
        on tile[1]: xnes_emulate(strips, pad0, pad1, cartridge);
#else
        on tile[1]: xnes_emulate(strips, pad0, pad1);
#endif
    }
    return 0;
}
