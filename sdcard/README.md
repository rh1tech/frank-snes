# The SD card

Copy what is in this folder to the root of a FAT32 or exFAT card. Put your
games (`.sfc`, `.smc`, `.fig`, `.swc` files, up to 6 MB; a 512-byte copier
header is fine) in `/snes` or any folder under it. Folder names are matched
whatever their case (`/SNES` is the same folder).

```
snes/
  metadata.bin      box art and descriptions, by ROM CRC32 (optional: tools/mkmeta.py)
  overrides/        settings for one game only
```

frank-snes makes the rest itself: `/snes/settings.ini` (murmsnes's file is read
as it is), `/snes/.crc` (the CRCs of the ROMs it has seen) and `/snes/saves/`
(save states, four a game, each with its picture). The browser does not list
`metadata`, `overrides`, `saves`, `cheats` or `gamepads` among the games.

## metadata.bin

`tools/mkmeta.py` makes it from a ScreenScraper download (`descr/<C>/<CRC>.txt`,
`images/160/<C>/<CRC>.555`):

```
tools/mkmeta.py METADATA_DIR snes/metadata.bin
```

A game is found by the CRC32 of its whole ROM file. A game the file does not
know shows its file name and a cartridge drawing.

## overrides/GAME.ini

`GAME` is the ROM's file name without its extension. Lines of the settings
file that apply to this game only; while a game has overrides, changes made
in its settings are not saved, and the usual settings are back once it is left.

```
# Super Mario World (USA).ini
frameskip = 1
transparency = off
```

Keys: `frameskip` (0 none .. 4: 2 of 6 frames drawn), `crt` (Off, Scanlines,
Scanlines + grille), `crt_strength` (0..10), `overscan`, `greyscale`, `bg1` ..
`bg4`, `sprites`, `transparency`, `hdma`, `echo`, `interpolation`,
`mouse_port` (Port 1, Port 2, Off), and the controls (`player_*`, `map_*`) as
`settings.ini` writes them. murmsnes's keys (`crt_effect`, `bg_enabled`,
`crt_overscan`, `p2_mode`) are read too.
