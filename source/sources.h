// SPDX-License-Identifier: GPL-2.0-only
// Where kaiHEN comes from: the GitHub repositories that the user can choose
// from, the chosen one, and which one the installed kaiHEN is from. It is kept
// in /config/kaihen-manager, which no installation touches.
#pragma once

#include <stdbool.h>

#include "paths.h"

/// "OWNER/NAME": GitHub allows 39 and 100 characters.
#define SOURCE_NAME_SIZE 144
#define SOURCE_ABOUT_SIZE 96
#define MAX_SOURCES 64
/// The user's own list, as it is shown.
#define SOURCES_FILE CONFIG_FOLDER "/sources.txt"

typedef struct {
    char name[SOURCE_NAME_SIZE];
    char about[SOURCE_ABOUT_SIZE]; ///< What the catalog says about it, or empty.
    bool official;
    bool added; ///< From SOURCES_FILE.
} Source;

/// What this app installed last.
typedef struct {
    char source[SOURCE_NAME_SIZE];
    char version[64];
    char published[32]; ///< As GitHub writes it: 2026-12-19T02:19:29Z.
    char zip_sha256[65];
} SourceRecord;

/// The official source, those of the catalog, and those in SOURCES_FILE, which is read
/// again. The first one is the default. They stay until the next call.
const Source* sourcesLoad(unsigned* count);
/// Writes a SOURCES_FILE that explains itself, unless there is one.
void sourcesWriteExample(void);

/// The name of the chosen source.
const char* sourceSelected(void);
/// False when the choice could not be saved. It counts until the app closes.
bool sourceSelect(const char* name);

/// What this app installed, if that is still the kaiHEN on the SD card, whose
/// system.json has the given version. False when something else replaced it.
bool sourceInstalled(const char* version, SourceRecord* record);
/// Call it after an installation, with null when the source is not known.
bool sourceSetInstalled(const SourceRecord* record);

/// Reads "OWNER/NAME", or the address of a page of the repository. name has
/// SOURCE_NAME_SIZE.
bool sourceParse(const char* text, char* name);
/// Whether two names are the same repository.
bool sourceSame(const char* a, const char* b);
