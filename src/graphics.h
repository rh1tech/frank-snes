/*
 * frank-snes — the palette calls of murmsnes's HDMI driver, which Snes9x's
 * PPU makes (src/snes9x/ppu.c), answered by snes_video.c.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef GRAPHICS_H
#define GRAPHICS_H

#include <stdint.h>

/* R, G, B (0..255) as one 24-bit colour */
#define RGB888(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

/* palette entry i as the PPU has it now (CGRAM through the brightness) */
void graphics_set_palette(uint8_t i, uint32_t rgb888);
/* the whole palette changed (it goes out with the next frame anyway) */
void graphics_request_palette_update(void);

#endif
