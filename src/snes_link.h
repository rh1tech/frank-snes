/*
 * frank-snes — the sound slave of a two-chip board (FRANK Next: NA / NB with
 * SL / SB). The master keeps the SPC700 and its handshake with the 65816;
 * the slave runs the S-DSP (BRR decoding, the eight voices, echo) and sends
 * each frame's samples back (src/next/, slave/; murmsnes's C2 split). On a
 * one-chip board these do nothing (snes_link_none.c).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* at boot: the link, and the slave found */
void snes_link_init(void);
/* the sound settings changed (echo, interpolation, mute) */
void snes_link_config(void);
/* a game started, or a state was loaded: the slave's APU RAM and DSP anew */
void snes_link_rom(void);
/* The frame's sound: true when the slave made it (n mono samples into s);
 * false: mix it here */
bool snes_link_frame(int16_t *s, uint32_t n);
/* core 1, between its interrupts: keep the link moving */
void snes_link_push(void);
/* counters, for the stat command */
void snes_link_report(void);
