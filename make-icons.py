"""Produce four monochrome note icons and masks for the ER5 AIF."""
import struct
from pathlib import Path


def bitmap(size, mask):
    stride = (size * 3 + 3) & ~3
    rows = bytearray()
    for y in range(size - 1, -1, -1):
        for x in range(size):
            nx = x * 24 // size
            ny = y * 24 // size
            note = ((nx - 8) ** 2 + (ny - 17) ** 2 <= 13 or
                    (11 <= nx <= 13 and 4 <= ny <= 17) or
                    (13 <= nx <= 18 and 4 <= ny <= 7))
            pixel = 255 if note == mask else 0
            rows.extend([pixel] * 3)
        rows.extend(bytes(stride - size * 3))
    header = struct.pack("<2sIHHI", b"BM", 54 + len(rows), 0, 0, 54)
    header += struct.pack("<IIIHHIIIIII", 40, size, size, 1, 24, 0,
                          len(rows), 0, 0, 0, 0)
    return header + rows


for size in (16, 24, 32, 48):
    Path(f"icon{size}.bmp").write_bytes(bitmap(size, False))
    Path(f"mask{size}.bmp").write_bytes(bitmap(size, True))
