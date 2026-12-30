// SPDX-License-Identifier: GPL-2.0-only
// Installs the homebrew apps of the catalog, and deletes them. See known.h. An app is one
// file: /switch/NAME/NAME.nro, which is called "switch/NAME" here, or /switch/NAME.nro, which is
// called "switch/NAME.nro". It can update itself too: its own version counts, and there is no
// record of what this app installed.
#pragma once

#include "known.h"

/// Its program, below the SD card's root.
void appFile(const char* app, char name[MAX_NAME]);
/// Whether it is there, for Switch 2.
bool appInstalled(const char* app, char version[APP_VERSION_SIZE]);
/// As knownInstall.
bool appInstall(const CatalogPlugin* app, const KnownRelease* release, UpdateProgress progress,
                void (*before_install)(void), char* error, size_t error_size);
/// Deletes only its program, and its folder when nothing else is in it.
bool appDelete(const char* app);
