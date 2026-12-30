// SPDX-License-Identifier: GPL-2.0-only
#include "catalog.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <json-c/json.h>
#include "files.h"
#include "github.h"
#include "http.h"

#ifndef CATALOG_REPOSITORY
#define CATALOG_REPOSITORY "kusan-reveur/kaihen-catalog"
#endif
/// What this version of the app understands.
#define FORMAT 1

static Catalog g_catalog;
static bool g_loaded;

//-----------------------------------------------------------------------------
// Reading an entry. One that breaks a rule is left out.
//-----------------------------------------------------------------------------

/// Reads a text. False when it is too long, or no plain text in one line. A missing one is
/// empty, which is only right when it is optional.
static bool readLine(json_object* entry, const char* key, bool optional, char* out, size_t size) {
    json_object* value = NULL;
    out[0] = '\0';
    if (!json_object_object_get_ex(entry, key, &value)) return optional;
    if (!json_object_is_type(value, json_type_string)) return false;
    const char* text = json_object_get_string(value);
    const size_t length = (size_t)json_object_get_string_len(value);
    if (length >= size || strlen(text) != length || (!length && !optional)) return false;
    for (size_t i = 0; i < length; i++)
        if ((unsigned char)text[i] < ' ' || text[i] == 0x7f) return false;
    strcpy(out, text);
    return true;
}

static bool readRepository(json_object* entry, char* name) {
    char text[SOURCE_NAME_SIZE];
    return readLine(entry, "repository", false, text, sizeof(text)) && sourceParse(text, name);
}

static bool readSource(json_object* entry, CatalogSource* source) {
    return readRepository(entry, source->repository) &&
        readLine(entry, "about", true, source->about, sizeof(source->about));
}

static bool startsWith(const char* text, const char* start) {
    return !strncasecmp(text, start, strlen(start));
}

static bool endsWith(const char* text, const char* end) {
    const size_t length = strlen(text), end_length = strlen(end);
    return length > end_length && !strcasecmp(text + length - end_length, end);
}

bool catalogMayPlace(const char* path) {
    return safeName(path) && startsWith(path, "switch/") &&
        !startsWith(path, "switch/kaihen-manager") &&
        strcasecmp(path, "switch/.overlays/ovlmenu.ovl");
}

static bool readPlaces(json_object* entry, CatalogPlugin* plugin) {
    json_object* places = NULL;
    if (!json_object_object_get_ex(entry, "also", &places)) return true;
    if (!json_object_is_type(places, json_type_array) ||
        json_object_array_length(places) > MAX_CATALOG_PLACES) return false;
    for (size_t i = 0; i < json_object_array_length(places); i++) {
        json_object* value = json_object_array_get_idx(places, i);
        if (!json_object_is_type(value, json_type_string)) return false;
        const char* text = json_object_get_string(value);
        char* place = plugin->places[plugin->place_count++];
        if (strlen(text) + 1 >= sizeof(plugin->places[0])) return false;
        // As a file in it, a folder can be checked like a file.
        const bool folder = *text && text[strlen(text) - 1] == '/';
        sprintf(place, "%s%s", text, folder ? "x" : "");
        if (!catalogMayPlace(place)) return false;
        strcpy(place, text);
        // Many put their files into these.
        if (!strcasecmp(place, "switch/") || !strcasecmp(place, "switch/.overlays/") ||
            !strcasecmp(place, "switch/.packages/")) return false;
    }
    return true;
}

static bool readPlugin(json_object* entry, bool app, CatalogPlugin* plugin) {
    char name[PLUGIN_NAME_SIZE];
    const size_t size = sizeof(name) - (app ? strlen(APPS_FOLDER) : 0);
    // An app that is one file in /switch. Versions of this app before 3.4.0 ignore these.
    const bool single = app && !json_object_object_get_ex(entry, "app", NULL);
    const char* key = single ? "nro" : app ? "app" : "plugin";
    if (!readLine(entry, key, false, name, size) || *name == '.' ||
        !readLine(entry, "name", false, plugin->name, sizeof(plugin->name)) ||
        !readLine(entry, "author", false, plugin->author, sizeof(plugin->author)) ||
        !readRepository(entry, plugin->repository) ||
        !readLine(entry, "file", false, plugin->file, sizeof(plugin->file)) ||
        !readLine(entry, "about", false, plugin->about, sizeof(plugin->about)) ||
        !readLine(entry, "after", true, plugin->after, sizeof(plugin->after)) ||
        !readLine(entry, "warning", true, plugin->warning, sizeof(plugin->warning))) return false;
    for (const char* c = name; *c; c++)
        if (!isalnum((unsigned char)*c) && !strchr("._-", *c)) return false;
    plugin->app = app;
    strcpy(plugin->plugin, app ? APPS_FOLDER : "");
    strcat(plugin->plugin, name);
    const char* star = strchr(plugin->file, '*');
    if ((star && strchr(star + 1, '*')) || strchr(plugin->file, '/')) return false;
    // This app updates itself, and Sphaira's own installer is in sphaira.c.
    if (app)
        return catalogMayPlace(plugin->plugin) && strcasecmp(name, "sphaira") &&
            endsWith(name, ".nro") == single &&
            endsWith(plugin->file, ".nro");
    // Ultrahand's own installer is in ultrahand.c, and kaiHEN has a LayeredFS.
    if (!strcasecmp(name, "nx-ovlloader") || !strcasecmp(name, "layeredfs")) return false;
    return (endsWith(plugin->file, ".zip") || endsWith(plugin->file, ".nso")) &&
        readPlaces(entry, plugin);
}

//-----------------------------------------------------------------------------
// The catalog
//-----------------------------------------------------------------------------

static json_object* getArray(json_object* root, const char* key) {
    json_object* array = NULL;
    return json_object_object_get_ex(root, key, &array) &&
        json_object_is_type(array, json_type_array) ? array : NULL;
}

static void readPlugins(json_object* array, bool app, Catalog* catalog) {
    const size_t count = array ? json_object_array_length(array) : 0;
    for (size_t i = 0; i < count && catalog->plugin_count < MAX_CATALOG_PLUGINS; i++) {
        CatalogPlugin plugin = {0};
        bool good = readPlugin(json_object_array_get_idx(array, i), app, &plugin);
        for (unsigned j = 0; j < catalog->plugin_count; j++)
            if (!strcasecmp(catalog->plugins[j].plugin, plugin.plugin)) good = false;
        if (good) catalog->plugins[catalog->plugin_count++] = plugin;
    }
}

static bool readTip(json_object* entry, CatalogTip* tip) {
    return readLine(entry, "for", false, tip->name, sizeof(tip->name)) &&
        readLine(entry, "title", false, tip->title, sizeof(tip->title)) &&
        readLine(entry, "text", false, tip->text, sizeof(tip->text)) &&
        readLine(entry, "plugin", true, tip->plugin, sizeof(tip->plugin));
}

static bool readAvoid(json_object* entry, CatalogAvoid* avoid) {
    char tag[sizeof(avoid->version) + 1];
    if (!readLine(entry, "for", false, avoid->name, sizeof(avoid->name)) ||
        !readLine(entry, "version", false, tag, sizeof(tag)) ||
        !readLine(entry, "why", false, avoid->why, sizeof(avoid->why))) return false;
    const char* version = githubBareTag(tag);
    if (strlen(version) >= sizeof(avoid->version)) return false;
    strcpy(avoid->version, version);
    return true;
}

/// Other keys can be for later versions of the app, or for other programs.
static bool parse(const char* text, Catalog* catalog) {
    memset(catalog, 0, sizeof(*catalog));
    json_object *root = json_tokener_parse(text), *format = NULL;
    catalog->known = json_object_is_type(root, json_type_object) &&
        json_object_object_get_ex(root, "format", &format) &&
        json_object_is_type(format, json_type_int) && json_object_get_int(format) == FORMAT;
    json_object* sources = catalog->known ? getArray(root, "kaihen") : NULL;
    const size_t source_count = sources ? json_object_array_length(sources) : 0;
    for (size_t i = 0; i < source_count && catalog->source_count < MAX_CATALOG_SOURCES; i++) {
        CatalogSource source = {0};
        if (readSource(json_object_array_get_idx(sources, i), &source))
            catalog->sources[catalog->source_count++] = source;
    }
    // Versions of this app before 3.2.0 ignore the apps.
    readPlugins(catalog->known ? getArray(root, "apps") : NULL, true, catalog);
    readPlugins(catalog->known ? getArray(root, "plugins") : NULL, false, catalog);
    // Versions of this app before 3.4.0 ignore the tips.
    json_object* tips = catalog->known ? getArray(root, "tips") : NULL;
    const size_t tip_count = tips ? json_object_array_length(tips) : 0;
    for (size_t i = 0; i < tip_count && catalog->tip_count < MAX_CATALOG_TIPS; i++) {
        CatalogTip tip = {0};
        if (readTip(json_object_array_get_idx(tips, i), &tip))
            catalog->tips[catalog->tip_count++] = tip;
    }
    // Versions of this app before 3.6.0 ignore these.
    json_object* avoid = catalog->known ? getArray(root, "avoid") : NULL;
    const size_t avoid_count = avoid ? json_object_array_length(avoid) : 0;
    for (size_t i = 0; i < avoid_count && catalog->avoid_count < MAX_CATALOG_AVOID; i++) {
        CatalogAvoid one = {0};
        if (readAvoid(json_object_array_get_idx(avoid, i), &one))
            catalog->avoid[catalog->avoid_count++] = one;
    }
    if (root) json_object_put(root);
    return catalog->known;
}

const Catalog* catalogLoad(void) {
    if (g_loaded) return &g_catalog;
    g_loaded = true;
    // A power cut can leave only the new one.
    static const char* const Files[] = {SD_ROOT CATALOG_FILE, SD_ROOT CATALOG_FILE ".new"};
    for (int i = 0; i < 2 && !g_catalog.known; i++) {
        char* text = readText(Files[i], CATALOG_SIZE);
        if (text) parse(text, &g_catalog);
        free(text);
    }
    return &g_catalog;
}

const char* catalogProblem(const char* name, const char* version) {
    const Catalog* catalog = catalogLoad();
    for (unsigned i = 0; i < catalog->avoid_count; i++)
        if (!strcasecmp(catalog->avoid[i].name, name) &&
            !strcmp(catalog->avoid[i].version, version)) return catalog->avoid[i].why;
    return NULL;
}

bool catalogUpdate(const char* text) {
    static Catalog catalog;
    if (!parse(text, &catalog)) return false;
    char* old = readText(SD_ROOT CATALOG_FILE, CATALOG_SIZE);
    // Without a copy it still counts until the app closes.
    if (!old || strcmp(old, text)) replaceText(SD_ROOT CATALOG_FILE, text);
    free(old);
    g_catalog = catalog;
    g_loaded = true;
    return true;
}

typedef struct {
    char* text;
    size_t size;
} Buffer;

static bool appendText(void* context, const void* bytes, size_t size) {
    Buffer* buffer = context;
    if (size >= CATALOG_SIZE - buffer->size) return false;
    memcpy(buffer->text + buffer->size, bytes, size);
    buffer->size += size;
    buffer->text[buffer->size] = '\0';
    return true;
}

bool catalogDownload(const char* server, char* text, char* error, size_t error_size) {
    char url[512];
    Buffer buffer = {text, 0};
    text[0] = '\0';
    snprintf(url, sizeof(url), "%s/" CATALOG_REPOSITORY "/main/catalog.json", server);
    return httpGet(url, appendText, &buffer, error, error_size);
}
