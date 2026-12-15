/* This file is part of Snes9x. See LICENSE file. */

#ifndef _TILE_H_
#define _TILE_H_

#ifdef FRANK_SNES_PROFILE
#include "frank_snes_profile.h"
#define FRANK_SNES_TILE_CONVERT_PROF() frank_snes_prof_inc_tile_convert()
#else
#define FRANK_SNES_TILE_CONVERT_PROF() do { } while (0)
#endif

/* Forward declare 8-pixel row functions for PICO builds */
#if PICO_ON_DEVICE
extern void WRITE_8PIXELS16_OPAQUE_ROW_asm(int32_t Offset, uint8_t* Pixels, uint16_t* ScreenColors);
extern void WRITE_8PIXELS16_FLIPPED_OPAQUE_ROW_asm(int32_t Offset, uint8_t* Pixels, uint16_t* ScreenColors);

/* Full tile renderers - process all LineCount rows in one call */
extern void DrawTile16_Normal_asm(uint8_t* pCache, int32_t Offset, uint16_t* ScreenColors, 
                                   uint32_t StartLine, uint32_t LineCount);
extern void DrawTile16_FlipH_asm(uint8_t* pCache, int32_t Offset, uint16_t* ScreenColors,
                                  uint32_t StartLine, uint32_t LineCount);
extern void DrawTile16_VFlip_asm(uint8_t* pCache, int32_t Offset, uint16_t* ScreenColors,
                                  uint32_t StartLine, uint32_t LineCount);
extern void DrawTile16_FlipHV_asm(uint8_t* pCache, int32_t Offset, uint16_t* ScreenColors,
                                   uint32_t StartLine, uint32_t LineCount);

/* 4bpp tile conversion in assembly */
extern uint8_t ConvertTile4bpp_asm(uint8_t* pCache, uint32_t TileAddr);
#endif

#define TILE_PREAMBLE_VARS() \
    uint32_t l; \
    uint16_t *ScreenColors; \
    uint8_t *pCache; \
    uint32_t TileNumber; \
   uint32_t TileAddr; \
   bool TileOpaque

#define TILE_PREAMBLE_CODE() \
    TileAddr = BGC.TileAddress + ((Tile & 0x3ff) << BGC.TileShift); \
    if ((Tile & 0x1ff) >= 256) \
       TileAddr += BGC.NameSelect; \
    TileAddr &= 0xffff; \
    pCache = &BGC.Buffer[(TileNumber = (TileAddr >> BGC.TileShift)) << 6]; \
    if ((BGC.Buffered [TileNumber] & 0x1f) != (0x10|BGC.Depth)) \
    { \
      FRANK_SNES_TILE_CONVERT_PROF(); \
      BGC.Buffered[TileNumber] = ConvertTile (pCache, TileAddr); \
    } \
    TileOpaque = (BGC.Buffered[TileNumber] & 0x20) != 0; \
    if ((BGC.Buffered [TileNumber] & 0x1f) == BLANK_TILE) \
       return; \
    if (BGC.DirectColourMode) \
       ScreenColors = &IPPU.DirectColors [((Tile >> 10) & BGC.PaletteMask) << 8]; \
    else \
       ScreenColors = &IPPU.ScreenColors [(((Tile >> 10) & BGC.PaletteMask) << BGC.PaletteShift) + BGC.StartPalette]

#define RENDER_TILE(NORMAL, FLIPPED, N) \
    switch (Tile & (V_FLIP | H_FLIP)) \
    { \
    case 0: \
       bp = pCache + StartLine; \
       for (l = LineCount; l != 0; l--, bp += 8, Offset += GFX.PPL) \
       { \
          NORMAL (Offset, bp, ScreenColors); \
          NORMAL (Offset + N, bp + 4, ScreenColors); \
       } \
       break; \
    case H_FLIP: \
       bp = pCache + StartLine; \
       for (l = LineCount; l != 0; l--, bp += 8, Offset += GFX.PPL) \
       { \
          FLIPPED (Offset, bp + 4, ScreenColors); \
          FLIPPED (Offset + N, bp, ScreenColors); \
       } \
       break; \
    case H_FLIP | V_FLIP: \
       bp = pCache + 56 - StartLine; \
       for (l = LineCount; l != 0; l--, bp -= 8, Offset += GFX.PPL) \
       { \
          FLIPPED (Offset, bp + 4, ScreenColors); \
          FLIPPED (Offset + N, bp, ScreenColors); \
       } \
       break; \
    case V_FLIP: \
       bp = pCache + 56 - StartLine; \
       for (l = LineCount; l != 0; l--, bp -= 8, Offset += GFX.PPL) \
       { \
          NORMAL (Offset, bp, ScreenColors); \
          NORMAL (Offset + N, bp + 4, ScreenColors); \
       } \
       break; \
    default: \
       break; \
    }

/* Optimized version for opaque tiles - skips the pixel==0 transparency check */
#define RENDER_TILE_OPAQUE(NORMAL, FLIPPED, NORMAL_OPAQUE, FLIPPED_OPAQUE, N) \
    if (TileOpaque) { \
       switch (Tile & (V_FLIP | H_FLIP)) \
       { \
       case 0: \
          bp = pCache + StartLine; \
          for (l = LineCount; l != 0; l--, bp += 8, Offset += GFX.PPL) \
          { \
             NORMAL_OPAQUE (Offset, bp, ScreenColors); \
             NORMAL_OPAQUE (Offset + N, bp + 4, ScreenColors); \
          } \
          break; \
       case H_FLIP: \
          bp = pCache + StartLine; \
          for (l = LineCount; l != 0; l--, bp += 8, Offset += GFX.PPL) \
          { \
             FLIPPED_OPAQUE (Offset, bp + 4, ScreenColors); \
             FLIPPED_OPAQUE (Offset + N, bp, ScreenColors); \
          } \
          break; \
       case H_FLIP | V_FLIP: \
          bp = pCache + 56 - StartLine; \
          for (l = LineCount; l != 0; l--, bp -= 8, Offset += GFX.PPL) \
          { \
             FLIPPED_OPAQUE (Offset, bp + 4, ScreenColors); \
             FLIPPED_OPAQUE (Offset + N, bp, ScreenColors); \
          } \
          break; \
       case V_FLIP: \
          bp = pCache + 56 - StartLine; \
          for (l = LineCount; l != 0; l--, bp -= 8, Offset += GFX.PPL) \
          { \
             NORMAL_OPAQUE (Offset, bp, ScreenColors); \
             NORMAL_OPAQUE (Offset + N, bp + 4, ScreenColors); \
          } \
          break; \
       default: \
          break; \
       } \
    } else { \
       RENDER_TILE(NORMAL, FLIPPED, N) \
    }

/* 
 * RENDER_TILE_OPAQUE_8PIX - Uses 8-pixel row functions to reduce call overhead
 * For PICO builds only. Handles full tile row in single function call.
 * This version requires N == 4 (standard 8-pixel tiles).
 */
#if PICO_ON_DEVICE
#define RENDER_TILE_OPAQUE_8PIX(NORMAL, FLIPPED, NORMAL_OPAQUE, FLIPPED_OPAQUE, N) \
    if (TileOpaque) { \
       switch (Tile & (V_FLIP | H_FLIP)) \
       { \
       case 0: \
          bp = pCache + StartLine; \
          for (l = LineCount; l != 0; l--, bp += 8, Offset += GFX.PPL) \
          { \
             WRITE_8PIXELS16_OPAQUE_ROW_asm(Offset, bp, ScreenColors); \
          } \
          break; \
       case H_FLIP: \
          bp = pCache + StartLine; \
          for (l = LineCount; l != 0; l--, bp += 8, Offset += GFX.PPL) \
          { \
             WRITE_8PIXELS16_FLIPPED_OPAQUE_ROW_asm(Offset, bp, ScreenColors); \
          } \
          break; \
       case H_FLIP | V_FLIP: \
          bp = pCache + 56 - StartLine; \
          for (l = LineCount; l != 0; l--, bp -= 8, Offset += GFX.PPL) \
          { \
             WRITE_8PIXELS16_FLIPPED_OPAQUE_ROW_asm(Offset, bp, ScreenColors); \
          } \
          break; \
       case V_FLIP: \
          bp = pCache + 56 - StartLine; \
          for (l = LineCount; l != 0; l--, bp -= 8, Offset += GFX.PPL) \
          { \
             WRITE_8PIXELS16_OPAQUE_ROW_asm(Offset, bp, ScreenColors); \
          } \
          break; \
       default: \
          break; \
       } \
    } else { \
       RENDER_TILE(NORMAL, FLIPPED, N) \
    }
#else
/* Non-PICO builds use the standard version */
#define RENDER_TILE_OPAQUE_8PIX(NORMAL, FLIPPED, NORMAL_OPAQUE, FLIPPED_OPAQUE, N) \
    RENDER_TILE_OPAQUE(NORMAL, FLIPPED, NORMAL_OPAQUE, FLIPPED_OPAQUE, N)
#endif

/*
 * RENDER_TILE_FULL_ASM - Most optimized tile render for PICO
 * Uses DrawTile16_*_asm which processes ALL rows in a single call.
 * 
 * V_FLIP cases use dedicated _VFlip/_FlipHV variants that decrement row pointer.
 */
#if PICO_ON_DEVICE
#define RENDER_TILE_FULL_ASM() \
    if (TileOpaque) { \
       switch (Tile & (V_FLIP | H_FLIP)) \
       { \
       case 0: \
          DrawTile16_Normal_asm(pCache, Offset, ScreenColors, StartLine, LineCount); \
          break; \
       case H_FLIP: \
          DrawTile16_FlipH_asm(pCache, Offset, ScreenColors, StartLine, LineCount); \
          break; \
       case H_FLIP | V_FLIP: \
          DrawTile16_FlipHV_asm(pCache, Offset, ScreenColors, 56 - StartLine, LineCount); \
          break; \
       case V_FLIP: \
          DrawTile16_VFlip_asm(pCache, Offset, ScreenColors, 56 - StartLine, LineCount); \
          break; \
       default: \
          break; \
       } \
    } else { \
       RENDER_TILE(WRITE_4PIXELS16, WRITE_4PIXELS16_FLIPPED, 4) \
    }
#endif

#define TILE_CLIP_PREAMBLE_VARS() \
    uint32_t d1; \
    uint32_t d2

#define TILE_CLIP_PREAMBLE_CODE() \
    if (StartPixel < 4) \
    { \
       d1 = HeadMask [StartPixel]; \
       if (StartPixel + Width < 4) \
          d1 &= TailMask [StartPixel + Width]; \
    } \
    else \
       d1 = 0; \
    if (StartPixel + Width > 4) \
    { \
       if (StartPixel > 4) \
          d2 = HeadMask [StartPixel - 4]; \
       else \
          d2 = 0xffffffff; \
       d2 &= TailMask [(StartPixel + Width - 4)]; \
    } \
    else \
       d2 = 0

#define RENDER_CLIPPED_TILE_VARS() \
    uint32_t dd

#define RENDER_CLIPPED_TILE_CODE(NORMAL, FLIPPED, N) \
    switch (Tile & (V_FLIP | H_FLIP)) \
    { \
    case 0: \
       bp = pCache + StartLine; \
       for (l = LineCount; l != 0; l--, bp += 8, Offset += GFX.PPL) \
       { \
          /* This is perfectly OK, regardless of endianness. The tiles are \
           * cached in leftmost-endian order (when not horiz flipped) by \
           * the ConvertTile function. */ \
          if ((dd = (*(uint32_t *) bp) & d1)) \
             NORMAL (Offset, (uint8_t *) &dd, ScreenColors); \
          if ((dd = (*(uint32_t *) (bp + 4)) & d2)) \
             NORMAL (Offset + N, (uint8_t *) &dd, ScreenColors); \
       } \
       break; \
    case H_FLIP: \
       bp = pCache + StartLine; \
       SWAP_DWORD (d1); \
       SWAP_DWORD (d2); \
       for (l = LineCount; l != 0; l--, bp += 8, Offset += GFX.PPL) \
       { \
          if ((dd = *(uint32_t *) (bp + 4) & d1)) \
             FLIPPED (Offset, (uint8_t *) &dd, ScreenColors); \
          if ((dd = *(uint32_t *) bp & d2)) \
             FLIPPED (Offset + N, (uint8_t *) &dd, ScreenColors); \
       } \
       break; \
    case H_FLIP | V_FLIP: \
       bp = pCache + 56 - StartLine; \
       SWAP_DWORD (d1); \
       SWAP_DWORD (d2); \
       for (l = LineCount; l != 0; l--, bp -= 8, Offset += GFX.PPL) \
       { \
          if ((dd = *(uint32_t *) (bp + 4) & d1)) \
             FLIPPED (Offset, (uint8_t *) &dd, ScreenColors); \
          if ((dd = *(uint32_t *) bp & d2)) \
             FLIPPED (Offset + N, (uint8_t *) &dd, ScreenColors); \
       } \
       break; \
    case V_FLIP: \
       bp = pCache + 56 - StartLine; \
       for (l = LineCount; l != 0; l--, bp -= 8, Offset += GFX.PPL) \
       { \
          if ((dd = (*(uint32_t *) bp) & d1)) \
             NORMAL (Offset, (uint8_t *) &dd, ScreenColors); \
          if ((dd = (*(uint32_t *) (bp + 4)) & d2)) \
             NORMAL (Offset + N, (uint8_t *) &dd, ScreenColors); \
       } \
       break; \
    default: \
       break; \
    }

#define RENDER_TILE_LARGE(PIXEL, FUNCTION) \
    switch (Tile & (V_FLIP | H_FLIP)) \
    { \
    case H_FLIP: \
       StartPixel = 7 - StartPixel; \
       /* fallthrough for no-flip case - above was a horizontal flip */ \
    case 0: \
       if((pixel = pCache[StartLine + StartPixel])) \
       { \
          pixel = PIXEL; \
          for (l = LineCount; l != 0; l--, sp += GFX.PPL, Depth += GFX.PPL) \
          { \
             int32_t z; \
             for (z = Pixels - 1; z >= 0; z--) \
             { \
                if (GFX.Z1 > Depth [z]) \
                { \
                   sp [z] = FUNCTION(sp + z, pixel); \
                   Depth [z] = GFX.Z2; \
                }\
             } \
          } \
       } \
       break; \
    case H_FLIP | V_FLIP: \
       StartPixel = 7 - StartPixel; \
       /* fallthrough for V_FLIP-only case - above was a horizontal flip */ \
    case V_FLIP: \
       if((pixel = pCache[56 - StartLine + StartPixel])) \
       { \
          pixel = PIXEL; \
          for (l = LineCount; l != 0; l--, sp += GFX.PPL, Depth += GFX.PPL) \
          { \
             int32_t z; \
             for (z = Pixels - 1; z >= 0; z--) \
             { \
                if (GFX.Z1 > Depth [z]) \
                { \
                   sp [z] = FUNCTION(sp + z, pixel); \
                   Depth [z] = GFX.Z2; \
                }\
             } \
          } \
       } \
       break; \
    default: \
       break; \
    }

#define RENDER_TILE_LARGE_HALFWIDTH(PIXEL, FUNCTION) \
    switch (Tile & (V_FLIP | H_FLIP)) \
    { \
    case H_FLIP: \
       StartPixel = 7 - StartPixel; \
       /* fallthrough for no-flip case - above was a horizontal flip */ \
    case 0: \
       if((pixel = pCache[StartLine + StartPixel])) \
       { \
          pixel = PIXEL; \
          for (l = LineCount; l != 0; l--, sp += GFX.PPL, Depth += GFX.PPL) \
          { \
             int32_t z; \
             for (z = Pixels - 2; z >= 0; z -= 2) \
             { \
                if (GFX.Z1 > Depth [z]) \
                { \
                   sp [z >> 1] = FUNCTION(sp + z, pixel); \
                   Depth [z >> 1] = GFX.Z2; \
                } \
             } \
          } \
       } \
       break; \
    case H_FLIP | V_FLIP: \
       StartPixel = 7 - StartPixel; \
       /* fallthrough for V_FLIP-only case - above was a horizontal flip */ \
    case V_FLIP: \
       if((pixel = pCache[56 - StartLine + StartPixel])) \
       { \
          pixel = PIXEL; \
          for (l = LineCount; l != 0; l--, sp += GFX.PPL, Depth += GFX.PPL) \
          { \
             int32_t z; \
             for (z = Pixels - 2; z >= 0; z -= 2) \
             { \
                if (GFX.Z1 > Depth [z]) \
                { \
                   sp [z >> 1] = FUNCTION(sp + z, pixel); \
                   Depth [z >> 1] = GFX.Z2; \
                } \
             } \
          } \
       } \
       break; \
    default: \
       break; \
    }
#endif
