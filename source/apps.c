// SPDX-License-Identifier: GPL-2.0-only
#include "apps.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "install.h"

/// Its program in its own folder, below the SD card's root.
static void ownFile(const CatalogPlugin* app, char name[MAX_NAME]) {
    snprintf(name, MAX_NAME, "%s/%s.nro", app->plugin, app->plugin + strlen(APPS_FOLDER));
}

/// Its program, below the SD card's root. In its own folder when it is nowhere.
static void appFile(const CatalogPlugin* app, char name[MAX_NAME]) {
    const int length = (int)strlen(app->file) - (int)strlen(".nro");
    for (int i = 0; i < 5; i++) {
        if (i == 0) ownFile(app, name);
        if (i == 1) snprintf(name, MAX_NAME, "%s.nro", app->plugin);
        if (i == 2) snprintf(name, MAX_NAME, APPS_FOLDER "%s", app->file);
        if (i == 3) snprintf(name, MAX_NAME, "%s/%s", app->plugin, app->file);
        if (i == 4) snprintf(name, MAX_NAME, APPS_FOLDER "%.*s/%s", length, app->file, app->file);
        char path[MAX_PATH_LENGTH];
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, name);
        if (catalogMayPlace(name) && isSwitch2App(path)) return;
    }
    ownFile(app, name);
}

void appProgram(const CatalogPlugin* app, char path[MAX_PATH_LENGTH]) {
    char name[MAX_NAME];
    appFile(app, name);
    snprintf(path, MAX_PATH_LENGTH, "%s/%s", SD_ROOT, name);
}

bool appInstalled(const CatalogPlugin* app, char version[APP_VERSION_SIZE]) {
    char path[MAX_PATH_LENGTH];
    appProgram(app, path);
    version[0] = '\0';
    if (!isSwitch2App(path)) return false;
    readAppVersion(path, version);
    return true;
}

void appOtherPlace(const CatalogPlugin* app, char path[MAX_PATH_LENGTH]) {
    const size_t length = strlen(app->plugin);
    char name[MAX_NAME];
    appFile(app, name);
    if (!strncmp(name, app->plugin, length) && name[length] == '/')
        snprintf(name, sizeof(name), "%s.nro", app->plugin);
    else
        ownFile(app, name);
    snprintf(path, MAX_PATH_LENGTH, "%s/%s", SD_ROOT, name);
}

/// The folder of a program that is gone, when nothing else is in it.
static void leaveFolder(char* path) {
    *strrchr(path, '/') = '\0';
    if (strcmp(path, SD_ROOT "/switch")) rmdir(path);
}

bool appMove(const CatalogPlugin* app) {
    char from[MAX_PATH_LENGTH], to[MAX_PATH_LENGTH];
    appProgram(app, from);
    appOtherPlace(app, to);
    if (!isSwitch2App(from) || fileExists(to) || !makeParents(to) || rename(from, to)) return false;
    leaveFolder(from);
    return true;
}

bool appInstall(const CatalogPlugin* app, const KnownRelease* release, UpdateProgress progress,
                void (*before_install)(void), char* error, size_t error_size) {
    static FileList files;
    char name[MAX_NAME], path[MAX_PATH_LENGTH], title[96];
    appFile(app, name);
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

bool appDelete(const CatalogPlugin* app) {
    char path[MAX_PATH_LENGTH];
    appProgram(app, path);
    unlink(path);
    if (fileExists(path)) return false;
    leaveFolder(path);
    return true;
}
