// SPDX-License-Identifier: GPL-2.0-only
// Ultrahand, an overlay menu by ppkantorski. It has two parts: a plugin that kaiHEN
// starts, and the menu that this one opens over games. See known.h.
#pragma once

#include "known.h"

#define ULTRAHAND_PLUGIN "nx-ovlloader"
/// Below the SD card's root.
#define ULTRAHAND_MENU "switch/.overlays/ovlmenu.ovl"
/// How to open it, unless the user has changed that in its settings.
#define ULTRAHAND_OPEN "ZL + ZR + Down, or hold the C button"

/// Whether both parts are there, for Switch 2.
bool ultrahandInstalled(char version[APP_VERSION_SIZE]);
/// The user's settings, packages and other overlays stay.
bool ultrahandDelete(void);
/// The user's settings, packages and sounds stay.
bool ultrahandInstall(const KnownRelease* release, UpdateProgress progress,
                      void (*before_install)(void), char* error, size_t error_size);
