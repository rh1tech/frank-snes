/*
 * frank-snes — a one-chip board: no sound slave (snes_link.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "snes_link.h"

void snes_link_init(void) {}
void snes_link_config(void) {}
void snes_link_rom(void) {}
bool snes_link_frame(int16_t *s, uint32_t n) {
    (void)s, (void)n;
    return false;
}
void snes_link_push(void) {}
void snes_link_report(void) {}
