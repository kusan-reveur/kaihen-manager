// SPDX-License-Identifier: GPL-2.0-only
#include "update.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <json-c/json.h>
#include <minizip/unzip.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include "host.h"
#endif
#include "http.h"
#include "paths.h"

#define WORK_FOLDER SD_ROOT "/kaihen/kaihen-manager"
#define ZIP_FILE WORK_FOLDER "/update.zip"
#define NEW_FOLDER WORK_FOLDER "/new"
#define OLD_FOLDER WORK_FOLDER "/old"
/// The version of the handover between two HENs (common/hen_reload.h).
#define HEN_RELOAD_VERSION 1

/// A folder inside a zip, and a file in it.
#define MAX_ENTRY_NAME (2 * MAX_NAME)
#define MAX_SYSTEM_FILE 0x10000
#define MAX_ZIPS 64
#define MAX_RELEASES 64
/// Earlier releases have no system.json, so they cannot be told apart or checked.
#define OLDEST_RELEASE 20261128
/// A zip with more files is something else, such as a copy of an SD card.
#define MAX_ZIP_ENTRIES 4096
#define MAX_JSON (4u << 20)
#define MAX_ZIP (512ull << 20)
#define COPY_SIZE 0x40000

//-----------------------------------------------------------------------------
// The installed kaiHEN
//-----------------------------------------------------------------------------

/// Reads the text of a system.json.
static bool parseSystem(const char* text, char* version, size_t size, int* hen_reload) {
    json_object* root = json_tokener_parse(text);
    json_object* value = NULL;
    const bool found = json_object_object_get_ex(root, "version", &value) &&
        json_object_is_type(value, json_type_string);
    if (found) snprintf(version, size, "%s", json_object_get_string(value));
    *hen_reload = json_object_object_get_ex(root, "hen_reload", &value)
        ? json_object_get_int(value) : 0;
    json_object_put(root);
    return found;
}

static bool readSystemFile(const char* path, char* version, size_t size, int* hen_reload) {
    char* text = readText(path, MAX_SYSTEM_FILE);
    const bool found = text && parseSystem(text, version, size, hen_reload);
    free(text);
    return found;
}

void updateInstalledVersion(char* version, size_t size) {
    int hen_reload = 0;
    if (!readSystemFile(SD_ROOT "/" SYSTEM_FILE, version, size, &hen_reload))
        snprintf(version, size, "unknown");
}

void updateInstalledSource(char* source, size_t size) {
    char version[64];
    SourceRecord record;
    updateInstalledVersion(version, sizeof(version));
    snprintf(source, size, "%s", sourceInstalled(version, &record) ? record.source : "");
}

bool updateCanReload(void) {
    char version[64];
    int hen_reload = 0;
    return !readSystemFile(SD_ROOT "/" SYSTEM_FILE, version, sizeof(version), &hen_reload) ||
        hen_reload == HEN_RELOAD_VERSION;
}

//-----------------------------------------------------------------------------
// Releases
//-----------------------------------------------------------------------------

/// The parts of a version, the most significant first. Releases before 1.0.0
/// had a date: 20261201.1 is {0, 20261201, 1, 0}, and 1.0.2 is {1, 1, 0, 2}.
/// So every date is older than every version with three numbers. Forks add a name
/// to it, as in 20261227.chlorine, which does not count.
typedef struct {
    unsigned long parts[4];
} Version;

static bool parseVersion(const char* text, Version* version) {
    unsigned long numbers[3] = {0};
    const size_t first = strspn(text, "0123456789");
    unsigned count = 0;
    for (const char* at = text;; at++) {
        const size_t digits = strspn(at, "0123456789");
        if (!digits || digits > 9 || count == 3) return false;
        numbers[count++] = strtoul(at, NULL, 10);
        at += digits;
        if (*at != '.' || !strspn(at + 1, "0123456789")) break;
    }
    if (count == 3)
        *version = (Version){{1, numbers[0], numbers[1], numbers[2]}};
    else if (first == 8)
        *version = (Version){{0, numbers[0], numbers[1], 0}};
    else
        return false;
    return true;
}

static bool isNewer(const char* latest, const char* installed) {
    Version new_version, old_version;
    if (!parseVersion(latest, &new_version)) return false;
    // A build without a release's version.
    if (!parseVersion(installed, &old_version)) return true;
    for (unsigned i = 0; i < 4; i++)
        if (new_version.parts[i] != old_version.parts[i])
            return new_version.parts[i] > old_version.parts[i];
    return false;
}

typedef struct {
    char* text;
    size_t size;
} TextBuffer;

static bool appendText(void* context, const void* bytes, size_t size) {
    TextBuffer* buffer = context;
    if (size > MAX_JSON - buffer->size) return false;
    char* text = realloc(buffer->text, buffer->size + size + 1);
    if (!text) return false;
    memcpy(text + buffer->size, bytes, size);
    buffer->text = text;
    buffer->size += size;
    text[buffer->size] = '\0';
    return true;
}

static const char* getString(json_object* object, const char* key) {
    json_object* value = NULL;
    const char* text = json_object_object_get_ex(object, key, &value)
        ? json_object_get_string(value) : NULL;
    return text ? text : "";
}

static bool isTooOld(const char* tag) {
    Version version;
    return parseVersion(tag, &version) && !version.parts[0] && version.parts[1] < OLDEST_RELEASE;
}

/// How well a release's file fits as its zip of kaiHEN: 0 is kaiHEN-TAG.zip, 1 a
/// variant of it, and 2 one without a version. -1 is no zip of kaiHEN, or that of
/// another version, which some releases have too.
static int rankZip(const char* name, const char* tag) {
    static const char Start[] = "kaihen";
    const size_t length = strlen(name), start = strlen(Start);
    if (length < start + 4 || strncasecmp(name, Start, start) ||
        strcasecmp(name + length - 4, ".zip")) return -1;
    const char* found = strstr(name, tag);
    if (found) return found == name + start + 1 && !strcasecmp(found + strlen(tag), ".zip") ? 0 : 1;
    const char* version = name + start + strspn(name + start, "-_ v");
    return *version >= '0' && *version <= '9' ? -1 : 2;
}

/// Adds the zips of a release, as GitHub describes it, to the array: first
/// kaiHEN-TAG.zip. Returns the new count.
static unsigned readRelease(json_object* object, const char* source, UpdateRelease* releases,
                            unsigned count, unsigned limit) {
    const char* tag = getString(object, "tag_name");
    json_object* assets = NULL;
    json_object* value = NULL;
    if (!*tag || strlen(tag) >= sizeof(releases->version) || isTooOld(tag) ||
        !json_object_object_get_ex(object, "assets", &assets) ||
        !json_object_is_type(assets, json_type_array)) return count;
    const bool prerelease = json_object_object_get_ex(object, "prerelease", &value) &&
        json_object_get_boolean(value);
    for (int rank = 0; rank <= 2; rank++)
        for (size_t i = 0; i < json_object_array_length(assets) && count < limit; i++) {
            json_object* asset = json_object_array_get_idx(assets, i);
            const char* name = getString(asset, "name");
            const char* digest = getString(asset, "digest");
            const char* url = getString(asset, "browser_download_url");
            json_object* size = NULL;
            UpdateRelease* release = &releases[count];
            if (rankZip(name, tag) != rank ||
                strlen(name) >= sizeof(release->file) || strncmp(digest, "sha256:", 7) ||
                strlen(digest) != 7 + 64 || strlen(url) >= sizeof(release->url) ||
                !json_object_object_get_ex(asset, "size", &size)) continue;
            const int64_t bytes = json_object_get_int64(size);
            if (bytes <= 0 || (uint64_t)bytes > MAX_ZIP) continue;
            memset(release, 0, sizeof(*release));
            snprintf(release->source, sizeof(release->source), "%s", source);
            snprintf(release->published, sizeof(release->published), "%s",
                     getString(object, "published_at"));
            strcpy(release->version, tag);
            strcpy(release->file, name);
            strcpy(release->url, url);
            strcpy(release->sha256, digest + 7);
            release->size = (uint64_t)bytes;
            release->megabytes = (double)bytes / 1e6;
            release->prerelease = prerelease;
            count++;
        }
    return count;
}

/// Compares the releases with the installed kaiHEN. Between two releases of one
/// source the date decides, as forks number theirs as they like.
static void compareReleases(UpdateRelease* releases, unsigned count) {
    char installed[64];
    SourceRecord record;
    Version version;
    updateInstalledVersion(installed, sizeof(installed));
    const bool known = sourceInstalled(installed, &record);
    for (unsigned i = 0; i < count; i++) {
        UpdateRelease* release = &releases[i];
        if (known) {
            release->installed = !strcmp(release->sha256, record.zip_sha256);
            release->older = !release->installed && sourceSame(release->source, record.source) &&
                strcmp(release->published, record.published) < 0;
        } else {
            release->same_version = !strcmp(release->version, installed);
            release->older = parseVersion(release->version, &version) &&
                isNewer(installed, release->version);
        }
    }
}

//-----------------------------------------------------------------------------
// Download
//-----------------------------------------------------------------------------

typedef struct {
    FILE* file;
    const UpdateRelease* release;
    uint64_t size;
    Sha256Context hash;
    UpdateProgress progress;
    bool write_failed;
} Download;

static bool writeDownload(void* context, const void* bytes, size_t size) {
    Download* download = context;
    if (size > download->release->size - download->size) return false;
    if (fwrite(bytes, 1, size, download->file) != size) {
        download->write_failed = true;
        return false;
    }
    sha256ContextUpdate(&download->hash, bytes, size);
    download->size += size;
    char text[96];
    snprintf(text, sizeof(text), "kaiHEN %s: %.1f of %.1f MB", download->release->version,
             (double)download->size / 1e6, (double)download->release->size / 1e6);
    download->progress("Downloading", text,
                       (float)download->size / (float)download->release->size);
    return true;
}

static bool downloadZip(const UpdateRelease* release, UpdateProgress progress, char* error,
                        size_t error_size) {
    static Download download;
    memset(&download, 0, sizeof(download));
    download.release = release;
    download.progress = progress;
    download.file = makeParents(ZIP_FILE) ? fopen(ZIP_FILE, "wb") : NULL;
    if (!download.file) {
        snprintf(error, error_size, "Could not write to the SD card.");
        return false;
    }
    setvbuf(download.file, NULL, _IOFBF, COPY_SIZE);
    sha256ContextCreate(&download.hash);
    bool ok = httpGet(release->url, writeDownload, &download, error, error_size);
    if (fclose(download.file) && ok) {
        download.write_failed = true;
        ok = false;
    }
    if (download.write_failed) snprintf(error, error_size, "The SD card is full or write-protected.");
    if (!ok) return false;

    unsigned char hash[32];
    char hex[65];
    sha256ContextGetHash(&download.hash, hash);
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", hash[i]);
    if (download.size != release->size || strcmp(hex, release->sha256)) {
        snprintf(error, error_size, "The downloaded file is damaged. Try again.");
        return false;
    }
    return true;
}

//-----------------------------------------------------------------------------
// Unpacking and installing
//-----------------------------------------------------------------------------

static bool unpackFile(unzFile zip, const char* path, char* buffer) {
    if (!makeParents(path) || unzOpenCurrentFile(zip) != UNZ_OK) return false;
    FILE* file = fopen(path, "wb");
    int size = file ? 1 : -1;
    while (size > 0) {
        size = unzReadCurrentFile(zip, buffer, COPY_SIZE);
        if (size > 0 && fwrite(buffer, 1, (size_t)size, file) != (size_t)size) size = -1;
    }
    if (file && fclose(file)) size = -1;
    // Also checks the file's CRC.
    return unzCloseCurrentFile(zip) == UNZ_OK && !size;
}

/// Whether the entry is the bootstrap.bin beside the folder, as in a release,
/// or in it.
static bool isBootstrap(const char* name, const char* folder) {
    size_t inside = strlen(folder);
    size_t beside = inside ? inside - 1 : 0;
    while (beside && folder[beside - 1] != '/') beside--;
    return (!strncmp(name, folder, inside) && !strcmp(name + inside, "bootstrap.bin")) ||
        (!strncmp(name, folder, beside) && !strcmp(name + beside, "bootstrap.bin"));
}

/// Unpacks kaiHEN itself into NEW_FOLDER: the kaihen/ folder in the zip's given
/// folder, and bootstrap.bin. hbmenu and OunceShell, which a release also has,
/// stay as the user has them.
static bool unpackZip(const char* zip_path, const char* folder, FileList* files,
                      UpdateProgress progress) {
    static const char Kaihen[] = "kaihen/";
    const size_t prefix = strlen(folder);
    unzFile zip = unzOpen64(zip_path);
    char* buffer = malloc(COPY_SIZE);
    unz_global_info64 global;
    bool ok = zip && buffer && unzGetGlobalInfo64(zip, &global) == UNZ_OK;
    for (uint64_t i = 0; ok && i < global.number_entry; i++) {
        char name[MAX_ENTRY_NAME] = "";
        unz_file_info64 info;
        ok = (i ? unzGoToNextFile(zip) : unzGoToFirstFile(zip)) == UNZ_OK &&
            unzGetCurrentFileInfo64(zip, &info, name, sizeof(name) - 1, NULL, 0, NULL, 0) == UNZ_OK;
        const bool bootstrap = isBootstrap(name, folder);
        if (!ok || (!bootstrap && (strncmp(name, folder, prefix) ||
                                   strncmp(name + prefix, Kaihen, strlen(Kaihen))))) continue;
        const char* relative = bootstrap ? BOOTSTRAP_FILE : name + prefix;
        // A zip can have bootstrap.bin in both places.
        if (name[strlen(name) - 1] == '/' ||
            (!strcmp(relative, BOOTSTRAP_FILE) && hasFile(files, relative))) continue;
        ok = info.size_filename < sizeof(name) - 1 && strlen(relative) < MAX_NAME &&
            files->count < MAX_FILES && safeName(relative);
        if (!ok) break;
        char path[MAX_PATH_LENGTH];
        snprintf(path, sizeof(path), "%s/%s", NEW_FOLDER, relative);
        progress("Unpacking", relative, (float)i / (float)global.number_entry);
        ok = unpackFile(zip, path, buffer);
        if (ok) strcpy(files->names[files->count++], relative);
    }
    free(buffer);
    if (zip) unzClose(zip);
    return ok;
}

static void filePaths(const FileList* files, unsigned index, char* source, char* target,
                      char* backup) {
    snprintf(source, MAX_PATH_LENGTH, "%s/%s", NEW_FOLDER, files->names[index]);
    snprintf(target, MAX_PATH_LENGTH, "%s/%s", SD_ROOT, files->names[index]);
    snprintf(backup, MAX_PATH_LENGTH, "%s/%u", OLD_FOLDER, index);
}

/// Another release can have left a bootstrap.bin in the place that this one does
/// not use. It could start instead of the new one, so that is replaced too.
static bool replaceOtherBootstrap(FileList* files) {
    static const char* const Places[] = {BOOTSTRAP_FILE, OTHER_BOOTSTRAP_FILE};
    for (int i = 0; i < 2; i++) {
        char from[MAX_PATH_LENGTH], to[MAX_PATH_LENGTH];
        snprintf(to, sizeof(to), "%s/%s", SD_ROOT, Places[!i]);
        if (!hasFile(files, Places[i]) || hasFile(files, Places[!i]) || !fileExists(to)) continue;
        snprintf(from, sizeof(from), "%s/%s", NEW_FOLDER, Places[i]);
        snprintf(to, sizeof(to), "%s/%s", NEW_FOLDER, Places[!i]);
        if (!copyFile(from, to) || !addFile(files, Places[!i])) return false;
    }
    return true;
}

/// Moves the unpacked files into place. The files after the first new_count only
/// go away. A failure puts the old ones back.
static bool installFiles(const FileList* files, unsigned new_count, UpdateProgress progress) {
    char source[MAX_PATH_LENGTH], target[MAX_PATH_LENGTH], backup[MAX_PATH_LENGTH];
    if (!makeParents(OLD_FOLDER "/0")) return false;
    unsigned done = 0;
    bool ok = true;
    for (; ok && done < files->count; done++) {
        filePaths(files, done, source, target, backup);
        progress("Installing", files->names[done], (float)done / (float)files->count);
        ok = makeParents(target) && (!fileExists(target) || !rename(target, backup)) &&
            (done >= new_count || !rename(source, target));
    }
    while (!ok && done) {
        filePaths(files, --done, source, target, backup);
        if (fileExists(backup)) {
            unlink(target);
            rename(backup, target);
        } else if (done < new_count && !fileExists(source)) {
            // It was new, and is in place.
            unlink(target);
        }
    }
    return ok;
}

/// Installs what is in NEW_FOLDER, after a backup of what it replaces. The files
/// after the first new_count only go away.
static bool replaceInstalled(FileList* files, unsigned new_count, UpdateProgress progress,
                             void (*before_install)(void), UpdateInfo* info, char* backup) {
    char installed[64];
    bool existed;
    updateInstalledVersion(installed, sizeof(installed));
    if (!backupMake(installed, files, progress, backup, &existed)) {
        snprintf(info->error, sizeof(info->error), "The installed kaiHEN could not be backed up, "
                 "so nothing was changed. The SD card may be full.");
        return false;
    }
    // The version file last: after a power cut the update is offered again.
    for (unsigned i = 0; i + 1 < new_count; i++) {
        if (strcmp(files->names[i], SYSTEM_FILE)) continue;
        strcpy(files->names[i], files->names[new_count - 1]);
        strcpy(files->names[new_count - 1], SYSTEM_FILE);
    }
    before_install();
    if (!installFiles(files, new_count, progress)) {
        snprintf(info->error, sizeof(info->error),
                 "The files could not be replaced. The old ones were put back.");
        return false;
    }
    return true;
}

static bool unpackAndInstall(const char* zip_path, const char* folder, UpdateProgress progress,
                             void (*before_install)(void), UpdateInfo* info) {
    static FileList files;
    files.count = 0;
    if (!unpackZip(zip_path, folder, &files, progress) || !replaceOtherBootstrap(&files)) {
        snprintf(info->error, sizeof(info->error), "The release could not be unpacked. "
                 "The zip is damaged, or the SD card is full.");
        return false;
    }
    char version[64];
    int hen_reload = 0;
    if (!hasFile(&files, HEN_FILE) || !hasFile(&files, SYSTEM_FILE) ||
        !readSystemFile(NEW_FOLDER "/" SYSTEM_FILE, version, sizeof(version), &hen_reload) ||
        strcmp(version, info->version)) {
        snprintf(info->error, sizeof(info->error), "The zip is not a kaiHEN release.");
        return false;
    }
    if (hen_reload != HEN_RELOAD_VERSION && !info->no_reload) {
        snprintf(info->error, sizeof(info->error),
                 "kaiHEN %s cannot be reloaded without a restart, so it was not installed.",
                 info->version);
        return false;
    }
    char backup[BACKUP_FOLDER_SIZE];
    if (!replaceInstalled(&files, files.count, progress, before_install, info, backup))
        return false;
    backupsPrune(backup, "");
    return true;
}

//-----------------------------------------------------------------------------
// Zips on the SD card
//-----------------------------------------------------------------------------

static UpdateZip g_zips[MAX_ZIPS];

/// Reads the version from the zip's current file, its system.json.
static bool readZipVersion(unzFile zip, UpdateZip* out) {
    char* text = calloc(1, MAX_SYSTEM_FILE);
    if (!text || unzOpenCurrentFile(zip) != UNZ_OK) {
        free(text);
        return false;
    }
    int used = 0, size = 0;
    while (used < MAX_SYSTEM_FILE - 1 &&
           (size = unzReadCurrentFile(zip, text + used, (unsigned)(MAX_SYSTEM_FILE - 1 - used))) > 0)
        used += size;
    const bool read = unzCloseCurrentFile(zip) == UNZ_OK && size >= 0;
    int hen_reload = 0;
    const bool found = read && parseSystem(text, out->version, sizeof(out->version), &hen_reload);
    free(text);
    out->no_reload = hen_reload != HEN_RELOAD_VERSION;
    return found;
}

/// Looks for a folder with kaihen/system.json and HEN, wherever the zip has it.
static bool inspectZip(const char* path, UpdateZip* out) {
    unzFile zip = unzOpen64(path);
    unz_global_info64 global;
    bool found = false;
    bool ok = zip && unzGetGlobalInfo64(zip, &global) == UNZ_OK &&
        global.number_entry <= MAX_ZIP_ENTRIES;
    for (uint64_t i = 0; ok && !found && i < global.number_entry; i++) {
        char name[MAX_ENTRY_NAME] = "";
        unz64_file_pos position;
        ok = (i ? unzGoToNextFile(zip) : unzGoToFirstFile(zip)) == UNZ_OK &&
            unzGetCurrentFileInfo64(zip, NULL, name, sizeof(name) - 1, NULL, 0, NULL, 0) == UNZ_OK;
        const size_t length = strlen(name), end = strlen(SYSTEM_FILE);
        if (!ok || length < end || strcmp(name + length - end, SYSTEM_FILE)) continue;
        const size_t folder = length - end;
        if (folder >= sizeof(out->folder) || (folder && name[folder - 1] != '/')) continue;
        memcpy(out->folder, name, folder);
        out->folder[folder] = '\0';
        strcpy(name + folder, HEN_FILE);
        ok = unzGetFilePos64(zip, &position) == UNZ_OK;
        const bool hen = ok && unzLocateFile(zip, name, 1) == UNZ_OK;
        ok = ok && unzGoToFilePos64(zip, &position) == UNZ_OK;
        found = ok && hen && readZipVersion(zip, out);
    }
    if (zip) unzClose(zip);
    return found;
}

const UpdateZip* updateFindZips(UpdateProgress progress, unsigned* count) {
    static UpdateZip zip;
    char installed[64];
    Version version;
    updateInstalledVersion(installed, sizeof(installed));
    *count = 0;
    progress("Looking for kaiHEN zips", "", -1);
    DIR* folder = opendir(SD_ROOT "/");
    struct dirent* entry;
    while (folder && (entry = readdir(folder))) {
        const size_t length = strlen(entry->d_name);
        char path[MAX_PATH_LENGTH];
        struct stat file;
        memset(&zip, 0, sizeof(zip));
        // macOS puts a "._" file beside each one it copies.
        if (length < 4 || length >= sizeof(zip.name) || entry->d_name[0] == '.' ||
            strcasecmp(entry->d_name + length - 4, ".zip")) continue;
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT, entry->d_name);
        if (stat(path, &file) || !S_ISREG(file.st_mode)) continue;
        progress("Looking for kaiHEN zips", entry->d_name, -1);
        if (!inspectZip(path, &zip)) continue;
        strcpy(zip.name, entry->d_name);
        zip.megabytes = (double)file.st_size / 1e6;
        zip.installed = !strcmp(zip.version, installed);
        zip.older = parseVersion(zip.version, &version) && isNewer(installed, zip.version);
        unsigned at = *count;
        while (at && isNewer(zip.version, g_zips[at - 1].version)) at--;
        if (at == MAX_ZIPS) continue;
        if (*count < MAX_ZIPS) (*count)++;
        memmove(&g_zips[at + 1], &g_zips[at], (*count - at - 1) * sizeof(zip));
        g_zips[at] = zip;
    }
    if (folder) closedir(folder);
    for (unsigned i = 0; i < *count; i++)
        g_zips[i].latest = parseVersion(g_zips[i].version, &version) &&
            !isNewer(g_zips[0].version, g_zips[i].version);
    return g_zips;
}

UpdateResult updateInstallZip(const UpdateZip* zip, bool delete_zip, UpdateProgress progress,
                              void (*before_install)(void), UpdateInfo* info) {
    memset(info, 0, sizeof(*info));
    strcpy(info->version, zip->version);
    info->no_reload = zip->no_reload;
    char path[MAX_PATH_LENGTH];
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, zip->name);
    removeTree(WORK_FOLDER);
    const bool ok = unpackAndInstall(path, zip->folder, progress, before_install, info);
    progress("Cleaning up", "", -1);
    removeTree(WORK_FOLDER);
    if (ok) sourceSetInstalled(NULL);
    if (ok && delete_zip) info->zip_left = unlink(path) != 0;
    return ok ? UpdateResult_Installed : UpdateResult_Failed;
}

//-----------------------------------------------------------------------------
// Installing from GitHub
//-----------------------------------------------------------------------------

/// Gets what GitHub's API says about the source's releases. Null after a failure.
static json_object* askServer(const char* server, const char* source, const char* what,
                              UpdateInfo* info) {
    char url[512];
    snprintf(url, sizeof(url), "%s/repos/%s/%s", server, source, what);
    TextBuffer answer = {0};
    json_object* root = NULL;
    if (httpGet(url, appendText, &answer, info->error, sizeof(info->error))) {
        root = answer.text ? json_tokener_parse(answer.text) : NULL;
        if (!root) snprintf(info->error, sizeof(info->error), "The server's answer is damaged.");
    } else if (strstr(info->error, "error 404")) {
        snprintf(info->error, sizeof(info->error),
                 "%s has no releases, or is not on GitHub (error 404).", source);
    } else if (strstr(info->error, "error 403") || strstr(info->error, "error 429")) {
        snprintf(info->error, sizeof(info->error),
                 "GitHub allows only some questions per hour. Try again later.");
    }
    free(answer.text);
    return root;
}

UpdateResult updateCheck(const char* server, UpdateProgress progress, UpdateRelease* release,
                         UpdateInfo* info) {
    memset(info, 0, sizeof(*info));
    const char* source = sourceSelected();
    progress("Checking for an update", source, -1);
    json_object* root = askServer(server, source, "releases/latest", info);
    if (!root) return UpdateResult_Failed;
    const unsigned found = readRelease(root, source, release, 0, 1);
    json_object_put(root);
    if (!found) {
        snprintf(info->error, sizeof(info->error),
                 "The latest release of %s has no kaiHEN zip that can be installed.", source);
        return UpdateResult_Failed;
    }
    release->latest = true;
    compareReleases(release, 1);
    if (release->installed || release->same_version || release->older) return UpdateResult_Current;
    // Newer, from another source, or in place of one without a release's version.
    char installed[64];
    SourceRecord record;
    updateInstalledVersion(installed, sizeof(installed));
    return sourceInstalled(installed, &record) || isNewer(release->version, installed)
        ? UpdateResult_Available : UpdateResult_Current;
}

/// The newest first. In the same release, the order stays.
static void sortReleases(UpdateRelease* releases, unsigned count) {
    static UpdateRelease moved;
    for (unsigned i = 1; i < count; i++) {
        unsigned at = i;
        while (at && strcmp(releases[i].published, releases[at - 1].published) > 0) at--;
        if (at == i) continue;
        moved = releases[i];
        memmove(&releases[at + 1], &releases[at], (i - at) * sizeof(moved));
        releases[at] = moved;
    }
}

const UpdateRelease* updateListReleases(const char* server, UpdateProgress progress,
                                        unsigned* count, UpdateInfo* info) {
    static UpdateRelease releases[MAX_RELEASES];
    memset(info, 0, sizeof(*info));
    *count = 0;
    const char* source = sourceSelected();
    progress("Looking for releases", source, -1);
    json_object* root = askServer(server, source, "releases?per_page=50", info);
    if (!root) return NULL;
    if (json_object_is_type(root, json_type_array))
        for (size_t i = 0; i < json_object_array_length(root); i++)
            *count = readRelease(json_object_array_get_idx(root, i), source, releases, *count,
                                 MAX_RELEASES);
    json_object_put(root);
    if (!*count) {
        snprintf(info->error, sizeof(info->error),
                 "%s has no kaiHEN release that can be installed.", source);
        return NULL;
    }
    sortReleases(releases, *count);
    for (unsigned i = 0; i < *count; i++)
        if ((releases[i].latest = !releases[i].prerelease)) break;
    compareReleases(releases, *count);
    return releases;
}

UpdateResult updateInstall(const UpdateRelease* release, UpdateProgress progress,
                           void (*before_install)(void), UpdateInfo* info) {
    static UpdateZip zip;
    memset(info, 0, sizeof(*info));
    memset(&zip, 0, sizeof(zip));
    strcpy(info->version, release->version);
    removeTree(WORK_FOLDER);
    bool ok = downloadZip(release, progress, info->error, sizeof(info->error));
    if (ok && (!inspectZip(ZIP_FILE, &zip) || strcmp(zip.version, release->version))) {
        snprintf(info->error, sizeof(info->error), "The zip is not a kaiHEN release.");
        ok = false;
    }
    info->no_reload = zip.no_reload;
    ok = ok && unpackAndInstall(ZIP_FILE, zip.folder, progress, before_install, info);
    progress("Cleaning up", "", -1);
    removeTree(WORK_FOLDER);
    if (!ok) return UpdateResult_Failed;
    SourceRecord record = {0};
    strcpy(record.source, release->source);
    strcpy(record.version, release->version);
    strcpy(record.published, release->published);
    strcpy(record.zip_sha256, release->sha256);
    // Without the record the installed kaiHEN's source is not known: no harm.
    sourceSetInstalled(&record);
    return UpdateResult_Installed;
}

//-----------------------------------------------------------------------------
// Backups
//-----------------------------------------------------------------------------

bool updateBackup(UpdateProgress progress, UpdateInfo* info) {
    char folder[BACKUP_FOLDER_SIZE];
    memset(info, 0, sizeof(*info));
    updateInstalledVersion(info->version, sizeof(info->version));
    if (!backupMake(info->version, NULL, progress, folder, &info->had_backup)) {
        snprintf(info->error, sizeof(info->error),
                 "The files could not be copied. The SD card may be full.");
        return false;
    }
    if (!folder[0]) {
        snprintf(info->error, sizeof(info->error), "The SD card has no kaiHEN.");
        return false;
    }
    backupsPrune(folder, "");
    return true;
}

UpdateResult updateRestore(const Backup* chosen, UpdateProgress progress,
                           void (*before_install)(void), UpdateInfo* info) {
    static Backup backup;
    static FileList files, installed;
    char replaced[BACKUP_FOLDER_SIZE], version[64];
    // The list that it is from is loaded again below.
    backup = *chosen;
    memset(info, 0, sizeof(*info));
    strcpy(info->version, backup.version);
    removeTree(WORK_FOLDER);
    bool ok = backupUnpack(&backup, NEW_FOLDER, &files, progress);
    if (!ok)
        snprintf(info->error, sizeof(info->error),
                 "The backup is damaged, or the SD card is full. Nothing was changed.");
    const unsigned new_count = files.count;
    if (ok) {
        int hen_reload = 0;
        info->no_reload = !readSystemFile(NEW_FOLDER "/" SYSTEM_FILE, version, sizeof(version),
                                          &hen_reload) || hen_reload != HEN_RELOAD_VERSION;
        ok = backupListInstalled(&installed);
        for (unsigned i = 0; ok && i < installed.count; i++)
            ok = hasFile(&files, installed.names[i]) || addFile(&files, installed.names[i]);
        if (!ok) snprintf(info->error, sizeof(info->error), "kaiHEN has too many files.");
    }
    ok = ok && replaceInstalled(&files, new_count, progress, before_install, info, replaced);
    progress("Cleaning up", "", -1);
    removeTree(WORK_FOLDER);
    if (!ok) return UpdateResult_Failed;
    sourceSetInstalled(backup.known ? &backup.record : NULL);
    backupsPrune(replaced, backup.folder);
    return UpdateResult_Installed;
}
