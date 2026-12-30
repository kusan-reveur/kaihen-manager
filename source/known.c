// SPDX-License-Identifier: GPL-2.0-only
#include "known.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apps.h"
#include "listed.h"
#include "paths.h"
#include "sphaira.h"
#include "ultrahand.h"

#define MAX_FILE (64ull << 20)

static KnownPlugin g_plugins[MAX_KNOWN] = {
    [KNOWN_ULTRAHAND] = {.title = "Ultrahand", .repository = "ppkantorski/Ultrahand-Overlay",
     .plugin = ULTRAHAND_PLUGIN, .author = "ppkantorski",
     // "Ounce" is Switch 2. The others are for Switch 1.
     .file = "sdout-ounce.zip",
     .about = "A popular menu that opens over any game",
     .hint = "To open it: " ULTRAHAND_OPEN,
     .use = "To open it: " ULTRAHAND_OPEN " for half a second", .warning = "",
     .stays = "Your settings and packages stay.",
     .remove = "Its menu and its plugin " ULTRAHAND_PLUGIN ". Your settings, packages and other "
               "overlays stay."},
    [KNOWN_SPHAIRA] = {.title = "Sphaira", .repository = "NaGaa95/sphaira",
     .plugin = "switch/sphaira", .app = true, .author = "ITotalJustice and NaGaa95",
     .file = "sphaira.zip", .about = "A homebrew menu with a file manager", .warning = "",
     .stays = "Your settings stay."}};

static void describeSphaira(void) {
    char version[KNOWN_VERSION_SIZE];
    KnownPlugin* plugin = &g_plugins[KNOWN_SPHAIRA];
    const bool installed = sphairaInstalled(version), menu = sphairaIsMenu();
    plugin->hint = !installed ? "" : menu ? "It is your homebrew menu"
        : "The switch makes it your homebrew menu";
    plugin->use = menu ? "It is your homebrew menu"
        : "Open it in hbmenu, or make it your homebrew menu with the switch in its row";
    plugin->remove = installed && menu ? "The app. hbmenu is your menu again then. Your settings "
        "stay." : "The app. Your settings stay.";
}

unsigned knownLoad(void) {
    describeSphaira();
    const Catalog* catalog = catalogLoad();
    for (unsigned i = 0; i < catalog->plugin_count; i++) {
        const CatalogPlugin* plugin = &catalog->plugins[i];
        g_plugins[KNOWN_LISTED + i] = (KnownPlugin){
            .title = plugin->name, .repository = plugin->repository, .plugin = plugin->plugin,
            .author = plugin->author, .file = plugin->file, .about = plugin->about,
            .hint = plugin->after, .use = plugin->after, .warning = plugin->warning,
            .stays = "It replaces only the plugin's own files.", .remove = LISTED_REMOVE,
            .listed = plugin};
        if (!plugin->app) continue;
        KnownPlugin* app = &g_plugins[KNOWN_LISTED + i];
        app->app = true;
        if (!app->use[0]) app->use = "Open it in your homebrew menu";
        app->stays = "Its settings stay.";
        app->remove = "The app. Its settings and other files stay.";
    }
    return KNOWN_LISTED + catalog->plugin_count;
}

const KnownPlugin* knownPlugin(Known known) {
    return &g_plugins[known];
}

void knownProgram(Known known, char* path, size_t size) {
    char name[MAX_NAME];
    appFile(g_plugins[known].plugin, name);
    snprintf(path, size, "%s/%s", SD_ROOT, name);
}

bool knownInstalled(Known known, char version[KNOWN_VERSION_SIZE]) {
    const KnownPlugin* plugin = &g_plugins[known];
    if (known == KNOWN_ULTRAHAND) return ultrahandInstalled(version);
    if (known == KNOWN_SPHAIRA) return sphairaInstalled(version);
    return plugin->app ? appInstalled(plugin->plugin, version)
        : listedInstalled(plugin->plugin, version);
}

bool knownDelete(Known known) {
    const KnownPlugin* plugin = &g_plugins[known];
    if (known == KNOWN_ULTRAHAND) return ultrahandDelete();
    if (known == KNOWN_SPHAIRA) return sphairaDelete();
    return plugin->app ? appDelete(plugin->plugin) : listedDelete(plugin->plugin);
}

bool knownInstall(Known known, const KnownRelease* release, UpdateProgress progress,
                  void (*before_install)(void), char* error, size_t error_size) {
    const KnownPlugin* plugin = &g_plugins[known];
    if (known == KNOWN_ULTRAHAND)
        return ultrahandInstall(release, progress, before_install, error, error_size);
    if (known == KNOWN_SPHAIRA)
        return sphairaInstall(release, progress, before_install, error, error_size);
    return (plugin->app ? appInstall : listedInstall)(plugin->listed, release, progress,
                                                      before_install, error, error_size);
}

/// One * in the pattern stands for any text.
static bool fits(const char* pattern, const char* name) {
    const char* star = strchr(pattern, '*');
    if (!star) return !strcmp(pattern, name);
    const size_t begin = (size_t)(star - pattern), end = strlen(star + 1), length = strlen(name);
    return length >= begin + end && !strncmp(pattern, name, begin) &&
        !strcmp(star + 1, name + length - end);
}

/// Compares versions such as 2.7.0 and 2.10, number by number.
static bool isNewer(const char* latest, const char* installed) {
    for (int i = 0; i < 4; i++) {
        char *latest_end, *installed_end;
        const unsigned long a = strtoul(latest, &latest_end, 10);
        const unsigned long b = strtoul(installed, &installed_end, 10);
        if (a != b) return a > b;
        latest = latest_end + (*latest_end == '.');
        installed = installed_end + (*installed_end == '.');
    }
    return false;
}

static bool readRelease(json_object* object, const char* file, KnownRelease* release) {
    json_object* files = githubFiles(object);
    const char* tag = githubText(object, "tag_name");
    if (tag[0] == 'v' && tag[1] >= '0' && tag[1] <= '9') tag++;
    if (!files || !*tag) return false;
    for (size_t i = 0; i < json_object_array_length(files); i++) {
        json_object* asset = json_object_array_get_idx(files, i);
        if (!fits(file, githubText(asset, "name")) ||
            !githubReadFile(asset, MAX_FILE, &release->file)) continue;
        snprintf(release->version, sizeof(release->version), "%s", tag);
        snprintf(release->published, sizeof(release->published), "%s",
                 githubText(object, "published_at"));
        notesRead(githubText(object, "body"), release->notes, sizeof(release->notes));
        return true;
    }
    return false;
}

bool knownFind(const char* server, const char* repository, const char* file,
               KnownRelease* release, char* error, size_t error_size) {
    static KnownRelease found;
    memset(release, 0, sizeof(*release));
    // Not only the latest one: that can be for Switch 1 alone.
    json_object* root = githubAsk(server, repository, "releases?per_page=20", error, error_size);
    if (!root) return false;
    const size_t count = json_object_is_type(root, json_type_array)
        ? json_object_array_length(root) : 0;
    for (size_t i = 0; i < count; i++) {
        json_object *object = json_object_array_get_idx(root, i), *value = NULL;
        const char* date = githubText(object, "published_at");
        memset(&found, 0, sizeof(found));
        found.prerelease = json_object_object_get_ex(object, "prerelease", &value) &&
            json_object_get_boolean(value);
        const bool better = !release->version[0] || (found.prerelease == release->prerelease
            ? strcmp(date, release->published) > 0 : release->prerelease);
        if (!better || !readRelease(object, file, &found)) continue;
        *release = found;
    }
    json_object_put(root);
    if (!release->version[0])
        snprintf(error, error_size, "No release of %s has files for Switch 2 that can be "
                 "installed.", repository);
    return release->version[0] != '\0';
}

bool knownIsNewer(Known known, const char* version, const char* published, const char* sha256) {
    const KnownPlugin* plugin = &g_plugins[known];
    char installed[KNOWN_VERSION_SIZE];
    if (plugin->listed && !plugin->app) return listedIsNewer(plugin->plugin, published, sha256);
    return !knownInstalled(known, installed) || !installed[0] || isNewer(version, installed);
}

UpdateResult knownCheck(const char* server, Known known, UpdateProgress progress,
                        KnownRelease* release, char* error, size_t error_size) {
    const KnownPlugin* plugin = &g_plugins[known];
    char title[64];
    snprintf(title, sizeof(title), "Looking for %s", plugin->title);
    progress(title, plugin->repository, -1);
    if (!knownFind(server, plugin->repository, plugin->file, release, error, error_size))
        return UpdateResult_Failed;
    return knownIsNewer(known, release->version, release->published, release->file.sha256)
        ? UpdateResult_Available : UpdateResult_Current;
}
