// SPDX-License-Identifier: GPL-2.0-only
#include "sphaira.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "install.h"

/// Where Sphaira looks for itself.
#define APP_FILE "switch/sphaira/sphaira.nro"
/// Plays videos. A release has one file for both consoles.
#define VIDEO_FILE "config/sphaira/plugins/video.plugin"
/// Sphaira makes this folder when it is opened. Its settings are no sign: setReplaces can make
/// them.
#define THEMES_PATH SD_ROOT "/config/sphaira/themes"
#define SETTINGS_PATH SD_ROOT "/config/sphaira/config.ini"
#define MAX_SETTINGS 0x20000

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

bool sphairaWasOpened(void) {
    return fileExists(THEMES_PATH);
}

//-----------------------------------------------------------------------------
// The place of hbmenu
//-----------------------------------------------------------------------------

/// Changes its setting "Replace hbmenu on exit", so that it shows what is so, and does not take
/// the place again after hbmenu was put back.
static bool setReplaces(bool replaces) {
    static const char Section[] = "[config]", Key[] = "replace_hbmenu";
    char* old = fileExists(SETTINGS_PATH) ? readText(SETTINGS_PATH, MAX_SETTINGS) : calloc(1, 1);
    const size_t length = old ? strlen(old) : MAX_SETTINGS;
    char* text = length < MAX_SETTINGS - 1 ? malloc(length + 64) : NULL;
    if (!text) {
        free(old);
        return false;
    }
    // The line to replace, or where a new one belongs.
    const char *begin = NULL, *end = NULL;
    bool inside = false, found = false;
    for (const char* line = old; *line && !found;) {
        const char* next = line + strcspn(line, "\n");
        next += *next == '\n';
        const char* word = line + strspn(line, " \t");
        if (*word == '[') {
            inside = !strncasecmp(word, Section, strlen(Section));
            if (inside && !begin) begin = end = next;
        } else if (inside && !strncasecmp(word, Key, strlen(Key)) &&
                   strchr(" \t=", word[strlen(Key)])) {
            begin = line;
            end = next;
            found = true;
        }
        line = next;
    }
    const bool section = begin;
    if (!section) begin = end = old + length;
    // Without the line it does not replace hbmenu.
    bool ok = !found && !replaces;
    if (!ok) {
        snprintf(text, length + 64, "%.*s%s%s%s=%d\n%s", (int)(begin - old), old,
                 begin > old && begin[-1] != '\n' ? "\n" : "", section ? "" : "[config]\n", Key,
                 replaces, end);
        ok = replaceText(SETTINGS_PATH, text);
    }
    free(text);
    free(old);
    return ok;
}

/// Copies a file of the SD card into NEW_FOLDER, to be installed as another one.
static bool prepareCopy(const char* from, const char* name, FileList* files) {
    char source[MAX_PATH_LENGTH], copy[MAX_PATH_LENGTH];
    char hash[SHA256_TEXT_SIZE], copy_hash[SHA256_TEXT_SIZE];
    snprintf(source, sizeof(source), "%s/%s", SD_ROOT, from);
    snprintf(copy, sizeof(copy), "%s/%s", NEW_FOLDER, name);
    return copyFile(source, copy) && hashFile(source, hash) && hashFile(copy, copy_hash) &&
        !strcmp(hash, copy_hash) && addFile(files, name);
}

/// Whether the file is an app that could be the menu instead of Sphaira.
static bool isOther(const char* path) {
    char name[APP_NAME_SIZE];
    return readAppName(path, name) && strcmp(name, "sphaira");
}

bool sphairaSetMenu(bool menu, UpdateProgress progress, void (*before_install)(void),
                    char* error, size_t error_size) {
    static const char Spare[] = SD_ROOT "/" SPARE_HBMENU_FILE, Menu[] = SD_ROOT "/" HBMENU_FILE;
    static FileList files;
    const bool aside = isOther(Menu);
    files.count = 0;
    if (menu && !isSphaira(SD_ROOT "/" APP_FILE)) {
        snprintf(error, error_size, "Sphaira is not installed.");
        return false;
    }
    if (menu ? !aside && !isOther(Spare) : !isOther(Spare)) {
        snprintf(error, error_size, menu ? "There is no hbmenu to go back to. Copy " HBMENU_FILE
                 " from a kaiHEN release to the root of the SD card first."
                 : "hbmenu is gone: there is no /" SPARE_HBMENU_FILE ". Copy " HBMENU_FILE
                 " from a kaiHEN release there first.");
        return false;
    }
    if (!menu && !setReplaces(false)) {
        snprintf(error, error_size, "Sphaira's settings could not be changed. It would replace "
                 "hbmenu again.");
        return false;
    }
    progress("Copying the menu", "", -1);
    removeTree(WORK_FOLDER);
    // The menu comes last when it is replaced by Sphaira: hbmenu is safe then.
    bool ok = (!menu || !aside || prepareCopy(HBMENU_FILE, SPARE_HBMENU_FILE, &files)) &&
        prepareCopy(menu ? APP_FILE : SPARE_HBMENU_FILE, HBMENU_FILE, &files);
    const unsigned new_count = files.count;
    // Once hbmenu is back, nobody needs the other one.
    ok = ok && (menu || addFile(&files, SPARE_HBMENU_FILE));
    if (ok) {
        before_install();
        ok = installFiles(&files, new_count, progress);
    }
    if (ok && menu) setReplaces(true);
    if (!ok) snprintf(error, error_size, "The SD card is full or write-protected.");
    progress("Cleaning up", "", -1);
    removeTree(WORK_FOLDER);
    return ok;
}

//-----------------------------------------------------------------------------
// Installing it
//-----------------------------------------------------------------------------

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
    if (ok && sphairaIsMenu() && !(copyFile(NEW_FOLDER "/" APP_FILE, NEW_FOLDER "/" HBMENU_FILE) &&
                                   addFile(&files, HBMENU_FILE))) {
        snprintf(error, error_size, "The SD card is full.");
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
