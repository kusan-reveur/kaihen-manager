// SPDX-License-Identifier: GPL-2.0-only
#include "sources.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <json-c/json.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include "host.h"
#endif
#include "paths.h"

#define OFFICIAL "ouncebrew/kaihen"
/// The default source.
#ifndef REPOSITORY
#define REPOSITORY OFFICIAL
#endif
#define CONFIG_FOLDER SD_ROOT "/config/kaihen-manager"
#define STATE_FILE CONFIG_FOLDER "/state.json"
#define NEW_STATE_FILE CONFIG_FOLDER "/state.json.new"
#define MAX_TEXT 0x4000
#define COPY_SIZE 0x40000

/// The forks here publish releases that this app can install.
static const char* const BuiltIn[] = {REPOSITORY, OFFICIAL, "SeanHeuc/kaihen", "Ben216k/kaihen"};

static Source g_sources[MAX_SOURCES];
static unsigned g_source_count;

/// What STATE_FILE has.
static struct {
    bool loaded;
    char selected[SOURCE_NAME_SIZE]; ///< Or empty: the default.
    bool has_record;
    SourceRecord record;
    char hen_sha256[65]; ///< Of the record's HEN.
} g_state;

//-----------------------------------------------------------------------------
// Files
//-----------------------------------------------------------------------------

static char* readText(const char* path) {
    FILE* file = fopen(path, "rb");
    if (!file) return NULL;
    char* text = calloc(1, MAX_TEXT);
    if (text) text[fread(text, 1, MAX_TEXT - 1, file)] = '\0';
    fclose(file);
    return text;
}

static bool writeText(const char* path, const char* text) {
    mkdir(SD_ROOT "/config", 0777);
    mkdir(CONFIG_FOLDER, 0777);
    FILE* file = fopen(path, "wb");
    if (!file) return false;
    const size_t size = strlen(text);
    const bool written = fwrite(text, 1, size, file) == size;
    return !fclose(file) && written;
}

/// The SHA-256 of the HEN on the SD card, or an empty text.
static void hashHen(char* hex) {
    hex[0] = '\0';
    FILE* file = fopen(SD_ROOT "/" HEN_FILE, "rb");
    unsigned char* buffer = file ? malloc(COPY_SIZE) : NULL;
    if (buffer) {
        Sha256Context context;
        sha256ContextCreate(&context);
        size_t size;
        while ((size = fread(buffer, 1, COPY_SIZE, file))) sha256ContextUpdate(&context, buffer, size);
        unsigned char hash[32];
        sha256ContextGetHash(&context, hash);
        for (int i = 0; !ferror(file) && i < 32; i++) sprintf(hex + 2 * i, "%02x", hash[i]);
    }
    free(buffer);
    if (file) fclose(file);
}

//-----------------------------------------------------------------------------
// The list
//-----------------------------------------------------------------------------

bool sourceSame(const char* a, const char* b) {
    return !strcasecmp(a, b);
}

/// Reads "OWNER/NAME", or the address of a page of the repository.
static bool parseName(const char* text, char* name) {
    static const char* const Prefixes[] = {"https://", "http://", "www.", "github.com/"};
    for (unsigned i = 0; i < sizeof(Prefixes) / sizeof(Prefixes[0]); i++)
        if (!strncasecmp(text, Prefixes[i], strlen(Prefixes[i]))) text += strlen(Prefixes[i]);
    size_t length = 0, part = 0;
    unsigned parts = 1;
    for (; text[length]; length++) {
        const char c = text[length];
        if (c == '/') {
            // Whatever follows the name is a page.
            if (parts == 2) break;
            if (!part) return false;
            parts++;
            part = 0;
        } else if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') {
            part++;
        } else {
            return false;
        }
    }
    if (length > 4 && part > 4 && !strncasecmp(text + length - 4, ".git", 4)) {
        length -= 4;
        part -= 4;
    }
    if (parts != 2 || !part || length >= SOURCE_NAME_SIZE) return false;
    memcpy(name, text, length);
    name[length] = '\0';
    // "." and ".." would make another address.
    return strspn(name, ".") != strcspn(name, "/") && strspn(name + length - part, ".") != part;
}

static void addSource(const char* name, bool added) {
    for (unsigned i = 0; i < g_source_count; i++)
        if (sourceSame(g_sources[i].name, name)) return;
    if (g_source_count == MAX_SOURCES) return;
    Source* source = &g_sources[g_source_count++];
    snprintf(source->name, sizeof(source->name), "%s", name);
    source->official = sourceSame(name, OFFICIAL);
    source->added = added;
}

const Source* sourcesLoad(unsigned* count) {
    g_source_count = 0;
    for (unsigned i = 0; i < sizeof(BuiltIn) / sizeof(BuiltIn[0]); i++) addSource(BuiltIn[i], false);
    char* text = readText(SD_ROOT SOURCES_FILE);
    char* line = text;
    // Notepad puts a mark before the first line.
    if (line && !strncmp(line, "\xef\xbb\xbf", 3)) line += 3;
    while (line && *line) {
        const size_t length = strcspn(line, "\r\n");
        char* next = line + length + (line[length] != '\0');
        line[length] = '\0';
        line += strspn(line, " \t");
        line[strcspn(line, " \t#")] = '\0';
        char name[SOURCE_NAME_SIZE];
        if (parseName(line, name)) addSource(name, true);
        line = next;
    }
    free(text);
    if (count) *count = g_source_count;
    return g_sources;
}

void sourcesWriteExample(void) {
    struct stat info;
    if (!stat(SD_ROOT SOURCES_FILE, &info)) return;
    writeText(SD_ROOT SOURCES_FILE,
              "# More places to get kaiHEN from: one GitHub repository per line, such as\n"
              "# OWNER/NAME\n"
              "# It needs releases with a zip of kaiHEN's files. A kaiHEN can do anything\n"
              "# on your console: only add those of people that you trust.\n");
}

//-----------------------------------------------------------------------------
// The state
//-----------------------------------------------------------------------------

static void getText(json_object* object, const char* key, char* out, size_t size) {
    json_object* value = NULL;
    const char* text = json_object_object_get_ex(object, key, &value) &&
        json_object_is_type(value, json_type_string) ? json_object_get_string(value) : "";
    snprintf(out, size, "%s", text);
}

static void loadState(void) {
    if (g_state.loaded) return;
    memset(&g_state, 0, sizeof(g_state));
    g_state.loaded = true;
    char* text = readText(STATE_FILE);
    // A power cut can leave only the new one.
    if (!text) text = readText(NEW_STATE_FILE);
    json_object* root = text ? json_tokener_parse(text) : NULL;
    free(text);
    char name[SOURCE_NAME_SIZE];
    getText(root, "source", name, sizeof(name));
    if (!parseName(name, g_state.selected)) g_state.selected[0] = '\0';
    json_object* installed = NULL;
    if (json_object_object_get_ex(root, "installed", &installed)) {
        SourceRecord* record = &g_state.record;
        getText(installed, "source", name, sizeof(name));
        getText(installed, "version", record->version, sizeof(record->version));
        getText(installed, "published", record->published, sizeof(record->published));
        getText(installed, "zip_sha256", record->zip_sha256, sizeof(record->zip_sha256));
        getText(installed, "hen_sha256", g_state.hen_sha256, sizeof(g_state.hen_sha256));
        g_state.has_record = parseName(name, record->source) && g_state.hen_sha256[0];
    }
    json_object_put(root);
}

static bool saveState(void) {
    json_object* root = json_object_new_object();
    if (g_state.selected[0])
        json_object_object_add(root, "source", json_object_new_string(g_state.selected));
    if (g_state.has_record) {
        const SourceRecord* record = &g_state.record;
        json_object* installed = json_object_new_object();
        json_object_object_add(installed, "source", json_object_new_string(record->source));
        json_object_object_add(installed, "version", json_object_new_string(record->version));
        json_object_object_add(installed, "published", json_object_new_string(record->published));
        json_object_object_add(installed, "zip_sha256", json_object_new_string(record->zip_sha256));
        json_object_object_add(installed, "hen_sha256", json_object_new_string(g_state.hen_sha256));
        json_object_object_add(root, "installed", installed);
    }
    const bool written = writeText(NEW_STATE_FILE, json_object_to_json_string_ext(
        root, JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_NOSLASHESCAPE));
    json_object_put(root);
    if (!written) return false;
    // The console does not rename onto a file that exists.
    unlink(STATE_FILE);
    return !rename(NEW_STATE_FILE, STATE_FILE);
}

const char* sourceSelected(void) {
    loadState();
    unsigned count = 0;
    const Source* sources = sourcesLoad(&count);
    for (unsigned i = 0; i < count; i++)
        if (sourceSame(sources[i].name, g_state.selected)) return sources[i].name;
    // None was chosen, or the user took it out of the list.
    return sources[0].name;
}

bool sourceSelect(const char* name) {
    loadState();
    // The name can be in the state itself, or in the list.
    char copy[SOURCE_NAME_SIZE];
    snprintf(copy, sizeof(copy), "%s", name);
    strcpy(g_state.selected, copy);
    return saveState();
}

bool sourceInstalled(const char* version, SourceRecord* record) {
    loadState();
    if (!g_state.has_record || strcmp(g_state.record.version, version)) return false;
    char hen[65];
    hashHen(hen);
    if (strcmp(hen, g_state.hen_sha256)) return false;
    *record = g_state.record;
    return true;
}

bool sourceSetInstalled(const SourceRecord* record) {
    loadState();
    if (!record && !g_state.has_record) return true;
    g_state.has_record = false;
    if (record) {
        hashHen(g_state.hen_sha256);
        g_state.record = *record;
        g_state.has_record = g_state.hen_sha256[0];
    }
    return saveState();
}
