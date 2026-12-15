/*
 * frank-snes — the 640x480 arena (snes_video.h): the menus' frame buffer, or
 * while a game runs its two frames, the renderer's depth buffers and the
 * SPC700's 64 KB of RAM.
 * Laid out here, not in C, so the order is fixed: only the APU RAM is the
 * game's state (put aside in PSRAM around the menus); the frames and the
 * depth buffers are made again every frame.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
    .section .bss.snes_arena, "aw", %nobits
    .balign 8
    .global snes_arena, snes_frame0, snes_frame1, snes_zbuf, snes_subzbuf, snes_game_mem, snes_aram
    .global snes_game_mem_end, snes_arena_end, snes_echo_buf, snes_mix
snes_arena:
snes_frame0:  .space 256 * 224
snes_frame1:  .space 256 * 224
snes_zbuf:    .space 256 * 224    /* GFX.ZBuffer */
snes_subzbuf: .space 256 * 224    /* GFX.SubZBuffer */
snes_game_mem:                    /* from here: put aside around the menus */
snes_aram:    .space 0x10000      /* IAPU.RAM (src/snes9x/apu.c) */
snes_game_mem_end:
                                  /* made anew every frame: */
snes_echo_buf: .space 2133 * 4    /* soundux's EchoBuffer (SNES_ARENA_ECHO) */
    .balign 4
snes_mix:     .space 1066 * 2     /* the frame's mono samples (main.c) */
snes_arena_free:
    .space 640 * 480 - (snes_arena_free - snes_arena)
snes_arena_end:
