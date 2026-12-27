#!/usr/bin/env python3
"""Converts an installed copy of Caesar 3 to the single archive used by the PS2 version.

Usage: build_data.py <caesar 3 directory> <output file>

- Graphics are converted to the pixel format of the PS2 (see core/image.c)
- Sounds are stripped of their WAV header, format information goes in the directory
- Everything else is copied as-is
"""
import array
import os
import struct
import sys

import memcard_icon

SECTOR = 2048
MAIN_ENTRIES = 10000
ENEMY_ENTRIES = 801
GROUP_EMPIRE_MAP = 47
EMPIRE_WIDTH, EMPIRE_HEIGHT = 2000, 1000

MAIN_FILES = ["c3", "c3_north", "c3_south"]
ENEMY_FILES = ["goths", "etruscan", "carthage", "greek", "egyptians", "persians",
               "phoenician", "celts", "gaul", "north african"]
COPY_EXTENSIONS = {".eng", ".emp", ".map", ".sav", ".pak", ".inf", ".smk"}
COPY_FILES = {"c3_model.txt"}

# RGB555 to BGR555, clearing the unused bit 15
SWIZZLE = array.array("H", (((c >> 10) & 0x1f) | (c & 0x3e0) | ((c & 0x1f) << 10) for c in range(65536)))


def convert_uncompressed(data):
    pixels = array.array("H")
    pixels.frombytes(data[:len(data) & ~1])
    if sys.byteorder == "big":
        pixels.byteswap()
    return array.array("H", [SWIZZLE[p] for p in pixels])


def convert_compressed(data, width):
    """Converts the run-length encoding to 16-bit tokens, see DRAW_SPANS in graphics/image.c"""
    out = array.array("H")
    pos = 0
    x = 0
    skip = 0
    end = len(data)
    while pos < end:
        control = data[pos]
        pos += 1
        if control == 255:
            if pos >= end:
                break
            amount = data[pos]
            pos += 1
            if skip + amount > 255:
                out.append(skip << 8)
                skip = 0
            skip += amount
            x += amount
            if x >= width:
                out.append(skip << 8)
                skip = 0
                x = 0
        elif control:
            out.append(skip << 8 | control)
            skip = 0
            out.extend(convert_uncompressed(data[pos:pos + 2 * control]))
            pos += 2 * control
            x += control
            if x >= width:
                x = 0
    if skip:
        out.append(skip << 8)
    return out


class Archive:
    def __init__(self):
        self.files = {}

    def add(self, name, data, rate=0, channels=0, bits=0):
        name = name.lower().replace("\\", "/")
        if len(name) > 43:
            sys.exit("File name too long: " + name)
        self.files[name] = (data, rate, channels, bits)

    def write(self, path):
        # sorted by name: the game uses a binary search
        names = sorted(self.files, key=lambda n: n.encode())
        sector = (16 + 64 * len(names) + SECTOR - 1) // SECTOR
        directory = struct.pack("<4sIII", b"C3PK", len(names), 0, 0)
        for name in names:
            data, rate, channels, bits = self.files[name]
            directory += struct.pack("<44sIIHBBII", name.encode(), sector, len(data), rate, channels, bits, 0, 0)
            sector += (len(data) + SECTOR - 1) // SECTOR
        with open(path, "wb") as f:
            f.write(directory)
            f.write(bytes(-len(directory) % SECTOR))
            for name in names:
                data = self.files[name][0]
                f.write(data)
                f.write(bytes(-len(data) % SECTOR))


class Converter:
    def __init__(self, source):
        self.source = source
        self.archive = Archive()
        self.externals = {}
        # case-insensitive lookup of all files
        self.paths = {}
        for root, _, files in os.walk(source):
            for name in files:
                path = os.path.join(root, name)
                self.paths[os.path.relpath(path, source).replace(os.sep, "/").lower()] = path

    def read(self, name):
        path = self.paths.get(name.lower())
        if not path:
            return None
        with open(path, "rb") as f:
            return f.read()

    def external_image(self, bitmap, offset, length, width, compressed):
        """Adds an image from a separate file, returns its number and size"""
        key = (bitmap, offset, length, compressed)
        if key not in self.externals:
            data = self.read(bitmap) or self.read("555/" + bitmap)
            data = data[offset:offset + length] if data else b""
            if len(data) != length:
                print("  Missing external image:", bitmap, offset, length)
                self.externals[key] = (0, 0)
                return self.externals[key]
            pixels = convert_compressed(data, width) if compressed else convert_uncompressed(data)
            number = len(self.externals) + 1
            self.archive.add("ext/%d" % number, pixels.tobytes())
            self.externals[key] = (number, len(pixels))
        return self.externals[key]

    def convert_images(self, name, num_images):
        sg2 = self.read(name + ".sg2")
        bmp = self.read(name + ".555")
        if sg2 is None or bmp is None:
            return None
        print("Converting", name)
        groups = struct.unpack_from("<300H", sg2, 80)
        bitmaps = [sg2[680 + 200 * i:680 + 200 * i + 65].split(b"\0")[0].decode("latin-1") for i in range(100)]
        index = b""
        pixels = array.array("H", [0, 0])  # make sure offset > 0
        source_offset = 4
        for i in range(num_images):
            entry = 20680 + 64 * i
            offset, length, uncompressed_length = struct.unpack_from("<iii", sg2, entry)
            width, height = struct.unpack_from("<HH", sg2, entry + 20)
            num_sprites, = struct.unpack_from("<H", sg2, entry + 30)
            sprite_x, sprite_y = struct.unpack_from("<hh", sg2, entry + 34)
            can_reverse, = struct.unpack_from("<b", sg2, entry + 48)
            image_type, fully_compressed, external, compressed_part = struct.unpack_from("<BBBB", sg2, entry + 50)
            bitmap_id = sg2[entry + 56]
            speed_id = sg2[entry + 58]
            if external:
                compressed = bool(fully_compressed)
                if num_images == MAIN_ENTRIES and i == groups[GROUP_EMPIRE_MAP]:
                    number, size = self.external_image(
                        "the_empire.555", 0, 2 * EMPIRE_WIDTH * EMPIRE_HEIGHT, EMPIRE_WIDTH, False)
                    width, height, fully_compressed = EMPIRE_WIDTH, EMPIRE_HEIGHT, 0
                else:
                    bitmap = os.path.splitext(bitmaps[bitmap_id])[0] + ".555"
                    number, size = self.external_image(bitmap, max(offset, 1) - 1, length, width, compressed)
                offset, length, uncompressed_length = number, size, 0
            else:
                if i == 0:
                    data = b""
                else:
                    data = bmp[source_offset:source_offset + length]
                    source_offset += length
                offset = len(pixels)
                if fully_compressed:
                    pixels.extend(convert_compressed(data, width))
                elif compressed_part:  # isometric tile: uncompressed footprint, compressed top
                    pixels.extend(convert_uncompressed(data[:uncompressed_length]))
                    pixels.extend(convert_compressed(data[uncompressed_length:], width))
                else:
                    pixels.extend(convert_uncompressed(data))
                length = len(pixels) - offset
                uncompressed_length //= 2
            index += struct.pack(
                "<HHhhHbBBBBBiii", width, height, sprite_x, sprite_y, num_sprites, can_reverse, speed_id,
                image_type, fully_compressed, external, compressed_part, offset, length, uncompressed_length)
        return groups, index, pixels.tobytes()

    def add_image_files(self, names, num_images):
        converted = {name: self.convert_images(name, num_images) for name in names}
        missing = [name for name in names if not converted[name]]
        if missing:
            sys.exit("Missing graphics files: " + ", ".join(missing))
        max_size = max(len(pixels) for _, _, pixels in converted.values())
        print("  Memory needed: %d KB" % (max_size // 1024))
        for name, (groups, index, pixels) in converted.items():
            header = struct.pack("<4siii300H", b"IMG1", num_images, len(pixels), max_size, *groups) + index
            header += bytes(-len(header) % SECTOR)
            self.archive.add(name + ".img", header + pixels)

    def add_wav(self, name):
        data = self.read(name)
        if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
            print("Skipping", name)
            return
        pos = 12
        fmt = None
        while pos + 8 <= len(data):
            chunk, size = struct.unpack_from("<4sI", data, pos)
            if chunk == b"fmt ":
                fmt = struct.unpack_from("<HHIIHH", data, pos + 8)
            elif chunk == b"data" and fmt:
                codec, channels, rate, _, _, bits = fmt
                if codec != 1 or bits not in (8, 16):
                    print("Skipping, unknown format:", name)
                    return
                self.archive.add(name, data[pos + 8:pos + 8 + size], rate, channels, bits)
                return
            pos += 8 + size + (size & 1)
        print("Skipping, invalid file:", name)

    def read_game_art(self):
        # Part of digital versions of the game, in the directory above the game itself
        for path in (os.path.join(self.source, "..", "gameart.bmp"), os.path.join(self.source, "gameart.bmp")):
            if os.path.exists(path):
                with open(path, "rb") as f:
                    return f.read()
        return None

    def run(self, output):
        for required in ("c3.eng", "c3_mm.eng", "c3_model.txt", "mission1.pak"):
            if required not in self.paths:
                sys.exit("%s does not contain a Caesar 3 installation: missing %s" % (self.source, required))
        self.add_image_files(MAIN_FILES, MAIN_ENTRIES)
        self.add_image_files(ENEMY_FILES, ENEMY_ENTRIES)
        for name in sorted(self.paths):
            if name.endswith(".wav"):
                self.add_wav(name)
            elif os.path.splitext(name)[1] in COPY_EXTENSIONS or name in COPY_FILES:
                self.archive.add(name, self.read(name))
        self.archive.add("ps2/icon.sys", memcard_icon.create_icon_sys())
        self.archive.add("ps2/icon.icn", memcard_icon.create_icon(self.read_game_art()))
        self.archive.write(output)
        print("%d files, %d MB" % (len(self.archive.files), os.path.getsize(output) // 1048576))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    Converter(sys.argv[1]).run(sys.argv[2])
