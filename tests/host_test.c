// SPDX-License-Identifier: GPL-2.0-only
// Runs KaiHEN Manager against a server and a folder in place of the SD card, or
// writes the screens as PPM pictures. See test.sh.
#define OPENSSL_SUPPRESS_DEPRECATED
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../source/blacklist.h"
#include "../source/catalog.h"
#include "../source/details.h"
#include "../source/files.h"
#include "../source/http.h"
#include "../source/latest.h"
#include "../source/listed.h"
#include "../source/manager.h"
#include "../source/notes.h"
#include "../source/plugins.h"
#include "../source/sphaira.h"
#include "../source/ui.h"
#include "../source/ultrahand.h"
#include "../source/update.h"

static unsigned g_before;

static void progress(const char* title, const char* text, float fraction) {
    static char last[64];
    (void)text;
    (void)fraction;
    if (strcmp(last, title)) printf("  %s\n", title);
    snprintf(last, sizeof(last), "%s", title);
}

static void beforeInstall(void) {
    g_before++;
}

static void* readFont(const char* path) {
    FILE* file = fopen(path, "rb");
    if (!file) exit(2);
    void* font = malloc(1 << 25);
    if (!fread(font, 1, 1 << 25, file)) exit(2);
    fclose(file);
    return font;
}

static void writeScreen(const char* path, UiView view) {
    static uint32_t pixels[UI_WIDTH * UI_HEIGHT];
    view.installed = "20261208.1 by SeanHeuc";
    view.source = "SeanHeuc/kaihen";
    view.app = managerVersion();
    view.seconds = 1.3;
    uiDraw(pixels, UI_WIDTH, &view);
    FILE* file = fopen(path, "wb");
    if (!file) exit(2);
    fprintf(file, "P6 %d %d 255\n", UI_WIDTH, UI_HEIGHT);
    for (size_t i = 0; i < UI_WIDTH * UI_HEIGHT; i++) fwrite(&pixels[i], 1, 3, file);
    fclose(file);
}

static unsigned g_asks;

static bool enoughAsked(void) {
    return !g_asks || !g_asks--;
}

int main(int argc, char** argv) {
    if (argc == 3 && !strcmp(argv[1], "update")) {
        static UpdateRelease release;
        UpdateInfo info;
        UpdateResult result = updateCheck(argv[2], progress, &release, &info);
        if (result == UpdateResult_Available)
            result = updateInstall(&release, progress, beforeInstall, &info);
        printf("result %d version %s locked %u error \"%s\"%s\n", result, release.version,
               g_before, info.error, info.other_menu ? " other menu" : "");
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "check")) {
        static UpdateRelease release;
        UpdateInfo info;
        const UpdateResult result = updateCheck(argv[2], progress, &release, &info);
        printf("result %d source %s version %s%s error \"%s\"\n", result, release.source,
               release.version, release.older ? " older" : "", info.error);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "releases")) {
        UpdateInfo info;
        unsigned count = 0;
        const UpdateRelease* releases = updateListReleases(argv[2], progress, &count, &info);
        for (unsigned i = 0; i < count; i++)
            printf("[%s] %s%s%s%s%s%s\n", releases[i].file.name, releases[i].version,
                   releases[i].latest ? " latest" : "", releases[i].prerelease ? " pre" : "",
                   releases[i].installed ? " installed" : "",
                   releases[i].same_version ? " same" : "", releases[i].older ? " older" : "");
        printf("count %u error \"%s\"\n", count, info.error);
        return 0;
    }
    // latest SERVER SOURCE: as the look beside the menu, then compares.
    if (argc == 4 && !strcmp(argv[1], "latest")) {
        static UpdateRelease release;
        char error[512] = "";
        const bool found = updateLatest(argv[2], argv[3], &release, error, sizeof(error));
        printf("%s %s %d %s error \"%s\"\n", found ? "found" : "nothing", release.version,
               found ? (int)updateCompare(&release) : -1, release.source, error);
        return 0;
    }
    // recall SERVER SOURCE: as the menu, what is known already, else what GitHub says.
    if (argc == 4 && !strcmp(argv[1], "recall")) {
        static UpdateRelease release;
        static ManagerRelease app;
        char error[512];
        const bool hen = latestRecallHen(argv[3], &release), own = latestRecallApp(&app);
        if (!hen && updateLatest(argv[2], argv[3], &release, error, sizeof(error)))
            latestRememberHen(&release);
        if (!own && managerCheck(argv[2], progress, &app, error, sizeof(error)) !=
            UpdateResult_Failed) latestRememberApp(&app);
        printf("kaiHEN %s \"%s\" %d | app %s \"%s\" %d\n", hen ? "known" : "asked", release.version,
               release.version[0] ? (int)updateCompare(&release) : -1, own ? "known" : "asked",
               app.version, managerIsNewer(app.version));
        return 0;
    }
    // decline VERSION: of this app. declined VERSION: whether it was.
    if (argc == 3 && !strcmp(argv[1], "decline")) {
        latestDeclineApp(argv[2]);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "declined")) {
        printf("%s\n", latestDeclinedApp(argv[2]) ? "declined" : "wanted");
        return 0;
    }
    // notes FILE: what is shown of GitHub's text. "#" begins a heading.
    // notes SERVER kaihen|app: of the latest release.
    if ((argc == 3 || argc == 4) && !strcmp(argv[1], "notes")) {
        static UpdateRelease release;
        static ManagerRelease app;
        char error[512] = "";
        char* notes = release.notes;
        if (argc == 3) {
            char* markdown = readText(argv[2], 0x100000);
            if (!markdown) return 2;
            notesRead(markdown, notes, NOTES_SIZE);
            free(markdown);
        } else if (!strcmp(argv[3], "app")) {
            managerCheck(argv[2], progress, &app, error, sizeof(error));
            notes = app.notes;
        } else {
            updateLatest(argv[2], sourceSelected(), &release, error, sizeof(error));
        }
        for (char* c = notes; *c; c++) if (*c == NOTES_HEADING) *c = '#';
        printf("%s\nbytes %zu%s\n", notes, strlen(notes), error);
        return 0;
    }
    // install SERVER FILE
    if (argc == 4 && !strcmp(argv[1], "install")) {
        UpdateInfo info;
        unsigned count = 0;
        const UpdateRelease* release = updateListReleases(argv[2], progress, &count, &info);
        while (count && strcmp(release->file.name, argv[3])) release++, count--;
        if (!count) return 2;
        const UpdateResult result = updateInstall(release, progress, beforeInstall, &info);
        printf("result %d version %s%s locked %u error \"%s\"%s\n", result, info.version,
               info.no_reload ? " restart" : "", g_before, info.error,
               info.other_menu ? " other menu" : "");
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "sources")) {
        unsigned count = 0;
        sourcesWriteExample();
        const Source* sources = sourcesLoad(&count);
        for (unsigned i = 0; i < count; i++)
            printf("%s%s%s%s%s\n", sources[i].name, sources[i].official ? " official" : "",
                   sources[i].added ? " added" : "", sources[i].about[0] ? ": " : "",
                   sources[i].about);
        printf("count %u chosen %s\n", count, sourceSelected());
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "choose")) {
        puts(sourceSelect(argv[2]) ? "saved" : "not saved");
        return 0;
    }
    // manager SERVER ARGV0: updates this app.
    if (argc == 4 && !strcmp(argv[1], "manager")) {
        static ManagerRelease release;
        char path[MAX_PATH_LENGTH], error[512] = "";
        if (!managerPath(argv[3], path, sizeof(path))) {
            puts("no file");
            return 0;
        }
        UpdateResult result = managerCheck(argv[2], progress, &release, error, sizeof(error));
        if (result == UpdateResult_Available)
            result = managerInstall(&release, path, progress, beforeInstall, error, sizeof(error))
                ? UpdateResult_Installed : UpdateResult_Failed;
        printf("result %d version %s to %s at %s locked %u error \"%s\"\n", result,
               managerVersion(), release.version, path, g_before, error);
        return 0;
    }
    // catalog [SERVER]: the plugins in it. With a server, it is downloaded first.
    if ((argc == 2 || argc == 3) && !strcmp(argv[1], "catalog")) {
        static char text[CATALOG_SIZE];
        char error[512] = "";
        const char* news = argc == 2 ? "" : !catalogDownload(argv[2], text, error, sizeof(error))
            ? " failed" : catalogUpdate(text) ? " new" : " damaged";
        const Catalog* catalog = catalogLoad();
        for (unsigned i = 0; i < catalog->plugin_count; i++) {
            const CatalogPlugin* plugin = &catalog->plugins[i];
            printf("[%s] %s by %s from %s, %s: %s|%s|%s", plugin->plugin, plugin->name,
                   plugin->author, plugin->repository, plugin->file, plugin->about, plugin->after,
                   plugin->warning);
            for (unsigned j = 0; j < plugin->place_count; j++) printf(" +%s", plugin->places[j]);
            puts("");
        }
        printf("%s%s plugins %u sources %u %s\n", catalog->known ? "known" : "unknown", news,
               catalog->plugin_count, catalog->source_count, error);
        return 0;
    }
    // remove PLUGIN: any one, with what was installed with it
    if (argc == 3 && !strcmp(argv[1], "remove")) {
        printf("%s%s\n", listedByThisApp(argv[2]) ? "own " : "",
               listedDelete(argv[2]) ? "deleted" : "not deleted");
        return 0;
    }
    // known PLUGIN SERVER [install]: what is installed, and the release to install.
    // known PLUGIN SERVER install VERSION: that one, or known PLUGIN SERVER versions: all of them.
    // known PLUGIN delete, known PLUGIN texts, or known APP program
    if (argc >= 4 && argc <= 6 && !strcmp(argv[1], "known")) {
        static KnownRelease release;
        const unsigned count = knownLoad();
        Known known = 0;
        while (known < count && strcmp(knownPlugin(known)->plugin, argv[2])) known++;
        if (known == count) return 2;
        if (!strcmp(argv[3], "delete")) {
            puts(knownDelete(known) ? "deleted" : "not deleted");
            return 0;
        }
        if (!strcmp(argv[3], "details")) {
            static Details details;
            detailsFill(known, &details);
            for (unsigned i = 0; i < details.fact_count; i++)
                printf("%s: %s%s~", details.facts[i].title, details.facts[i].warns ? "! " : "",
                       details.facts[i].text);
            for (unsigned i = 0; i < details.row_count; i++) {
                const UiRow* row = &details.rows[i];
                printf("[%s: %s%s]%s", row->title, row->text,
                       !row->toggles ? "" : row->on ? ", on" : ", off",
                       details.what[i] == Detail_Menu ? " menu~" :
                       details.what[i] == Detail_Notes ? " notes~" :
                       details.what[i] == Detail_Versions ? " versions~" : "~");
            }
            puts("");
            return 0;
        }
        if (!strcmp(argv[3], "program")) {
            char path[MAX_PATH_LENGTH];
            knownProgram(known, path, sizeof(path));
            printf("%s %s\n", path, fileExists(path) ? "there" : "missing");
            return 0;
        }
        if (!strcmp(argv[3], "texts")) {
            const KnownPlugin* plugin = knownPlugin(known);
            printf("%s | %s | %s\n", plugin->line, plugin->use, plugin->remove);
            return 0;
        }
        char old[KNOWN_VERSION_SIZE], installed[KNOWN_VERSION_SIZE], error[512] = "";
        const bool before = knownInstalled(known, old);
        unsigned release_count = 0;
        const KnownRelease* releases = argc == 6 || (argc == 5 && !strcmp(argv[4], "versions"))
            ? knownReleases(argv[3], known, progress, &release_count, error, sizeof(error)) : NULL;
        if (argc == 5 && !strcmp(argv[4], "versions")) {
            printf("versions %u ", release_count);
            for (unsigned i = 0; i < release_count; i++) {
                const char* problem = knownProblem(known, releases[i].version);
                printf("[%s%s%s%s%s%s] ", releases[i].version, releases[i].latest ? " latest" : "",
                       releases[i].prerelease ? " pre" : "",
                       knownIsInstalled(known, &releases[i]) ? " installed" : "",
                       problem ? " avoid: " : "", problem ? problem : "");
            }
            printf("error \"%s\"\n", error);
            return 0;
        }
        UpdateResult result = UpdateResult_Failed;
        for (unsigned i = 0; i < release_count; i++)
            if (!strcmp(releases[i].version, argv[5])) {
                release = releases[i];
                result = UpdateResult_Available;
            }
        if (argc < 6)
            result = knownCheck(argv[3], known, progress, &release, error, sizeof(error));
        if (argc >= 5 && result != UpdateResult_Failed)
            result = knownInstall(known, &release, progress, beforeInstall, error, sizeof(error))
                ? UpdateResult_Installed : UpdateResult_Failed;
        const bool after = knownInstalled(known, installed);
        printf("%s %s result %d version %s%s%s%s numbered %d now %s %s locked %u error \"%s\"\n",
               before ? "has" : "none", old, result, release.version,
               release.prerelease ? " pre" : "", release.skipped[0] ? " not " : "", release.skipped,
               updateIsNumbered(),
               after ? "has" : "none", installed, g_before, error);
        return 0;
    }
    // updates SERVER [COUNT]: which installed ones have an update, asked about COUNT at most
    if ((argc == 3 || argc == 4) && !strcmp(argv[1], "updates")) {
        const unsigned count = knownLoad();
        g_asks = argc == 4 ? (unsigned)atoi(argv[3]) : count;
        printf("asks %u", latestPrepare(count));
        latestAsk(argv[2], enoughAsked);
        latestFinish();
        for (Known known = 0; known < count; known++) {
            char installed[KNOWN_VERSION_SIZE];
            const char* version = "";
            if (!knownInstalled(known, installed)) continue;
            const UpdateResult result = latestResult(known, installed, &version);
            printf(" | %s %s%s %s %s", knownPlugin(known)->title, installed,
                   knownInstalledProblem(known) ? "!" : "",
                   result == UpdateResult_Available ? "<" : result == UpdateResult_Current ? ">="
                   : "?", version);
        }
        printf(" | then %u\n", latestPrepare(count));
        return 0;
    }
    // menu on|off|which: Sphaira as the homebrew menu
    if (argc == 3 && !strcmp(argv[1], "menu")) {
        char error[512] = "";
        if (strcmp(argv[2], "which"))
            printf("%s ", sphairaSetMenu(!strcmp(argv[2], "on"), progress, beforeInstall, error,
                                         sizeof(error)) ? "changed" : "not changed");
        printf("%s%s locked %u error \"%s\"\n", sphairaIsMenu() ? "sphaira" : "other",
               sphairaWasOpened() ? " opened" : "", g_before, error);
        return 0;
    }
    // blacklist SYSTEM DOWNLOAD LOADED FIRMWARE: files, or "none". A file that is
    // not there could not be read.
    if (argc == 6 && !strcmp(argv[1], "blacklist")) {
        unsigned firmware[3] = {0};
        const bool known = sscanf(argv[5], "%u.%u.%u", &firmware[0], &firmware[1],
                                  &firmware[2]) == 3;
        const uint8_t bytes[3] = {(uint8_t)firmware[0], (uint8_t)firmware[1],
                                  (uint8_t)firmware[2]};
        char* system = readText(argv[2], 0x100000);
        char* download = readText(argv[3], 0x100000);
        Blacklist blacklist;
        char text[640];
        blacklistRead(system, download, download || !strcmp(argv[3], "none"),
                      (uint32_t)strtoul(argv[4], NULL, 10), known ? bytes : NULL, &blacklist);
        printf("%u%s", blacklist.version, blacklist.found ? "" : " not found");
        for (unsigned i = 0; i < BLACKLIST_GAMES; i++)
            printf(" | %s: %s", blacklist.games[i].name, blacklistWord(blacklist.games[i].status));
        printf(" | %s\n", blacklistWarning(&blacklist) ? "warns" : "fine");
        blacklistDescribe(&blacklist, text, sizeof(text));
        for (char* c = text; *c; c++) if (*c == '\n') *c = '/';
        puts(text);
        blacklistAdvice(&blacklist, text, sizeof(text));
        for (char* c = text; *c; c++) if (*c == '\n') *c = '/';
        puts(text);
        free(system);
        free(download);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "backup")) {
        UpdateInfo info;
        const bool made = updateBackup(progress, &info);
        printf("%s %s%s error \"%s\"\n", made ? "made" : "failed", info.version,
               info.had_backup ? " again" : "", info.error);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "backups")) {
        char version[64];
        unsigned count = 0;
        updateInstalledVersion(version, sizeof(version));
        const Backup* backups = backupsLoad(version, &count);
        for (unsigned i = 0; i < count; i++)
            printf("[%s] %s %s%s%s\n", backups[i].folder, backups[i].version,
                   backups[i].known ? backups[i].record.source : "unknown",
                   backups[i].installed ? " installed" : "",
                   strlen(backups[i].made) == 16 && backups[i].megabytes > 0 ? "" : " BAD");
        printf("count %u\n", count);
        return 0;
    }
    // restore FOLDER
    if (argc == 3 && !strcmp(argv[1], "restore")) {
        UpdateInfo info;
        unsigned count = 0;
        const Backup* backups = backupsLoad("", &count);
        while (count && strcmp(backups->folder, argv[2])) backups++, count--;
        if (!count) return 2;
        const UpdateResult result = updateRestore(backups, progress, beforeInstall, &info);
        printf("result %d version %s%s locked %u error \"%s\"%s\n", result, info.version,
               info.no_reload ? " restart" : "", g_before, info.error,
               info.other_menu ? " other menu" : "");
        return 0;
    }
    // plugins, or plugin NAME on|off|delete
    // plugins [FILE]: the list. With a file, after it has replaced zebra's in the meantime.
    if ((argc == 2 || argc == 3) && !strcmp(argv[1], "plugins")) {
        unsigned count = 0;
        const Plugin* plugins = pluginsLoad(&count);
        if (argc == 3 && !rename(argv[2], SD_ROOT PLUGINS_FOLDER "/zebra/zebra.nso"))
            plugins = pluginsLoad(&count);
        for (unsigned i = 0; i < count; i++)
            printf("[%s] %s%s%s%s%s%s%s%s%s\n", plugins[i].name,
                   plugins[i].automatic ? "on" : "off",
                   plugins[i].version[0] ? " version " : "", plugins[i].version,
                   plugins[i].complete ? "" : " incomplete", plugins[i].for_games ? " games" : "",
                   plugins[i].startable ? "" : " fixed",
                   plugins[i].problem[0] ? " problem: " : "", plugins[i].problem,
                   plugins[i].megabytes > 0 ? "" : " EMPTY");
        printf("count %u\n", count);
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "plugin")) {
        char error[256] = "";
        const bool done = !strcmp(argv[3], "delete") ? pluginDelete(argv[2])
            : pluginSetAutomatic(argv[2], !strcmp(argv[3], "on"), error, sizeof(error));
        printf("%s%s%s\n", done ? "done" : "not done", done ? "" : ": ", done ? "" : error);
        return 0;
    }
    // move: where each direction leads from each of the menu's buttons, then what is
    // touched in the middle of each, and between them.
    if (argc == 2 && !strcmp(argv[1], "move")) {
        for (unsigned i = 0; i < UI_MENU_BUTTONS; i++)
            printf("%u%u%u%u ", uiMenuMove(i, -1, 0), uiMenuMove(i, 1, 0), uiMenuMove(i, 0, -1),
                   uiMenuMove(i, 0, 1));
        const UiView view = {.screen = UiScreen_Menu};
        static const int Points[][2] = {{400, 176}, {1000, 176}, {340, 312}, {940, 312},
                                        {340, 442}, {940, 442}, {340, 572}, {940, 572}, {640, 442},
                                        {640, 247}, {795, 176}, {20, 176}};
        for (int i = 0; i < 12; i++) printf("%d", uiButtonAt(&view, Points[i][0], Points[i][1]));
        puts("");
        return 0;
    }
    // controls: the same for the buttons in a row, for rows with some of them.
    if (argc == 2 && !strcmp(argv[1], "controls")) {
        static const unsigned Some[] = {126, 6, 3, 102, 64, 0};
        for (int i = 0; i < 6; i++) {
            const UiRow row = {.controls = Some[i]};
            printf("%u:", Some[i]);
            for (unsigned j = 0; j < UiControl_Count; j++)
                printf("%u%u%u ", uiControlMove(&row, j, -1), uiControlMove(&row, j, 0),
                       uiControlMove(&row, j, 1));
        }
        const UiRow rows[7] = {[2] = {.controls = 126}, [3] = {.controls = 64}, [4] = {.controls = 3}};
        const UiView view = {.screen = UiScreen_List, .rows = rows, .row_count = 7, .first_row = 2};
        static const int Points[][2] = {{570, 200}, {680, 200}, {800, 200}, {930, 200}, {1073, 200},
                                        {1188, 200}, {400, 200}, {800, 294}, {1188, 294},
                                        {1188, 249}, {1000, 388}, {1150, 388}, {570, 388}};
        for (int i = 0; i < 13; i++) printf("%d", uiControlAt(&view, Points[i][0], Points[i][1]));
        // The tops and ends of the rows, when the third one on the screen has a heading above it,
        // and when that one is the topmost.
        const UiRow parts[7] = {[4] = {.section = "Other"}};
        UiView list = {.screen = UiScreen_List, .rows = parts, .row_count = 7, .first_row = 2};
        for (; list.first_row <= 4; list.first_row += 2) {
            printf(" ");
            for (int y = 150; y < 720; y++) {
                const int row = uiButtonAt(&list, 600, y);
                if (row != uiButtonAt(&list, 600, y - 1)) printf("%d@%d ", row, y);
            }
        }
        puts("");
        return 0;
    }
    // qr TEXT: the code's rows, for qr.py.
    if (argc == 3 && !strcmp(argv[1], "qr")) {
        static QrCode code;
        if (!qrMake(argv[2], &code)) puts("too long");
        for (int row = 0; row < code.size; row++, puts(""))
            for (int column = 0; column < code.size; column++)
                putchar(code.dark[row][column] ? '#' : '.');
        return 0;
    }
    // delete FOLDER
    if (argc == 3 && !strcmp(argv[1], "delete")) {
        printf("%s\n", backupDelete(argv[2]) ? "deleted" : "not deleted");
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "installed")) {
        char version[64], source[SOURCE_NAME_SIZE];
        updateInstalledVersion(version, sizeof(version));
        updateInstalledSource(source, sizeof(source));
        printf("%s from %s\n", version, source[0] ? source : "unknown");
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "list")) {
        unsigned count = 0;
        const UpdateZip* zips = updateFindZips(progress, &count);
        for (unsigned i = 0; i < count; i++)
            printf("[%s] %s%s%s%s%s\n", zips[i].name, zips[i].version,
                   zips[i].latest ? " latest" : "", zips[i].installed ? " installed" : "",
                   zips[i].older ? " older" : "", zips[i].no_reload ? " restart" : "");
        printf("count %u\n", count);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "reload")) {
        puts(updateCanReload() ? "yes" : "no");
        return 0;
    }
    // zip NAME keep|delete, or zip NAME only-delete, which installs nothing
    if (argc == 4 && !strcmp(argv[1], "zip")) {
        unsigned count = 0;
        const UpdateZip* zips = updateFindZips(progress, &count);
        while (count && strcmp(zips->name, argv[2])) zips++, count--;
        if (!count) return 2;
        if (!strcmp(argv[3], "only-delete")) {
            puts(updateDeleteZip(zips) ? "deleted" : "not deleted");
            return 0;
        }
        UpdateInfo info;
        const UpdateResult result = updateInstallZip(zips, !strcmp(argv[3], "delete"), progress,
                                                     beforeInstall, &info);
        printf("result %d version %s locked %u error \"%s\"%s\n", result, info.version, g_before,
               info.error, info.other_menu ? " other menu" : "");
        return 0;
    }
    // screens TEXT_FONT [SYMBOL_FONT]
    if ((argc == 3 || argc == 4) && !strcmp(argv[1], "screens")) {
        if (!uiInitialize(readFont(argv[2]), readFont(argv[argc - 1]))) return 1;
        static Blacklist blocked, fine, unread;
        static char details[640], advice[640] = "kaiHEN 20261201.1 was installed.\n"
                                                "The zip could not be deleted.\n";
        const uint8_t firmware[3] = {23, 0, 1};
        blacklistRead(NULL, NULL, false, 0, firmware, &unread);
        const char* system = "{\"compatibility_version\": 1, \"version\": 10, \"records\": []}";
        blacklistRead(system, NULL, true, 10, firmware, &fine);
#define UP_TO_23_0_1 "\"function_id\": \"Launch\", \"type\": \"SystemUpdateRequired\", " \
                     "\"system\": {\"major\": 23, \"minor\": 0, \"micro\": 1}}"
        blacklistRead(system, "{\"compatibility_version\": 1, \"version\": 13, \"records\": ["
            "{\"application_id\": \"0x0100c9100b06a000\", " UP_TO_23_0_1 ", "
            "{\"application_id\": \"0x0100b4b00f9f6000\", " UP_TO_23_0_1 ", "
            "{\"application_id\": \"0x0100c3601518c000\", " UP_TO_23_0_1 "]}", true, 10, firmware,
            &blocked);
        blacklistDescribe(&blocked, details, sizeof(details));
        blacklistAdvice(&blocked, advice + strlen(advice), sizeof(advice) - strlen(advice));
        writeScreen("menu.ppm", (UiView){.screen = UiScreen_Menu, .plugins = true,
            .blacklist = &blocked, .update = "kaiHEN 20261219.1 is available",
            .update_ready = true, .app_update = "KaiHEN Manager " MANAGER_VERSION " is up to date"});
        writeScreen("unblocked.ppm", (UiView){.screen = UiScreen_Menu, .blacklist = &fine,
            .update = "Checking for an update", .app_update = "Checking for an update"});
        writeScreen("unread.ppm", (UiView){.screen = UiScreen_Menu, .blacklist = &unread});
        static char notes[NOTES_SIZE];
        notesRead("## What changed from 20261208.1\n\n"
            "- **Plugin folders:** each plugin has its own folder, `/kaihen/plugins/<name>/`, with an "
            "optional `toolbox.json`. Loose files are moved into folders by themselves.\n"
            "- **R as a game starts:** kaiHEN no longer freezes when R is held then.\n"
            "- **bootstrap.bin** is in `/kaihen/bin` now. The old place still works.\n\n"
            "### Still in this fork\n\n"
            "- hbmenu from Switch 1 games\n- Shared libraries for homebrew\n\n"
            "### Known problems\n\n- Files with names that are not in English do not show in "
            "folders. They can still be opened.\n- Restart the console if another kaiHEN build "
            "has run since the last restart.\n", notes, sizeof(notes));
        writeScreen("update.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "kaiHEN 20261219.1 is available", .button = "Download and install",
            .other = "Not now", .note_count = uiSetNotes(notes),
            .text = "From SeanHeuc/kaihen, 21.0 MB. \n"
                    "kaiHEN and hbmenu are backed up, then replaced. All plugins will be restarted.\n"
                    "If it has no hot reload, the console must be restarted too.\n"
                    UI_WARN "Check first that your autoloader supports this kaiHEN."});
        writeScreen("loader.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install kaiHEN 1.0.0", .button = "Download and install",
            .other = "Cancel", .note_count = uiSetNotes(notes),
            .text = "From ouncebrew/kaihen, 21.5 MB. It replaces kaiHEN 20261227.chlorine from "
                    "Ben216k/kaihen.\n"
                    "kaiHEN and hbmenu are backed up, then replaced. All plugins will be restarted.\n"
                    "If it has no hot reload, the console must be restarted too.\n"
                    UI_WARN "Check first that your autoloader supports this kaiHEN."});
        // The text at its longest, and the notes' end. First with the longest names on GitHub.
        writeScreen("update3.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install kaiHEN 20261201.1.sysprog-with-more", .button = "Download and install",
            .other = "Cancel", .note_count = uiSetNotes(notes),
            .text = "From a-name-with-the-39-characters-of-github/a-repository-with-a-very-long-name, "
                    "21.0 MB. It replaces kaiHEN 20261227.chlorine from "
                    "b-name-with-the-39-characters-of-github/another-repository-with-a-long-name.\n"
                    "kaiHEN and hbmenu are backed up, then replaced. All plugins will be restarted.\n"
                    "If it has no hot reload, the console must be restarted too.\n"
                    UI_WARN "Check first that your autoloader supports this kaiHEN."});
        const unsigned lines = uiSetNotes(notes);
        writeScreen("update2.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install kaiHEN 20261201.1.sysprog", .button = "Download and install",
            .other = "Cancel", .note_count = lines, .selected = 1,
            .first_note = lines > UI_NOTE_ROWS ? lines - UI_NOTE_ROWS : 0,
            .text = "From someone-with-a-long-name/kaihen-fork, 21.0 MB. It replaces kaiHEN "
                    "20261227.chlorine from another-one-with-a-long-name/kaihen.\n"
                    "kaiHEN and hbmenu are backed up, then replaced. All plugins will be restarted.\n"
                    "If it has no hot reload, the console must be restarted too.\n"
                    UI_WARN "Check first that your autoloader supports this kaiHEN."});
        writeScreen("blacklist.ppm", (UiView){.screen = UiScreen_Result, .blacklist = &blocked,
            .title = "Nintendo's blacklist 13", .text = details, .button = "OK"});
        writeScreen("app.ppm", (UiView){.screen = UiScreen_Offer,
            .blacklist = &fine,
            .title = "KaiHEN Manager 3.8.1 is available", .button = "Update",
            .other = "Not now", .note_count = uiSetNotes(notes),
            .text = "You have 3.8.0. The new one has 0.6 MB.\n"
                    "Recommended: the latest version works best with new kaiHEN and app releases.\n"
                    "It replaces only this app. kaiHEN stays as it is."});
        writeScreen("start.ppm", (UiView){.screen = UiScreen_Start,
            .title = "Checking for a new version"});
        writeScreen("noreboot.ppm", (UiView){.screen = UiScreen_Result, .good = true,
            .title = "Restart needed", .button = "OK",
            .blacklist = &blocked, .text = advice});
        writeScreen("busy.ppm", (UiView){.screen = UiScreen_Busy, .title = "Downloading",
            .text = "kaiHEN 1.0.1: 12.4 of 21.0 MB", .fraction = 0.59f});
        writeScreen("offer.ppm", (UiView){.screen = UiScreen_Offer,
            .blacklist = &blocked,
            .title = "kaiHEN 20261227.chlorine is available",
            .button = "Download and install", .other = "Not now",
            .text = "From Ben216k/kaihen, 21.0 MB. It replaces kaiHEN 20261208.1 from "
                    "SeanHeuc/kaihen.\n"
                    "kaiHEN and hbmenu are backed up, then replaced. All plugins will be restarted.\n"
                    "If it has no hot reload, the console must be restarted too.\n"
                    UI_WARN "Check first that your autoloader supports this kaiHEN."});
        #define SOURCE .controls = 1u << UiControl_Choose | 1u << UiControl_Info
        static const UiRow sources[4] = {
            {"ouncebrew/kaihen", "", "", "The official kaiHEN", SOURCE},
            {"SeanHeuc/kaihen", "Chosen", "Installed",
             "A fork, by other people than the official kaiHEN", SOURCE},
            {"Ben216k/kaihen", "", "", "A fork: LayeredFS for system programs and applets too, and "
             "crash reports", SOURCE},
            {"someone-with-a-very-long-name/kaihen-fork", "Chosen", "Installed",
             "A fork that you added", SOURCE}};
        writeScreen("sources.ppm", (UiView){.screen = UiScreen_List, .rows = sources,
            .blacklist = &blocked, .row_count = 4, .selected = 1,
            .title = "Choose where kaiHEN comes from",
            .footer = "More can be added in " SOURCES_FILE " on the SD card."});
        static const UiRow backups[3] = {
            {"Back up now", "", "",
             "Copies the installed kaiHEN, without your settings, plugins and mods"},
            {"kaiHEN 20261208.1", "Installed", "27.5 MB    2026-12-29 18:20",
             "SeanHeuc/kaihen, in 0002-kaiHEN-20261208.1"},
            {"kaiHEN 20261201.1", "", "27.4 MB    2026-12-29 18:05",
             "Not installed by this app, in 0001-kaiHEN-20261201.1"}};
        writeScreen("backups.ppm", (UiView){.screen = UiScreen_List, .rows = backups,
            .blacklist = &blocked, .row_count = 3, .title = "Choose a backup to restore",
            .selected = 1, .hint = UI_X " Delete    " UI_A " Select    " UI_LEAVE,
            .footer = "If kaiHEN no longer starts, use a computer: see README.txt in "
                BACKUPS_FOLDER});
        writeScreen("delete.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Delete this backup?", .button = "Delete", .other = "Cancel", .danger = true,
            .selected = 1,
            .text = "kaiHEN 20261227.chlorine, backed up on 2026-12-29 18:20, 27.5 MB.\n"
                    "This is your only backup.\n"
                    "It cannot be brought back. The installed kaiHEN stays as it is."});
#define PLUGIN(...) (1u << UiControl_Switch | 1u << UiControl_Delete | __VA_ARGS__)
#define RUN 1u << UiControl_Run
#define RESTART 1u << UiControl_Restart
        static const UiRow plugins[10] = {
            {"Sphaira", "", "1.1.7", "A homebrew menu with a file manager",
             PLUGIN(1u << UiControl_Info | 1u << UiControl_Update | RUN), "Update", .opens = true},
            {"SW2Transfer", "", "2.2.2", "File transfer with your web browser",
             1u << UiControl_Info | 1u << UiControl_Update | RUN | 1u << UiControl_Delete, "Update",
             .opens = true},
            {"Ultrahand", "Running", "2.7.0", "Open: " ULTRAHAND_OPEN,
             PLUGIN(1u << UiControl_Info | 1u << UiControl_Update | RUN | RESTART), "Update", .runs = true, .on = true},
            {"Discord Activity", "Running", "1.1.10-s2.2",
             "Shows your game as your Discord status",
             PLUGIN(1u << UiControl_Info | 1u << UiControl_Update | RUN | RESTART), "Update",
             .runs = true, .on = true},
            {"edizon-overlay", "", "1.0.13", "0.6 MB", PLUGIN(RUN), .section = "Other plugins"},
            {"fps-counter", "", "", "0.1 MB, works inside games", PLUGIN(0), .runs = false, .on = true},
            {"remote-ops", "", "",
             "Did not start: remote-ops.nso is incomplete or not an NSO",
             PLUGIN(RUN), .runs = false, .on = true},
            {"sys-clk", "Running", "2.0.1", "0.9 MB", PLUGIN(RUN | RESTART), .runs = true, .on = true},
            {"a-plugin-with-the-longest-name-that-kaihen-can-start-of-63-chars", "Restarting",
             "1.2.0-beta.11+20261229.abcdef12",
             "Did not start: its .nso could not be moved into its folder (stage 3)",
             PLUGIN(RUN | RESTART), .runs = true, .on = false},
            {"unpacked", "", "", "Not complete: there is no unpacked.nso in its folder",
             1u << UiControl_Delete, .runs = false, .on = false}};
        writeScreen("plugins.ppm", (UiView){.screen = UiScreen_List, .rows = plugins,
            .blacklist = &blocked, .row_count = 5, .title = "Apps and plugins managed by KaiHEN Manager", .selected = 2,
            .control = UiControl_Restart,
            .footer = "Free memory: 31.4 MB\nOther plugins go into " PLUGINS_FOLDER});
        writeScreen("plugins2.ppm", (UiView){.screen = UiScreen_List, .rows = plugins,
            .blacklist = &blocked, .row_count = 10, .title = "Apps and plugins managed by KaiHEN Manager", .selected = 8, .first_row = 5,
            .control = UiControl_Delete, .hint = "Please wait.",
            .footer = "Free memory: 31.4 MB\nOther plugins go into " PLUGINS_FOLDER});
        static UiRow updates[5];
        memcpy(updates, plugins, sizeof(updates));
        updates[0].update = updates[2].update = true;
        updates[1].latest = updates[3].latest = true;
        strcpy(updates[0].text, "1.1.10 is available");
        strcpy(updates[2].text, "2.7.1 is available");
        writeScreen("updates.ppm", (UiView){.screen = UiScreen_List, .rows = updates,
            .blacklist = &blocked, .row_count = 5, .title = "Apps and plugins managed by KaiHEN Manager",
            .control = UiControl_Info,
            .footer = "Free memory: 31.4 MB\n2 updates are available. Other plugins go into " PLUGINS_FOLDER});
        writeScreen("updates2.ppm", (UiView){.screen = UiScreen_List, .rows = updates,
            .blacklist = &blocked, .row_count = 5, .title = "Apps and plugins managed by KaiHEN Manager",
            .selected = 2, .control = UiControl_Update,
            .footer = "Free memory: 31.4 MB\nChecking for updates. Other plugins go into " PLUGINS_FOLDER});
        static UiRow others[5] = {{"Sphaira", "", "", "",
             1u << UiControl_Info | 1u << UiControl_Update, "Install"},
            {"SW2Transfer", "", "", "File transfer with your web browser",
             1u << UiControl_Info | 1u << UiControl_Update, "Install"},
            {"Ultrahand", "", "", "", 1u << UiControl_Info | 1u << UiControl_Update, "Install"},
            {"Discord Activity", "", "", "Shows your game as your Discord status",
             1u << UiControl_Info | 1u << UiControl_Update, "Install"}};
        strcpy(others[0].text, knownPlugin(KNOWN_SPHAIRA)->about);
        strcpy(others[2].text, knownPlugin(KNOWN_ULTRAHAND)->about);
        memcpy(&others[4], &plugins[4], sizeof(*others));
        writeScreen("plugins4.ppm", (UiView){.screen = UiScreen_List, .rows = plugins,
            .blacklist = &blocked, .row_count = 10, .title = "Apps and plugins managed by KaiHEN Manager",
            .selected = 7, .first_row = 3, .control = UiControl_Run,
            .footer = "Free memory: 31.4 MB\nOther plugins go into " PLUGINS_FOLDER});
        writeScreen("plugins3.ppm", (UiView){.screen = UiScreen_List, .rows = others,
            .blacklist = &blocked, .row_count = 5, .title = "Apps and plugins managed by KaiHEN Manager", .selected = 0,
            .control = UiControl_Update, .footer = "Free memory: 31.4 MB\nOther plugins go into " PLUGINS_FOLDER});
        writeScreen("plugins_old.ppm", (UiView){.screen = UiScreen_Result, .button = "OK",
            .blacklist = &blocked, .title = "Plugins need a newer kaiHEN",
            .text = "The kaiHEN that runs now cannot start and stop them. These can: the official "
            "one from 1.0.0, SeanHeuc's from 20261208.1, and Ben216k's from 20261207.chlorine.\n"
            "If you have installed one of them, it runs after a restart."});
        static char about[NOTES_SIZE];
        notesRead("- `volume <0-100>` now sets the system volume.\n"
            "- Track bars can start at a live value.\n- New menu settings.\n", about, sizeof(about));
        writeScreen("ultrahand.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install Ultrahand 2.7.0?", .text = "A popular menu that opens over any "
            "game, by ppkantorski. 1.3 MB, a prerelease.\nIt is made for kaiHEN 1.0.0 or newer. You have "
            "20261227.chlorine: it may not work.",
            .button = "Download and install", .other = "Not now", .selected = 1,
            .note_count = uiSetNotes(about)});
        static char other_notes[NOTES_SIZE];
        notesRead("## Added\n\n- The first release for Switch 2.\n", other_notes,
                  sizeof(other_notes));
        writeScreen("discord.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install Discord Activity 1.1.10-s2.2?", .text = "Shows your game as your "
            "Discord status, by Pyro1992. 1.6 MB.\n"
            UI_WARN "It gets game names and icons from Nintendo's web store, also when your DNS blocks "
            "Nintendo, and can upload icons to a public image site.",
            .button = "Download and install", .other = "Not now", .selected = 1,
            .note_count = uiSetNotes(other_notes)});
        writeScreen("transfer.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install SW2Transfer 2.2.2?", .text = "File transfer with your web browser, by "
            "Rodpad. 22.4 MB.\n" UI_WARN "Set a password in it. Without one, anyone on your network can change "
            "and delete the files on your SD card while it is open.",
            .button = "Download and install", .other = "Not now", .selected = 1,
            .note_count = uiSetNotes(other_notes)});
        writeScreen("civ.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install Civ-Autoloader 1.7.8-beta?", .text = "Updates your Civ VII loader, by "
            "SeanHeuc. 3.2 MB.\n" UI_WARN "Check in its notes that the new loader supports your "
            "kaiHEN, or you may need a computer to start it again. Its page warns of a small risk "
            "of a brick.",
            .button = "Download and install", .other = "Not now", .selected = 1,
            .note_count = uiSetNotes(other_notes)});
        static const UiRow civ[1] = {{"Civ-Autoloader", "", "1.7.8 beta",
             "Updates your Civ VII loader",
             1u << UiControl_Info | 1u << UiControl_Update | RUN | 1u << UiControl_Delete, "Update",
             .opens = true}};
        writeScreen("civ_row.ppm", (UiView){.screen = UiScreen_List, .rows = civ,
            .blacklist = &blocked, .row_count = 1, .title = "Apps and plugins managed by KaiHEN Manager",
            .control = UiControl_Run});
        static const UiRow info_rows[] = {
            {.title = "Release notes", .text = "And a QR code for its GitHub page", .note = "Open"},
            {.title = "Choose a version", .text = "Also an older one", .note = "Open"},
            {.title = "Homebrew menu", .text = "Open Sphaira in place of hbmenu", .toggles = true, .on = true}};
        static const UiRow info_off[] = {
            {.title = "Release notes", .text = "And a QR code for its GitHub page", .note = "Open"},
            {.title = "Choose a version", .text = "Also an older one", .note = "Open"},
            {.title = "Homebrew menu", .text = "Open Sphaira in place of hbmenu", .toggles = true}};
        static const char nxlink[] = "Receives apps from a computer, on by default. Turn it off under Y, Network";
        static const UiFact info_sphaira[] = {
            {"About", "A homebrew menu with a file manager, by ITotalJustice and NaGaa95"},
            {"Version", "1.1.7"}, {"Installed at", "/switch/sphaira/sphaira.nro"}, {"NXlink", ""}};
        static UiFact sphaira_facts[4];
        memcpy(sphaira_facts, info_sphaira, sizeof(info_sphaira));
        strcpy(sphaira_facts[3].text, nxlink);
        static UiFact menu_facts[3];
        menu_facts[0] = sphaira_facts[0];
        strcpy(menu_facts[1].title, "Its app is missing");
        strcpy(menu_facts[1].text, "Only the menu is left, /hbmenu.nro. Install puts the app back");
        menu_facts[2] = sphaira_facts[3];
        static const UiFact info_civ[] = {
            {"About", "Updates your Civ VII loader, by SeanHeuc"},
            {"Version", "1.7.8 beta"}, {"Installed at", "/switch/Civ-Autoloader-S2.nro"},
            {"Before an update", "Press Y in it for a backup of your save. Its page explains the small risk of a brick"}};
        static const UiFact info_sw2[] = {
            {"About", "File transfer with your web browser, by Rodpad"},
            {"Not installed", "It goes to /switch/sw2transfer/sw2transfer.nro"},
            {"Password", "None at first. Set one on its main screen"},
            {"Background plugin", "Not installed. Transfers while the app is closed. Found under Updates"}};
        static const UiFact info_ultra[] = {
            {"About", "A popular menu that opens over any game, by ppkantorski"},
            {"Version", "2.7.0"}, {"Installed at", "/kaihen/plugins/nx-ovlloader and /switch/.overlays/ovlmenu.ovl"},
            {"Open with", "ZL + ZR + Down, or hold C. Change it under Key Combo in its settings"}};
        // As many and as long as they can be.
        static UiFact info_most[UI_FACTS];
        for (unsigned i = 0; i < UI_FACTS; i++) {
            strcpy(info_most[i].title, "A title as long as the list allows, 39");
            strcpy(info_most[i].text, "Not installed. A tip that is as long as the list allows, which is at most "
                   "95 bytes and so takes two lines there");
        }
#define INFO(name, about, items, count, buttons, number, which) \
        writeScreen(name, (UiView){.screen = UiScreen_List, .rows = buttons, .blacklist = &blocked, \
            .row_count = number, .title = about, .facts = items, .fact_count = count, .selected = which})
        INFO("info_sphaira.ppm", "Sphaira", sphaira_facts, 4, info_rows, 3, 0);
        INFO("info_off.ppm", "Sphaira", sphaira_facts, 4, info_off, 3, 2);
        INFO("info_menu.ppm", "Sphaira", menu_facts, 3, info_rows, 3, 1);
        INFO("info_civ.ppm", "Civ-Autoloader", info_civ, 4, info_rows, 2, 0);
        INFO("info_sw2.ppm", "SW2Transfer", info_sw2, 4, info_rows, 2, 0);
        INFO("info_ultra.ppm", "Ultrahand", info_ultra, 4, info_rows, 2, 1);
        INFO("info_most.ppm", "SW2Transfer", info_most, UI_FACTS, info_rows, 2, 0);
        INFO("info_most3.ppm", "Sphaira", info_most, UI_FACTS - 1, info_rows, 3, 0);
#undef INFO
        static const UiRow versions[] = {
            {"Discord Activity 1.1.10-s2.3", "Latest, Installed", "1.6 MB    2026-12-30",
             "switch-discord-activity-switch2-v1.1.10-s2.3.zip"},
            {"Discord Activity 1.1.10-s2.2", "", "1.6 MB    2026-12-29",
             "switch-discord-activity-switch2-v1.1.10-s2.2.zip"}};
        writeScreen("versions.ppm", (UiView){.screen = UiScreen_List, .rows = versions,
            .blacklist = &blocked, .row_count = 2, .title = "Releases of Discord Activity",
            .selected = 1});
        static const UiRow avoided[] = {
            {"Discord Activity 1.1.10-s2.3", "Known problem, Installed", "1.6 MB    2026-12-30",
             "Stops by itself on kaiHEN 1.0.0", .warns = true},
            {"Discord Activity 1.1.10-s2.2", "Recommended", "1.6 MB    2026-12-29",
             "switch-discord-activity-switch2-v1.1.10-s2.2.zip"}};
        writeScreen("avoid_versions.ppm", (UiView){.screen = UiScreen_List, .rows = avoided,
            .blacklist = &blocked, .row_count = 2, .title = "Releases of Discord Activity"});
        writeScreen("avoid_versions2.ppm", (UiView){.screen = UiScreen_List, .rows = avoided,
            .blacklist = &blocked, .row_count = 2, .title = "Releases of Discord Activity",
            .selected = 1});
        static UiRow warned[5];
        memcpy(warned, updates, sizeof(warned));
        strcpy(warned[3].note, "1.1.10-s2.3");
        strcpy(warned[3].text, "Known problem. 1.1.10-s2.2 is available");
        warned[3].warns = warned[3].update = true;
        warned[3].latest = false;
        writeScreen("avoid_list.ppm", (UiView){.screen = UiScreen_List, .rows = warned,
            .blacklist = &blocked, .row_count = 5, .title = "Apps and plugins managed by KaiHEN Manager",
            .selected = 3, .control = UiControl_Update,
            .footer = "Free memory: 31.4 MB\n3 updates are available. Other plugins go into " PLUGINS_FOLDER});
        static const UiFact info_avoid[] = {
            {"About", "Shows your game as your Discord status, by Pyro1992"}, {"Version", "1.1.10-s2.3"},
            {"Known problem", "Stops by itself on kaiHEN 1.0.0. Choose another version", .warns = true},
            {"Installed at", "/kaihen/plugins/switch-discord-activity"}};
        writeScreen("avoid_info.ppm", (UiView){.screen = UiScreen_List, .rows = info_rows,
            .blacklist = &blocked, .row_count = 2, .title = "Discord Activity", .facts = info_avoid,
            .fact_count = 4});
        writeScreen("avoid_offer.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install Discord Activity 1.1.10-s2.3?", .text = "Shows your game as your "
            "Discord status, by Pyro1992. 1.6 MB.\n" UI_WARN "It gets game "
            "names and icons from Nintendo's web store, also when your DNS blocks Nintendo, and can "
            "upload icons to a public image site.\n" UI_WARN "Known problem: Stops by itself on "
            "kaiHEN 1.0.0.",
            .button = "Download and install", .other = "Cancel", .selected = 1,
            .note_count = uiSetNotes(other_notes)});
        writeScreen("version_old.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Install Discord Activity 1.1.10-s2.2?", .text = "It replaces only the plugin's "
            "own files. 1.6 MB.\nIt is older than the installed version.\n" UI_WARN "It gets game "
            "names and icons from Nintendo's web store, also when your DNS blocks Nintendo, and can "
            "upload icons to a public image site.",
            .button = "Download and install", .other = "Cancel",
            .note_count = uiSetNotes(other_notes)});
        writeScreen("discord_delete.ppm", (UiView){.screen = UiScreen_Offer, .danger = true,
            .blacklist = &blocked, .title = "Delete Discord Activity?", .text = LISTED_REMOVE
            "\nIt is stopped first.", .button = "Delete",
            .other = "Cancel", .selected = 1});
        writeScreen("listed_refused.ppm", (UiView){.screen = UiScreen_Result, .button = "OK",
            .blacklist = &blocked, .title = "The installation failed", .text = "The release has a "
            "file that this app does not expect:\nkaihen/plugins/another-plugin-with-a-long-name/"
            "another-plugin-with-a-long-name.nso"});
        static QrCode code;
        qrMake("https://github.com/ppkantorski/Ultrahand-Overlay", &code);
        writeScreen("info.ppm", (UiView){.screen = UiScreen_Info, .blacklist = &blocked,
            .title = "Ultrahand", .text = "The latest release for Switch 2 is 2.7.0, a "
            "prerelease.\nScan the code for the full page.", .button = "Back", .code = &code,
            .address = "github.com/ppkantorski/Ultrahand-Overlay",
            .note_count = uiSetNotes(about)});
        const char* const offline = "The release notes could not be loaded.\n"
            "api.github.com did not answer. Is the console online?";
        qrMake("https://github.com/someone-with-a-very-long-name/kaihen-fork", &code);
        writeScreen("info2.ppm", (UiView){.screen = UiScreen_Info, .blacklist = &blocked,
            .title = "someone-with-a-very-long-name/kaihen-fork", .button = "Back",
            .text = "Scan the code for the full page.", .code = &code,
            .address = "github.com/someone-with-a-very-long-name/kaihen-fork",
            .note_count = uiSetNotes(offline)});
        writeScreen("sphaira_done.ppm", (UiView){.screen = UiScreen_Offer,
            .blacklist = &blocked, .title = "Sphaira 1.1.7 was installed",
            .button = "Make it my menu", .other = "Not now", .selected = 1,
            .text = "Make it your homebrew menu?\n"
            "It opens in place of hbmenu. Its switch brings hbmenu back.\n"
            "You have not opened it yet. Try it first: if it does not start, you need a computer to "
            "get hbmenu back."});
        writeScreen("sphaira_menu.ppm", (UiView){.screen = UiScreen_Result, .good = true,
            .blacklist = &blocked, .title = "Sphaira is your homebrew menu", .button = "OK",
            .text = ""});
        writeScreen("sphaira_delete.ppm", (UiView){.screen = UiScreen_Offer, .danger = true,
            .blacklist = &blocked, .title = "Delete Sphaira?", .text = "The app. hbmenu is your "
            "menu again then. Your settings stay.",
            .button = "Delete", .other = "Cancel", .selected = 1});
        writeScreen("ultrahand_done.ppm", (UiView){.screen = UiScreen_Result, .good = true,
            .blacklist = &blocked, .title = "Ultrahand 2.7.0 was installed", .button = "OK",
            .text = "It runs now.\nOpen: " ULTRAHAND_OPEN "."});
        writeScreen("ultrahand_delete.ppm", (UiView){.screen = UiScreen_Offer, .danger = true,
            .blacklist = &blocked, .title = "Delete Ultrahand?", .text = "Its menu and its plugin "
            "nx-ovlloader. Your settings, packages and other overlays stay.\nIt is stopped first.\n", .button = "Delete", .other = "Cancel",
            .selected = 1});
        writeScreen("plugin_delete.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Delete a-plugin-with-the-longest-name-that-kaihen-can-start-of-63-chars?",
            .button = "Delete", .other = "Cancel", .danger = true, .selected = 1,
            .text = "The plugin and everything in its folder, 0.9 MB.\n"
                    "If it runs now, it does so until the console restarts.\n"
                    "It cannot be brought back, and is in no backup."});
        writeScreen("plugin_closing.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "a-plugin-with-the-longest-name-that-kaih is still closing",
            .button = "End it at once", .other = "Not now", .selected = 1,
            .text = "It was asked to close, and still runs after 5 seconds. It may need more time.\n"
                    "Ending it at once can leave something that it changed, until the console "
                    "restarts."});
        static const UiRow releases[5] = {
            {"kaiHEN 20261219.1", "Latest", "21.0 MB    2026-12-19",
             "kaiHEN-20261219.1.zip"},
            {"kaiHEN 20261208.1", "Installed", "21.0 MB    2026-12-08",
             "kaiHEN-20261208.1.zip"},
            {"kaiHEN 20261202.1", "", "21.0 MB    2026-12-02", "kaiHEN-20261202.1.zip"},
            {"kaiHEN 20261201.2", "", "21.0 MB    2026-12-01", "kaiHEN-20261201.2.zip"},
            {"kaiHEN 20261201.1", "", "21.0 MB    2026-12-01",
             "kaiHEN-20261201.1-switch1-switch2E.zip"}};
        writeScreen("releases.ppm", (UiView){.screen = UiScreen_List, .rows = releases,
            .blacklist = &blocked, .row_count = 5, .title = "Releases from SeanHeuc/kaihen"});
        writeScreen("nozip.ppm", (UiView){.screen = UiScreen_Result, .button = "OK",
            .title = "No kaiHEN zip found",
            .text = "Put a zip with kaiHEN's files on the root of the SD card, not in a folder."});
        static const UiRow rows[7] = {
            {"kaiHEN 1.0.2", "Latest", "21.7 MB", "kaiHEN-1.0.2.zip"},
            {"kaiHEN 1.0.1", "", "21.7 MB", "my backup.zip"},
            {"kaiHEN 1.0.0", "Installed", "Needs a restart    21.0 MB",
             "a zip with a very long name that a browser or a person gave it and that does not "
             "fit on one line of the list (1).zip"},
            {"kaiHEN 20261130", "", "Needs a restart    20.1 MB", "old.zip"},
            {"kaiHEN 20261129", "", "Needs a restart    20.1 MB", "older.zip"}};
        writeScreen("list.ppm", (UiView){.screen = UiScreen_List, .rows = rows, .row_count = 7,
            .title = "Choose a version to install", .selected = 1,
            .hint = UI_X " Delete    " UI_A " Select    " UI_LEAVE});
        writeScreen("zip_delete.ppm", (UiView){.screen = UiScreen_Offer, .blacklist = &blocked,
            .title = "Delete this zip?", .button = "Delete", .other = "Cancel", .danger = true,
            .selected = 1,
            .text = "kaiHEN-20261227.chlorine-a-copy-with-a-very-long-name-that-someone-gave-it (1).zip\n"
                    "kaiHEN 20261227.chlorine, 21.0 MB.\n"
                    "It cannot be brought back. The installed kaiHEN stays as it is."});
        writeScreen("keep.ppm", (UiView){.screen = UiScreen_Offer,
            .title = "Install kaiHEN 20261130", .button = "Keep zip and install",
            .other = "Delete zip and install",
            .text = "This is older than the installed version.\nIt cannot be reloaded into: the "
                    "console must be restarted.\nKeep the zip after installing, or delete it?\n"
                    UI_WARN "Check first that your autoloader supports this kaiHEN."});
        writeScreen("done.ppm", (UiView){.screen = UiScreen_Result, .good = true,
            .title = "kaiHEN reload complete", .button = "Close", .closes = true,
            .text = "kaiHEN 1.0.1 was installed.\nPlugins: 4 started, 1 failed.\n"
                    "Mods are off until the console restarts.\n"
                    UI_WARN "Before you restart the console, check that your autoloader supports this "
                    "kaiHEN. Otherwise it or its plugins may not start."});
        writeScreen("offline.ppm", (UiView){.screen = UiScreen_Result, .blacklist = &blocked,
            .title = "The check failed", .button = "OK",
            .text = "api.github.com was not found. Is the console online?" HTTP_BEFORE_ONLINE});
        writeScreen("failed.ppm", (UiView){.screen = UiScreen_Result, .title = "Restart needed",
            .button = "OK", .text = "kaiHEN 1.0.1 was installed.\nThe running kaiHEN cannot "
                    "reload itself. Restart the console once.\n"
                    UI_WARN "Before you restart the console, check that your autoloader supports this "
                    "kaiHEN. Otherwise it or its plugins may not start."});
        return 0;
    }
    return 2;
}
