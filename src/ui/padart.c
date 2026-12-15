/*
 * frank-snes — the SNES pad, drawn (see padart.h)
 *
 * The scene is a list of shapes, back to front. A pixel takes the frontmost
 * shape that covers it; at a shape's edge (partly covered) one of its
 * material's first four entries, which blend from what the shape lies on
 * to the material, inside one of its twelve shading levels:
 *
 *   PLATE  flat, a bevel at the edge: raised (lit on the top-left edges)
 *          or sunk (the other way); BAR, a darker raised one
 *   DOME   a round button: brightest at a highlight up and to the left
 *   PILL   a rubber button: lighter at the top
 *   CROSS  the D-pad: raised, a dimple in the middle, an arrow on each arm
 *
 * The shell is the SNES pad's dogbone: two discs and the box between them
 * as one shape; the shoulders behind it.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "padart.h"

#include <math.h>

#include "app/settings.h"
#include "ui_core.h"

enum { M_SHELL, M_LAVENDER, M_WELL, M_DPAD, M_RUBBER, M_BUTTON, M_LIT, M_COUNT };
enum { S_PLATE_UP, S_PLATE_DOWN, S_BAR, S_SHELL, S_FACE, S_DOME, S_PILL, S_CROSS };

typedef struct {
    uint8_t shape;   /* 0 rounded box, 1 circle, 2 cross, 3 the shell's dogbone */
    uint8_t style, mat;
    int8_t target;   /* the MAP_* it lights, -1 */
    float cx, cy, hx, hy, r;   /* centre, half sizes (circle: hx is the radius), corner radius */
} prim_t;

/* pad coordinates: the shell 0..371 x 0..169 */
#define LCX 92.0f    /* the shell's two discs */
#define RCX 280.0f
#define SCY 96.0f
#define SR 72.0f
#define DCX 92.0f    /* the D-pad's centre */
#define DCY 96.0f
#define FCX 280.0f   /* the face buttons' diamond: X top, A right, B bottom, Y left */
#define FCY 96.0f
#define FD 33.0f
#define AX (FCX + FD)
#define AY FCY
#define BX FCX
#define BY (FCY + FD)
#define XX FCX
#define XY (FCY - FD)
#define YX (FCX - FD)
#define YY FCY
#define SEX 164.0f   /* SELECT, START */
#define STX 208.0f
#define STY 112.0f
#define LX 74.0f     /* the shoulders, behind the shell's top */
#define RX 298.0f
#define SHY 26.0f

static const prim_t scene[] = {
    {0, S_PLATE_UP, M_WELL, MAP_L, LX, SHY, 46, 10, 8},
    {0, S_PLATE_UP, M_WELL, MAP_R, RX, SHY, 46, 10, 8},
    {3, S_SHELL, M_SHELL, -1, 186, SCY, 94, 54, 24},
    {0, S_PLATE_DOWN, M_SHELL, -1, 186, 45, 12, 4, 2},         /* the cord's notch */
    /* the D-pad in its round well */
    {1, S_PLATE_DOWN, M_WELL, -1, DCX, DCY, 50, 0, 0},
    {2, S_CROSS, M_DPAD, -1, DCX, DCY, 35, 14, 2},
    /* SELECT and START in their wells */
    {0, S_PLATE_DOWN, M_WELL, -1, SEX, STY, 19, 9, 9},
    {0, S_PLATE_DOWN, M_WELL, -1, STX, STY, 19, 9, 9},
    {0, S_PILL, M_RUBBER, MAP_SELECT, SEX, STY, 13, 5.5f, 5.5f},
    {0, S_PILL, M_RUBBER, MAP_START, STX, STY, 13, 5.5f, 5.5f},
    /* the four face buttons in one dished well */
    {1, S_PLATE_DOWN, M_WELL, -1, FCX, FCY, 56, 0, 0},
    {1, S_DOME, M_LAVENDER, MAP_X, XX, XY, 15.5f, 0, 0},
    {1, S_DOME, M_LAVENDER, MAP_Y, YX, YY, 15.5f, 0, 0},
    {1, S_DOME, M_BUTTON, MAP_A, AX, AY, 15.5f, 0, 0},
    {1, S_DOME, M_BUTTON, MAP_B, BX, BY, 15.5f, 0, 0},
};
#define N_PRIMS (int)(sizeof scene / sizeof scene[0])

/* ---- the palette ---- */

void padart_palette(void) {
    static const struct { uint32_t under, dark, light; } m[M_COUNT] = {
        {RGB_PAGE, 0x8A8B93U, 0xE4E5EAU},   /* the light grey shell */
        {0x8E8F98U, 0x6F69B2U, 0xDAD6F8U},  /* X and Y: lavender, in the well */
        {0xC4C5CBU, 0x75767FU, 0xB9BAC2U},  /* wells, on the shell; the shoulders */
        {0x75767FU, 0x141417U, 0x5A5B63U},  /* the D-pad, in its well */
        {0x75767FU, 0x45464DU, 0x9C9EA8U},  /* SELECT and START, in their wells */
        {0x8E8F98U, 0x2B2268U, 0x9888EAU},  /* A and B: the deep violet */
        {0x8E8F98U, 0xA06C00U, 0xFFF2A8U},  /* lit: pressed, and the chosen one's outline */
    };
    for (int k = 0; k < M_COUNT; k++) {
        uint32_t mid = pal_mix(m[k].dark, m[k].light, 128);
        for (int i = 0; i < 4; i++) pal_set(ART_BASE + k * 16 + i, pal_mix(m[k].under, mid, (i + 1) * 256 / 5));
        for (int i = 0; i < 12; i++) pal_set(ART_BASE + k * 16 + 4 + i, pal_mix(m[k].dark, m[k].light, i * 256 / 11));
    }
}

/* ---- distances ---- */

static float sd_box(float px, float py, float hx, float hy, float r) {
    float qx = fabsf(px) - (hx - r), qy = fabsf(py) - (hy - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0.0f) - r;
}

static float sd(const prim_t *p, float x, float y) {
    float dx = x - p->cx, dy = y - p->cy;
    switch (p->shape) {
    case 1: return sqrtf(dx * dx + dy * dy) - p->hx;
    case 2: return fminf(sd_box(dx, dy, p->hy, p->hx, p->r), sd_box(dx, dy, p->hx, p->hy, p->r));   /* a cross */
    case 3: {   /* the shell: two discs and the box between them */
        float l = sqrtf((x - LCX) * (x - LCX) + (y - SCY) * (y - SCY)) - SR;
        float r = sqrtf((x - RCX) * (x - RCX) + (y - SCY) * (y - SCY)) - SR;
        return fminf(fminf(l, r), sd_box(dx, dy, p->hx, p->hy, p->r));
    }
    default: return sd_box(dx, dy, p->hx, p->hy, p->r);
    }
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static uint32_t hash(int x, int y) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

/* the bevel's light at an edge: +1 facing the light (top left), -1 away */
static float edge_light(const prim_t *p, float x, float y) {
    float gx = sd(p, x + 0.5f, y) - sd(p, x - 0.5f, y), gy = sd(p, x, y + 0.5f) - sd(p, x, y - 0.5f);
    float l = sqrtf(gx * gx + gy * gy);
    if (l < 1e-4f) return 0;
    return (-gx * 0.6f - gy * 0.8f) / l;
}

/* the shading level (0..11) inside a shape; *mat may change (an arm pressed) */
static int shade(const prim_t *p, float x, float y, float d, uint32_t lit, int *mat) {
    float depth = -d;
    switch (p->style) {
    case S_SHELL: {
        /* lighter towards the top, dithered (4x4 Bayer) between its levels */
        static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        float f = 9.6f - y * 3.2f / PADART_H;
        int b = (int)f + ((f - (int)f) * 16 > bayer[(int)y & 3][(int)x & 3]);
        if (depth < 3) b += (int)roundf(edge_light(p, x, y) * 2 * (1 - depth / 3));
        return clampi(b, 0, 11);
    }
    case S_FACE: {
        int b = 6 + (int)(hash((int)x, (int)y) % 3) - 1;   /* its grain */
        if (depth < 2.5f) b -= (int)roundf(edge_light(p, x, y) * 3 * (1 - depth / 2.5f));   /* sunk */
        return clampi(b, 0, 11);
    }
    case S_PLATE_UP:
    case S_PLATE_DOWN:
    case S_BAR: {
        int b = p->style == S_BAR ? 3 : 7;
        float s = p->style == S_PLATE_DOWN ? -1 : 1;
        if (depth < 2.5f) b += (int)roundf(s * edge_light(p, x, y) * 3 * (1 - depth / 2.5f));
        return clampi(b, 0, 11);
    }
    case S_DOME: {
        float r = p->hx, hx = p->cx - 0.35f * r, hy = p->cy - 0.45f * r;
        float t = sqrtf((x - hx) * (x - hx) + (y - hy) * (y - hy)) / (1.35f * r);
        int b = 11 - (int)(fminf(t, 1) * 9);
        if (depth < 1.5f) b -= 2;   /* its rim */
        return clampi(b, 0, 11);
    }
    case S_PILL: {
        float t = (y - (p->cy - p->hy)) / (2 * p->hy);
        int b = 9 - (int)(t * 7);
        if (t < 0.25f && fabsf(x - p->cx) < p->hx - 5) b += 2;   /* the shine along its top */
        return clampi(b, 0, 11);
    }
    case S_CROSS: {
        float dx = x - p->cx, dy = y - p->cy, a = p->hy;
        /* an arm pressed: lit */
        int arm = -1;
        if (dy < -a) arm = MAP_UP;
        else if (dy > a) arm = MAP_DOWN;
        else if (dx < -a) arm = MAP_LEFT;
        else if (dx > a) arm = MAP_RIGHT;
        if (arm >= 0 && (lit >> arm & 1)) *mat = M_LIT;
        int b = 2;
        if (depth < 2.5f) b += (int)roundf(edge_light(p, x, y) * 4 * (1 - depth / 2.5f));
        /* the dimple in the middle */
        float rc = sqrtf(dx * dx + dy * dy);
        if (rc < 6) b = rc < 4.5f ? 1 + (int)((dx + dy) * 0.3f) : b + 2;
        /* an arrow on each arm, pointing out, a step lighter */
        if (arm >= 0) {
            float u, v;   /* along the arm (outward), across it */
            if (arm == MAP_UP) u = -dy, v = dx;
            else if (arm == MAP_DOWN) u = dy, v = dx;
            else if (arm == MAP_LEFT) u = -dx, v = dy;
            else u = dx, v = dy;
            float tip = p->hx - 7, base = tip - 6;
            if (u > base && u < tip && fabsf(v) < (tip - u) * 0.8f) b += 2;
        }
        return clampi(b, 0, 11);
    }
    }
    return 6;
}

/* the chosen button's glow: a yellow line round its silhouette and a halo
 * fading out from it, as a strength per pixel (padart_glow_alpha); the
 * controls page blends the picture's own colours with the yellow by it */
#define LINE_OFF 2.2f           /* the line's middle, out from the button's edge */
#define LINE_HALF 1.0f
#define HALO 7.0f

/* the signed distance from the chosen button's own edge (a D-pad arm: the
 * arm's box, open towards the cross's middle); a big number: far away */
static float sel_dist(int sel, float x, float y) {
    if (sel < 0) return 1e9f;
    float d;
    if (sel >= MAP_UP && sel <= MAP_RIGHT) {
        static const float ox[4] = {0, 0, -24.5f, 24.5f}, oy[4] = {-24.5f, 24.5f, 0, 0};
        int k = sel - MAP_UP;
        bool vert = k < 2;
        if (fabsf(x - DCX) < 14 && fabsf(y - DCY) < 14) return 1e9f;   /* open at the cross's middle */
        d = sd_box(x - DCX - ox[k], y - DCY - oy[k], vert ? 14 : 10.5f, vert ? 10.5f : 14, 2);
    } else {
        const prim_t *p = NULL;
        for (int i = 0; i < N_PRIMS && !p; i++)
            if (scene[i].target == sel) p = &scene[i];
        if (!p) return 1e9f;
        d = sd(p, x, y);
    }
    return d;
}

float padart_glow_alpha(int sel, int px, int py, float k) {
    float d = sel_dist(sel, px + 0.5f, py + 0.5f);
    float e = fabsf(d - LINE_OFF) - LINE_HALF;   /* out from the line */
    if (e <= 0) return 1;                         /* the line */
    if (e < 1 && d < LINE_OFF) return 1 - e;      /* its soft inner edge */
    if (d < LINE_OFF || e >= HALO) return 0;      /* the halo goes outwards only */
    float f = 1 - e / HALO;                       /* 1 at the line .. 0 at its end */
    float a = f * sqrtf(f) * (0.5f + 0.5f * k);
    return e < 1 ? fmaxf(a, 1 - e) : a;           /* the line's outer edge, soft */
}

void padart_render(uint8_t *buf, uint32_t lit, int x0, int y0, int w, int h) {
    for (int py = y0; py < y0 + h && py < PADART_H; py++)
        for (int px = x0; px < x0 + w && px < PADART_W; px++) {
            float x = px + 0.5f, y = py + 0.5f;
            uint8_t out = C_BG;   /* the page around the shell */
            for (int i = N_PRIMS - 1; i >= 0; i--) {
                const prim_t *p = &scene[i];
                float d = sd(p, x, y);
                float cover = 0.5f - d;
                if (cover <= 0.1f) continue;
                int mat = p->mat;
                if (p->target >= 0 && (lit >> p->target & 1)) mat = M_LIT;
                int lev;
                if (cover < 0.9f) {
                    lev = clampi((int)(cover * 4.4f), 0, 3);   /* the edge: blended with what is under it */
                } else {
                    lev = 4 + shade(p, x, y, d, lit, &mat);
                }
                out = (uint8_t)(ART_BASE + mat * 16 + lev);
                break;
            }
            buf[py * PADART_W + px] = out;
        }
}

void padart_rect(int target, int *x, int *y, int *w, int *h) {
    float cx, cy, hx, hy;
    switch (target) {
    case MAP_A: cx = AX, cy = AY, hx = hy = 26; break;
    case MAP_B: cx = BX, cy = BY, hx = hy = 26; break;
    case MAP_X: cx = XX, cy = XY, hx = hy = 26; break;
    case MAP_Y: cx = YX, cy = YY, hx = hy = 26; break;
    case MAP_SELECT: cx = SEX, cy = STY, hx = 24, hy = 17; break;
    case MAP_START: cx = STX, cy = STY, hx = 24, hy = 17; break;
    case MAP_L: cx = LX, cy = SHY, hx = 57, hy = 21; break;
    case MAP_R: cx = RX, cy = SHY, hx = 57, hy = 21; break;
    default: cx = DCX, cy = DCY, hx = hy = 47; break;   /* the D-pad, whole */
    }
    *x = (int)(cx - hx), *y = (int)(cy - hy), *w = (int)(2 * hx) + 2, *h = (int)(2 * hy) + 2;
    if (*x < 0) *w += *x, *x = 0;
    if (*y < 0) *h += *y, *y = 0;
}

void padart_labels(int ox, int oy) {
    static const uint8_t accent[PIX_H] = {C_ACCENT, C_ACCENT, C_ACCENT, C_ACCENT, C_ACCENT, C_ACCENT, C_ACCENT};
    static const uint8_t ink[PIX_H] = {C_GREY_DARK, C_GREY_DARK, C_GREY_DARK, C_GREY_DARK, C_GREY_DARK, C_GREY_DARK,
                                       C_GREY_DARK};
    pix_draw_center(ox + 186, oy + 62, "SNES", 2, 0, accent, -1);
    pix_draw_center(ox + (int)SEX, oy + (int)STY + 14, "SELECT", 1, 0, ink, -1);
    pix_draw_center(ox + (int)STX, oy + (int)STY + 14, "START", 1, 0, ink, -1);
    pix_draw(ox + (int)AX + 14, oy + (int)AY + 12, "A", 1, 0, ink, -1);
    pix_draw(ox + (int)BX + 14, oy + (int)BY + 8, "B", 1, 0, ink, -1);
    pix_draw(ox + (int)XX + 14, oy + (int)XY - 16, "X", 1, 0, ink, -1);
    pix_draw(ox + (int)YX - 20, oy + (int)YY + 12, "Y", 1, 0, ink, -1);
    pix_draw_center(ox + (int)LX, oy + (int)SHY - 13, "L", 1, 0, ink, -1);
    pix_draw_center(ox + (int)RX, oy + (int)SHY - 13, "R", 1, 0, ink, -1);
}
