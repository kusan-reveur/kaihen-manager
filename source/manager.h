// SPDX-License-Identifier: GPL-2.0-only
// The updates of this app itself, from its own repository's releases.
#pragma once

#include "github.h"
#include "notes.h"
#include "update.h"

typedef struct {
    char version[32]; ///< Without a "v" before it.
    GithubFile file;
    char notes[NOTES_SIZE];
} ManagerRelease;

/// This app's version.
const char* managerVersion(void);
/// Whether this is a build for testing, whose version says so.
bool managerIsTest(void);
/// Whether a release has a newer one. False when it is no version.
bool managerIsNewer(const char* version);

/// This app's file. argument is main's first one, or null. False when there is
/// no such file.
bool managerPath(const char* argument, char* path, size_t size);

/// Asks for the latest release. Never UpdateResult_Installed.
UpdateResult managerCheck(const char* server, UpdateProgress progress, ManagerRelease* release,
                          char* error, size_t error_size);

/// Replaces the file. False when nothing has changed: error says why. Calls
/// before_install once the download is complete and checked.
bool managerInstall(const ManagerRelease* release, const char* path, UpdateProgress progress,
                    void (*before_install)(void), char* error, size_t error_size);
