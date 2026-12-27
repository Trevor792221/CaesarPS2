#!/bin/bash
# Builds the PlayStation 2 program and the tools for Windows and Linux that create the disc image.
#
# Usage: ./build.sh [directory or zip file with an installed copy of Caesar 3]
#
# With a copy of the game, the disc image is created as well.
# Requires Go and the ps2dev toolchain (https://github.com/ps2dev/ps2dev)
set -e

if [ ! -d "$PS2SDK" ] || [ ! -d "$GSKIT" ]; then
    echo "PS2SDK and/or GSKIT are not set: install the ps2dev toolchain first"
    exit 1
fi
GAME="${1:+$(realpath "$1")}"
cd "$(dirname "$0")"

make -C ps2 -j"$(nproc)"
cp build/julius.elf builder/julius.elf

builder/build.sh

if [ -n "$GAME" ]; then
    go -C builder run . -o ../build/Caesar3-PS2.iso "$GAME"
fi
