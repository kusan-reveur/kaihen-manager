// SPDX-License-Identifier: GPL-2.0-only
// Release notes: GitHub's Markdown as plain lines for the screen.
#pragma once

#include <stddef.h>

/// Enough for all notes so far. Longer ones are cut off, and say so.
#define NOTES_SIZE 0x3000
/// Begins the line of a heading.
#define NOTES_HEADING '\x01'
/// Begins an item of a list, after two spaces for each level.
#define NOTES_BULLET "\xe2\x80\xa2 "

/// Writes the text without its marks. Lines end with '\n'. It is empty when
/// there are no notes.
void notesRead(const char* markdown, char* text, size_t size);
