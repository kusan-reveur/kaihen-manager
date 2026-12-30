// SPDX-License-Identifier: GPL-2.0-only
// Installs the homebrew apps of the catalog, and deletes them. See known.h. An app is one
// file, which is called "switch/NAME" here. It is installed as /switch/NAME/NAME.nro, and can be
// moved to /switch/NAME.nro. The user can also have copied it there with the name of the release's
// file. It can update itself too: its own version counts, and there is no record of what this app
// installed.
#pragma once

#include "known.h"

/// Where it is, or where it would be installed.
void appProgram(const CatalogPlugin* app, char path[MAX_PATH_LENGTH]);
/// Whether it is there, for Switch 2.
bool appInstalled(const CatalogPlugin* app, char version[APP_VERSION_SIZE]);
/// Where appMove puts it: into /switch, or when it is not in its own folder, there.
void appOtherPlace(const CatalogPlugin* app, char path[MAX_PATH_LENGTH]);
/// Moves the program, and nothing else. Never over another file.
bool appMove(const CatalogPlugin* app);
/// As knownInstall.
bool appInstall(const CatalogPlugin* app, const KnownRelease* release, UpdateProgress progress,
                void (*before_install)(void), char* error, size_t error_size);
/// Deletes only its program, and its folder when nothing else is in it.
bool appDelete(const CatalogPlugin* app);
