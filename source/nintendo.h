// SPDX-License-Identifier: GPL-2.0-only
// Whether this console can reach Nintendo. If so, it should not be restarted: a
// system update could install, and remove kaiHEN.
#pragma once

#define NINTENDO_HOST "www.nintendo.com"
#define NINTENDO_ADDRESS "https://" NINTENDO_HOST

typedef enum {
    Nintendo_Checking,
    Nintendo_Reachable,
    Nintendo_Unclear, ///< Something answers, but does not prove to be Nintendo.
    Nintendo_Blocked, ///< The console is online, but nothing answers.
    Nintendo_Offline,
} NintendoStatus;

/// Connects to the address, and sends no request. It needs sockets.
NintendoStatus nintendoCheck(const char* address);
/// The status in a few words.
const char* nintendoText(NintendoStatus status);
/// Why the console should not be restarted, or null.
const char* nintendoWarning(NintendoStatus status);
