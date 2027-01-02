// SPDX-License-Identifier: GPL-2.0-only
// What GitHub said about the newest releases, for the menu and for the list of apps and plugins.
// GitHub allows 60 questions per hour for a whole network, so the answers are also kept on the SD
// card, and count for LATEST_HOURS there. What the user starts, such as Check for update, always
// asks. A thread does latestAsk, beside the screen, and only the screen's thread the rest, except
// for the latestRemember functions, which the worker thread uses while neither of them runs.
#pragma once

#include "known.h"
#include "manager.h"
#include "update.h"

#define LATEST_HOURS 8

/// Notes which installed ones have no answer yet, and returns their number. Takes what knownLoad
/// returned.
unsigned latestPrepare(unsigned known_count);
/// Asks for these, until stop says so, or for the second time none comes: the console may be
/// offline. Needs nothing that the screen's thread can change meanwhile.
void latestAsk(const char* server, bool (*stop)(void));
/// Takes over the answers. Only when latestAsk has ended, as latestPrepare.
void latestFinish(void);
/// Another check has found the newest release.
void latestRemember(Known known, const KnownRelease* release);
/// UpdateResult_Failed when nothing is known, also when nothing says the installed version.
/// version is that of an update.
UpdateResult latestResult(Known known, const char* installed, const char** version);

/// The same for the latest kaiHEN from a source. Of the release only its source, version, date and
/// SHA-256 are kept, which is what updateCompare needs: it cannot be installed.
bool latestRecallHen(const char* source, UpdateRelease* release);
void latestRememberHen(const UpdateRelease* release);
/// And for this app, of which only the version is kept.
bool latestRecallApp(ManagerRelease* release);
void latestRememberApp(const ManagerRelease* release);
/// The user does not want this version of the app, so the start does not ask about it again.
void latestDeclineApp(const char* version);
bool latestDeclinedApp(const char* version);
