// SPDX-License-Identifier: GPL-2.0-only
// KaiHEN Manager: updates kaiHEN, and replaces the running HEN without restarting
// the console. It stays open meanwhile, with the HOME Button blocked. When it
// is closed all the same, it finishes an installation, and withdraws a reload
// that has changed nothing yet.
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <switch.h>
#include <kaihen.h>
#include "blacklist.h"
#include "catalog.h"
#include "details.h"
#include "http.h"
#include "known.h"
#include "latest.h"
#include "listed.h"
#include "manager.h"
#include "plugins.h"
#include "sphaira.h"
#include "ui.h"
#include "update.h"

/// How long HEN may take to begin a reload.
#define BEGIN_SECONDS 15
/// After this long without an end, the user gets the HOME Button back.
#define RELOAD_SECONDS 120
/// How long the exit to hbmenu waits for the look for updates to end.
#define CLOSE_SECONDS 3
/// How long the start waits for the answer about a new version of this app.
#define START_SECONDS 4
/// How long HEN may take to start or stop a plugin. It waits for a game that is
/// being started, for the plugin to close, and for the plugin to be ready.
#define PLUGIN_SECONDS 40

/// 1 makes the exit close the whole program, not return to hbmenu.
u32 __nx_applet_exit_mode = 0;

/// What the worker thread tells the screen. Under g_lock.
typedef struct {
    char title[64];
    char text[640 + 160]; ///< The longest one, and LOADER_NOTE.
    float fraction;
    bool locked;      ///< Block the HOME Button, and stay open.
    bool lock_done;   ///< The screen has done that.
    u64 reload_start; ///< The tick when the reload began, or zero.
    bool finished;
    int offer;        ///< Finished, and the user may start this job. Or zero.
    bool careful;     ///< The offer's harmless button is selected.
    int list;         ///< The list to choose from before that. Or zero.
    bool good;
    bool exit_home;   ///< hbmenu's sessions are gone: close the whole program.
    bool new_app;     ///< This app was replaced: open the new one.
} WorkerState;

static Mutex g_lock;
static WorkerState g_worker;
/// The console wants to close the program. Under g_lock.
static bool g_closing;
/// The first ones are the menu's buttons. Job_ListPlugins, Job_ChooseSource and
/// Job_ListBackups need no thread.
static enum {
    Job_Check, Job_ListPlugins, Job_ListReleases, Job_ChooseSource, Job_FindZip, Job_ListBackups,
    Job_Reload, Job_CheckApp, Job_Install, Job_InstallZip, Job_Backup, Job_Restore,
    Job_DeleteBackup, Job_DeleteZip, Job_InstallApp, Job_RunPlugin, Job_DeletePlugin, Job_CheckKnown,
    Job_InstallKnown, Job_LoadInfo, Job_SwitchMenu, Job_ListKnown
} g_job;
typedef enum {
    List_None, List_Releases, List_Sources, List_Zips, List_Backups, List_Plugins, List_Details,
    List_Versions
} List;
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
/// The backup to restore or delete.
static Backup g_backup;
/// The plugin to start, stop or delete, and which of HEN's actions does it.
static Plugin g_plugin;
/// Which Known it belongs to, whose name the user knows it by. Or -1.
static int g_plugin_known = -1;
static HenPluginAction g_plugin_action;
/// Whether Job_SwitchMenu makes Sphaira the homebrew menu, or hbmenu.
static bool g_sphaira_menu;
/// This app's file, or empty, and the release that can replace it.
static char g_app[MAX_PATH_LENGTH];
static ManagerRelease g_app_release;
/// The project that UiScreen_Info is about: a Known, or -1 for a source of kaiHEN.
static struct {
    int known;
    char repository[SOURCE_NAME_SIZE];
    char address[SOURCE_NAME_SIZE + 32]; ///< Of its page on GitHub.
    QrCode code;
    char error[640];
    const char* notes;
} g_info_page;
/// The plugin that the app looks for or installs, and its release.
static Known g_known;
static KnownRelease g_known_release;
/// What Job_ListKnown found about it.
static const KnownRelease* g_known_releases;
static unsigned g_known_count;
/// The latest releases, for the menu. The thread that looks for them beside the
/// menu writes this, then the worker thread, and the screen's thread reads it while
/// neither runs.
static struct {
    char source[SOURCE_NAME_SIZE]; ///< Where to look for kaiHEN.
    UpdateRelease release;
    ManagerRelease app;
    bool release_known, app_known, app_newer;
    bool look_for_release, look_for_app; ///< What this look asks about: the rest is known.
    bool catalog_asked; ///< It was downloaded, which is enough for once.
    bool catalog_new;  ///< The screen's thread has not taken it over yet.
    char catalog[CATALOG_SIZE];
} g_latest;
/// That thread runs. Under g_lock.
static bool g_looking;
/// It has nothing more to find out about this app: g_latest's part about that can be read. Under
/// g_lock.
static bool g_app_looked;
/// It shall end soon. Under g_lock.
static bool g_stop_looking;
/// For the screen's thread: that thread asks about the apps and plugins, and nothing for the menu.
static bool g_look_apps;
/// And their list shall start that.
static bool g_ask_apps;
static Service g_hen;
static Result g_hen_result;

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

/// Whatever starts kaiHEN after a console restart is another program, which can be too old for
/// a new kaiHEN. Then it is too late to update it from the console.
#define LOADER_QUESTION UI_WARN "Check first that your autoloader supports this kaiHEN."
#define LOADER_NOTE UI_WARN "Before you restart the console, check that your autoloader supports " \
    "this kaiHEN. Otherwise it or its plugins may not start."
/// finish adds the second one, whatever came of the reload.
static bool g_loader_note;

static void finish(bool good, bool exit_home, const char* title, const char* text) {
    mutexLock(&g_lock);
    // The screen has already given up on a reload that took too long.
    if (!g_worker.finished) {
        snprintf(g_worker.title, sizeof(g_worker.title), "%s", title);
        snprintf(g_worker.text, sizeof(g_worker.text), "%s%s", text,
                 g_loader_note ? "\n" LOADER_NOTE : "");
        g_worker.good = good;
        g_worker.exit_home = exit_home;
        g_worker.finished = true;
    }
    mutexUnlock(&g_lock);
}

//-----------------------------------------------------------------------------
// The look for updates beside the menu
//-----------------------------------------------------------------------------

static bool isLooking(void) {
    mutexLock(&g_lock);
    const bool result = g_looking;
    mutexUnlock(&g_lock);
    return result;
}

/// Whether that thread still has to find out about this app.
static bool isLookingForApp(void) {
    mutexLock(&g_lock);
    const bool result = g_looking && !g_app_looked;
    mutexUnlock(&g_lock);
    return result;
}

static void stopLooking(void) {
    mutexLock(&g_lock);
    g_stop_looking = true;
    mutexUnlock(&g_lock);
}

static void ignoreProgress(const char* title, const char* text, float fraction) {
    (void)title;
    (void)text;
    (void)fraction;
}

static bool mustStopLooking(void) {
    mutexLock(&g_lock);
    const bool result = g_stop_looking;
    mutexUnlock(&g_lock);
    return result;
}

/// Only asks GitHub. The rest of what an update check needs, such as the chosen
/// source, belongs to the screen's thread. A failure is no news: the console may
/// be offline.
static void lookMain(void* argument) {
    (void)argument;
    static char error[512];
    if (R_SUCCEEDED(socketInitializeDefault())) {
        // First, as the start waits for it.
        if (!mustStopLooking() && g_latest.look_for_app) {
            const UpdateResult result = managerCheck(GITHUB_SERVER, ignoreProgress, &g_latest.app,
                                                     error, sizeof(error));
            g_latest.app_known = result != UpdateResult_Failed;
            g_latest.app_newer = result == UpdateResult_Available;
        }
        mutexLock(&g_lock);
        g_app_looked = true;
        mutexUnlock(&g_lock);
        if (!mustStopLooking() && g_latest.look_for_release)
            g_latest.release_known = updateLatest(GITHUB_SERVER, g_latest.source,
                                                  &g_latest.release, error, sizeof(error));
        if (!mustStopLooking() && !g_latest.catalog_asked)
            g_latest.catalog_asked = g_latest.catalog_new =
                catalogDownload(CATALOG_SERVER, g_latest.catalog, error, sizeof(error));
        socketExit();
    }
    mutexLock(&g_lock);
    g_looking = false;
    mutexUnlock(&g_lock);
}

/// The same for the list of apps and plugins.
static void lookAppsMain(void* argument) {
    (void)argument;
    if (R_SUCCEEDED(socketInitializeDefault())) {
        latestAsk(GITHUB_SERVER, mustStopLooking);
        socketExit();
    }
    mutexLock(&g_lock);
    g_looking = false;
    mutexUnlock(&g_lock);
}

static Thread g_look_thread;
static bool g_look_open;

/// Only while isLooking says no.
static void closeLook(void) {
    if (!g_look_open) return;
    threadWaitForExit(&g_look_thread);
    threadClose(&g_look_thread);
    g_look_open = false;
}

/// What is kept about this app.
static void recallApp(void) {
    g_latest.app_known = latestRecallApp(&g_latest.app);
    g_latest.app_newer = managerIsNewer(g_latest.app.version);
}

/// Closes the thread when it has ended, and takes over what it found. Only for the menu and the
/// lists, while no worker thread runs. False when there was none.
static bool finishLook(void) {
    if (!g_look_open || isLooking()) return false;
    closeLook();
    if (g_latest.catalog_new) catalogUpdate(g_latest.catalog);
    g_latest.catalog_new = false;
    if (g_look_apps) {
        latestFinish();
        g_ask_apps = mustStopLooking(); // The rest.
        g_look_apps = false;
    } else {
        if (g_latest.look_for_release && g_latest.release_known)
            latestRememberHen(&g_latest.release);
        if (g_latest.look_for_app && g_latest.app_known) latestRememberApp(&g_latest.app);
        else if (g_latest.look_for_app) recallApp();
    }
    return true;
}

static void startLookThread(ThreadFunc entry) {
    g_stop_looking = g_app_looked = false;
    g_looking = true;
    g_look_open = R_SUCCEEDED(threadCreate(&g_look_thread, entry, NULL, NULL, 0x20000, 0x2c, -2));
    if (g_look_open && R_SUCCEEDED(threadStart(&g_look_thread))) return;
    if (g_look_open) threadClose(&g_look_thread);
    g_look_open = g_looking = false;
}

/// Whether there is a version of this app that the start asks about.
static bool isAppWanted(void) {
    return g_latest.app_known && g_latest.app_newer && !latestDeclinedApp(g_latest.app.version);
}

/// Only after closeLook. first is for the start, whose question needs the new version's file and
/// notes, which are not kept.
static void startLook(const char* source, bool first) {
    snprintf(g_latest.source, sizeof(g_latest.source), "%s", source);
    g_latest.release_known = latestRecallHen(source, &g_latest.release);
    g_latest.look_for_release = !g_latest.release_known;
    if (!g_latest.app_known) recallApp();
    g_latest.look_for_app = !g_latest.app_known || (first && isAppWanted());
    // finishLook goes back to what is kept when no answer comes.
    if (g_latest.look_for_app) g_latest.app_known = false;
    startLookThread(lookMain);
}

/// The same for the installed apps and plugins that nothing is known about yet.
static void startAppsLook(void) {
    g_ask_apps = false;
    if (!latestPrepare(knownLoad())) return;
    startLookThread(lookAppsMain);
    g_look_apps = g_look_open;
}

/// Before the program ends. hbmenu takes its memory back, so when the thread takes
/// too long, the whole program closes instead.
static void endLook(void) {
    stopLooking();
    for (int i = 0; !__nx_applet_exit_mode && isLooking() && i < CLOSE_SECONDS * 100; i++)
        svcSleepThread(10000000);
    if (isLooking()) __nx_applet_exit_mode = 1;
    else closeLook();
}

/// For the worker thread, about a kaiHEN that needs a restart. Reads the lists
/// again: the console can have downloaded one meanwhile.
static const char* restartAdvice(void) {
    static Blacklist blacklist;
    static char text[256];
    blacklistCheck(&blacklist);
    blacklistAdvice(&blacklist, text, sizeof(text));
    return text;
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

/// Then the list is shown again, without it.
static void deleteBackup(void) {
    showProgress("Deleting the backup", g_backup.folder, -1);
    if (backupDelete(g_backup.folder))
        offer(Job_DeleteBackup, List_Backups, "", "");
    else
        finish(false, false, "The backup was not deleted",
               "The SD card may be write-protected or damaged.");
}

/// A HenPluginState, or -1 when the running HEN cannot start and stop plugins: only
/// newer ones can.
static int pluginState(const char* name) {
    HenPluginName plugin = {0};
    HenPluginProcess process = {0};
    snprintf(plugin.name, sizeof(plugin.name), "%s", name);
    if (R_FAILED(g_hen_result) || R_FAILED(henGetPluginProcess(&g_hen, &plugin, &process)))
        return -1;
    return (int)process.state;
}

static bool pluginRuns(int state) {
    return state == HenPluginState_Running || state == HenPluginState_Closing;
}

/// Whether the running kaiHEN can start and stop plugins. There is no plugin
/// management for older ones.
static bool pluginsWork(void) {
    return pluginState("a") >= 0;
}

/// How much memory plugins can still get, in MB, or negative. The system's programs share it with
/// them, and this app does not. So the kernel is asked about one of those: kaiHEN has the file
/// system's.
static double freeMemory(void) {
    Handle process = INVALID_HANDLE;
    u64 total = 0, used = 0;
    if (R_FAILED(g_hen_result) || R_FAILED(henGetFilesystemProcess(&g_hen, &process))) return -1;
    const bool known = R_SUCCEEDED(svcGetInfo(&total, InfoType_TotalMemorySize, process, 0)) &&
        R_SUCCEEDED(svcGetInfo(&used, InfoType_UsedMemorySize, process, 0));
    svcCloseHandle(process);
    return known && used <= total ? (double)(total - used) / 0x100000 : -1;
}

static const char* pluginTitle(void) {
    return g_plugin_known >= 0 ? knownPlugin((Known)g_plugin_known)->title : g_plugin.name;
}

/// Lets HEN start or stop g_plugin, and waits for the end.
static Result runPluginAction(HenPluginAction action, HenPluginActionStatus* status) {
    HenPluginName plugin = {0};
    snprintf(plugin.name, sizeof(plugin.name), "%s", g_plugin.name);
    memset(status, 0, sizeof(*status));
    Result rc = henRunPluginAction(&g_hen, &plugin, action);
    const u64 deadline = armGetSystemTick() + armNsToTicks(PLUGIN_SECONDS * 1000000000ull);
    while (R_SUCCEEDED(rc)) {
        rc = henGetPluginActionStatus(&g_hen, status);
        if (R_FAILED(rc)) break;
        if (status->phase == HenPluginActionPhase_Finished) return status->result;
        if (armGetSystemTick() > deadline) return KAIHEN_RESULT_PLUGIN_BUSY;
        svcSleepThread(50000000);
    }
    return rc;
}

/// Why HEN did not do it, for the user.
static void describePluginError(Result rc, u32 stage, char* text, size_t size) {
    const char* reason = NULL;
    switch (rc) {
    case KAIHEN_RESULT_BAD_PLUGIN_FILE:
        reason = "Its file is not a complete plugin. Copy it to the SD card again.";
        break;
    case KAIHEN_RESULT_PLUGIN_EXITED:
        reason = "It ended at once. It may not work with this kaiHEN or this firmware.";
        break;
    case KAIHEN_RESULT_PLUGIN_BUSY:
    case MAKERESULT(Module_Libnx, LibnxError_NotInitialized):
        reason = "kaiHEN is busy with something else, such as another plugin or a game that is "
                 "starting. Try again in a moment.";
        break;
    case KAIHEN_RESULT_PLUGIN_UNKNOWN:
        reason = "kaiHEN cannot tell which of the running programs it is. Restart the console "
                 "first.";
        break;
    case KAIHEN_RESULT_PLUGIN_STILL_RUNNING:
        reason = "It was asked to close, and still runs after 5 seconds.";
        break;
    case MAKERESULT(Module_Libnx, LibnxError_OutOfMemory):
        reason = "Too many plugins run already. Stop another one first.";
        break;
    }
    if (reason) snprintf(text, size, "%s", reason);
    else snprintf(text, size, "kaiHEN reported 0x%x in step %u.", rc, stage);
}

static void runPlugin(void) {
    const bool stops = g_plugin_action == HenPluginAction_Stop ||
        g_plugin_action == HenPluginAction_ForceStop;
    showProgress(stops ? "Stopping the plugin" : g_plugin_action == HenPluginAction_Start
                 ? "Starting the plugin" : "Restarting the plugin", pluginTitle(), -1);
    HenPluginActionStatus status;
    const Result rc = runPluginAction(g_plugin_action, &status);
    char title[64], text[320];
    if (rc == KAIHEN_RESULT_PLUGIN_STILL_RUNNING && g_plugin_action != HenPluginAction_ForceStop &&
        g_plugin_action != HenPluginAction_ForceRestart) {
        g_plugin_action = stops ? HenPluginAction_ForceStop : HenPluginAction_ForceRestart;
        snprintf(title, sizeof(title), "%.40s is still closing", pluginTitle());
        offer(Job_RunPlugin, List_None, title, "It was asked to close, and still runs after 5 "
              "seconds. It may need more time.\nEnding it at once can leave something that it "
              "changed, until the console restarts.");
    } else if (R_SUCCEEDED(rc) && status.outcome == HenPluginOutcome_NotReady) {
        finish(true, false, "The plugin runs", "But it did not say within 5 seconds that it is "
               "ready. It may need more time, or not work.");
    } else if (R_SUCCEEDED(rc) || rc == MAKERESULT(Module_Libnx, LibnxError_NotFound) ||
               rc == MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized)) {
        // The last two: it had ended, or been started, by itself. The list shows it.
        offer(Job_RunPlugin, List_Plugins, "", "");
    } else {
        describePluginError(rc, status.stage, text, sizeof(text));
        finish(false, false, stops ? "The plugin was not stopped" : "The plugin was not started",
               text);
    }
}

/// Then the list is shown again, without it.
static void deletePlugin(void) {
    char title[96];
    showProgress("Deleting", pluginTitle(), -1);
    snprintf(title, sizeof(title), "%s was not deleted", pluginTitle());
    char text[320];
    if (g_plugin_known == (int)KNOWN_SPHAIRA && sphairaIsMenu() &&
        !sphairaSetMenu(false, showProgress, lockHome, text, sizeof(text))) {
        finish(false, false, title, text);
        return;
    }
    // An app has no plugin.
    const int state = g_plugin.name[0] ? pluginState(g_plugin.name) : -1;
    if (state == HenPluginState_Running || state == HenPluginState_Closing) {
        HenPluginActionStatus status;
        const Result rc = runPluginAction(HenPluginAction_Stop, &status);
        if (R_FAILED(rc) && rc != MAKERESULT(Module_Libnx, LibnxError_NotFound)) {
            char reason[256];
            describePluginError(rc, status.stage, reason, sizeof(reason));
            snprintf(text, sizeof(text), "It could not be stopped first.\n%s", reason);
            finish(false, false, title, text);
            return;
        }
    }
    if (g_plugin_known >= 0 ? knownDelete((Known)g_plugin_known) : listedDelete(g_plugin.name))
        offer(Job_DeletePlugin, List_Plugins, "", "");
    else
        finish(false, false, title,
               "Some of its files are still there. The SD card may be write-protected or damaged.");
}

/// After an installation: reloads into it, or asks for a restart.
static void finishInstalled(void) {
    char text[640];
    const char* done = g_job == Job_Restore ? "restored" : "installed";
    const char* menu = g_info.other_menu ? "Your own menu, " HBMENU_FILE ", stays as it was.\n" : "";
    // A backup is of a kaiHEN that did start.
    g_loader_note = g_job != Job_Restore;
    if (g_info.no_reload) {
        snprintf(text, sizeof(text), "kaiHEN %s was %s.\n%s%s%s", g_info.version, done, menu,
                 g_info.zip_left ? "The zip could not be deleted.\n" : "", restartAdvice());
        finish(true, false, "Restart needed", text);
        return;
    }
    snprintf(text, sizeof(text), "kaiHEN %s was %s.\n%s%s", g_info.version, done, menu,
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

/// Then the list is shown again, without it.
static void deleteZip(void) {
    showProgress("Deleting the zip", g_zips[g_zip].name, -1);
    if (!updateDeleteZip(&g_zips[g_zip])) {
        finish(false, false, "The zip was not deleted",
               "The SD card may be write-protected or damaged.");
        return;
    }
    g_zips = updateFindZips(showProgress, &g_zip_count);
    if (g_zip_count)
        offer(Job_DeleteZip, List_Zips, "", "");
    else
        finish(true, false, "The zip was deleted", "The SD card has no other kaiHEN zip.");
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
        snprintf(change, sizeof(change), "It replaces kaiHEN %s from %s.", installed, source);
    else if (g_release.older)
        snprintf(change, sizeof(change), "It is older than the installed version.");
    else if (g_release.installed || g_release.same_version)
        snprintf(change, sizeof(change), "This version is installed already.");
    snprintf(text, size, "From %s, %.1f MB. %s\n"
             "kaiHEN and hbmenu are backed up, then replaced. All plugins will be restarted.\n"
             "If it has no hot reload, the console must be restarted too.\n" LOADER_QUESTION,
             g_release.source, g_release.megabytes, change);
}

static void checkForUpdate(void) {
    char text[640];
    const UpdateResult result = updateCheck(GITHUB_SERVER, showProgress, &g_release, &g_info);
    if (result != UpdateResult_Failed) {
        g_latest.release = g_release;
        g_latest.release_known = true;
        latestRememberHen(&g_release);
    }
    switch (result) {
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

/// The question about g_app_release.
static void describeApp(char* title, size_t title_size, char* text, size_t size) {
    snprintf(title, title_size, "KaiHEN Manager %s is available", g_app_release.version);
    snprintf(text, size, "You have %s. The new one has %.1f MB.\n"
             "Recommended: the latest version works best with new kaiHEN and app releases.\n"
             "It replaces only this app. kaiHEN stays as it is.", managerVersion(),
             (double)g_app_release.file.size / 1e6);
}

static void checkForApp(void) {
    char title[64], text[640];
    if (!g_app[0]) {
        finish(false, false, "The check failed", "This app's own file was not found on the SD "
               "card. Put it in /switch.");
        return;
    }
    const UpdateResult result = managerCheck(GITHUB_SERVER, showProgress, &g_app_release, text,
                                             sizeof(text));
    if (result != UpdateResult_Failed) {
        g_latest.app = g_app_release;
        g_latest.app_known = true;
        g_latest.app_newer = result == UpdateResult_Available;
        latestRememberApp(&g_app_release);
    }
    switch (result) {
    case UpdateResult_Available:
        describeApp(title, sizeof(title), text, sizeof(text));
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

/// Whether Ultrahand was made for this kaiHEN, as its README says. The text says why not.
static bool ultrahandFits(char* text, size_t size) {
    char kaihen[64];
    text[0] = '\0';
    if (updateIsNumbered()) return true;
    updateInstalledVersion(kaihen, sizeof(kaihen));
    snprintf(text, size, "It is made for kaiHEN 1.0.0 or newer. You have %.32s: it may not "
             "work.", kaihen);
    return false;
}

static UpdateResult checkKnown(Known known, char* error, size_t error_size) {
    const UpdateResult result = knownCheck(GITHUB_SERVER, known, showProgress, &g_known_release,
                                           error, error_size);
    if (result != UpdateResult_Failed) latestRemember(known, &g_known_release);
    return result;
}

/// What the question about installing g_known_release says. Returns whether nothing speaks
/// against it.
static bool describeKnown(char* text, size_t size) {
    const KnownPlugin* plugin = knownPlugin(g_known);
    char installed[KNOWN_VERSION_SIZE], warning[240], what[160];
    const bool update = knownInstalled(g_known, installed);
    snprintf(warning, sizeof(warning), "%s", plugin->warning);
    const bool fits = g_known == KNOWN_ULTRAHAND ? ultrahandFits(warning, sizeof(warning))
        : update || !warning[0];
    snprintf(what, sizeof(what), "%s, by %s.", plugin->about, plugin->author);
    const char* change = knownIsNewer(g_known, g_known_release.version, g_known_release.published,
                                      g_known_release.file.sha256) ? "" :
        knownIsInstalled(g_known, &g_known_release) ? "\nThis version is installed already." :
        knownInstalledProblem(g_known)
        ? "\nIt is older than the installed version, which has a known problem."
        : "\nIt is older than the installed version.";
    const char* problem = knownProblem(g_known, g_known_release.version);
    snprintf(text, size, "%s %.1f MB%s.%s%s%s%s%s%s", update ? plugin->stays : what,
             (double)g_known_release.file.size / 1e6,
             g_known_release.prerelease ? ", a prerelease" : "", change,
             *warning ? "\n" UI_WARN : "", warning,
             problem ? "\n" UI_WARN "Known problem: " : "", problem ? problem : "",
             problem ? "." : "");
    return fits && !problem;
}

static void checkForKnown(void) {
    const KnownPlugin* plugin = knownPlugin(g_known);
    char installed[KNOWN_VERSION_SIZE], title[96], text[640];
    switch (checkKnown(g_known, text, sizeof(text))) {
    case UpdateResult_Available: {
        // Instead of one with a known problem, it can also be an older one.
        const bool newer = knownInstalled(g_known, installed) &&
            knownIsNewer(g_known, g_known_release.version, g_known_release.published,
                         g_known_release.file.sha256);
        snprintf(title, sizeof(title), newer ? "%s %s is available" : "Install %s %s?",
                 plugin->title, g_known_release.version);
        const bool fits = describeKnown(text, sizeof(text));
        mutexLock(&g_lock);
        g_worker.careful = !fits;
        mutexUnlock(&g_lock);
        offer(Job_InstallKnown, List_None, title, text);
        break;
    }
    case UpdateResult_Current:
        snprintf(title, sizeof(title), "%s is up to date", plugin->title);
        knownInstalled(g_known, installed);
        snprintf(text, sizeof(text), "The latest version is %s.", g_known_release.version);
        if (strcmp(installed, g_known_release.version))
            snprintf(text, sizeof(text), "You have %s. The latest release is %s.", installed,
                     g_known_release.version);
        if (g_known_release.skipped[0] && knownIsInstalled(g_known, &g_known_release))
            snprintf(text, sizeof(text), "You have %s. %s is newer, but has a known problem.",
                     installed, g_known_release.skipped);
        finish(true, false, title, text);
        break;
    default:
        finish(false, false, "The check failed", text);
        break;
    }
}

/// The latest release's notes. Without them, the page still has the code.
static void listKnown(void) {
    char error[512];
    g_known_releases = knownReleases(GITHUB_SERVER, g_known, showProgress, &g_known_count, error,
                                     sizeof(error));
    if (!g_known_releases) {
        finish(false, false, "The check failed", error);
        return;
    }
    for (unsigned i = 0; i < g_known_count; i++)
        if (g_known_releases[i].latest) latestRemember(g_known, &g_known_releases[i]);
    offer(Job_InstallKnown, List_Versions, "", "");
}

static void loadInfo(void) {
    const char* name = g_info_page.repository;
    const int known = g_info_page.known;
    const char *version = g_release.version, *notes = g_release.notes;
    char text[256], error[512] = "";
    bool found;
    if (known >= 0) {
        found = checkKnown((Known)known, error, sizeof(error)) != UpdateResult_Failed;
        version = g_known_release.version;
        notes = g_known_release.notes;
    } else {
        showProgress("Looking for the latest release", name, -1);
        found = updateLatest(GITHUB_SERVER, name, &g_release, error, sizeof(error));
    }
    snprintf(g_info_page.address, sizeof(g_info_page.address), "https://github.com/%s", name);
    qrMake(g_info_page.address, &g_info_page.code);
    if (found) {
        snprintf(text, sizeof(text), "The latest release%s is %s%s.\nScan the code for the full "
                 "page.", known >= 0 ? " for Switch 2" : "", version,
                 known >= 0 && g_known_release.prerelease ? ", a prerelease" : "");
        if (known >= 0 && g_known_release.skipped[0])
            snprintf(text, sizeof(text), "These are the notes of %s. %s is newer, but has a known "
                     "problem.\nScan the code for the full page.", version, g_known_release.skipped);
        g_info_page.notes = *notes ? notes : "There are no notes for this release.";
    } else {
        snprintf(text, sizeof(text), "Scan the code for the full page.");
        snprintf(g_info_page.error, sizeof(g_info_page.error), "The release notes could not be "
                 "loaded.\n%s", error);
        g_info_page.notes = g_info_page.error;
    }
    offer(Job_LoadInfo, List_None, known >= 0 ? knownPlugin((Known)known)->title : name, text);
}

/// What it means that Sphaira becomes the homebrew menu. Without a menu that starts, nobody
/// can open this app either.
static const char* menuAdvice(void) {
    return sphairaWasOpened()
        ? "It opens in place of hbmenu. Its switch brings hbmenu back."
        : "It opens in place of hbmenu. Its switch brings hbmenu back.\n"
          "You have not opened it yet. Try it first: if it does not start, you need a computer to "
          "get hbmenu back.";
}

static void switchMenu(void) {
    char text[320];
    showProgress("Changing the homebrew menu", "", -1);
    if (!sphairaSetMenu(g_sphaira_menu, showProgress, lockHome, text, sizeof(text)))
        finish(false, false, "The menu was not changed", text);
    else if (g_sphaira_menu)
        finish(true, false, "Sphaira is your homebrew menu", "");
    else
        offer(Job_SwitchMenu, List_Plugins, "", "");
}

/// Then starts it, but not one that the user has stopped.
static void installKnown(void) {
    const KnownPlugin* plugin = knownPlugin(g_known);
    char installed[KNOWN_VERSION_SIZE], title[96], text[640], reason[256];
    const bool update = knownInstalled(g_known, installed);
    if (!knownInstall(g_known, &g_known_release, showProgress, lockHome, text, sizeof(text))) {
        finish(false, false, "The installation failed", text);
        return;
    }
    snprintf(title, sizeof(title), "%s %s was installed", plugin->title, g_known_release.version);
    if (plugin->app && (g_known != KNOWN_SPHAIRA || update || sphairaIsMenu())) {
        snprintf(text, sizeof(text), "%s%s", plugin->use, *plugin->use ? "." : "");
        finish(true, false, title, text);
        return;
    }
    if (plugin->app) {
        g_sphaira_menu = true;
        mutexLock(&g_lock);
        g_worker.careful = !sphairaWasOpened();
        mutexUnlock(&g_lock);
        snprintf(text, sizeof(text), "Make it your homebrew menu?\n%s", menuAdvice());
        offer(Job_SwitchMenu, List_None, title, text);
        return;
    }
    const int state = pluginState(plugin->plugin);
    const bool runs = pluginRuns(state);
    if (state == HenPluginState_Unknown) {
        finish(true, false, title, updateCanReload()
               ? "To use it, choose Reload kaiHEN in the menu."
               : "It starts when the console has restarted and kaiHEN runs again.");
        return;
    }
    if (!runs && update) {
        finish(true, false, title, "It does not run now.");
        return;
    }
    HenPluginActionStatus status;
    snprintf(g_plugin.name, sizeof(g_plugin.name), "%s", plugin->plugin);
    g_plugin_known = (int)g_known;
    showProgress(runs ? "Restarting the plugin" : "Starting the plugin", pluginTitle(), -1);
    const Result rc = runPluginAction(runs ? HenPluginAction_Restart : HenPluginAction_Start,
                                      &status);
    if (R_SUCCEEDED(rc) || rc == MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized)) {
        snprintf(text, sizeof(text), "It runs now.\n%s%s", plugin->use, *plugin->use ? "." : "");
        finish(true, false, title, text);
        return;
    }
    describePluginError(rc, status.stage, reason, sizeof(reason));
    snprintf(text, sizeof(text), "But it did not start.\n%s", reason);
    finish(false, false, title, text);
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
    // Sockets are for one thread at a time, and none may be open during a reload.
    stopLooking();
    if (isLooking()) showProgress("Finishing the check for updates", "", -1);
    while (isLooking()) svcSleepThread(10000000);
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
    if (g_job == Job_DeleteBackup) {
        deleteBackup();
        return;
    }
    if (g_job == Job_DeleteZip) {
        deleteZip();
        return;
    }
    if (g_job == Job_SwitchMenu) {
        switchMenu();
        return;
    }
    if (g_job == Job_RunPlugin) {
        runPlugin();
        return;
    }
    if (g_job == Job_DeletePlugin) {
        deletePlugin();
        return;
    }
    const Result rc = socketInitializeDefault();
    if (R_FAILED(rc)) {
        char text[320];
        snprintf(text, sizeof(text), "The network is not available (0x%x)." HTTP_BEFORE_ONLINE, rc);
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
    else if (g_job == Job_CheckKnown)
        checkForKnown();
    else if (g_job == Job_InstallKnown)
        installKnown();
    else if (g_job == Job_LoadInfo)
        loadInfo();
    else if (g_job == Job_ListKnown)
        listKnown();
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
    g_loader_note = false;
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
        snprintf(rows[i].text, sizeof(rows[i].text), "%s%s", sources[i].official
                 ? "The official kaiHEN" : sources[i].added
                 ? "A fork that you added" : sources[i].about[0] ? "A fork: "
                 : "A fork, by other people than the official kaiHEN", sources[i].about);
        rows[i].controls = 1u << UiControl_Choose | 1u << UiControl_Info;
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

/// The rows of the list on the screen, or behind the screen.
static UiRow g_rows[MAX_ROWS];

/// What is in the rows of the Plugins screen: which Known, or -1, and the plugin when it is
/// installed, else null. The states are HenPluginState, or -1.
static int g_row_known[MAX_ROWS];
static const Plugin* g_row_plugins[MAX_ROWS];
static int g_row_states[MAX_ROWS];
/// The plugin whose row was used last.
static char g_list_plugin[PLUGIN_NAME_SIZE];
/// The screen about g_known, which Info opens, and where the list was before.
static struct {
    bool open;
    unsigned row, first_row;
    unsigned version; ///< The chosen one of List_Versions, which opens from it.
    Details shown;
} g_details;

static void fillPlugin(UiRow* row, const Plugin* plugin, int state) {
    if (!row->title[0]) {
        snprintf(row->title, sizeof(row->title), "%s", plugin->name);
        snprintf(row->note, sizeof(row->note), "%s", plugin->version);
    }
    snprintf(row->mark, sizeof(row->mark), "%s", state == HenPluginState_Running ? "Running" :
             state == HenPluginState_Closing ? "Closing" : "");
    // Start, stop and restart only with a kaiHEN that can. A plugin whose file it no
    // longer finds can still be stopped.
    row->runs = pluginRuns(state);
    row->on = plugin->automatic;
    row->controls |= 1u << UiControl_Delete;
    if (plugin->complete) row->controls |= 1u << UiControl_Switch;
    if (row->runs || (state == HenPluginState_Stopped && plugin->startable))
        row->controls |= 1u << UiControl_Run;
    if (row->runs && plugin->startable) row->controls |= 1u << UiControl_Restart;
    char* text = row->text;
    const size_t size = sizeof(row->text);
    if (!plugin->complete) {
        snprintf(text, size, "Not complete: there is no %s.nso in its folder", plugin->name);
    } else if (state == HenPluginState_Unknown) {
        snprintf(text, size, "%.1f MB. May run: kaiHEN cannot tell until the console restarts",
                 plugin->megabytes);
    } else if (plugin->problem[0] && !pluginRuns(state)) {
        snprintf(text, size, "Did not start: %s", plugin->problem);
    } else if (state == HenPluginState_Stopped && !plugin->startable && !plugin->for_games) {
        snprintf(text, size, "%.1f MB. Starts only with automatic start on",
                 plugin->megabytes);
    } else if (!text[0]) {
        snprintf(text, size, "%.1f MB%s", plugin->megabytes, plugin->for_games
                 ? ", works inside games" : "");
    }
}

/// The row of one that the app can install.
static void fillKnown(UiRow* rows, unsigned at, Known known, bool installed, const char* version) {
    const KnownPlugin* plugin = knownPlugin(known);
    UiRow* row = &rows[at];
    snprintf(row->title, sizeof(row->title), "%s", plugin->title);
    snprintf(row->note, sizeof(row->note), "%s", version);
    snprintf(row->text, sizeof(row->text), "%s", installed ? plugin->line :
             known == KNOWN_SPHAIRA && sphairaIsMenu() ? "Your homebrew menu. Its app is missing"
             : plugin->about);
    snprintf(row->button, sizeof(row->button), installed ? "Update" : "Install");
    row->controls = 1u << UiControl_Info | 1u << UiControl_Update;
    const char* latest = "";
    const UpdateResult result = latestResult(known, version, &latest);
    row->update = installed && result == UpdateResult_Available;
    row->latest = installed && result == UpdateResult_Current;
    if (row->update) snprintf(row->text, sizeof(row->text), "%s is available", latest);
    const char* problem = knownInstalledProblem(known);
    row->warns = problem;
    if (problem && row->update)
        snprintf(row->text, sizeof(row->text), "Known problem. %s is available", latest);
    else if (problem)
        snprintf(row->text, sizeof(row->text), "Known problem: %s", problem);
    if (installed && plugin->app) row->controls |= 1u << UiControl_Delete;
    row->opens = installed && plugin->app && envHasNextLoad();
    if (row->opens) row->controls |= 1u << UiControl_Run;
    if (installed && known == KNOWN_SPHAIRA) {
        row->controls |= 1u << UiControl_Switch;
        row->on = sphairaIsMenu();
    }
    g_row_known[at] = (int)known;
    g_row_plugins[at] = NULL;
    g_row_states[at] = -1;
}

/// First what this app installs: the apps, then those with a plugin, which has no other row
/// then. The user's other plugins are the second part.
static unsigned fillPlugins(UiRow* rows) {
    unsigned plugin_count = 0;
    const Plugin* plugins = pluginsLoad(&plugin_count);
    const unsigned known_count = knownLoad();
    unsigned count = 0;
    bool installed[MAX_KNOWN] = {false}; // In the rows' order.
    for (unsigned i = 0; i < 2 * known_count; i++) {
        const Known known = i % known_count;
        if (knownPlugin(known)->app != (i < known_count)) continue;
        char version[KNOWN_VERSION_SIZE];
        installed[count] = knownInstalled(known, version);
        fillKnown(rows, count, known, installed[count], version);
        count++;
    }
    for (unsigned i = 0; i < plugin_count; i++) {
        unsigned row = 0;
        while (row < known_count && !(installed[row] &&
               !strcasecmp(plugins[i].name, knownPlugin((Known)g_row_known[row])->plugin))) row++;
        if (row == known_count) {
            if (count == MAX_ROWS) continue;
            row = count++;
            g_row_known[row] = -1;
            if (row == known_count) rows[row].section = "Other plugins";
        } else if (g_row_known[row] != (int)KNOWN_ULTRAHAND && !rows[row].note[0]) {
            // One that the user copied there can still say its version itself.
            snprintf(rows[row].note, sizeof(rows[row].note), "%s", plugins[i].version);
        }
        g_row_plugins[row] = &plugins[i];
        g_row_states[row] = pluginState(plugins[i].name);
        fillPlugin(&rows[row], &plugins[i], g_row_states[row]);
    }
    return count;
}

/// A plugin can also end by itself, even a moment after it has started.
static bool statesChanged(unsigned count) {
    for (unsigned i = 0; i < count; i++)
        if (g_row_plugins[i] && pluginState(g_row_plugins[i]->name) != g_row_states[i]) return true;
    return false;
}

static unsigned fillVersions(UiRow* rows) {
    for (unsigned i = 0; i < g_known_count; i++) {
        const KnownRelease* release = &g_known_releases[i];
        const bool installed = knownIsInstalled(g_known, release);
        const char* problem = knownProblem(g_known, release->version);
        const char* kind = problem ? "Known problem" : release->skipped[0] ? "Recommended" :
            release->latest ? "Latest" : release->prerelease ? "Prerelease" : "";
        snprintf(rows[i].title, sizeof(rows[i].title), "%.40s %.31s", knownPlugin(g_known)->title,
                 release->version);
        snprintf(rows[i].mark, sizeof(rows[i].mark), "%s%s%s", kind,
                 *kind && installed ? ", " : "", installed ? "Installed" : "");
        snprintf(rows[i].note, sizeof(rows[i].note), "%.1f MB    %.10s",
                 (double)release->file.size / 1e6, release->published);
        snprintf(rows[i].text, sizeof(rows[i].text), "%s", problem ? problem : release->file.name);
        rows[i].warns = problem;
    }
    return g_known_count;
}

/// The free memory, what is known about updates, and what the list is not for. A failure is no news.
static const char* pluginsFooter(const UiRow* rows, unsigned count) {
    static char text[200];
    char memory[40] = "", news[48] = "";
    const double megabytes = freeMemory();
    if (megabytes >= 0) snprintf(memory, sizeof(memory), "Free memory: %.1f MB\n", megabytes);
    unsigned updates = 0;
    for (unsigned i = 0; i < count; i++) updates += rows[i].update;
    if (g_look_apps && isLooking()) strcpy(news, "Checking for updates. ");
    else if (updates == 1) strcpy(news, "1 update is available. ");
    else if (updates) snprintf(news, sizeof(news), "%u updates are available. ", updates);
    snprintf(text, sizeof(text), "%s%sOther plugins go into " PLUGINS_FOLDER, memory, news);
    return text;
}

/// The plugin that the next question and job are about. For an app it has no name.
static void choosePlugin(unsigned row) {
    if (g_row_plugins[row]) g_plugin = *g_row_plugins[row];
    else memset(&g_plugin, 0, sizeof(g_plugin));
    g_plugin_known = g_row_known[row];
}

/// The project that the page is about. known is -1 for a source of kaiHEN.
static void chooseInfo(int known, const char* repository) {
    g_info_page.known = known;
    snprintf(g_info_page.repository, sizeof(g_info_page.repository), "%s", repository);
}

/// Selects a row of the list on the screen, or the last one when there are fewer.
static void selectRow(UiView* view, unsigned row) {
    view->selected = row < view->row_count ? row : view->row_count - 1;
    view->control = uiControlMove(&view->rows[view->selected], view->control, 0);
    view->first_row = view->selected < UI_LIST_ROWS ? 0 : view->selected - UI_LIST_ROWS + 1;
}

/// Shows a list from its top. For the sources, the chosen one is selected.
static void showList(UiView* view, List list) {
    UiRow* const rows = g_rows;
    static char title[96];
    memset(g_rows, 0, sizeof(g_rows));
    view->selected = view->fact_count = 0;
    view->footer = NULL;
    view->rows = rows;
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
        view->footer = "If kaiHEN no longer starts, use a computer: see README.txt in "
            BACKUPS_FOLDER;
    } else if (list == List_Plugins) {
        view->row_count = fillPlugins(rows);
        snprintf(title, sizeof(title), "Apps and plugins managed by KaiHEN Manager");
        view->footer = pluginsFooter(rows, view->row_count);
    } else if (list == List_Details) {
        knownLoad(); // Sphaira may be the menu now, or no longer.
        detailsFill(g_known, &g_details.shown);
        view->facts = g_details.shown.facts;
        view->fact_count = g_details.shown.fact_count;
        view->rows = g_details.shown.rows;
        view->row_count = g_details.shown.row_count;
        snprintf(title, sizeof(title), "%s", knownPlugin(g_known)->title);
    } else if (list == List_Versions) {
        view->row_count = fillVersions(rows);
        snprintf(title, sizeof(title), "Releases of %s", knownPlugin(g_known)->title);
    } else {
        view->row_count = fillZips(rows);
        snprintf(title, sizeof(title), "Choose a version to install");
    }
    selectRow(view, view->selected);
    view->title = title;
    view->screen = UiScreen_List;
}

/// The name for kaiHEN of the plugin in a row.
static const char* rowPlugin(unsigned row) {
    return g_row_plugins[row] ? g_row_plugins[row]->name
        : knownPlugin((Known)g_row_known[row])->plugin;
}

/// Shows the plugins again, scrolled as before. The same plugin is selected, which has another
/// row when the catalog has come meanwhile.
static void showPlugins(UiView* view, unsigned row) {
    unsigned first_row = view->first_row;
    showList(view, List_Plugins);
    const bool same = row < view->row_count && !strcasecmp(rowPlugin(row), g_list_plugin);
    for (unsigned i = 0; !same && i < view->row_count; i++)
        if (!strcasecmp(rowPlugin(i), g_list_plugin)) row = i;
    selectRow(view, row);
    const unsigned last = view->row_count > UI_LIST_ROWS ? view->row_count - UI_LIST_ROWS : 0;
    if (first_row > last) first_row = last;
    if (first_row <= view->selected && view->selected - first_row < UI_LIST_ROWS)
        view->first_row = first_row;
}

/// Shows another list again, scrolled as before.
static void showAgain(UiView* view, List list, unsigned row) {
    const unsigned first_row = view->first_row;
    showList(view, list);
    view->first_row = first_row;
    view->selected = row;
}

/// The list of apps and plugins again, or the screen that Info has opened from it.
static List showApps(UiView* view, unsigned row) {
    if (!g_details.open) {
        showPlugins(view, row);
        return List_Plugins;
    }
    showList(view, List_Details);
    selectRow(view, g_details.row);
    return List_Details;
}

/// Moves between the controls of the selected row. Returns whether one was pressed: a
/// touch beside them only selects the row.
static bool pressControl(UiView* view, u64 down, int tapped) {
    view->control = uiControlMove(&view->rows[view->selected], view->control,
        !!(down & HidNpadButton_AnyRight) - !!(down & HidNpadButton_AnyLeft));
    if (tapped >= 0) view->control = (unsigned)tapped;
    return (down & HidNpadButton_A) || tapped >= 0;
}

/// Says in the menu what is known about updates.
static void showLatest(UiView* view) {
    static char update[128], app[96];
    view->update = view->app_update = NULL;
    view->update_ready = view->app_update_ready = false;
    // What that thread asks about belongs to it.
    const bool looking = isLooking() && !g_look_apps;
    if (looking && g_latest.look_for_release) {
        view->update = "Checking for an update";
    } else if (g_latest.release_known && sourceSame(g_latest.release.source, view->source)) {
        view->update_ready = updateCompare(&g_latest.release) == UpdateResult_Available;
        if (view->update_ready)
            snprintf(update, sizeof(update), "kaiHEN %.48s is available", g_latest.release.version);
        else
            snprintf(update, sizeof(update), "Up to date with %.48s", view->source);
        view->update = update;
    }
    if (looking && g_latest.look_for_app && isLookingForApp()) {
        view->app_update = "Checking for an update";
    } else if (g_latest.app_known) {
        view->app_update_ready = g_latest.app_newer;
        snprintf(app, sizeof(app), view->app_update_ready ? "KaiHEN Manager %s is available"
                 : "KaiHEN Manager %s is up to date",
                 view->app_update_ready ? g_latest.app.version : managerVersion());
        view->app_update = app;
    }
}

/// Whether the menu says all there is to say. Only while isLooking says no.
static bool latestKnown(const UiView* view) {
    return g_latest.app_known && g_latest.release_known &&
        sourceSame(g_latest.release.source, view->source);
}

/// For a question, the release's notes, or "".
static void showNotes(UiView* view, const char* notes) {
    view->note_count = uiSetNotes(notes);
    view->first_note = 0;
}

static void showMenu(UiView* view, unsigned selected) {
    static char source[SOURCE_NAME_SIZE];
    snprintf(source, sizeof(source), "%s", sourceSelected());
    view->source = source;
    view->app = managerVersion();
    view->plugins = pluginsWork();
    view->footer = NULL;
    view->selected = selected;
    view->screen = UiScreen_Menu;
    showLatest(view);
}

/// Asks at the start whether to install this app's new version.
static void askAboutApp(UiView* view) {
    static char title[64], text[640];
    g_app_release = g_latest.app;
    describeApp(title, sizeof(title), text, sizeof(text));
    view->title = title;
    view->text = text;
    view->button = "Update";
    view->other = "Not now";
    showNotes(view, g_app_release.notes);
    view->selected = 0;
    view->screen = UiScreen_Offer;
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
    showNotes(view, g_release.notes);
    view->selected = 0;
    view->screen = UiScreen_Offer;
}

/// About a version of an app or a plugin that the user chose.
static void askAboutVersion(UiView* view) {
    static char title[96], text[640];
    g_known_release = g_known_releases[view->selected];
    snprintf(title, sizeof(title), "Install %.40s %s?", knownPlugin(g_known)->title,
             g_known_release.version);
    const bool fits = describeKnown(text, sizeof(text));
    view->title = title;
    view->text = text;
    view->button = "Download and install";
    view->other = "Cancel";
    showNotes(view, g_known_release.notes);
    view->selected = !fits;
    view->screen = UiScreen_Offer;
}

/// Asks before the backup in the selected row is restored, or deleted. False when it
/// is gone.
static bool askAboutBackup(UiView* view, bool delete) {
    static char title[96], text[512];
    unsigned count = 0;
    const Backup* backups = loadBackups(&count);
    if (view->selected > count) return false;
    g_backup = backups[view->selected - 1];
    snprintf(title, sizeof(title), "Restore kaiHEN %s", g_backup.version);
    snprintf(text, sizeof(text), "%sBacked up on %s.\nkaiHEN and hbmenu are backed up first.\n"
             "All plugins will be restarted. If it has no hot reload, the console must be too.",
             g_backup.installed ? "This version is installed already.\n" : "", g_backup.made);
    if (delete) {
        strcpy(title, "Delete this backup?");
        snprintf(text, sizeof(text), "kaiHEN %s, backed up on %s, %.1f MB.\n%s"
                 "It cannot be brought back. The installed kaiHEN stays as it is.",
                 g_backup.version, g_backup.made, g_backup.megabytes,
                 count == 1 ? "This is your only backup.\n" : "");
    }
    view->title = title;
    view->text = text;
    view->button = delete ? "Delete" : "Restore";
    view->other = "Cancel";
    showNotes(view, "");
    // A second press of the button must not delete anything.
    view->selected = delete;
    view->footer = NULL;
    view->screen = UiScreen_Offer;
    return true;
}

/// Asks before the plugin in the selected row is deleted.
static void askAboutPlugin(UiView* view) {
    static char title[96], text[512], what[256];
    const int state = g_row_states[view->selected];
    if (g_plugin_known >= 0 || listedByThisApp(g_plugin.name))
        snprintf(what, sizeof(what), "%s\n", g_plugin_known >= 0
                 ? knownPlugin((Known)g_plugin_known)->remove : LISTED_REMOVE);
    else
        snprintf(what, sizeof(what), "The plugin and everything in its folder, %.1f MB.\n",
                 g_plugin.megabytes);
    snprintf(title, sizeof(title), "Delete %s?", pluginTitle());
    snprintf(text, sizeof(text), "%s%s%s", what,
             pluginRuns(state) ? "It is stopped first.\n" : state == HenPluginState_Stopped ||
             g_plugin.for_games || !g_plugin.complete
             ? "" : "If it runs now, it does so until the console restarts.\n",
             g_plugin_known >= 0 ? "" : "It cannot be brought back, and is in no backup.");
    view->title = title;
    view->text = text;
    view->button = "Delete";
    view->other = "Cancel";
    showNotes(view, "");
    view->selected = 1;
    view->footer = NULL;
    view->screen = UiScreen_Offer;
}

/// Asks before Sphaira becomes the homebrew menu.
static void askAboutMenu(UiView* view) {
    view->title = "Make Sphaira your homebrew menu?";
    view->text = menuAdvice();
    view->button = "Make it my menu";
    view->other = "Not now";
    showNotes(view, "");
    view->selected = !sphairaWasOpened();
    view->footer = NULL;
    view->screen = UiScreen_Offer;
}

/// Asks before the zip in the selected row is installed, and what to do with it then, or
/// before it is only deleted.
static void askAboutZip(UiView* view, bool delete) {
    static char title[96], text[512];
    g_zip = view->selected;
    const UpdateZip* zip = &g_zips[g_zip];
    snprintf(title, sizeof(title), "Install kaiHEN %s", zip->version);
    snprintf(text, sizeof(text), "%s%s\nKeep the zip after installing, or delete it?\n"
             LOADER_QUESTION,
             zip->older ? "This is older than the installed version.\n" : "",
             zip->no_reload ? "It cannot be reloaded into: the console must be restarted."
                            : "Any running plugin process will be restarted.");
    if (delete) {
        strcpy(title, "Delete this zip?");
        snprintf(text, sizeof(text), "%s\nkaiHEN %s, %.1f MB.\n"
                 "It cannot be brought back. The installed kaiHEN stays as it is.",
                 zip->name, zip->version, zip->megabytes);
    }
    view->title = title;
    view->text = text;
    view->button = delete ? "Delete" : "Keep zip and install";
    view->other = delete ? "Cancel" : "Delete zip and install";
    showNotes(view, "");
    // A second press of the button must not delete anything.
    view->selected = delete;
    view->screen = UiScreen_Offer;
}

static void showBlacklist(UiView* view, const Blacklist* blacklist) {
    static char title[64], text[640];
    if (blacklist->found)
        snprintf(title, sizeof(title), "Nintendo's blacklist %u", (unsigned)blacklist->version);
    else
        strcpy(title, "Nintendo's blacklist could not be read");
    blacklistDescribe(blacklist, text, sizeof(text));
    view->title = title;
    view->text = text;
    view->button = "OK";
    view->footer = NULL;
    view->good = !blacklistWarning(blacklist);
    view->screen = UiScreen_Result;
}

/// Scrolls the notes: to a line, as far as there are any.
static void scrollNotes(UiView* view, int first) {
    const int last = (int)view->note_count - UI_NOTE_ROWS;
    if (first > last) first = last;
    view->first_note = first > 0 ? (unsigned)first : 0;
}

/// The user came back: the console can have downloaded another list, or be online now.
static void onFocus(AppletHookType hook, void* check) {
    if (hook == AppletHookType_OnFocusState && appletGetFocusState() == AppletFocusState_InFocus)
        *(bool*)check = true;
}

/// hbmenu's loader opens it once this program has ended.
static void openNext(const char* path) {
    char argument[MAX_PATH_LENGTH + 2];
    snprintf(argument, sizeof(argument), "\"%s\"", path);
    if (envHasNextLoad()) envSetNextLoad(path, argument);
}

/// Makes Sphaira the homebrew menu, after a question, or puts hbmenu back.
static void pressMenuSwitch(UiView* view, Thread* thread, bool on) {
    g_sphaira_menu = on;
    if (on) {
        askAboutMenu(view);
    } else if (startWorker(thread, Job_SwitchMenu)) {
        appletSetAutoSleepDisabled(true);
        view->footer = NULL;
        view->screen = UiScreen_Busy;
    }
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
    // The Plugins screen is open or behind this one, which leads back to it.
    bool plugins = false;
    // When it was last asked which plugins run.
    u64 states_read = 0;
    // It stays on the screen while HEN starts or stops one.
    bool stays = false;
    static UiView staying;
    // The app to open, once nothing looks for updates: endLook could not wait for that, and
    // would close hbmenu's loader too.
    static char opening[MAX_PATH_LENGTH];
    opening[0] = '\0';
    // What the offer on the screen starts.
    int offered = Job_Check;
    // Where a finger began to pull the notes, and the topmost line then.
    bool pulling = false;
    int pull_y = 0, pull_first = 0;
    // Look for updates once nothing else does.
    bool look = false;
    PadRepeater repeater;
    padRepeaterInitialize(&repeater, 20, 3);
    PadState pad;
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    padInitializeAny(&pad);
    hidInitializeTouchScreen();
    Thread thread = {0};
    bool touched = false;
    bool close = false;
    static AppletHookCookie focus;
    static Blacklist blacklist;
    static bool check;
    appletHook(&focus, onFocus, &check);
    blacklistCheck(&blacklist);
    view.blacklist = &blacklist;
    startLook(view.source, true);
    showLatest(&view);
    const u64 started = armGetSystemTick();
    // Without the file, an update could not replace it.
    if (g_app[0] && g_latest.look_for_app && isLookingForApp()) {
        view.title = "Checking for a new version";
        view.screen = UiScreen_Start;
    }

    for (;;) {
        if (!appletMainLoop()) close = true;
        if (close && !mustStayOpen(view.screen == UiScreen_Busy)) {
            // Not to hbmenu, and a worker thread that still runs ends with
            // the process.
            __nx_applet_exit_mode = 1;
            break;
        }
        if (opening[0] && !isLooking()) {
            openNext(opening);
            break;
        }
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad) & (opening[0] ? HidNpadButton_Plus : ~0ull);
        padRepeaterUpdate(&repeater, padGetButtons(&pad) &
                          (HidNpadButton_AnyUp | HidNpadButton_AnyDown));
        const u64 scroll = down | padRepeaterGetButtons(&repeater);
        HidTouchScreenState touch = {0};
        hidGetTouchScreenStates(&touch, 1);
        if (opening[0]) touch.count = 0;
        const int tapped = touch.count && !touched
            ? uiButtonAt(&view, (int)touch.touches[0].x, (int)touch.touches[0].y) : -1;
        const int tapped_control = touch.count && !touched
            ? uiControlAt(&view, (int)touch.touches[0].x, (int)touch.touches[0].y) : -1;
        if (!touched) {
            pulling = touch.count && uiIsOnNotes(&view, (int)touch.touches[0].x,
                                                 (int)touch.touches[0].y);
            if (pulling) pull_y = (int)touch.touches[0].y;
            pull_first = (int)view.first_note;
        }
        touched = touch.count != 0;
        const bool pressed = (down & HidNpadButton_A) || tapped >= 0;

        // Not while the worker thread runs: it may be replacing files.
        if ((down & HidNpadButton_Plus) && view.screen != UiScreen_Busy) {
            // As the button of that screen does it.
            if (view.screen == UiScreen_Result && worker.exit_home) __nx_applet_exit_mode = 1;
            break;
        }
        if (view.screen == UiScreen_Offer || view.screen == UiScreen_Info) {
            if (scroll & HidNpadButton_AnyUp) scrollNotes(&view, (int)view.first_note - 1);
            if (scroll & HidNpadButton_AnyDown) scrollNotes(&view, (int)view.first_note + 1);
            if (pulling && touched)
                scrollNotes(&view, pull_first +
                            (pull_y - (int)touch.touches[0].y) / UI_NOTE_STEP);
        }
        if (view.screen == UiScreen_Start) {
            const bool looked = !isLookingForApp();
            if (looked && isAppWanted()) {
                offered = Job_InstallApp;
                askAboutApp(&view);
            } else if (looked || (down & HidNpadButton_B) ||
                       armGetSystemTick() - started > armNsToTicks(START_SECONDS * 1000000000ull)) {
                showMenu(&view, 0);
            }
        } else if (view.screen == UiScreen_Menu) {
            plugins = false;
            // The worker thread does not run now, so nothing else reads them.
            if (check || (down & HidNpadButton_Y)) blacklistCheck(&blacklist);
            if (!isLooking()) {
                if (finishLook()) {
                    char source[SOURCE_NAME_SIZE];
                    snprintf(source, sizeof(source), "%s", view.source);
                    // The chosen fork may be in the catalog no more.
                    showMenu(&view, view.selected);
                    look = look || !sourceSame(source, view.source);
                }
                if (look || (check && !latestKnown(&view))) {
                    startLook(view.source, false);
                    showLatest(&view);
                    look = false;
                }
            }
            check = false;
            view.selected = uiMenuMove(
                view.selected, !!(down & HidNpadButton_AnyRight) - !!(down & HidNpadButton_AnyLeft),
                !!(down & HidNpadButton_AnyDown) - !!(down & HidNpadButton_AnyUp));
            if (tapped >= 0) view.selected = (unsigned)tapped;
            if (down & HidNpadButton_Y) {
                showBlacklist(&view, &blacklist);
                worker.exit_home = worker.new_app = false;
            } else if (pressed && view.selected == Job_ListPlugins && !view.plugins) {
                view.title = "Plugins need a newer kaiHEN";
                view.text = "The kaiHEN that runs now cannot start and stop them. These can: "
                            "the official one from 1.0.0, SeanHeuc's from 20261208.1, and "
                            "Ben216k's from 20261207.chlorine.\n"
                            "If you have installed one of them, it runs after a restart.";
                view.button = "OK";
                view.good = worker.exit_home = worker.new_app = false;
                view.screen = UiScreen_Result;
            } else if (pressed && view.selected == Job_ListPlugins) {
                plugins = g_ask_apps = true;
                list = List_Plugins;
                view.control = UiControl_Run;
                showList(&view, list);
            } else if (pressed && view.selected == Job_ChooseSource) {
                sourcesWriteExample();
                list = List_Sources;
                view.control = UiControl_Choose;
                showList(&view, list);
            } else if (pressed && view.selected == Job_ListBackups) {
                list = List_Backups;
                showList(&view, list);
            } else if (pressed && startWorker(&thread, (int)view.selected)) {
                appletSetAutoSleepDisabled(true);
                view.screen = UiScreen_Busy;
            }
        } else if (view.screen == UiScreen_List) {
            // Whoever is quick opens the list before the catalog has come.
            if (list == List_Plugins && !isLooking() && (g_look_open || g_ask_apps) &&
                !opening[0]) {
                snprintf(g_list_plugin, sizeof(g_list_plugin), "%s", rowPlugin(view.selected));
                finishLook();
                if (g_ask_apps) startAppsLook();
                showPlugins(&view, view.selected);
            }
            // Not while the user presses a button, which could be another one then.
            if (list == List_Plugins && !down && !touched && !opening[0] &&
                armGetSystemTick() - states_read > armNsToTicks(1000000000ull)) {
                states_read = armGetSystemTick();
                if (statesChanged(view.row_count)) {
                    snprintf(g_list_plugin, sizeof(g_list_plugin), "%s", rowPlugin(view.selected));
                    showPlugins(&view, view.selected);
                }
                view.footer = pluginsFooter(view.rows, view.row_count);
            }
            if ((down & HidNpadButton_AnyUp) && view.selected) view.selected--;
            if ((down & HidNpadButton_AnyDown) && view.selected + 1 < view.row_count)
                view.selected++;
            if (tapped >= 0) view.selected = (unsigned)tapped;
            if (view.selected < view.first_row) view.first_row = view.selected;
            if (view.selected >= view.first_row + UI_LIST_ROWS)
                view.first_row = view.selected - UI_LIST_ROWS + 1;
            if ((down & HidNpadButton_B) && list == List_Details) {
                g_details.open = false;
                view.first_row = g_details.first_row;
                list = showApps(&view, list_row);
            } else if ((down & HidNpadButton_B) && list == List_Versions) {
                list = showApps(&view, list_row);
            } else if (down & HidNpadButton_B) {
                showMenu(&view, list == List_Zips ? Job_FindZip :
                         list == List_Sources ? Job_ChooseSource :
                         list == List_Plugins ? Job_ListPlugins :
                         list == List_Backups ? Job_ListBackups : Job_ListReleases);
                check = true;
            } else if (list == List_Plugins) {
                const unsigned row = view.selected;
                list_row = row;
                snprintf(g_list_plugin, sizeof(g_list_plugin), "%s", rowPlugin(row));
                static char error[256];
                if (!pressControl(&view, down, tapped_control)) {
                    // Nothing to do.
                } else if (view.control == UiControl_Info || view.control == UiControl_Update) {
                    g_known = (Known)g_row_known[row];
                    if (view.control == UiControl_Info) {
                        g_details.open = true;
                        g_details.row = 0;
                        g_details.first_row = view.first_row;
                        list = List_Details;
                        showList(&view, list);
                    } else if (startWorker(&thread, Job_CheckKnown)) {
                        appletSetAutoSleepDisabled(true);
                        view.footer = NULL;
                        view.screen = UiScreen_Busy;
                    }
                } else if (view.control == UiControl_Delete) {
                    choosePlugin(row);
                    offered = Job_DeletePlugin;
                    askAboutPlugin(&view);
                } else if (view.control == UiControl_Switch && !g_row_plugins[row]) {
                    offered = Job_SwitchMenu;
                    pressMenuSwitch(&view, &thread, !g_rows[row].on);
                } else if (view.control == UiControl_Switch) {
                    if (pluginSetAutomatic(g_row_plugins[row]->name,
                                           !g_row_plugins[row]->automatic, error,
                                           sizeof(error))) {
                        showPlugins(&view, row);
                    } else {
                        view.title = "The choice was not saved";
                        view.text = error;
                        view.button = "OK";
                        view.footer = NULL;
                        view.good = worker.exit_home = worker.new_app = false;
                        view.screen = UiScreen_Result;
                    }
                } else if (g_rows[row].opens) {
                    knownProgram((Known)g_row_known[row], opening, sizeof(opening));
                    strcpy(g_rows[row].mark, "Opening");
                    stopLooking();
                } else {
                    const bool restart = view.control == UiControl_Restart;
                    choosePlugin(row);
                    g_plugin_action = restart ? HenPluginAction_Restart :
                        g_rows[row].runs ? HenPluginAction_Stop : HenPluginAction_Start;
                    if (startWorker(&thread, Job_RunPlugin)) {
                        appletSetAutoSleepDisabled(true);
                        strcpy(g_rows[row].mark, restart ? "Restarting" : g_rows[row].runs
                               ? "Stopping" : "Starting");
                        staying = view;
                        staying.hint = "Please wait.";
                        stays = true;
                        view.footer = NULL;
                        view.screen = UiScreen_Busy;
                    }
                }
            } else if (list == List_Details) {
                g_details.row = view.selected;
                const Detail what = pressed ? g_details.shown.what[view.selected]
                    : Detail_None;
                if (what == Detail_Menu) {
                    offered = Job_SwitchMenu;
                    pressMenuSwitch(&view, &thread, !view.rows[view.selected].on);
                } else if (what == Detail_Notes) {
                    chooseInfo((int)g_known, knownPlugin(g_known)->repository);
                    if (startWorker(&thread, Job_LoadInfo)) {
                        appletSetAutoSleepDisabled(true);
                        view.screen = UiScreen_Busy;
                    }
                } else if (what == Detail_Versions && startWorker(&thread, Job_ListKnown)) {
                    appletSetAutoSleepDisabled(true);
                    view.screen = UiScreen_Busy;
                }
            } else if (list == List_Versions) {
                if (pressed) {
                    g_details.version = view.selected;
                    offered = Job_InstallKnown;
                    askAboutVersion(&view);
                }
            } else if (list == List_Sources) {
                unsigned count = 0;
                const Source* sources = NULL;
                list_row = view.selected;
                const bool chosen = pressControl(&view, down, tapped_control);
                if (chosen) sources = sourcesLoad(&count);
                if (!chosen) {
                    // Nothing to do.
                } else if (view.selected < count && view.control == UiControl_Info) {
                    chooseInfo(-1, sources[view.selected].name);
                    if (startWorker(&thread, Job_LoadInfo)) {
                        appletSetAutoSleepDisabled(true);
                        view.footer = NULL;
                        view.screen = UiScreen_Busy;
                    }
                } else if (view.selected < count && !sourceSelect(sources[view.selected].name)) {
                    view.title = "The choice was not saved";
                    view.text = "It counts until this app closes. The SD card is full or "
                                "write-protected.";
                    view.button = "OK";
                    view.footer = NULL;
                    view.good = worker.exit_home = worker.new_app = false;
                    view.screen = UiScreen_Result;
                } else {
                    showMenu(&view, Job_Check);
                    look = (isLooking() && !g_look_apps) || !latestKnown(&view);
                }
            } else if (pressed && list == List_Backups && !view.selected) {
                if (startWorker(&thread, Job_Backup)) {
                    appletSetAutoSleepDisabled(true);
                    view.footer = NULL;
                    view.screen = UiScreen_Busy;
                }
            } else if (list == List_Backups && view.selected &&
                       (pressed || (down & HidNpadButton_X))) {
                list_row = view.selected;
                offered = pressed ? Job_Restore : Job_DeleteBackup;
                if (!askAboutBackup(&view, !pressed)) showList(&view, list);
            } else if (list == List_Zips && (pressed || (down & HidNpadButton_X))) {
                list_row = view.selected;
                offered = pressed ? Job_InstallZip : Job_DeleteZip;
                askAboutZip(&view, !pressed);
            } else if (pressed) {
                list_row = view.selected;
                offered = worker.offer;
                askAboutRelease(&view);
            }
        } else if (view.screen == UiScreen_Info) {
            if (pressed || (down & HidNpadButton_B)) {
                list = plugins ? showApps(&view, list_row) : List_Sources;
                if (!plugins) showAgain(&view, list, list_row);
            }
        } else if (view.screen == UiScreen_Offer) {
            if (down & HidNpadButton_AnyLeft) view.selected = 0;
            if (down & HidNpadButton_AnyRight) view.selected = 1;
            if (tapped >= 0) view.selected = (unsigned)tapped;
            const bool zip = offered == Job_InstallZip;
            g_delete_zip = view.selected == 1;
            const bool cancel = (down & HidNpadButton_B) || (pressed && !zip && view.selected);
            if (cancel && offered == Job_InstallApp) latestDeclineApp(g_app_release.version);
            if (cancel && list == List_Versions) {
                showAgain(&view, list, g_details.version);
            } else if (cancel && plugins) {
                list = showApps(&view, list_row);
            } else if (cancel && list != List_None) {
                showAgain(&view, list, list_row);
            } else if (cancel) {
                showMenu(&view, offered == Job_InstallApp ? Job_CheckApp : Job_Check);
                check = true;
            } else if (pressed && startWorker(&thread, offered)) {
                appletSetAutoSleepDisabled(true);
                view.screen = UiScreen_Busy;
            }
        } else if (view.screen == UiScreen_Result &&
                   (pressed || ((down & HidNpadButton_B) && !view.closes))) {
            if (worker.exit_home) {
                // hbmenu could not go on: what it had from the old HEN is gone.
                __nx_applet_exit_mode = 1;
                break;
            }
            if (worker.new_app) {
                openNext(g_app);
                break;
            }
            if (plugins) {
                list = showApps(&view, list_row);
            } else {
                readInstalled(installed, sizeof(installed));
                showMenu(&view, 0);
                check = true;
            }
        }

        if (view.screen == UiScreen_Busy) {
            mutexLock(&g_lock);
            const u64 start = g_worker.reload_start;
            if (!g_worker.finished && start &&
                armGetSystemTick() - start > armNsToTicks(RELOAD_SECONDS * 1000000000ull)) {
                strcpy(g_worker.title, "The reload is stuck");
                snprintf(g_worker.text, sizeof(g_worker.text), "%s%s",
                         "kaiHEN did not finish. Restart the console.",
                         g_loader_note ? "\n" LOADER_NOTE : "");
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
                view.button = worker.offer == Job_RunPlugin ? "End it at once" :
                    worker.offer == Job_SwitchMenu ? "Make it my menu" :
                    worker.offer == Job_LoadInfo ? "Back" :
                    worker.offer == Job_InstallApp ? "Update" :
                    worker.offer ? "Download and install" :
                    worker.exit_home ? "Close" : !worker.new_app ? "OK" :
                    envHasNextLoad() ? "Restart app" : "Close";
                view.other = "Not now";
                view.selected = worker.offer == Job_RunPlugin || worker.careful;
                view.screen = worker.offer == Job_LoadInfo ? UiScreen_Info :
                    worker.offer ? UiScreen_Offer : UiScreen_Result;
                view.address = g_info_page.address + strlen("https://");
                view.code = &g_info_page.code;
                offered = worker.offer;
                showNotes(&view, offered == Job_InstallApp ? g_app_release.notes :
                          offered == Job_InstallKnown ? g_known_release.notes :
                          offered == Job_LoadInfo ? g_info_page.notes :
                          offered == Job_Install ? g_release.notes : "");
                list = (List)worker.list;
                if (list == List_Plugins) list = showApps(&view, list_row);
                else if (list != List_None) showList(&view, list);
                if (offered == Job_DeleteBackup || offered == Job_DeleteZip) selectRow(&view, list_row);
            }
        }

        view.hint = list == List_Zips || (list == List_Backups && view.selected)
            ? UI_X " Delete    " UI_A " Select    " UI_LEAVE : NULL;
        view.closes = worker.exit_home || worker.new_app;
        view.danger = view.screen == UiScreen_Offer &&
            (offered == Job_DeleteBackup || offered == Job_DeleteZip ||
             offered == Job_DeletePlugin);
        view.seconds = (double)armTicksToNs(armGetSystemTick()) / 1e9;
        u32 stride = 0;
        u32* pixels = framebufferBegin(framebuffer, &stride);
        stays = stays && view.screen == UiScreen_Busy;
        uiDraw(pixels, stride / sizeof(u32), stays ? &staying : &view);
        framebufferEnd(framebuffer);
    }
    blockHome(false);
    appletUnhook(&focus);
    endLook();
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
