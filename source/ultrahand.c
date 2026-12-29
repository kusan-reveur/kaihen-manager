// SPDX-License-Identifier: GPL-2.0-only
#include "ultrahand.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "install.h"
#include "plugins.h"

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

bool ultrahandInstall(const KnownRelease* release, UpdateProgress progress,
                      void (*before_install)(void), char* error, size_t error_size) {
    static Unpacking unpacking;
    static FileList files;
    char name[64];
    memset(&unpacking, 0, sizeof(unpacking));
    files.count = 0;
    snprintf(name, sizeof(name), "Ultrahand %s", release->version);
    removeTree(WORK_FOLDER);
    // With everything in it as on the SD card.
    bool ok = githubDownload(&release->files[0], ZIP_FILE, name, progress, error, error_size);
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
