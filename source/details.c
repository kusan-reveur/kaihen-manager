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

/// The next of the facts, or null when no more fit on the screen.
static UiFact* addFact(Details* details, const char* title) {
    if (details->fact_count == details->most_facts) return NULL;
    UiFact* fact = &details->facts[details->fact_count++];
    snprintf(fact->title, sizeof(fact->title), "%s", title);
    return fact;
}

static void describePlace(Known known, bool installed, bool only_menu, Details* details) {
    const KnownPlugin* plugin = knownPlugin(known);
    char path[MAX_PATH_LENGTH];
    UiFact* fact = addFact(details, only_menu ? "Its app is missing" :
                           installed ? "Installed at" : "Not installed");
    if (only_menu) {
        snprintf(fact->text, sizeof(fact->text), "Only the menu is left, /" HBMENU_FILE
                 ". Install puts the app back");
        return;
    }
    if (plugin->app) knownProgram(known, path, sizeof(path));
    else snprintf(path, sizeof(path), SD_ROOT PLUGINS_FOLDER "/%s", plugin->plugin);
    snprintf(fact->text, sizeof(fact->text), "%s%.200s%s", installed ? "" : "It goes to ",
             path + strlen(SD_ROOT), known == KNOWN_ULTRAHAND ? " and /" ULTRAHAND_MENU : "");
}

void detailsFill(Known known, Details* details) {
    const KnownPlugin* plugin = knownPlugin(known);
    const Catalog* catalog = catalogLoad();
    char version[KNOWN_VERSION_SIZE];
    const bool menu = known == KNOWN_SPHAIRA && sphairaIsMenu();
    const bool installed = knownInstalled(known, version);
    memset(details, 0, sizeof(*details));
    details->most_facts = known == KNOWN_SPHAIRA ? UI_FACTS - 1 : UI_FACTS; // It has a row more.

    UiFact* fact = addFact(details, "About");
    snprintf(fact->text, sizeof(fact->text), "%s, by %s", plugin->about, plugin->author);
    if (installed && version[0]) {
        fact = addFact(details, "Version");
        snprintf(fact->text, sizeof(fact->text), "%s", version);
    }
    const char* problem = knownInstalledProblem(known);
    if (problem) {
        fact = addFact(details, "Known problem");
        snprintf(fact->text, sizeof(fact->text), "%s. Choose another version", problem);
        fact->warns = true;
    }
    describePlace(known, installed, menu && !installed, details);
    for (unsigned i = 0; i < catalog->tip_count; i++) {
        const CatalogTip* tip = &catalog->tips[i];
        if (strcasecmp(tip->name, plugin->title)) continue;
        if (!(fact = addFact(details, tip->title))) break;
        snprintf(fact->text, sizeof(fact->text), "%s%s", !tip->plugin[0] ? "" :
                 isPluginThere(tip->plugin) ? "Installed. " : "Not installed. ", tip->text);
    }

    // First, as it is the selected one: a press too much changes nothing then.
    UiRow* row = &details->rows[details->row_count];
    snprintf(row->title, sizeof(row->title), "Release notes");
    snprintf(row->text, sizeof(row->text), "And a QR code for its GitHub page");
    snprintf(row->note, sizeof(row->note), "Open");
    details->what[details->row_count++] = Detail_Notes;
    row = &details->rows[details->row_count];
    snprintf(row->title, sizeof(row->title), "Choose a version");
    snprintf(row->text, sizeof(row->text), "Also an older one");
    snprintf(row->note, sizeof(row->note), "Open");
    details->what[details->row_count++] = Detail_Versions;
    if (known != KNOWN_SPHAIRA || (!menu && !installed)) return;
    row = &details->rows[details->row_count];
    snprintf(row->title, sizeof(row->title), "Homebrew menu");
    snprintf(row->text, sizeof(row->text), "Open Sphaira in place of hbmenu");
    row->toggles = true;
    row->on = menu;
    details->what[details->row_count++] = Detail_Menu;
}
