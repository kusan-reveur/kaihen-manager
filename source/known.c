// SPDX-License-Identifier: GPL-2.0-only
#include "known.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hometiles.h"
#include "ultrahand.h"

#define MAX_FILE (64ull << 20)

const KnownPlugin KnownPlugins[Known_Count] = {
    [Known_Ultrahand] = {
        .title = "Ultrahand", .repository = "ppkantorski/Ultrahand-Overlay",
        .plugin = ULTRAHAND_PLUGIN,
        .about = "A popular menu that opens over any game",
        .hint = "To open it: " ULTRAHAND_OPEN,
        .offer = "A menu that opens over any game, by ppkantorski.",
        .stays = "Your settings and packages stay.",
        .use = "To open it: " ULTRAHAND_OPEN " for half a second.",
        .remove = "Its menu and its plugin " ULTRAHAND_PLUGIN ". Your settings, packages and other "
                  "overlays stay.",
        // "Ounce" is Switch 2. The others are for Switch 1.
        .files = {"sdout-ounce.zip"}},
    [Known_HomeTiles] = {
        .title = "Home Tiles", .repository = "ItsNerisma/sw2-home-tiles",
        .plugin = HOME_TILES_PLUGIN,
        .about = "Puts your homebrew on the HOME Menu",
        .hint = "Hide tiles in its own app, in hbmenu",
        .offer = "Puts all homebrew in /switch on the HOME Menu, by ItsNerisma. It is experimental, "
                 "and changes the console's title database.",
        .stays = "Your tiles and hidden ones stay.",
        .use = "The tiles come to the HOME Menu within seconds. If none come, restart the console. "
               "To hide some, open its app Home Tiles in hbmenu.",
        .remove = "Its plugin and its app. The tiles go when it stops, except that of an open app. "
                  "Some of their data can stay on the console.",
        .files = {"sw2-home-tiles.nso", "sw2-tile-manager.nro"}}};

bool knownInstalled(Known known, char version[APP_VERSION_SIZE]) {
    return known == Known_Ultrahand ? ultrahandInstalled(version) : homeTilesInstalled(version);
}

bool knownDelete(Known known) {
    return known == Known_Ultrahand ? ultrahandDelete() : homeTilesDelete();
}

bool knownInstall(Known known, const KnownRelease* release, UpdateProgress progress,
                  void (*before_install)(void), char* error, size_t error_size) {
    return (known == Known_Ultrahand ? ultrahandInstall : homeTilesInstall)(
        release, progress, before_install, error, error_size);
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

static bool readRelease(json_object* object, Known known, KnownRelease* release) {
    json_object* files = githubFiles(object);
    const char* tag = githubText(object, "tag_name");
    if (*tag == 'v') tag++;
    if (!files || !*tag || strlen(tag) >= sizeof(release->version)) return false;
    for (size_t i = 0; i < json_object_array_length(files); i++) {
        json_object* asset = json_object_array_get_idx(files, i);
        for (int j = 0; j < 2; j++) {
            const char* name = KnownPlugins[known].files[j];
            if (name && !strcmp(githubText(asset, "name"), name) &&
                !githubReadFile(asset, MAX_FILE, &release->files[j]))
                return false;
        }
    }
    if (!release->files[0].name[0]) return false;
    strcpy(release->version, tag);
    notesRead(githubText(object, "body"), release->notes, sizeof(release->notes));
    return true;
}

UpdateResult knownCheck(const char* server, Known known, UpdateProgress progress,
                        KnownRelease* release, char* error, size_t error_size) {
    static KnownRelease found;
    const char* repository = KnownPlugins[known].repository;
    char installed[APP_VERSION_SIZE], published[32] = "", title[64];
    memset(release, 0, sizeof(*release));
    snprintf(title, sizeof(title), "Looking for %s", KnownPlugins[known].title);
    progress(title, repository, -1);
    // Not only the latest one: that can be for Switch 1 alone.
    json_object* root = githubAsk(server, repository, "releases?per_page=20", error, error_size);
    if (!root) return UpdateResult_Failed;
    const size_t count = json_object_is_type(root, json_type_array)
        ? json_object_array_length(root) : 0;
    for (size_t i = 0; i < count; i++) {
        json_object *object = json_object_array_get_idx(root, i), *value = NULL;
        const char* date = githubText(object, "published_at");
        memset(&found, 0, sizeof(found));
        found.prerelease = json_object_object_get_ex(object, "prerelease", &value) &&
            json_object_get_boolean(value);
        const bool better = !release->version[0] || (found.prerelease == release->prerelease
            ? strcmp(date, published) > 0 : release->prerelease);
        if (!better || !readRelease(object, known, &found)) continue;
        *release = found;
        snprintf(published, sizeof(published), "%s", date);
    }
    json_object_put(root);
    if (!release->version[0]) {
        snprintf(error, error_size, "No release of %s has files for Switch 2 that can be "
                 "installed.", repository);
        return UpdateResult_Failed;
    }
    if (known == Known_HomeTiles) homeTilesRecognize(release);
    return !knownInstalled(known, installed) || !installed[0] ||
        isNewer(release->version, installed) ? UpdateResult_Available : UpdateResult_Current;
}
