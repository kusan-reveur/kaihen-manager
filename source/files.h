// SPDX-License-Identifier: GPL-2.0-only
// Files on the SD card. Paths begin with SD_ROOT.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define MAX_FILES 512
#define MAX_NAME 256
#define MAX_PATH_LENGTH 600
#define SHA256_TEXT_SIZE 65

/// Shows what is being done. fraction is negative when it is not known.
typedef void (*UpdateProgress)(const char* title, const char* text, float fraction);

typedef struct {
    char names[MAX_FILES][MAX_NAME]; ///< Below the SD card's root.
    unsigned count;
} FileList;

/// As on the SD card, upper and lower case are the same.
bool hasFile(const FileList* files, const char* name);
/// False when the list is full, or the name is too long.
bool addFile(FileList* files, const char* name);

bool fileExists(const char* path);
/// Makes the folders that a file needs.
bool makeParents(const char* path);
/// Deletes a folder with everything in it. Only ever called with this app's own
/// folders, and with a plugin that the user wants to delete.
void removeTree(const char* path);
/// The first bytes of a file, up to the limit, or null. The caller frees them.
char* readText(const char* path, size_t limit);
/// Replaces a file, so that a power cut leaves the old or the new one, maybe
/// under the name PATH.new.
bool replaceText(const char* path, const char* text);
/// Also makes the folders for the copy.
bool copyFile(const char* from, const char* to);
/// Writes the file's SHA-256 as text. False, with an empty text, after a failure.
bool hashFile(const char* path, char hex[SHA256_TEXT_SIZE]);

#define APP_VERSION_SIZE 16
/// Reads the version in the description of a homebrew app (NRO). False, with an empty
/// version, when the file is none.
bool readAppVersion(const char* path, char version[APP_VERSION_SIZE]);
#define APP_NAME_SIZE 0x200
/// The same for its name.
bool readAppName(const char* path, char name[APP_NAME_SIZE]);
/// Whether an app was built for Switch 2. Those for Switch 1 have the same format.
bool isSwitch2App(const char* path);

/// A relative path that stays below the folder it is put in.
bool safeName(const char* name);
