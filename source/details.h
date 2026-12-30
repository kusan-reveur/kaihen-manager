// SPDX-License-Identifier: GPL-2.0-only
// The screen behind Info: what an app or a plugin is, where it is, and tips from the catalog. The
// tips say where another app has a setting. Nothing here changes that app's settings.
#pragma once

#include "known.h"
#include "ui.h"

/// What a row does when it is pressed.
typedef enum {
    Detail_None,
    Detail_Menu, ///< Makes Sphaira the homebrew menu, or puts hbmenu back. See UiRow.on.
    Detail_Notes ///< Opens UiScreen_Info.
} Detail;

/// Fills at most max rows, at least 4, and returns their number. Only after knownLoad.
unsigned detailsFill(Known known, UiRow* rows, Detail* details, unsigned max);
