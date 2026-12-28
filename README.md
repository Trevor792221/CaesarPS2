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

## Instructions

This is for the **Steam version** of Caesar 3. Install the game with Steam first, and have about 600 MB of
free disk space.

### 1. Find the Caesar 3 folder

In Steam, right-click Caesar 3 and choose **Manage > Browse local files**. This opens the **`Caesar 3`**
folder, which is the one you need. It is normally here:

| System | Folder |
| --- | --- |
| Windows | `C:\Program Files (x86)\Steam\steamapps\common\Caesar 3` |
| Linux | `~/.local/share/Steam/steamapps/common/Caesar 3` |

If you installed the game in another Steam library, look for `steamapps/common/Caesar 3` on that drive.

### 2. Create the disc image

**Windows**

1. Download the Windows tool with the button above.
2. Double-click `caesar3-ps2-builder-windows.exe`. If Windows shows a warning because the program is not
   signed, choose **More info**, then **Run anyway**.
3. Select the `Caesar 3` folder and choose **OK**. You can also drag the folder onto the program instead.
4. Wait for the message that the disc image is ready. `Caesar3-PS2.iso` is next to the program.

**Linux**

1. Download the Linux tool with the button above.
2. In a terminal, go to the folder with the download, and run:

   ```
   tar xzf caesar3-ps2-builder-linux.tar.gz
   ./caesar3-ps2-builder-linux ~/.local/share/Steam/steamapps/common/"Caesar 3"
   ```
3. `Caesar3-PS2.iso` is in the same folder.

The image is about 515 MB. To create it somewhere else, put `-o file.iso` before the game folder.

### 3. Play

Open the image in an emulator or on a console, see [Running](#running).

### If it does not work

- **"no installed copy of Caesar 3 was found"**: another folder was selected. Select the `Caesar 3` folder
  in `steamapps/common`.
- **"this copy of Caesar 3 is not complete"**: in Steam, open the properties of the game, and under
  **Installed Files** verify the integrity of the game files.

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
building, advisors, the empire map, saving and loading. It also starts and reaches
the menu in PCSX2 2.4. It is **not confirmed to work on a real console yet**: versions before 1.0.4 crash at startup
with the video mode option (GSM) of Open PS2 Loader. That should be fixed in 1.0.4.

If you try it on a console, wait at least two minutes: loading from a USB stick is slow. The startup screen
shows what it is doing and how fast it loads. If it stops there, or shows a crash screen, please open an issue
with a photo of the screen, the model of the console and how you started the game.

Not available: the map editor, screenshots, and languages that need multibyte or Cyrillic fonts.

## Building from source

To build only the tool, you need Go: `cd builder && go build`. It contains a prebuilt copy of the
PS2 program, `builder/julius.elf`. To build that as well, install the [ps2dev](https://github.com/ps2dev/ps2dev)
toolchain, set `PS2SDK` and `GSKIT`, and run `./build.sh`.

### Versions

When a change in `builder/` is pushed to the default branch, the [release workflow](.github/workflows/release.yml)
tests it, creates the next version tag (`v1.0.0`, `v1.0.1`, ...) and publishes the downloads. To increase the
minor or major number instead, start the workflow by hand from the Actions tab. After changing `ps2/` or
`julius/`, run `./build.sh` and commit the new `builder/julius.elf`: that is what gets released.

## How it works

- `julius/`: Julius, changed to draw 16-bit pixels, to use far less memory for images and videos, and to
  report failed saves. Everything has to fit in 32 MB.
- `ps2/`: the platform code: video, sound mixer, controller, on-screen keyboard, disc and memory card.
- `builder/`: the tool. It converts the images to the native format of the PS2, packs all files into one
  archive, so the console never has to search the disc, and writes the disc image.

Julius is licensed under the AGPL version 3, see `julius/LICENSE.txt`. The same license applies to this port.
