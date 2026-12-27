# Caesar 3 for the PlayStation 2

A native PlayStation 2 port of [Julius](https://github.com/bvschaik/julius), the open source
re-implementation of the Caesar 3 engine. A tool for Windows and Linux combines it with the data of your
own copy of Caesar 3 into a bootable disc image. The game data is copyrighted and is not part of this
repository.

## Download

[![Download for Windows](docs/download-windows.svg)](https://github.com/Trevor792221/CaesarPS2/releases/latest/download/caesar3-ps2-builder-windows.exe)
[![Download for Linux](docs/download-linux.svg)](https://github.com/Trevor792221/CaesarPS2/releases/latest/download/caesar3-ps2-builder-linux.tar.gz)

The buttons always download the newest version. See [all versions](https://github.com/Trevor792221/CaesarPS2/releases) for its number and what changed. The
tool shows its own version when it starts, or with `-version`.

## Creating the disc image

You need an installed copy of Caesar 3, or a zip file of one, and about 600 MB of free space.

- **Windows:** drop the game folder or zip file on `caesar3-ps2-builder-windows.exe`, or start it and choose
  the folder. The image is created next to the program.
- **Linux:** unpack the download, then run `./caesar3-ps2-builder-linux "/path/to/Caesar 3"`. The image is created in the current directory.
  Without a path, it asks for one.

On both, `-o file.iso` selects another output file. The result is `Caesar3-PS2.iso`, about 515 MB.

To build only the tool from source, you need Go: `cd builder && go build`. It contains a prebuilt copy of the
PS2 program, `builder/julius.elf`. To build that as well, install the [ps2dev](https://github.com/ps2dev/ps2dev)
toolchain, set `PS2SDK` and `GSKIT`, and run `./build.sh`.

### Versions

When a change in `builder/` is pushed to the default branch, the [release workflow](.github/workflows/release.yml)
tests it, creates the next version tag (`v1.0.0`, `v1.0.1`, ...) and publishes the downloads. To increase the
minor or major number instead, start the workflow by hand from the Actions tab. After changing `ps2/` or
`julius/`, run `./build.sh` and commit the new `builder/julius.elf`: that is what gets released.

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
- `builder/`: the tool. It converts the images to the native format of the PS2, packs all files into one
  archive, so the console never has to search the disc, and writes the disc image.

Julius is licensed under the AGPL version 3, see `julius/LICENSE.txt`. The same license applies to this port.
