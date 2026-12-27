# frank-snes — Super Nintendo emulator for RP2350 boards (Snes9x, as murmsnes has it)
# SPDX-License-Identifier: GPL-3.0-or-later
#
# ./build.sh BOARD   (BOARD: M2 M1 Z0 OP PB NA NB FZ FN OL AF; FRANK_SDK may point at another frank-sdk)
# NA and NB (FRANK Next) are two chips; frank-snes runs on the master alone for now.
cmake_minimum_required(VERSION 3.19)

set(FRANK_BOARD "M2" CACHE STRING "Board: M2 M1 Z0 OP PB NA NB FZ FN OL AF")
# Z0: both its USB ports are hosts, the console on the UART (GPIO 0/1)
if(FRANK_BOARD STREQUAL "Z0")
    if(NOT DEFINED FRANK_USB_HOST)
        set(FRANK_USB_HOST both CACHE STRING "USB host: native, pio, both or none")
    endif()
    if(NOT DEFINED FRANK_CONSOLE)
        set(FRANK_CONSOLE uart CACHE STRING "Console: usb, uart or none")
    endif()
endif()
if(NOT FRANK_SDK)
    set(FRANK_SDK ${CMAKE_CURRENT_LIST_DIR}/frank-sdk)
endif()
include(${FRANK_SDK}/cmake/board.cmake)
include(${FRANK_SDK_DIR}/pico_sdk_import.cmake)

project(frank_snes C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

# every board starts at 252 / 66 / 66 MHz, the safe clocks; the settings move it on (504
# by default) and a start that fails drops back here (src/app/speed.c); 378 with the PIO
# HDMI back-end (its 640x480 line takes 27 us of 31.8 at 252). A two-chip board runs at
# 504 from the start: the slave's link is timed against the master's clock.
if(FRANK_HDMI_BACKEND)
    set(SNES_VIDEO_BACKEND ${FRANK_HDMI_BACKEND})
else()
    set(SNES_VIDEO_BACKEND ${FRANK_BOARD_VIDEO_BACKEND})
endif()
if(FRANK_VIDEO_OUT STREQUAL "composite" OR FRANK_BOARD_ROLE STREQUAL "master")
    # composite is 504 MHz only (frank-sdk docs/gotchas/composite-504-only.md); so is the link
    add_compile_definitions(FRANK_CPU_MHZ=504 FRANK_VREG=VREG_VOLTAGE_1_65 SNES_CPU_SAFE=CPU_504 SNES_CPU_FIXED=1)
elseif(SNES_VIDEO_BACKEND STREQUAL "pio" AND NOT FRANK_VIDEO_OUT STREQUAL "vga")
    add_compile_definitions(FRANK_CPU_MHZ=378 FRANK_VREG=VREG_VOLTAGE_1_50 SNES_CPU_SAFE=CPU_378)
else()
    add_compile_definitions(FRANK_CPU_MHZ=252 FRANK_VREG=VREG_VOLTAGE_1_10 SNES_CPU_SAFE=CPU_252)
endif()
add_compile_definitions(FRANK_PSRAM_MHZ=66 FRANK_FLASH_MHZ=66)
# the CRT look on HSTX: frank-sdk's (every colour kept)
add_compile_definitions(FRANK_VIDEO_CRT=1)
# core 1 runs the video's interrupts, its half of the drawing, the colour math and the sound queue
add_compile_definitions(FRANK_CORE1_STACK=2560)   # (it peaks at 1.6 KB, both cores drawing)

# no video mode past 640 wide (the menus' 640x480), and console commands are short: the
# SDK's line buffers and console line at that, 3.4 KB of SRAM back
add_compile_definitions(FRANK_VIDEO_MAX_W=640 FRANK_CONSOLE_LINE=256)
# the board's output's ring: 1024 frames (23 ms), not 2048; a frame's sound waits in a
# queue in PSRAM and core 1 tops the ring up all the time (src/snes_audio.c)
add_compile_definitions(FRANK_AUDIO_RING=1024)
# a console on the UART (a USB host build: ./build.sh M2 -uart with FRANK_USB_HOST=native): GPIO 0/1
# are the PS/2 mouse's on M2, so no PS/2 mouse then
if(FRANK_CONSOLE STREQUAL "uart")
    add_compile_definitions(FRANK_INPUT_NO_MOUSE=1)
endif()
add_subdirectory(${FRANK_SDK_DIR} frank-sdk)

file(READ ${CMAKE_CURRENT_LIST_DIR}/version.txt FW_VERSION)
string(STRIP "${FW_VERSION}" FW_VERSION)

# ---- Snes9x: murmsnes's 1.43-era core and its sound (CPU_CORE LEGACY, SOUND_CORE LEGACY,
# what its M1 and M2 ship) ----
set(S9X ${CMAKE_CURRENT_LIST_DIR}/src/snes9x)
set(SNES9X_SOURCES
    ${S9X}/c4.c
    ${S9X}/c4emu.c
    ${S9X}/clip.c
    ${S9X}/cpu.c
    ${S9X}/cpuexec.c
    ${S9X}/cpuops.c
    ${S9X}/dma.c
    ${S9X}/dsp.c
    ${S9X}/fxemu.c
    ${S9X}/getset.c
    ${S9X}/colormath.c
    ${S9X}/gfx.c
    ${S9X}/globals.c
    ${S9X}/memmap.c
    ${S9X}/obc1.c
    ${S9X}/ppu.c
    ${S9X}/snapshot.c
    ${S9X}/srtc.c
    ${S9X}/tile.c
    ${S9X}/cpu_asm.S
    ${S9X}/tile_asm.S
    # the SPC700 (and its register decode) on the master; the block mixer
    # (soundux) here on one chip, the slave's S-DSP on two (src/next/)
    ${S9X}/apu.c
    ${S9X}/spc700.c
    ${S9X}/apu_core1.c
)
# FRANK Next (NA / NB): murmsnes's C2 sound split (the master keeps the SPC700,
# the slave makes the sound) is not ported to frank-sdk's link yet; until it is
# (SNES_NEXT_LINK=ON, src/next/), the master makes its sound itself, as one chip
option(SNES_NEXT_LINK "FRANK Next: the sound on the slave (src/next/, not ported yet)" OFF)
if(FRANK_BOARD_ROLE STREQUAL "master" AND SNES_NEXT_LINK)
    list(APPEND SNES9X_SOURCES ${S9X}/spc_dsp.c)
    set(SNES_LINK_SOURCES src/next/snes_link.c src/next/link_master.c src/next/sound_backend_link.c
                          src/next/link_aram.c)
    set(SNES_LINK_DEFS SOUND_CORE_DSP=1 C2_SOUND_LINK=1)
    set(SNES_LINK_LIBS frank_link)
else()
    list(APPEND SNES9X_SOURCES ${S9X}/soundux.c)
    set(SNES_LINK_SOURCES src/snes_link_none.c)
endif()
set_source_files_properties(${SNES9X_SOURCES} PROPERTIES COMPILE_OPTIONS
    "-O3;-fno-strict-aliasing;-funroll-loops;-fomit-frame-pointer")

add_executable(frank_snes
    src/main.c
    src/snes_arena.S
    src/snes_host.c
    src/snes_video.c
    src/snes_audio.c
    src/snes_input.c
    src/tile_convert_opt.c
    src/audio_opt.c
    src/asm/audio_pack_asm.S
    src/asm/tile_convert_optimized.S
    src/frank_snes_profile.c
    src/ui_hal_pico.c
    src/ui/gfx.c
    src/ui/palette.c
    src/ui/fonts.c
    src/ui/pixfont.c
    src/ui/theme.c
    src/ui/ui_core.c
    src/ui/art.c
    src/ui/browser_view.c
    src/ui/browser.c
    src/ui/settings_ui.c
    src/ui/padview.c
    src/ui/padart.c
    src/ui/ingame.c
    src/ui/welcome.c
    src/app/settings.c
    src/app/speed.c
    src/app/settings_io.c
    src/app/romdb.c
    ${SNES9X_SOURCES}
    ${SNES_LINK_SOURCES}
)
# src/ui last: its gfx.h is not Snes9x's (src/tile_convert_opt.c wants that one)
target_include_directories(frank_snes PRIVATE
    src
    src/snes9x
    src/ui
)
target_compile_definitions(frank_snes PRIVATE
    FW_NAME="frank-snes" FW_VERSION="${FW_VERSION}"
    SNES_ARENA_ARAM=1           # the APU's RAM in the arena (src/snes_arena.S)
    SNES_ARENA_ECHO=1           # and soundux's echo buffer, in its spare end
    SNES_SRAM_TIGHT=1           # the window clipping, the DMA and the SuperFX ops from flash
    # Snes9x as murmsnes configures it
    PICO_ON_DEVICE=1
    NO_WINDOW_CLIPPING=1
    SIMPLE_COLOR_MATH=1
    NO_ZERO_LUT=1
    FRANK_SNES_FAST_MODE=1
    SNES_RENDER_2CORES=1        # core 1 draws half of each frame's lines (src/snes9x/gfx.h)
    COLORMATH_CORE1=1           # the colour math's grid built on core 1 (src/snes9x/colormath.c)
    ${SNES_LINK_DEFS}
)
# bench variants: cmake -DSNES_DEFS="NAME=1;OTHER=2"
set(SNES_DEFS "" CACHE STRING "Extra compile definitions (bench variants)")
if(SNES_DEFS)
    target_compile_definitions(frank_snes PRIVATE ${SNES_DEFS})
endif()
target_link_libraries(frank_snes frank_video frank_audio frank_input frank_storage ${SNES_LINK_LIBS})
frank_firmware(frank_snes NAME frank-snes)
# an 8 KB main stack: the SRAM is the arena's and the core's (murmsnes ran core 0 on 3 KB)
frank_linker_fragments(frank_snes ${CMAKE_CURRENT_LIST_DIR}/ld)   # the code lent to the menus
frank_linker_script(frank_snes STACK_KB 8)
