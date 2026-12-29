// SPDX-License-Identifier: GPL-2.0-only
// kaiHEN's plugins on the SD card: which there are, whether kaiHEN starts them by
// itself, and deleting them. Starting and stopping one is in main.c: only the
// running HEN can do that.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define PLUGINS_FOLDER "/kaihen/plugins"
/// As HEN_PLUGIN_NAME_SIZE. kaiHEN starts no plugin with a longer name.
#define PLUGIN_NAME_SIZE 64
#define PLUGIN_VERSION_SIZE 32

typedef struct {
    char name[PLUGIN_NAME_SIZE]; ///< Its folder's, or its file's without ".nso".
    char version[PLUGIN_VERSION_SIZE]; ///< As its .nso says, or empty: many do not.
    double megabytes;  ///< With everything in its folder.
    bool complete;     ///< It has its .nso.
    bool automatic;    ///< The installed kaiHEN starts it by itself.
    bool for_games;    ///< No program of its own: kaiHEN adds it to games.
    bool startable;    ///< The installed kaiHEN finds it when it is told to start it.
    bool was_started;  ///< When kaiHEN started its plugins last.
    char problem[128]; ///< Why it was not started then, or empty.
} Plugin;

/// The plugins by name. They stay until the next call.
const Plugin* pluginsLoad(unsigned* count);

/// Chooses whether kaiHEN starts a plugin by itself. False, with nothing changed
/// and an error for the user, when it could not.
bool pluginSetAutomatic(const char* name, bool automatic, char* error, size_t error_size);

/// Whether its .nso is there.
bool pluginExists(const char* name);

/// Where a new .nso of the plugin belongs, below the SD card's root: in place of the old
/// one, so that it still starts by itself or not, or else where the installed kaiHEN
/// starts it.
void pluginPlace(const char* name, char* path, size_t size);

/// Deletes a plugin and everything in its folder. False when some of it is still
/// there.
bool pluginDelete(const char* name);
