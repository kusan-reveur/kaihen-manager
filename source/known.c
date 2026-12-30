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
     .line = "Open: " ULTRAHAND_OPEN, .use = "Open: " ULTRAHAND_OPEN, .warning = "",
     .stays = "Your settings and packages stay.",
     .remove = "Its menu and its plugin " ULTRAHAND_PLUGIN ". Your settings, packages and other "
               "overlays stay."},
    [KNOWN_SPHAIRA] = {.title = "Sphaira", .repository = "NaGaa95/sphaira",
     .plugin = "switch/sphaira", .app = true, .author = "ITotalJustice and NaGaa95",
     .file = "sphaira.zip", .about = "A homebrew menu with a file manager", .use = "",
     .warning = "",
     .stays = "Your settings stay."}};

static void describeSphaira(void) {
    char version[KNOWN_VERSION_SIZE];
    KnownPlugin* plugin = &g_plugins[KNOWN_SPHAIRA];
    const bool installed = sphairaInstalled(version), menu = sphairaIsMenu();
    plugin->line = menu ? "Your homebrew menu" : plugin->about;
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
            .line = plugin->about, .use = plugin->after, .warning = plugin->warning,
            .stays = "It replaces only the plugin's own files.", .remove = LISTED_REMOVE,
            .listed = plugin};
        if (!plugin->app) continue;
        KnownPlugin* app = &g_plugins[KNOWN_LISTED + i];
        app->app = true;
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

const char* knownProblem(Known known, const char* version) {
    return catalogProblem(g_plugins[known].title, version);
}

const char* knownInstalledProblem(Known known) {
    char installed[KNOWN_VERSION_SIZE];
    return knownInstalled(known, installed) && installed[0] ? knownProblem(known, installed) : NULL;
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
    const char* tag = githubBareTag(githubText(object, "tag_name"));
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

/// What the last question found, the newest first. Only one thread asks at a time.
#define MAX_RELEASES 20
static KnownRelease g_releases[MAX_RELEASES];
static unsigned g_release_count;

/// Marks the one to offer. There is none when all have a known problem.
static void chooseLatest(const char* title) {
    unsigned latest = g_release_count, skipped = g_release_count;
    for (unsigned i = 0; i < g_release_count; i++) {
        const KnownRelease* release = &g_releases[i];
        const bool avoid = catalogProblem(title, release->version);
        if (avoid && !release->prerelease && skipped == g_release_count) skipped = i;
        if (avoid || (release->prerelease && latest < g_release_count)) continue;
        latest = i;
        if (!release->prerelease) break;
    }
    if (latest == g_release_count) return;
    g_releases[latest].latest = true;
    if (skipped < latest)
        strcpy(g_releases[latest].skipped, g_releases[skipped].version);
}

static bool askReleases(const char* server, const char* title, const char* repository,
                        const char* file, char* error, size_t error_size) {
    static KnownRelease found;
    g_release_count = 0;
    // Not only the latest one: that can be for Switch 1 alone.
    json_object* root = githubAsk(server, repository, "releases?per_page=20", error, error_size);
    if (!root) return false;
    const size_t count = json_object_is_type(root, json_type_array)
        ? json_object_array_length(root) : 0;
    for (size_t i = 0; i < count && g_release_count < MAX_RELEASES; i++) {
        json_object *object = json_object_array_get_idx(root, i), *value = NULL;
        memset(&found, 0, sizeof(found));
        if (!readRelease(object, file, &found)) continue;
        found.prerelease = json_object_object_get_ex(object, "prerelease", &value) &&
            json_object_get_boolean(value);
        unsigned place = g_release_count++;
        for (; place && strcmp(found.published, g_releases[place - 1].published) > 0; place--)
            g_releases[place] = g_releases[place - 1];
        g_releases[place] = found;
    }
    json_object_put(root);
    chooseLatest(title);
    if (!g_release_count) snprintf(error, error_size, "No release of %s has files for Switch 2 that "
                                   "can be installed.", repository);
    return g_release_count;
}

bool knownFind(const char* server, const char* title, const char* repository, const char* file,
               KnownRelease* release, char* error, size_t error_size) {
    memset(release, 0, sizeof(*release));
    if (!askReleases(server, title, repository, file, error, error_size)) return false;
    for (unsigned i = 0; i < g_release_count; i++)
        if (g_releases[i].latest) *release = g_releases[i];
    if (!release->latest) snprintf(error, error_size, "All releases of %s have a known problem. Info "
                                   "lists them under Choose a version.", title);
    return release->latest;
}

const KnownRelease* knownReleases(const char* server, Known known, UpdateProgress progress,
                                  unsigned* count, char* error, size_t error_size) {
    const KnownPlugin* plugin = &g_plugins[known];
    progress("Looking for releases", plugin->repository, -1);
    *count = 0;
    if (!askReleases(server, plugin->title, plugin->repository, plugin->file, error, error_size))
        return NULL;
    // The same file was only for Switch 1 before that.
    while (known == KNOWN_SPHAIRA && g_release_count > 1 &&
           isNewer("1.1.0", g_releases[g_release_count - 1].version)) g_release_count--;
    *count = g_release_count;
    return g_releases;
}

bool knownIsInstalled(Known known, const KnownRelease* release) {
    char installed[KNOWN_VERSION_SIZE];
    if (!knownInstalled(known, installed) || !installed[0]) return false;
    // An app can write its version in another way than the release, such as "1.7.8 beta".
    return !strcmp(installed, release->version) || (g_plugins[known].app &&
        !isNewer(installed, release->version) && !isNewer(release->version, installed));
}

bool knownIsNewer(Known known, const char* version, const char* published, const char* sha256) {
    const KnownPlugin* plugin = &g_plugins[known];
    char installed[KNOWN_VERSION_SIZE];
    if (plugin->listed && !plugin->app) return listedIsNewer(plugin->plugin, published, sha256);
    return !knownInstalled(known, installed) || !installed[0] || isNewer(version, installed);
}

bool knownIsBetter(Known known, const char* version, const char* published, const char* sha256) {
    char installed[KNOWN_VERSION_SIZE];
    return knownIsNewer(known, version, published, sha256) ||
        (knownInstalledProblem(known) && knownInstalled(known, installed) &&
         strcmp(installed, version));
}

UpdateResult knownCheck(const char* server, Known known, UpdateProgress progress,
                        KnownRelease* release, char* error, size_t error_size) {
    const KnownPlugin* plugin = &g_plugins[known];
    char title[64];
    snprintf(title, sizeof(title), "Looking for %s", plugin->title);
    progress(title, plugin->repository, -1);
    if (!knownFind(server, plugin->title, plugin->repository, plugin->file, release, error,
                   error_size)) return UpdateResult_Failed;
    return knownIsBetter(known, release->version, release->published, release->file.sha256)
        ? UpdateResult_Available : UpdateResult_Current;
}
