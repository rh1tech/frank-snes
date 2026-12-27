<a href="https://frank2350.com/"><img src="https://raw.githubusercontent.com/rh1tech/frank/master/.github/frank-banner.svg" alt="FRANK: small boards that run old computers and consoles. frank2350.com, rh1.tech, by Mikhail Matveev" width="100%"></a>

<p align="center"><a href="https://frank2350.com/"><b>frank2350.com</b></a> · <a href="https://frank2350.com/firmware">All firmware</a> · <a href="https://rh1.tech/">rh1.tech</a></p>

# frank-snes

A Super Nintendo emulator for the RP2350 boards with 8 MB of PSRAM: Snes9x (the
1.43-era core, with its ARM assembly) as murmsnes, frank-snes v1, had it, on the
menus of frank-nes in the SNES's violet. HDMI (HSTX or PIO) at 640×480, sound
over HDMI or the board's own output, NES/SNES pads, USB pads and keyboards, the
games on an SD card. The board code is
[frank-sdk](https://github.com/rh1tech/frank-sdk) (the `frank-sdk` submodule).

frank-snes v2 is a rewrite of the firmware around the same emulation core; v1
(murmsnes) is kept on the `v1-archive` branch, with its releases.

Images are `<target>_frank-snes_A_BB.uf2` for HDMI, `<target>_frank-snes_vga_A_BB.uf2` and
`<target>_frank-snes_composite_A_BB.uf2` for the other outputs. "Tested": run on the board, the others built
from this repository only.

| Board | Target | Outputs | Status |
|---|---|---|---|
| FRANK M2 (Murmulator 2.0 pinout), FRANK PGA rev A | `M2` | HDMI, VGA, composite | HDMI tested; the others build |
| FRANK PGA rev B | `PB` | HDMI, VGA | builds, not run yet |
| Murmulator 1.x with a Pico 2 | `M1` | HDMI (PIO), VGA, composite | builds, not run yet |
| Waveshare RP2350-PiZero | `Z0` | HDMI (PIO) | tested |
| Olimex PICO-PC with a Pico 2 | `OP` (was `PC`) | HDMI, VGA | builds, not run yet |
| Olimex RP2350pc | `OL` | HDMI | builds, not run yet |
| FRANK Next rev A / rev B | `NA`, `NB` | HDMI | builds, not run yet; the master alone, the sound slave not ported yet |
| FRANK Z0 | `FZ` | HDMI | builds, not run yet |
| FRANK Nano | `FN` | HDMI | builds, not run yet |
| Adafruit Fruit Jam | `AF` | | does not fit SRAM yet (6 KB over): no image |

| | |
|---|---|
| CPU | RP2350 at 504 MHz (1.65 V), both cores |
| Memory | 520 KB SRAM, 8 MB PSRAM (the ROM, the SNES's RAM and VRAM), 16 MB flash; the M2's PSRAM at 168 MHz, flash 126 MHz |
| Video | the SNES's 256×224 picture, 8-bit paletted, stretched to the width of 320×240 (4:3, no bars at the sides) shown 2×2 at 640×480@60; the menus in 640×480 |
| Sound | the S-DSP's eight voices mixed at 32040 Hz, resampled to 44.1 kHz for HDMI or the board's DAC (I2S, a codec, PWM) |
| Input | NES and SNES pads, USB pads (up to 4) and keyboards, PS/2 keyboards, a USB mouse (a PS/2 one too in a build with the console on USB) as the SNES mouse |
| Data | `.sfc` `.smc` `.fig` `.swc` up to 6 MB in `/snes/` on a FAT32/exFAT card |

Measured on the M2 in a fight, the game at full speed, frames shown on the
screen (`~C stat`):

| | fps |
|---|---|
| Mortal Kombat (USA), the shrine | 60.0 of 60 |
| Mortal Kombat 3 (Europe), the subway | 49.5 of 50 |

<p align="center">
  <img src="screenshots/welcome.png" width="45%" alt="The welcome screen" />
  <img src="screenshots/settings.png" width="45%" alt="The settings" />
</p>

## Installing

1. Copy `sdcard/` to the root of the card (`release/sdcard_A_BB.zip` of a
   release has it) and your games into `/snes`. Box art is not included:
   `tools/mkmeta.py` makes `metadata.bin` from a ScreenScraper download of
   your own.
2. Flash your board's `<board>_frank-snes_A_BB.uf2`: hold BOOTSEL, plug in,
   copy the UF2 to the drive.

`sdcard/README.md` has the card's layout: the settings, the save states, a
game's own settings (`/snes/overrides/`), the box art.

## Using it

The welcome screen, then the browser: folders and games on the left, the
chosen game's box art and facts on the right. In a game, **Select + Start**
(or F12, Esc, a pad's Home) opens the menu over the paused game: resume, save
and load states (four a game, each with its picture), reset, settings, quit.

**Settings**: *Picture* (frame skip, the CRT look: scanlines and an aperture
grille on HSTX boards, every colour kept; overscan, black and white),
*Layers* (BG1 to BG4, the sprites, transparency, HDMA), *Sound* (the output,
volume, echo, interpolation), *Controls* (which input plays as which player,
the SNES mouse's port, the button mapping, drawn on an SNES pad), *System*
(the CPU, PSRAM and flash clocks, the welcome screen). DEL held at power-on
brings the picture back to plain DVI, the sound to the board's output and the
clocks to their defaults.

The keyboard: the arrows, X (A), Z (B), S (X), A (Y), Q (L), W (R), Enter
(Start), Space (Select); all remappable.

## Building

Needs the Pico SDK 2.2.0 (`~/pico/pico-sdk` or `PICO_SDK_PATH`), the Arm GNU
toolchain 14, CMake, Ninja and Python 3.

```
git clone --recursive https://github.com/rh1tech/frank-snes
./build.sh M2          # build-m2/m2_frank-snes.uf2; M2 M1 Z0 OP PB NA NB FZ FN OL AF
./build.sh M2 -uart    # the console on the UART (the native USB free for a USB host)
./flash.sh M2          # ~BOOT~ over the USB console, picotool; or copy the UF2 in BOOTSEL
./release.sh [A.BB]    # every board's UF2 and the card's zip in release/
```

A build for USB pads takes the native USB port as the host and puts the
console on the UART: `cmake -DFRANK_USB_HOST=native -DFRANK_CONSOLE=uart`
(the release images are built that way). `FRANK_SDK=<dir>` builds against
another frank-sdk checkout.

## How it works

- **Two cores.** Core 0 runs the 65816, the SPC700, the sound mix and the
  menus, one emulated frame per vertical blank (a PAL game five of six).
  Core 1 runs the video output and, between its interrupts, draws the lower
  part of each picture while core 0 draws the upper (each core with its own
  render state), builds the colour-math tables when the palette changes and
  keeps the sound output's ring topped up from a queue in PSRAM.
- **Memory.** One 640×480 arena in SRAM (`src/snes_arena.S`) is the menus'
  frame buffer, or while a game runs its two frames, the renderer's depth
  buffers and the APU's 64 KB of RAM (put aside in PSRAM around the menus).
  The ROM, the SNES's 128 KB of RAM, VRAM and the tile caches are in PSRAM.
- **The picture** is drawn as palette indices; colour math picks the
  nearest palette entry from an 8×8×8 grid, and blends with the fixed colour
  through 256-entry tables. A frame is taken for drawing when its first line
  is drawn, so a frame finished late does not stall the next.
- **Fixes to the core** over murmsnes: HDMA channels that ended stay off when
  a game re-enables HDMA mid-frame (Mortal Kombat's playfield), the PPU's
  windows for every game (Mortal Kombat's health bars), save states loaded
  into this build's memory.

## Development

The dev build has a console on the native USB (CDC): `~BOOT~` reboots into
BOOTSEL (`./flash.sh`), `~C help~` lists the commands. `frank` (frank-sdk's
`mcp/` tools) wraps it: `frank cmd M2 'stat'`.

| | |
|---|---|
| `load PATH`, `ls [DIR]` | run a ROM, list a folder |
| `stat` | frames shown and emulated, the frame's time and where it goes, the sound |
| `state save N`, `state load N` | the running game's save slots 1..4 |
| `set KEY = VALUE`, `skip N`, `vol N`, `aout OUT` | a setting (as settings.ini), the frame skip, the volume, the output |
| `k NAME...` | press pad buttons (`k start`, `k right:2000 a`) |
| `prof [US]`, `stack`, `core1` | a PC profile of core 0, the stacks' high-water marks |
| `ppu`, `ranges`, `lines [BG]`, `peek ADDR [N]` | the PPU's state, the last frame's drawn ranges, the BGs' scroll per line, the SNES bus |
| `r1 0\|1`, `win 0\|1`, `hdmamask 0\|1`, `paldefer 0\|1` | switches for debugging the picture |


## Credits

The Super Nintendo
- **Nintendo**: the Super Nintendo Entertainment System (1990)

The emulation core
- **[Snes9x](https://github.com/snes9xgit/snes9x)**: Gary Henderson, Jerremy
  Koot, Matthew Kendora, Peter Bortas and the Snes9x team; the
  [snes9x2010](https://github.com/libretro/snes9x2010) line it comes from
  (the libretro team)
- **xrip**: [pico-snes](https://github.com/xrip/pico-snes), the first RP2350 port

Libraries
- **Raspberry Pi Ltd**: the [Pico SDK](https://github.com/raspberrypi/pico-sdk)
- [frank-sdk](https://github.com/rh1tech/frank-sdk): the board code (clocks,
  PSRAM, the console, recovery, HDMI and its sound, I2S and the codecs, the
  microSD, USB and PIO-USB, NES pads, PS/2); its own credits are in its
  README and `docs/provenance.md`
- **Rasmus Andersson**: the [Inter](https://rsms.me/inter/) typeface of the menus

RP2350 port
- **Mikhail Matveev** ([rh1.tech](https://rh1.tech), xtreme@rh1.tech):
  murmsnes and frank-snes, the menus (from frank-nes). Sister emulators:
  [frank-nes](https://github.com/rh1tech/frank-nes),
  [frank-genesis](https://github.com/rh1tech/frank-genesis).
- [Gavin](https://t.me/DynaMight1124): the SNES metadata and support

## Licenses

- Our code (everything outside `src/snes9x/` and `fonts/`) is
  **GPL-3.0-or-later** (`LICENSE`).
- `src/snes9x/` is Snes9x under its own licence (`src/snes9x/LICENSE`):
  freeware for personal use; commercial use needs its copyright holders'
  permission. The firmware is distributed free of charge, for non-commercial
  use.
- As an exception to the GPL, section 7: our code may be combined with Snes9x
  (`src/snes9x/`) and the result may be distributed, each part under its own
  licence.
- `fonts/` is Inter under the SIL Open Font License 1.1 (`fonts/OFL.txt`).
- `frank-sdk` (the submodule) is MIT; its third-party code keeps its own
  licences, listed in its LICENSE.
- Super Nintendo games are their owners'; none is included.
