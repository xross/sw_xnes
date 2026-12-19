cmake_minimum_required(VERSION 3.21)
include($ENV{XMOS_CMAKE_PATH}/xcommon.cmake)
project(app_xnes)

set(XMOS_SANDBOX_DIR "${CMAKE_CURRENT_LIST_DIR}/../..")
set(APP_HW_TARGET XK-EVK-XU316-AIV.xn)
set(APP_DEPENDENT_MODULES
    "https://github.com/xross/lib_lcd(e158f7054465774be3b78c2dc52e099752219656)")
set(APP_COMPILER_FLAGS -O3 -g -report
    -DINFONES_SCANLINE_OUTPUT -DINFONES_XCORE -DAPU_EVENT_MAX=1536)
# Only the embedded cartridge needs the large data model. The emulator reads
# the cartridge through bank pointers, so its hot code can use the small model.
set(APP_COMPILER_FLAGS_infones_system.cpp -mcmodel=large)
set(XNES_LCD_SPI_KHZ 50000 CACHE STRING "GamePi13 SPI clock in kHz")
set_property(CACHE XNES_LCD_SPI_KHZ PROPERTY STRINGS 50000 25000 10000)
if(XNES_LCD_SPI_KHZ STREQUAL "50000")
    set(frame_skip 1)
elseif(XNES_LCD_SPI_KHZ STREQUAL "25000")
    set(frame_skip 2)
elseif(XNES_LCD_SPI_KHZ STREQUAL "10000")
    set(frame_skip 6)
else()
    message(FATAL_ERROR "XNES_LCD_SPI_KHZ must be 50000, 25000 or 10000")
endif()
list(APPEND APP_COMPILER_FLAGS -DXNES_LCD_SPI_KHZ=${XNES_LCD_SPI_KHZ}
    -DXNES_LCD_FRAME_SKIP=${frame_skip})
option(XNES_LCD_TEST "Show colour bars briefly at startup" OFF)
if(XNES_LCD_TEST)
    list(APPEND APP_COMPILER_FLAGS -DXNES_LCD_TEST=1)
endif()
set(APP_XSCOPE_SRCS src/config.xscope)
set(APP_INCLUDES src ../InfoNES/src)
set(APP_CXX_SRCS src/infones_system.cpp
    ../InfoNES/src/InfoNES.cpp ../InfoNES/src/K6502.cpp
    ../InfoNES/src/InfoNES_pAPU.cpp ../InfoNES/src/InfoNES_Mapper.cpp)

set(XNES_ROM "" CACHE FILEPATH "Path to an iNES cartridge image")
if(NOT EXISTS "${XNES_ROM}")
    message(FATAL_ERROR "Set -DXNES_ROM=/absolute/path/to/game.nes")
endif()
file(SIZE "${XNES_ROM}" rom_size)
if(rom_size LESS 16 OR rom_size GREATER 393744)
    message(FATAL_ERROR "Expected an iNES image fitting in 384 KiB of cartridge storage")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${XNES_ROM}")
file(READ "${XNES_ROM}" rom_bytes HEX)
string(REGEX REPLACE "(..)" "0x\\1," rom_bytes "${rom_bytes}")
configure_file(src/cartridge.c.in "${CMAKE_CURRENT_BINARY_DIR}/cartridge.c" @ONLY)

XMOS_REGISTER_APP()
target_sources(app_xnes PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/cartridge.c")
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/cartridge.c"
    PROPERTIES COMPILE_OPTIONS "-mcmodel=large")
