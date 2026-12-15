/*
 * frank-snes — the settings Snes9x's renderer reads itself (src/snes9x/gfx.c
 * and cpuexec.c, as murmsnes's had them): filled from g_set by
 * snes_engine_settings() (snes_host.c). Not the firmware's settings: those
 * are src/app/settings.h.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef SNES_ENGINE_SETTINGS_H
#define SNES_ENGINE_SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t bg_enabled;          /* BG1..BG4 drawn: bits 0..3 */
    bool sprites_enabled;
    bool transparency_enabled;   /* colour math, the sub screen */
    bool hdma_enabled;
    bool crt_overscan;           /* the edge columns blanked */
} settings_t;

extern settings_t g_settings;

#endif
