// SPDX-License-Identifier: GPL-2.0-only
// Installs files from a zip: unpacks them into this app's own folder, and then
// moves them into place.
#pragma once

#include <stdbool.h>
#include "files.h"
#include "paths.h"

#define WORK_FOLDER SD_ROOT "/kaihen/kaihen-manager"
#define ZIP_FILE WORK_FOLDER "/update.zip"
#define NEW_FOLDER WORK_FOLDER "/new"
/// A folder inside a zip, and a file in it.
#define MAX_ENTRY_NAME (2 * MAX_NAME)

/// Where a file or folder of the zip belongs, below the SD card's root. Folders end
/// with '/', and what is returned for them does not matter. Null leaves a file out,
/// and an unsafe path, such as "", stops it all. files has those so far.
typedef const char* (*InstallPlace)(void* context, const char* name, const FileList* files);

/// Unpacks a zip's files into NEW_FOLDER, and adds them to the list.
bool installUnpack(const char* zip_path, InstallPlace place, void* context, FileList* files,
                   UpdateProgress progress);
/// Makes a file the last one of the first count: with a version's file there, an
/// update is offered again after a power cut.
void installLast(FileList* files, unsigned count, const char* name);
/// Moves the unpacked files into place. The files after the first new_count only
/// go away. A failure puts the old ones back.
bool installFiles(const FileList* files, unsigned new_count, UpdateProgress progress);
