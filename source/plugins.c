// SPDX-License-Identifier: GPL-2.0-only
#include "plugins.h"

#include <dirent.h>
#include <json-c/json.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "files.h"
#include "paths.h"

#define MAX_PLUGINS 64
/// kaiHEN ignores a larger toolbox.json.
#define MAX_TOOLBOX 1024
#define STATUS_FILE SD_ROOT "/kaihen/plugin-status.txt"
/// Where kaiHENs before the plugin folders put what they made from the plugins.
#define OLD_PACKAGES SD_ROOT "/kaihen/plugin-packages"

static Plugin g_plugins[MAX_PLUGINS];

//-----------------------------------------------------------------------------
// What the installed kaiHEN does with plugins
//-----------------------------------------------------------------------------

typedef struct {
    /// How a plugin is kept from starting by itself.
    enum {
        Rule_Flag,    ///< With flags/manual.flag in its folder.
        Rule_Toolbox, ///< With "auto_start": false in the toolbox.json there.
        Rule_File     ///< It starts NAME.nso in PLUGINS_FOLDER, and nothing in folders.
    } kind;
    bool games; ///< "attach": true in toolbox.json makes it a part of games.
} Rules;

static const char* find(const char* data, size_t size, const char* text) {
    const size_t length = strlen(text);
    const char* const end = data + size;
    for (const char* at = data; (size_t)(end - at) >= length; at++) {
        at = memchr(at, *text, (size_t)(end - at) - length + 1);
        if (!at) return NULL;
        if (!memcmp(at, text, length)) return at;
    }
    return NULL;
}

static bool contains(const char* data, size_t size, const char* text) {
    return find(data, size, text) != NULL;
}

/// Versions do not tell: forks number theirs alike. But whatever starts kaiHEN has
/// the texts for STATUS_FILE and the paths in it as they are.
static Rules readRules(void) {
    enum { Limit = 0x200000 };
    Rules rules = {Rule_Flag, false};
    const char* path = SD_ROOT "/" BOOTSTRAP_FILE;
    if (!fileExists(path)) path = SD_ROOT "/" OTHER_BOOTSTRAP_FILE;
    FILE* file = fopen(path, "rb");
    char* data = file ? malloc(Limit) : NULL;
    if (data) {
        const size_t size = fread(data, 1, Limit, file);
        if (contains(data, size, "flags/manual.flag")) rules.kind = Rule_Flag;
        else if (contains(data, size, "auto_start is false")) rules.kind = Rule_Toolbox;
        else if (contains(data, size, "@Sdcard:/kaihen/plugin-packages/")) rules.kind = Rule_File;
        rules.games = contains(data, size, "attach in toolbox.json");
    }
    free(data);
    if (file) fclose(file);
    return rules;
}

//-----------------------------------------------------------------------------
// A plugin's files
//-----------------------------------------------------------------------------

typedef struct {
    char loose[MAX_PATH_LENGTH];  ///< PLUGINS_FOLDER/NAME.nso
    char folder[MAX_PATH_LENGTH]; ///< PLUGINS_FOLDER/NAME, with these in it:
    char program[MAX_PATH_LENGTH];
    char toolbox[MAX_PATH_LENGTH];
    char flags[MAX_PATH_LENGTH];
    char flag[MAX_PATH_LENGTH];
} Paths;

static bool validName(const char* name) {
    return *name && *name != '.' && strlen(name) < PLUGIN_NAME_SIZE && !strpbrk(name, "/\\:");
}

static Paths pathsOf(const char* name) {
    Paths paths;
#define SET(field, ...) snprintf(paths.field, sizeof(paths.field), SD_ROOT PLUGINS_FOLDER \
                                 "/" __VA_ARGS__)
    SET(loose, "%s.nso", name);
    SET(folder, "%s", name);
    SET(program, "%s/%s.nso", name, name);
    SET(toolbox, "%s/toolbox.json", name);
    SET(flags, "%s/flags", name);
    SET(flag, "%s/flags/manual.flag", name);
#undef SET
    return paths;
}

static bool isFile(const char* path) {
    struct stat info;
    return !stat(path, &info) && S_ISREG(info.st_mode);
}

/// The bytes of a file, or of everything in a folder.
static double sizeOf(const char* path, int depth) {
    struct stat info;
    if (stat(path, &info)) return 0;
    if (!S_ISDIR(info.st_mode)) return (double)info.st_size;
    DIR* folder = depth < 8 ? opendir(path) : NULL;
    if (!folder) return 0;
    double size = 0;
    struct dirent* entry;
    while ((entry = readdir(folder))) {
        char child[MAX_PATH_LENGTH];
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        const int length = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (length > 0 && (size_t)length < sizeof(child)) size += sizeOf(child, depth + 1);
    }
    closedir(folder);
    return size;
}

/// Null when there is none, or when kaiHEN ignores it as well.
static json_object* readToolbox(const Paths* paths) {
    char* text = readText(paths->toolbox, MAX_TOOLBOX + 2);
    json_object* root = NULL;
    if (text && strlen(text) <= MAX_TOOLBOX) {
        // Some editors on Windows begin a file with this mark.
        const char* begin = strncmp(text, "\xef\xbb\xbf", 3) ? text : text + 3;
        json_tokener* tokener = json_tokener_new();
        if (tokener) {
            json_tokener_set_flags(tokener, JSON_TOKENER_STRICT);
            root = json_tokener_parse_ex(tokener, begin, (int)strlen(begin) + 1);
            json_tokener_free(tokener);
        }
        if (root && !json_object_is_type(root, json_type_object)) {
            json_object_put(root);
            root = NULL;
        }
    }
    free(text);
    return root;
}

/// Whether a key is there with this value, and not with one of another type.
static bool toolboxSays(const Paths* paths, const char* key, bool value) {
    json_object *root = readToolbox(paths), *item = NULL;
    const bool result = root && json_object_object_get_ex(root, key, &item) &&
        json_object_is_type(item, json_type_boolean) && json_object_get_boolean(item) == value;
    if (root) json_object_put(root);
    return result;
}

//-----------------------------------------------------------------------------
// A plugin's version
//-----------------------------------------------------------------------------

/// The rest of a length in the LZ4 format: from 15 on, it goes on in the next bytes.
static bool readLength(const uint8_t* in, size_t in_size, size_t* at, size_t* length) {
    if (*length < 15) return true;
    uint8_t more;
    do {
        if (*at == in_size) return false;
        more = in[(*at)++];
        *length += more;
    } while (more == 255);
    return true;
}

/// Unpacks a block in the LZ4 format, but no more than out_size bytes. Returns how
/// many there are: only those before the damage, or before the block's end.
static size_t unpack(const uint8_t* in, size_t in_size, uint8_t* out, size_t out_size) {
    size_t at = 0, count = 0;
    while (at < in_size && count < out_size) {
        const unsigned token = in[at++];
        size_t literals = token >> 4, match = token & 15;
        if (!readLength(in, in_size, &at, &literals)) break;
        if (literals > in_size - at) literals = in_size - at;
        if (literals > out_size - count) literals = out_size - count;
        memcpy(out + count, in + at, literals);
        at += literals;
        count += literals;
        if (in_size - at < 2) break;
        const size_t back = in[at] | (size_t)in[at + 1] << 8;
        at += 2;
        if (!back || back > count || !readLength(in, in_size, &at, &match)) break;
        // Byte by byte: it may repeat what it writes.
        for (match += 4; match && count < out_size; match--, count++) out[count] = out[count - back];
    }
    return count;
}

/// The read-only data of an NSO, or null. To be freed.
static char* readOnlyData(const char* path, size_t* size) {
    enum { Limit = 0x400000, Packed = 2 };
    uint32_t header[0x40];
    FILE* file = fopen(path, "rb");
    if (!file) return NULL;
    uint8_t *in = NULL, *out = NULL;
    if (fread(header, sizeof(header), 1, file) == 1 && !memcmp(header, "NSO0", 4)) {
        const uint32_t offset = header[8], stored = header[25];
        const size_t in_size = stored < Limit ? stored : Limit;
        *size = header[10] < Limit ? header[10] : Limit;
        in = malloc(in_size + 1);
        out = malloc(*size + 1);
        if (in && out && !fseek(file, (long)offset, SEEK_SET)) {
            const size_t count = fread(in, 1, in_size, file);
            if (header[3] & Packed) {
                *size = unpack(in, count, out, *size);
            } else {
                if (*size > count) *size = count;
                memcpy(out, in, *size);
            }
        } else {
            *size = 0;
        }
    }
    free(in);
    fclose(file);
    return (char*)out;
}

/// How many characters there are that a version can have.
static size_t versionLength(const char* text, const char* end) {
    size_t length = 0;
    while (text + length < end && text[length] &&
           strchr("0123456789.+-_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ", text[length]))
        length++;
    return length;
}

static bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

/// Takes over a version, without the "v" before it.
static bool setVersion(char* version, const char* text, size_t length) {
    if (length > 1 && (*text == 'v' || *text == 'V') && isDigit(text[1])) text++, length--;
    if (!length || length >= PLUGIN_VERSION_SIZE) return false;
    snprintf(version, PLUGIN_VERSION_SIZE, "%.*s", (int)length, text);
    return true;
}

/// kaiHEN has no place for a version. Ultrahand, which some plugins are made for, looks
/// for "NXVR", a length and the version soon after the module's name, which the read-only
/// data begins with, and else for a text like "NAME v1.2.0".
static void findVersion(const char* data, size_t size, const char* name, char* version) {
    const char* const end = data + size;
    for (size_t at = 0; at < 512 && at + 8 <= size; at += 4) {
        uint32_t length;
        memcpy(&length, data + at + 4, sizeof(length));
        const char* const text = data + at + 8;
        if (!memcmp(data + at, "NXVR", 4) && length <= (size_t)(end - text) &&
            versionLength(text, text + length) == length && setVersion(version, text, length))
            return;
    }
    const size_t name_length = strlen(name);
    for (const char* at = data; (at = find(at, (size_t)(end - at), name)); at++) {
        const char* text = at + name_length;
        // Not the end of a longer name.
        if ((at > data && versionLength(at - 1, at)) || text == end || *text++ != ' ') continue;
        size_t length = versionLength(text, end);
        while (length && strchr(".+-_", text[length - 1])) length--;
        const size_t v = length && (*text == 'v' || *text == 'V');
        // With a dot: "NAME 2 failed" is no version.
        if (length > v && isDigit(text[v]) && memchr(text, '.', length) &&
            setVersion(version, text, length))
            return;
    }
}

/// Reads the version, but only once: it takes a moment, and the list is loaded again
/// after each change.
static void readVersion(Plugin* plugin, const char* path) {
    static struct {
        char name[PLUGIN_NAME_SIZE], version[PLUGIN_VERSION_SIZE];
        off_t size;
        time_t time;
    } known[MAX_PLUGINS];
    static unsigned next;
    struct stat info;
    if (stat(path, &info)) return;
    unsigned i = 0;
    while (i < MAX_PLUGINS && strcmp(known[i].name, plugin->name)) i++;
    if (i == MAX_PLUGINS) i = next++ % MAX_PLUGINS;
    else if (known[i].size == info.st_size && known[i].time == info.st_mtime) {
        strcpy(plugin->version, known[i].version);
        return;
    }
    size_t size = 0;
    char* data = readOnlyData(path, &size);
    if (data) findVersion(data, size, plugin->name, plugin->version);
    free(data);
    strcpy(known[i].name, plugin->name);
    strcpy(known[i].version, plugin->version);
    known[i].size = info.st_size;
    known[i].time = info.st_mtime;
}

//-----------------------------------------------------------------------------
// The list
//-----------------------------------------------------------------------------

/// Takes over what kaiHEN wrote about a plugin: a line "NAME: running", or one
/// with the reason why not.
static void readStatus(Plugin* plugin, const char* status) {
    const size_t length = strlen(plugin->name);
    for (const char* line = status; line && *line; line = strchr(line, '\n')) {
        if (*line == '\n') line++;
        if (strncasecmp(line, plugin->name, length) || strncmp(line + length, ": ", 2)) continue;
        line += length + 2;
        plugin->was_started = !strncmp(line, "running", 7);
        // That it does not start by itself is no problem.
        const size_t end = strcspn(line, "\r\n");
        const bool chosen = contains(line, end, "manual.flag") || contains(line, end, "auto_start");
        const char* const stop = line + end;
        if (plugin->was_started || chosen || !strncmp(line, "added to games", 14)) return;
        if (!strncmp(line, "not started: ", 13)) line += 13;
        // kaiHEN writes "<name>.nso", not the name.
        const char* const place = strstr(line, "<name>");
        if (place && place < stop)
            snprintf(plugin->problem, sizeof(plugin->problem), "%.*s%s%.*s", (int)(place - line),
                     line, plugin->name, (int)(stop - place - 6), place + 6);
        else
            snprintf(plugin->problem, sizeof(plugin->problem), "%.*s", (int)(stop - line), line);
        return;
    }
}

static Plugin* findPlugin(const char* name, unsigned* count) {
    for (unsigned i = 0; i < *count; i++)
        if (!strcasecmp(g_plugins[i].name, name)) return &g_plugins[i];
    if (*count == MAX_PLUGINS) return NULL;
    Plugin* plugin = &g_plugins[(*count)++];
    memset(plugin, 0, sizeof(*plugin));
    snprintf(plugin->name, sizeof(plugin->name), "%s", name);
    return plugin;
}

static int byName(const void* a, const void* b) {
    return strcasecmp(((const Plugin*)a)->name, ((const Plugin*)b)->name);
}

const Plugin* pluginsLoad(unsigned* count) {
    *count = 0;
    DIR* folder = opendir(SD_ROOT PLUGINS_FOLDER);
    if (!folder) return g_plugins;
    const Rules rules = readRules();
    struct dirent* entry;
    while ((entry = readdir(folder))) {
        char* name = entry->d_name;
        char path[MAX_PATH_LENGTH];
        struct stat info;
        snprintf(path, sizeof(path), "%s/%s", SD_ROOT PLUGINS_FOLDER, name);
        if (name[0] == '.' || stat(path, &info)) continue;
        if (!S_ISDIR(info.st_mode)) {
            const size_t length = strlen(name);
            if (length <= 4 || strcasecmp(name + length - 4, ".nso")) continue;
            name[length - 4] = '\0';
        }
        // kaiHEN skips these too: LayeredFS is a part of it now.
        if (!validName(name) || !strcasecmp(name, "layeredfs") || !strcasecmp(name, "__MACOSX"))
            continue;
        // Without plugin folders, one without a plugin is something else.
        if (S_ISDIR(info.st_mode) && rules.kind == Rule_File && !isFile(pathsOf(name).program))
            continue;
        findPlugin(name, count);
    }
    closedir(folder);

    char* status = readText(STATUS_FILE, 0x4000);
    for (unsigned i = 0; i < *count; i++) {
        Plugin* plugin = &g_plugins[i];
        const Paths paths = pathsOf(plugin->name);
        const bool loose = isFile(paths.loose);
        plugin->complete = loose || isFile(paths.program);
        // With both, the loose one is the newer one.
        if (plugin->complete) readVersion(plugin, loose ? paths.loose : paths.program);
        plugin->megabytes = (sizeOf(paths.loose, 0) + sizeOf(paths.folder, 0)) / 1e6;
        plugin->for_games = rules.games && toolboxSays(&paths, "attach", true);
        plugin->startable = plugin->complete && !plugin->for_games &&
            (rules.kind != Rule_File || loose);
        plugin->automatic = plugin->complete &&
            (rules.kind == Rule_File ? loose : rules.kind == Rule_Flag ? !isFile(paths.flag) :
             !toolboxSays(&paths, "auto_start", false));
        readStatus(plugin, status);
    }
    free(status);
    qsort(g_plugins, *count, sizeof(g_plugins[0]), byName);
    return g_plugins;
}

//-----------------------------------------------------------------------------
// Changes
//-----------------------------------------------------------------------------

/// Writes "auto_start": false, or takes it out. All else in the file stays.
static bool writeToolbox(const Paths* paths, bool automatic) {
    json_object* root = readToolbox(paths);
    if (!root) {
        // kaiHEN ignores a damaged file, and starts the plugin.
        if (automatic) return true;
        if (fileExists(paths->toolbox) || !(root = json_object_new_object())) return false;
    }
    bool ok = true;
    if (automatic) json_object_object_del(root, "auto_start");
    else ok = !json_object_object_add(root, "auto_start", json_object_new_boolean(false));
    if (ok && !json_object_object_length(root)) {
        unlink(paths->toolbox);
        ok = !fileExists(paths->toolbox);
    } else if (ok) {
        const char* text = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PRETTY |
                                                          JSON_C_TO_STRING_NOSLASHESCAPE);
        if (strlen(text) > MAX_TOOLBOX)
            text = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PLAIN |
                                                  JSON_C_TO_STRING_NOSLASHESCAPE);
        ok = strlen(text) <= MAX_TOOLBOX && replaceText(paths->toolbox, text);
    }
    json_object_put(root);
    return ok;
}

static bool writeFlag(const Paths* paths, bool automatic) {
    if (!automatic) {
        FILE* file = makeParents(paths->flag) ? fopen(paths->flag, "wb") : NULL;
        return file && !fclose(file);
    }
    unlink(paths->flag);
    if (fileExists(paths->flag)) return false;
    // Only when nothing else is in them: they were made for the flag.
    rmdir(paths->flags);
    rmdir(paths->folder);
    return true;
}

/// For a kaiHEN that starts every NAME.nso in PLUGINS_FOLDER: moves it into the
/// plugin's folder, where a newer kaiHEN looks for it, or back.
static bool moveProgram(const Paths* paths, bool automatic) {
    const char* from = automatic ? paths->program : paths->loose;
    const char* to = automatic ? paths->loose : paths->program;
    // With both, the loose one is the newer one: kaiHEN itself does the same.
    if (!isFile(from) || (automatic && isFile(to))) return isFile(to);
    if (!makeParents(to)) return false;
    unlink(to);
    return !rename(from, to);
}

bool pluginSetAutomatic(const char* name, bool automatic, char* error, size_t error_size) {
    snprintf(error, error_size, "The SD card may be full, write-protected or damaged.");
    if (!validName(name)) return false;
    const Paths paths = pathsOf(name);
    const Rules rules = readRules();
    // The flag always goes with it: the choice then still counts after an update of kaiHEN.
    if (!writeFlag(&paths, automatic)) return false;
    const bool ok = rules.kind == Rule_Flag ||
        (rules.kind == Rule_Toolbox ? writeToolbox(&paths, automatic)
                                    : moveProgram(&paths, automatic));
    if (ok) {
        if (automatic) rmdir(paths.folder);
        return true;
    }
    if (rules.kind == Rule_Toolbox && !automatic && fileExists(paths.toolbox))
        snprintf(error, error_size, "The file toolbox.json in the plugin's folder is damaged or "
                 "too large. kaiHEN ignores it.");
    writeFlag(&paths, !automatic);
    return false;
}

bool pluginExists(const char* name) {
    const Paths paths = pathsOf(name);
    return isFile(paths.loose) || isFile(paths.program);
}

void pluginPlace(const char* name, char* path, size_t size) {
    const Paths paths = pathsOf(name);
    const bool loose = isFile(paths.loose) ||
        (!isFile(paths.program) && readRules().kind == Rule_File);
    snprintf(path, size, "%s", (loose ? paths.loose : paths.program) + strlen(SD_ROOT "/"));
}

bool pluginDelete(const char* name) {
    if (!validName(name)) return false;
    const Paths paths = pathsOf(name);
    char package[MAX_PATH_LENGTH];
    snprintf(package, sizeof(package), OLD_PACKAGES "/%s.nsp", name);
    unlink(paths.loose);
    removeTree(paths.folder);
    unlink(package);
    return !fileExists(paths.loose) && !fileExists(paths.folder);
}
