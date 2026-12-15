/*
 * frank-snes — what Snes9x asks of its host (snes_host.c).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* the settings Snes9x's renderer reads itself (src/settings.h) */
void snes_engine_settings(uint8_t bg_mask, bool sprites, bool transparency, bool hdma, bool overscan);
/* the frame the next S9xMainLoop draws into, and which of the two it is */
void snes_host_frame(uint8_t *screen, int index);
/* the next frame to draw into, taken now if it is free, else when the
 * renderer first draws (S9xHostRenderBegin) */
void snes_host_frame_lazy(void);
/* the frame taken, if it was not (before a frame is posted) */
void S9xHostRenderBegin(void);
/* the pads' SNES_PAD_* buttons for this frame */
void snes_host_pads(uint32_t p1, uint32_t p2);
/* the mouse's motion since the last call; true the first time a mouse is
 * seen (the SNES mouse can be plugged in then) */
bool snes_host_mouse_poll(void);
bool snes_host_mouse_seen(void);
