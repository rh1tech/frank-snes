/*
 * frank-snes — the game's sound to frank-sdk's audio ring.
 *
 * The S-DSP makes 534 samples a frame (32040 Hz; a PAL game 641, and a game
 * whose scanlines snes9x stretches a few more); the output plays 735 a video
 * frame (44.1 kHz at 60 Hz). Each frame's samples are stretched to
 * that, plus or minus a few as the ring's fill drifts from two frames' worth:
 * the video clock and the sound clock never quite agree, and a slow frame
 * must not leave the output dry.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "snes_audio.h"

#include <stdio.h>

#include "app/settings.h"
#include "frank/audio.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "hardware/sync.h"
#include "pico.h"

#define FRAME_OUT 735                /* 44100 / 60: the menus', a silent frame's */
static int frame_out = FRAME_OUT;    /* a game frame's: 735, a PAL game's 882 (44100 / 50) */

void snes_audio_set_pal(bool pal) { frame_out = pal ? 882 : 735; }
#define MAX_IN 1066                  /* main.c's buffer: the longest frame snes9x makes */

static int out = -1;
static uint32_t pushed, dropped, late;
static int peak;
static int16_t last;                 /* the last sample sent: silence fades from it */

void snes_audio_init(void) {
    out = frank_audio_init(FRANK_AUDIO_AUTO, SNES_AUDIO_RATE);   /* the board's own; the settings then */
    printf("audio: %s\n", out < 0 ? "none" : frank_audio_name());
}

/* DEL held at power-on (frank-sdk: plain DVI this boot, the sound moved off
 * HDMI): the defaults back and saved - the sound on the board's own output,
 * so the next boots start in DVI too (frank-blood's settings_dvi_check), and
 * the default clocks from the next start */
void snes_audio_dvi_check(void) {
    static bool done;
    if (done || !frank_video_dvi_forced()) return;
    done = true;
    g_set.audio_out = AOUT_AUTO;
    settings_default_clocks();
    settings_save();
    printf("DEL at power-on: DVI, the sound on the board's output, the default clocks: saved\n");
}

/* A frame's samples come at once (882 for a PAL game, two frames' when one
 * was late), more than HDMI's ring holds free (1024 frames): they wait in a
 * queue in PSRAM, and core 1 moves them into the output's ring between its
 * interrupts (snes_audio_pump), so the ring is topped up all the time
 * instead of once a frame. */
#define FIFO 4096                    /* frames, a power of two */
static uint32_t *fifo;               /* PSRAM */
static volatile uint32_t fifo_wr, fifo_rd;
static volatile bool pumping;        /* one core at a time */

static inline uint32_t fifo_fill(void) { return fifo_wr - fifo_rd; }

void __not_in_flash_func(snes_audio_pump)(void) {
    if (!fifo || fifo_wr == fifo_rd) return;
    bool idle = false;
    if (!__atomic_compare_exchange_n(&pumping, &idle, true, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
    uint32_t rd = fifo_rd;
    const uint32_t wr = fifo_wr;
    while (rd != wr) {
        uint32_t n = wr - rd, at = rd & (FIFO - 1);
        if (n > FIFO - at) n = FIFO - at;          /* to the queue's end at most */
        const unsigned w = frank_audio_write(&fifo[at], n);
        rd += w;
        if (w < n) break;                           /* the ring is full: the rest later */
    }
    fifo_rd = rd;
    __atomic_store_n(&pumping, false, __ATOMIC_RELEASE);
}

static void send(const uint32_t *buf, int n) {
    if (!fifo) fifo = frank_psram_malloc(FIFO * sizeof(uint32_t));
    if (!fifo) {
        unsigned w = frank_audio_write(buf, (unsigned)n);   /* a full ring drops the rest */
        pushed += w;
        dropped += (unsigned)n - w;
        return;
    }
    uint32_t wr = fifo_wr;
    for (int i = 0; i < n; i++) {
        if (wr - fifo_rd >= FIFO) {                 /* full: the rest dropped */
            dropped += (unsigned)(n - i);
            break;
        }
        fifo[wr & (FIFO - 1)] = buf[i];
        wr++;
        pushed++;
    }
    __dmb();
    fifo_wr = wr;
    snes_audio_pump();
}

/* soundux mixes a quarter of full scale; murmsnes's gain (x4 at full volume)
 * and its soft knee near the top */
static inline int16_t boost(int32_t v) {
    v *= 4;
    const int32_t knee = 30000;
    if (v > knee) v = knee + (v - knee) / 4;
    else if (v < -knee) v = -knee + (v + knee) / 4;
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

void snes_audio_frame(int16_t *mix, int n) {
    if (out < 0) return;
    if (n > MAX_IN) n = MAX_IN;
    if (n <= 0) {
        snes_audio_silence();
        return;
    }
    for (int i = 0; i < n; i++) {
        mix[i] = boost(mix[i]);
        const int a = mix[i] < 0 ? -mix[i] : mix[i];
        if (a > peak) peak = a;
    }
    /* how many to make: a frame's worth, steered towards two frames queued
     * (the output's ring and the queue before it). The ring's size is the
     * most it was ever found free. */
    static int cap;
    const int f = (int)frank_audio_free();
    if (f > cap) cap = f;
    const int target = 2 * frame_out;   /* (the queue holds what the ring cannot) */
    const int queued = cap - f + (int)fifo_fill();
    int m = frame_out + (target - queued) / 64;
    if (m < frame_out - 12) m = frame_out - 12;
    if (m > frame_out + 12) m = frame_out + 12;
    if (queued < frame_out / 2) late++;
    /* linear interpolation over the frame's samples, 16.16 */
    uint32_t buf[128];
    const uint32_t step = ((uint32_t)(n - 1) << 16) / (uint32_t)(m > 1 ? m - 1 : 1);
    uint32_t pos = 0;
    int k = 0;
    for (int i = 0; i < m; i++, pos += step) {
        const int j = (int)(pos >> 16), fr = (int)(pos & 0xFFFF);
        const int a = mix[j], b = j + 1 < n ? mix[j + 1] : a;
        const int16_t s = (int16_t)(a + (((b - a) * fr) >> 16));
        buf[k++] = (uint16_t)s | (uint32_t)(uint16_t)s << 16;
        if (k == 128) send(buf, k), k = 0;
    }
    if (k) send(buf, k);
    last = mix[n - 1];
}

void snes_audio_silence(void) {
    if (out < 0) return;
    uint32_t buf[128];
    int k = 0;
    for (int i = 0; i < FRAME_OUT; i++) {
        last = (int16_t)(last * 250 / 256);
        buf[k++] = (uint16_t)last | (uint32_t)(uint16_t)last << 16;
        if (k == 128) send(buf, k), k = 0;
    }
    if (k) send(buf, k);
}

void snes_audio_push(const int16_t *s, int n) {
    if (out < 0) return;
    uint32_t buf[128];
    while (n > 0) {
        int k = n < 128 ? n : 128;
        for (int i = 0; i < k; i++) buf[i] = (uint16_t)s[i] | (uint32_t)(uint16_t)s[i] << 16;
        send(buf, k);
        s += k;
        n -= k;
    }
}

void snes_audio_set_volume(int v) {
    if (v < 0) v = 0;
    if (v > 16) v = 16;
    frank_audio_set_volume((unsigned)(16 - v));
}

bool snes_audio_switch(int kind) {
    int r = frank_audio_switch((frank_audio_out_t)kind, SNES_AUDIO_RATE);
    if (r < 0) return false;
    out = r;
    return true;
}

const char *snes_audio_name(void) { return out < 0 ? "none" : frank_audio_name(); }

void snes_audio_report(void) {
    printf("audio: %s, %lu frames queued, %lu dropped, %lu played, %u free, %lu frames late, peak %d\n",
           snes_audio_name(), (unsigned long)pushed, (unsigned long)dropped, (unsigned long)frank_audio_consumed(),
           frank_audio_free(), (unsigned long)late, peak);
    peak = 0;
}
