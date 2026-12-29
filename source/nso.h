// SPDX-License-Identifier: GPL-2.0-only
// Reads the texts in a program (NSO), such as kaiHEN and its plugins.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Finds a text in data with any bytes, or returns null.
const char* nsoFind(const char* data, size_t size, const char* text);

/// The read-only data of the program in a file, or null. To be freed.
char* nsoReadOnlyData(const char* path, size_t* size);

/// Whether the text is in the read-only data of a program in memory.
bool nsoHasText(const uint8_t* program, size_t program_size, const char* text);
