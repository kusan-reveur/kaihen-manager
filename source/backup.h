// SPDX-License-Identifier: GPL-2.0-only
// Copies of the installed kaiHEN. Each is a folder in BACKUPS_FOLDER with a
// kaihen folder as on the SD card: when kaiHEN no longer starts, and this app
// with it, what is in that folder can be copied back with a computer.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "files.h"
#include "paths.h"
#include "sources.h"

#define BACKUPS_FOLDER CONFIG_FOLDER "/backups"
/// Older ones are deleted after an installation.
#define BACKUPS_KEPT 5
#define BACKUP_FOLDER_SIZE 96

typedef struct {
    char folder[BACKUP_FOLDER_SIZE]; ///< In BACKUPS_FOLDER: 0003-kaiHEN-20261219.1.
    unsigned long number;            ///< The clock can be wrong, so this gives the order.
    char version[64];
    char made[24]; ///< 2026-12-29 16:32
    double megabytes;
    bool installed; ///< The installed kaiHEN is this one.
    bool known;     ///< Whether the record is known: this app installed it.
    SourceRecord record;
} Backup;

/// Lists the files that kaiHEN has on the SD card: its programs and libraries,
/// not the settings, plugins and mods. The menu is not in the list.
bool backupListInstalled(FileList* files);

/// The complete backups, the newest first. They stay until the next call.
/// version is the installed one.
const Backup* backupsLoad(const char* version, unsigned* count);

/// Copies the installed kaiHEN, the menu, and those of the other files that are on
/// the SD card, and reads the copies again to check them. folder gets the backup's name,
/// with *existed when there was one with the same files already. Without a kaiHEN
/// it does nothing and folder is empty. False when it could not: nothing is left.
bool backupMake(const char* version, const FileList* other, UpdateProgress progress,
                char folder[BACKUP_FOLDER_SIZE], bool* existed);

/// Copies a backup's files into a folder, and lists them. False when one is
/// missing or damaged.
bool backupUnpack(const Backup* backup, const char* target, FileList* files,
                  UpdateProgress progress);

/// Deletes one. False when some of it is still there: it is then either a whole
/// backup as before, or no longer in the list.
bool backupDelete(const char* folder);

/// Deletes the oldest ones, but never the two given ones. Each can be empty.
void backupsPrune(const char* keep, const char* also_keep);
