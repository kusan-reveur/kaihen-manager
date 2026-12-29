// SPDX-License-Identifier: GPL-2.0-only
// KaiHEN Manager: updates kaiHEN, and replaces the running HEN without restarting
// the console. It stays open meanwhile, with the HOME Button blocked. When it
// is closed all the same, it finishes an installation, and withdraws a reload
// that has changed nothing yet.
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <kaihen.h>
#include "manager.h"
#include "network.h"
#include "ui.h"
#include "update.h"

/// How long HEN may take to begin a reload.
#define BEGIN_SECONDS 15
/// After this long without an end, the user gets the HOME Button back.
#define RELOAD_SECONDS 120
/// While the console is offline, its connection is checked again after this long.
#define OFFLINE_SECONDS 10
/// How long the exit to hbmenu waits for a check to end.
#define CLOSE_SECONDS 3

/// 1 makes the exit close the whole program, not return to hbmenu.
u32 __nx_applet_exit_mode = 0;

/// What the worker thread tells the screen. Under g_lock.
typedef struct {
    char title[64];
    char text[640];
    float fraction;
    bool locked;      ///< Block the HOME Button, and stay open.
    bool lock_done;   ///< The screen has done that.
    u64 reload_start; ///< The tick when the reload began, or zero.
    bool finished;
    int offer;        ///< Finished, and the user may start this job. Or zero.
    int list;         ///< The list to choose from before that. Or zero.
    bool good;
    bool exit_home;   ///< hbmenu's sessions are gone: close the whole program.
    bool new_app;     ///< This app was replaced: open the new one.
} WorkerState;

static Mutex g_lock;
static WorkerState g_worker;
/// The console wants to close the program. Under g_lock.
static bool g_closing;
/// The first ones are the menu's buttons. Job_ChooseSource and Job_ListBackups
/// need no thread.
static enum {
    Job_Check, Job_ListReleases, Job_ChooseSource, Job_FindZip, Job_ListBackups, Job_Reload,
    Job_CheckApp, Job_Install, Job_InstallZip, Job_Backup, Job_Restore, Job_InstallApp
} g_job;
typedef enum { List_None, List_Releases, List_Sources, List_Zips, List_Backups } List;
static UpdateInfo g_info;
/// The release to install: the latest one, or what the user chose.
static UpdateRelease g_release;
/// What Job_ListReleases found.
static const UpdateRelease* g_releases;
static unsigned g_release_count;
/// The zips that Job_FindZip found, and what the user chose.
static const UpdateZip* g_zips;
static unsigned g_zip_count;
static unsigned g_zip;
static bool g_delete_zip;
/// The backup to restore.
static Backup g_backup;
/// This app's file, or empty, and the release that can replace it.
static char g_app[MAX_PATH_LENGTH];
static ManagerRelease g_app_release;
static Service g_hen;
static Result g_hen_result;
/// The sites that can be reached. Under g_lock.
static Network g_network;
/// The check beside the menu runs. Sockets are for one thread at a time, so the
/// worker thread waits for it. Under g_lock.
static bool g_checking;

static void showProgress(const char* title, const char* text, float fraction) {
    mutexLock(&g_lock);
    snprintf(g_worker.title, sizeof(g_worker.title), "%s", title);
    snprintf(g_worker.text, sizeof(g_worker.text), "%s", text);
    g_worker.fraction = fraction;
    mutexUnlock(&g_lock);
}

static bool closing(void) {
    mutexLock(&g_lock);
    const bool result = g_closing;
    mutexUnlock(&g_lock);
    return result;
}

/// Returns once the program stays open. It never does when the program is
/// already closing: nothing must begin then.
static void lockHome(void) {
    for (bool done = false; !done;) {
        mutexLock(&g_lock);
        if (!g_closing) g_worker.locked = true;
        done = g_worker.lock_done;
        mutexUnlock(&g_lock);
        if (!done) svcSleepThread(5000000);
    }
}

static void finish(bool good, bool exit_home, const char* title, const char* text) {
    mutexLock(&g_lock);
    // The screen has already given up on a reload that took too long.
    if (!g_worker.finished) {
        snprintf(g_worker.title, sizeof(g_worker.title), "%s", title);
        snprintf(g_worker.text, sizeof(g_worker.text), "%s", text);
        g_worker.good = good;
        g_worker.exit_home = exit_home;
        g_worker.finished = true;
    }
    mutexUnlock(&g_lock);
}

//-----------------------------------------------------------------------------
// The check of the connection
//-----------------------------------------------------------------------------

/// Sockets must be free.
static void checkNetwork(void) {
    Network network = {Site_Nok, Site_Nok};
    if (R_SUCCEEDED(socketInitializeDefault())) {
        network = networkCheck(GOOGLE_ADDRESS, NINTENDO_ADDRESS);
        socketExit();
    }
    mutexLock(&g_lock);
    g_network = network;
    mutexUnlock(&g_lock);
}

static Network lastNetwork(void) {
    mutexLock(&g_lock);
    const Network result = g_network;
    mutexUnlock(&g_lock);
    return result;
}

static bool checkRuns(void) {
    mutexLock(&g_lock);
    const bool result = g_checking;
    mutexUnlock(&g_lock);
    return result;
}

static void checkMain(void* argument) {
    (void)argument;
    checkNetwork();
    mutexLock(&g_lock);
    g_checking = false;
    mutexUnlock(&g_lock);
}

static Thread g_check_thread;
static bool g_check_open;

/// Checks beside the menu. With show, the old status goes away meanwhile. False
/// while an earlier check still runs.
static bool startCheck(bool show) {
    if (checkRuns()) return false;
    if (g_check_open) {
        threadWaitForExit(&g_check_thread);
        threadClose(&g_check_thread);
    }
    mutexLock(&g_lock);
    if (show) g_network = (Network){Site_Checking, Site_Checking};
    g_checking = true;
    mutexUnlock(&g_lock);
    g_check_open = R_SUCCEEDED(threadCreate(&g_check_thread, checkMain, NULL, NULL, 0x20000, 0x2c,
                                            -2));
    if (g_check_open && R_SUCCEEDED(threadStart(&g_check_thread))) return true;
    if (g_check_open) threadClose(&g_check_thread);
    g_check_open = false;
    mutexLock(&g_lock);
    g_network = (Network){Site_Nok, Site_Nok};
    g_checking = false;
    mutexUnlock(&g_lock);
    return true;
}

/// Before the program ends. hbmenu takes its memory back, so when a check takes
/// too long, the whole program closes instead.
static void endCheck(void) {
    if (!g_check_open) return;
    for (int i = 0; !__nx_applet_exit_mode && checkRuns() && i < CLOSE_SECONDS * 100; i++)
        svcSleepThread(10000000);
    if (checkRuns()) {
        __nx_applet_exit_mode = 1;
        return;
    }
    threadWaitForExit(&g_check_thread);
    threadClose(&g_check_thread);
    g_check_open = false;
}

/// For the worker thread, about a kaiHEN that needs a restart. Checks again: the
/// last status can be old.
static const char* restartAdvice(void) {
    if (!closing()) {
        showProgress("Checking the connection", "", -1);
        checkNetwork();
    }
    return networkWarns(lastNetwork())
        ? "It needs a restart of the console, but not yet: nintendo.com can be reached, so a "
          "restart might block kaiHEN."
        : "Restart the console to use it.";
}

//-----------------------------------------------------------------------------
// The worker thread
//-----------------------------------------------------------------------------

static const char* stageText(u32 stage) {
    switch (stage) {
    case HenReloadStage_CheckRo:
    case HenReloadStage_StartProcess:
    case HenReloadStage_HandOver: return "Starting the new kaiHEN";
    case HenReloadStage_CheckIdle:
    case HenReloadStage_LayeredFs: return "Taking out LayeredFS";
    case HenReloadStage_Plugins: return "Closing the plugins";
    case HenReloadStage_SwitchRo:
    case HenReloadStage_Finish: return "Switching to the new kaiHEN";
    default: return "Preparing";
    }
}

/// Follows the old HEN until it has exited. False when the reload failed.
static bool followOldHen(const char* prefix) {
    char text[640];
    const u64 deadline = armGetSystemTick() + armNsToTicks(BEGIN_SECONDS * 1000000000ull);
    HenReloadStatus status = {0};
    bool withdrawn = false;
    while (R_SUCCEEDED(henGetReloadStatus(&g_hen, &status))) {
        if (status.phase == HenReloadPhase_None ||
            (status.phase == HenReloadPhase_Failed && status.result == KERNELRESULT(Cancelled))) {
            snprintf(text, sizeof(text), "%sThe old kaiHEN is still running.", prefix);
            finish(false, false, "The reload was cancelled", text);
            return false;
        }
        // When it is too late for that, kaiHEN finishes without this program.
        if (!withdrawn && closing()) {
            withdrawn = true;
            henCancelReload(&g_hen);
            continue;
        }
        const bool busy = status.phase == HenReloadPhase_Waiting &&
            armGetSystemTick() > deadline && R_SUCCEEDED(henCancelReload(&g_hen));
        if (busy || status.phase == HenReloadPhase_Failed) {
            if (busy)
                snprintf(text, sizeof(text), "%skaiHEN is busy. Nothing was reloaded. Try again.",
                         prefix);
            else
                snprintf(text, sizeof(text), "%sThe old kaiHEN is still running (step %u, 0x%x). "
                         "/kaihen/hen-reload.txt says more.", prefix, status.stage, status.result);
            finish(false, false, "The reload failed", text);
            return false;
        }
        showProgress("Reloading kaiHEN", stageText(status.stage),
                     0.05f + 0.07f * (float)status.stage);
        svcSleepThread(50000000);
    }
    return true;
}

static void reload(const char* prefix) {
    char text[640];
    if (R_FAILED(g_hen_result)) {
        snprintf(text, sizeof(text), "%sCould not connect to kaiHEN (0x%x). Restart the console.",
                 prefix, g_hen_result);
        finish(false, false, "The reload failed", text);
        return;
    }
    if (!updateCanReload()) {
        snprintf(text, sizeof(text), "The kaiHEN on the SD card has no hot reload.\n%s",
                 restartAdvice());
        finish(false, false, "Restart needed", text);
        return;
    }
    lockHome();
    if (closing()) {
        snprintf(text, sizeof(text), "%skaiHEN was not reloaded.", prefix);
        finish(false, false, "The reload was cancelled", text);
        return;
    }
    showProgress("Reloading kaiHEN", "Preparing", 0);
    Service next = {0};
    Result rc = henReloadFromApplication(&g_hen, &next);
    if (rc == KAIHEN_RESULT_UNKNOWN_COMMAND) {
        snprintf(text, sizeof(text), "%sThe running kaiHEN cannot reload itself. "
                 "Restart the console once.", prefix);
        finish(false, false, "Restart needed", text);
        return;
    }
    if (R_FAILED(rc)) {
        snprintf(text, sizeof(text), "%skaiHEN cannot reload now (0x%x). Try again; if it stays so, "
                 "restart the console.", prefix, rc);
        finish(false, false, "The reload failed", text);
        return;
    }
    mutexLock(&g_lock);
    g_worker.reload_start = armGetSystemTick();
    mutexUnlock(&g_lock);
    if (!followOldHen(prefix)) {
        svcCloseHandle(next.session);
        return;
    }

    // Only the new HEN answers from here on. This program's session with RO
    // ends too: the new HEN replaces RO.
    HenReloadStatus status = {0};
    while (R_SUCCEEDED(rc = henGetReloadStatus(&next, &status)) &&
           status.phase != HenReloadPhase_Finished && status.phase != HenReloadPhase_Failed) {
        showProgress("Reloading kaiHEN", status.stage == HenReloadStage_ReplaceRo
                     ? "Reloading RO" : status.phase == HenReloadPhase_Plugins
                     ? "Setting up LayeredFS and starting the plugins" : "Waiting for the new kaiHEN",
                     status.phase == HenReloadPhase_Plugins ? 0.8f : 0.7f);
        svcSleepThread(50000000);
    }
    if (R_SUCCEEDED(rc) && status.phase == HenReloadPhase_Failed) {
        snprintf(text, sizeof(text), "%sThe new RO does not answer (0x%x). Restart the console.",
                 prefix, status.result);
        finish(false, true, "The reload failed", text);
        return;
    }
    HenLayeredFsStatus layeredfs = {0};
    if (R_SUCCEEDED(rc)) rc = henGetLayeredFsStatus(&next, &layeredfs);
    if (R_FAILED(rc)) {
        snprintf(text, sizeof(text), "%sThe new kaiHEN does not answer (0x%x). Restart the console.",
                 prefix, rc);
        finish(false, true, "The reload failed", text);
        return;
    }
    const bool mods_lost = layeredfs.phase != HenLayeredFsPhase_Ready &&
        !(layeredfs.phase == HenLayeredFsPhase_Disabled &&
          layeredfs.disabled_reason == HenLayeredFsDisabledReason_UserSwitch);
    char failed[48] = "";
    if (status.plugins_failed)
        snprintf(failed, sizeof(failed), ", %u failed", status.plugins_failed);
    char problem[96] = "";
    if (status.stage == HenReloadStage_ReplaceRo)
        snprintf(problem, sizeof(problem), "\nRO was not reloaded (0x%x): restart the console.",
                 status.result);
    else if (R_FAILED(status.result))
        snprintf(problem, sizeof(problem), "\nOne step failed (0x%x): see /kaihen/hen-reload.txt.",
                 status.result);
    snprintf(text, sizeof(text), "%sPlugins: %u started%s.%s%s", prefix, status.plugins_started,
             failed, mods_lost ? "\nMods are off until the console restarts." : "", problem);
    finish(!problem[0], true, "kaiHEN reload complete", text);
}

static void offer(int job, List list, const char* title, const char* text) {
    mutexLock(&g_lock);
    g_worker.offer = job;
    g_worker.list = list;
    mutexUnlock(&g_lock);
    finish(true, false, title, text);
}

/// After an installation: reloads into it, or asks for a restart.
static void finishInstalled(void) {
    char text[384];
    const char* done = g_job == Job_Restore ? "restored" : "installed";
    if (g_info.no_reload) {
        snprintf(text, sizeof(text), "kaiHEN %s was %s.\n%s%s", g_info.version, done,
                 g_info.zip_left ? "The zip could not be deleted.\n" : "", restartAdvice());
        finish(true, false, "Restart needed", text);
        return;
    }
    snprintf(text, sizeof(text), "kaiHEN %s was %s.\n%s", g_info.version, done,
             g_info.zip_left ? "The zip could not be deleted.\n" : "");
    reload(text);
}

static void findZips(void) {
    g_zips = updateFindZips(showProgress, &g_zip_count);
    if (g_zip_count)
        offer(Job_InstallZip, List_Zips, "", "");
    else
        finish(false, false, "No kaiHEN zip found",
               "Put a zip with kaiHEN's files on the root of the SD card, not in a folder.");
}

static void installZip(void) {
    if (updateInstallZip(&g_zips[g_zip], g_delete_zip, showProgress, lockHome, &g_info) ==
        UpdateResult_Installed)
        finishInstalled();
    else
        finish(false, false, "The installation failed", g_info.error);
}

static void makeBackup(void) {
    char text[256];
    if (!updateBackup(showProgress, &g_info)) {
        finish(false, false, "No backup was made", g_info.error);
        return;
    }
    snprintf(text, sizeof(text), "kaiHEN %s is in " BACKUPS_FOLDER ".%s", g_info.version,
             g_info.had_backup ? "\nIt was there already, with the same files." : "");
    finish(true, false, "The backup is complete", text);
}

static void restoreBackup(void) {
    if (updateRestore(&g_backup, showProgress, lockHome, &g_info) == UpdateResult_Installed)
        finishInstalled();
    else
        finish(false, false, "Nothing was restored", g_info.error);
}

/// Says what an installation of g_release means, in the lines of a question.
static void describeRelease(char* text, size_t size) {
    char installed[64], source[SOURCE_NAME_SIZE];
    updateInstalledVersion(installed, sizeof(installed));
    updateInstalledSource(source, sizeof(source));
    char change[256] = "";
    if (source[0] && !sourceSame(source, g_release.source))
        snprintf(change, sizeof(change), "It replaces kaiHEN %s from %s.\n", installed, source);
    else if (g_release.older)
        snprintf(change, sizeof(change), "It is older than the installed version.\n");
    else if (g_release.installed || g_release.same_version)
        snprintf(change, sizeof(change), "This version is installed already.\n");
    snprintf(text, size, "From %s, %.1f MB.\n%s"
             "The installed kaiHEN is backed up first.\n"
             "All plugins will be restarted. If it has no hot reload, the console must be too.",
             g_release.source, g_release.megabytes, change);
}

static void checkForUpdate(void) {
    char text[640];
    switch (updateCheck(GITHUB_SERVER, showProgress, &g_release, &g_info)) {
    case UpdateResult_Available:
        describeRelease(text, sizeof(text));
        char title[64];
        snprintf(title, sizeof(title), "kaiHEN %.32s is available", g_release.version);
        offer(Job_Install, List_None, title, text);
        break;
    case UpdateResult_Current:
        snprintf(text, sizeof(text), "The latest release from %s is %s.%s", g_release.source,
                 g_release.version, g_release.older
                 ? "\nThe installed version is newer. Choose a version to go back." : "");
        finish(true, false, "kaiHEN is up to date", text);
        break;
    default:
        finish(false, false, "The check failed", g_info.error);
        break;
    }
}

static void checkForApp(void) {
    char title[64], text[640];
    if (!g_app[0]) {
        finish(false, false, "The check failed", "This app's own file was not found on the SD "
               "card. Put it in /switch.");
        return;
    }
    switch (managerCheck(GITHUB_SERVER, showProgress, &g_app_release, text, sizeof(text))) {
    case UpdateResult_Available:
        snprintf(title, sizeof(title), "KaiHEN Manager %s is available", g_app_release.version);
        snprintf(text, sizeof(text), "You have %s. The new one has %.1f MB.\n"
                 "It replaces only this app. kaiHEN stays as it is.", managerVersion(),
                 (double)g_app_release.file.size / 1e6);
        offer(Job_InstallApp, List_None, title, text);
        break;
    case UpdateResult_Current:
        snprintf(text, sizeof(text), "You have %s. The latest release is %s.", managerVersion(),
                 g_app_release.version);
        finish(true, false, "This app is up to date", text);
        break;
    default:
        finish(false, false, "The check failed", text);
        break;
    }
}

static void installApp(void) {
    char text[640];
    if (!managerInstall(&g_app_release, g_app, showProgress, lockHome, text, sizeof(text))) {
        finish(false, false, "The installation failed", text);
        return;
    }
    snprintf(text, sizeof(text), "KaiHEN Manager %s was installed.%s", g_app_release.version,
             envHasNextLoad() ? "" : "\nOpen it again to use it.");
    mutexLock(&g_lock);
    g_worker.new_app = true;
    mutexUnlock(&g_lock);
    finish(true, false, "The update is complete", text);
}

static void listReleases(void) {
    g_releases = updateListReleases(GITHUB_SERVER, showProgress, &g_release_count, &g_info);
    if (g_releases)
        offer(Job_Install, List_Releases, "", "");
    else
        finish(false, false, "No release found", g_info.error);
}

static void workerMain(void* argument) {
    (void)argument;
    if (checkRuns()) showProgress("Checking the connection", "", -1);
    while (checkRuns()) svcSleepThread(10000000);
    if (g_job == Job_Reload) {
        reload("");
        return;
    }
    if (g_job == Job_FindZip) {
        findZips();
        return;
    }
    if (g_job == Job_InstallZip) {
        installZip();
        return;
    }
    if (g_job == Job_Backup) {
        makeBackup();
        return;
    }
    if (g_job == Job_Restore) {
        restoreBackup();
        return;
    }
    const Result rc = socketInitializeDefault();
    if (R_FAILED(rc)) {
        char text[96];
        snprintf(text, sizeof(text), "The network is not available (0x%x).", rc);
        finish(false, false, "No connection", text);
        return;
    }
    if (g_job == Job_Install) {
        const UpdateResult result = updateInstall(&g_release, showProgress, lockHome, &g_info);
        socketExit();
        if (result == UpdateResult_Installed)
            finishInstalled();
        else
            finish(false, false, "The installation failed", g_info.error);
        return;
    }
    if (g_job == Job_ListReleases)
        listReleases();
    else if (g_job == Job_CheckApp)
        checkForApp();
    else if (g_job == Job_InstallApp)
        installApp();
    else
        checkForUpdate();
    socketExit();
}

//-----------------------------------------------------------------------------
// The screen
//-----------------------------------------------------------------------------

static bool startWorker(Thread* thread, int job) {
    memset(&g_worker, 0, sizeof(g_worker));
    g_worker.fraction = -1;
    g_job = job;
    if (R_FAILED(threadCreate(thread, workerMain, NULL, NULL, 0x20000, 0x2c, -2))) return false;
    if (R_SUCCEEDED(threadStart(thread))) return true;
    threadClose(thread);
    return false;
}

/// Blocks the HOME Button, and makes the console wait when it closes the
/// program in another way.
static void blockHome(bool block) {
    static bool blocked;
    if (block == blocked) return;
    blocked = block;
    if (block) {
        appletLockExit();
        appletBeginBlockingHomeButtonShortAndLongPressed(0);
    } else {
        appletEndBlockingHomeButtonShortAndLongPressed();
        appletUnlockExit();
    }
}

/// The console wants to close the program. True while the worker thread does
/// something that must end first.
static bool mustStayOpen(bool busy) {
    mutexLock(&g_lock);
    g_closing = true;
    const bool stay = busy && g_worker.locked;
    mutexUnlock(&g_lock);
    return stay;
}

#define MAX_ROWS 64

static unsigned fillReleases(UiRow* rows) {
    const unsigned count = g_release_count < MAX_ROWS ? g_release_count : MAX_ROWS;
    for (unsigned i = 0; i < count; i++) {
        const UpdateRelease* release = &g_releases[i];
        const char* state = release->installed ? "Installed" :
            release->same_version ? "Same version" : "";
        const char* kind = release->latest ? "Latest" : release->prerelease ? "Prerelease" : "";
        snprintf(rows[i].title, sizeof(rows[i].title), "kaiHEN %.32s", release->version);
        snprintf(rows[i].mark, sizeof(rows[i].mark), "%s%s%s", kind, *kind && *state ? ", " : "",
                 state);
        snprintf(rows[i].note, sizeof(rows[i].note), "%.1f MB    %.10s", release->megabytes,
                 release->published);
        snprintf(rows[i].text, sizeof(rows[i].text), "%s", release->file.name);
    }
    return count;
}

/// selected gets the chosen source's row.
static unsigned fillSources(UiRow* rows, unsigned* selected) {
    char chosen[SOURCE_NAME_SIZE], installed[SOURCE_NAME_SIZE];
    snprintf(chosen, sizeof(chosen), "%s", sourceSelected());
    updateInstalledSource(installed, sizeof(installed));
    unsigned count = 0;
    const Source* sources = sourcesLoad(&count);
    if (count > MAX_ROWS) count = MAX_ROWS;
    for (unsigned i = 0; i < count; i++) {
        const bool is_chosen = sourceSame(sources[i].name, chosen);
        if (is_chosen) *selected = i;
        snprintf(rows[i].title, sizeof(rows[i].title), "%.40s", sources[i].name);
        snprintf(rows[i].mark, sizeof(rows[i].mark), "%s", is_chosen ? "Chosen" : "");
        snprintf(rows[i].note, sizeof(rows[i].note), "%s",
                 sourceSame(sources[i].name, installed) ? "Installed" : "");
        snprintf(rows[i].text, sizeof(rows[i].text), "%s", sources[i].official
                 ? "The official kaiHEN" : sources[i].added
                 ? "A fork that you added" : "A fork, by other people than the official kaiHEN");
    }
    return count;
}

static unsigned fillZips(UiRow* rows) {
    const unsigned count = g_zip_count < MAX_ROWS ? g_zip_count : MAX_ROWS;
    for (unsigned i = 0; i < count; i++) {
        const UpdateZip* zip = &g_zips[i];
        snprintf(rows[i].title, sizeof(rows[i].title), "kaiHEN %s", zip->version);
        snprintf(rows[i].mark, sizeof(rows[i].mark), "%s%s%s", zip->latest ? "Latest" : "",
                 zip->latest && zip->installed ? ", " : "", zip->installed ? "Installed" : "");
        snprintf(rows[i].note, sizeof(rows[i].note), "%s%.1f MB",
                 zip->no_reload ? "Needs a restart    " : "", zip->megabytes);
        snprintf(rows[i].text, sizeof(rows[i].text), "%s", zip->name);
    }
    return count;
}

/// The backups to choose from. The first row makes one, so they begin at 1.
static const Backup* loadBackups(unsigned* count) {
    char installed[64];
    updateInstalledVersion(installed, sizeof(installed));
    const Backup* backups = backupsLoad(installed, count);
    if (*count > MAX_ROWS - 1) *count = MAX_ROWS - 1;
    return backups;
}

static unsigned fillBackups(UiRow* rows) {
    unsigned count = 0;
    const Backup* backups = loadBackups(&count);
    memset(rows, 0, sizeof(*rows));
    snprintf(rows[0].title, sizeof(rows[0].title), "Back up now");
    snprintf(rows[0].text, sizeof(rows[0].text), "Copies the installed kaiHEN, without your "
             "settings, plugins and mods");
    for (unsigned i = 0; i < count; i++) {
        const Backup* backup = &backups[i];
        UiRow* row = &rows[i + 1];
        snprintf(row->title, sizeof(row->title), "kaiHEN %.32s", backup->version);
        snprintf(row->mark, sizeof(row->mark), "%s", backup->installed ? "Installed" : "");
        snprintf(row->note, sizeof(row->note), "%.1f MB    %s", backup->megabytes, backup->made);
        snprintf(row->text, sizeof(row->text), "%s, in %s", backup->known
                 ? backup->record.source : "Not installed by this app", backup->folder);
    }
    return count + 1;
}

/// Shows a list from its top. For the sources, the chosen one is selected.
static void showList(UiView* view, List list) {
    static UiRow rows[MAX_ROWS];
    static char title[96];
    view->selected = 0;
    view->footer = NULL;
    if (list == List_Releases) {
        view->row_count = fillReleases(rows);
        snprintf(title, sizeof(title), "Releases from %.48s", g_releases[0].source);
    } else if (list == List_Sources) {
        view->row_count = fillSources(rows, &view->selected);
        snprintf(title, sizeof(title), "Choose where kaiHEN comes from");
        view->footer = "More can be added in " SOURCES_FILE " on the SD card.";
    } else if (list == List_Backups) {
        view->row_count = fillBackups(rows);
        snprintf(title, sizeof(title), "Choose a backup to restore");
        view->footer = "If kaiHEN no longer starts: " BACKUPS_FOLDER "/README.txt, on a computer";
    } else {
        view->row_count = fillZips(rows);
        snprintf(title, sizeof(title), "Choose a version to install");
    }
    view->first_row = view->selected < UI_LIST_ROWS ? 0 : view->selected - UI_LIST_ROWS + 1;
    view->rows = rows;
    view->title = title;
    view->screen = UiScreen_List;
}

static void showMenu(UiView* view, unsigned selected) {
    static char source[SOURCE_NAME_SIZE];
    snprintf(source, sizeof(source), "%s", sourceSelected());
    view->source = source;
    view->app = managerVersion();
    view->footer = NULL;
    view->selected = selected;
    view->screen = UiScreen_Menu;
}

/// The installed version, and whose it is.
static void readInstalled(char* text, size_t size) {
    char version[64], source[SOURCE_NAME_SIZE];
    updateInstalledVersion(version, sizeof(version));
    updateInstalledSource(source, sizeof(source));
    source[strcspn(source, "/")] = '\0';
    snprintf(text, size, "%.32s%s%.39s", version, source[0] ? " by " : "", source);
}

/// Asks before the chosen release is installed.
static void askAboutRelease(UiView* view) {
    static char title[96], text[640];
    g_release = g_releases[view->selected];
    snprintf(title, sizeof(title), "Install kaiHEN %s", g_release.version);
    describeRelease(text, sizeof(text));
    view->title = title;
    view->text = text;
    view->button = "Download and install";
    view->other = "Cancel";
    view->selected = 0;
    view->screen = UiScreen_Offer;
}

/// Asks before the backup in the selected row is restored. False when it is gone.
static bool askAboutBackup(UiView* view) {
    static char title[96], text[512];
    unsigned count = 0;
    const Backup* backups = loadBackups(&count);
    if (view->selected > count) return false;
    g_backup = backups[view->selected - 1];
    snprintf(title, sizeof(title), "Restore kaiHEN %s", g_backup.version);
    snprintf(text, sizeof(text), "%sBacked up on %s.\nThe installed kaiHEN is backed up first.\n"
             "All plugins will be restarted. If it has no hot reload, the console must be too.",
             g_backup.installed ? "This version is installed already.\n" : "", g_backup.made);
    view->title = title;
    view->text = text;
    view->button = "Restore";
    view->other = "Cancel";
    view->selected = 0;
    view->footer = NULL;
    view->screen = UiScreen_Offer;
    return true;
}

/// Asks what to do with the zip. Nothing is installed before the answer.
static void askAboutZip(UiView* view) {
    static char title[96], text[512];
    g_zip = view->selected;
    const UpdateZip* zip = &g_zips[g_zip];
    snprintf(title, sizeof(title), "Install kaiHEN %s", zip->version);
    snprintf(text, sizeof(text), "%s%s\nKeep the zip after installing, or delete it?",
             zip->older ? "This is older than the installed version.\n" : "",
             zip->no_reload ? "It cannot be reloaded into: the console must be restarted."
                            : "Any running plugin process will be restarted.");
    view->title = title;
    view->text = text;
    view->button = "Keep zip and install";
    view->other = "Delete zip and install";
    view->selected = 0;
    view->screen = UiScreen_Offer;
}

/// The user came back, perhaps from the settings: the connection can be another.
static void onFocus(AppletHookType hook, void* returned) {
    if (hook == AppletHookType_OnFocusState && appletGetFocusState() == AppletFocusState_InFocus)
        *(bool*)returned = true;
}

static void runScreen(Framebuffer* framebuffer) {
    static char installed[96];
    static WorkerState worker;
    readInstalled(installed, sizeof(installed));
    UiView view = {.installed = installed};
    showMenu(&view, 0);
    // The list on the screen, or the one that the offer on the screen is from.
    List list = List_None;
    unsigned list_row = 0;
    // What the offer on the screen starts.
    int offered = Job_Check;
    PadState pad;
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    padInitializeAny(&pad);
    hidInitializeTouchScreen();
    Thread thread = {0};
    bool touched = false;
    bool close = false;
    static AppletHookCookie focus;
    static bool returned;
    appletHook(&focus, onFocus, &returned);
    startCheck(true);
    u64 checked = armGetSystemTick();

    for (;;) {
        if (!appletMainLoop()) close = true;
        if (close && !mustStayOpen(view.screen == UiScreen_Busy)) {
            // Not to hbmenu, and a worker thread that still runs ends with
            // the process.
            __nx_applet_exit_mode = 1;
            break;
        }
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        HidTouchScreenState touch = {0};
        hidGetTouchScreenStates(&touch, 1);
        const int tapped = touch.count && !touched
            ? uiButtonAt(&view, (int)touch.touches[0].x, (int)touch.touches[0].y) : -1;
        touched = touch.count != 0;
        const bool pressed = (down & HidNpadButton_A) || tapped >= 0;

        if (view.screen == UiScreen_Menu) {
            const Network network = lastNetwork();
            const bool again = network.google == Site_Nok && network.nintendo == Site_Nok &&
                armGetSystemTick() - checked > armNsToTicks(OFFLINE_SECONDS * 1000000000ull);
            const bool asked = down & HidNpadButton_Y;
            if ((asked || returned || again) && startCheck(asked || returned)) {
                returned = false;
                checked = armGetSystemTick();
            }
            if (down & HidNpadButton_Plus) break;
            if ((down & HidNpadButton_AnyUp) && view.selected) view.selected--;
            if ((down & HidNpadButton_AnyDown) && view.selected + 1 < UI_MENU_BUTTONS)
                view.selected++;
            if (tapped >= 0) view.selected = (unsigned)tapped;
            if (pressed && view.selected == Job_ChooseSource) {
                sourcesWriteExample();
                list = List_Sources;
                showList(&view, list);
            } else if (pressed && view.selected == Job_ListBackups) {
                list = List_Backups;
                showList(&view, list);
            } else if (pressed && startWorker(&thread, (int)view.selected)) {
                appletSetAutoSleepDisabled(true);
                view.screen = UiScreen_Busy;
            }
        } else if (view.screen == UiScreen_List) {
            if ((down & HidNpadButton_AnyUp) && view.selected) view.selected--;
            if ((down & HidNpadButton_AnyDown) && view.selected + 1 < view.row_count)
                view.selected++;
            if (tapped >= 0) view.selected = (unsigned)tapped;
            if (view.selected < view.first_row) view.first_row = view.selected;
            if (view.selected >= view.first_row + UI_LIST_ROWS)
                view.first_row = view.selected - UI_LIST_ROWS + 1;
            if (down & HidNpadButton_B) {
                showMenu(&view, list == List_Zips ? Job_FindZip :
                         list == List_Sources ? Job_ChooseSource :
                         list == List_Backups ? Job_ListBackups : Job_ListReleases);
            } else if (pressed && list == List_Sources) {
                unsigned count = 0;
                const Source* sources = sourcesLoad(&count);
                if (view.selected < count && !sourceSelect(sources[view.selected].name)) {
                    view.title = "The choice was not saved";
                    view.text = "It counts until this app closes. The SD card is full or "
                                "write-protected.";
                    view.button = "OK";
                    view.footer = NULL;
                    view.good = worker.exit_home = worker.new_app = false;
                    view.screen = UiScreen_Result;
                } else {
                    showMenu(&view, Job_Check);
                }
            } else if (pressed && list == List_Backups && !view.selected) {
                if (startWorker(&thread, Job_Backup)) {
                    appletSetAutoSleepDisabled(true);
                    view.footer = NULL;
                    view.screen = UiScreen_Busy;
                }
            } else if (pressed && list == List_Backups) {
                list_row = view.selected;
                offered = Job_Restore;
                if (!askAboutBackup(&view)) showList(&view, list);
            } else if (pressed) {
                list_row = view.selected;
                offered = worker.offer;
                if (list == List_Zips) askAboutZip(&view);
                else askAboutRelease(&view);
            }
        } else if (view.screen == UiScreen_Offer) {
            const bool zip = list == List_Zips;
            if (down & HidNpadButton_AnyLeft) view.selected = 0;
            if (down & HidNpadButton_AnyRight) view.selected = 1;
            if (tapped >= 0) view.selected = (unsigned)tapped;
            g_delete_zip = view.selected == 1;
            const bool cancel = (down & HidNpadButton_B) || (pressed && !zip && view.selected);
            if (cancel && list != List_None) {
                const unsigned first_row = view.first_row;
                showList(&view, list);
                view.first_row = first_row;
                view.selected = list_row;
            } else if (cancel) {
                showMenu(&view, offered == Job_InstallApp ? Job_CheckApp : Job_Check);
            } else if (pressed && startWorker(&thread, offered)) {
                appletSetAutoSleepDisabled(true);
                view.screen = UiScreen_Busy;
            }
        } else if (view.screen == UiScreen_Result && pressed) {
            if (worker.exit_home) {
                // hbmenu could not go on: what it had from the old HEN is gone.
                __nx_applet_exit_mode = 1;
                break;
            }
            if (worker.new_app) {
                // hbmenu's loader opens it once this one has ended.
                char argument[MAX_PATH_LENGTH + 2];
                snprintf(argument, sizeof(argument), "\"%s\"", g_app);
                if (envHasNextLoad()) envSetNextLoad(g_app, argument);
                break;
            }
            readInstalled(installed, sizeof(installed));
            showMenu(&view, 0);
        }

        if (view.screen == UiScreen_Busy) {
            mutexLock(&g_lock);
            const u64 start = g_worker.reload_start;
            if (!g_worker.finished && start &&
                armGetSystemTick() - start > armNsToTicks(RELOAD_SECONDS * 1000000000ull)) {
                strcpy(g_worker.title, "The reload is stuck");
                strcpy(g_worker.text, "kaiHEN did not finish. Restart the console.");
                g_worker.exit_home = g_worker.finished = true;
                g_worker.good = false;
                worker = g_worker;
                // The thread still waits for HEN: leave it.
            } else {
                worker = g_worker;
                if (worker.finished) {
                    mutexUnlock(&g_lock);
                    threadWaitForExit(&thread);
                    threadClose(&thread);
                    mutexLock(&g_lock);
                }
            }
            mutexUnlock(&g_lock);
            view.title = worker.title;
            view.text = worker.text;
            view.fraction = worker.fraction;
            view.locked = worker.locked;
            view.good = worker.good;
            // The lock that ends with the program's exit goes last.
            if (!close || !worker.finished) blockHome(worker.locked && !worker.finished);
            if (worker.locked && !worker.lock_done) {
                mutexLock(&g_lock);
                g_worker.lock_done = true;
                mutexUnlock(&g_lock);
            }
            if (worker.finished) {
                appletSetAutoSleepDisabled(false);
                view.button = worker.offer ? "Download and install" :
                    worker.exit_home ? "Close" : !worker.new_app ? "OK" :
                    envHasNextLoad() ? "Restart app" : "Close";
                view.other = "Not now";
                view.selected = 0;
                view.screen = worker.offer ? UiScreen_Offer : UiScreen_Result;
                offered = worker.offer;
                list = (List)worker.list;
                if (list != List_None) showList(&view, list);
            }
        }

        const Network network = lastNetwork();
        view.google = networkGoogleText(network);
        view.nintendo = networkNintendoText(network);
        view.warning = networkWarns(network);
        view.seconds = (double)armTicksToNs(armGetSystemTick()) / 1e9;
        u32 stride = 0;
        u32* pixels = framebufferBegin(framebuffer, &stride);
        uiDraw(pixels, stride / sizeof(u32), &view);
        framebufferEnd(framebuffer);
    }
    blockHome(false);
    appletUnhook(&focus);
    endCheck();
}

int main(int argc, char** argv) {
    if (!managerPath(argc > 0 ? argv[0] : NULL, g_app, sizeof(g_app))) g_app[0] = '\0';
    // Everything that needs the service manager is opened now: the one that
    // hbmenu got from the old HEN ends with it.
    Service ro = {0};
    g_hen_result = kaihenGetRoSession(&ro);
    if (R_SUCCEEDED(g_hen_result)) g_hen_result = kaihenOpenHomebrewSession(&ro, &g_hen);

    PlFontData text_font = {0}, symbol_font = {0};
    Framebuffer framebuffer = {0};
    if (R_SUCCEEDED(plInitialize(PlServiceType_User))) {
        if (R_SUCCEEDED(plGetSharedFontByType(&text_font, PlSharedFontType_Standard)) &&
            R_SUCCEEDED(plGetSharedFontByType(&symbol_font, PlSharedFontType_NintendoExt)) &&
            uiInitialize(text_font.address, symbol_font.address) &&
            R_SUCCEEDED(framebufferCreate(&framebuffer, nwindowGetDefault(), UI_WIDTH, UI_HEIGHT,
                                          PIXEL_FORMAT_RGBA_8888, 2))) {
            framebufferMakeLinear(&framebuffer);
            runScreen(&framebuffer);
            framebufferClose(&framebuffer);
        }
        plExit();
    }
    if (g_hen.session) svcCloseHandle(g_hen.session);
    return 0;
}
