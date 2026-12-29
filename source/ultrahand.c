// SPDX-License-Identifier: GPL-2.0-only
#include "ultrahand.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "install.h"
#include "plugins.h"

/// With everything in it as on the SD card. "Ounce" is Switch 2.
#define ZIP_NAME "sdout-ounce.zip"
#define MAX_ZIP (64ull << 20)
#define MENU_FILE "switch/.overlays/ovlmenu.ovl"
#define RELOAD_FOLDER "switch/Ultrahand-Reload"
#define PLUGIN_FOLDER "kaihen/plugins/" ULTRAHAND_PLUGIN "/"
#define PLUGIN_FILE PLUGIN_FOLDER ULTRAHAND_PLUGIN ".nso"
#define SETTINGS_FILE "config/ultrahand/config.ini"
#define SOUNDS_FOLDER "config/ultrahand/sounds/"

/// The menu for Switch 2 ends with this, and the one for Switch 1 does not.
static bool isMenu(const char* path) {
    char end[5];
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    const bool result = !fseek(file, -(long)sizeof(end), SEEK_END) &&
        fread(end, sizeof(end), 1, file) == 1 && !memcmp(end, "ULTR2", sizeof(end));
    fclose(file);
    return result;
}

bool ultrahandInstalled(char version[APP_VERSION_SIZE]) {
    version[0] = '\0';
    if (!isMenu(SD_ROOT "/" MENU_FILE) || !pluginExists(ULTRAHAND_PLUGIN)) return false;
    readAppVersion(SD_ROOT "/" MENU_FILE, version);
    return true;
}

bool ultrahandDelete(void) {
    if (!pluginDelete(ULTRAHAND_PLUGIN)) return false;
    unlink(SD_ROOT "/" RELOAD_FOLDER "/Ultrahand-Reload.nro");
    rmdir(SD_ROOT "/" RELOAD_FOLDER);
    unlink(SD_ROOT "/" MENU_FILE);
    return !fileExists(SD_ROOT "/" MENU_FILE);
}

/// Compares versions such as 2.7.0 and 2.10, number by number.
static bool isNewer(const char* latest, const char* installed) {
    for (int i = 0; i < 4; i++) {
        char *latest_end, *installed_end;
        const unsigned long a = strtoul(latest, &latest_end, 10);
        const unsigned long b = strtoul(installed, &installed_end, 10);
        if (a != b) return a > b;
        latest = latest_end + (*latest_end == '.');
        installed = installed_end + (*installed_end == '.');
    }
    return false;
}

static bool readRelease(json_object* object, UltrahandRelease* release) {
    json_object* files = githubFiles(object);
    const char* tag = githubText(object, "tag_name");
    if (*tag == 'v') tag++;
    if (!files || !*tag || strlen(tag) >= sizeof(release->version)) return false;
    for (size_t i = 0; i < json_object_array_length(files); i++) {
        json_object* asset = json_object_array_get_idx(files, i);
        if (strcmp(githubText(asset, "name"), ZIP_NAME) ||
            !githubReadFile(asset, MAX_ZIP, &release->file)) continue;
        strcpy(release->version, tag);
        notesRead(githubText(object, "body"), release->notes, sizeof(release->notes));
        return true;
    }
    return false;
}

UpdateResult ultrahandCheck(const char* server, UpdateProgress progress,
                            UltrahandRelease* release, char* error, size_t error_size) {
    static UltrahandRelease found;
    char installed[APP_VERSION_SIZE], published[32] = "";
    memset(release, 0, sizeof(*release));
    progress("Looking for Ultrahand", ULTRAHAND_REPOSITORY, -1);
    // Not only the latest one: that can be for Switch 1 alone.
    json_object* root = githubAsk(server, ULTRAHAND_REPOSITORY, "releases?per_page=20", error,
                                  error_size);
    if (!root) return UpdateResult_Failed;
    const size_t count = json_object_is_type(root, json_type_array)
        ? json_object_array_length(root) : 0;
    for (size_t i = 0; i < count; i++) {
        json_object *object = json_object_array_get_idx(root, i), *value = NULL;
        const char* date = githubText(object, "published_at");
        memset(&found, 0, sizeof(found));
        found.prerelease = json_object_object_get_ex(object, "prerelease", &value) &&
            json_object_get_boolean(value);
        const bool better = !release->version[0] || (found.prerelease == release->prerelease
            ? strcmp(date, published) > 0 : release->prerelease);
        if (!better || !readRelease(object, &found)) continue;
        *release = found;
        snprintf(published, sizeof(published), "%s", date);
    }
    json_object_put(root);
    if (!release->version[0]) {
        snprintf(error, error_size, "No release of " ULTRAHAND_REPOSITORY " has files for "
                 "Switch 2 that can be installed.");
        return UpdateResult_Failed;
    }
    return !ultrahandInstalled(installed) || !installed[0] ||
        isNewer(release->version, installed) ? UpdateResult_Available : UpdateResult_Current;
}

typedef struct {
    char plugin[MAX_NAME]; ///< Where the plugin's .nso belongs.
    bool keep_sounds;
    FileList folders;      ///< Those in the zip, which can be empty.
} Unpacking;

static bool startsWith(const char* text, const char* start) {
    return !strncmp(text, start, strlen(start));
}

static bool isIn(const char* name, const char* const* starts) {
    for (; *starts; starts++)
        if (startsWith(name, *starts)) return true;
    return false;
}

/// Replaces only what is Ultrahand's own. What else is there already can be the user's:
/// settings, packages and other overlays.
static const char* place(void* context, const char* name, const FileList* files) {
    static const char* const Own[] = {"config/ultrahand/assets/", "config/ultrahand/lang/",
        "config/ultrahand/themes/", "config/ultrahand/wallpapers/", "config/ultrahand/.sounds/",
        SOUNDS_FOLDER, MENU_FILE, RELOAD_FOLDER "/", NULL};
    static const char* const Shared[] = {"config/ultrahand/", "config/" ULTRAHAND_PLUGIN "/",
        "switch/.overlays/", "switch/.packages/", PLUGIN_FOLDER, NULL};
    Unpacking* unpacking = context;
    (void)files;
    if (!strcmp(name, PLUGIN_FILE)) return unpacking->plugin;
    if (startsWith(name, SOUNDS_FOLDER) && unpacking->keep_sounds) return NULL;
    const bool own = isIn(name, Own);
    // Beside the folders there can be a text about the release. All else is refused.
    if (!own && !isIn(name, Shared)) return strchr(name, '/') ? "" : NULL;
    if (name[strlen(name) - 1] == '/') addFile(&unpacking->folders, name);
    char target[MAX_PATH_LENGTH];
    snprintf(target, sizeof(target), "%s/%s", SD_ROOT, name);
    return own || !fileExists(target) ? name : NULL;
}

/// Whether the user has chosen other sounds: these are copied to the same place. Ultrahand's
/// own update decides it in the same way.
static bool hasOwnSounds(void) {
    if (!fileExists(SD_ROOT "/config/ultrahand/sounds")) return false;
    char* settings = readText(SD_ROOT "/" SETTINGS_FILE, 0x10000);
    bool own = true;
    for (const char* line = settings; line && *line; line = strchr(line, '\n')) {
        static const char Key[] = "current_sounds";
        line += strspn(line, " \t\r\n");
        if (!startsWith(line, Key)) continue;
        const char* value = line + strlen(Key);
        value += strspn(value, " \t");
        if (*value != '=') continue;
        value += 1 + strspn(value + 1, " \t");
        own = strcspn(value, " \t\r\n") != 7 || !startsWith(value, "default");
        break;
    }
    free(settings);
    return own;
}

bool ultrahandInstall(const UltrahandRelease* release, UpdateProgress progress,
                      void (*before_install)(void), char* error, size_t error_size) {
    static Unpacking unpacking;
    static FileList files;
    char name[64];
    memset(&unpacking, 0, sizeof(unpacking));
    files.count = 0;
    snprintf(name, sizeof(name), "Ultrahand %s", release->version);
    removeTree(WORK_FOLDER);
    bool ok = githubDownload(&release->file, ZIP_FILE, name, progress, error, error_size);
    if (ok) {
        pluginPlace(ULTRAHAND_PLUGIN, unpacking.plugin, sizeof(unpacking.plugin));
        unpacking.keep_sounds = hasOwnSounds();
        ok = installUnpack(ZIP_FILE, place, &unpacking, &files, progress);
        if (!ok)
            snprintf(error, error_size, "The release could not be unpacked. The SD card is full, or "
                     "the zip has files that this app does not know.");
    }
    if (ok && (!isMenu(NEW_FOLDER "/" MENU_FILE) || !hasFile(&files, unpacking.plugin))) {
        snprintf(error, error_size, "The zip is not Ultrahand for Switch 2.");
        ok = false;
    }
    if (ok) {
        // Its version counts: after a power cut the update is offered again.
        installLast(&files, files.count, MENU_FILE);
        before_install();
        ok = installFiles(&files, files.count, progress);
        if (!ok)
            snprintf(error, error_size, "The files could not be replaced. The old ones were put "
                     "back.");
    }
    for (unsigned i = 0; ok && i < unpacking.folders.count; i++) {
        char path[MAX_PATH_LENGTH];
        snprintf(path, sizeof(path), "%sx", unpacking.folders.names[i]);
        if (!safeName(path)) continue;
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, unpacking.folders.names[i]);
        makeParents(path);
    }
    progress("Cleaning up", "", -1);
    removeTree(WORK_FOLDER);
    return ok;
}
