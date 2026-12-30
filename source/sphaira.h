// SPDX-License-Identifier: GPL-2.0-only
// Sphaira, a homebrew menu that ITotalJustice began. It is installed beside hbmenu, and can
// take its place. See known.h.
#pragma once

#include "known.h"

/// Whether it is there, for Switch 2.
bool sphairaInstalled(char version[APP_VERSION_SIZE]);
/// Whether it is in hbmenu's place.
bool sphairaIsMenu(void);
/// Whether the user has opened it before, so that it is known to start.
bool sphairaWasOpened(void);
/// Puts the installed one into hbmenu's place, and hbmenu aside, or hbmenu back. False when
/// nothing has changed: error says why. Calls before_install before the first file is replaced.
bool sphairaSetMenu(bool menu, UpdateProgress progress, void (*before_install)(void),
                    char* error, size_t error_size);
/// The user's settings stay. When it is the menu, hbmenu must be put back first.
bool sphairaDelete(void);
/// As knownInstall. Also replaces the one in hbmenu's place.
bool sphairaInstall(const KnownRelease* release, UpdateProgress progress,
                    void (*before_install)(void), char* error, size_t error_size);
