// SPDX-License-Identifier: GPL-2.0-only
// Whether Nintendo's blacklist keeps the games from starting that start kaiHEN.
// This app only reads it.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// The games that kaiHEN can be started with.
#define BLACKLIST_GAMES 4

typedef enum {
    Blacklist_Unknown, ///< Not every list could be read, and the others do not have it.
    Blacklist_Allowed,
    Blacklist_Blocked,
} BlacklistStatus;

typedef struct {
    struct {
        const char* name;
        BlacklistStatus status;
        char reason[64]; ///< When it is blocked.
    } games[BLACKLIST_GAMES];
    bool found;      ///< At least one list was read. The rest is about the newest.
    uint32_t version;
    bool downloaded; ///< It came without a system update.
    uint32_t loaded; ///< The version that the console uses until it restarts, or 0.
} Blacklist;

/// Reads the console's lists.
void blacklistCheck(Blacklist* blacklist);

/// The same for lists that were read already. One that is null is missing.
/// complete: no other list can be there. firmware may be null.
void blacklistRead(const char* system, const char* download, bool complete, uint32_t loaded,
                   const uint8_t firmware[3], Blacklist* blacklist);

const char* blacklistWord(BlacklistStatus status);
/// Why a restart might block kaiHEN, or null.
const char* blacklistWarning(const Blacklist* blacklist);
/// What to do after an installation that needs a restart.
void blacklistAdvice(const Blacklist* blacklist, char* text, size_t size);
/// Everything that is known, in lines.
void blacklistDescribe(const Blacklist* blacklist, char* text, size_t size);
