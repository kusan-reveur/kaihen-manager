// SPDX-License-Identifier: GPL-2.0-only
// QR codes for web addresses.
#pragma once

#include <stdbool.h>

/// The longest text that fits, in bytes.
#define QR_MAX_TEXT 106
#define QR_MAX_SIZE 37

typedef struct {
    int size;                             ///< In squares, or 0 without a code.
    bool dark[QR_MAX_SIZE][QR_MAX_SIZE]; ///< By row, then column.
} QrCode;

/// False when the text is too long: the code is empty then. The screen must leave
/// four bright squares around it.
bool qrMake(const char* text, QrCode* code);
