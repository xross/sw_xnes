# InfoNES on the XK-EVK-XU316-AIV

`app_xnes` runs iNES cartridges on an XK-EVK-XU316-AIV with a Waveshare
GamePi13 fitted directly to J3. It uses the ST7789 driver from `xross/lib_lcd`
and the GamePi13's buttons and mono PWM audio output.

![Super Mario Bros. 3 running on a GamePi13 fitted to the XK-EVK-XU316-AIV](doc/img/gamepi13-running.jpg)

## Build and run

Use XMOS XTC Tools 15.3.1. From `sw_xnes`, with the XTC environment active:

### Flash library

Build the menu firmware with no embedded ROM, then pack your local `.nes`
files into a separate image:

```sh
git submodule update --init
cmake -G "Unix Makefiles" -S app_xnes -B app_xnes/build-flash \
  -DXNES_ROM= -DXNES_LCD_RGB444=ON
xmake -C app_xnes/build-flash
python3 -m venv .venv
.venv/bin/python tools/pack_roms.py /path/to/nes-roms app_xnes/build-flash/games.xneslib
```

The packer reports incompatible files it skips. The 8 MiB flash is split into
a 1 MiB boot partition and a 7 MiB library partition. Run `xflash --list-devices`
and set `ADAPTER_ID` to the AIV's adapter serial before programming:

```sh
xflash --adapter-id "$ADAPTER_ID" --boot-partition-size 1048576 \
  --factory app_xnes/bin/app_xnes.xe --data app_xnes/build-flash/games.xneslib
```

This replaces the board's current flash contents. Once installed, the library
also works when loading a new menu build over JTAG with `xrun`. Use Up and
Down to choose a title and A or Start to play. Hold Start and Select together
for about three-quarters of a second to return to the library. Selecting a
title starts it from reset.

#### Attract mode

After **10 seconds** without menu input, the picker starts a random game as a
demo. If nobody presses a button during its first **5 seconds**, the game exits
at the next frame boundary and the menu starts another idle period. Press any
NES button to take over a demo and cancel its timeout. Games selected by hand
have no timeout.

The two delays are set in whole seconds. To lengthen them, reconfigure and
rebuild the flash firmware, then flash it with the same game library image:

```sh
cmake -S app_xnes -B app_xnes/build-flash \
  -DXNES_MENU_IDLE_SECONDS=60 -DXNES_DEMO_IDLE_SECONDS=30
xmake -C app_xnes/build-flash
```

### Single cartridge over JTAG

The embedded build still works without programming flash. Pass a local
`.nes` file to `XNES_ROM`:

```sh
cmake -G "Unix Makefiles" -S app_xnes -B app_xnes/build \
  -DXNES_ROM=/path/to/game.nes -DXNES_LCD_RGB444=ON
xmake -C app_xnes/build
xrun --adapter-id "$ADAPTER_ID" app_xnes/bin/app_xnes.xe
```

Both configurations write the executable to `app_xnes/bin/app_xnes.xe`.
Keep local ROMs, library images, and any firmware or flash images that
contain them out of Git. Add `--xscope --xscope-io-only` to `xrun` for startup
and frame timing messages. Configure with `-DXNES_TIMING_REPORTS=ON` for
repeated reports during play or `-DXNES_LCD_TEST=ON` for startup colour bars.

The port supports iNES mappers 0, 1, 2, 3, 4 and 7, with up to 384 KiB of
combined PRG and CHR data. It targets NTSC timing. The 240×240 display shows
a centre crop of the 256×240 NES image. The emulator can skip a display
frame under load to keep input and audio on time.
Battery-backed saves are held in RAM until you leave the game; they are not
written to flash.

At 50 MHz SPI, configure with `-DXNES_LCD_RGB444=ON` to target 60 displayed
FPS using packed 12-bit pixels. If reusing an existing `lib_lcd` checkout
alongside `sw_xnes`, update it to the revision pinned in `app_xnes/CMakeLists.txt`.
The default `-DXNES_LCD_RGB444=OFF` uses 16-bit RGB565 at up to 30
displayed FPS. If the panel shows corruption at 50 MHz, configure with
`-DXNES_LCD_SPI_KHZ=25000` for up to 20 displayed FPS, or `10000` for
the original 8.6 FPS setting.

## Hardware

| Front | Back |
| --- | --- |
| ![Front of the GamePi13 and XK-EVK-XU316-AIV side by side](doc/img/hardware-front.jpg) | ![Back of both boards showing the GamePi13 speaker and mating header](doc/img/hardware-back.jpg) |

### GamePi13 signals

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
