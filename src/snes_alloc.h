/*
 * frank-snes — Snes9x's allocations (its malloc, calloc, free, realloc:
 * src/snes9x/{apu,dsp,gfx,memmap,soundux}.c define them to these).
 *
 * One region of PSRAM, taken from frank-sdk's heap at the first game and
 * kept: a game's blocks are cut from it in order and all given back at once
 * when the next game starts (snes_mem_reset), as murmsnes's PSRAM session
 * did. free does nothing; nothing else in the firmware shares the region.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef SNES_ALLOC_H
#define SNES_ALLOC_H

#include <stddef.h>
#include <string.h>

void *snes_malloc(size_t n);
void *snes_calloc(size_t n, size_t size);
void snes_free(void *p);
void *snes_realloc(void *p, size_t n);
/* every block given back: before a game's Snes9x memory is made again */
void snes_mem_reset(void);
/* bytes of the region in use, and its size */
size_t snes_mem_used(void);
size_t snes_mem_size(void);

#endif
