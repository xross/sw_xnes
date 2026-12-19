#ifndef XNES_GAMEPI13_H
#define XNES_GAMEPI13_H

#define LCD_WIDTH 240
#define LCD_HEIGHT 240
#define LCD_ROW_WORDS (LCD_WIDTH / 2)
#define LCD_PIXEL_TAG 0x2000u

#define NES_PAD_A       0x01
#define NES_PAD_B       0x02
#define NES_PAD_SELECT  0x04
#define NES_PAD_START   0x08
#define NES_PAD_UP      0x10
#define NES_PAD_DOWN    0x20
#define NES_PAD_LEFT    0x40
#define NES_PAD_RIGHT   0x80

#endif
