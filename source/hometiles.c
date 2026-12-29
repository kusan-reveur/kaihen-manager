// SPDX-License-Identifier: GPL-2.0-only
#include "hometiles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "install.h"
#include "plugins.h"

#define APP_FILE "switch/sw2-home-tiles/sw2-tile-manager.nro"
/// Which app has which tile. Its README says to back this up before an update.
#define TILES_FILE "switch/sw2-home-tiles/config/ids.txt"
#define TILES_BACKUP "config/kaihen-manager/home-tiles-ids.txt"
/// The plugin's version and SHA-256. It counts while the file still is the same.
#define VERSION_FILE "config/kaihen-manager/home-tiles.txt"

static bool hashPlugin(char hex[SHA256_TEXT_SIZE]) {
    char name[MAX_NAME], path[MAX_PATH_LENGTH];
    if (!pluginExists(HOME_TILES_PLUGIN)) return false;
    pluginPlace(HOME_TILES_PLUGIN, name, sizeof(name));
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, name);
    return hashFile(path, hex);
}

static void describe(const char* version, const char* hash, char* text, size_t size) {
    snprintf(text, size, "%s %s\n", version, hash);
}

bool homeTilesInstalled(char version[APP_VERSION_SIZE]) {
    char hash[SHA256_TEXT_SIZE], expected[128];
    version[0] = '\0';
    if (!pluginExists(HOME_TILES_PLUGIN)) return false;
    char* text = readText(SD_ROOT "/" VERSION_FILE, sizeof(expected));
    const size_t length = text ? strcspn(text, " ") : 0;
    if (length && length < APP_VERSION_SIZE && hashPlugin(hash)) {
        memcpy(version, text, length);
        version[length] = '\0';
        describe(version, hash, expected, sizeof(expected));
        if (strcmp(text, expected)) version[0] = '\0';
    }
    free(text);
    return true;
}

void homeTilesRecognize(const KnownRelease* release) {
    char hash[SHA256_TEXT_SIZE], text[128];
    if (!hashPlugin(hash) || strcmp(hash, release->files[0].sha256)) return;
    describe(release->version, hash, text, sizeof(text));
    if (makeParents(SD_ROOT "/" VERSION_FILE)) replaceText(SD_ROOT "/" VERSION_FILE, text);
}

bool homeTilesDelete(void) {
    if (!pluginDelete(HOME_TILES_PLUGIN)) return false;
    unlink(SD_ROOT "/" VERSION_FILE);
    unlink(SD_ROOT "/" APP_FILE);
    return !fileExists(SD_ROOT "/" APP_FILE);
}

static bool isPlugin(const char* path) {
    char start[4];
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    const bool result = fread(start, sizeof(start), 1, file) == 1 && !memcmp(start, "NSO0", 4);
    fclose(file);
    return result;
}

bool homeTilesInstall(const KnownRelease* release, UpdateProgress progress,
                      void (*before_install)(void), char* error, size_t error_size) {
    static FileList files;
    char place[MAX_NAME], plugin[MAX_PATH_LENGTH], name[64], text[128];
    char version[APP_VERSION_SIZE];
    const bool has_app = release->files[1].name[0];
    files.count = 0;
    snprintf(name, sizeof(name), "Home Tiles %s", release->version);
    pluginPlace(HOME_TILES_PLUGIN, place, sizeof(place));
    snprintf(plugin, sizeof(plugin), "%s/%s", NEW_FOLDER, place);
    describe(release->version, release->files[0].sha256, text, sizeof(text));
    removeTree(WORK_FOLDER);
    bool ok = githubDownload(&release->files[0], plugin, name, progress, error, error_size) &&
        (!has_app || githubDownload(&release->files[1], NEW_FOLDER "/" APP_FILE, name, progress,
                                    error, error_size));
    if (ok && (!isPlugin(plugin) ||
               (has_app && !readAppVersion(NEW_FOLDER "/" APP_FILE, version)))) {
        snprintf(error, error_size, "The release's files are not a plugin and its app.");
        ok = false;
    }
    if (ok && (!makeParents(NEW_FOLDER "/" VERSION_FILE) ||
               !replaceText(NEW_FOLDER "/" VERSION_FILE, text))) {
        snprintf(error, error_size, "The SD card is full or write-protected.");
        ok = false;
    }
    if (ok) {
        // The version last: after a power cut the update is offered again.
        if (has_app) addFile(&files, APP_FILE);
        addFile(&files, place);
        addFile(&files, VERSION_FILE);
        if (fileExists(SD_ROOT "/" TILES_FILE))
            copyFile(SD_ROOT "/" TILES_FILE, SD_ROOT "/" TILES_BACKUP);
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
