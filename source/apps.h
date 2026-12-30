// SPDX-License-Identifier: GPL-2.0-only
// Installs the homebrew apps of the catalog, and deletes them. See known.h. An app is one
// file, /switch/NAME/NAME.nro, and is called "switch/NAME" here. It can update itself too: its
// own version counts, and there is no record of what this app installed.
#pragma once

#include "known.h"

/// Whether the user has it somewhere else, and not in its own place: with the name of the
/// release's file in /switch, or in its folder there. Nothing here changes that file but appMove.
bool appElsewhere(const CatalogPlugin* app, char path[MAX_PATH_LENGTH]);
/// Moves that one to its own place, and nothing else. Never over another file.
bool appMove(const CatalogPlugin* app);
/// Whether it is there or elsewhere, for Switch 2.
bool appInstalled(const CatalogPlugin* app, char version[APP_VERSION_SIZE]);
/// As knownInstall.
bool appInstall(const CatalogPlugin* app, const KnownRelease* release, UpdateProgress progress,
                void (*before_install)(void), char* error, size_t error_size);
/// Deletes only its program, and its folder when nothing else is in it.
bool appDelete(const char* app);
