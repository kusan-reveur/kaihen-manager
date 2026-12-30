// SPDX-License-Identifier: GPL-2.0-only
#include "sphaira.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "install.h"

/// Where Sphaira looks for itself.
#define APP_FILE "switch/sphaira/sphaira.nro"
/// Plays videos. A release has one file for both consoles.
#define VIDEO_FILE "config/sphaira/plugins/video.plugin"

static bool isSphaira(const char* path) {
    char name[APP_NAME_SIZE];
    return readAppName(path, name) && !strcmp(name, "sphaira") && isSwitch2App(path);
}

bool sphairaInstalled(char version[APP_VERSION_SIZE]) {
    version[0] = '\0';
    if (!isSphaira(SD_ROOT "/" APP_FILE)) return false;
    readAppVersion(SD_ROOT "/" APP_FILE, version);
    return true;
}

bool sphairaIsMenu(void) {
    return isSphaira(SD_ROOT "/" HBMENU_FILE);
}

bool sphairaDelete(void) {
    unlink(SD_ROOT "/" APP_FILE);
    if (fileExists(SD_ROOT "/" APP_FILE)) return false;
    unlink(SD_ROOT "/" VIDEO_FILE);
    // Only when nothing else is in it.
    rmdir(SD_ROOT "/switch/sphaira");
    return true;
}

/// The zip has the one for Switch 1 where it belongs on the SD card, and that for Switch 2
/// in a folder of its own.
static const char* place(void* context, const char* name, const FileList* files) {
    (void)context;
    (void)files;
    return !strcmp(name, "nx2/" APP_FILE) ? APP_FILE : !strcmp(name, VIDEO_FILE) ? VIDEO_FILE : NULL;
}

bool sphairaInstall(const KnownRelease* release, UpdateProgress progress,
                    void (*before_install)(void), char* error, size_t error_size) {
    static FileList files;
    char name[64];
    files.count = 0;
    snprintf(name, sizeof(name), "Sphaira %s", release->version);
    removeTree(WORK_FOLDER);
    bool ok = githubDownload(&release->file, ZIP_FILE, name, progress, error, error_size);
    if (ok && !installUnpack(ZIP_FILE, place, NULL, &files, progress)) {
        snprintf(error, error_size, "The release could not be unpacked. The SD card is full, or "
                 "the zip is damaged.");
        ok = false;
    }
    if (ok && !isSphaira(NEW_FOLDER "/" APP_FILE)) {
        snprintf(error, error_size, "The zip has no Sphaira for Switch 2.");
        ok = false;
    }
    if (ok) {
        // Its version counts: after a power cut the update is offered again.
        installLast(&files, files.count, APP_FILE);
        before_install();
        ok = installFiles(&files, files.count, progress);
        if (!ok)
            snprintf(error, error_size, "The files could not be replaced. The old ones were put "
                     "back.");
    }
    progress("Cleaning up", "", -1);
    removeTree(WORK_FOLDER);
    return ok;
}
