// SPDX-License-Identifier: GPL-2.0-only
// Which of the installed apps and plugins of known.h have an update, for their list. Each is asked
// about once, beside the screen: a thread does latestAsk, and only the screen's thread the rest.
#pragma once

#include "known.h"

/// Notes which installed ones have no answer yet, and returns their number. Takes what knownLoad
/// returned.
unsigned latestPrepare(unsigned known_count);
/// Asks for these, until stop says so, or for the second time none comes: the console may be
/// offline. Needs nothing that the screen's thread can change meanwhile.
void latestAsk(const char* server, bool (*stop)(void));
/// Takes over the answers. Only when latestAsk has ended, as latestPrepare.
void latestFinish(void);
/// Another check has found the newest release. Only while neither latestAsk nor the screen's thread
/// uses the answers.
void latestRemember(Known known, const KnownRelease* release);
/// UpdateResult_Failed when nothing is known, also when nothing says the installed version.
/// version is that of an update.
UpdateResult latestResult(Known known, const char* installed, const char** version);
