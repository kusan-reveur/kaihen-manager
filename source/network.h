// SPDX-License-Identifier: GPL-2.0-only
// Which sites this console can reach. With nintendo.com it should not be
// restarted: that might block kaiHEN, as a system update could install.
#pragma once

#include <stdbool.h>

#define GOOGLE_ADDRESS "https://www.google.com"
#define NINTENDO_ADDRESS "https://www.nintendo.com"

typedef enum {
    Site_Checking,
    Site_Ok,
    Site_Nok,
    Site_Unclear, ///< Something answers, and this console cannot tell who.
} SiteStatus;

typedef struct {
    SiteStatus google, nintendo;
} Network;

/// Connects to both, and sends no request. It needs sockets.
Network networkCheck(const char* google, const char* nintendo);
/// Whether a restart should wait.
bool networkWarns(Network network);
/// The lines on the screen.
const char* networkGoogleText(Network network);
const char* networkNintendoText(Network network);
