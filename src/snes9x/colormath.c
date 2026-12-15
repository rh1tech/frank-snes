/*
 * Color math for palette-indexed transparency
 * See colormath.h for design overview.
 */
#include "colormath.h"
#include "ppu.h"
#include <limits.h>
#include <string.h>
#include "pico/time.h"

/* the blends, per pixel of colour math: in RAM (frank-snes) */
#if defined(PICO_ON_DEVICE) && defined(SNES_SRAM_TIGHT)
#define CM_HOT __attribute__((hot, section(".time_critical.colormath")))
#else
#define CM_HOT
#endif

bool colormath_dirty = true;

/*
 * 8x8x8 coarse grid: for each quantized RGB cell, stores the palette index
 * whose brightness-adjusted color is nearest to the cell center.
 * Grid index = (r>>2) | ((g>>2)<<3) | ((b>>2)<<6), where r/g/b are 5-bit.
 *
 * frank-snes: built on core 1. A palette change (S9xFixColourBrightness)
 * posts the palette (colormath_post); core 1's idle loop builds the grid
 * into the buffer not in use and swaps it in (colormath_core1_poll). The
 * renderer, when it needs the grid (colormath_rebuild), waits for the
 * newest palette's grid, or builds it itself when core 1 does not. A
 * palette posted again unchanged costs nothing. Measured on Mortal Kombat
 * 3's fight: the brute-force rebuild on core 0 was 18% of its time.
 */
static uint8_t grids[3][512];                    /* core 1's two, core 0's own */
static uint8_t *volatile nearest_grid = grids[0];
volatile uint32_t colormath_version = 1;   /* the palette's (IPPU.Red ...) and the grid's */


#ifdef COLORMATH_CORE1
static struct { uint8_t r[256], g[256], b[256]; } req_pal;   /* the newest palette posted */
static volatile uint32_t req_seq;                /* odd while core 0 writes req_pal */
static volatile uint32_t req_gen, done_gen;      /* posted, built */
static volatile bool core1_on;                   /* core 1 polls */
#endif

/* the grid for palette r/g/b into out: each cell's nearest colour, the
 * palette's repeated colours tried once */
static void build_grid(uint8_t *out, const uint8_t *pr, const uint8_t *pg, const uint8_t *pb)
{
   uint32_t col[256];                            /* r | g << 8 | b << 16 */
   uint8_t idx[256];
   int n = 0;
   for (int i = 0; i < 256; i++) {
      const uint32_t c = pr[i] | (uint32_t)pg[i] << 8 | (uint32_t)pb[i] << 16;
      int k = 0;
      while (k < n && col[k] != c) k++;          /* (usually a few dozen distinct) */
      if (k == n) col[n] = c, idx[n++] = (uint8_t)i;
   }
   for (int cell = 0; cell < 512; cell++) {
      /* Cell center in 5-bit space (each cell spans 4 levels, center at +2) */
      const int cr = ((cell & 7) << 2) + 2;
      const int cg = (((cell >> 3) & 7) << 2) + 2;
      const int cb = (((cell >> 6) & 7) << 2) + 2;
      int best_dist = INT_MAX;
      uint8_t best_idx = 0;
      for (int k = 0; k < n; k++) {
         const int dr = cr - (int)(col[k] & 0xff);
         const int dg = cg - (int)(col[k] >> 8 & 0xff);
         const int db = cb - (int)(col[k] >> 16);
         const int dist = dr * dr + dg * dg + db * db;
         if (dist < best_dist) {
            best_dist = dist;
            best_idx = idx[k];
            if (dist == 0) break;
         }
      }
      out[cell] = best_idx;
   }
}

#ifdef COLORMATH_CORE1
/* core 0, at a palette change: the palette to core 1 */
void colormath_post(void)
{
   req_seq++;                                    /* odd: being written */
   __asm volatile ("dmb" ::: "memory");
   memcpy(req_pal.r, IPPU.Red, 256);
   memcpy(req_pal.g, IPPU.Green, 256);
   memcpy(req_pal.b, IPPU.Blue, 256);
   __asm volatile ("dmb" ::: "memory");
   req_seq++;
   req_gen++;
   colormath_dirty = true;
}

/* core 1, between its interrupts: the newest palette's grid */
void colormath_core1_poll(void)
{
   static uint8_t built_r[256], built_g[256], built_b[256];   /* the palette built_grid is for */
   static uint8_t *built_grid;
   core1_on = true;
   const uint32_t gen = req_gen;
   if (gen == done_gen) return;
   uint32_t s0 = req_seq;
   if (s0 & 1) return;                            /* being written: the next pass */
   __asm volatile ("dmb" ::: "memory");
   const bool same = built_grid && !memcmp(req_pal.r, built_r, 256) && !memcmp(req_pal.g, built_g, 256) &&
                     !memcmp(req_pal.b, built_b, 256);
   if (!same) {
      /* a consistent copy: none of core 0's writes in the middle of it */
      memcpy(built_r, req_pal.r, 256);
      memcpy(built_g, req_pal.g, 256);
      memcpy(built_b, req_pal.b, 256);
      __asm volatile ("dmb" ::: "memory");
      if (req_seq != s0) {
         built_grid = NULL;
         return;
      }
      uint8_t *out = nearest_grid == grids[0] ? grids[1] : grids[0];
      build_grid(out, built_r, built_g, built_b);
      built_grid = out;
      colormath_version = (colormath_version + 1) & 0xffff;
   } else {
      __asm volatile ("dmb" ::: "memory");
      if (req_seq != s0) return;
   }
   if (req_gen != gen) return;                    /* a newer palette came meanwhile: that one next */
   __asm volatile ("dmb" ::: "memory");
   if (nearest_grid != built_grid)
   {
      nearest_grid = built_grid;                  /* (the same palette again: its grid back) */
      colormath_version = (colormath_version + 1) & 0xffff;
   }
   done_gen = gen;
}
#endif

void colormath_rebuild(void)
{
#ifdef COLORMATH_CORE1
   /* core 1's grid for the newest palette (a few ms at most), else our own */
   if (core1_on) {
      const uint32_t t0 = time_us_32();
      while (done_gen != req_gen && time_us_32() - t0 < 4000) {}
      if (done_gen == req_gen) {
         colormath_dirty = false;
         return;
      }
   }
#endif
   build_grid(grids[2], IPPU.Red, IPPU.Green, IPPU.Blue);
   nearest_grid = grids[2];
   colormath_version = (colormath_version + 1) & 0xffff;
   colormath_dirty = false;
}

static inline uint8_t lookup_nearest(int r, int g, int b)
{
   /* Clamp to 0-31 range */
   if (r < 0) r = 0; else if (r > 31) r = 31;
   if (g < 0) g = 0; else if (g > 31) g = 31;
   if (b < 0) b = 0; else if (b > 31) b = 31;
   return nearest_grid[(r >> 2) | ((g >> 2) << 3) | ((b >> 2) << 6)];
}

CM_HOT uint8_t colormath_nearest(uint16_t rgb15)
{
   return lookup_nearest(rgb15 & 0x1F, (rgb15 >> 5) & 0x1F, (rgb15 >> 10) & 0x1F);
}

CM_HOT uint8_t colormath_add(uint8_t main_idx, uint8_t sub_idx)
{
   int r = IPPU.Red[main_idx]   + IPPU.Red[sub_idx];
   int g = IPPU.Green[main_idx] + IPPU.Green[sub_idx];
   int b = IPPU.Blue[main_idx]  + IPPU.Blue[sub_idx];
   return lookup_nearest(r, g, b);  /* lookup_nearest clamps to 31 */
}

CM_HOT uint8_t colormath_add_half(uint8_t main_idx, uint8_t sub_idx)
{
   int r = (IPPU.Red[main_idx]   + IPPU.Red[sub_idx])   >> 1;
   int g = (IPPU.Green[main_idx] + IPPU.Green[sub_idx]) >> 1;
   int b = (IPPU.Blue[main_idx]  + IPPU.Blue[sub_idx])  >> 1;
   return lookup_nearest(r, g, b);
}

CM_HOT uint8_t colormath_sub(uint8_t main_idx, uint8_t sub_idx)
{
   int r = IPPU.Red[main_idx]   - IPPU.Red[sub_idx];
   int g = IPPU.Green[main_idx] - IPPU.Green[sub_idx];
   int b = IPPU.Blue[main_idx]  - IPPU.Blue[sub_idx];
   return lookup_nearest(r, g, b);  /* lookup_nearest clamps to 0 */
}

CM_HOT uint8_t colormath_sub_half(uint8_t main_idx, uint8_t sub_idx)
{
   int r = (IPPU.Red[main_idx]   - IPPU.Red[sub_idx]);   if (r < 0) r = 0; r >>= 1;
   int g = (IPPU.Green[main_idx] - IPPU.Green[sub_idx]); if (g < 0) g = 0; g >>= 1;
   int b = (IPPU.Blue[main_idx]  - IPPU.Blue[sub_idx]);  if (b < 0) b = 0; b >>= 1;
   return lookup_nearest(r, g, b);
}

/* The fixed colour's blends as tables (frank-snes): a game blends with one
 * fixed colour for a frame or longer, so each blend is worked out for the
 * 256 palette entries once, when the fixed colour or the palette changes,
 * and a pixel is a load (Mortal Kombat's fight: these were 8% of core 0's
 * time, a call and the arithmetic per pixel). The key goes in after the
 * table: two cores that both find it stale write the same bytes. */
colormath_fix_t colormath_fix_tabs[4];

static int fix_one(int k, int c, int f)
{
   int v = k == FIX_ADD || k == FIX_ADD_HALF ? c + f : c - f;
   if (v < 0) v = 0;
   return k == FIX_ADD_HALF || k == FIX_SUB_HALF ? v >> 1 : v;
}

const uint8_t *colormath_fix_build(int k, uint32_t key)
{
   const uint16_t fixed = (uint16_t)key;
   const int fr = fixed & 0x1F, fg = (fixed >> 5) & 0x1F, fb = (fixed >> 10) & 0x1F;
   for (int i = 0; i < 256; i++)
      colormath_fix_tabs[k].tab[i] = lookup_nearest(fix_one(k, IPPU.Red[i], fr), fix_one(k, IPPU.Green[i], fg),
                                                    fix_one(k, IPPU.Blue[i], fb));
   __asm volatile ("dmb" ::: "memory");
   colormath_fix_tabs[k].key = key;
   return colormath_fix_tabs[k].tab;
}

static inline const uint8_t *fix_table(int k, uint16_t fixed)
{
   return colormath_fixed_table(k, fixed);
}

CM_HOT uint8_t colormath_fixed_add(uint8_t main_idx, uint16_t fixed_rgb15)
{
   return fix_table(FIX_ADD, fixed_rgb15)[main_idx];
}

CM_HOT uint8_t colormath_fixed_add_half(uint8_t main_idx, uint16_t fixed_rgb15)
{
   return fix_table(FIX_ADD_HALF, fixed_rgb15)[main_idx];
}

CM_HOT uint8_t colormath_fixed_sub(uint8_t main_idx, uint16_t fixed_rgb15)
{
   return fix_table(FIX_SUB, fixed_rgb15)[main_idx];
}

CM_HOT uint8_t colormath_fixed_sub_half(uint8_t main_idx, uint16_t fixed_rgb15)
{
   return fix_table(FIX_SUB_HALF, fixed_rgb15)[main_idx];
}
