// SPDX-License-Identifier: GPL-2.0-only
#include "latest.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "paths.h"

#define ANSWERS_FILE SD_ROOT CONFIG_FOLDER "/latest.json"
#define MAX_TEXT 0x8000
#define MAX_ANSWERS (MAX_KNOWN + 8)
/// What the answer about this app has in the place of a file. kaiHEN's have none.
#define THIS_APP "kaihen-manager.nro"

/// With copies of all texts, as the catalog can change. The first three say what was asked: when
/// the catalog has another one, the answer no longer counts.
typedef struct {
    char plugin[PLUGIN_NAME_SIZE]; ///< Or empty: kaiHEN, or this app.
    char repository[SOURCE_NAME_SIZE];
    char file[128];
    bool found;
    char version[64];
    char published[32];
    char sha256[SHA256_TEXT_SIZE];
    time_t time; ///< When it came.
} Answer;

static Answer g_answers[MAX_ANSWERS];
static unsigned g_answer_count;
static bool g_loaded;
/// The version of this app that the user does not want, or empty. It counts longer than an answer.
static char g_declined[32];
/// What latestAsk works on.
static Answer g_asked[MAX_KNOWN];
static unsigned g_asked_count;
/// The titles, which stay as they are: the catalog does not change while latestAsk runs.
static const char* g_asked_titles[MAX_KNOWN];

/// The console's clock can be wrong, or have been: an answer from the future does not count.
static bool isFresh(time_t then) {
    const time_t now = time(NULL);
    return then > 0 && now >= then && now - then < LATEST_HOURS * 3600;
}

static void setQuestion(Answer* answer, const char* plugin, const char* repository,
                        const char* file) {
    memset(answer, 0, sizeof(*answer));
    snprintf(answer->plugin, sizeof(answer->plugin), "%s", plugin);
    snprintf(answer->repository, sizeof(answer->repository), "%s", repository);
    snprintf(answer->file, sizeof(answer->file), "%s", file);
}

static void setAnswer(Answer* answer, const char* version, const char* published,
                      const char* sha256) {
    answer->found = version[0] != '\0';
    snprintf(answer->version, sizeof(answer->version), "%s", version);
    snprintf(answer->published, sizeof(answer->published), "%s", published);
    snprintf(answer->sha256, sizeof(answer->sha256), "%s", sha256);
    answer->time = time(NULL);
}

static void load(void) {
    if (g_loaded) return;
    g_loaded = true;
    char* text = readText(ANSWERS_FILE, MAX_TEXT);
    json_object* root = text ? json_tokener_parse(text) : NULL;
    free(text);
    json_object* array = NULL;
    const size_t count = json_object_object_get_ex(root, "answers", &array) &&
        json_object_is_type(array, json_type_array) ? json_object_array_length(array) : 0;
    for (size_t i = 0; i < count && g_answer_count < MAX_ANSWERS; i++) {
        json_object* entry = json_object_array_get_idx(array, i);
        json_object* then = NULL;
        if (!json_object_object_get_ex(entry, "time", &then) ||
            !isFresh((time_t)json_object_get_int64(then))) continue;
        Answer* answer = &g_answers[g_answer_count];
        setQuestion(answer, githubText(entry, "plugin"), githubText(entry, "repository"),
                    githubText(entry, "file"));
        setAnswer(answer, githubText(entry, "version"), githubText(entry, "published"),
                  githubText(entry, "sha256"));
        answer->time = (time_t)json_object_get_int64(then);
        g_answer_count += answer->found;
    }
    snprintf(g_declined, sizeof(g_declined), "%s", githubText(root, "declined"));
    json_object_put(root);
}

/// Without the file they count until the app closes.
static void save(void) {
    json_object* root = json_object_new_object();
    json_object* array = json_object_new_array();
    for (unsigned i = 0; i < g_answer_count; i++) {
        const Answer* answer = &g_answers[i];
        if (!isFresh(answer->time)) continue;
        json_object* entry = json_object_new_object();
        json_object_object_add(entry, "plugin", json_object_new_string(answer->plugin));
        json_object_object_add(entry, "repository", json_object_new_string(answer->repository));
        json_object_object_add(entry, "file", json_object_new_string(answer->file));
        json_object_object_add(entry, "version", json_object_new_string(answer->version));
        json_object_object_add(entry, "published", json_object_new_string(answer->published));
        json_object_object_add(entry, "sha256", json_object_new_string(answer->sha256));
        json_object_object_add(entry, "time", json_object_new_int64((int64_t)answer->time));
        json_object_array_add(array, entry);
    }
    json_object_object_add(root, "answers", array);
    if (g_declined[0])
        json_object_object_add(root, "declined", json_object_new_string(g_declined));
    replaceText(ANSWERS_FILE, json_object_to_json_string_ext(
        root, JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_NOSLASHESCAPE));
    json_object_put(root);
}

static Answer* findAnswer(const char* plugin, const char* repository, const char* file) {
    load();
    for (unsigned i = 0; i < g_answer_count; i++)
        if (!strcmp(g_answers[i].plugin, plugin) && !strcmp(g_answers[i].file, file) &&
            sourceSame(g_answers[i].repository, repository)) return &g_answers[i];
    return NULL;
}

/// Not one with a version that the catalog has told to avoid since then.
static Answer* findKnown(Known known) {
    const KnownPlugin* plugin = knownPlugin(known);
    Answer* answer = findAnswer(plugin->plugin, plugin->repository, plugin->file);
    return answer && knownProblem(known, answer->version) ? NULL : answer;
}

static void keepAnswer(const Answer* answer) {
    Answer* place = findAnswer(answer->plugin, answer->repository, answer->file);
    if (!place && g_answer_count < MAX_ANSWERS) place = &g_answers[g_answer_count++];
    if (!place) {
        place = g_answers;
        for (unsigned i = 1; i < MAX_ANSWERS; i++)
            if (g_answers[i].time < place->time) place = &g_answers[i];
    }
    *place = *answer;
}

unsigned latestPrepare(unsigned known_count) {
    char installed[KNOWN_VERSION_SIZE];
    g_asked_count = 0;
    for (Known known = 0; known < known_count; known++) {
        const KnownPlugin* plugin = knownPlugin(known);
        if (findKnown(known) || !knownInstalled(known, installed) || !installed[0]) continue;
        g_asked_titles[g_asked_count] = plugin->title;
        setQuestion(&g_asked[g_asked_count++], plugin->plugin, plugin->repository, plugin->file);
    }
    return g_asked_count;
}

void latestAsk(const char* server, bool (*stop)(void)) {
    static KnownRelease release;
    static char error[512];
    unsigned failures = 0;
    for (unsigned i = 0; i < g_asked_count && failures < 2 && !stop(); i++) {
        if (knownFind(server, g_asked_titles[i], g_asked[i].repository, g_asked[i].file, &release,
                      error, sizeof(error)))
            setAnswer(&g_asked[i], release.version, release.published, release.file.sha256);
        else
            failures++;
    }
}

void latestFinish(void) {
    bool found = false;
    for (unsigned i = 0; i < g_asked_count; i++) {
        if (g_asked[i].found) keepAnswer(&g_asked[i]);
        found = found || g_asked[i].found;
    }
    g_asked_count = 0;
    if (found) save();
}

static void remember(const char* plugin, const char* repository, const char* file,
                     const char* version, const char* published, const char* sha256) {
    static Answer answer;
    setQuestion(&answer, plugin, repository, file);
    setAnswer(&answer, version, published, sha256);
    keepAnswer(&answer);
    save();
}

void latestRemember(Known known, const KnownRelease* release) {
    const KnownPlugin* plugin = knownPlugin(known);
    remember(plugin->plugin, plugin->repository, plugin->file, release->version,
             release->published, release->file.sha256);
}

UpdateResult latestResult(Known known, const char* installed, const char** version) {
    const Answer* answer = findKnown(known);
    if (!answer || !installed[0]) return UpdateResult_Failed;
    *version = answer->version;
    return knownIsBetter(known, answer->version, answer->published, answer->sha256)
        ? UpdateResult_Available : UpdateResult_Current;
}

bool latestRecallHen(const char* source, UpdateRelease* release) {
    const Answer* answer = findAnswer("", source, "");
    memset(release, 0, sizeof(*release));
    if (!answer) return false;
    snprintf(release->source, sizeof(release->source), "%s", source);
    strcpy(release->version, answer->version);
    strcpy(release->published, answer->published);
    strcpy(release->file.sha256, answer->sha256);
    return true;
}

void latestRememberHen(const UpdateRelease* release) {
    remember("", release->source, "", release->version, release->published, release->file.sha256);
}

bool latestRecallApp(ManagerRelease* release) {
    const Answer* answer = findAnswer("", MANAGER_REPOSITORY, THIS_APP);
    memset(release, 0, sizeof(*release));
    if (answer) snprintf(release->version, sizeof(release->version), "%.31s", answer->version);
    return answer;
}

void latestRememberApp(const ManagerRelease* release) {
    remember("", MANAGER_REPOSITORY, THIS_APP, release->version, "", release->file.sha256);
}

void latestDeclineApp(const char* version) {
    load();
    snprintf(g_declined, sizeof(g_declined), "%s", version);
    save();
}

bool latestDeclinedApp(const char* version) {
    load();
    return g_declined[0] && !strcmp(g_declined, version);
}
