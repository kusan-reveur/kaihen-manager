// SPDX-License-Identifier: GPL-2.0-only
#include "sources.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <json-c/json.h>
#include "catalog.h"
#include "files.h"

#define OFFICIAL "ouncebrew/kaihen"
/// The default source.
#ifndef REPOSITORY
#define REPOSITORY OFFICIAL
#endif
#define STATE_FILE SD_ROOT CONFIG_FOLDER "/state.json"
#define MAX_TEXT 0x4000

/// For a console that never had the catalog. These publish releases that this app can install.
static const char* const Forks[] = {"SeanHeuc/kaihen", "Ben216k/kaihen"};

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
// The list
//-----------------------------------------------------------------------------

bool sourceSame(const char* a, const char* b) {
    return !strcasecmp(a, b);
}

bool sourceParse(const char* text, char* name) {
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

static void addSource(const char* name, const char* about, bool added) {
    for (unsigned i = 0; i < g_source_count; i++)
        if (sourceSame(g_sources[i].name, name)) return;
    if (g_source_count == MAX_SOURCES) return;
    Source* source = &g_sources[g_source_count++];
    snprintf(source->name, sizeof(source->name), "%s", name);
    snprintf(source->about, sizeof(source->about), "%s", about);
    source->official = sourceSame(name, OFFICIAL);
    source->added = added;
}

const Source* sourcesLoad(unsigned* count) {
    g_source_count = 0;
    // Whatever is in the catalog, these stay.
    addSource(REPOSITORY, "", false);
    addSource(OFFICIAL, "", false);
    const Catalog* catalog = catalogLoad();
    for (unsigned i = 0; i < catalog->source_count; i++)
        addSource(catalog->sources[i].repository, catalog->sources[i].about, false);
    for (unsigned i = 0; !catalog->known && i < sizeof(Forks) / sizeof(Forks[0]); i++)
        addSource(Forks[i], "", false);
    char* text = readText(SD_ROOT SOURCES_FILE, MAX_TEXT);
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
        if (sourceParse(line, name)) addSource(name, "", true);
        line = next;
    }
    free(text);
    if (count) *count = g_source_count;
    return g_sources;
}

void sourcesWriteExample(void) {
    if (fileExists(SD_ROOT SOURCES_FILE)) return;
    replaceText(SD_ROOT SOURCES_FILE,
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
    char* text = readText(STATE_FILE, MAX_TEXT);
    // A power cut can leave only the new one.
    if (!text) text = readText(STATE_FILE ".new", MAX_TEXT);
    json_object* root = text ? json_tokener_parse(text) : NULL;
    free(text);
    char name[SOURCE_NAME_SIZE];
    getText(root, "source", name, sizeof(name));
    if (!sourceParse(name, g_state.selected)) g_state.selected[0] = '\0';
    json_object* installed = NULL;
    if (json_object_object_get_ex(root, "installed", &installed)) {
        SourceRecord* record = &g_state.record;
        getText(installed, "source", name, sizeof(name));
        getText(installed, "version", record->version, sizeof(record->version));
        getText(installed, "published", record->published, sizeof(record->published));
        getText(installed, "zip_sha256", record->zip_sha256, sizeof(record->zip_sha256));
        getText(installed, "hen_sha256", g_state.hen_sha256, sizeof(g_state.hen_sha256));
        g_state.has_record = sourceParse(name, record->source) && g_state.hen_sha256[0];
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
    const bool written = replaceText(STATE_FILE, json_object_to_json_string_ext(
        root, JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_NOSLASHESCAPE));
    json_object_put(root);
    return written;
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
    char hen[SHA256_TEXT_SIZE];
    if (!hashFile(SD_ROOT "/" HEN_FILE, hen) || strcmp(hen, g_state.hen_sha256)) return false;
    *record = g_state.record;
    return true;
}

bool sourceSetInstalled(const SourceRecord* record) {
    loadState();
    if (!record && !g_state.has_record) return true;
    g_state.has_record = false;
    if (record) {
        g_state.record = *record;
        g_state.has_record = hashFile(SD_ROOT "/" HEN_FILE, g_state.hen_sha256);
    }
    return saveState();
}
