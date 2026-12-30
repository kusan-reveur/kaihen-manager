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
#include "install.h"
#include "nso.h"
#include "paths.h"

/// The version of the handover between two HENs (common/hen_reload.h).
#define HEN_RELOAD_VERSION 1

#define UNKNOWN_VERSION "unknown"

/// Every HEN that has the handover writes this file.
#define RELOAD_REPORT "/kaihen/hen-reload.txt"

#define MAX_SYSTEM_FILE 0x10000
#define MAX_HEN_FILE 0x800000
#define MAX_ZIPS 64
#define MAX_RELEASES 64
/// Earlier releases have no system.json, and nobody has tried them with this app.
#define OLDEST_RELEASE 20261128
/// A zip with more files is something else, such as a copy of an SD card.
#define MAX_ZIP_ENTRIES 4096
#define MAX_ZIP (512ull << 20)

//-----------------------------------------------------------------------------
// The installed kaiHEN
//-----------------------------------------------------------------------------

/// A version without the "v" that some put before it: v1.1.0 is 1.1.0.
static const char* bareVersion(const char* text) {
    return text + ((*text == 'v' || *text == 'V') && text[1] >= '0' && text[1] <= '9');
}

/// Reads the text of a system.json.
static bool parseSystem(const char* text, char* version, size_t size, int* hen_reload) {
    json_object* root = json_tokener_parse(text);
    json_object* value = NULL;
    const bool found = json_object_object_get_ex(root, "version", &value) &&
        json_object_is_type(value, json_type_string);
    if (found) snprintf(version, size, "%s", bareVersion(json_object_get_string(value)));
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
        snprintf(version, size, UNKNOWN_VERSION);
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
/// had a date: 20261201.1 is {0, 20261201, 1}, and 1.0.2 is {1, 1, 0, 2}. So every
/// date is older than every other version. 1.1 is the same as 1.1.0. Forks add a name
/// to it, as in 20261227.chlorine, which does not count.
typedef struct {
    unsigned long parts[5];
} Version;

static bool parseVersion(const char* text, Version* version) {
    unsigned long numbers[4] = {0};
    const size_t first = strspn(text, "0123456789");
    unsigned count = 0;
    for (const char* at = text;; at++) {
        const size_t digits = strspn(at, "0123456789");
        if (!digits || digits > 9 || count == 4) return false;
        numbers[count++] = strtoul(at, NULL, 10);
        at += digits;
        if (*at != '.' || !strspn(at + 1, "0123456789")) break;
    }
    const bool date = first == 8;
    *version = (Version){{!date, numbers[0], numbers[1], numbers[2], numbers[3]}};
    // One number alone can be anything, such as the start of a commit's name.
    return date || count > 1;
}

static bool isNewer(const char* latest, const char* installed) {
    Version new_version, old_version;
    if (!parseVersion(latest, &new_version)) return false;
    // A build without a release's version.
    if (!parseVersion(installed, &old_version)) return true;
    for (unsigned i = 0; i < sizeof(new_version.parts) / sizeof(*new_version.parts); i++)
        if (new_version.parts[i] != old_version.parts[i])
            return new_version.parts[i] > old_version.parts[i];
    return false;
}

static bool isNumbered(const char* version) {
    Version parsed;
    return parseVersion(version, &parsed) && parsed.parts[0];
}

bool updateIsNumbered(void) {
    char version[64];
    updateInstalledVersion(version, sizeof(version));
    return isNumbered(version);
}

bool updateMayLosePlugins(const char* version) {
    return isNumbered(version) && !updateIsNumbered();
}

static bool isTooOld(const char* tag) {
    Version version;
    return parseVersion(tag, &version) && !version.parts[0] && version.parts[1] < OLDEST_RELEASE;
}

/// How well a release's file fits as its zip of kaiHEN: 0 is kaiHEN-VERSION.zip, 1 a
/// variant of it, and 2 one without a version. 3 is a zip of kaiHEN whose name says
/// another version, which some releases have too, 4 any other zip, and -1 no zip.
/// The zip of 1.0.0 is kaihen_1_0_0.zip, so an underscore counts as a dot.
static int rankZip(const char* file_name, const char* version) {
    static const char Start[] = "kaihen";
    char name[sizeof(((GithubFile*)0)->name)];
    if (strlen(file_name) >= sizeof(name)) return -1;
    strcpy(name, file_name);
    for (char* at = name; *at; at++)
        if (*at == '_' && !strchr(version, '_')) *at = '.';
    const size_t length = strlen(name), start = strlen(Start);
    if (length < 4 || strcasecmp(name + length - 4, ".zip")) return -1;
    if (strncasecmp(name, Start, start)) return 4;
    const char* number = name + start + strspn(name + start, "-_. v");
    const char* found = strstr(name, version);
    if (found) return found == number && !strcasecmp(found + strlen(version), ".zip") ? 0 : 1;
    return *number >= '0' && *number <= '9' ? 3 : 2;
}

/// Adds the zips of a release, as GitHub describes it, to the array: first
/// kaiHEN-VERSION.zip. When no name fits, it adds all its zips, as updateInstall looks
/// into them. Returns the new count.
static unsigned readRelease(json_object* object, const char* source, UpdateRelease* releases,
                            unsigned count, unsigned limit) {
    const char* version = bareVersion(githubText(object, "tag_name"));
    bool fits = false;
    json_object* assets = githubFiles(object);
    json_object* value = NULL;
    if (!*version || strlen(version) >= sizeof(releases->version) || isTooOld(version) || !assets)
        return count;
    const bool prerelease = json_object_object_get_ex(object, "prerelease", &value) &&
        json_object_get_boolean(value);
    for (int rank = 0; rank <= (fits ? 2 : 4); rank++)
        for (size_t i = 0; i < json_object_array_length(assets) && count < limit; i++) {
            json_object* asset = json_object_array_get_idx(assets, i);
            static GithubFile file;
            if (rankZip(githubText(asset, "name"), version) != rank ||
                !githubReadFile(asset, MAX_ZIP, &file)) continue;
            UpdateRelease* release = &releases[count];
            memset(release, 0, sizeof(*release));
            snprintf(release->source, sizeof(release->source), "%s", source);
            snprintf(release->published, sizeof(release->published), "%s",
                     githubText(object, "published_at"));
            strcpy(release->version, version);
            fits |= rank <= 2;
            release->file = file;
            release->megabytes = (double)file.size / 1e6;
            release->prerelease = prerelease;
            notesRead(githubText(object, "body"), release->notes, sizeof(release->notes));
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
            release->installed = !strcmp(release->file.sha256, record.zip_sha256);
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
// Unpacking and installing
//-----------------------------------------------------------------------------

/// Whether the entry is the bootstrap.bin beside the folder, as in a release,
/// or in it.
static bool isBootstrap(const char* name, const char* folder) {
    size_t inside = strlen(folder);
    size_t beside = inside ? inside - 1 : 0;
    while (beside && folder[beside - 1] != '/') beside--;
    return (!strncmp(name, folder, inside) && !strcmp(name + inside, "bootstrap.bin")) ||
        (!strncmp(name, folder, beside) && !strcmp(name + beside, "bootstrap.bin"));
}

/// By the name of an app. It calls itself nx-hbmenu.
static bool isHbmenu(const char* name) {
    static const char Menu[] = "hbmenu";
    const size_t length = strlen(name), end = strlen(Menu);
    return length >= end && !strcasecmp(name + length - end, Menu);
}

/// Whether the file is another menu, such as Sphaira. One without a name is damaged or no
/// program.
static bool isOtherMenu(const char* path) {
    char name[APP_NAME_SIZE];
    return readAppName(path, name) && !isHbmenu(name);
}

/// Whether one is in hbmenu's place.
static bool hasOtherMenu(void) {
    return isOtherMenu(SD_ROOT "/" HBMENU_FILE);
}

static bool hasSpareHbmenu(void) {
    char name[APP_NAME_SIZE];
    return readAppName(SD_ROOT "/" SPARE_HBMENU_FILE, name) && isHbmenu(name);
}

typedef struct {
    const char* folder; ///< Where the zip has everything.
    bool no_menu;       ///< Leaves hbmenu out.
} KaihenPlace;

/// Takes kaiHEN itself: the kaihen/ folder in the zip's given folder, and bootstrap.bin.
/// Also hbmenu, unless the user has another menu. OunceShell, which a release also has,
/// stays as the user has it.
static const char* placeKaihen(void* context, const char* name, const FileList* files) {
    static const char Kaihen[] = "kaihen/";
    const KaihenPlace* place = context;
    const char* folder = place->folder;
    const size_t prefix = strlen(folder);
    if (!strncmp(name, folder, prefix) && !strcmp(name + prefix, HBMENU_FILE))
        return place->no_menu ? NULL : HBMENU_FILE;
    const char* relative = BOOTSTRAP_FILE;
    if (!isBootstrap(name, folder)) {
        if (strncmp(name, folder, prefix) || strncmp(name + prefix, Kaihen, strlen(Kaihen)))
            return NULL;
        relative = name + prefix;
    }
    // A zip can have bootstrap.bin in both places.
    return strcmp(relative, BOOTSTRAP_FILE) || !hasFile(files, relative) ? relative : NULL;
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
    installLast(files, new_count, SYSTEM_FILE);
    before_install();
    if (!installFiles(files, new_count, progress)) {
        snprintf(info->error, sizeof(info->error),
                 "The files could not be replaced. The old ones were put back.");
        return false;
    }
    return true;
}

/// Makes the unpacked system.json say what is installed, or writes one. The one in the
/// zip of 1.0.0 is that of 20261201.1, without hot reload, so later nothing could tell
/// them apart.
static bool correctSystemFile(const UpdateInfo* info, FileList* files) {
    static const char Path[] = NEW_FOLDER "/" SYSTEM_FILE;
    char version[64];
    int hen_reload = 0;
    const bool found = readSystemFile(Path, version, sizeof(version), &hen_reload);
    const bool right_reload = info->no_reload || hen_reload == HEN_RELOAD_VERSION;
    if (found && !strcmp(version, info->version) && right_reload) return true;
    char* text = readText(Path, MAX_SYSTEM_FILE);
    json_object* root = text ? json_tokener_parse(text) : NULL;
    free(text);
    if (!json_object_is_type(root, json_type_object)) {
        json_object_put(root);
        root = json_object_new_object();
    }
    if (!root) return false;
    json_object_object_add(root, "version", json_object_new_string(info->version));
    if (!right_reload)
        json_object_object_add(root, "hen_reload", json_object_new_int(HEN_RELOAD_VERSION));
    const bool written = replaceText(Path, json_object_to_json_string_ext(root,
        JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_SPACED | JSON_C_TO_STRING_NOSLASHESCAPE));
    json_object_put(root);
    return written && (hasFile(files, SYSTEM_FILE) || addFile(files, SYSTEM_FILE));
}

/// info has the version, and whether kaiHEN can reload into it.
static bool unpackAndInstall(const char* zip_path, const char* folder, UpdateProgress progress,
                             void (*before_install)(void), UpdateInfo* info) {
    static FileList files;
    files.count = 0;
    info->other_menu = hasOtherMenu();
    KaihenPlace place = {folder, info->other_menu && !hasSpareHbmenu()};
    const bool unpacked = installUnpack(zip_path, placeKaihen, &place, &files, progress);
    // The user can go back to the hbmenu that the other menu has put aside. It should fit
    // this kaiHEN then.
    const bool spare = unpacked && info->other_menu && hasFile(&files, HBMENU_FILE);
    if (spare) {
        installLast(&files, files.count, HBMENU_FILE);
        files.count--;
    }
    if (!unpacked || !replaceOtherBootstrap(&files) || !hasFile(&files, HEN_FILE) ||
        !correctSystemFile(info, &files)) {
        snprintf(info->error, sizeof(info->error), "The release could not be unpacked. "
                 "The zip is damaged, or the SD card is full.");
        return false;
    }
    char backup[BACKUP_FOLDER_SIZE];
    if (!replaceInstalled(&files, files.count, progress, before_install, info, backup))
        return false;
    static const char Spare[] = SD_ROOT "/" SPARE_HBMENU_FILE, Old[] = WORK_FOLDER "/hbmenu.nro";
    if (spare && !rename(Spare, Old) && rename(NEW_FOLDER "/" HBMENU_FILE, Spare))
        rename(Old, Spare);
    backupsPrune(backup, "");
    return true;
}

//-----------------------------------------------------------------------------
// Zips on the SD card
//-----------------------------------------------------------------------------

static UpdateZip g_zips[MAX_ZIPS];

/// Reads the zip's current file, up to the limit, and adds a 0. The caller frees it.
static char* readZipFile(unzFile zip, int limit, int* used) {
    char* data = calloc(1, (size_t)limit);
    *used = 0;
    if (!data || unzOpenCurrentFile(zip) != UNZ_OK) {
        free(data);
        return NULL;
    }
    int size = 0;
    while (*used < limit - 1 &&
           (size = unzReadCurrentFile(zip, data + *used, (unsigned)(limit - 1 - *used))) > 0)
        *used += size;
    if (unzCloseCurrentFile(zip) == UNZ_OK && size >= 0) return data;
    free(data);
    return NULL;
}

/// Reads the version of the kaiHEN in out->folder from its system.json, and whether
/// kaiHEN can reload into it. A release can forget to say so, as 1.0.0 did: then its
/// HEN tells. The version is empty when nothing says it.
static void readZipVersion(unzFile zip, UpdateZip* out) {
    char name[MAX_ENTRY_NAME];
    int size = 0, hen_reload = 0;
    snprintf(name, sizeof(name), "%s%s", out->folder, SYSTEM_FILE);
    char* text = unzLocateFile(zip, name, 1) == UNZ_OK
        ? readZipFile(zip, MAX_SYSTEM_FILE, &size) : NULL;
    if (!text || !parseSystem(text, out->version, sizeof(out->version), &hen_reload))
        out->version[0] = '\0';
    free(text);
    snprintf(name, sizeof(name), "%s%s", out->folder, HEN_FILE);
    if (!hen_reload && unzLocateFile(zip, name, 1) == UNZ_OK) {
        char* hen = readZipFile(zip, MAX_HEN_FILE, &size);
        if (hen && nsoHasText((const uint8_t*)hen, (size_t)size, RELOAD_REPORT))
            hen_reload = HEN_RELOAD_VERSION;
        free(hen);
    }
    out->no_reload = hen_reload != HEN_RELOAD_VERSION;
}

/// The version in a name such as kaihen_1_0_0.zip, or an empty one.
static void readNameVersion(const char* name, char* version, size_t size) {
    static const char Start[] = "kaihen";
    Version parsed;
    *version = '\0';
    if (strncasecmp(name, Start, strlen(Start))) return;
    name += strlen(Start);
    name += strspn(name, "-_. v");
    size_t length = strspn(name, "0123456789._");
    while (length && strchr("._", name[length - 1])) length--;
    if (length >= size) return;
    memcpy(version, name, length);
    version[length] = '\0';
    for (char* at = version; *at; at++)
        if (*at == '_') *at = '.';
    if (!parseVersion(version, &parsed)) *version = '\0';
}

/// Takes the version in the zip's name when its system.json has none, or still has the
/// date of an older one, as in the zip of 1.0.0.
static void correctZipVersion(UpdateZip* zip) {
    char named[32];
    readNameVersion(zip->name, named, sizeof(named));
    if (*named && (!zip->version[0] || (isNumbered(named) && !isNumbered(zip->version))))
        strcpy(zip->version, named);
    if (!zip->version[0]) strcpy(zip->version, UNKNOWN_VERSION);
}

/// Looks for a folder with HEN in kaihen/, wherever the zip has it. With several, the
/// first that says its version is taken.
static bool inspectZip(const char* path, UpdateZip* out) {
    unzFile zip = unzOpen64(path);
    unz_global_info64 global;
    bool found = false;
    bool ok = zip && unzGetGlobalInfo64(zip, &global) == UNZ_OK &&
        global.number_entry <= MAX_ZIP_ENTRIES;
    for (uint64_t i = 0; ok && !(found && out->version[0]) && i < global.number_entry; i++) {
        char name[MAX_ENTRY_NAME] = "";
        unz64_file_pos position;
        ok = (i ? unzGoToNextFile(zip) : unzGoToFirstFile(zip)) == UNZ_OK &&
            unzGetCurrentFileInfo64(zip, NULL, name, sizeof(name) - 1, NULL, 0, NULL, 0) == UNZ_OK;
        const size_t length = strlen(name), end = strlen(HEN_FILE);
        if (!ok || length < end || strcmp(name + length - end, HEN_FILE)) continue;
        const size_t folder = length - end;
        if (folder >= sizeof(out->folder) || (folder && name[folder - 1] != '/')) continue;
        UpdateZip here = *out;
        memcpy(here.folder, name, folder);
        here.folder[folder] = '\0';
        ok = unzGetFilePos64(zip, &position) == UNZ_OK;
        if (ok) readZipVersion(zip, &here);
        if (!found || here.version[0]) *out = here;
        found = true;
        ok = ok && unzGoToFilePos64(zip, &position) == UNZ_OK;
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
        correctZipVersion(&zip);
        zip.megabytes = (double)file.st_size / 1e6;
        zip.installed = !strcmp(zip.version, installed) && strcmp(installed, UNKNOWN_VERSION);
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

bool updateDeleteZip(const UpdateZip* zip) {
    char path[MAX_PATH_LENGTH];
    snprintf(path, sizeof(path), "%s/%s", SD_ROOT, zip->name);
    unlink(path);
    return !fileExists(path);
}

//-----------------------------------------------------------------------------
// Installing from GitHub
//-----------------------------------------------------------------------------

bool updateLatest(const char* server, const char* source, UpdateRelease* release, char* error,
                  size_t error_size) {
    json_object* root = githubAsk(server, source, "releases/latest", error, error_size);
    if (!root) return false;
    const unsigned found = readRelease(root, source, release, 0, 1);
    json_object_put(root);
    if (!found)
        snprintf(error, error_size,
                 "The latest release of %s has no kaiHEN zip that can be installed.", source);
    release->latest = found;
    return found;
}

UpdateResult updateCompare(UpdateRelease* release) {
    release->installed = release->same_version = release->older = false;
    compareReleases(release, 1);
    if (release->installed || release->same_version || release->older) return UpdateResult_Current;
    // Newer, from another source, in place of one without a release's version, or with a
    // version that cannot be compared.
    char installed[64];
    SourceRecord record;
    Version version;
    updateInstalledVersion(installed, sizeof(installed));
    return sourceInstalled(installed, &record) || isNewer(release->version, installed) ||
        !parseVersion(release->version, &version)
        ? UpdateResult_Available : UpdateResult_Current;
}

UpdateResult updateCheck(const char* server, UpdateProgress progress, UpdateRelease* release,
                         UpdateInfo* info) {
    memset(info, 0, sizeof(*info));
    const char* source = sourceSelected();
    progress("Checking for an update", source, -1);
    return updateLatest(server, source, release, info->error, sizeof(info->error))
        ? updateCompare(release) : UpdateResult_Failed;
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
    json_object* root = githubAsk(server, source, "releases?per_page=50", info->error,
                                  sizeof(info->error));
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
    char name[80];
    snprintf(name, sizeof(name), "kaiHEN %s", release->version);
    bool ok = githubDownload(&release->file, ZIP_FILE, name, progress, info->error,
                             sizeof(info->error));
    // Its system.json can have another version, or be missing, but GitHub's checksum is
    // right: this is what was released with that tag.
    if (ok && !inspectZip(ZIP_FILE, &zip)) {
        snprintf(info->error, sizeof(info->error),
                 "%s has no kaiHEN in it. Nothing was changed.", release->file.name);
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
    strcpy(record.zip_sha256, release->file.sha256);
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
    info->other_menu = hasOtherMenu();
    // Which menu the user wants does not depend on kaiHEN: another one that was the menu then
    // does not come back either.
    if (ok && hasFile(&files, HBMENU_FILE) && (info->other_menu ||
        (isOtherMenu(NEW_FOLDER "/" HBMENU_FILE) && fileExists(SD_ROOT "/" HBMENU_FILE)))) {
        installLast(&files, files.count, HBMENU_FILE);
        files.count--;
    }
    const unsigned new_count = files.count;
    if (ok) {
        int hen_reload = 0;
        info->no_reload = !readSystemFile(NEW_FOLDER "/" SYSTEM_FILE, version, sizeof(version),
                                          &hen_reload) || hen_reload != HEN_RELOAD_VERSION;
        // A menu that is not in the backup stays: it is not in this list.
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
