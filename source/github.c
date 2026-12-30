// SPDX-License-Identifier: GPL-2.0-only
#include "github.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include "host.h"
#endif
#include "http.h"

#define MAX_JSON (4u << 20)
#define COPY_SIZE 0x40000

typedef struct {
    char* text;
    size_t size;
} TextBuffer;

static bool appendText(void* context, const void* bytes, size_t size) {
    TextBuffer* buffer = context;
    if (size > MAX_JSON - buffer->size) return false;
    char* text = realloc(buffer->text, buffer->size + size + 1);
    if (!text) return false;
    memcpy(text + buffer->size, bytes, size);
    buffer->text = text;
    buffer->size += size;
    text[buffer->size] = '\0';
    return true;
}

json_object* githubAsk(const char* server, const char* repository, const char* what, char* error,
                       size_t error_size) {
    char url[512];
    snprintf(url, sizeof(url), "%s/repos/%s/%s", server, repository, what);
    TextBuffer answer = {0};
    json_object* root = NULL;
    if (httpGet(url, appendText, &answer, error, error_size)) {
        root = answer.text ? json_tokener_parse(answer.text) : NULL;
        if (!root) snprintf(error, error_size, "The server's answer is damaged.");
    } else if (strstr(error, "error 404")) {
        snprintf(error, error_size,
                 "%s has no releases, or is not on GitHub (error 404).", repository);
    } else if (strstr(error, "error 403") || strstr(error, "error 429")) {
        snprintf(error, error_size,
                 "GitHub allows 60 questions per hour for your network. Try again in an hour.");
    }
    free(answer.text);
    return root;
}

const char* githubText(json_object* object, const char* key) {
    json_object* value = NULL;
    const char* text = json_object_object_get_ex(object, key, &value)
        ? json_object_get_string(value) : NULL;
    return text ? text : "";
}

const char* githubBareTag(const char* tag) {
    return tag + ((*tag == 'v' || *tag == 'V') && tag[1] >= '0' && tag[1] <= '9');
}

json_object* githubFiles(json_object* release) {
    json_object* files = NULL;
    return json_object_object_get_ex(release, "assets", &files) &&
        json_object_is_type(files, json_type_array) ? files : NULL;
}

bool githubReadFile(json_object* asset, uint64_t limit, GithubFile* file) {
    const char* name = githubText(asset, "name");
    const char* digest = githubText(asset, "digest");
    const char* url = githubText(asset, "browser_download_url");
    json_object* size = NULL;
    if (strlen(name) >= sizeof(file->name) || strncmp(digest, "sha256:", 7) ||
        strlen(digest) != 7 + 64 || strlen(url) >= sizeof(file->url) ||
        !json_object_object_get_ex(asset, "size", &size)) return false;
    const int64_t bytes = json_object_get_int64(size);
    if (bytes <= 0 || (uint64_t)bytes > limit) return false;
    strcpy(file->name, name);
    strcpy(file->url, url);
    strcpy(file->sha256, digest + 7);
    file->size = (uint64_t)bytes;
    return true;
}

typedef struct {
    FILE* file;
    const GithubFile* wanted;
    const char* name;
    uint64_t size;
    Sha256Context hash;
    UpdateProgress progress;
    bool write_failed;
} Download;

static bool writeDownload(void* context, const void* bytes, size_t size) {
    Download* download = context;
    if (size > download->wanted->size - download->size) return false;
    if (fwrite(bytes, 1, size, download->file) != size) {
        download->write_failed = true;
        return false;
    }
    sha256ContextUpdate(&download->hash, bytes, size);
    download->size += size;
    char text[96];
    snprintf(text, sizeof(text), "%.48s: %.1f of %.1f MB", download->name,
             (double)download->size / 1e6, (double)download->wanted->size / 1e6);
    download->progress("Downloading", text, (float)download->size / (float)download->wanted->size);
    return true;
}

bool githubDownload(const GithubFile* file, const char* path, const char* name,
                    UpdateProgress progress, char* error, size_t error_size) {
    static Download download;
    memset(&download, 0, sizeof(download));
    download.wanted = file;
    download.name = name;
    download.progress = progress;
    download.file = makeParents(path) ? fopen(path, "wb") : NULL;
    if (!download.file) {
        snprintf(error, error_size, "Could not write to the SD card.");
        return false;
    }
    setvbuf(download.file, NULL, _IOFBF, COPY_SIZE);
    sha256ContextCreate(&download.hash);
    bool ok = httpGet(file->url, writeDownload, &download, error, error_size);
    if (fclose(download.file) && ok) {
        download.write_failed = true;
        ok = false;
    }
    if (download.write_failed)
        snprintf(error, error_size, "The SD card is full or write-protected.");
    if (!ok) return false;

    unsigned char hash[32];
    char hex[SHA256_TEXT_SIZE];
    sha256ContextGetHash(&download.hash, hash);
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", hash[i]);
    if (download.size != file->size || strcmp(hex, file->sha256)) {
        snprintf(error, error_size, "The downloaded file is damaged. Try again.");
        return false;
    }
    return true;
}
