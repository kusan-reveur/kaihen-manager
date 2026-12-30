// SPDX-License-Identifier: GPL-2.0-only
// Releases on GitHub: what its API says, and downloads.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <json-c/json.h>
#include "files.h"

#define GITHUB_SERVER "https://api.github.com"

/// A file of a release.
typedef struct {
    char name[128];
    char url[2048];
    char sha256[SHA256_TEXT_SIZE];
    uint64_t size;
} GithubFile;

/// Gets what the server, which is GITHUB_SERVER except in the host test, says
/// about the repository. The caller frees it. Null after a failure: error says why.
json_object* githubAsk(const char* server, const char* repository, const char* what, char* error,
                       size_t error_size);
/// A text of the object, or "".
const char* githubText(json_object* object, const char* key);
/// A tag without the "v" that some put before it: v1.1.0 is 1.1.0.
const char* githubBareTag(const char* tag);
/// The object's array of files, or null.
json_object* githubFiles(json_object* release);
/// False when the file has no SHA-256, or is larger than limit.
bool githubReadFile(json_object* asset, uint64_t limit, GithubFile* file);
/// Downloads the file to path, and checks its size and SHA-256. A failure can
/// leave a part of it.
bool githubDownload(const GithubFile* file, const char* path, const char* name,
                    UpdateProgress progress, char* error, size_t error_size);
