// SPDX-License-Identifier: GPL-2.0-only
#include "manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "paths.h"

#define FILE_NAME "kaihen-manager.nro"
#define DEFAULT_PATH SD_ROOT "/switch/" FILE_NAME
#define MAX_SIZE (32ull << 20)

const char* managerVersion(void) { return MANAGER_VERSION; }

/// Reads exactly three numbers, as in 1.2.3.
static bool parseNumbers(const char* text, unsigned long numbers[3]) {
    for (int i = 0; i < 3; i++) {
        const size_t digits = strspn(text, "0123456789");
        if (!digits || digits > 9 || text[digits] != (i < 2 ? '.' : '\0')) return false;
        numbers[i] = strtoul(text, NULL, 10);
        text += digits + 1;
    }
    return true;
}

static bool isNewer(const unsigned long latest[3]) {
    unsigned long own[3];
    // A build with a version of its own: any release is newer.
    if (!parseNumbers(MANAGER_VERSION, own)) return true;
    for (int i = 0; i < 3; i++)
        if (latest[i] != own[i]) return latest[i] > own[i];
    return false;
}

bool managerPath(const char* argument, char* path, size_t size) {
    const size_t length = argument ? strlen(argument) : 0;
    const bool usable = length > 4 && length < size &&
        !strncmp(argument, SD_ROOT "/", strlen(SD_ROOT) + 1) &&
        safeName(argument + strlen(SD_ROOT) + 1) && !strcasecmp(argument + length - 4, ".nro") &&
        fileExists(argument);
    snprintf(path, size, "%s", usable ? argument : DEFAULT_PATH);
    return fileExists(path);
}

UpdateResult managerCheck(const char* server, UpdateProgress progress, ManagerRelease* release,
                          char* error, size_t error_size) {
    memset(release, 0, sizeof(*release));
    progress("Checking for an update", MANAGER_REPOSITORY, -1);
    json_object* root = githubAsk(server, MANAGER_REPOSITORY, "releases/latest", error, error_size);
    if (!root) return UpdateResult_Failed;
    const char* tag = githubText(root, "tag_name");
    if (*tag == 'v') tag++;
    unsigned long numbers[3];
    bool found = false;
    if (strlen(tag) < sizeof(release->version) && parseNumbers(tag, numbers)) {
        strcpy(release->version, tag);
        notesRead(githubText(root, "body"), release->notes, sizeof(release->notes));
        json_object* files = githubFiles(root);
        for (size_t i = 0; files && !found && i < json_object_array_length(files); i++) {
            json_object* asset = json_object_array_get_idx(files, i);
            found = !strcmp(githubText(asset, "name"), FILE_NAME) &&
                githubReadFile(asset, MAX_SIZE, &release->file);
        }
    }
    json_object_put(root);
    if (!found) {
        snprintf(error, error_size, "The latest release of " MANAGER_REPOSITORY " has no "
                 FILE_NAME " that can be installed.");
        return UpdateResult_Failed;
    }
    return isNewer(numbers) ? UpdateResult_Available : UpdateResult_Current;
}

/// Whether the file is a homebrew app that has this version in its description.
/// If not, the app would offer the same update again and again.
static bool isApp(const char* path, const char* version) {
    unsigned char header[0x20], assets[0x28];
    char described[16] = "";
    uint32_t size = 0;
    uint64_t description = 0;
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !memcmp(header + 0x10, "NRO0", 4);
    if (ok) memcpy(&size, header + 0x18, sizeof(size));
    // Behind the program: where the icon and the description (NACP) are.
    ok = ok && size < MAX_SIZE && !fseek(file, (long)size, SEEK_SET) &&
        fread(assets, 1, sizeof(assets), file) == sizeof(assets) && !memcmp(assets, "ASET", 4);
    if (ok) memcpy(&description, assets + 0x18, sizeof(description));
    ok = ok && description < MAX_SIZE &&
        !fseek(file, (long)(size + description + 0x3060), SEEK_SET) &&
        fread(described, 1, sizeof(described), file) == sizeof(described) &&
        !described[sizeof(described) - 1] && !strcmp(described, version);
    fclose(file);
    return ok;
}

bool managerInstall(const ManagerRelease* release, const char* path, UpdateProgress progress,
                    void (*before_install)(void), char* error, size_t error_size) {
    char new_path[MAX_PATH_LENGTH], old_path[MAX_PATH_LENGTH], name[64];
    const size_t length = strlen(path);
    if (length < 4 || length + 5 > sizeof(new_path)) {
        snprintf(error, error_size, "The path of this app is too long.");
        return false;
    }
    snprintf(new_path, sizeof(new_path), "%s.new", path);
    // With this name, hbmenu can open it when a power cut comes between the two
    // renames below.
    snprintf(old_path, sizeof(old_path), "%.*s-old.nro", (int)(length - 4), path);
    snprintf(name, sizeof(name), "KaiHEN Manager %s", release->version);
    bool ok = githubDownload(&release->file, new_path, name, progress, error, error_size);
    if (ok && !isApp(new_path, release->version)) {
        snprintf(error, error_size, "The downloaded file is not KaiHEN Manager %s.",
                 release->version);
        ok = false;
    }
    if (ok) {
        before_install();
        progress("Installing", name, -1);
        unlink(old_path);
        ok = !rename(path, old_path);
        if (ok && rename(new_path, path)) {
            rename(old_path, path);
            ok = false;
        }
        if (ok) unlink(old_path);
        else snprintf(error, error_size, "The file could not be replaced. The old one is still "
                      "there.");
    }
    if (!ok) unlink(new_path);
    return ok;
}
