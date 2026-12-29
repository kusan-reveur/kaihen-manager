// SPDX-License-Identifier: GPL-2.0-only
#include "nso.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/// Of the read-only data, packed or not.
#define LIMIT 0x400000

typedef struct {
    uint32_t words[0x40];
} Header;

const char* nsoFind(const char* data, size_t size, const char* text) {
    const size_t length = strlen(text);
    const char* const end = data + size;
    for (const char* at = data; (size_t)(end - at) >= length; at++) {
        at = memchr(at, *text, (size_t)(end - at) - length + 1);
        if (!at) return NULL;
        if (!memcmp(at, text, length)) return at;
    }
    return NULL;
}

/// The rest of a length in the LZ4 format: from 15 on, it goes on in the next bytes.
static bool readLength(const uint8_t* in, size_t in_size, size_t* at, size_t* length) {
    if (*length < 15) return true;
    uint8_t more;
    do {
        if (*at == in_size) return false;
        more = in[(*at)++];
        *length += more;
    } while (more == 255);
    return true;
}

/// Unpacks a block in the LZ4 format, but no more than out_size bytes. Returns how
/// many there are: only those before the damage, or before the block's end.
static size_t unpack(const uint8_t* in, size_t in_size, uint8_t* out, size_t out_size) {
    size_t at = 0, count = 0;
    while (at < in_size && count < out_size) {
        const unsigned token = in[at++];
        size_t literals = token >> 4, match = token & 15;
        if (!readLength(in, in_size, &at, &literals)) break;
        if (literals > in_size - at) literals = in_size - at;
        if (literals > out_size - count) literals = out_size - count;
        memcpy(out + count, in + at, literals);
        at += literals;
        count += literals;
        if (in_size - at < 2) break;
        const size_t back = in[at] | (size_t)in[at + 1] << 8;
        at += 2;
        if (!back || back > count || !readLength(in, in_size, &at, &match)) break;
        // Byte by byte: it may repeat what it writes.
        for (match += 4; match && count < out_size; match--, count++) out[count] = out[count - back];
    }
    return count;
}

static bool readHeader(const Header* header, size_t* offset, size_t* stored) {
    *offset = header->words[8];
    *stored = header->words[25] < LIMIT ? header->words[25] : LIMIT;
    return !memcmp(header, "NSO0", 4);
}

/// Returns the read-only data as it is in memory. in is what the file has of it.
static char* unpackData(const Header* header, const uint8_t* in, size_t count, size_t* size) {
    enum { Packed = 2 };
    *size = header->words[10] < LIMIT ? header->words[10] : LIMIT;
    uint8_t* out = malloc(*size + 1);
    if (!out) {
        *size = 0;
    } else if (header->words[3] & Packed) {
        *size = unpack(in, count, out, *size);
    } else {
        if (*size > count) *size = count;
        memcpy(out, in, *size);
    }
    return (char*)out;
}

char* nsoReadOnlyData(const char* path, size_t* size) {
    Header header;
    size_t offset, stored;
    char* out = NULL;
    *size = 0;
    FILE* file = fopen(path, "rb");
    if (!file) return NULL;
    if (fread(&header, sizeof(header), 1, file) == 1 && readHeader(&header, &offset, &stored)) {
        uint8_t* in = malloc(stored + 1);
        if (in && !fseek(file, (long)offset, SEEK_SET))
            out = unpackData(&header, in, fread(in, 1, stored, file), size);
        free(in);
    }
    fclose(file);
    return out;
}

bool nsoHasText(const uint8_t* program, size_t program_size, const char* text) {
    Header header;
    size_t offset, stored, size;
    if (program_size < sizeof(header)) return false;
    memcpy(&header, program, sizeof(header));
    if (!readHeader(&header, &offset, &stored) || offset > program_size) return false;
    if (stored > program_size - offset) stored = program_size - offset;
    char* data = unpackData(&header, program + offset, stored, &size);
    const bool found = data && nsoFind(data, size, text);
    free(data);
    return found;
}
