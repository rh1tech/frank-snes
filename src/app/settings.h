/*
 * frank-snes — the settings, kept in /snes/settings.ini (key = value lines;
 * the keys murmsnes used keep their meaning).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SNES_DIR "/snes"
#define SETTINGS_PATH SNES_DIR "/settings.ini"

/* the picture's CRT look (frank-nes's: 640x480, HSTX boards) */
enum { CRT_OFF, CRT_SCANLINES, CRT_GRILLE, CRT_COUNT };
/* AUTO: the board's own (DAC, HAT, PWM; HDMI only on a board with none), the
 * default: the picture is plain DVI then (frank-sdk). HAT: a PCM5122 DAC HAT */
enum { AOUT_AUTO, AOUT_HDMI, AOUT_I2S, AOUT_PWM, AOUT_HAT, AOUT_OFF, AOUT_COUNT };
/* the frames drawn: all, or 5, 4, 3, 2 of every 6 (murmsnes's levels);
 * the game runs every frame either way, the sound too */
enum { SKIP_NONE, SKIP_LOW, SKIP_MEDIUM, SKIP_HIGH, SKIP_EXTREME, SKIP_COUNT };
/* the SNES mouse (a PS/2 or USB mouse) in controller port 1 or 2, or not
 * at all: some games stop when they see one (murmsnes's mouse_port) */
enum { MOUSE_PORT1, MOUSE_PORT2, MOUSE_OFF, MOUSE_COUNT };
/* the clocks offered: CPU, and the PSRAM's and the flash's at most (the
 * board's own top speed being the last offered) */
enum { CPU_252, CPU_378, CPU_504, CPU_COUNT };
#ifndef SNES_CPU_SAFE
#define SNES_CPU_SAFE CPU_252   /* the image's own clock, the one a failed start falls back to
                                  (CMakeLists.txt: 378 with PIO HDMI) */
#endif
#ifndef SNES_CPU_FIXED
#define SNES_CPU_FIXED 0   /* 1: the CPU clock cannot change (composite, two-chip boards) */
#endif
#define PSRAM_STEPS 5   /* 66 84 100 126 168 */
#define FLASH_STEPS 4   /* 66 84 100 126 */
/* the PPU's layers, each drawn or not (murmsnes's video settings) */
enum { LAYER_BG1, LAYER_BG2, LAYER_BG3, LAYER_BG4, LAYER_SPRITES, LAYER_COUNT };
/* the inputs, each given to a player: the NES/SNES ports, the USB pads in
 * the order they were connected, the keyboards (all of them as one) */
enum { IN_NES1, IN_NES2, IN_USB1, IN_USB2, IN_USB3, IN_USB4, IN_KBD, IN_COUNT };
#define IN_USB_PADS 4
enum { PLAYER_OFF, PLAYER_1, PLAYER_2, PLAYER_COUNT };

/* the SNES side of a mapping: what each mapped input presses (the D-pad's
 * four in a row: padart draws the cross from them) */
enum { MAP_A, MAP_B, MAP_X, MAP_Y, MAP_L, MAP_R, MAP_START, MAP_SELECT, MAP_UP, MAP_DOWN, MAP_LEFT, MAP_RIGHT,
       MAP_COUNT };
/* the devices that have a mapping of their own */
enum { DEV_PAD, DEV_USB, DEV_KBD, DEV_COUNT };   /* NES/SNES ports, the USB pad, keyboards */
#define MAP_UNSET 0xFF

typedef struct {
    /* picture */
    uint8_t crt, crt_strength;     /* CRT_*; how dark the scanlines are, 0..10 */
    uint8_t frameskip;             /* SKIP_* */
    uint8_t overscan;              /* the picture's edge columns blanked (scroll seams hidden) */
    uint8_t greyscale;             /* black and white */
    /* layers */
    uint8_t layer[LAYER_COUNT];    /* BG1..BG4, the sprites drawn */
    uint8_t transparency;          /* colour math: the sub screen blended in */
    uint8_t hdma;                  /* HDMA (raster effects: gradients, waves, Mode 7 floors) */
    /* sound */
    uint8_t audio_out, volume;     /* volume 0..10 */
    uint8_t echo, interpolation;   /* the S-DSP's echo; its sample interpolation */
    /* system */
    uint8_t welcome;
    uint8_t cpu, psram, flash;     /* CPU_*, steps of set_psram_mhz / set_flash_mhz: from the next start */
    /* controls */
    uint8_t mouse;                 /* MOUSE_* */
    uint8_t player[IN_COUNT];      /* PLAYER_*: whose buttons each input presses */
    /* map[dev][MAP_*]: pads a FRANK_PAD_* bit number (0..16), keyboards a
     * HID usage; MAP_UNSET: nothing */
    uint8_t map[DEV_COUNT][MAP_COUNT];
    /* the browser: where it was */
    char last_dir[256];
    char last_file[128];
} settings_t;

extern settings_t g_set;

void settings_defaults(void);
/* the clocks back to the defaults (504 MHz, the board's fastest PSRAM, flash 126), from the next start */
void settings_default_clocks(void);
/* the default mapping of one device */
void settings_default_map(int dev);
void settings_load(void);
/* true when the card took it */
bool settings_save(void);
/* One "key = value" line of the settings file (a game's overrides use the
 * same keys); true if it set something */
bool settings_apply_line(char *line);

extern const char *const set_crt_names[CRT_COUNT];
extern const char *const set_aout_names[AOUT_COUNT];
extern const char *const set_skip_names[SKIP_COUNT];
extern const char *const set_mouse_names[MOUSE_COUNT];
extern const char *const set_cpu_names[CPU_COUNT];
extern const char *const set_psram_names[PSRAM_STEPS];
extern const char *const set_flash_names[FLASH_STEPS];
extern const uint16_t set_cpu_mhz[CPU_COUNT], set_psram_mhz[PSRAM_STEPS], set_flash_mhz[FLASH_STEPS];
extern const char *const set_map_names[MAP_COUNT];   /* "A", "B", "X" ... */
extern const char *const set_player_names[PLAYER_COUNT];
extern const char *const set_input_names[IN_COUNT];   /* "NES port 1" ... */
extern const char *const set_input_keys[IN_COUNT];    /* their keys in the file */
