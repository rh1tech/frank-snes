/*
 * frank-snes — the screen: the game's 256x224 frame in the middle of
 * frank-sdk's 320x240 mode (shown 2x2 at 640x480@60), or the menus' own
 * 640x480 in 256 colours.
 *
 * One arena of 640x480 bytes in SRAM (src/snes_arena.S) holds the menus'
 * frame buffer while they are shown; while a game runs, its two frames, the
 * renderer's depth buffers and the APU's RAM. The menus over a paused game
 * take the whole arena: snes_video_game_out() puts the APU RAM aside (PSRAM)
 * first, snes_video_game_in() back.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SNES_W 256
#define SNES_H 224
#define UI_W 640
#define UI_H 480

/* UI_W x UI_H bytes: the menus' frame buffer */
uint8_t *snes_video_arena(void);
/* the renderer's depth buffers (SNES_W x SNES_H each), in the arena */
uint8_t *snes_video_zbuf(void);
uint8_t *snes_video_subzbuf(void);
/* The menus' 640x480 (true) or the game (false), from the next vertical
 * blank, through a black palette; returns once it is shown (still black:
 * the menus fade themselves in). false: the output has no 640x480 mode. */
bool snes_video_set_ui(bool on);
bool snes_video_ui(void);
/* The menus' palette: 256 RGB triplets, from the next vertical blank */
void snes_video_set_ui_palette(const uint8_t (*rgb)[3]);
/* The game's memory in the arena (the APU's RAM) to PSRAM and back (around
 * the menus) */
void snes_video_game_out(void);
void snes_video_game_in(void);
/* The game's memory back in the arena for a moment while a menu is shown
 * (a state saved or loaded): the screen's lower part black meanwhile, the
 * menu's picture put back from `screen` (UI_W x UI_H) after */
void snes_video_game_borrow(void (*fn)(void *), void *arg, const uint8_t *screen);

/* frank_video_init, the row and vsync callbacks */
void snes_video_init(void);
/* core 1 on the output; idle runs between its interrupts */
void snes_video_start(void (*idle)(void));

/* ---- the game ---- */

/* The frame being drawn (SNES_W x SNES_H, pitch SNES_W), and which of the
 * two it is (Snes9x's current_buffer): waits until it is not on the screen
 * any more */
uint8_t *snes_video_back(int *index);
bool snes_video_back_free(void);
/* The same, never waiting: a frame posted and not shown yet is taken back */
uint8_t *snes_video_back_now(int *index);
/* frames shown on the screen so far; posted ones taken back unshown */
uint32_t snes_video_shown_count(void);
uint32_t snes_video_taken_back(void);
/* The frame drawn: shown from the next vertical blank, `lines` of it (224
 * or 239) in the middle, with the palette as it is now */
void snes_video_post(int lines);
/* the palette as the PPU has it now (snes_video_post takes a copy) */
uint32_t snes_video_get_color(int i);
/* The CRT look (CRT_*, scanline strength 0..10: frank-sdk's, HSTX only),
 * black and white */
void snes_video_set_crt(int mode, int strength);
void snes_video_set_greyscale(bool on);
/* Blank the game picture */
void snes_video_blank(void);
/* the frame on the screen now (the paused game's picture), its height */
const uint8_t *snes_video_shown(int *lines);
/* Until the next vertical blank */
void snes_video_wait_vblank(void);
uint32_t snes_video_frames(void);
