// SPDX-License-Identifier: GPL-2.0-only
#include "latest.h"

#include <stdio.h>
#include <string.h>

/// With copies of all texts, as the catalog can change.
typedef struct {
    char plugin[PLUGIN_NAME_SIZE];
    char repository[SOURCE_NAME_SIZE];
    char file[128];
    bool found;
    char version[KNOWN_VERSION_SIZE];
    char published[32];
    char sha256[SHA256_TEXT_SIZE];
} Answer;

static Answer g_answers[MAX_KNOWN];
static unsigned g_answer_count;
/// What latestAsk works on.
static Answer g_asked[MAX_KNOWN];
static unsigned g_asked_count;

static Answer* findAnswer(const char* plugin) {
    for (unsigned i = 0; i < g_answer_count; i++)
        if (!strcmp(g_answers[i].plugin, plugin)) return &g_answers[i];
    return NULL;
}

static void keepAnswer(const Answer* answer) {
    Answer* place = findAnswer(answer->plugin);
    if (!place && g_answer_count < MAX_KNOWN) place = &g_answers[g_answer_count++];
    if (place) *place = *answer;
}

static void readAnswer(Answer* answer, const KnownRelease* release) {
    answer->found = true;
    strcpy(answer->version, release->version);
    strcpy(answer->published, release->published);
    strcpy(answer->sha256, release->file.sha256);
}

unsigned latestPrepare(unsigned known_count) {
    char installed[KNOWN_VERSION_SIZE];
    g_asked_count = 0;
    for (Known known = 0; known < known_count; known++) {
        const KnownPlugin* plugin = knownPlugin(known);
        if (findAnswer(plugin->plugin) || !knownInstalled(known, installed) || !installed[0])
            continue;
        Answer* asked = &g_asked[g_asked_count++];
        memset(asked, 0, sizeof(*asked));
        snprintf(asked->plugin, sizeof(asked->plugin), "%s", plugin->plugin);
        snprintf(asked->repository, sizeof(asked->repository), "%s", plugin->repository);
        snprintf(asked->file, sizeof(asked->file), "%s", plugin->file);
    }
    return g_asked_count;
}

void latestAsk(const char* server, bool (*stop)(void)) {
    static KnownRelease release;
    static char error[512];
    unsigned failures = 0;
    for (unsigned i = 0; i < g_asked_count && failures < 2 && !stop(); i++) {
        if (knownFind(server, g_asked[i].repository, g_asked[i].file, &release, error,
                      sizeof(error)))
            readAnswer(&g_asked[i], &release);
        else
            failures++;
    }
}

void latestFinish(void) {
    for (unsigned i = 0; i < g_asked_count; i++)
        if (g_asked[i].found) keepAnswer(&g_asked[i]);
    g_asked_count = 0;
}

void latestRemember(Known known, const KnownRelease* release) {
    static Answer answer;
    memset(&answer, 0, sizeof(answer));
    snprintf(answer.plugin, sizeof(answer.plugin), "%s", knownPlugin(known)->plugin);
    readAnswer(&answer, release);
    keepAnswer(&answer);
}

UpdateResult latestResult(Known known, const char* installed, const char** version) {
    const Answer* answer = findAnswer(knownPlugin(known)->plugin);
    if (!answer || !installed[0]) return UpdateResult_Failed;
    *version = answer->version;
    return knownIsNewer(known, answer->version, answer->published, answer->sha256)
        ? UpdateResult_Available : UpdateResult_Current;
}
