#include <platform.h>
#include <spi.h>
#include <xs1.h>

extern "C" {
    void xnes_emulate(chanend strips, chanend pad0, chanend pad1);
    void xnes_send_video(streaming chanend video, chanend strips);
    void gamepi_audio(void);
}

void gamepi_display(client spi_master_if spi, streaming chanend video);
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
    interface spi_master_if spi[1];
    par {
        on tile[0]: gamepi_display(spi[0], video);
        on tile[0]: gamepi_pad0(pad0);
        on tile[1]: spi_master(spi, 1, p_sclk, p_mosi, null, p_cs, 1, spi_clock);
        on tile[1]: gamepi_pad1(pad1);
        on tile[1]: gamepi_audio();
        on tile[1]: xnes_send_video(video, strips);
        on tile[1]: xnes_emulate(strips, pad0, pad1);
    }
    return 0;
}
