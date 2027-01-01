#ifndef XNES_GAMEPI13_H
#define XNES_GAMEPI13_H

#define LCD_WIDTH 240
#define LCD_HEIGHT 240
#define LCD_ROW_WORDS (LCD_WIDTH / 2)
#define LCD_PIXEL_TAG 0x2000u
#if XNES_LCD_RGB444
#define LCD_FRAME_BYTES (LCD_WIDTH * LCD_HEIGHT * 3 / 2)
#else
#define LCD_FRAME_BYTES (LCD_WIDTH * LCD_HEIGHT * 2)
#endif

#define NES_PAD_A       0x01
#define NES_PAD_B       0x02
#define NES_PAD_SELECT  0x04
#define NES_PAD_START   0x08
#define NES_PAD_UP      0x10
#define NES_PAD_DOWN    0x20
#define NES_PAD_LEFT    0x40
#define NES_PAD_RIGHT   0x80

#define NES_PAD_DIRECTIONS (NES_PAD_UP | NES_PAD_DOWN | NES_PAD_LEFT | NES_PAD_RIGHT)
#define XNES_PAD_TILT_SHIFT 8
#define XNES_GAME_DEMO 1u
#define XNES_GAME_TILT 2u

// The flash build sends one marker before each frame or menu transition.
#define XNES_VIDEO_FRAME 0u
#define XNES_VIDEO_MENU  2u

#endif
