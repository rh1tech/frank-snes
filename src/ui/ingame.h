/*
 * frank-snes — the menu over a paused game: resume, save and load states
 * (four slots, each with a picture of the game), reset, settings, quit.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define INGAME_SLOTS 4
#define SHOT_W 320
#define SHOT_H 240
#define THUMB_W 160
#define THUMB_H 120

typedef struct {
    const uint8_t *shot;          /* SHOT_W x SHOT_H colour numbers (0..63): the paused game */
    const uint8_t (*rgb)[3];      /* its 64 colours (the CRAM's) */
    const char *title;            /* the game's name */
    /* a slot's picture (THUMB_W x THUMB_H colour numbers); false: empty slot */
    bool (*slot_thumb)(int slot, uint8_t *thumb);
    bool (*save)(int slot);       /* the state and its picture (from shot) */
    bool (*load)(int slot);
} ingame_ctx_t;

typedef enum { IG_RESUME, IG_RESET, IG_SETTINGS, IG_QUIT } ig_result_t;

/* Shown over the paused game (the screen in its 640x480 mode), until one
 * of those is chosen; faded out. A state saved or loaded resumes the game. */
ig_result_t ingame_menu(const ingame_ctx_t *c);

/* shot halved: a slot's picture */
void ingame_make_thumb(const uint8_t *shot, uint8_t *thumb);
/* the picture's colour numbers (rgb, 64 colours) to the slots' fixed colour
 * cube (64 + 0..INGAME_CUBE-1), dithered: shown right whatever palette the
 * paused game has */
#define INGAME_CUBE 48
void ingame_thumb_cube(uint8_t *thumb, const uint8_t (*rgb)[3]);
