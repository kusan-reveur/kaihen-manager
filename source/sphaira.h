// SPDX-License-Identifier: GPL-2.0-only
// Sphaira, a homebrew menu that ITotalJustice began. It is installed beside hbmenu, and can
// take its place by itself. See known.h.
#pragma once

#include "known.h"

/// Whether it is there, for Switch 2.
bool sphairaInstalled(char version[APP_VERSION_SIZE]);
/// Whether it is in hbmenu's place. It updates that copy from the installed one.
bool sphairaIsMenu(void);
/// What is in hbmenu's place stays, and the user's settings.
bool sphairaDelete(void);
/// As knownInstall.
bool sphairaInstall(const KnownRelease* release, UpdateProgress progress,
                    void (*before_install)(void), char* error, size_t error_size);
