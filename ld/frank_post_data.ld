/* frank-snes: frank-sdk's frank_post_data.ld (after .data and .tdata, loaded
 * from flash with them by crt0): the core's drawing, window, SuperFX and 65C816 opcode code in
 * SRAM, on its own. Nothing of it runs in the menus, and PIO HDMI's 640x480
 * needs 27 KB of tables there: they are lent it, and the code is loaded again
 * from its copy in flash afterwards (src/snes_video.c), as in frank-msx.
 * SPDX-License-Identifier: GPL-3.0-or-later */
    /* the gap to an 8-byte start belongs to a section, so that flash has it too:
     * crt0 copies .data and this in one go */
    .emu_text : ALIGN(4) SUBALIGN(4) {
        . = ALIGN(4);
        __emu_text_start__ = .;
        *(.emu_text*)
        . = ALIGN(4);
        __emu_text_end__ = .;
    } > RAM AT> FLASH
    __emu_text_load__ = LOADADDR(.emu_text);
