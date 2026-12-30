// SPDX-License-Identifier: GPL-2.0-only
#include "apps.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "install.h"

void appFile(const char* app, char name[MAX_NAME]) {
    const char* end = strrchr(app, '.');
    if (end && !strcasecmp(end, ".nro")) snprintf(name, MAX_NAME, "%s", app);
    else snprintf(name, MAX_NAME, "%s/%s.nro", app, app + strlen(APPS_FOLDER));
}

bool appInstalled(const char* app, char version[APP_VERSION_SIZE]) {
    char name[MAX_NAME], path[MAX_PATH_LENGTH];
    appFile(app, name);
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, name);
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
    if (strcmp(path, SD_ROOT "/switch")) rmdir(path);
    return true;
}
