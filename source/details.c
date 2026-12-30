// SPDX-License-Identifier: GPL-2.0-only
#include "details.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "paths.h"
#include "plugins.h"
#include "sphaira.h"
#include "ultrahand.h"

static bool isPluginThere(const char* name) {
    unsigned count = 0;
    const Plugin* plugins = pluginsLoad(&count);
    for (unsigned i = 0; i < count; i++)
        if (!strcasecmp(plugins[i].name, name)) return plugins[i].complete;
    return false;
}

static void describePlace(Known known, bool only_menu, UiRow* row) {
    const KnownPlugin* plugin = knownPlugin(known);
    char path[MAX_PATH_LENGTH];
    const bool installed = knownInstalled(known, row->note);
    if (only_menu) {
        snprintf(row->title, sizeof(row->title), "Its app is missing");
        snprintf(row->text, sizeof(row->text), "Only its copy that is your homebrew menu is "
                 "there, /" HBMENU_FILE ". Install puts the app back");
        return;
    }
    snprintf(row->title, sizeof(row->title), installed ? "Installed at" : "Not installed");
    if (plugin->app) knownProgram(known, path, sizeof(path));
    else snprintf(path, sizeof(path), SD_ROOT PLUGINS_FOLDER "/%s", plugin->plugin);
    snprintf(row->text, sizeof(row->text), "%s%.200s%s", installed ? "" : "It goes to ",
             path + strlen(SD_ROOT), known == KNOWN_ULTRAHAND ? " and /" ULTRAHAND_MENU : "");
}

unsigned detailsFill(Known known, UiRow* rows, Detail* details, unsigned max) {
    const KnownPlugin* plugin = knownPlugin(known);
    const Catalog* catalog = catalogLoad();
    char version[KNOWN_VERSION_SIZE];
    const bool menu = known == KNOWN_SPHAIRA && sphairaIsMenu();
    const bool installed = knownInstalled(known, version);
    unsigned count = 0;
    memset(rows, 0, max * sizeof(*rows));
    for (unsigned i = 0; i < max; i++) {
        rows[i].still = true;
        details[i] = Detail_None;
    }
    snprintf(rows[count].title, sizeof(rows->title), "About");
    snprintf(rows[count++].text, sizeof(rows->text), "%s, by %s", plugin->about, plugin->author);
    describePlace(known, menu && !installed, &rows[count++]);
    if (known == KNOWN_SPHAIRA && (menu || installed)) {
        UiRow* row = &rows[count];
        snprintf(row->title, sizeof(row->title), "Homebrew menu");
        snprintf(row->text, sizeof(row->text), menu
                 ? "Sphaira opens in place of hbmenu. Press here to put hbmenu back"
                 : "hbmenu opens. Press here to open Sphaira in its place");
        snprintf(row->note, sizeof(row->note), menu ? "On" : "Off");
        row->on = menu;
        row->still = false;
        details[count++] = Detail_Menu;
    }
    for (unsigned i = 0; i < catalog->tip_count && count + 1 < max; i++) {
        const CatalogTip* tip = &catalog->tips[i];
        if (strcasecmp(tip->name, plugin->title)) continue;
        snprintf(rows[count].title, sizeof(rows->title), "%s", tip->title);
        snprintf(rows[count].text, sizeof(rows->text), "%s", tip->text);
        if (tip->plugin[0])
            snprintf(rows[count].note, sizeof(rows->note),
                     isPluginThere(tip->plugin) ? "Installed" : "Not installed");
        count++;
    }
    snprintf(rows[count].title, sizeof(rows->title), "Release notes");
    snprintf(rows[count].text, sizeof(rows->text), "Of the latest release, and a QR code for its "
             "page on GitHub");
    snprintf(rows[count].note, sizeof(rows->note), "Open");
    rows[count].still = false;
    details[count++] = Detail_Notes;
    return count;
}
