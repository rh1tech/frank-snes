/*
 * frank-snes — the game's sound to frank-sdk's audio ring.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SNES_AUDIO_RATE 44100

/* the board's own output (the settings then: snes_audio_switch) */
void snes_audio_init(void);
/* One emulated frame's sound (mono at the S-DSP's 32040 Hz: 534 samples an
 * NTSC frame, 641 a PAL one), made into the frames the output plays in a
 * video frame (735 at 44.1 kHz, a few more or fewer as the ring runs low or
 * full) */
void snes_audio_frame(int16_t *s, int n);
/* a PAL game: 50 frames a second, so 882 samples a frame at 44.1 kHz */
void snes_audio_set_pal(bool pal);
/* core 1, between its interrupts: the queued samples into the output's ring */
void snes_audio_pump(void);   /* (s is changed: the gain) */
/* n mono samples at 44.1 kHz as they are (the menus' sounds) */
void snes_audio_push(const int16_t *s, int n);
/* a frame of silence, faded from the last sample (a paused game) */
void snes_audio_silence(void);
/* 0 (silent) .. 16 (full) */
void snes_audio_set_volume(int v);
const char *snes_audio_name(void);
/* At run time: a frank_audio_out_t; false when the board has none of it */
bool snes_audio_switch(int kind);
/* counters, for the stat command */
void snes_audio_report(void);
/* After the input poll: DEL held at power-on puts the sound setting back to
 * Board, saved (the picture DVI from then on) */
void snes_audio_dvi_check(void);
