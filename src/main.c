/*
 * frank-snes — Super Nintendo emulator for RP2350 boards with PSRAM, on
 * frank-sdk. The core is Snes9x as murmsnes has it (the 1.43-era core with
 * its ARM assembly, its 8-bit renderer and its sound mixer).
 *
 * Core 0 runs the menus and the emulation, a frame per vertical blank (a
 * PAL game five of every six); core 1 runs the video output. A ROM is read
 * from the SD card into PSRAM and run from there. The flow: the welcome
 * screen, then the browser; a game chosen there runs until the menu is
 * asked for (Select + Start, F12, Esc).
 *
 * Console: ~C load PATH~ runs a ROM, ~C ls [DIR]~ lists a directory,
 * ~C stat~ prints the frame timing since the last stat, ~C state save|load N~
 * the running game's save slots, ~C skip N~ the frame skip, ~C prof~ samples
 * core 0, ~C vol N~, ~C aout OUT~; frank-sdk's ~C put~ and ~C get~ copy
 * files (frank put / frank get).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/romdb.h"
#include "app/settings.h"
#include "app/speed.h"
#include "frank/audio.h"
#include "frank/input.h"
#include "frank/platform.h"
#include "frank/storage.h"
#include "frank/video.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "snes_alloc.h"
#include "snes_audio.h"
#include "snes_host.h"
#include "snes_input.h"
#include "snes_link.h"
#include "snes_video.h"
#include "ui/browser.h"
#include "ui/ingame.h"
#include "ui/settings_ui.h"
#include "ui/ui_core.h"
#include "ui/welcome.h"

/* Snes9x */
#include "snes9x/apu.h"
#include "snes9x/colormath.h"
#include "snes9x/cpuexec.h"
#include "snes9x/gfx.h"
#include "snes9x/memmap.h"
#include "snes9x/ppu.h"
#include "snes9x/snapshot.h"
#include "snes9x/snes9x.h"
#include "snes9x/soundux.h"

#ifndef FRANK_BOARD_ID
#define FRANK_BOARD_ID "RP2350"
#endif
#define ROM_MAX (6u * 1024 * 1024)   /* the biggest cartridges (Star Ocean, Tales of Phantasia) */

/* crumb stages: where the main loop is, kept over a watchdog reboot */
enum { STAGE_BOOT = 1, STAGE_LOAD, STAGE_EMULATE, STAGE_WAIT, STAGE_MENU };

/* ---- the sound: 32040 Hz, one mix a frame (murmsnes's) ---- */

#define AUDIO_RATE 32040
#define FRAME_SAMPLES_NTSC (AUDIO_RATE / 60)   /* 534 */
#define FRAME_SAMPLES_PAL (AUDIO_RATE / 50)    /* 641 */
/* memmap.c's timing hacks stretch a game's scanlines (Settings.H_Max: Mortal
 * Kombat 3 110%) and the frame's sound with them; soundux mixes into 1066
 * frames at most */
#define FRAME_SAMPLES_MAX 1066u

static uint32_t frame_samples(void) {
    const uint32_t base = Settings.PAL ? FRAME_SAMPLES_PAL : FRAME_SAMPLES_NTSC;
    uint32_t n = (uint32_t)(((uint64_t)base * (uint32_t)Settings.H_Max + SNES_CYCLES_PER_SCANLINE / 2) /
                            SNES_CYCLES_PER_SCANLINE);
    return n > FRAME_SAMPLES_MAX ? FRAME_SAMPLES_MAX : n;
}

extern int16_t snes_mix[FRAME_SAMPLES_MAX];   /* in the arena (src/snes_arena.S) */
#define mix snes_mix
extern volatile uint32_t dsp_log_frame;
bool S9xInitDisplay(void);

/* ---- the state of the firmware ---- */

static bool running;
static char pending_load[256];       /* from the console, taken in the loop */
static char game_name[128];          /* the ROM's file name without its extension */

/* the frame's timing, for ~C stat~ */
static uint32_t emu_us_last, emu_us_max, emu_us_sum, frames_run, frames_drawn, frames_late, stat_frames;
static uint32_t stat_since_us, mix_us, back_wait_us, frames_caught_up;

/* ---- settings to the emulator, sound and picture ---- */

static uint32_t skip_len = 1, skip_mask = 1;

static void apply_mouse(void) {
    const bool on = snes_host_mouse_seen() && g_set.mouse != MOUSE_OFF;
    Settings.Mouse = on;
    Settings.MouseMaster = on;
    Settings.MousePort = g_set.mouse == MOUSE_PORT1 ? 0 : 1;
    Settings.ControllerOption = on ? SNES_MOUSE : SNES_JOYPAD;
}

static void apply_settings(void) {
    /* murmsnes's patterns: none; 5, 3, 2 of 6 (two in a row, for blinking sprites); 2 */
    static const uint8_t patterns[SKIP_COUNT][2] = {{1, 0x01}, {6, 0x1F}, {6, 0x19}, {6, 0x09}, {6, 0x03}};
    skip_len = patterns[g_set.frameskip][0];
    skip_mask = patterns[g_set.frameskip][1];
    snes_audio_set_volume(g_set.audio_out == AOUT_OFF ? 0 : g_set.volume * 16 / 10);
    snes_video_set_crt(g_set.crt, g_set.crt_strength);
    snes_video_set_greyscale(g_set.greyscale);
    uint8_t bg = 0;
    for (int l = 0; l < 4; l++) bg |= (uint8_t)(g_set.layer[l] ? 1 << l : 0);
    snes_engine_settings(bg, g_set.layer[LAYER_SPRITES], g_set.transparency, g_set.hdma, g_set.overscan);
    /* murmsnes's settings_apply_runtime */
    Settings.DisableSoundEcho = !g_set.echo;
    Settings.InterpolatedSound = g_set.interpolation;
    Settings.Mute = g_set.audio_out == AOUT_OFF;
    apply_mouse();
    snes_link_config();   /* the sound slave's copy, on a two-chip board */
}

static void apply_audio_out(void) {
    static const int kind[AOUT_COUNT] = {FRANK_AUDIO_AUTO, FRANK_AUDIO_HDMI, FRANK_AUDIO_I2S, FRANK_AUDIO_PWM,
                                         FRANK_AUDIO_HAT, -1};
    if (kind[g_set.audio_out] >= 0 && frank_audio_available((frank_audio_out_t)kind[g_set.audio_out]))
        snes_audio_switch(kind[g_set.audio_out]);
    snes_audio_set_volume(g_set.audio_out == AOUT_OFF ? 0 : g_set.volume * 16 / 10);
}

/* ---- ROM loading ---- */

/* A game's own settings, /snes/overrides/<game>.ini (the settings file's
 * keys): for that game only. The settings as they were come back when it
 * is left, and nothing is saved while they are in force. */
static settings_t set_before __attribute__((section(".psram_bss")));   /* (menus only) */
static bool overrides_on;

static void overrides_apply(void) {
    char path[200], line[384];
    snprintf(path, sizeof path, SNES_DIR "/overrides/%s.ini", game_name);
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) return;
    set_before = g_set;
    int n = 0;
    while (f_gets(line, sizeof line, &f)) n += settings_apply_line(line);
    f_close(&f);
    overrides_on = n > 0;
    printf("overrides: %d from %s\n", n, path);
}

static void overrides_end(void) {
    if (!overrides_on) return;
    char dir[sizeof g_set.last_dir], file[sizeof g_set.last_file];   /* the browser's place stays */
    memcpy(dir, g_set.last_dir, sizeof dir);
    memcpy(file, g_set.last_file, sizeof file);
    g_set = set_before;
    memcpy(g_set.last_dir, dir, sizeof dir);
    memcpy(g_set.last_file, file, sizeof file);
    overrides_on = false;
}

/* Snes9x as murmsnes starts it (snes9x_init), for a ROM in Memory.ROM */
static bool snes9x_init(void) {
    Settings.CyclesPercentage = 100;
    Settings.H_Max = SNES_CYCLES_PER_SCANLINE;
    Settings.FrameTimePAL = 20000;
    Settings.FrameTimeNTSC = 16667;
    Settings.HBlankStart = (256 * Settings.H_Max) / SNES_HCOUNTER_MAX;
    Settings.SoundPlaybackRate = AUDIO_RATE;
    apply_settings();
    S9xInitDisplay();
    if (!S9xInitMemory()) return false;
    S9xInitAPU();
    S9xInitSound(0, 0);
    if (!S9xInitGFX()) return false;
    S9xSetPlaybackRate(Settings.SoundPlaybackRate);
    IPPU.RenderThisFrame = true;
    return true;
}

static bool load_rom(const char *path) {
    frank_crumb(STAGE_LOAD, 0);
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) {
        printf("load: cannot open %s\n", path);
        return false;
    }
    const FSIZE_t n = f_size(&f);
    if (n < 0x8000 || n > ROM_MAX + 0x200) {
        printf("load: %s: %lu bytes\n", path, (unsigned long)n);
        f_close(&f);
        return false;
    }
    running = false;
    /* murmsnes's: a SuperFX game (the cartridge type at 0x7FD6, past a copier's
     * 512-byte header) has its ROM mirrored at +2 MB, so 6 MB; anything else
     * its size and 64 KB for the mapping */
    uint8_t type = 0;
    UINT got = 0;
    const FSIZE_t hdr = (n & 0x3FF) == 0x200 ? 0x200 : 0;
    f_lseek(&f, hdr + 0x7FD6);
    f_read(&f, &type, 1, &got);
    f_lseek(&f, 0);
    const bool superfx = (type & 0xF0) == 0x10;
    size_t alloc = ((size_t)n + 0xFFFF) & ~(size_t)0xFFFF;
    alloc = superfx && alloc < 0x600000 ? 0x600000 : alloc + 0x10000;
    alloc += 0x200;
    /* the last game's memory, all of it */
    snes_mem_reset();
    memset(&Memory, 0, sizeof Memory);
    Memory.ROM = snes_malloc(alloc);
    if (!Memory.ROM) {
        printf("load: no PSRAM for the ROM (%u bytes)\n", (unsigned)alloc);
        f_close(&f);
        return false;
    }
    Memory.ROM_AllocSize = (uint32_t)n;   /* the content's size, for the ROM parser */
    Settings.ForceSuperFX = superfx;      /* S9xInitMemory: 128 KB of SRAM */
    FRESULT r = f_read(&f, Memory.ROM, (UINT)n, &got);
    f_close(&f);
    if (r != FR_OK || got != n) {
        printf("load: read %s: error %d, %u of %lu bytes\n", path, r, got, (unsigned long)n);
        return false;
    }
    const char *slash = strrchr(path, '/');
    snprintf(game_name, sizeof game_name, "%s", slash ? slash + 1 : path);
    char *dot = strrchr(game_name, '.');
    if (dot) *dot = 0;
    overrides_end();     /* the last game's */
    overrides_apply();   /* this one's */
    if (!snes9x_init() || !LoadROM(NULL)) {
        printf("load: %s: Snes9x could not start it (%u KB of PSRAM used)\n", path,
               (unsigned)(snes_mem_used() / 1024));
        return false;
    }
    apply_settings();   /* LoadROM's Settings (PAL, the timing hacks) stay; the sound's and the mouse's again */
    snes_audio_set_pal(Settings.PAL);
    snes_link_rom();    /* the sound slave's copy, on a two-chip board */
    printf("load: %s, %lu bytes: \"%s\", %s%s, %u KB of PSRAM\n", path, (unsigned long)n, Memory.ROMName,
           Settings.PAL ? "PAL" : "NTSC", superfx ? ", SuperFX" : "", (unsigned)(snes_mem_used() / 1024));
    running = true;
    emu_us_max = 0;
    frames_run = 0;
    return true;
}

/* ---- the frame ---- */

extern volatile bool g_palette_needs_update;
extern void S9xFixColourBrightness(void);

/* late: the frame's vertical blank has passed. Not drawn then unless a frame
 * is free at once: waiting for one would lose a whole frame of the game's
 * time (and its sound), and the next frames could never make it up */
static void run_frame(bool late) {
    frank_crumb(STAGE_EMULATE, frames_run);
    const uint32_t t0 = time_us_32();
    snes_host_pads((uint32_t)snes_input_player(0), (uint32_t)snes_input_player(1));
    if (snes_host_mouse_poll()) apply_mouse();   /* a mouse just seen: plugged into the SNES */

    /* drawn or not (the frame skip); the game and the sound run either way */
    const uint32_t k = skip_len ? frames_run % skip_len : 0;
    bool draw = (skip_mask >> k) & 1;
    if (draw && late && !snes_video_back_free()) {
        draw = false;
        frames_caught_up++;
    }
    if (draw) snes_host_frame_lazy();   /* the frame drawn into: now, or at the first line drawn */
    IPPU.RenderThisFrame = draw;
    dsp_log_frame++;

    S9xMainLoop();

    /* the palette as the frame ends (murmsnes's: not at brightness 0, where
     * games sit while they upload, which would black out the frame) */
    if (g_palette_needs_update && PPU.Brightness != 0) {
        S9xFixColourBrightness();
        g_palette_needs_update = false;
    }
    if (draw) {
        const uint32_t tb = time_us_32();
        S9xHostRenderBegin();   /* (a frame nothing was drawn into: taken all the same) */
        back_wait_us += time_us_32() - tb;
        snes_video_post(SNES_H);
        frames_drawn++;
    }

    /* the frame's sound: one mix (S9xMixSamplesMono, murmsnes's fast mode),
     * on the slave on a two-chip board */
    const uint32_t tm = time_us_32();
    const uint32_t n = frame_samples();
    if (!snes_link_frame(mix, n)) S9xMixSamplesMono(mix, (int32_t)n);
    if (g_set.audio_out == AOUT_OFF) snes_audio_silence();
    else snes_audio_frame(mix, (int)n);
    mix_us += time_us_32() - tm;

    emu_us_last = time_us_32() - t0;
    if (emu_us_last > emu_us_max) emu_us_max = emu_us_last;
    emu_us_sum += emu_us_last;
    if (emu_us_last > (Settings.PAL ? 20000u : 16667u)) frames_late++;
    frames_run++;
    stat_frames++;
}

/* the console between frames, wherever the main loop is */
static void loop_tick(void) {
    frank_prof_dump_if_done();   /* ~C prof~ */
    frank_crumb_tick();
    frank_watchdog_feed();
    frank_console_poll(NULL, NULL);
    frank_input_poll();
    snes_audio_dvi_check();
}

/* core 1, between the video interrupts */
static void __not_in_flash_func(core1_idle)(void) {
    snes_audio_pump();        /* the sound queued into the output's ring, first: it must never run dry */
    S9xRenderCore1Poll();     /* its half of a frame's lines (src/snes9x/gfx.c) */
    colormath_core1_poll();   /* the colour math's grid for a new palette */
    snes_audio_pump();        /* the sound queued into the output's ring */
    snes_link_push();
}

/* ---- the game until the menu is asked for ---- */

typedef enum { PLAY_MENU, PLAY_LOADED } play_end_t;

static play_end_t play(void) {
    snes_video_set_ui(false);
    snes_input_hold();   /* the press that closed the menu or chose the game does nothing more */
    bool combo_was = true;   /* the buttons that started the game are still down */
    uint32_t next = snes_video_frames() + 1;   /* the vertical blank the next frame starts at */
    uint32_t pal_phase = 0;
    for (;;) {
        loop_tick();
        if (pending_load[0]) return PLAY_LOADED;
        bool combo = snes_input_menu_combo();
        if (combo && !combo_was) return PLAY_MENU;
        combo_was = combo;
        /* a frame a vertical blank; behind, the next at once (and if far
         * behind, the count starts again from now) */
        frank_crumb(STAGE_WAIT, frames_run);
        while ((int32_t)(snes_video_frames() - next) < 0) tight_loop_contents();
        const int32_t behind = (int32_t)(snes_video_frames() - next);
        if (behind > 3) next = snes_video_frames();
        next++;
        /* a PAL game: 50 frames a second on the 60 Hz output, every sixth
         * vertical blank without one */
        if (Settings.PAL && ++pal_phase == 6) {
            pal_phase = 0;
            continue;
        }
        run_frame(behind > 0);
    }
}

/* ---- the paused game: its picture, save states ---- */

static uint8_t *shot;              /* SHOT_W x SHOT_H colour numbers (0..63), PSRAM */
static uint8_t shot_rgb[64][3];

/* The frame's colours that are used (up to 256) to 64 (the menus have room
 * for no more): a median cut weighted by how many pixels each has. map
 * gets each palette entry's colour number, shot_rgb the colours; number 0
 * is black (the shot's borders) */
static void shot_colors(const uint32_t count[256], uint8_t map[256]) {
    typedef struct { uint8_t lo, n; } box_t;   /* a run of items */
    static uint8_t item[256];
    static box_t box[63];
    uint8_t rgb[256][3];
    int n = 0;
    for (int i = 0; i < 256; i++) {
        const uint32_t c = snes_video_get_color(i);
        rgb[i][0] = (uint8_t)(c >> 16), rgb[i][1] = (uint8_t)(c >> 8), rgb[i][2] = (uint8_t)c;
        map[i] = 0;
        if (count[i]) item[n++] = (uint8_t)i;
    }
    int boxes = 0;
    if (n) box[boxes++] = (box_t){0, (uint8_t)(n - 1)};   /* n - 1: 255 items fit a byte */
    while (boxes < 63) {
        /* the box with the widest channel, its items sorted along it, cut where half its pixels are */
        int best = -1, bch = 0, brange = 0;
        for (int b = 0; b < boxes; b++) {
            if (!box[b].n) continue;
            for (int ch = 0; ch < 3; ch++) {
                int lo = 255, hi = 0;
                for (int k = box[b].lo; k <= box[b].lo + box[b].n; k++) {
                    const int v = rgb[item[k]][ch];
                    lo = v < lo ? v : lo, hi = v > hi ? v : hi;
                }
                if (hi - lo > brange) brange = hi - lo, best = b, bch = ch;
            }
        }
        if (best < 0) break;
        box_t *bx = &box[best];
        for (int a = bx->lo + 1; a <= bx->lo + bx->n; a++)   /* insertion sort: a few dozen items */
            for (int k = a; k > bx->lo && rgb[item[k - 1]][bch] > rgb[item[k]][bch]; k--) {
                const uint8_t t = item[k];
                item[k] = item[k - 1], item[k - 1] = t;
            }
        uint32_t total = 0, run = 0;
        for (int k = bx->lo; k <= bx->lo + bx->n; k++) total += count[item[k]];
        int cut = bx->lo;
        while (cut < bx->lo + bx->n - 1 && (run += count[item[cut]]) < total / 2) cut++;
        box[boxes++] = (box_t){(uint8_t)(cut + 1), (uint8_t)(bx->lo + bx->n - cut - 1)};
        bx->n = (uint8_t)(cut - bx->lo);
    }
    memset(shot_rgb, 0, sizeof shot_rgb);
    for (int b = 0; b < boxes; b++) {   /* colour number b + 1: the box's pixels' average */
        uint64_t s[3] = {0, 0, 0}, w = 0;
        for (int k = box[b].lo; k <= box[b].lo + box[b].n; k++) {
            const int i = item[k];
            for (int ch = 0; ch < 3; ch++) s[ch] += (uint64_t)rgb[i][ch] * count[i];
            w += count[i];
            map[i] = (uint8_t)(b + 1);
        }
        for (int ch = 0; ch < 3; ch++) shot_rgb[b + 1][ch] = (uint8_t)(w ? s[ch] / w : 0);
    }
}

/* the game's last frame and its colours, while the game's pixels are still
 * there (the menus draw over them): the frame in the middle of the shot */
static void take_shot(void) {
    if (!shot) shot = frank_psram_malloc(SHOT_W * SHOT_H);
    int lines = 0;
    const uint8_t *px = snes_video_shown(&lines);
    if (!shot) return;
    memset(shot, 0, SHOT_W * SHOT_H);
    memset(shot_rgb, 0, sizeof shot_rgb);
    if (!px) return;
    static uint32_t count[256] __attribute__((section(".psram_bss")));
    static uint8_t map[256];
    memset(count, 0, sizeof count);
    for (int i = 0; i < SNES_W * lines; i++) count[px[i]]++;
    shot_colors(count, map);
    const int h = lines < SHOT_H ? lines : SHOT_H;
    const int top = (SHOT_H - h) / 2, sy = (lines - h) / 2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < SHOT_W; x++)   /* as wide as on the screen */
            shot[(top + y) * SHOT_W + x] = map[px[(sy + y) * SNES_W + x * SNES_W / SHOT_W]];
}

static void slot_path(char *p, size_t n, int slot, const char *ext) {
    snprintf(p, n, SNES_DIR "/saves/%s.%d.%s", game_name, slot, ext);
}

static bool slot_thumb(int slot, uint8_t *thumb) {
    char p[200];
    FIL f;
    UINT got = 0;
    slot_path(p, sizeof p, slot, "sav");
    if (f_stat(p, NULL) != FR_OK) return false;
    slot_path(p, sizeof p, slot, "thm");
    if (f_open(&f, p, FA_READ) != FR_OK) {
        memset(thumb, 0, THUMB_W * THUMB_H);   /* a state without a picture: black */
        return true;
    }
    f_read(&f, thumb, THUMB_W * THUMB_H, &got);
    f_close(&f);
    return true;
}

typedef struct {
    int slot;
    bool ok;
} slot_job_t;

static void save_job(void *arg) {
    slot_job_t *j = arg;
    char p[200];
    FIL f;
    f_mkdir(SNES_DIR "/saves");
    slot_path(p, sizeof p, j->slot, "sav");
    if (f_open(&f, p, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return;
    j->ok = S9xSaveState(&f);
    j->ok = f_close(&f) == FR_OK && j->ok;
}

static void load_job(void *arg) {
    slot_job_t *j = arg;
    char p[200];
    FIL f;
    slot_path(p, sizeof p, j->slot, "sav");
    if (f_open(&f, p, FA_READ) != FR_OK) return;
    j->ok = S9xLoadState(&f);
    f_close(&f);
    if (j->ok) snes_link_rom();   /* the slave's APU RAM and DSP from the state */
}

static bool save_slot(int slot) {
    slot_job_t j = {slot, false};
    snes_video_game_borrow(save_job, &j, ui_back);   /* the game's memory is under the menu */
    static uint8_t *thumb;   /* (PSRAM) */
    if (!thumb) thumb = frank_psram_malloc(THUMB_W * THUMB_H);
    if (j.ok && shot && thumb) {
        char p[200];
        FIL f;
        UINT put;
        ingame_make_thumb(shot, thumb);
        ingame_thumb_cube(thumb, (const uint8_t (*)[3])shot_rgb);
        slot_path(p, sizeof p, slot, "thm");
        if (f_open(&f, p, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
            f_write(&f, thumb, THUMB_W * THUMB_H, &put);
            f_close(&f);
        }
    }
    printf("state: saved slot %d: %s\n", slot, j.ok ? "ok" : "failed");
    return j.ok;
}

static bool load_slot(int slot) {
    slot_job_t j = {slot, false};
    snes_video_game_borrow(load_job, &j, ui_back);
    printf("state: loaded slot %d: %s\n", slot, j.ok ? "ok" : "failed");
    return j.ok;
}

/* ---- the settings screen's hooks ---- */

static bool aout_available(int aout) {
    static const int kind[AOUT_COUNT] = {FRANK_AUDIO_AUTO, FRANK_AUDIO_HDMI, FRANK_AUDIO_I2S, FRANK_AUDIO_PWM,
                                         FRANK_AUDIO_HAT, -1};
    return kind[aout] < 0 || frank_audio_available((frank_audio_out_t)kind[aout]);
}

/* not while a game's overrides are in force: they are its own */
static void save_settings(void) {
    if (!overrides_on) settings_save();
}

static int input_present(int in) {
    if (in >= IN_USB1 && in < IN_USB1 + IN_USB_PADS) return frank_input_pad_usb_id(in - IN_USB1) != 0;
    if (in == IN_KBD) return frank_input_keyboard() != FRANK_KBD_NONE;
    return -1;   /* an NES port cannot tell */
}

static void run_settings(void) {
    settings_ui_ctx_t c = {
        .board = FRANK_BOARD_ID, .version = FW_VERSION, .apply = apply_settings,
        .apply_audio_out = apply_audio_out, .aout_available = aout_available, .save = save_settings,
        .input_present = input_present, .psram_steps = speed_psram_steps(), .flash_steps = speed_flash_steps(),
        .cpu_fixed = speed_cpu_fixed(),
    };
    const uint8_t cpu = g_set.cpu, psram = g_set.psram, flash = g_set.flash;
    settings_ui_run(&c);
    /* new clocks: from a fresh start (speed_apply), the settings saved first */
    if (g_set.cpu != cpu || g_set.psram != psram || g_set.flash != flash) {
        settings_save();
        printf("clocks: changed, restarting\n");
        frank_reboot_clean(false);
    }
}

/* ---- console ---- */

static bool load_pending(void) { return pending_load[0] != 0; }

static void cmd_load(const char *a) {
    while (*a == ' ') a++;
    snprintf(pending_load, sizeof pending_load, "%s", a);
}

static void cmd_ls(const char *a) {
    while (*a == ' ') a++;
    FFDIR d;
    FILINFO fi;
    if (f_opendir(&d, *a ? a : SNES_DIR) != FR_OK) {
        printf("ls: cannot open %s\n", *a ? a : SNES_DIR);
        return;
    }
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0])
        printf("%s%s %lu\n", fi.fname, fi.fattrib & AM_DIR ? "/" : "", (unsigned long)fi.fsize);
    f_closedir(&d);
}

static void cmd_aout(const char *a) {
    while (*a == ' ') a++;
    int k = !strcmp(a, "hdmi") ? FRANK_AUDIO_HDMI : !strcmp(a, "i2s") ? FRANK_AUDIO_I2S
          : !strcmp(a, "pwm") ? FRANK_AUDIO_PWM : FRANK_AUDIO_AUTO;
    printf("aout: %s\n", snes_audio_switch(k) ? snes_audio_name() : "not on this board");
}

static void cmd_vol(const char *a) { snes_audio_set_volume(atoi(a)); }

static void cmd_skip(const char *a) {
    g_set.frameskip = (uint8_t)(atoi(a) < 0 ? 0 : atoi(a) >= SKIP_COUNT ? SKIP_COUNT - 1 : atoi(a));
    apply_settings();
    printf("frameskip: %s\n", set_skip_names[g_set.frameskip]);
}

/* ~C state save N~ / ~C state load N~: the running game's slot N, from the
 * console (between frames, the game's memory where it runs) */
static bool in_menu;
static void cmd_state(const char *a) {
    while (*a == ' ') a++;
    const bool save = !strncmp(a, "save", 4);
    if (!running || in_menu || (!save && strncmp(a, "load", 4))) {
        printf("state: save N | load N, while a game runs\n");
        return;
    }
    slot_job_t j = {atoi(a + 4) - 1, false};   /* 1..4, as the menu numbers them */
    if (j.slot < 0 || j.slot >= INGAME_SLOTS) {
        printf("state: slots 1..%d\n", INGAME_SLOTS);
        return;
    }
    if (save) save_job(&j);
    else load_job(&j);
    printf("state: %s slot %d: %s\n", save ? "saved" : "loaded", j.slot + 1, j.ok ? "ok" : "failed");
}

/* ~C set KEY = VALUE~: one line of the settings file, put to work and saved
 * (the clocks from the next start: ~RST~) */
static void cmd_set(const char *a) {
    char line[128];
    snprintf(line, sizeof line, "%s", a);
    if (!settings_apply_line(line)) {
        printf("set: KEY = VALUE, as /snes/settings.ini has them\n");
        return;
    }
    apply_audio_out();
    apply_settings();
    printf("set: %s\n", settings_save() ? "saved" : "not saved");
}

/* ~C ppu~: the PPU's picture setup now (debugging a game's picture) */
static void cmd_ppu(const char *a) {
    (void)a;
    printf("mode %u bg3prio %u mosaic %u brightness %u forced %u, screen %ux%u, main %02x sub %02x, cgadsub %02x "
           "cgwsel %02x, hdma %02x, ROM \"%s\" map %s\n",
           PPU.BGMode, PPU.BG3Priority, PPU.Mosaic, PPU.Brightness, PPU.ForcedBlanking, IPPU.RenderedScreenWidth,
           PPU.ScreenHeight, Memory.FillRAM[0x212c], Memory.FillRAM[0x212d], Memory.FillRAM[0x2131],
           Memory.FillRAM[0x2130], Memory.FillRAM[0x420c], Memory.ROMName, Memory.HiROM ? "HiROM" : "LoROM");
    for (int i = 0; i < 4; i++)
        printf("bg%d: sc %04x size %u name %04x scroll %u,%u mosaic %u\n", i + 1, PPU.BG[i].SCBase,
               PPU.BG[i].BGSize, PPU.BG[i].NameBase, PPU.BG[i].HOffset, PPU.BG[i].VOffset, PPU.BGMosaic[i]);
    printf("regs 2105..210c:");
    for (int r = 0x2105; r <= 0x210c; r++) printf(" %02x", Memory.FillRAM[r]);
    printf("\nhdma channels (params, B-bus 21xx, table):");
    for (int c = 0; c < 8; c++)
        if (Memory.FillRAM[0x420c] >> c & 1)
            printf(" %d:%02x,%02x,%02x%02x%02x", c, Memory.FillRAM[0x4300 + 16 * c], Memory.FillRAM[0x4301 + 16 * c],
                   Memory.FillRAM[0x4304 + 16 * c], Memory.FillRAM[0x4303 + 16 * c], Memory.FillRAM[0x4302 + 16 * c]);
    printf("\n");
}

const SLineData *S9xLineData(void);

/* ~C lines~: the per-line BG scroll Snes9x recorded for the last frame
 * (HDMA's effects), every fourth line */
static void cmd_lines(const char *a) {
    const int bg = atoi(a) > 0 ? atoi(a) - 1 : 0;
    const SLineData *LineData = S9xLineData();
    if (!LineData) return;
    for (int y = 0; y < SNES_H; y += 4)
        printf("%3d:%u,%u%s", y, LineData[y].BG[bg & 3].HOffset, LineData[y].BG[bg & 3].VOffset, y % 32 == 28 ? "\n" : " ");
}

/* ~C ranges~: the last frame's drawn ranges and per-line $2105 */
static void cmd_ranges(const char *a) {
    (void)a;
    extern uint8_t frank_dbg_2105[240];
    extern uint16_t frank_dbg_rng[32][4];
    extern volatile uint32_t frank_dbg_nrng;
    for (uint32_t i = 0; i < frank_dbg_nrng && i < 32; i++)
        printf("range %u..%u 2105=%02x mode %u 210b/c=%04x\n", frank_dbg_rng[i][0], frank_dbg_rng[i][1],
               frank_dbg_rng[i][2] & 0xff, frank_dbg_rng[i][2] >> 8, frank_dbg_rng[i][3]);
    for (int y = 0; y < 224; y += 8) printf("%3d:%02x%s", y, frank_dbg_2105[y], y % 64 == 56 ? "\n" : " ");
    printf("\n");
    extern uint16_t frank_dbg_420c[16][2];
    extern volatile uint32_t frank_dbg_n420c;
    extern uint16_t frank_dbg_end[8];
    for (int c = 0; c < 8; c++)
        if (frank_dbg_end[c]) printf("channel %d ended at line %u (%s)\n", c, frank_dbg_end[c] & 0xfff,
                                     (const char *[]){"?", "no pointer", "table end", "frame start"}[frank_dbg_end[c] >> 12]);
    for (uint32_t i = 0; i < frank_dbg_n420c && i < 16; i++)
        printf("$420C at line %u: %02x (ended %02x)\n", frank_dbg_420c[i][0], frank_dbg_420c[i][1] & 0xff,
               frank_dbg_420c[i][1] >> 8);
}

/* ~C regs~: where both processors are; ~C aram ADDR [N]~: the sound one's RAM */
static void cmd_regs(const char *a) {
    (void)a;
    const SRegisters *r = &ICPU.Registers;
    printf("cpu %02x:%04x a %04x x %04x y %04x s %04x d %04x db %02x p %04x, flags %lx, waiting %d; line %ld\n", r->PB,
           (unsigned)(CPU.PC - CPU.PCBase) & 0xffff, r->A.W, r->X.W, r->Y.W, r->S.W, r->D.W, r->DB, r->P.W,
           (unsigned long)CPU.Flags, CPU.WaitingForInterrupt, (long)CPU.V_Counter);
    printf("stack:");
    for (int i = 1; i <= 24; i++) printf(" %02x", S9xGetByte((r->S.W + i) & 0xffff));
    printf("\napu %04x a %02x x %02x y %02x s %02x p %02x, running %d; to the cpu %02x %02x %02x %02x, from it %02x %02x %02x %02x\n",
           (unsigned)(IAPU.PC - IAPU.RAM) & 0xffff, IAPU.Registers.YA.B.A, IAPU.Registers.X, IAPU.Registers.YA.B.Y, IAPU.Registers.S,
           IAPU.Registers.P, IAPU.APUExecuting, APU.OutPorts[0], APU.OutPorts[1], APU.OutPorts[2], APU.OutPorts[3], IAPU.RAM[0xf4],
           IAPU.RAM[0xf5], IAPU.RAM[0xf6], IAPU.RAM[0xf7]);
}

static void cmd_aram(const char *a) {
    char *end;
    const unsigned addr = (unsigned)strtoul(a, &end, 16);
    int n = atoi(end);
    if (n <= 0 || n > 256) n = 32;
    for (int i = 0; i < n; i++) printf("%02x%s", IAPU.RAM[(addr + (unsigned)i) & 0xffff], i % 16 == 15 ? "\n" : " ");
    printf("\n");
}

/* ~C dsp~: the sound chip's registers, its voices */
static void cmd_dsp(const char *a) {
    (void)a;
    for (int i = 0; i < 128; i++) printf("%02x%s", APU.DSP[i], i % 16 == 15 ? "\n" : " ");
    for (int i = 0; i < 8; i++) {
        const Channel *c = &SoundData.channels[i];
        printf("voice %d: state %d mode %d envx %ld to %d, rate %lu, sustain %d\n", i, c->state, c->mode, (long)c->envx, c->envx_target,
               (unsigned long)c->env_error, c->sustain_level);
    }
}

/* ~C peek ADDR [N]~: the SNES bus (24-bit hex address), N bytes */
static void cmd_peek(const char *a) {
    char *end;
    uint32_t addr = (uint32_t)strtoul(a, &end, 16);
    int n = atoi(end);
    if (n <= 0 || n > 256) n = 32;
    for (int i = 0; i < n; i++) printf("%02x%s", S9xGetByte((addr + i) & 0xffffff), i % 16 == 15 ? "\n" : " ");
    printf("\n");
}

static void cmd_r1(const char *a) {
    extern bool S9xRenderSplit;
    S9xRenderSplit = atoi(a) != 0;
    printf("r1: core 1 draws %s\n", S9xRenderSplit ? "half the lines" : "nothing");
}

static void cmd_win(const char *a) {
    extern bool S9xWindowClipping;
    S9xWindowClipping = atoi(a) != 0;
    memset(&IPPU.Clip, 0, sizeof IPPU.Clip);   /* none until computed again */
    PPU.RecomputeClipWindows = true;
    printf("win: window clipping %s\n", S9xWindowClipping ? "on" : "off (SuperFX games only)");
}

static void cmd_hdmamask(const char *a) {
    extern bool S9xHDMAEndedMask;
    S9xHDMAEndedMask = atoi(a) != 0;
    printf("hdmamask: %d\n", S9xHDMAEndedMask);
}

static void cmd_paldefer(const char *a) {
    extern bool snes_video_pal_defer;
    snes_video_pal_defer = atoi(a) != 0;
    printf("paldefer: %d\n", snes_video_pal_defer);
}

static uint32_t stat_shown0, stat_back0;

static void cmd_stat(const char *a) {
    (void)a;
    const uint32_t shown = snes_video_shown_count() - stat_shown0, taken = snes_video_taken_back() - stat_back0;
    stat_shown0 += shown;
    stat_back0 += taken;
    extern volatile uint32_t frank_upd_us, snes_host_wait_us, frank_r1_wait_us;
    const uint32_t now = time_us_32(), dt = now - stat_since_us;
    const uint32_t n = stat_frames ? stat_frames : 1;
    printf("shown on the screen: %lu.%lu fps (%lu frames; %lu drawn ones replaced by newer before they were shown)\n",
           (unsigned long)(shown * 10000000ull / (dt ? dt : 1) / 10), (unsigned long)(shown * 10000000ull / (dt ? dt : 1) % 10),
           (unsigned long)shown, (unsigned long)taken);
    printf("video %s, frame %lu; %s; %lu frames, %lu.%lu fps (%lu drawn), frame avg %lu us, last %lu, worst %lu, "
           "%lu late, %lu not drawn to catch up; us/frame: %lu drawing (%lu of it waiting for the frame, %lu for core 1), %lu the sound; audio %s\n",
           frank_video_backend(), (unsigned long)snes_video_frames(), running ? game_name : "idle",
           (unsigned long)stat_frames, (unsigned long)(stat_frames * 10000000ull / (dt ? dt : 1) / 10),
           (unsigned long)(stat_frames * 10000000ull / (dt ? dt : 1) % 10), (unsigned long)frames_drawn,
           (unsigned long)(emu_us_sum / n), (unsigned long)emu_us_last, (unsigned long)emu_us_max,
           (unsigned long)frames_late, (unsigned long)frames_caught_up, (unsigned long)(frank_upd_us / n),
           (unsigned long)((snes_host_wait_us + back_wait_us) / n), (unsigned long)(frank_r1_wait_us / n),
           (unsigned long)(mix_us / n), snes_audio_name());
    emu_us_max = emu_us_sum = stat_frames = frames_drawn = frames_late = back_wait_us = mix_us = frames_caught_up = 0;
    frank_upd_us = snes_host_wait_us = frank_r1_wait_us = 0;
    stat_since_us = now;
    snes_audio_report();
    snes_link_report();
    frank_heap_report();
}

/* ~C stack~: how deep core 0's stack has been (painted at boot) */
extern char __StackLimit, __StackTop;
#define STACK_PAINT 0x5A5A5A5Au

static void stack_paint(void) {
    uint32_t *p = (uint32_t *)&__StackLimit, *sp;
    __asm volatile("mov %0, sp" : "=r"(sp));
    while (p < sp - 64) *p++ = STACK_PAINT;
}

static void cmd_stack(const char *a) {
    (void)a;
    const uint32_t *p = (const uint32_t *)&__StackLimit;
    while (p < (const uint32_t *)&__StackTop && *p == STACK_PAINT) p++;
    printf("core 0 stack: %u of %u bytes used\n", (unsigned)((const uint32_t *)&__StackTop - p) * 4,
           (unsigned)(&__StackTop - &__StackLimit));
}

int main(void) {
    stack_paint();
    frank_init(FW_NAME, FW_VERSION);
    frank_console_add("stack", cmd_stack, "core 0's stack high-water mark");
    frank_crumb(STAGE_BOOT, 0);
    frank_console_add("load", cmd_load, "PATH: run a ROM from the card");
    frank_console_add("ls", cmd_ls, "[DIR]: list a directory (default /snes)");
    frank_console_add("stat", cmd_stat, "frame timing, video and audio (since the last stat)");
    frank_console_add("vol", cmd_vol, "0..16: the volume");
    frank_console_add("aout", cmd_aout, "hdmi|i2s|pwm|auto: the sound output");
    frank_console_add("set", cmd_set, "KEY = VALUE: a setting (as settings.ini), saved");
    frank_console_add("state", cmd_state, "save N | load N: the running game's save slot N (1..4)");
    frank_console_add("r1", cmd_r1, "0|1: core 1 draws half the lines (debugging)");
    frank_console_add("hdmamask", cmd_hdmamask, "0|1: ended HDMA channels kept off on a $420C write (debugging)");
    frank_console_add("win", cmd_win, "0|1: the PPU's windows for every game (else SuperFX ones only)");
    frank_console_add("paldefer", cmd_paldefer, "0|1: a changed palette sent from the vertical blank (debugging)");
    frank_console_add("regs", cmd_regs, "where the two processors are (debugging)");
    frank_console_add("aram", cmd_aram, "ADDR [N]: N bytes of the sound RAM (hex address)");
    frank_console_add("dsp", cmd_dsp, "the sound chip's registers and voices");
    frank_console_add("peek", cmd_peek, "ADDR [N]: N bytes of the SNES bus (hex address)");
    frank_console_add("ranges", cmd_ranges, "the last frame's drawn ranges, per-line $2105");
    frank_console_add("lines", cmd_lines, "[BG]: the BG's scroll on every 4th line of the last frame");
    frank_console_add("ppu", cmd_ppu, "the PPU's picture setup now");
    frank_console_add("skip", cmd_skip, "0..4: the frame skip (none, 5/6, 3/6, 2/6, 2/6 drawn)");

    /* the settings first: the clocks they choose come before everything
     * that sets its dividers from clk_sys (the video, the sound) */
    FRESULT sd = frank_sd_mount();
    printf("sd: %s (%s)\n", sd == FR_OK ? "mounted" : "no card", frank_sd_driver());
    settings_load();
    frank_watchdog_start(4000);   /* a hang at the new clocks restarts, and speed_apply goes back */
    speed_apply();

    snes_video_init();
    snes_audio_init();
    snes_video_start(core1_idle);
    frank_input_init();
    snes_link_init();   /* the sound slave, on a two-chip board */
    romdb_init();
    apply_audio_out();
    apply_settings();

    frank_boot_ok();

    snes_video_set_ui(true);
    ui_init();
    if (g_set.welcome) {
        char clocks[48];
        speed_text(clocks, sizeof clocks);
        welcome_run(FRANK_BOARD_ID, FW_VERSION, clocks);
    }
    speed_boot_done();
    stat_since_us = time_us_32();
    char path[300];
    for (;;) {
        frank_crumb(STAGE_MENU, 0);
        if (pending_load[0]) {
            snprintf(path, sizeof path, "%s", pending_load);
            pending_load[0] = 0;
        } else {
            snes_video_set_ui(true);
            browser_result_t r = browser_run(path, sizeof path, FRANK_BOARD_ID, FW_VERSION, load_pending);
            if (r == BROWSER_SETTINGS) run_settings();
            if (r != BROWSER_PLAY) continue;
        }
        settings_save();   /* where the browser was */
        snes_video_set_ui(false);   /* the arena is the game's from here */
        if (!load_rom(path)) continue;

        /* the game, and its menu whenever it is asked for */
        bool quit = false;
        while (!quit) {
            if (play() == PLAY_LOADED) {
                snprintf(path, sizeof path, "%s", pending_load);
                pending_load[0] = 0;
                if (!load_rom(path)) break;
                continue;
            }
            frank_crumb(STAGE_MENU, 1);
            in_menu = true;
            take_shot();
            snes_audio_silence();
            snes_video_game_out();   /* the menus take the whole arena */
            snes_video_set_ui(true);
            ingame_ctx_t ic = {
                .shot = shot, .rgb = (const uint8_t (*)[3])shot_rgb, .title = game_name,
                .slot_thumb = slot_thumb, .save = save_slot, .load = load_slot,
            };
            for (;;) {
                ig_result_t r = ingame_menu(&ic);
                if (r == IG_SETTINGS) {
                    run_settings();
                    continue;
                }
                snes_video_set_ui(false);
                snes_video_game_in();
                in_menu = false;
                /* the palette again (the menus had the output's), and the
                 * game's pads clear of the menu's presses */
                S9xFixColourBrightness();
                for (int p = 0; p < 5; p++) IPPU.Joypads[p] = 0;
                if (r == IG_RESET) S9xSoftReset();
                if (r == IG_QUIT) quit = true;
                break;
            }
        }
        running = false;
        overrides_end();   /* the settings as they were before this game */
    }
}
