// SPDX-License-Identifier: GPL-2.0-only
#include "files.h"

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include "host.h"
#endif
#include "paths.h"

#define COPY_SIZE 0x40000

bool hasFile(const FileList* files, const char* name) {
    for (unsigned i = 0; i < files->count; i++)
        if (!strcasecmp(files->names[i], name)) return true;
    return false;
}

bool addFile(FileList* files, const char* name) {
    if (files->count == MAX_FILES || strlen(name) >= MAX_NAME) return false;
    strcpy(files->names[files->count++], name);
    return true;
}

bool fileExists(const char* path) {
    struct stat info;
    return !stat(path, &info);
}

bool makeParents(const char* path) {
    char folder[MAX_PATH_LENGTH];
    if (strlen(path) >= sizeof(folder)) return false;
    strcpy(folder, path);
    for (char* at = strchr(folder + strlen(SD_ROOT) + 1, '/'); at; at = strchr(at + 1, '/')) {
        *at = '\0';
        if (mkdir(folder, 0777) && errno != EEXIST && !fileExists(folder)) return false;
        *at = '/';
    }
    return true;
}

void removeTree(const char* path) {
    for (;;) {
        // Deleting while reading a folder can skip entries: start again.
        char child[MAX_PATH_LENGTH] = "";
        DIR* folder = opendir(path);
        if (!folder) break;
        struct dirent* entry;
        while ((entry = readdir(folder))) {
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
            snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
            break;
        }
        closedir(folder);
        if (!child[0]) break;
        struct stat info;
        if (stat(child, &info)) return;
        if (S_ISDIR(info.st_mode)) removeTree(child);
        else unlink(child);
        if (fileExists(child)) return;
    }
    rmdir(path);
}

char* readText(const char* path, size_t limit) {
    FILE* file = fopen(path, "rb");
    if (!file) return NULL;
    char* text = calloc(1, limit);
    if (text) text[fread(text, 1, limit - 1, file)] = '\0';
    fclose(file);
    return text;
}

bool replaceText(const char* path, const char* text) {
    char new_path[MAX_PATH_LENGTH];
    const int length = snprintf(new_path, sizeof(new_path), "%s.new", path);
    if (length < 0 || (size_t)length >= sizeof(new_path) || !makeParents(new_path)) return false;
    FILE* file = fopen(new_path, "wb");
    if (!file) return false;
    const size_t size = strlen(text);
    const bool written = fwrite(text, 1, size, file) == size;
    if (fclose(file) || !written) return false;
    // The console does not rename onto a file that exists.
    unlink(path);
    return !rename(new_path, path);
}

bool copyFile(const char* from, const char* to) {
    FILE* source = fopen(from, "rb");
    FILE* target = source && makeParents(to) ? fopen(to, "wb") : NULL;
    char* buffer = target ? malloc(COPY_SIZE) : NULL;
    bool ok = buffer;
    size_t size;
    while (ok && (size = fread(buffer, 1, COPY_SIZE, source)))
        ok = fwrite(buffer, 1, size, target) == size;
    if (source) {
        ok = ok && !ferror(source);
        fclose(source);
    }
    if (target && fclose(target)) ok = false;
    free(buffer);
    return ok;
}

bool hashFile(const char* path, char hex[SHA256_TEXT_SIZE]) {
    hex[0] = '\0';
    FILE* file = fopen(path, "rb");
    unsigned char* buffer = file ? malloc(COPY_SIZE) : NULL;
    if (buffer) {
        Sha256Context context;
        sha256ContextCreate(&context);
        size_t size;
        while ((size = fread(buffer, 1, COPY_SIZE, file))) sha256ContextUpdate(&context, buffer, size);
        unsigned char hash[32];
        sha256ContextGetHash(&context, hash);
        for (int i = 0; !ferror(file) && i < 32; i++) sprintf(hex + 2 * i, "%02x", hash[i]);
    }
    free(buffer);
    if (file) fclose(file);
    return hex[0];
}

/// Reads a text at a place in the description (NACP) of a homebrew app.
static bool readAppText(const char* path, uint64_t place, char* text, size_t length) {
    enum { Limit = 32 << 20 };
    unsigned char header[0x20], assets[0x28];
    uint32_t size = 0;
    uint64_t description = 0;
    text[0] = '\0';
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !memcmp(header + 0x10, "NRO0", 4);
    if (ok) memcpy(&size, header + 0x18, sizeof(size));
    // Behind the program: where the icon and the description (NACP) are.
    ok = ok && size < Limit && !fseek(file, (long)size, SEEK_SET) &&
        fread(assets, 1, sizeof(assets), file) == sizeof(assets) && !memcmp(assets, "ASET", 4);
    if (ok) memcpy(&description, assets + 0x18, sizeof(description));
    ok = ok && description < Limit &&
        !fseek(file, (long)(size + description + place), SEEK_SET) &&
        fread(text, 1, length, file) == length && !text[length - 1] && text[0];
    fclose(file);
    if (!ok) text[0] = '\0';
    return ok;
}

bool readAppVersion(const char* path, char version[APP_VERSION_SIZE]) {
    return readAppText(path, 0x3060, version, APP_VERSION_SIZE);
}

bool readAppName(const char* path, char name[APP_NAME_SIZE]) {
    return readAppText(path, 0, name, APP_NAME_SIZE);
}

bool isSwitch2App(const char* path) {
    // After the header of the program's MOD0 there are records. That of libounce is "OUN0"
    // and the console.
    enum { Header = 0x1c, Record = 12, Records = 8, Limit = 32 << 20 };
    unsigned char start[0x20], module[Header + Records * Record] = {0};
    uint32_t place = 0, console = 0;
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fread(start, 1, sizeof(start), file) == sizeof(start) &&
        !memcmp(start + 0x10, "NRO0", 4);
    if (ok) memcpy(&place, start + 4, sizeof(place));
    ok = ok && place < Limit && !fseek(file, (long)place, SEEK_SET) &&
        fread(module, 1, sizeof(module), file) >= Header && !memcmp(module, "MOD0", 4);
    fclose(file);
    for (int i = 0; ok && !console && i < Records; i++) {
        const unsigned char* record = module + Header + i * Record;
        if (!memcmp(record, "OUN0", 4)) memcpy(&console, record + 4, sizeof(console));
    }
    return console == 2;
}

bool safeName(const char* name) {
    if (!*name || *name == '/' || strpbrk(name, "\\:*?\"<>|")) return false;
    for (const char* part = name; part; part = strchr(part, '/')) {
        if (*part == '/') part++;
        const size_t length = strcspn(part, "/");
        if (!length || !strncmp(part, "..", length < 2 ? 2 : length) ||
            (length == 1 && *part == '.')) return false;
    }
    return true;
}
