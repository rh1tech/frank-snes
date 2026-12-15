/*
 * frank-snes — pads and keyboard to the SNES pad's buttons.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* the SNES pad's buttons, as Snes9x's joypad words have them (1: pressed) */
#define SNES_PAD_R      0x0010
#define SNES_PAD_L      0x0020
#define SNES_PAD_X      0x0040
#define SNES_PAD_A      0x0080
#define SNES_PAD_RIGHT  0x0100
#define SNES_PAD_LEFT   0x0200
#define SNES_PAD_DOWN   0x0400
#define SNES_PAD_UP     0x0800
#define SNES_PAD_START  0x1000
#define SNES_PAD_SELECT 0x2000
#define SNES_PAD_Y      0x4000
#define SNES_PAD_B      0x8000

/* HID usages the emulator reads */
#define KEY_ENTER  0x28
#define KEY_ESC    0x29
#define KEY_TAB    0x2B
#define KEY_SPACE  0x2C
#define KEY_F11    0x44
#define KEY_F12    0x45
#define KEY_RIGHT  0x4F
#define KEY_LEFT   0x50
#define KEY_DOWN   0x51
#define KEY_UP     0x52
#define KEY_A      0x04
#define KEY_S      0x16
#define KEY_X      0x1B
#define KEY_Z      0x1D
#define KEY_RSHIFT 0xE5

/* After frank_input_poll(): player n's (0, 1) SNES_PAD_* buttons */
int snes_input_player(int n);
/* a device's FRANK_PAD_* bits now: DEV_PAD port 0/1 (the NES/SNES ports),
 * DEV_USB port 0.. (the pads in connection order), -1 every USB pad */
uint32_t snes_input_raw(int dev, int port);
/* is the device's input m (a FRANK_PAD_* bit number, or a HID usage on a
 * keyboard) held */
bool snes_input_held(int dev, int port, uint8_t m);
/* the pad bits pressed from the console now (~C k NAME~) */
uint32_t snes_input_injected(void);
/* Nothing to the game until every input is let go (after a menu, at a
 * game's start) */
void snes_input_hold(void);
/* the menu: Select + Start, Home, F12 or Esc */
bool snes_input_menu_combo(void);
