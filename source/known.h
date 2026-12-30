// SPDX-License-Identifier: GPL-2.0-only
// The plugins that this app installs and updates by itself, from their releases on
// GitHub: Ultrahand, which it knows best, and those of the catalog. And homebrew apps: Sphaira,
// and those of the catalog. They are other people's.
#pragma once

#include "catalog.h"
#include "github.h"
#include "notes.h"
#include "update.h"

/// A number for knownPlugin. The apps and plugins of the catalog follow.
typedef unsigned Known;
#define KNOWN_SPHAIRA 0u
#define KNOWN_ULTRAHAND 1u
#define KNOWN_LISTED 2u ///< The first one of the catalog.
#define MAX_KNOWN (KNOWN_LISTED + MAX_CATALOG_PLUGINS)
#define KNOWN_VERSION_SIZE 32

typedef struct {
    char version[KNOWN_VERSION_SIZE]; ///< Without a "v" before it.
    char published[32]; ///< As GitHub writes it: 2026-12-19T02:19:29Z.
    GithubFile file;
    bool prerelease;
    /// The newest without a known problem that is not a prerelease, if there is one.
    bool latest;
    char skipped[KNOWN_VERSION_SIZE]; ///< Of the latest: a newer one with a known problem, or empty.
    char notes[NOTES_SIZE];
} KnownRelease;

/// Texts for the user, and where it comes from.
typedef struct {
    const char* title;
    const char* repository;
    const char* plugin;  ///< Its name for kaiHEN. That of an app is no plugin's.
    bool app;            ///< An app for hbmenu: nothing that kaiHEN starts and stops.
    const char* author;
    const char* file;    ///< Of a release. One * stands for any text.
    const char* about;   ///< What it is. Without a period, as the next one.
    const char* line;    ///< For its row once it is installed: what nobody knows, or about.
    const char* use;     ///< What to do after the installation, or empty.
    const char* warning; ///< Or empty.
    const char* stays;   ///< What an update leaves as it is.
    const char* remove;  ///< What is deleted, and what is not.
    const CatalogPlugin* listed; ///< Null for those that are not in the catalog.
} KnownPlugin;

/// Takes over the catalog, looks whether Sphaira is the menu, and returns how many there
/// are. Only while no thread uses them.
unsigned knownLoad(void);
/// It stays as it is until the next knownLoad.
const KnownPlugin* knownPlugin(Known known);

/// The file of an app, for hbmenu's loader.
void knownProgram(Known known, char* path, size_t size);

/// Whether all that it needs is there. The version is empty when nothing says it.
bool knownInstalled(Known known, char version[KNOWN_VERSION_SIZE]);

/// Why the catalog says not to use this version, or null.
const char* knownProblem(Known known, const char* version);
/// The same for the installed one. Null when nothing is installed, or its version is not known.
const char* knownInstalledProblem(Known known);

/// Asks for the newest release with the file and without a known problem: a prerelease only when no
/// other one has it. Only asks, and needs nothing that knownLoad changes. The title is that of
/// KnownPlugin. False when there is none: error says why.
bool knownFind(const char* server, const char* title, const char* repository, const char* file,
               KnownRelease* release, char* error, size_t error_size);
/// All of the last releases with the file that can be for Switch 2, the newest first. Null when there
/// is none: error says why. They stay until the next question about any app or plugin.
const KnownRelease* knownReleases(const char* server, Known known, UpdateProgress progress,
                                  unsigned* count, char* error, size_t error_size);
/// Whether it is this release that is installed, as far as that is known.
bool knownIsInstalled(Known known, const KnownRelease* release);
/// Whether a release is newer than what is installed, or nothing is.
bool knownIsNewer(Known known, const char* version, const char* published, const char* sha256);
/// Whether to offer it: also an older one than an installed one with a known problem.
bool knownIsBetter(Known known, const char* version, const char* published, const char* sha256);
/// Finds one, and says whether to offer it. Never UpdateResult_Installed.
UpdateResult knownCheck(const char* server, Known known, UpdateProgress progress,
                        KnownRelease* release, char* error, size_t error_size);

/// Installs the release's files. The user's settings stay, and whether the plugin starts
/// by itself. False when nothing has changed: error says why. Calls before_install before
/// the first file is replaced.
bool knownInstall(Known known, const KnownRelease* release, UpdateProgress progress,
                  void (*before_install)(void), char* error, size_t error_size);

/// Deletes the plugin, which no longer runs, and what belongs to it. The user's settings
/// stay.
bool knownDelete(Known known);
