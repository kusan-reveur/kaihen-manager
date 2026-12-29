// SPDX-License-Identifier: GPL-2.0-only
// Ultrahand, an overlay menu by ppkantorski: installs and updates it from its
// releases on GitHub. It has two parts: a plugin that kaiHEN starts, and the menu
// that this one opens over games.
#pragma once

#include "github.h"
#include "notes.h"
#include "update.h"

#define ULTRAHAND_REPOSITORY "ppkantorski/Ultrahand-Overlay"
/// The plugin's name.
#define ULTRAHAND_PLUGIN "nx-ovlloader"
/// How to open it, unless the user has changed that in its settings.
#define ULTRAHAND_OPEN "ZL + ZR + Down, or hold the C button"

typedef struct {
    char version[32]; ///< Without a "v" before it.
    GithubFile file;
    bool prerelease;
    char notes[NOTES_SIZE];
} UltrahandRelease;

/// Whether both parts are there, for Switch 2. The version is empty when its file
/// does not say it.
bool ultrahandInstalled(char version[APP_VERSION_SIZE]);

/// Asks for the newest release with files for Switch 2: a prerelease only when no
/// other one has them. Never UpdateResult_Installed.
UpdateResult ultrahandCheck(const char* server, UpdateProgress progress,
                            UltrahandRelease* release, char* error, size_t error_size);

/// Deletes the plugin, which no longer runs, and the menu. The user's settings, packages
/// and other overlays stay.
bool ultrahandDelete(void);

/// Installs the release's files. The user's settings, packages and sounds stay, and
/// whether the plugin starts by itself. False when nothing has changed: error says why.
/// Calls before_install before the first file is replaced.
bool ultrahandInstall(const UltrahandRelease* release, UpdateProgress progress,
                      void (*before_install)(void), char* error, size_t error_size);
