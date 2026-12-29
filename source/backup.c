// SPDX-License-Identifier: GPL-2.0-only
#include "backup.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <json-c/json.h>

/// It is written last: a folder without it is not a complete backup.
#define DESCRIPTION "backup.json"
#define MAX_DESCRIPTION 0x40000
#define MAX_BACKUPS 64
#define MAX_DEPTH 8

static Backup g_backups[MAX_BACKUPS];

//-----------------------------------------------------------------------------
// What belongs to kaiHEN
//-----------------------------------------------------------------------------

static bool listFolder(const char* relative, FileList* files, int depth) {
    char path[MAX_PATH_LENGTH];
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, relative);
    DIR* folder = opendir(path);
    if (!folder) return true;
    bool ok = true;
    struct dirent* entry;
    while (ok && (entry = readdir(folder))) {
        // Also what macOS leaves behind, such as .DS_Store.
        if (entry->d_name[0] == '.') continue;
        char name[MAX_NAME];
        const int length = snprintf(name, sizeof(name), "%s/%s", relative, entry->d_name);
        struct stat info;
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, name);
        ok = length > 0 && (size_t)length < sizeof(name) && !stat(path, &info) &&
            (S_ISDIR(info.st_mode) ? depth < MAX_DEPTH && listFolder(name, files, depth + 1)
                                   : addFile(files, name));
    }
    closedir(folder);
    return ok;
}

bool backupListInstalled(FileList* files) {
    static const char* const Single[] = {OTHER_BOOTSTRAP_FILE, SYSTEM_FILE};
    files->count = 0;
    bool ok = listFolder("kaihen/bin", files, 0) && listFolder("kaihen/lib", files, 0);
    for (int i = 0; ok && i < 2; i++) {
        char path[MAX_PATH_LENGTH];
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, Single[i]);
        if (fileExists(path)) ok = addFile(files, Single[i]);
    }
    return ok;
}

//-----------------------------------------------------------------------------
// The list
//-----------------------------------------------------------------------------

/// The number at the start of a backup's folder name, or 0 for another folder.
static unsigned long folderNumber(const char* name) {
    const size_t digits = strspn(name, "0123456789");
    if (digits < 4 || digits > 9 || strncmp(name + digits, "-kaiHEN-", 8) ||
        strlen(name) >= BACKUP_FOLDER_SIZE) return 0;
    return strtoul(name, NULL, 10);
}

static void backupPath(char path[MAX_PATH_LENGTH], const char* folder, const char* name) {
    snprintf(path, MAX_PATH_LENGTH, "%s/%s%s%s", SD_ROOT BACKUPS_FOLDER, folder, *name ? "/" : "",
             name);
}

static json_object* readDescription(const char* folder) {
    char path[MAX_PATH_LENGTH];
    backupPath(path, folder, DESCRIPTION);
    char* text = readText(path, MAX_DESCRIPTION);
    json_object* root = text ? json_tokener_parse(text) : NULL;
    free(text);
    return root;
}

static const char* getString(json_object* object, const char* key) {
    json_object* value = NULL;
    return json_object_object_get_ex(object, key, &value) &&
        json_object_is_type(value, json_type_string) ? json_object_get_string(value) : "";
}

static json_object* getFiles(json_object* root) {
    json_object* files = NULL;
    return json_object_object_get_ex(root, "files", &files) &&
        json_object_is_type(files, json_type_array) ? files : NULL;
}

static bool describe(const char* folder, Backup* backup) {
    json_object* root = readDescription(folder);
    json_object* bytes = NULL;
    const bool ok = getFiles(root);
    memset(backup, 0, sizeof(*backup));
    if (ok) {
        SourceRecord* record = &backup->record;
        // folderNumber has checked the length.
        strcpy(backup->folder, folder);
        backup->number = folderNumber(folder);
        snprintf(backup->version, sizeof(backup->version), "%s", getString(root, "version"));
        snprintf(backup->made, sizeof(backup->made), "%s", getString(root, "made"));
        if (json_object_object_get_ex(root, "bytes", &bytes))
            backup->megabytes = (double)json_object_get_int64(bytes) / 1e6;
        backup->known = sourceParse(getString(root, "source"), record->source);
        snprintf(record->version, sizeof(record->version), "%s", backup->version);
        snprintf(record->published, sizeof(record->published), "%s", getString(root, "published"));
        snprintf(record->zip_sha256, sizeof(record->zip_sha256), "%s",
                 getString(root, "zip_sha256"));
    }
    json_object_put(root);
    return ok;
}

/// Whether the described files are these ones, with the same contents.
static bool sameFiles(json_object* root, const FileList* files,
                      char (*hashes)[SHA256_TEXT_SIZE]) {
    json_object* array = getFiles(root);
    if (!array || json_object_array_length(array) != files->count) return false;
    for (size_t i = 0; i < files->count; i++) {
        json_object* file = json_object_array_get_idx(array, i);
        unsigned at = 0;
        while (at < files->count && strcmp(files->names[at], getString(file, "name"))) at++;
        if (at == files->count || strcmp(hashes[at], getString(file, "sha256"))) return false;
    }
    return true;
}

const Backup* backupsLoad(const char* version, unsigned* count) {
    static Backup backup;
    char path[MAX_PATH_LENGTH], hen[SHA256_TEXT_SIZE];
    hashFile(SD_ROOT "/" HEN_FILE, hen);
    *count = 0;
    DIR* folder = opendir(SD_ROOT BACKUPS_FOLDER);
    struct dirent* entry;
    while (folder && (entry = readdir(folder))) {
        if (!folderNumber(entry->d_name) || !describe(entry->d_name, &backup)) continue;
        if (hen[0] && !strcmp(backup.version, version)) {
            char copy[SHA256_TEXT_SIZE];
            backupPath(path, backup.folder, HEN_FILE);
            backup.installed = hashFile(path, copy) && !strcmp(copy, hen);
        }
        unsigned at = *count;
        while (at && backup.number > g_backups[at - 1].number) at--;
        if (at == MAX_BACKUPS) continue;
        if (*count < MAX_BACKUPS) (*count)++;
        memmove(&g_backups[at + 1], &g_backups[at], (*count - at - 1) * sizeof(backup));
        g_backups[at] = backup;
    }
    if (folder) closedir(folder);
    return g_backups;
}

//-----------------------------------------------------------------------------
// Making and using them
//-----------------------------------------------------------------------------

/// Returns whether nothing of it is left.
static bool removeBackup(const char* folder) {
    char path[MAX_PATH_LENGTH];
    // First what makes it a backup: a power cut must not leave half of one. If that
    // cannot be deleted, the rest stays too.
    backupPath(path, folder, DESCRIPTION);
    unlink(path);
    if (fileExists(path)) return false;
    backupPath(path, folder, "");
    removeTree(path);
    return !fileExists(path);
}

/// Removes what an interrupted backup left. Returns the highest number in use.
static unsigned long removeIncomplete(void) {
    static char incomplete[MAX_BACKUPS][BACKUP_FOLDER_SIZE];
    unsigned count = 0;
    unsigned long highest = 0;
    char path[MAX_PATH_LENGTH];
    DIR* folder = opendir(SD_ROOT BACKUPS_FOLDER);
    struct dirent* entry;
    while (folder && (entry = readdir(folder))) {
        const unsigned long number = folderNumber(entry->d_name);
        if (!number) continue;
        if (number > highest) highest = number;
        backupPath(path, entry->d_name, DESCRIPTION);
        if (count < MAX_BACKUPS && !fileExists(path)) strcpy(incomplete[count++], entry->d_name);
    }
    if (folder) closedir(folder);
    while (count) {
        backupPath(path, incomplete[--count], "");
        removeTree(path);
    }
    return highest;
}

static bool copyInstalled(const FileList* files, char (*hashes)[SHA256_TEXT_SIZE],
                          const char* folder, UpdateProgress progress) {
    for (unsigned i = 0; i < files->count; i++) {
        char from[MAX_PATH_LENGTH], to[MAX_PATH_LENGTH], copy[SHA256_TEXT_SIZE];
        snprintf(from, sizeof(from), "%s/%s", SD_ROOT, files->names[i]);
        backupPath(to, folder, files->names[i]);
        progress("Backing up", files->names[i], (float)i / (float)files->count);
        if (!copyFile(from, to) || !hashFile(to, copy) || strcmp(copy, hashes[i])) return false;
    }
    return true;
}

static bool writeDescription(const char* folder, const char* version, const FileList* files,
                             char (*hashes)[SHA256_TEXT_SIZE], int64_t bytes) {
    char made[24] = "", path[MAX_PATH_LENGTH];
    const time_t now = time(NULL);
    struct tm local;
    if (localtime_r(&now, &local)) strftime(made, sizeof(made), "%Y-%m-%d %H:%M", &local);
    json_object* root = json_object_new_object();
    json_object_object_add(root, "version", json_object_new_string(version));
    json_object_object_add(root, "made", json_object_new_string(made));
    json_object_object_add(root, "bytes", json_object_new_int64(bytes));
    SourceRecord record;
    if (sourceInstalled(version, &record)) {
        json_object_object_add(root, "source", json_object_new_string(record.source));
        json_object_object_add(root, "published", json_object_new_string(record.published));
        json_object_object_add(root, "zip_sha256", json_object_new_string(record.zip_sha256));
    }
    json_object* array = json_object_new_array();
    for (unsigned i = 0; i < files->count; i++) {
        json_object* file = json_object_new_object();
        json_object_object_add(file, "name", json_object_new_string(files->names[i]));
        json_object_object_add(file, "sha256", json_object_new_string(hashes[i]));
        json_object_array_add(array, file);
    }
    json_object_object_add(root, "files", array);
    backupPath(path, folder, DESCRIPTION);
    const bool written = replaceText(path, json_object_to_json_string_ext(
        root, JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_NOSLASHESCAPE));
    json_object_put(root);
    return written;
}

/// For the time when kaiHEN does not start, and this app with it. Finder replaces
/// a whole folder, so copying kaihen itself would lose the plugins and settings.
/// Written each time, as earlier versions of this app left other ones.
static void writeInstructions(void) {
    replaceText(SD_ROOT BACKUPS_FOLDER "/README.txt",
        "If kaiHEN no longer starts, put a backup back with a computer:\r\n\r\n"
        "1. Turn the console off, and put its SD card in the computer.\r\n"
        "2. Here, open the folder of a kaiHEN that worked. A higher number is newer.\r\n"
        "3. Open the kaihen folder in it. Copy what is INSIDE (bin, lib and the files)\r\n"
        "   into the kaihen folder of the SD card, and replace what is there.\r\n"
        "4. When there is a " HBMENU_FILE " beside that kaihen folder, copy it to the top of\r\n"
        "   the SD card, not into a folder, and replace the one there.\r\n\r\n"
        "Do not replace the SD card's whole kaihen folder: your plugins, settings and\r\n"
        "mods are in it, and they are not in the backups.\r\n");
}

bool backupMake(const char* version, const FileList* other, UpdateProgress progress,
                char folder[BACKUP_FOLDER_SIZE], bool* existed) {
    static FileList files;
    static char hashes[MAX_FILES][SHA256_TEXT_SIZE];
    folder[0] = '\0';
    *existed = false;
    if (!fileExists(SD_ROOT "/" HEN_FILE)) return true;
    progress("Backing up", "Looking at the installed kaiHEN", -1);
    if (!backupListInstalled(&files) ||
        (fileExists(SD_ROOT "/" HBMENU_FILE) && !addFile(&files, HBMENU_FILE))) return false;
    int64_t bytes = 0;
    for (unsigned i = 0; other && i < other->count; i++) {
        char path[MAX_PATH_LENGTH];
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, other->names[i]);
        if (!hasFile(&files, other->names[i]) && fileExists(path) &&
            !addFile(&files, other->names[i])) return false;
    }
    for (unsigned i = 0; i < files.count; i++) {
        char path[MAX_PATH_LENGTH];
        struct stat info;
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, files.names[i]);
        if (stat(path, &info) || !hashFile(path, hashes[i])) return false;
        bytes += info.st_size;
    }

    unsigned count = 0;
    const Backup* backups = backupsLoad(version, &count);
    for (unsigned i = 0; i < count; i++) {
        json_object* root = backups[i].installed ? readDescription(backups[i].folder) : NULL;
        const bool same = root && sameFiles(root, &files, hashes);
        json_object_put(root);
        if (!same) continue;
        strcpy(folder, backups[i].folder);
        *existed = true;
        return true;
    }

    char name[33];
    snprintf(name, sizeof(name), "%.32s", version);
    for (char* at = name; *at; at++)
        if (!isalnum((unsigned char)*at) && !strchr("._-", *at)) *at = '_';
    snprintf(folder, BACKUP_FOLDER_SIZE, "%04lu-kaiHEN-%s", removeIncomplete() + 1, name);
    writeInstructions();
    if (copyInstalled(&files, hashes, folder, progress) &&
        writeDescription(folder, version, &files, hashes, bytes)) return true;
    removeBackup(folder);
    folder[0] = '\0';
    return false;
}

bool backupUnpack(const Backup* backup, const char* target, FileList* files,
                  UpdateProgress progress) {
    json_object* root = readDescription(backup->folder);
    json_object* array = getFiles(root);
    const size_t count = array ? json_object_array_length(array) : 0;
    files->count = 0;
    bool ok = count;
    for (size_t i = 0; ok && i < count; i++) {
        json_object* file = json_object_array_get_idx(array, i);
        const char* name = getString(file, "name");
        char from[MAX_PATH_LENGTH], to[MAX_PATH_LENGTH], hash[SHA256_TEXT_SIZE];
        ok = safeName(name) && (!strncmp(name, "kaihen/", 7) || !strcmp(name, HBMENU_FILE)) &&
            !hasFile(files, name) && addFile(files, name);
        if (!ok) break;
        progress("Reading the backup", name, (float)i / (float)count);
        backupPath(from, backup->folder, name);
        snprintf(to, sizeof(to), "%s/%s", target, name);
        ok = copyFile(from, to) && hashFile(to, hash) && !strcmp(hash, getString(file, "sha256"));
    }
    json_object_put(root);
    return ok && hasFile(files, HEN_FILE);
}

bool backupDelete(const char* folder) {
    // Another name, or none, could be a folder that is no backup, or all of them.
    return folderNumber(folder) && !strchr(folder, '/') && removeBackup(folder);
}

void backupsPrune(const char* keep, const char* also_keep) {
    unsigned count = 0;
    const Backup* backups = backupsLoad("", &count);
    for (unsigned i = BACKUPS_KEPT; i < count; i++)
        if (strcmp(backups[i].folder, keep) && strcmp(backups[i].folder, also_keep))
            removeBackup(backups[i].folder);
}
