#!/bin/bash
# Builds a PlayStation 2 disc image of Caesar 3.
#
# Usage: ./build.sh <directory with an installed copy of Caesar 3>
#
# Requires python3, genisoimage and the ps2dev toolchain (https://github.com/ps2dev/ps2dev)
set -e

if [ ! -d "$1" ]; then
    echo "Usage: $0 <Caesar 3 directory>"
    exit 1
fi
if [ ! -d "$PS2SDK" ] || [ ! -d "$GSKIT" ]; then
    echo "PS2SDK and/or GSKIT are not set: install the ps2dev toolchain first"
    exit 1
fi
DATA="$(cd "$1" && pwd)"
cd "$(dirname "$0")"

GAME_ID=SLUS_999.03

mkdir -p build/disc
make -C ps2 -j"$(nproc)"
python3 tools/build_data.py "$DATA" build/disc/C3DATA.PAK
cp build/julius.elf "build/disc/$GAME_ID"
printf 'BOOT2 = cdrom0:\\%s;1\r\nVER = 1.00\r\nVMODE = NTSC\r\n' "$GAME_ID" > build/disc/SYSTEM.CNF

# System files go first on the disc
cat > build/sort.txt <<END
build/disc/SYSTEM.CNF 3
build/disc/$GAME_ID 2
build/disc/C3DATA.PAK 1
END
genisoimage -quiet -iso-level 2 -sysid PLAYSTATION -V CAESAR3 -A PLAYSTATION -pad \
    -sort build/sort.txt -o build/Caesar3-PS2.iso build/disc
echo "Created build/Caesar3-PS2.iso"
