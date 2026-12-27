/*
 * frank-snes — the game picture on frank-sdk's video.
 *
 * Snes9x draws a frame into one of two frames in the arena, 256 palette
 * indices a pixel (murmsnes's 8-bit renderer: colour math picks the nearest
 * palette entry). The row callback copies a row's 256 pixels into a 320-byte
 * line with black bars on both sides, in the line interrupt; a small ring of
 * lines, as a back-end may ask for the next row before it is done with this
 * one. A frame is posted when the emulated frame ends and shown from the
 * next vertical blank with the palette as it was then; the renderer draws
 * the next into the other frame.
 *
 * The CRT look is frank-sdk's (HSTX: every colour kept).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "snes_video.h"

#include <stdio.h>
#include <string.h>

#include "app/settings.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "graphics.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

extern uint8_t snes_arena[], snes_frame0[], snes_frame1[], snes_zbuf[], snes_subzbuf[];
extern uint8_t snes_game_mem[], snes_game_mem_end[];

#define ROW_RING 4

static uint8_t *const frames[2] = {snes_frame0, snes_frame1};
static volatile int shown = -1, pending = -1;   /* frame indices; -1 none */
static volatile int shown_voff, pending_voff;   /* the picture's first row on the screen */
static volatile int shown_lines, pending_lines;
static int back;                                /* the frame being drawn */
static uint32_t frames_taken_back;              /* posted, taken back unshown (snes_video_back_now) */
static volatile bool ui_want, ui_on;            /* the menus' 640x480: asked for, shown */
static volatile bool hold_lower;                /* the menus' lower part black (snes_video_game_borrow) */
static int crt_mode, crt_strength = 5;
static bool grey;

static uint8_t pal_work[256][3];                /* the PPU's palette as it is now */
static uint8_t rows[ROW_RING][FRANK_VIDEO_W] __attribute__((aligned(4)));

/* ---- the output's callbacks (core 1, in the line interrupt) ---- */

/* The SNES's 256 pixels over the line's 320, as a television shows them (4:3):
 * every fourth twice. (No mixed pixels: a game may use all 256 colours.) */
static const uint8_t *__not_in_flash_func(row_cb)(uint32_t y) {
    if (ui_on) return y < UI_H && !(hold_lower && y >= UI_H / 2) ? snes_arena + y * UI_W : NULL;
    const int f = shown;
    const int sy = (int)y - shown_voff;
    if (f < 0 || sy < 0 || sy >= shown_lines) return NULL;
    uint8_t *line = rows[y & (ROW_RING - 1)];
    const uint8_t *s = frames[f] + sy * SNES_W;
    uint8_t *d = line;
    for (int n = SNES_W / 4; n; n--, d += 5, s += 4) {
        d[0] = s[0];
        d[1] = s[1];
        d[2] = s[2];
        d[3] = d[4] = s[3];
    }
    return line;
}

static volatile uint32_t shown_count;   /* frames put on the screen */

/* The palette goes to frank-sdk without waiting (its frank_video_set_palette
 * waits for the vertical blank while one is pending): sent at once when none
 * is in flight, else from the vertical blank's callback (the frame before
 * the newest was taken back with its palette still pending: the newest shows
 * that one for a vertical blank). An unchanged palette is not sent again. */
static uint8_t pal[256][3];             /* the newest frame's */
static volatile bool pal_in_flight;     /* frank-sdk has one pending */
static volatile bool pal_defer;         /* pal to be sent from the vertical blank */
static uint32_t pal_hash;               /* of the last one sent; 0: send the next */
bool snes_video_pal_defer = true;       /* ~C paldefer 0|1~ (debugging): off, a changed palette waits */

static void __not_in_flash_func(vsync_cb)(void) {
    ui_on = ui_want;   /* the same vblank as frank-sdk's mode change */
    if (pal_defer) {   /* frank-sdk just took the pending one: this one never waits */
        pal_defer = false;
        frank_video_set_palette(&pal[0][0], 3);
    } else {
        pal_in_flight = false;
    }
    /* taken atomically: core 0 may take a posted frame back (snes_video_back_now) */
    const int p = __atomic_exchange_n(&pending, -1, __ATOMIC_ACQ_REL);
    if (p >= 0) {
        shown_voff = pending_voff;
        shown_lines = pending_lines;
        shown = p;
        shown_count++;
    }
}

static void (*core1_idle)(void);

static void core1_main(void) {
    frank_prof_core1_init();   /* ~C prof1~: its timer interrupt on this core */
    frank_video_run(core1_idle);
}

void snes_video_init(void) {
    static const uint8_t black[256][3];
    frank_video_init();
    frank_video_set_palette(&black[0][0], 3);
    frank_video_set_row_callback(row_cb);
    frank_video_set_vsync_callback(vsync_cb);
}

void snes_video_start(void (*idle)(void)) {
    core1_idle = idle;
    frank_launch_core1(core1_main);
}

/* ---- the game ---- */

bool snes_video_back_free(void) { return pending < 0; }

uint8_t *snes_video_back(int *index) {
    while (pending >= 0) tight_loop_contents();   /* the other frame not on the screen yet */
    if (index) *index = back;
    return frames[back];
}

/* A frame posted and not shown yet is taken back to draw the next one in: it
 * would be shown late, and the next is newer. So the emulation never waits
 * for the screen, whatever the timing of the frames against its vertical
 * blanks; the screen shows the newest frame at each. */
uint8_t *__not_in_flash_func(snes_video_back_now)(int *index) {
    int p = pending;
    if (p >= 0 && __atomic_compare_exchange_n(&pending, &p, -1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        back = p;   /* (else the vertical blank took it: the frame shown before is free) */
        frames_taken_back++;
    }
    if (index) *index = back;
    return frames[back];
}

uint32_t snes_video_shown_count(void) { return shown_count; }
uint32_t snes_video_taken_back(void) { return frames_taken_back; }

uint8_t *snes_video_zbuf(void) { return snes_zbuf; }
uint8_t *snes_video_subzbuf(void) { return snes_subzbuf; }

void __not_in_flash_func(graphics_set_palette)(uint8_t i, uint32_t c) {
    pal_work[i][0] = (uint8_t)(c >> 16);
    pal_work[i][1] = (uint8_t)(c >> 8);
    pal_work[i][2] = (uint8_t)c;
}

void graphics_request_palette_update(void) {}   /* it goes out with the frame */

uint32_t snes_video_get_color(int i) {
    return (uint32_t)pal_work[i][0] << 16 | (uint32_t)pal_work[i][1] << 8 | pal_work[i][2];
}

void snes_video_post(int lines) {
    pal_defer = false;   /* (the vertical blank leaves pal alone now) */
    __dmb();
    if (grey) {
        for (int i = 0; i < 256; i++) {
            const uint8_t v = (uint8_t)((pal_work[i][0] * 77 + pal_work[i][1] * 150 + pal_work[i][2] * 29) >> 8);
            pal[i][0] = pal[i][1] = pal[i][2] = v;
        }
    } else {
        memcpy(pal, pal_work, sizeof pal);
    }
    uint32_t h = 2166136261u;
    for (int i = 0; i < 256 * 3; i++) h = (h ^ (&pal[0][0])[i]) * 16777619u;
    if (!h) h = 1;
    if (h != pal_hash) {
        pal_hash = h;
        if (!pal_in_flight || !snes_video_pal_defer) {
            pal_in_flight = true;
            frank_video_set_palette(&pal[0][0], 3);   /* (none pending: no wait) */
        } else {
            __dmb();
            pal_defer = true;
        }
    }
    if (lines > SNES_H) lines = SNES_H;
    pending_voff = (FRANK_VIDEO_H - lines) / 2;
    pending_lines = lines;
    __dmb();
    pending = back;
    back ^= 1;
}

void snes_video_set_crt(int mode, int strength) {
    crt_mode = mode;
    crt_strength = strength < 0 ? 0 : strength > 10 ? 10 : strength;
    if (!ui_want)
        frank_video_set_crt(mode == CRT_GRILLE ? FRANK_CRT_GRILLE : mode == CRT_SCANLINES ? FRANK_CRT_SCANLINES
                                                                                           : FRANK_CRT_OFF,
                            crt_strength);
}

void snes_video_set_greyscale(bool on) { grey = on; }

void snes_video_blank(void) {
    pending = -1;
    shown = -1;
}

const uint8_t *snes_video_shown(int *lines) {
    const int f = shown;
    if (lines) *lines = shown_lines;
    return f < 0 ? NULL : frames[f];
}

void snes_video_wait_vblank(void) {
    uint32_t f = frank_video_frame_count();
    while (frank_video_frame_count() == f) tight_loop_contents();
}

uint32_t snes_video_frames(void) { return frank_video_frame_count(); }

/* ---- the menus ---- */

uint8_t *snes_video_arena(void) { return snes_arena; }

/* PIO HDMI's 640x480 needs 27 KB of tables, more than the heap has: the core's
 * drawing code, which nothing calls while the menus are shown, is lent
 * (ld/frank_post_data.ld) and loaded again from flash when they close */
extern uint8_t __emu_text_start__[], __emu_text_end__[];
extern const uint8_t __emu_text_load__[];
static bool code_lent;

void *frank_video_hires_memory(size_t n) {
    if (n > (size_t)(__emu_text_end__ - __emu_text_start__)) return NULL;
    return __emu_text_start__;
}

static void code_back(void) {
    if (!code_lent) return;
    memcpy(__emu_text_start__, __emu_text_load__, (size_t)(__emu_text_end__ - __emu_text_start__));
    __dsb();
    __isb();
    code_lent = false;
}

bool snes_video_set_ui(bool on) {
    if (on == ui_want) return true;
    /* black first: the frame of the change shows the other mode's rows */
    static const uint8_t black[256][3];
    pal_defer = false;
    frank_video_set_palette(&black[0][0], 3);
    snes_video_wait_vblank();
    pal_hash = 0;           /* the game's palette sent again when it comes back */
    shown = pending = -1;   /* the game's frames are in the arena: gone either way */
    ui_want = on;
    if (on && !strcmp(frank_video_backend(), "pio")) code_lent = true;
    if (!frank_video_set_mode(on ? UI_W : FRANK_VIDEO_W, on ? UI_H : FRANK_VIDEO_H)) {
        ui_want = !on;
        if (on) code_back();
        printf("menus: no 640x480 here\n");
        return false;
    }
    snes_video_set_crt(crt_mode, crt_strength);   /* the game's 320x240 only */
    snes_video_wait_vblank();   /* (the row callback follows at that vblank at the latest) */
    if (!on && code_lent) {
        snes_video_wait_vblank();   /* the driver is done with its tables */
        code_back();
    }
    return true;
}

bool snes_video_ui(void) { return ui_on; }

void snes_video_set_ui_palette(const uint8_t (*rgb)[3]) { frank_video_set_palette(&rgb[0][0], 3); }

/* ---- the game's memory around the menus ---- */

#define GAME_MEM_BYTES ((size_t)(snes_game_mem_end - snes_game_mem))
static uint8_t *game_mem_aside;   /* PSRAM */
static bool game_mem_out;

void snes_video_game_out(void) {
    if (game_mem_out) return;
    if (!game_mem_aside) game_mem_aside = frank_psram_malloc(GAME_MEM_BYTES);
    if (!game_mem_aside) return;
    memcpy(game_mem_aside, snes_game_mem, GAME_MEM_BYTES);
    game_mem_out = true;
}

void snes_video_game_in(void) {
    if (!game_mem_out) return;
    memcpy(snes_game_mem, game_mem_aside, GAME_MEM_BYTES);
    game_mem_out = false;
}

void snes_video_game_borrow(void (*fn)(void *), void *arg, const uint8_t *screen) {
    if (!game_mem_out) {
        fn(arg);
        return;
    }
    hold_lower = true;   /* the game's memory is where the menus' lower half was */
    snes_video_wait_vblank();
    snes_video_game_in();
    fn(arg);
    snes_video_game_out();
    const size_t at = (size_t)(snes_game_mem - snes_arena);
    if (screen) memcpy(snes_arena + at, screen + at, (size_t)UI_W * UI_H - at);
    hold_lower = false;
}
