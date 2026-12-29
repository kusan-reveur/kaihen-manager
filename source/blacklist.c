// SPDX-License-Identifier: GPL-2.0-only
// The format and the services are described on
// https://switchbrew.org/wiki/Shared_Database_services#FunctionBlackList and
// https://switchbrew.org/wiki/BCAT_services
#include "blacklist.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <json-c/json.h>
#ifdef __SWITCH__
#include <switch.h>
#include "files.h"
#endif

#define MAX_LIST 0x100000

/// The editions that the exploits use. The others do not matter.
static const struct {
    const char* name;
    uint64_t ids[2]; ///< The full game, and its demo.
} Games[BLACKLIST_GAMES] = {
    {"SmileBASIC", {0x0100C9100B06A000, 0x0100B4B00F9F6000}}, // SmileBASIC 4
    {"Civ 7", {0x0100C3601518C000}},                          // for Switch 1
    {"Seedsow", {0x0100EE5021C9E000, 0x010042D022AEA000}},    // Seedsow Lullaby
    {"Minecraft", {0x0100D71004694000}},                      // for Switch 1
};

//-----------------------------------------------------------------------------
// A list
//-----------------------------------------------------------------------------

static const char* getText(json_object* object, const char* key) {
    json_object* value = NULL;
    return json_object_object_get_ex(object, key, &value) &&
        json_object_is_type(value, json_type_string) ? json_object_get_string(value) : NULL;
}

static bool getNumber(json_object* object, const char* key, int64_t* number) {
    json_object* value = NULL;
    if (!json_object_object_get_ex(object, key, &value) ||
        !json_object_is_type(value, json_type_int)) return false;
    *number = json_object_get_int64(value);
    return true;
}

/// Null when the console or this app does not understand the list.
static json_object* parseList(const char* text, uint32_t* version) {
    json_object* root = text ? json_tokener_parse(text) : NULL;
    json_object* records = NULL;
    int64_t format = 0, number = 0;
    if (json_object_is_type(root, json_type_object) &&
        getNumber(root, "compatibility_version", &format) && format == 1 &&
        getNumber(root, "version", &number) && number >= 0 && number <= UINT32_MAX &&
        json_object_object_get_ex(root, "records", &records) &&
        json_object_is_type(records, json_type_array)) {
        *version = (uint32_t)number;
        return root;
    }
    json_object_put(root);
    return NULL;
}

static bool isAbout(json_object* record, uint64_t id) {
    static const char* const Keys[] = {"application_id", "program_id"};
    for (int i = 0; i < 2; i++) {
        const char* text = getText(record, Keys[i]);
        if (text && strtoull(text, NULL, 16) == id) return true;
    }
    return false;
}

/// What a record does to the start of its game. The worst is last.
typedef enum { Block_None, Block_GameUpdate, Block_Start } Block;

/// Whatever is not known blocks the start.
static Block readBlock(json_object* record, const uint8_t firmware[3], char* reason, size_t size) {
    // A record can also be about a function in the game, such as local play.
    const char* function = getText(record, "function_id");
    int64_t raw = 0;
    if (function ? strcmp(function, "Launch") != 0
                 : getNumber(record, "function_id_raw", &raw) && raw != 5) return Block_None;
    const char* type = getText(record, "type");
    if (type && !strcmp(type, "ApplicationUpdateRequired")) {
        snprintf(reason, size, "blocked without an update of the game");
        return Block_GameUpdate;
    }
    json_object* system = NULL;
    int64_t last[3] = {0};
    if (!type || strcmp(type, "SystemUpdateRequired") ||
        !json_object_object_get_ex(record, "system", &system) ||
        !getNumber(system, "major", &last[0]) || !getNumber(system, "minor", &last[1]) ||
        !getNumber(system, "micro", &last[2])) {
        snprintf(reason, size, "blocked");
        return Block_Start;
    }
    // The system version must be above this one.
    snprintf(reason, size, "blocked up to system %u.%u.%u", (uint8_t)last[0], (uint8_t)last[1],
             (uint8_t)last[2]);
    for (int i = 0; firmware && i < 3; i++)
        if (firmware[i] != last[i]) return firmware[i] < last[i] ? Block_Start : Block_None;
    return Block_Start;
}

/// The worst that the records do to an edition of a game.
static Block findBlock(json_object* records, uint64_t id, const uint8_t firmware[3], char* reason,
                       size_t size) {
    Block worst = Block_None;
    for (size_t i = 0; id && records && i < json_object_array_length(records); i++) {
        json_object* record = json_object_array_get_idx(records, i);
        char text[48];
        const Block block = isAbout(record, id) ? readBlock(record, firmware, text, sizeof(text))
                                                : Block_None;
        if (block <= worst) continue;
        worst = block;
        snprintf(reason, size, "%s", text);
    }
    return worst;
}

void blacklistRead(const char* system, const char* download, bool complete, uint32_t loaded,
                   const uint8_t firmware[3], Blacklist* blacklist) {
    memset(blacklist, 0, sizeof(*blacklist));
    blacklist->loaded = loaded;
    for (unsigned i = 0; i < BLACKLIST_GAMES; i++) blacklist->games[i].name = Games[i].name;
    uint32_t system_version = 0, download_version = 0;
    json_object* system_list = parseList(system, &system_version);
    json_object* download_list = parseList(download, &download_version);
    if (!system_list || (download && !download_list)) complete = false;

    // The console uses the download only when its version is higher.
    json_object* list = system_list;
    blacklist->version = system_version;
    if (download_list && (!system_list || download_version > system_version)) {
        list = download_list;
        blacklist->version = download_version;
        blacklist->downloaded = true;
    }
    blacklist->found = list;
    // It uses one that was not read.
    if (loaded > blacklist->version) complete = false;

    json_object* records = NULL;
    if (list) json_object_object_get_ex(list, "records", &records);
    for (unsigned i = 0; i < BLACKLIST_GAMES; i++) {
        char full[48], demo[48];
        const uint64_t* ids = Games[i].ids;
        const Block full_block = findBlock(records, ids[0], firmware, full, sizeof(full));
        const Block demo_block = findBlock(records, ids[1], firmware, demo, sizeof(demo));
        blacklist->games[i].status = full_block || demo_block ? Blacklist_Blocked :
            complete ? Blacklist_Allowed : Blacklist_Unknown;
        if (full_block || demo_block)
            snprintf(blacklist->games[i].reason, sizeof(blacklist->games[i].reason), "%s%s",
                     !ids[1] || (full_block && demo_block) ? "" :
                     full_block ? "full game " : "demo ", full_block ? full : demo);
    }
    json_object_put(system_list);
    json_object_put(download_list);
}

//-----------------------------------------------------------------------------
// The console's lists
//-----------------------------------------------------------------------------

#ifdef __SWITCH__

/// The one that comes with system updates.
static char* readSystemList(void) {
    if (R_FAILED(romfsMountFromDataArchive(0x0400000000000828, NcmStorageId_BuiltInSystem,
                                           "blacklist"))) return NULL;
    char* text = readText("blacklist:/blacklist.json", MAX_LIST);
    romfsUnmount("blacklist");
    return text;
}

static bool isMissing(Result rc) {
    return rc == MAKERESULT(122, 2) || rc == MAKERESULT(2, 1002);
}

/// Reads the file with a session that has it open.
static char* readDownloadedFile(Service* file) {
    u64 size = 0, done = 0;
    if (R_FAILED(serviceDispatchOut(file, 2, size)) || size >= MAX_LIST) return NULL;
    char* text = calloc(1, size + 1);
    while (text && done < size) {
        u64 count = 0;
        const Result rc = serviceDispatchInOut(file, 1, done, count,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{text + done, size - done}});
        if (R_FAILED(rc) || !count || count > size - done) {
            free(text);
            return NULL;
        }
        done += count;
    }
    return text;
}

/// The one that the console downloads by itself, through its service for that
/// (BCAT). *missing: there is none, which is normal.
static char* readDownloadedList(bool* missing) {
    const struct {
        char folder[0x20], file[0x20];
    } name = {"blacklist", "blacklist.json"};
    const u64 owner = 0x040000000000102E;
    Service bcat = {0}, storage = {0}, file = {0};
    char* text = NULL;
    Result rc = smGetService(&bcat, "bcat:s");
    if (R_SUCCEEDED(rc))
        rc = serviceDispatchIn(&bcat, 2, owner, .out_num_objects = 1, .out_objects = &storage);
    if (R_SUCCEEDED(rc))
        rc = serviceDispatch(&storage, 0, .out_num_objects = 1, .out_objects = &file);
    if (R_SUCCEEDED(rc)) rc = serviceDispatchIn(&file, 0, name);
    *missing = isMissing(rc);
    if (R_SUCCEEDED(rc)) text = readDownloadedFile(&file);
    serviceClose(&file);
    serviceClose(&storage);
    serviceClose(&bcat);
    return text;
}

/// The version of the list that the console uses now, or 0.
static u32 loadedVersion(void) {
    Service shared = {0};
    u32 version = 0;
    if (R_FAILED(smGetService(&shared, "pl:s"))) return 0;
    if (R_FAILED(serviceDispatchOut(&shared, 106, version))) version = 0;
    serviceClose(&shared);
    return version;
}

void blacklistCheck(Blacklist* blacklist) {
    SetSysFirmwareVersion version;
    bool known = false;
    if (R_SUCCEEDED(setsysInitialize())) {
        known = R_SUCCEEDED(setsysGetFirmwareVersion(&version));
        setsysExit();
    }
    const uint8_t firmware[3] = {known ? version.major : 0, known ? version.minor : 0,
                                 known ? version.micro : 0};
    bool missing = false;
    char* system = readSystemList();
    char* download = readDownloadedList(&missing);
    blacklistRead(system, download, download || missing, loadedVersion(), known ? firmware : NULL,
                  blacklist);
    free(system);
    free(download);
}

#endif

//-----------------------------------------------------------------------------
// Texts
//-----------------------------------------------------------------------------

/// Adds to the text, as far as it fits.
__attribute__((format(printf, 3, 4)))
static void append(char* text, size_t size, const char* format, ...) {
    const size_t length = strlen(text);
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text + length, size - length, format, arguments);
    va_end(arguments);
}

static unsigned countGames(const Blacklist* blacklist, BlacklistStatus status) {
    unsigned count = 0;
    for (unsigned i = 0; i < BLACKLIST_GAMES; i++) count += blacklist->games[i].status == status;
    return count;
}

const char* blacklistWord(BlacklistStatus status) {
    return status == Blacklist_Allowed ? "allowed" : status == Blacklist_Blocked ? "blocked" : "unknown";
}

const char* blacklistWarning(const Blacklist* blacklist) {
    return countGames(blacklist, Blacklist_Blocked)
        ? "Do not restart the console if you start kaiHEN with a blocked game" :
        countGames(blacklist, Blacklist_Unknown)
        ? "The blacklist could not be read: a console restart might block kaiHEN" : NULL;
}

void blacklistAdvice(const Blacklist* blacklist, char* text, size_t size) {
    const char* warning = blacklistWarning(blacklist);
    text[0] = '\0';
    if (!warning) {
        append(text, size, "Restart the console to use it.");
        return;
    }
    append(text, size, "It needs a restart of the console.\n");
    unsigned blocked = 0;
    for (unsigned i = 0; i < BLACKLIST_GAMES; i++)
        if (blacklist->games[i].status == Blacklist_Blocked)
            append(text, size, "%s%s", blocked++ ? ", " : "Blocked: ", blacklist->games[i].name);
    append(text, size, "%s%s.", blocked ? "\n" : "", warning);
}

void blacklistDescribe(const Blacklist* blacklist, char* text, size_t size) {
    text[0] = '\0';
    for (unsigned i = 0; i < BLACKLIST_GAMES; i++)
        append(text, size, "%s: %s\n", blacklist->games[i].name,
               blacklist->games[i].status == Blacklist_Blocked ? blacklist->games[i].reason
               : blacklistWord(blacklist->games[i].status));
    if (blacklist->found && blacklist->loaded && blacklist->version > blacklist->loaded)
        append(text, size, "The console still uses list %u. This one counts after a restart.",
               (unsigned)blacklist->loaded);
    else if (blacklist->found)
        append(text, size, blacklist->downloaded ? "The console downloaded this list by itself."
                                                 : "This list is part of the system.");
}
