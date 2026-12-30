// SPDX-License-Identifier: GPL-2.0-only
// The list of kaiHEN's forks, and of plugins and apps that this app can install. It is in a
// repository of its own, so that a new entry needs no new version of the app. The format
// is in that repository's README. The SD card keeps a copy for when there is no connection.
#pragma once

#include "plugins.h"
#include "sources.h"

/// The server is this one except in the host test.
#define CATALOG_SERVER "https://raw.githubusercontent.com"
#define CATALOG_FILE CONFIG_FOLDER "/catalog.json"
/// With the zero at its end.
#define CATALOG_SIZE 0x10000
#define MAX_CATALOG_SOURCES 16
/// With the apps.
#define MAX_CATALOG_PLUGINS 32
#define MAX_CATALOG_TIPS 48
#define MAX_CATALOG_AVOID 32
#define MAX_CATALOG_PLACES 8
/// Below the SD card's root.
#define APPS_FOLDER "switch/"

typedef struct {
    char repository[SOURCE_NAME_SIZE];
    char about[SOURCE_ABOUT_SIZE]; ///< Or empty.
} CatalogSource;

/// All texts without a period at the end, except the warning.
typedef struct {
    bool app;                      ///< A homebrew app, and no plugin.
    char plugin[PLUGIN_NAME_SIZE]; ///< Its name for kaiHEN. For an app see apps.h.
    char name[40];
    char author[40];
    char repository[SOURCE_NAME_SIZE];
    /// Of a release: a zip or .nso, or the .nro of an app. One * stands for any text.
    char file[128];
    /// What the zip may also have, below "switch/": files, and folders with a '/' at the end.
    char places[MAX_CATALOG_PLACES][128];
    unsigned place_count;
    char about[96];
    char after[96];    ///< What to do once it runs, or empty.
    char warning[240]; ///< Before it is installed, or empty.
} CatalogPlugin;

/// A line about an app or a plugin for the user, such as where it has a setting.
typedef struct {
    char name[40];   ///< The title of what it is about: also Sphaira or Ultrahand.
    char title[40];
    char text[128];  ///< Without a period at the end.
    char plugin[PLUGIN_NAME_SIZE]; ///< Also say whether this one is installed. Or empty.
} CatalogTip;

/// A version that does not work, which is not offered.
typedef struct {
    char name[40];    ///< As in CatalogTip.
    char version[32]; ///< Without a "v" before it.
    char why[96];     ///< Without a period at the end.
} CatalogAvoid;

typedef struct {
    bool known; ///< Without it, the lists are empty.
    CatalogSource sources[MAX_CATALOG_SOURCES];
    unsigned source_count;
    CatalogPlugin plugins[MAX_CATALOG_PLUGINS]; ///< The apps first.
    unsigned plugin_count;
    CatalogTip tips[MAX_CATALOG_TIPS];
    unsigned tip_count;
    CatalogAvoid avoid[MAX_CATALOG_AVOID];
    unsigned avoid_count;
} Catalog;

/// Only downloads it. text has CATALOG_SIZE.
bool catalogDownload(const char* server, char* text, char* error, size_t error_size);
/// Takes over a downloaded catalog, and saves it. False when it is damaged: then the old one
/// stays.
bool catalogUpdate(const char* text);
/// The catalog, or the copy on the SD card. It stays as it is until catalogUpdate.
const Catalog* catalogLoad(void);
/// Why not to use a version of an app or a plugin, or null. The version is without a "v".
const char* catalogProblem(const char* name, const char* version);

/// Whether a file, below the SD card's root, can belong to a plugin beside its own folder.
/// Never one of this app or of Ultrahand.
bool catalogMayPlace(const char* path);
