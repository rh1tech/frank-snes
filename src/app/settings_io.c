/*
 * frank-snes — the settings file: key = value lines. Unknown keys are
 * skipped, so files of older or newer versions (murmsnes's too) load.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ff.h"
#include "settings.h"

static const char *const pad_bit_names[] = {"up", "down", "left", "right", "south", "east", "west", "north",
                                            "l1", "r1", "l2", "r2", "start", "select", "l3", "r3", "home"};
#define PAD_BITS (int)(sizeof pad_bit_names / sizeof pad_bit_names[0])
static const char *const dev_keys[DEV_COUNT] = {"map_pad", "map_usb", "map_kbd"};
static const char *const layer_keys[LAYER_COUNT] = {"bg1", "bg2", "bg3", "bg4", "sprites"};

static int find(const char *v, const char *const *names, int n) {
    for (int i = 0; i < n; i++)
        if (!strcasecmp(v, names[i])) return i;
    return -1;
}

/* "1"/"on"/"yes" */
static int boolean(const char *v) { return !strcmp(v, "1") || !strcasecmp(v, "on") || !strcasecmp(v, "yes"); }

/* the fastest step not above mhz (the slowest if none) */
static uint8_t step_of(int mhz, const uint16_t *steps, int n) {
    uint8_t s = 0;
    for (int i = 0; i < n; i++)
        if (steps[i] <= mhz) s = (uint8_t)i;
    return s;
}

static uint8_t clamp(int v, int max) { return (uint8_t)(v < 0 ? 0 : v > max ? max : v); }

static void parse_map(int dev, char *v) {
    char *save = NULL;
    int i = 0;
    for (char *t = strtok_r(v, ",", &save); t && i < MAP_COUNT; t = strtok_r(NULL, ",", &save), i++) {
        while (*t == ' ') t++;
        if (!strcmp(t, "-")) {
            g_set.map[dev][i] = MAP_UNSET;
        } else if (dev == DEV_KBD) {
            g_set.map[dev][i] = (uint8_t)strtoul(t, NULL, 16);
        } else {
            int b = find(t, pad_bit_names, PAD_BITS);
            if (b >= 0) g_set.map[dev][i] = (uint8_t)b;
        }
    }
}

static bool apply(const char *k, char *v) {
    int i;
    if (!strcmp(k, "crt")) {
        if ((i = find(v, set_crt_names, CRT_COUNT)) >= 0) g_set.crt = (uint8_t)i;
    } else if (!strcmp(k, "crt_effect")) {   /* murmsnes's: on/off */
        g_set.crt = boolean(v) ? CRT_SCANLINES : CRT_OFF;
    } else if (!strcmp(k, "crt_strength")) {
        g_set.crt_strength = clamp(atoi(v), 10);
    } else if (!strcmp(k, "frameskip")) {
        g_set.frameskip = clamp(atoi(v), SKIP_COUNT - 1);
    } else if (!strcmp(k, "overscan") || !strcmp(k, "crt_overscan")) {   /* murmsnes's: crt_overscan */
        g_set.overscan = (uint8_t)boolean(v);
    } else if (!strcmp(k, "greyscale")) {
        g_set.greyscale = (uint8_t)boolean(v);
    } else if (!strcmp(k, "bg_enabled")) {   /* murmsnes's: BG1..BG4 as bits */
        i = atoi(v);
        for (int l = 0; l < 4; l++) g_set.layer[l] = (uint8_t)(i >> l & 1);
    } else if (!strcmp(k, "transparency")) {
        g_set.transparency = (uint8_t)boolean(v);
    } else if (!strcmp(k, "hdma")) {
        g_set.hdma = (uint8_t)boolean(v);
    } else if (!strcmp(k, "audio")) {
        if ((i = find(v, set_aout_names, AOUT_COUNT)) >= 0) g_set.audio_out = (uint8_t)i;
        else if (!strcasecmp(v, "off") || !strcmp(v, "0") || !strcmp(v, "disabled")) g_set.audio_out = AOUT_OFF;
        else if (!strcasecmp(v, "auto")) g_set.audio_out = AOUT_AUTO;
    } else if (!strcmp(k, "volume")) {
        g_set.volume = clamp(atoi(v) / 10, 10);   /* 0..100 in the file, as murmsnes's */
    } else if (!strcmp(k, "echo")) {
        g_set.echo = (uint8_t)boolean(v);
    } else if (!strcmp(k, "interpolation")) {
        g_set.interpolation = (uint8_t)boolean(v);
    } else if (!strcmp(k, "mouse_port")) {   /* murmsnes's: 0, 1, 2 (off) */
        if ((i = find(v, set_mouse_names, MOUSE_COUNT)) >= 0) g_set.mouse = (uint8_t)i;
        else g_set.mouse = clamp(atoi(v), MOUSE_COUNT - 1);
    } else if (!strcmp(k, "cpu_freq") || !strcmp(k, "cpu_mhz")) {
        g_set.cpu = step_of(atoi(v), set_cpu_mhz, CPU_COUNT);
    } else if (!strcmp(k, "psram_freq") || !strcmp(k, "psram_mhz")) {
        g_set.psram = step_of(atoi(v), set_psram_mhz, PSRAM_STEPS);
    } else if (!strcmp(k, "flash_mhz")) {
        g_set.flash = step_of(atoi(v), set_flash_mhz, FLASH_STEPS);
    } else if (!strcmp(k, "welcome")) {
        g_set.welcome = (uint8_t)boolean(v);
    } else if (!strcmp(k, "p2_mode")) {   /* murmsnes's: 6 = player 2 off */
        if (atoi(v) == 6) g_set.player[IN_NES2] = g_set.player[IN_USB2] = PLAYER_OFF;
    } else if (!strcmp(k, "browser_path")) {
        snprintf(g_set.last_dir, sizeof g_set.last_dir, "%s", v);
    } else if (!strcmp(k, "browser_file")) {
        snprintf(g_set.last_file, sizeof g_set.last_file, "%s", v);
    } else {
        for (int l = 0; l < LAYER_COUNT; l++)
            if (!strcmp(k, layer_keys[l])) {
                g_set.layer[l] = (uint8_t)boolean(v);
                return true;
            }
        for (int d = 0; d < DEV_COUNT; d++)
            if (!strcmp(k, dev_keys[d])) {
                parse_map(d, v);
                return true;
            }
        for (int in = 0; in < IN_COUNT; in++)
            if (!strcmp(k, set_input_keys[in])) {
                g_set.player[in] = clamp(atoi(v), PLAYER_COUNT - 1);
                return true;
            }
        return false;
    }
    return true;
}

bool settings_apply_line(char *line) {
    char *eq = strchr(line, '=');
    if (!eq || line[0] == '#' || line[0] == ';') return false;
    char *k = line, *v = eq + 1;
    *eq = 0;
    while (*k == ' ' || *k == '\t') k++;
    for (char *e = eq - 1; e >= k && (*e == ' ' || *e == '\t'); e--) *e = 0;
    while (*v == ' ' || *v == '\t') v++;
    for (char *e = v + strlen(v) - 1; e >= v && (*e == '\n' || *e == '\r' || *e == ' '); e--) *e = 0;
    return apply(k, v);
}

void settings_load(void) {
    settings_defaults();
    FIL f;
    if (f_open(&f, SETTINGS_PATH, FA_READ) != FR_OK) return;
    char line[384];
    while (f_gets(line, sizeof line, &f)) settings_apply_line(line);
    f_close(&f);
}

bool settings_save(void) {
    f_mkdir(SNES_DIR);
    FIL f;
    if (f_open(&f, SETTINGS_PATH, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    f_printf(&f, "; frank-snes settings\n");
    f_printf(&f, "cpu_freq = %d\npsram_freq = %d\nflash_mhz = %d\n", set_cpu_mhz[g_set.cpu],
             set_psram_mhz[g_set.psram], set_flash_mhz[g_set.flash]);
    f_printf(&f, "audio = %s\n", set_aout_names[g_set.audio_out]);
    f_printf(&f, "volume = %d\n", g_set.volume * 10);
    f_printf(&f, "echo = %s\ninterpolation = %s\n", g_set.echo ? "on" : "off", g_set.interpolation ? "on" : "off");
    f_printf(&f, "crt = %s\ncrt_strength = %d\n", set_crt_names[g_set.crt], g_set.crt_strength);
    f_printf(&f, "frameskip = %d\n", g_set.frameskip);
    f_printf(&f, "overscan = %s\ngreyscale = %s\n", g_set.overscan ? "on" : "off", g_set.greyscale ? "on" : "off");
    for (int l = 0; l < LAYER_COUNT; l++) f_printf(&f, "%s = %s\n", layer_keys[l], g_set.layer[l] ? "on" : "off");
    f_printf(&f, "transparency = %s\nhdma = %s\n", g_set.transparency ? "on" : "off", g_set.hdma ? "on" : "off");
    f_printf(&f, "welcome = %s\n", g_set.welcome ? "on" : "off");
    f_printf(&f, "mouse_port = %s\n", set_mouse_names[g_set.mouse]);
    for (int in = 0; in < IN_COUNT; in++) f_printf(&f, "%s = %d\n", set_input_keys[in], g_set.player[in]);
    for (int d = 0; d < DEV_COUNT; d++) {
        char line[160] = "";
        for (int i = 0; i < MAP_COUNT; i++) {
            uint8_t m = g_set.map[d][i];
            char t[8];
            if (m == MAP_UNSET) snprintf(t, sizeof t, "-");
            else if (d == DEV_KBD) snprintf(t, sizeof t, "%02x", m);
            else snprintf(t, sizeof t, "%s", m < PAD_BITS ? pad_bit_names[m] : "-");
            snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", i ? "," : "", t);
        }
        f_printf(&f, "%s = %s\n", dev_keys[d], line);
    }
    f_printf(&f, "browser_path = %s\nbrowser_file = %s\n", g_set.last_dir, g_set.last_file);
    return f_close(&f) == FR_OK;
}
