// SPDX-License-Identifier: GPL-2.0-only
#include "listed.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <json-c/json.h>
#include "install.h"
#include "plugins.h"

/// Below the SD card's root, for each plugin that this app installed: a file NAME.json.
#define RECORDS_FOLDER "config/kaihen-manager/plugins"
#define MAX_RECORD 0x40000

//-----------------------------------------------------------------------------
// The record of an installation
//-----------------------------------------------------------------------------

typedef struct {
    char version[KNOWN_VERSION_SIZE];
    char published[32];
    char file_sha256[SHA256_TEXT_SIZE];   ///< Of the release's file.
    char plugin_sha256[SHA256_TEXT_SIZE]; ///< Of the .nso.
    FileList files; ///< All others that it came with, and that are only its own.
} Record;

/// For the functions that need it only for a moment.
static Record g_record;

static bool startsWith(const char* text, const char* start) {
    return !strncasecmp(text, start, strlen(start));
}

static void recordPath(const char* plugin, char* path, size_t size) {
    snprintf(path, size, RECORDS_FOLDER "/%s.json", plugin);
}

/// The part of a path in the plugin's folder, or null.
static const char* inFolder(const char* plugin, const char* path) {
    char folder[MAX_NAME];
    snprintf(folder, sizeof(folder), "%s/%s/", &PLUGINS_FOLDER[1], plugin);
    return startsWith(path, folder) ? path + strlen(folder) : NULL;
}

static void getText(json_object* object, const char* key, char* out, size_t size) {
    snprintf(out, size, "%s", githubText(object, key));
}

static bool readRecord(const char* plugin, Record* record) {
    char name[MAX_NAME], path[MAX_PATH_LENGTH];
    recordPath(plugin, name, sizeof(name));
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, name);
    memset(record, 0, sizeof(*record));
    char* text = fileExists(path) ? readText(path, MAX_RECORD) : NULL;
    json_object *root = text ? json_tokener_parse(text) : NULL, *files = NULL;
    free(text);
    if (!json_object_is_type(root, json_type_object)) {
        if (root) json_object_put(root);
        return false;
    }
    getText(root, "version", record->version, sizeof(record->version));
    getText(root, "published", record->published, sizeof(record->published));
    getText(root, "file_sha256", record->file_sha256, sizeof(record->file_sha256));
    getText(root, "plugin_sha256", record->plugin_sha256, sizeof(record->plugin_sha256));
    if (json_object_object_get_ex(root, "files", &files) &&
        json_object_is_type(files, json_type_array)) {
        for (size_t i = 0; i < json_object_array_length(files); i++) {
            const char* file = json_object_get_string(json_object_array_get_idx(files, i));
            // They get deleted: nothing else may be among them, whoever wrote this.
            if (file && safeName(file) && (catalogMayPlace(file) || inFolder(plugin, file)))
                addFile(&record->files, file);
        }
    }
    json_object_put(root);
    return true;
}

/// Writes it as the last of the new files.
static bool addRecord(const char* plugin, const Record* record, FileList* files) {
    char name[MAX_NAME], path[MAX_PATH_LENGTH];
    recordPath(plugin, name, sizeof(name));
    snprintf(path, sizeof(path), "%s/%s", NEW_FOLDER, name);
    json_object *root = json_object_new_object(), *list = json_object_new_array();
    json_object_object_add(root, "version", json_object_new_string(record->version));
    json_object_object_add(root, "published", json_object_new_string(record->published));
    json_object_object_add(root, "file_sha256", json_object_new_string(record->file_sha256));
    json_object_object_add(root, "plugin_sha256", json_object_new_string(record->plugin_sha256));
    for (unsigned i = 0; i < record->files.count; i++)
        json_object_array_add(list, json_object_new_string(record->files.names[i]));
    json_object_object_add(root, "files", list);
    const char* text = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PRETTY |
                                                      JSON_C_TO_STRING_NOSLASHESCAPE);
    const bool ok = strlen(text) < MAX_RECORD && replaceText(path, text) && addFile(files, name);
    json_object_put(root);
    return ok;
}

/// Whether the record is about the .nso that is there.
static bool isCurrent(const char* plugin, const Record* record) {
    char place[MAX_NAME], path[MAX_PATH_LENGTH], hash[SHA256_TEXT_SIZE];
    pluginPlace(plugin, place, sizeof(place));
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, place);
    return hashFile(path, hash) && !strcmp(hash, record->plugin_sha256);
}

bool listedInstalled(const char* plugin, char version[KNOWN_VERSION_SIZE]) {
    version[0] = '\0';
    if (!pluginExists(plugin)) return false;
    if (readRecord(plugin, &g_record) && isCurrent(plugin, &g_record))
        strcpy(version, g_record.version);
    return true;
}

bool listedIsNewer(const char* plugin, const KnownRelease* release) {
    if (!pluginExists(plugin) || !readRecord(plugin, &g_record) || !isCurrent(plugin, &g_record))
        return true;
    // Versions have no rule. Its authors can also have replaced a release's file.
    const int order = strcmp(release->published, g_record.published);
    return order > 0 || (!order && strcmp(release->file.sha256, g_record.file_sha256));
}

bool listedByThisApp(const char* plugin) {
    return readRecord(plugin, &g_record);
}

//-----------------------------------------------------------------------------
// Changes
//-----------------------------------------------------------------------------

typedef struct {
    const CatalogPlugin* plugin;
    char program[MAX_NAME]; ///< Where the plugin's .nso belongs.
    char refused[MAX_ENTRY_NAME];
} Unpacking;

static bool isListed(const CatalogPlugin* plugin, const char* name) {
    for (unsigned i = 0; i < plugin->place_count; i++) {
        const char* place = plugin->places[i];
        if (place[strlen(place) - 1] == '/' ? startsWith(name, place) : !strcasecmp(name, place))
            return catalogMayPlace(name);
    }
    return false;
}

/// Only the plugin's folder and what the catalog lists: a release with other files is refused.
static const char* place(void* context, const char* name, const FileList* files) {
    Unpacking* unpacking = context;
    const char* const plugin = unpacking->plugin->plugin;
    char program[PLUGIN_NAME_SIZE + 8], loose[MAX_NAME], target[MAX_PATH_LENGTH];
    snprintf(program, sizeof(program), "%s.nso", plugin);
    snprintf(loose, sizeof(loose), "%s/%s", &PLUGINS_FOLDER[1], program);
    // Folders are made for their files.
    if (!*name || name[strlen(name) - 1] == '/') return NULL;
    const char* const own = inFolder(plugin, name);
    const char* result = NULL;
    if ((own && !strcasecmp(own, program)) || !strcasecmp(name, loose)) {
        result = unpacking->program;
    } else if (own) {
        // The user chooses the automatic start, which can also be in toolbox.json.
        snprintf(target, sizeof(target), "%s/%s", SD_ROOT, name);
        if (startsWith(own, "flags/") || (!strcasecmp(own, "toolbox.json") && fileExists(target)))
            return NULL;
        result = name;
    } else if (isListed(unpacking->plugin, name)) {
        result = name;
    } else if (!strchr(name, '/') || startsWith(name, "__MACOSX/")) {
        // Texts about the release, and what macOS adds.
        return NULL;
    }
    if (result && !hasFile(files, result)) return result;
    strcpy(unpacking->refused, name);
    return "";
}

static bool isProgram(const char* name) {
    char path[MAX_PATH_LENGTH], begin[4];
    snprintf(path, sizeof(path), "%s/%s", NEW_FOLDER, name);
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    const bool result = fread(begin, sizeof(begin), 1, file) == 1 && !memcmp(begin, "NSO0", 4);
    fclose(file);
    return result;
}

/// Everything until the first file is replaced. new_count gets the number of new files; those
/// after them only go away.
static bool prepare(const CatalogPlugin* plugin, const KnownRelease* release, FileList* files,
                    unsigned* new_count, UpdateProgress progress, char* error, size_t error_size) {
    static Unpacking unpacking;
    static Record record, old;
    char name[96], path[MAX_PATH_LENGTH];
    memset(&unpacking, 0, sizeof(unpacking));
    memset(&record, 0, sizeof(record));
    files->count = 0;
    unpacking.plugin = plugin;
    pluginPlace(plugin->plugin, unpacking.program, sizeof(unpacking.program));
    snprintf(name, sizeof(name), "%s %s", plugin->name, release->version);
    snprintf(path, sizeof(path), "%s/%s", NEW_FOLDER, unpacking.program);
    const size_t length = strlen(release->file.name);
    const bool zip = length > 4 && !strcasecmp(release->file.name + length - 4, ".zip");
    if (!githubDownload(&release->file, zip ? ZIP_FILE : path, name, progress, error, error_size))
        return false;
    if (!zip) {
        addFile(files, unpacking.program);
    } else if (!installUnpack(ZIP_FILE, place, &unpacking, files, progress)) {
        if (unpacking.refused[0])
            snprintf(error, error_size, "The release has a file that this app does not expect:\n"
                     "%.200s", unpacking.refused);
        else
            snprintf(error, error_size, "The release could not be unpacked. The SD card is full, "
                     "or the zip is damaged.");
        return false;
    }
    if (!hasFile(files, unpacking.program) || !isProgram(unpacking.program)) {
        snprintf(error, error_size, "The release does not have the plugin %s.", plugin->plugin);
        return false;
    }
    strcpy(record.version, release->version);
    strcpy(record.published, release->published);
    strcpy(record.file_sha256, release->file.sha256);
    bool ok = hashFile(path, record.plugin_sha256);
    for (unsigned i = 0; i < files->count; i++) {
        const char* own = inFolder(plugin->plugin, files->names[i]);
        if (strcmp(files->names[i], unpacking.program) &&
            !(own && !strcasecmp(own, "toolbox.json"))) addFile(&record.files, files->names[i]);
    }
    // After a power cut before this one the update is offered again.
    ok = ok && addRecord(plugin->plugin, &record, files);
    *new_count = files->count;
    readRecord(plugin->plugin, &old);
    for (unsigned i = 0; ok && i < old.files.count; i++) {
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, old.files.names[i]);
        if (!hasFile(files, old.files.names[i]) && fileExists(path))
            ok = addFile(files, old.files.names[i]);
    }
    if (!ok) snprintf(error, error_size, "The SD card is full or write-protected.");
    return ok;
}

bool listedInstall(const CatalogPlugin* plugin, const KnownRelease* release,
                   UpdateProgress progress, void (*before_install)(void), char* error,
                   size_t error_size) {
    static FileList files;
    unsigned new_count = 0;
    removeTree(WORK_FOLDER);
    bool ok = prepare(plugin, release, &files, &new_count, progress, error, error_size);
    if (ok) {
        before_install();
        ok = installFiles(&files, new_count, progress);
        if (!ok)
            snprintf(error, error_size, "The files could not be replaced. The old ones were put "
                     "back.");
    }
    progress("Cleaning up", "", -1);
    removeTree(WORK_FOLDER);
    return ok;
}

bool listedDelete(const char* plugin) {
    char name[MAX_NAME], path[MAX_PATH_LENGTH];
    const bool recorded = readRecord(plugin, &g_record);
    if (!pluginDelete(plugin)) return false;
    if (!recorded) return true;
    bool ok = true;
    for (unsigned i = 0; i < g_record.files.count; i++) {
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, g_record.files.names[i]);
        unlink(path);
        ok = ok && !fileExists(path);
        // The folders as well, but only empty ones, and none that many use.
        for (char* end; (end = strrchr(path, '/'));) {
            *end = '\0';
            const char* const folder = path + strlen(SD_ROOT "/");
            if (!strchr(folder, '/') || !strcasecmp(folder, "switch/.overlays") ||
                !strcasecmp(folder, "switch/.packages") || rmdir(path)) break;
        }
    }
    recordPath(plugin, name, sizeof(name));
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, name);
    // Without all of them gone, they can be deleted later.
    if (ok) unlink(path);
    return ok;
}
