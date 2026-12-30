// SPDX-License-Identifier: GPL-2.0-only
#include "apps.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "install.h"

/// Its program, below the SD card's root.
static void appFile(const char* app, char name[MAX_NAME]) {
    snprintf(name, MAX_NAME, "%s/%s.nro", app, app + strlen(APPS_FOLDER));
}

bool appElsewhere(const CatalogPlugin* app, char path[MAX_PATH_LENGTH]) {
    const int length = (int)strlen(app->file) - (int)strlen(".nro");
    char name[MAX_NAME];
    appFile(app->plugin, name);
    snprintf(path, MAX_PATH_LENGTH, "%s/%s", SD_ROOT, name);
    if (isSwitch2App(path)) return false;
    for (int i = 0; i < 3; i++) {
        if (i == 0) snprintf(name, sizeof(name), APPS_FOLDER "%s", app->file);
        if (i == 1) snprintf(name, sizeof(name), "%s/%s", app->plugin, app->file);
        if (i == 2)
            snprintf(name, sizeof(name), APPS_FOLDER "%.*s/%s", length, app->file, app->file);
        snprintf(path, MAX_PATH_LENGTH, "%s/%s", SD_ROOT, name);
        if (catalogMayPlace(name) && isSwitch2App(path)) return true;
    }
    return false;
}

bool appMove(const CatalogPlugin* app) {
    char name[MAX_NAME], from[MAX_PATH_LENGTH], to[MAX_PATH_LENGTH];
    appFile(app->plugin, name);
    snprintf(to, sizeof(to), "%s/%s", SD_ROOT, name);
    if (!appElsewhere(app, from) || fileExists(to) || !makeParents(to) || rename(from, to))
        return false;
    // Its old folder, when nothing else is in it.
    *strrchr(from, '/') = '\0';
    if (strcmp(from, SD_ROOT "/switch")) rmdir(from);
    return true;
}

bool appInstalled(const CatalogPlugin* app, char version[APP_VERSION_SIZE]) {
    char name[MAX_NAME], path[MAX_PATH_LENGTH];
    appFile(app->plugin, name);
    if (!appElsewhere(app, path)) snprintf(path, sizeof(path), "%s/%s", SD_ROOT, name);
    version[0] = '\0';
    if (!isSwitch2App(path)) return false;
    readAppVersion(path, version);
    return true;
}

bool appInstall(const CatalogPlugin* app, const KnownRelease* release, UpdateProgress progress,
                void (*before_install)(void), char* error, size_t error_size) {
    static FileList files;
    char name[MAX_NAME], path[MAX_PATH_LENGTH], title[96];
    appFile(app->plugin, name);
    snprintf(path, sizeof(path), "%s/%s", NEW_FOLDER, name);
    snprintf(title, sizeof(title), "%s %s", app->name, release->version);
    files.count = 0;
    addFile(&files, name);
    removeTree(WORK_FOLDER);
    bool ok = githubDownload(&release->file, path, title, progress, error, error_size);
    if (ok && !isSwitch2App(path)) {
        snprintf(error, error_size, "The release has no %s for Switch 2.", app->name);
        ok = false;
    }
    if (ok) {
        before_install();
        ok = installFiles(&files, files.count, progress);
        if (!ok)
            snprintf(error, error_size, "The file could not be replaced. The old one was put "
                     "back.");
    }
    progress("Cleaning up", "", -1);
    removeTree(WORK_FOLDER);
    return ok;
}

bool appDelete(const char* app) {
    char name[MAX_NAME], path[MAX_PATH_LENGTH];
    appFile(app, name);
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, name);
    unlink(path);
    if (fileExists(path)) return false;
    *strrchr(path, '/') = '\0';
    rmdir(path);
    return true;
}
