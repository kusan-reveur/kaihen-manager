// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "backup.h"
#include "files.h"
#include "github.h"
#include "notes.h"
#include "sources.h"

typedef enum {
    UpdateResult_Failed,    ///< Nothing on the SD card has changed. error says why.
    UpdateResult_Current,   ///< No newer release.
    UpdateResult_Available, ///< updateInstall can install the release.
    UpdateResult_Installed,
} UpdateResult;

typedef struct {
    char version[64]; ///< What was installed.
    bool no_reload;   ///< kaiHEN cannot reload into it: the console must restart.
    bool zip_left;    ///< updateInstallZip could not delete the zip.
    bool had_backup;  ///< updateBackup: there was one with the same files already.
    bool other_menu;  ///< The user has another menu in hbmenu's place, which stays.
    char error[512];
} UpdateInfo;

/// A release on GitHub. One with several zips counts as several.
typedef struct {
    char source[SOURCE_NAME_SIZE];
    char version[64];   ///< Its tag, without a "v" before it.
    GithubFile file;    ///< The zip.
    char published[32]; ///< 2026-12-19T02:19:29Z
    double megabytes;
    bool prerelease;
    bool latest;       ///< The newest that is not a prerelease.
    bool installed;    ///< This app installed it, and it still is.
    bool same_version; ///< The installed one's origin is not known, but it has this version.
    bool older;        ///< Older than the installed one, as far as that is known.
    char notes[NOTES_SIZE];
} UpdateRelease;

/// A zip with kaiHEN's files on the SD card's root.
typedef struct {
    char name[256];
    char folder[256]; ///< What the zip has before "kaihen/": "sdcard/" in a release.
    char version[64]; ///< From its system.json, or "unknown". The zip's name only matters
                      ///< when that has none, or a date and the name none.
    double megabytes;
    bool latest;      ///< No other zip has a newer version.
    bool installed;   ///< The installed version.
    bool older;       ///< Older than the installed version.
    bool no_reload;   ///< kaiHEN cannot reload into it: the console must restart.
} UpdateZip;

/// The version in /kaihen/system.json, or "unknown".
void updateInstalledVersion(char* version, size_t size);

/// The source of the installed kaiHEN. Empty when this app did not install it.
void updateInstalledSource(char* source, size_t size);

/// Whether the installed kaiHEN is 1.0.0 or newer. Before that, versions are dates.
bool updateIsNumbered(void);

/// Whether an autoloader that loads the plugins with the installed kaiHEN may not do so with
/// this version. All of them start 1.0.0, but not each loads the plugins.
bool updateMayLosePlugins(const char* version);

/// Whether kaiHEN can reload into the files on the SD card. False after a
/// release without hot reload was installed.
bool updateCanReload(void);

/// Asks the server, which is GITHUB_SERVER except in the host test, for the
/// source's latest release. It reads nothing on the SD card, so it can run beside
/// the menu.
bool updateLatest(const char* server, const char* source, UpdateRelease* release, char* error,
                  size_t error_size);
/// Compares the latest release with the installed kaiHEN: UpdateResult_Available
/// or UpdateResult_Current.
UpdateResult updateCompare(UpdateRelease* release);

/// Both, for the chosen source. It changes nothing. Versions of different
/// sources say nothing about each other: when the installed kaiHEN is known to
/// be from another source, the release is always available.
UpdateResult updateCheck(const char* server, UpdateProgress progress, UpdateRelease* release,
                         UpdateInfo* info);

/// Asks for the chosen source's releases, the newest first. They stay until the
/// next call. Null after a failure, or when there are none: info->error says
/// why. It changes nothing.
const UpdateRelease* updateListReleases(const char* server, UpdateProgress progress,
                                        unsigned* count, UpdateInfo* info);

/// Installs a release: downloads its zip, checks it, puts the files of its
/// kaihen/ folder in place, and its bootstrap.bin in /kaihen/bin, where some
/// acquisition tools read it, and deletes what is left. No other file on the SD
/// card changes, except this app's own record of what it installed. It also
/// installs a release that kaiHEN cannot reload into. First it makes a backup of
/// the installed kaiHEN: without one nothing is installed.
/// before_install is called before the first file is replaced.
UpdateResult updateInstall(const UpdateRelease* release, UpdateProgress progress,
                           void (*before_install)(void), UpdateInfo* info);

/// Looks into every zip on the SD card's root for kaiHEN's files. Returns
/// those that have them, the newest version first, until the next call. It
/// changes nothing.
const UpdateZip* updateFindZips(UpdateProgress progress, unsigned* count);

/// As updateInstall, with a zip that updateFindZips found. A failure never
/// deletes the zip.
UpdateResult updateInstallZip(const UpdateZip* zip, bool delete_zip, UpdateProgress progress,
                              void (*before_install)(void), UpdateInfo* info);

/// Deletes a zip that updateFindZips found. False when it is still there.
bool updateDeleteZip(const UpdateZip* zip);

/// Makes a backup of the installed kaiHEN.
bool updateBackup(UpdateProgress progress, UpdateInfo* info);

/// Puts a backup's files back, after a backup of the installed ones. kaiHEN then
/// has the same files as when the backup was made, and no others.
UpdateResult updateRestore(const Backup* backup, UpdateProgress progress,
                           void (*before_install)(void), UpdateInfo* info);
