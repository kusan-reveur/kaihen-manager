// SPDX-License-Identifier: GPL-2.0-only
// Installs the plugins of the catalog, and deletes them. See known.h.
#pragma once

#include "known.h"

/// What listedDelete does.
#define LISTED_REMOVE "The plugin, everything in its folder, and what this app installed with " \
    "it. Other files of it stay."

/// Whether the plugin is there. The version is empty unless this app installed it, and nothing
/// has replaced it since.
bool listedInstalled(const char* plugin, char version[KNOWN_VERSION_SIZE]);
/// Whether the release is not the installed one, or an older one.
bool listedIsNewer(const char* plugin, const char* published, const char* sha256);
/// As knownInstall.
bool listedInstall(const CatalogPlugin* plugin, const KnownRelease* release,
                   UpdateProgress progress, void (*before_install)(void), char* error,
                   size_t error_size);
/// Whether this app installed it, also when the catalog no longer has it.
bool listedByThisApp(const char* plugin);
/// Deletes a plugin, and what this app installed with it. It can be any plugin.
bool listedDelete(const char* plugin);
