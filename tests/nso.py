#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Writes a made-up plugin: nso.py FILE packed|plain MARK TEXT [CUT]

MARK is the version after "NXVR", or empty for none. TEXT comes later in the read-only
data. With CUT, only that many bytes of the packed data are stored.
"""
import struct
import sys


def length(value):
    return b"" if value < 15 else b"\xff" * ((value - 15) // 255) + bytes([(value - 15) % 255])


def pack(data):
    """In the LZ4 format, with the last place where the same four bytes were."""
    out, seen, start, at = bytearray(), {}, 0, 0
    while at < len(data) - 12:
        key = data[at:at + 4]
        back = at - seen.get(key, -0x10000)
        seen[key] = at
        if back > 0xFFFF:
            at += 1
            continue
        size = 4
        while at + size < len(data) - 5 and data[at + size] == data[at + size - back]:
            size += 1
        literals = data[start:at]
        out.append(min(len(literals), 15) << 4 | min(size - 4, 15))
        out += length(len(literals)) + literals + struct.pack("<H", back) + length(size - 4)
        at += size
        start = at
    literals = data[start:]
    out.append(min(len(literals), 15) << 4)
    return bytes(out + length(len(literals)) + literals)


def main():
    path, kind, mark, text = sys.argv[1:5]
    data = struct.pack("<II8s", 0, 5, b"zebra")
    if mark:
        data += b"NXVR" + struct.pack("<I", len(mark)) + mark.encode()
    # Some that repeats, and some that does not: long runs of both kinds.
    data += bytes(700) + bytes(i * i * 7 // 11 % 251 for i in range(900)) + b"abc" * 400
    data += b"\0" + text.encode() + b"\0" + bytes(20)
    stored = pack(data) if kind == "packed" else data
    if len(sys.argv) > 5:
        stored = stored[:int(sys.argv[5])]
    header = bytearray(0x100)
    struct.pack_into("<4s8xI", header, 0, b"NSO0", 2 if kind == "packed" else 0)
    struct.pack_into("<III", header, 0x20, 0x110, 0x1000, len(data))
    struct.pack_into("<I", header, 0x64, len(stored))
    with open(path, "wb") as file:
        file.write(bytes(header) + b"program of zebra" + stored)


main()
