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
    Detail_Notes, ///< Opens UiScreen_Info.
    Detail_Versions ///< Lists the releases.
} Detail;

#define MAX_DETAIL_ROWS 3

typedef struct {
    UiFact facts[UI_FACTS];
    unsigned fact_count, most_facts;
    UiRow rows[MAX_DETAIL_ROWS]; ///< Only what can be pressed.
    Detail what[MAX_DETAIL_ROWS];
    unsigned row_count;
} Details;

/// Only after knownLoad.
void detailsFill(Known known, Details* details);
