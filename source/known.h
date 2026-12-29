// SPDX-License-Identifier: GPL-2.0-only
// The plugins that this app installs and updates by itself, from their releases on
// GitHub. They are other people's.
#pragma once

#include "github.h"
#include "notes.h"
#include "update.h"

typedef enum { Known_Ultrahand, Known_HomeTiles, Known_Count } Known;

/// Texts for the user, and where it comes from.
typedef struct {
    const char* title;
    const char* repository;
    const char* plugin; ///< Its name for kaiHEN.
    const char* about;  ///< In the list, before it is installed.
    const char* hint;   ///< In the list, after that.
    const char* offer;  ///< What it is and by whom.
    const char* stays;  ///< What an update leaves as it is.
    const char* use;    ///< Once it runs.
    const char* remove; ///< What is deleted, and what is not.
    const char* files[2]; ///< Of a release. The second one can be missing.
} KnownPlugin;
extern const KnownPlugin KnownPlugins[Known_Count];

typedef struct {
    char version[32];    ///< Without a "v" before it.
    GithubFile files[2]; ///< In the order of KnownPlugin.files. A missing one has no name.
    bool prerelease;
    char notes[NOTES_SIZE];
} KnownRelease;

/// Whether all that it needs is there. The version is empty when nothing says it.
bool knownInstalled(Known known, char version[APP_VERSION_SIZE]);

/// Asks for the newest release with the files: a prerelease only when no other one has
/// them. Never UpdateResult_Installed.
UpdateResult knownCheck(const char* server, Known known, UpdateProgress progress,
                        KnownRelease* release, char* error, size_t error_size);

/// Installs the release's files. The user's settings stay, and whether the plugin starts
/// by itself. False when nothing has changed: error says why. Calls before_install before
/// the first file is replaced.
bool knownInstall(Known known, const KnownRelease* release, UpdateProgress progress,
                  void (*before_install)(void), char* error, size_t error_size);

/// Deletes the plugin, which no longer runs, and what belongs to it. The user's settings
/// stay.
bool knownDelete(Known known);
