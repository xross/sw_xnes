# InfoNES on XMOS XCORE

This is a standalone port of [InfoNES](https://github.com/jay-kumogata/InfoNES),
a Nintendo Entertainment System (NES) emulator. It runs on the XMOS XCORE.AI (XU316)
with a [Waveshare GamePi13](https://www.waveshare.com/wiki/GamePi13) for the
screen, controls and mono audio.

The prototype uses the [XK-EVK-XU316-AIV](https://www.crowdsupply.com/xmos/xcore-vision?googsrc=ai-uk).
Add a GY-521 accelerometer for [optional tilt control](#optional-tilt-control).

The board's J3 connector is a Raspberry Pi-style 40-pin GPIO header, so the
GamePi13 plugs straight into it. No Raspberry Pi is needed. The display uses
the ST7789 driver from [xross/lib_lcd](https://github.com/xross/lib_lcd).

![Super Mario Bros. 3 running on a GamePi13 fitted to the XK-EVK-XU316-AIV](doc/img/gamepi13-running.jpg)

## What is XMOS XCORE?

XCORE is a family of embedded processors designed for predictable real-time
I/O. The board's XU316 is an [XCORE.AI](https://www.xmos.com/xcore-ai) chip
with two tiles, each with its own memory and eight hardware threads (logical
cores). That lets the emulator run alongside dedicated tasks for the display,
button input and audio. The firmware runs directly on the chip without an
operating system.

## Task layout

![Tasks and communication links on both tiles. The I²C master and tilt sensor on tile 0 are optional.](doc/img/xcore-task-layout.svg?v=optional-tilt)

The emulator on tile 1 scans the buttons on both tiles. It passes scanline
strips through shared buffers to the sender, which streams pixels to tile 0.
The frame receiver and LCD presenter use two frame buffers so reception and
display transfers can overlap. The PWM task reads the audio queue in tile 1
RAM. In flash-library builds, the LCD presenter also runs the game menu and
sends the selected cartridge from QSPI flash to the emulator.

With tilt enabled, two more tasks run on tile 0. The sensor task reads the
accelerometer through the I²C master at 100 samples per second. The gamepad
task filters the samples and ignores readings older than 50 ms.

## What changed in InfoNES?

The emulator core is included as a Git submodule pinned to
[Ross Owen's InfoNES fork](https://github.com/xross/InfoNES).

- The [`upstreamable` branch](https://github.com/xross/InfoNES/tree/upstreamable)
  contains the portable commits: CPU and graphics memory fixes, improved
  audio timing, an optional scanline output hook, and faster cartridge reads
  and sprite rendering. It also fixes the *Marble Madness* practice-race
  banner by accounting for mid-scanline graphics table changes.
- The [XMOS XCORE.AI commit](https://github.com/xross/InfoNES/commit/1efbd32638c02da21771b4ad62aa4db0d4445a74)
  adapts mapper callbacks for the XCORE toolchain, limits the build to six
  mappers, and enables the sprite row cache for this target.

The board-specific display, controls, audio output and flash menus live here
in `sw_xnes`.

## Build and run

You'll need an XK-EVK-XU316-AIV, a GamePi13,
[XMOS XTC Tools 15.3.1](https://www.xmos.com/software-tools), CMake 3.21 or later,
and Python 3.8 or later (for the flash packer). Supply your own `.nes` cartridge
images; none are included. With the XTC Tools environment active:

```sh
git clone --recurse-submodules https://github.com/xross/sw_xnes.git
cd sw_xnes
xflash --list-devices
```

Set `ADAPTER_ID` to the serial of the adapter connected to the AIV board
(for example, `ADAPTER_ID=YOUR_ADAPTER_SERIAL`). Choose the flash library for
standalone play or the single-cartridge build to try a game over JTAG without
overwriting flash.

### Flash library

Build the menu firmware with no embedded ROM, then pack your local `.nes`
files into a separate image:

```sh
cmake -G "Unix Makefiles" -S app_xnes -B app_xnes/build-flash \
  -DXNES_ROM= -DXNES_LCD_RGB444=ON
xmake -C app_xnes/build-flash
python3 -m venv .venv
.venv/bin/python tools/pack_roms.py /path/to/nes-roms app_xnes/build-flash/games.xneslib
```

The packer reports incompatible files it skips. The 8 MiB flash is split into
a 1 MiB boot partition and a 7 MiB library partition. Program both partitions
with:

```sh
xflash --adapter-id "$ADAPTER_ID" --boot-partition-size 1048576 \
  --factory app_xnes/bin/app_xnes.xe --data app_xnes/build-flash/games.xneslib
```

This replaces the board's current flash contents. Once installed, the library
also works when loading a new menu build over JTAG with `xrun`. Use Up and
Down to choose a title and A or Start to play. In a [tilt build](#optional-tilt-control),
press B instead to steer by tilting the handheld. Hold Start and Select together
for about three-quarters of a second to return to the library. Selecting a
title starts it from reset.

#### Attract mode

After **1 minute** without menu input, the picker starts a random game as a
demo. If nobody presses a button during its first **20 seconds**, the game exits
at the next frame boundary and the menu starts another idle period. Press any
NES button to take over a demo and cancel its timeout. Games selected by hand
have no timeout.

The two delays are set in whole seconds. To lengthen them, reconfigure and
rebuild the flash firmware, then flash it with the same game library image:

```sh
cmake -S app_xnes -B app_xnes/build-flash \
  -DXNES_MENU_IDLE_SECONDS=120 -DXNES_DEMO_IDLE_SECONDS=30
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
combined PRG and CHR data. It targets NTSC timing. The 240×240 display shows a
centre crop of the 256×240 NES image, with eight rows masked at the top and
bottom to match typical CRT framing. Set `-DXNES_LCD_HIDE_OVERSCAN=OFF` to
show all 240 rows. The emulator can skip a display frame under load to keep
input and audio on time.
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

## Optional tilt control

Tilt the handheld to steer in any game that uses the D-pad. Tilt control
is a good fit for games like *Marble Madness*, where you guide a marble
around a course. If you play it, try the **90°** control setting.

| *Marble Madness* · Practice Race | GY-521 on the back of the handheld |
|:---:|:---:|
| ![InfoNES screenshot of the blue marble on the practice course, with the GamePi13 crop and RGB444 colours](doc/img/marble-madness.png) | ![Rear view with the GY-521 mounted between the headers and connected by four jumper wires](doc/img/tilt-sensor.jpg) |

Choose a game from your library. Hold the handheld in your normal playing
position and press **B**. Keep it still while the game loads. The first
controller read with a valid sample sets the neutral position.
Lower an edge to move in that direction. You can tilt diagonally. A physical
D-pad press takes priority, and the D-pad also works without a sensor.

To centre the controls again, hold **Start + Select** to return to the
library and press **B** to relaunch. Use **A** or **Start** to play without
tilt. A single-cartridge JTAG build with tilt enabled centres the controls
when the game starts.

### Connect the sensor

Use a GY-521 with an MPU-6050 or MPU-6500. Mount it firmly, parallel to
the screen, on insulating tape or nylon standoffs. To match the wiring
diagrams, turn the board 180° from the photo so the USB sockets are on
the right.

With power off, choose one of the two wiring options below. Connect AD0
(also marked ADO) to ground on the module for address `0x68`. Leave XDA,
XCL and INT open.

Start with only power and ground connected to the board. Check the sensor
supply against its data sheet and check that SDA and SCL idle at a
3.3 V-compatible level. Switch power off before connecting SDA and SCL.

#### J5: one four-pin connector (default)

Remove the GamePi13. Fit a 2 × 2, 2.54 mm header in the first four holes
of J5, the short connector furthest from USB. Point the long pins out of
the back of the AIV. Check clearance before you refit the GamePi13.

![Rear of the AIV with USB on the right. At the top of J5, connect SDA and VCC in the first row, SCL and GND in the second.](doc/img/tilt-header.svg)

| GY-521 pin | Connection | XCORE signal | TQ128 pin | Port |
|---|---|---|---:|---|
| VCC | J5 pin 1 (square pad, 3.3 V) | — | — | — |
| GND | J5 pin 3 (ground) | — | — | — |
| SCL | J5 pin 4 | X0D11 | 7 | Tile 0, 1D |
| SDA | J5 pin 2 | X0D00 | 6 | Tile 0, 1A |

#### J4 for I²C and ground, J3 for power (as photographed)

Connect VCC to **J3 pin 1 (3.3 V)** on the rear socket. J4 has no supply
pin. With the back facing you and USB on the right, count from the left
along the inner row of J4. Leave J4 pin 36 (X0D39) open.

![Rear view with USB on the right. Connect VCC to J3 pin 1 and GND, SCL and SDA to holes 4, 5 and 6 of the inner row of J4.](doc/img/tilt-j4.svg?v=j3-vcc)

| GY-521 pin | Connection | Inner row from left | XCORE signal | TQ128 pin | Port |
|---|---|---|---|---:|---|
| VCC | J3 pin 1 (3.3 V) | Last hole | — | — | — |
| GND | J4 pin 34 | 4th hole | — | — | — |
| SCL | J4 pin 32 | 5th hole | X0D37 | 96 | Tile 0, 1N |
| SDA | J4 pin 30 | 6th hole | X0D35 | 93 | Tile 0, 1L |

### Build with tilt control

Add `-DXNES_TILT=ON` to the [build command](#build-and-run) to use J5.
This adds `lib_i2c` to the build. For the rear-mounted module and J4
wiring in the photo, use:

```sh
cmake -G "Unix Makefiles" -S app_xnes -B app_xnes/build-tilt \
  -DXNES_ROM= -DXNES_LCD_RGB444=ON -DXNES_TILT=ON -DXNES_TILT_J4=ON \
  -DXNES_TILT_SWAP_XY=ON -DXNES_TILT_ROTATE_180=ON
xmake -C app_xnes/build-tilt
```

The two orientation options are independent of the connector. With the
screen facing you, the default is +X right and +Y up. Swap X and Y if the
Y axis runs horizontally. Set `XNES_TILT_ROTATE_180=ON` to reverse both axes.

If you already have a flash library, test the new controls from RAM:

```sh
xrun --adapter-id "$ADAPTER_ID" app_xnes/bin/app_xnes.xe
```

To install the firmware, follow the packing and `xflash` steps in
[Flash library](#flash-library). Use the same path for the pack in both
commands, for example `app_xnes/build-tilt/games.xneslib`.
