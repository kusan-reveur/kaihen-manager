// SPDX-License-Identifier: GPL-2.0-only
#include "install.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <minizip/unzip.h>

#define OLD_FOLDER WORK_FOLDER "/old"
#define COPY_SIZE 0x40000

static bool unpackFile(unzFile zip, const char* path, char* buffer) {
    if (!makeParents(path) || unzOpenCurrentFile(zip) != UNZ_OK) return false;
    FILE* file = fopen(path, "wb");
    int size = file ? 1 : -1;
    while (size > 0) {
        size = unzReadCurrentFile(zip, buffer, COPY_SIZE);
        if (size > 0 && fwrite(buffer, 1, (size_t)size, file) != (size_t)size) size = -1;
    }
    if (file && fclose(file)) size = -1;
    // Also checks the file's CRC.
    return unzCloseCurrentFile(zip) == UNZ_OK && !size;
}

bool installUnpack(const char* zip_path, InstallPlace place, void* context, FileList* files,
                   UpdateProgress progress) {
    unzFile zip = unzOpen64(zip_path);
    char* buffer = malloc(COPY_SIZE);
    unz_global_info64 global;
    bool ok = zip && buffer && unzGetGlobalInfo64(zip, &global) == UNZ_OK;
    for (uint64_t i = 0; ok && i < global.number_entry; i++) {
        char name[MAX_ENTRY_NAME] = "";
        unz_file_info64 info;
        ok = (i ? unzGoToNextFile(zip) : unzGoToFirstFile(zip)) == UNZ_OK &&
            unzGetCurrentFileInfo64(zip, &info, name, sizeof(name) - 1, NULL, 0, NULL, 0) == UNZ_OK;
        if (!ok) break;
        const char* relative = place(context, name, files);
        if (!relative || (*name && name[strlen(name) - 1] == '/')) continue;
        ok = info.size_filename < sizeof(name) - 1 && strlen(relative) < MAX_NAME &&
            files->count < MAX_FILES && safeName(relative);
        if (!ok) break;
        char path[MAX_PATH_LENGTH];
        snprintf(path, sizeof(path), "%s/%s", NEW_FOLDER, relative);
        progress("Unpacking", relative, (float)i / (float)global.number_entry);
        ok = unpackFile(zip, path, buffer);
        if (ok) strcpy(files->names[files->count++], relative);
    }
    free(buffer);
    if (zip) unzClose(zip);
    return ok;
}

void installLast(FileList* files, unsigned count, const char* name) {
    for (unsigned i = 0; i + 1 < count; i++) {
        if (strcmp(files->names[i], name)) continue;
        strcpy(files->names[i], files->names[count - 1]);
        strcpy(files->names[count - 1], name);
    }
}

static void filePaths(const FileList* files, unsigned index, char* source, char* target,
                      char* backup) {
    snprintf(source, MAX_PATH_LENGTH, "%s/%s", NEW_FOLDER, files->names[index]);
    snprintf(target, MAX_PATH_LENGTH, "%s/%s", SD_ROOT, files->names[index]);
    snprintf(backup, MAX_PATH_LENGTH, "%s/%u", OLD_FOLDER, index);
}

bool installFiles(const FileList* files, unsigned new_count, UpdateProgress progress) {
    char source[MAX_PATH_LENGTH], target[MAX_PATH_LENGTH], backup[MAX_PATH_LENGTH];
    if (!makeParents(OLD_FOLDER "/0")) return false;
    unsigned done = 0;
    bool ok = true;
    for (; ok && done < files->count; done++) {
        filePaths(files, done, source, target, backup);
        progress("Installing", files->names[done], (float)done / (float)files->count);
        ok = makeParents(target) && (!fileExists(target) || !rename(target, backup)) &&
            (done >= new_count || !rename(source, target));
    }
    while (!ok && done) {
        filePaths(files, --done, source, target, backup);
        if (fileExists(backup)) {
            unlink(target);
            rename(backup, target);
        } else if (done < new_count && !fileExists(source)) {
            // It was new, and is in place.
            unlink(target);
        }
    }
    return ok;
}
