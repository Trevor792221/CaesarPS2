"""Creates the files the PS2 browser needs to show the saved games on the memory card."""
import array
import struct

SIZE = 128


def load_bmp(data):
    """Reads a 24-bit BMP file scaled to 128x128, returns rows of (r, g, b)"""
    offset, = struct.unpack_from("<I", data, 10)
    width, height, _, bits, compression = struct.unpack_from("<iiHHI", data, 18)
    if data[:2] != b"BM" or bits != 24 or compression:
        raise ValueError("unsupported bitmap")
    pitch = (width * 3 + 3) & ~3
    rows = []
    for y in range(SIZE):
        source_y = y * abs(height) // SIZE
        if height > 0:
            source_y = height - 1 - source_y
        row = []
        for x in range(SIZE):
            pos = offset + source_y * pitch + (x * width // SIZE) * 3
            row.append((data[pos + 2], data[pos + 1], data[pos]))
        rows.append(row)
    return rows


def create_icon(bmp):
    try:
        rows = load_bmp(bmp)
    except (TypeError, ValueError, struct.error):
        rows = [[(150, 20, 20)] * SIZE] * SIZE
    # A thin box: front and back show the picture
    s, t = 2.2, 0.15
    top, bottom = -4.6, -0.2
    vertices = []

    def quad(corners, normal, coords):
        for i in (0, 1, 2, 0, 2, 3):
            vertices.append((corners[i], normal, coords[i]))

    full = [(0, 0), (1, 0), (1, 1), (0, 1)]
    edge = [(0, 0), (0.02, 0), (0.02, 0.02), (0, 0.02)]
    quad([(-s, top, -t), (s, top, -t), (s, bottom, -t), (-s, bottom, -t)], (0, 0, -1), full)
    quad([(s, top, t), (-s, top, t), (-s, bottom, t), (s, bottom, t)], (0, 0, 1), full)
    quad([(-s, top, t), (-s, top, -t), (-s, bottom, -t), (-s, bottom, t)], (-1, 0, 0), edge)
    quad([(s, top, -t), (s, top, t), (s, bottom, t), (s, bottom, -t)], (1, 0, 0), edge)
    quad([(-s, top, t), (s, top, t), (s, top, -t), (-s, top, -t)], (0, -1, 0), edge)
    quad([(-s, bottom, -t), (s, bottom, -t), (s, bottom, t), (-s, bottom, t)], (0, 1, 0), edge)

    out = struct.pack("<IIIfI", 0x010000, 1, 7, 1.0, len(vertices))
    for position, normal, (u, v) in vertices:
        out += struct.pack("<4h", *(int(c * 1024) for c in position), 1024)
        out += struct.pack("<4h", *(int(c * 4096) for c in normal), 0)
        out += struct.pack("<2h4B", int(u * 4095), int(v * 4095), 128, 128, 128, 128)
    out += struct.pack("<IIfII", 1, 1, 1.0, 0, 1)
    out += struct.pack("<IIff", 0, 1, 1.0, 1.0)
    texture = array.array("H", (
        0x8000 | r >> 3 | (g >> 3) << 5 | (b >> 3) << 10 for row in rows for r, g, b in row))
    return out + texture.tobytes()


def create_icon_sys():
    def color(r, g, b):
        return struct.pack("<4i", r, g, b, 0)

    def vector(x, y, z):
        return struct.pack("<4f", x, y, z, 0)

    title = "Ｃａｅｓａｒ　３".encode("shift_jis")
    out = struct.pack("<4sHHII", b"PS2D", 0, len(title), 0, 0x40)
    out += color(90, 20, 20) + color(90, 20, 20) + color(20, 5, 5) + color(20, 5, 5)
    out += vector(0.5, 0.5, 0.5) + vector(0, -0.4, -0.1) + vector(-0.5, -0.5, 0.5)
    out += vector(0.5, 0.5, 0.5) * 3
    out += vector(0.6, 0.6, 0.6)
    out += title.ljust(68, b"\0")
    out += b"icon.icn".ljust(64, b"\0") * 3
    return out + bytes(964 - len(out))
