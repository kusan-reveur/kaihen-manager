// SPDX-License-Identifier: GPL-2.0-only
// Home Tiles, by ItsNerisma: a plugin that puts homebrew on the HOME Menu, and an app
// that hides some of it. See known.h.
#pragma once

#include "known.h"

#define HOME_TILES_PLUGIN "sw2-home-tiles"
/// SeedSwap's plugin, for its games on the HOME Menu. Both change the same code of the file
/// system process, and leave alone what the other one has changed there.
#define HOME_TILES_RIVAL "seedswap-sig"

bool homeTilesInstalled(char version[APP_VERSION_SIZE]);
/// Its files do not say their version. When the installed plugin is the release's, that is
/// written down.
void homeTilesRecognize(const KnownRelease* release);
bool homeTilesDelete(void);
bool homeTilesInstall(const KnownRelease* release, UpdateProgress progress,
                      void (*before_install)(void), char* error, size_t error_size);
