#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Draws the README's pictures with the app's own drawing code (source/ui.c).

    python3 tests/screenshots.py TEST TEXT_FONT SYMBOL_FONT

TEST is tests/host_test.c, built as in test.sh. The console's fonts are not on a
computer: TEXT_FONT is any TrueType font, and SYMBOL_FONT one with circled letters,
which stand in for the button symbols. On macOS: Arial.ttf and Arial Unicode.ttf.
"""
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib

SCREENS = ["menu", "update", "releases", "backups", "blacklist", "sources",
           "updates", "info_sphaira"]
# The console's code for a button symbol, and the character that stands in for it.
SYMBOLS = {0xE0E0: "\u24b6", 0xE0E1: "\u24b7", 0xE0E2: "\u24cd", 0xE0E3: "\u24ce", 0xE0EF: "\u2295"}


def glyph_of(cmap, code):
    """The number of a character's glyph in a font's cmap table."""
    for i in range(struct.unpack_from(">H", cmap, 2)[0]):
        start = struct.unpack_from(">I", cmap, 4 + 8 * i + 4)[0]
        kind = struct.unpack_from(">H", cmap, start)[0]
        if kind == 12:
            for j in range(struct.unpack_from(">I", cmap, start + 12)[0]):
                first, last, glyph = struct.unpack_from(">III", cmap, start + 16 + 12 * j)
                if first <= code <= last:
                    return glyph + code - first
        elif kind == 4:
            size = struct.unpack_from(">H", cmap, start + 6)[0]
            ends = start + 14
            for j in range(0, size, 2):
                last, = struct.unpack_from(">H", cmap, ends + j)
                first, = struct.unpack_from(">H", cmap, ends + size + 2 + j)
                delta, = struct.unpack_from(">H", cmap, ends + 2 * size + 2 + j)
                place = ends + 3 * size + 2 + j
                offset, = struct.unpack_from(">H", cmap, place)
                if first <= code <= last:
                    if not offset:
                        return (code + delta) & 0xFFFF
                    glyph, = struct.unpack_from(">H", cmap, place + offset + 2 * (code - first))
                    return (glyph + delta) & 0xFFFF if glyph else 0
    return 0


def symbol_font(font):
    """The font with only the button symbols, under the console's codes."""
    font = bytearray(font)
    for i in range(struct.unpack_from(">H", font, 4)[0]):
        entry = 12 + 16 * i
        if font[entry:entry + 4] == b"cmap":
            break
    else:
        sys.exit("The symbol font has no cmap table.")
    start, size = struct.unpack_from(">II", font, entry + 8)
    cmap = bytes(font[start:start + size])
    groups = b""
    for code, stand_in in sorted(SYMBOLS.items()):
        glyph = glyph_of(cmap, ord(stand_in))
        if not glyph:
            sys.exit(f"The symbol font has no {stand_in}.")
        groups += struct.pack(">III", code, code, glyph)
    table = struct.pack(">HHHHI", 0, 1, 3, 10, 12)
    table += struct.pack(">HHIII", 12, 0, 16 + len(groups), 0, len(SYMBOLS)) + groups
    font += bytes(-len(font) % 4)
    struct.pack_into(">II", font, entry + 8, len(font), len(table))
    return bytes(font + table)


def png(ppm):
    head, pixels = ppm.split(b"\n", 1)
    width, height = map(int, head.split()[1:3])
    rows = b"".join(b"\0" + pixels[y * width * 3:(y + 1) * width * 3] for y in range(height))

    def chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(
            ">I", zlib.crc32(name + data))
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    test, text_font, symbols = (pathlib.Path(path).resolve() for path in sys.argv[1:])
    target = pathlib.Path(__file__).resolve().parent.parent / "screenshots"
    with tempfile.TemporaryDirectory() as work:
        font = pathlib.Path(work, "symbols.ttf")
        font.write_bytes(symbol_font(symbols.read_bytes()))
        subprocess.run([test, "screens", text_font, font], cwd=work, check=True)
        for name in SCREENS:
            (target / f"{name}.png").write_bytes(png(pathlib.Path(work, f"{name}.ppm").read_bytes()))


if __name__ == "__main__":
    main()
