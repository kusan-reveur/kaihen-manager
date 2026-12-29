// SPDX-License-Identifier: GPL-2.0-only
// As ISO/IEC 18004 says. Only versions 1 to 5 with the lowest error correction: these
// have a single block, and a screen is easy to read.
#include "qr.h"

#include <stdlib.h>
#include <string.h>

#define VERSIONS 5
#define MAX_CHECK 26
static const unsigned char DataSizes[VERSIONS] = {19, 34, 55, 80, 108};
static const unsigned char CheckSizes[VERSIONS] = {7, 10, 15, 20, MAX_CHECK};

/// The squares that are the same with every text.
typedef bool Fixed[QR_MAX_SIZE][QR_MAX_SIZE];

/// In the field of 256 elements that the error correction counts in.
static unsigned multiply(unsigned a, unsigned b) {
    unsigned result = 0;
    for (; b; b >>= 1) {
        if (b & 1) result ^= a;
        a = a << 1 ^ (a & 0x80 ? 0x11d : 0);
    }
    return result;
}

/// Writes the error correction behind the data: the rest of a division.
static void addCheck(unsigned char* bytes, int data, int check) {
    // The divisor without its first factor, which is 1: (x - 1)(x - 2)(x - 4)...
    unsigned char divisor[MAX_CHECK] = {0};
    unsigned char* rest = bytes + data;
    unsigned root = 1;
    divisor[check - 1] = 1;
    for (int i = 0; i < check; i++, root = multiply(root, 2))
        for (int j = 0; j < check; j++)
            divisor[j] = (unsigned char)(multiply(divisor[j], root) ^
                                         (j + 1 < check ? divisor[j + 1] : 0));
    memset(rest, 0, (size_t)check);
    for (int i = 0; i < data; i++) {
        const unsigned factor = bytes[i] ^ rest[0];
        for (int j = 0; j < check; j++)
            rest[j] = (unsigned char)((j + 1 < check ? rest[j + 1] : 0) ^
                                      multiply(divisor[j], factor));
    }
}

static void set(QrCode* code, Fixed fixed, int row, int column, bool dark) {
    if (row < 0 || column < 0 || row >= code->size || column >= code->size) return;
    code->dark[row][column] = dark;
    fixed[row][column] = true;
}

/// Squares inside each other, with the center given.
static void drawTarget(QrCode* code, Fixed fixed, int row, int column, int radius) {
    for (int y = -radius; y <= radius; y++)
        for (int x = -radius; x <= radius; x++) {
            const int ring = abs(x) > abs(y) ? abs(x) : abs(y);
            // The large ones have a dark center of 3x3, and a bright edge.
            set(code, fixed, row + y, column + x, radius == 4 ? ring != 2 && ring != 4 : ring != 1);
        }
}

/// The mask's number, twice.
static void drawFormat(QrCode* code, Fixed fixed, unsigned mask) {
    const int size = code->size;
    // 01 is the lowest error correction.
    const unsigned data = 1u << 3 | mask;
    unsigned rest = data << 10;
    for (int i = 14; i >= 10; i--)
        if (rest & 1u << i) rest ^= 0x537u << (i - 10);
    const unsigned bits = (data << 10 | rest) ^ 0x5412;
    for (int i = 0; i < 15; i++) {
        const bool dark = bits & 1u << i;
        // Around the top left target, without the lines between the targets.
        if (i < 8) set(code, fixed, i < 6 ? i : i + 1, 8, dark);
        else set(code, fixed, 8, i == 8 ? 7 : 14 - i, dark);
        // Beside the other two.
        if (i < 8) set(code, fixed, 8, size - 1 - i, dark);
        else set(code, fixed, size - 15 + i, 8, dark);
    }
    set(code, fixed, size - 8, 8, true);
}

static bool isMasked(unsigned mask, int row, int column) {
    const int product = row * column;
    switch (mask) {
    case 0: return !((row + column) % 2);
    case 1: return !(row % 2);
    case 2: return !(column % 3);
    case 3: return !((row + column) % 3);
    case 4: return !((row / 2 + column / 3) % 2);
    case 5: return !(product % 2 + product % 3);
    case 6: return !((product % 2 + product % 3) % 2);
    default: return !(((row + column) % 2 + product % 3) % 2);
    }
}

static void applyMask(QrCode* code, Fixed fixed, unsigned mask) {
    for (int row = 0; row < code->size; row++)
        for (int column = 0; column < code->size; column++)
            if (!fixed[row][column] && isMasked(mask, row, column))
                code->dark[row][column] = !code->dark[row][column];
}

/// In pairs of columns from the right, up and down in turn.
static void drawData(QrCode* code, Fixed fixed, const unsigned char* bytes, int count) {
    int bit = 0;
    bool up = true;
    for (int right = code->size - 1; right > 0; right -= 2, up = !up) {
        if (right == 6) right--;
        for (int i = 0; i < code->size; i++)
            for (int column = right; column >= right - 1; column--) {
                const int row = up ? code->size - 1 - i : i;
                if (fixed[row][column]) continue;
                code->dark[row][column] = bit < count * 8 &&
                    bytes[bit / 8] & 0x80 >> bit % 8;
                bit++;
            }
    }
}

/// How hard the code is to read: long lines, blocks, what looks like a target, and
/// much more of one color.
static int difficulty(const QrCode* code) {
    const int size = code->size;
    int result = 0, dark = 0;
    for (int turned = 0; turned < 2; turned++)
        for (int i = 0; i < size; i++) {
            unsigned last = 0;
            int run = 0;
            for (int j = 0; j < size; j++) {
                const bool now = turned ? code->dark[j][i] : code->dark[i][j];
                run = j && now == (last & 1) ? run + 1 : 1;
                if (run >= 5) result += run == 5 ? 3 : 1;
                last = (last << 1 | now) & 0x7ff;
                if (j >= 10 && (last == 0x5d || last == 0x5d0)) result += 40;
                if (turned) continue;
                dark += now;
                if (i && j && now == code->dark[i][j - 1] && now == code->dark[i - 1][j] &&
                    now == code->dark[i - 1][j - 1]) result += 3;
            }
        }
    return result + abs(dark * 20 - size * size * 10) / (size * size) * 10;
}

bool qrMake(const char* text, QrCode* code) {
    const int length = (int)strnlen(text, QR_MAX_TEXT + 1);
    int version = 0;
    memset(code, 0, sizeof(*code));
    // Two bytes are for the kind of the text, its length, and the end.
    while (version < VERSIONS && length + 2 > DataSizes[version]) version++;
    if (version == VERSIONS) return false;
    const int data = DataSizes[version], check = CheckSizes[version];
    unsigned char bytes[108 + MAX_CHECK] = {0};
    // 0100 for bytes, 8 bits of length, the text, 0000.
    bytes[0] = (unsigned char)(0x40 | length >> 4);
    bytes[1] = (unsigned char)(length << 4);
    for (int i = 0; i < length; i++) {
        const unsigned char byte = (unsigned char)text[i];
        bytes[i + 1] |= byte >> 4;
        bytes[i + 2] = (unsigned char)(byte << 4);
    }
    for (int i = length + 2; i < data; i++) bytes[i] = (i - length) % 2 ? 0x11 : 0xec;
    addCheck(bytes, data, check);

    static Fixed fixed;
    memset(fixed, 0, sizeof(fixed));
    const int size = code->size = 21 + 4 * version;
    for (int i = 0; i < size; i++) {
        set(code, fixed, 6, i, !(i % 2));
        set(code, fixed, i, 6, !(i % 2));
    }
    drawTarget(code, fixed, 3, 3, 4);
    drawTarget(code, fixed, 3, size - 4, 4);
    drawTarget(code, fixed, size - 4, 3, 4);
    if (version) drawTarget(code, fixed, size - 7, size - 7, 2);
    drawFormat(code, fixed, 0);
    drawData(code, fixed, bytes, data + check);
    unsigned best = 0;
    int least = 0;
    for (unsigned mask = 0; mask < 8; mask++) {
        drawFormat(code, fixed, mask);
        applyMask(code, fixed, mask);
        const int now = difficulty(code);
        applyMask(code, fixed, mask);
        if (!mask || now < least) best = mask, least = now;
    }
    drawFormat(code, fixed, best);
    applyMask(code, fixed, best);
    return true;
}
