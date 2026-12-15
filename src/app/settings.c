/*
 * frank-snes — the settings: defaults and names (settings_io.c reads and
 * writes them)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "settings.h"

#include <string.h>

settings_t g_set;

const char *const set_crt_names[CRT_COUNT] = {"Off", "Scanlines", "Scanlines + grille"};
const char *const set_skip_names[SKIP_COUNT] = {"None (60 fps)", "Low (50 fps)", "Medium (40 fps)",
                                                "High (30 fps)", "Extreme (20 fps)"};
const char *const set_mouse_names[MOUSE_COUNT] = {"Port 1", "Port 2", "Off"};
const char *const set_cpu_names[CPU_COUNT] = {"252 MHz", "378 MHz", "504 MHz"};
const char *const set_psram_names[PSRAM_STEPS] = {"66 MHz", "84 MHz", "100 MHz", "126 MHz", "168 MHz"};
const char *const set_flash_names[FLASH_STEPS] = {"66 MHz", "84 MHz", "100 MHz", "126 MHz"};
const uint16_t set_cpu_mhz[CPU_COUNT] = {252, 378, 504};
const uint16_t set_psram_mhz[PSRAM_STEPS] = {66, 84, 100, 126, 168};   /* 126: 504 / 4 */
const uint16_t set_flash_mhz[FLASH_STEPS] = {66, 84, 100, 126};
const char *const set_aout_names[AOUT_COUNT] = {"Board", "HDMI", "I2S", "PWM", "PCM5122", "Off"};
const char *const set_player_names[PLAYER_COUNT] = {"Off", "Player 1", "Player 2"};
const char *const set_input_names[IN_COUNT] = {"NES port 1", "NES port 2", "USB pad 1", "USB pad 2",
                                               "USB pad 3", "USB pad 4", "Keyboard"};
const char *const set_input_keys[IN_COUNT] = {"player_nes1", "player_nes2", "player_usb1", "player_usb2",
                                              "player_usb3", "player_usb4", "player_keyboard"};
const char *const set_map_names[MAP_COUNT] = {"A", "B", "X", "Y", "L", "R", "Start", "Select",
                                              "Up", "Down", "Left", "Right"};

/* FRANK_PAD_* bit numbers (frank/input.h) */
enum { P_UP, P_DOWN, P_LEFT, P_RIGHT, P_SOUTH, P_EAST, P_WEST, P_NORTH, P_L1, P_R1, P_L2, P_R2,
       P_START, P_SELECT };

void settings_default_map(int dev) {
    /* the buttons where an SNES pad has them: B the bottom face button, A the
     * right, Y the left, X the top (an NES pad's B and A are B and A) */
    static const uint8_t pad[MAP_COUNT] = {P_EAST, P_SOUTH, P_NORTH, P_WEST, P_L1, P_R1, P_START, P_SELECT,
                                           P_UP, P_DOWN, P_LEFT, P_RIGHT};
    /* HID usages, murmsnes's keys: X A, Z B, S X, A Y, Q L, W R, Enter Start,
     * Space Select, the arrows */
    static const uint8_t kbd[MAP_COUNT] = {0x1B, 0x1D, 0x16, 0x04, 0x14, 0x1A, 0x28, 0x2C,
                                           0x52, 0x51, 0x50, 0x4F};
    memcpy(g_set.map[dev], dev == DEV_KBD ? kbd : pad, MAP_COUNT);
}

/* 504 MHz, the PSRAM at the board's fastest (168 on M2: murmsnes ran it at
 * 166; Snes9x's WRAM, VRAM and ROM are all there: Mortal Kombat 3's fight
 * draws 42 frames of 50 at 168, 35 at 126), the flash at 126 */
void settings_default_clocks(void) {
    g_set.cpu = CPU_504;
    g_set.psram = PSRAM_STEPS - 1;   /* (speed.c: the board's top step) */
    g_set.flash = FLASH_STEPS - 1;
}

void settings_defaults(void) {
    memset(&g_set, 0, sizeof g_set);
    g_set.crt = CRT_OFF;
    g_set.crt_strength = 5;
    g_set.frameskip = SKIP_NONE;
    memset(g_set.layer, 1, sizeof g_set.layer);
    g_set.transparency = 1;
    g_set.hdma = 1;
    g_set.audio_out = AOUT_AUTO;   /* the board's own: the picture plain DVI, which every display shows */
    g_set.volume = 10;
    g_set.interpolation = 1;       /* murmsnes's: interpolation on, echo off */
    g_set.welcome = 1;
    g_set.mouse = MOUSE_PORT2;
    /* tried at every start; a start that fails drops to the safe clocks (speed.c) */
    settings_default_clocks();
    static const uint8_t players[IN_COUNT] = {PLAYER_1, PLAYER_2, PLAYER_1, PLAYER_2, PLAYER_1, PLAYER_2, PLAYER_1};
    memcpy(g_set.player, players, sizeof players);
    for (int d = 0; d < DEV_COUNT; d++) settings_default_map(d);
    strcpy(g_set.last_dir, SNES_DIR);
}
