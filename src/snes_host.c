/*
 * frank-snes — what Snes9x asks of its host (as murmsnes's main.c answered
 * it): its memory (snes_alloc.h), the frame it draws into, the pads and the
 * mouse, the settings its renderer reads itself.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "snes_host.h"

#include <stdio.h>
#include <string.h>

#include "frank/input.h"
#include "frank/platform.h"
#include "pico.h"
#include "pico/time.h"
#include "settings.h"   /* the engine's (src/settings.h) */
#include "snes_alloc.h"
#include "snes_video.h"

#include "snes9x/snes9x.h"
#include "snes9x/gfx.h"
#include "snes9x/display.h"

settings_t g_settings = {0x0F, true, true, true, false};

volatile uint32_t current_buffer;   /* the frame being drawn (gfx.c's tile cache is kept a frame each) */


/* ---- the memory: one PSRAM region, a game's blocks cut from it in order ---- */

/* the region's size: all the PSRAM the heap has free then, less what the
 * menus and the firmware still take after the first game (the screenshot,
 * the save states' pictures, the APU RAM put aside, the menus' layers) */
#define SPARE (1024 * 1024)
static uint8_t *mem;
static size_t mem_size, mem_used;

static bool mem_take(void) {
    if (mem) return true;
    size_t free = frank_psram_free();
    if (free < SPARE + 2 * 1024 * 1024) return false;
    mem_size = (free - SPARE) & ~(size_t)0xFFFF;
    mem = frank_psram_malloc(mem_size);
    printf("snes: %u KB of PSRAM for the games\n", (unsigned)(mem_size / 1024));
    return mem != NULL;
}

void *snes_malloc(size_t n) {
    if (!mem_take()) return NULL;
    n = (n + 31) & ~(size_t)31;   /* cache-line aligned, as murmsnes's PSRAM allocator */
    if (mem_used + n > mem_size) {
        printf("snes: out of PSRAM (%u bytes wanted, %u of %u used)\n", (unsigned)n, (unsigned)mem_used,
               (unsigned)mem_size);
        return NULL;
    }
    void *p = mem + mem_used;
    mem_used += n;
    return p;
}

void *snes_calloc(size_t n, size_t size) {
    void *p = snes_malloc(n * size);
    if (p) memset(p, 0, n * size);
    return p;
}

void snes_free(void *p) { (void)p; }

void *snes_realloc(void *p, size_t n) {
    void *q = snes_malloc(n);
    if (q && p) memcpy(q, p, n);   /* (a block is never grown past the region's end) */
    return q;
}

void snes_mem_reset(void) { mem_used = 0; }
size_t snes_mem_used(void) { return mem_used; }
size_t snes_mem_size(void) { return mem_size; }

/* ---- the renderer's settings ---- */

void snes_engine_settings(uint8_t bg_mask, bool sprites, bool transparency, bool hdma, bool overscan) {
    g_settings.bg_enabled = bg_mask;
    g_settings.sprites_enabled = sprites;
    g_settings.transparency_enabled = transparency;
    g_settings.hdma_enabled = hdma;
    g_settings.crt_overscan = overscan;
}

/* ---- the frame ---- */

static uint8_t *sub_screen;   /* PSRAM, as murmsnes had it: SRAM has no room */
static bool acquire;          /* the frame to draw into is not free yet */

/* The frame is taken when the renderer first draws into it, not when the
 * emulated frame starts: a frame finished just after a vertical blank is
 * on its way to the screen until the next one, and the frame after it
 * would wait all that time doing nothing. Most of a frame is emulated
 * before its first line is drawn (Snes9x draws at the end of the picture,
 * or when the game changes the PPU mid-frame). */
void snes_host_frame_lazy(void) {
    if (snes_video_back_free()) {
        int index;
        uint8_t *screen = snes_video_back(&index);
        snes_host_frame(screen, index);
        acquire = false;
    } else {
        acquire = true;
    }
}

volatile uint32_t snes_host_wait_us;   /* waiting for the frame (~C stat) */

void __not_in_flash_func(S9xHostRenderBegin)(void) {
    if (!acquire) return;
    const uint32_t t0 = time_us_32();
    int index;
    uint8_t *screen = snes_video_back(&index);   /* (waits for the vertical blank: a frame taken back
                                                    instead was never shown in Mortal Kombat 3, which
                                                    draws early in its frames) */
    snes_host_frame(screen, index);
    acquire = false;
    snes_host_wait_us += time_us_32() - t0;
}

void snes_host_frame(uint8_t *screen, int index) {
    if (!sub_screen) sub_screen = frank_psram_malloc(SNES_W * SNES_H);
    current_buffer = (uint32_t)index;
    GFX.Screen = screen;
    GFX.SubScreen = g_settings.transparency_enabled && sub_screen ? sub_screen : screen;
}

bool S9xInitDisplay(void) {
    if (!sub_screen) sub_screen = frank_psram_malloc(SNES_W * SNES_H);
    GFX.Pitch = SNES_W;   /* 8-bit pixels: a byte each */
    GFX.ZPitch = SNES_W;
    int index;
    uint8_t *screen = snes_video_back(&index);
    if (sub_screen) memset(sub_screen, 0, SNES_W * SNES_H);   /* the last game's sub screen out of colour math */
    snes_host_frame(screen, index);
    GFX.ZBuffer = snes_video_zbuf();
    GFX.SubZBuffer = snes_video_subzbuf();
    return true;
}

void S9xDeinitDisplay(void) {}

/* ---- the pads: read once a frame (snes_host_pads), the game reads them as often as it likes ---- */

static uint32_t pads[2];

void snes_host_pads(uint32_t p1, uint32_t p2) {
    pads[0] = p1;
    pads[1] = p2;
}

uint32_t S9xReadJoypad(int32_t port) { return port >= 0 && port < 2 ? pads[port] : 0; }

/* ---- the SNES mouse: a PS/2 or USB mouse's motion, from the first time one moves ---- */

static int32_t mouse_x = 128, mouse_y = 112;   /* free running: Snes9x takes the differences */
static uint32_t mouse_buttons;
static bool mouse_seen;

bool snes_host_mouse_poll(void) {
    int dx, dy, wheel;
    uint8_t b;
    bool first = false;
    while (frank_input_mouse(&dx, &dy, &wheel, &b)) {
        first |= !mouse_seen;
        mouse_seen = true;
        mouse_x += dx;
        mouse_y -= dy;           /* frank-sdk: up is +, the SNES: down */
        mouse_buttons = b & 3;   /* left, right */
    }
    return first;
}

bool snes_host_mouse_seen(void) { return mouse_seen; }

bool S9xReadMousePosition(int32_t which1, int32_t *x, int32_t *y, uint32_t *buttons) {
    if (which1 != 0 || !mouse_seen) return false;
    if (x) *x = mouse_x;
    if (y) *y = mouse_y;
    if (buttons) *buttons = mouse_buttons;
    return true;
}

bool S9xReadSuperScopePosition(int32_t *x, int32_t *y, uint32_t *buttons) {
    (void)x, (void)y, (void)buttons;
    return false;
}

bool JustifierOffscreen(void) { return true; }

void JustifierButtons(uint32_t *justifiers) { (void)justifiers; }

/* ---- murmsnes's sound diagnostics: the engine still calls them ---- */

void s9x_diag_kon(int ch, int srcn, unsigned start, unsigned loop, const uint8_t *brr) {
    (void)ch, (void)srcn, (void)start, (void)loop, (void)brr;
}

void s9x_diag_dirw(unsigned addr, uint8_t val) { (void)addr, (void)val; }
