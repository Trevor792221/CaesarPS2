# Caesar 3 for the PlayStation 2

A native PlayStation 2 port of [Julius](https://github.com/bvschaik/julius), the open source
re-implementation of the Caesar 3 engine. The build script combines it with the data of your own copy
of Caesar 3 into a bootable disc image. The game data is copyrighted and is not part of this repository.

## Building

You need Python 3, `genisoimage`, an installed copy of Caesar 3, and the
[ps2dev](https://github.com/ps2dev/ps2dev) toolchain with `PS2SDK` and `GSKIT` set.

    ./build.sh "/path/to/Caesar 3"

The result is `build/Caesar3-PS2.iso`, about 515 MB.

## Running

- **Emulator:** open the ISO in PCSX2 (needs a BIOS) or Play! (does not).
- **Console:** needs a console that can start unofficial discs or images, for example with
  Open PS2 Loader, or a modchip and a burned disc.

A memory card (slot 1, or slot 2 if slot 1 is empty) is needed for saved games and settings.
Hold triangle while starting for 480p on component cables.

## Controls

| Control | Action |
| --- | --- |
| Left stick | Move the cursor |
| D-pad | Move the cursor slowly |
| Right stick | Scroll the map and lists |
| Cross | Left mouse button, hold to drag. Skips videos |
| Circle | Right mouse button: building information, cancel, go back |
| Square | Hold for a faster cursor. Backspace when the keyboard is on the screen |
| Triangle | Next legion |
| L1 / R1 | Scroll lists up / down |
| L2 / R2 | Rotate the map |
| Start | Pause |
| Select | Show or hide the on-screen keyboard |
| Select + up / down | Game speed |

## Status

Tested with the Play! emulator 0.72: menus, videos, music, a new career, custom maps in all three climates,
building, advisors, the empire map, saving and loading. It has **not** been tested on a real console,
so the speed there is unknown.

Not available: the map editor, screenshots, and languages that need multibyte or Cyrillic fonts.

## How it works

- `julius/`: Julius, changed to draw 16-bit pixels, to use far less memory for images and videos, and to
  report failed saves. Everything has to fit in 32 MB.
- `ps2/`: the platform code: video, sound mixer, controller, on-screen keyboard, disc and memory card.
- `tools/build_data.py`: converts the images to the native format of the PS2 and packs all files into one
  archive, so the console never has to search the disc.

Julius is licensed under the AGPL version 3, see `julius/LICENSE.txt`. The same license applies to this port.
