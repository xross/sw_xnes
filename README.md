# InfoNES on the XK-EVK-XU316-AIV

`app_xnes` runs one iNES cartridge on an XK-EVK-XU316-AIV with a Waveshare
GamePi13 fitted directly to J3. It uses the ST7789 driver from `xross/lib_lcd`
and the GamePi13's buttons and mono PWM audio output.

## Build and run

Use XMOS XTC Tools 15.3.1. From `sw_xnes`, with the XTC environment active:

```sh
git submodule update --init
cmake -G "Unix Makefiles" -S app_xnes -B app_xnes/build \
  "-DXNES_ROM=$PWD/../Super Mario Bros. 3 (USA).nes"
xmake -C app_xnes/build
xrun --list-devices
xrun --adapter-id J3P11T47 app_xnes/bin/app_xnes.xe
```

`XNES_ROM` points to a local `.nes` file. The build embeds the image
in the executable; keep both the ROM and generated executable out of Git.
No runtime storage or host connection is required after
loading. Use the AIV's adapter serial when multiple boards are connected.
Add `--xscope --xscope-io-only` to see startup and frame timing messages.
Configure with `-DXNES_TIMING_REPORTS=ON` for repeated reports during play.
Configure with `-DXNES_LCD_TEST=ON` to show red, green and blue bars briefly
before starting the game.

The port supports iNES mappers 0, 1, 2, 3, 4 and 7, with up to 384 KiB of
combined PRG and CHR data. It targets NTSC timing. The 240×240 display shows
a centre crop of the 256×240 NES image. The emulator can skip a display
frame under load to keep input and audio on time.
Battery-backed saves are held in RAM for the current run.

At 50 MHz SPI, configure with `-DXNES_LCD_RGB444=ON` to target 60 displayed
FPS using packed 12-bit pixels. If reusing an existing `lib_lcd` checkout
alongside `sw_xnes`, update it to the revision pinned in `app_xnes/CMakeLists.txt`.
The default `-DXNES_LCD_RGB444=OFF` uses 16-bit RGB565 at up to 30
displayed FPS. If the panel shows corruption at 50 MHz, configure with
`-DXNES_LCD_SPI_KHZ=25000` for up to 20 displayed FPS, or `10000` for
the original 8.6 FPS setting.

## GamePi13 signals

J3 numbers are physical pin numbers, matching the
[Waveshare pin table](https://www.waveshare.com/wiki/GamePi13#Functional_Pins).
Use the AIV XN file; the stock XK-EVK-XU316 target describes a different board.

| GamePi13 signal | J3 pin | XCORE signal | TQ128 pin | Port |
|---|---:|---|---:|---|
| LCD reset | 13 | X0D16 | 9 | Tile 0, 4D[0] |
| LCD MOSI | 19 | X1D00 | 19 | Tile 1, 1A |
| LCD D/C | 22 | X0D34 | 125 | Tile 0, 1K |
| LCD SCLK | 23 | X1D36 | 12 | Tile 1, 1M |
| LCD CS | 24 | X1D28 | 112 | Tile 1, 4F[0] |
| Audio | 12 | X1D39 | 16 | Tile 1, 1P |
| Up | 29 | X1D38 | 15 | Tile 1, 1O |
| Down | 31 | X0D32 | 123 | Tile 0, 4E[2] |
| Right | 33 | X0D31 | 124 | Tile 0, 4F[3] |
| Select | 35 | X1D35 | 120 | Tile 1, 1L |
| Left | 36 | X1D43 | 102 | Tile 1, 8D[7] |
| Start | 37 | X0D30 | 122 | Tile 0, 4F[2] |
| B | 38 | X1D25 | 108 | Tile 1, 1J |
| A | 40 | X1D24 | 107 | Tile 1, 1I |

The NES uses the D-pad, A, B, Select and Start. The GamePi13's X, Y and
shoulder buttons are unused.
