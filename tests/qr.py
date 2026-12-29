#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Reads a QR code of source/qr.c from its rows of # and . on stdin, and prints its text.

It checks every part by itself, and corrects nothing: any wrong square is an error.
"""
import sys

DATA, CHECK = [19, 34, 55, 80, 108], [7, 10, 15, 20, 26]
MASKS = [lambda r, c: (r + c) % 2, lambda r, c: r % 2, lambda r, c: c % 3,
         lambda r, c: (r + c) % 3, lambda r, c: (r // 2 + c // 3) % 2,
         lambda r, c: r * c % 2 + r * c % 3, lambda r, c: (r * c % 2 + r * c % 3) % 2,
         lambda r, c: ((r + c) % 2 + r * c % 3) % 2]
TARGET = ["#######.", "#.....#.", "#.###.#.", "#.###.#.", "#.###.#.", "#.....#.", "#######.",
          "........"]

rows = sys.stdin.read().split()
size = len(rows)
version = (size - 21) // 4
assert 0 <= version < 5 and (size - 21) % 4 == 0 and all(len(row) == size for row in rows)
used = set()


def expect(row, column, mark):
    assert rows[row][column] == mark, f"row {row}, column {column}"
    used.add((row, column))


for i in range(8):
    for j in range(8):
        expect(i, j, TARGET[i][j])
        expect(i, size - 1 - j, TARGET[i][j])
        expect(size - 1 - i, j, TARGET[i][j])
for i in range(8, size - 8):
    expect(6, i, "#."[i % 2])
    expect(i, 6, "#."[i % 2])
if version:
    for i, row in enumerate(["#####", "#...#", "#.#.#", "#...#", "#####"]):
        for j, mark in enumerate(row):
            expect(size - 9 + i, size - 9 + j, mark)
expect(size - 8, 8, "#")

# The highest bit first.
first = [(8, c) for c in (0, 1, 2, 3, 4, 5, 7, 8)] + [(r, 8) for r in (7, 5, 4, 3, 2, 1, 0)]
second = [(size - 1 - i, 8) for i in range(7)] + [(8, size - 8 + i) for i in range(8)]
words = [int("".join("01"[rows[r][c] == "#"] for r, c in place), 2) for place in (first, second)]
assert words[0] == words[1], "the two copies of the format differ"
used.update(first + second)
word = words[0] ^ 0b101010000010010
rest = word
for i in range(14, 9, -1):
    if rest >> i & 1:
        rest ^= 0b10100110111 << (i - 10)
assert not rest and word >> 13 == 1, "the format is damaged"
masked = MASKS[word >> 10 & 7]

bits, column, upward = [], size - 1, True
while column > 0:
    if column == 6:
        column -= 1
    for row in range(size - 1, -1, -1) if upward else range(size):
        for c in (column, column - 1):
            if (row, c) not in used:
                bits.append((rows[row][c] == "#") ^ (not masked(row, c)))
    column, upward = column - 2, not upward
total = DATA[version] + CHECK[version]
assert total * 8 <= len(bits) < total * 8 + 8 and not any(bits[total * 8:]), "wrong length"
data = [int("".join("01"[bit] for bit in bits[i:i + 8]), 2) for i in range(0, total * 8, 8)]

powers = [1]
for _ in range(254):
    powers.append(powers[-1] << 1 ^ (0x11D if powers[-1] & 0x80 else 0))
logs = {power: i for i, power in enumerate(powers)}
for i in range(CHECK[version]):
    value = 0
    for byte in data:
        value = (powers[(logs[value] + i) % 255] if value else 0) ^ byte
    assert value == 0, "the error correction is wrong"

number = int.from_bytes(bytes(data[:DATA[version]]), "big")
text = f"{number:0{DATA[version] * 8}b}"
assert text[:4] == "0100"
length = int(text[4:12], 2)
print(bytes(int(text[12 + 8 * i:20 + 8 * i], 2) for i in range(length)).decode())
padding = text[12 + 8 * length:]
assert padding[:4] == "0000" and all(
    int(padding[4 + 8 * i:12 + 8 * i], 2) == (0xEC, 0x11)[i % 2] for i in range(len(padding) // 8))
