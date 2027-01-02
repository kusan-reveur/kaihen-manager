# Notes for contributors and coding agents

KaiHEN Manager is a homebrew app for Switch 2, in C. It is a fork of
[ouncebrew/kaihen-updater](https://github.com/ouncebrew/kaihen-updater), made on
2026-12-29 from upstream commit `b3f1271`. What it does and how to build it:
[README.md](README.md).

Write decisions and their reasons here, not who asked for them or when.

## Layout

- `source/main.c`: the worker thread, the reload of kaiHEN, input and the main loop
- `source/update.c`: finds, compares, downloads, checks and installs kaiHEN releases
- `source/sources.c`: the list of sources, the chosen one, and what was installed
- `source/backup.c`: copies of the installed kaiHEN
- `source/plugins.c`: the plugins on the SD card, their versions and automatic start, and
  deleting them
- `source/nso.c`: finds texts in kaiHEN's program and in plugins, which are packed
- `source/catalog.c`: gets, checks and keeps the catalog of forks, plugins and apps
- `source/known.c`: the plugins that the app installs and updates, with their texts, and the
  check of their releases
- `source/latest.c`: which of the installed ones have an update, for their list, and the file that keeps
  GitHub's answers
- `source/listed.c`: installs and deletes the plugins of the catalog
- `source/apps.c`: the same for its homebrew apps
- `source/ultrahand.c`: what is special about Ultrahand
- `source/details.c`: what is on the screen behind Info
- `source/qr.c`: makes QR codes for web addresses
- `source/install.c`: unpacks a zip and puts files in place, for kaiHEN and these plugins
- `source/files.c`, `source/paths.h`: files and paths that several of these use
- `source/manager.c`: the updates of this app itself
- `source/github.c`: asks GitHub's API, and downloads with a check of the SHA-256
- `source/http.c`: a small HTTP client
- `source/notes.c`: release notes, from GitHub's Markdown to plain lines
- `source/blacklist.c`: whether Nintendo's blacklist blocks the games that start kaiHEN
- `source/ui.c`: draws the screens
- `tests/`, `test.sh`: the host test, which needs no console
- `tests/nso.py`: writes made-up plugins for it, with and without a version
- `tests/ultrahand.py`: writes made-up Ultrahand zips for it
- `tests/sphaira.py`: writes made-up Sphaira zips and homebrew apps for it
- `tests/qr.py`: reads the QR codes of `source/qr.c` in its own way
- `tests/proxy.py`: a proxy for it, with and without a password
- `tests/screenshots.py`: draws the pictures in `screenshots/`
- `third_party/`: copies of other projects' files; do not edit them

## Names

- The app is called "KaiHEN Manager" on screen, `kaihen-manager` in file names, and
  `KaiHEN-Manager` as the HTTP user agent.
- Its temporary folder on the SD card is `/kaihen/kaihen-manager`. `test.sh` checks that
  nothing is left in it, so change both together.
- `Update...` in the code means an update of kaiHEN, not the app's old name. It was kept
  so that upstream's changes still merge easily. `manager...` is about this app's own.
- A "source" is a GitHub repository with kaiHEN releases. The first one is `REPOSITORY` in
  the Makefile, `ouncebrew/kaihen`; the others are in the catalog.
- The "catalog" is `catalog.json` in the repository `kusan-reveur/kaihen-catalog` (`CATALOG` in the
  Makefile). A plugin or app in it is "listed". `Known` is Sphaira, Ultrahand, or a listed
  one.

## The catalog

- It is a public repository, so that forks, plugins and apps can be added without a new version of
  this app, which ignores sections and keys that it does not know. Its README has the format, and
  `check.py` there checks a change. A copy of it usually lies beside this folder, as
  `../kaihen-catalog`. GitHub can go on sending the old file for about five minutes after a change.
- `lookMain` downloads it once each time the app opens, from raw.githubusercontent.com, which does
  not count as one of GitHub's 60 questions per hour. Its certificate is the one of GitHub's
  downloads. `finishLook` then gives it to `catalogUpdate`, in the screen's thread, which also
  writes the copy `/config/kaihen-manager/catalog.json`.
- **Whoever can change the catalog can offer code to every user.** So the official kaiHEN is built
  in and always first, an entry that breaks a rule is left out (`readPlugin`), only a release's own
  files with a SHA-256 are installed, and the user is asked each time. Keep the rules in
  `catalog.c` and in `check.py` the same.
- The format is 1. A file with another number, or a damaged one, is ignored, and the old one stays.
  A change that this version cannot read needs a new file name, or old versions get no more news.
- `avoid` in it has versions of apps and plugins that do not work, with the reason (`catalogProblem`). It is
  not a list of what works with what: that would be too much to test, and soon wrong. Add a version only
  when its problem was confirmed. Nothing has to be taken out again, as a newer release is offered by
  itself. Versions of this app before 3.6.0 ignore it.
- Without any catalog, `Forks` in `source/sources.c` has the two forks that were built in before.

## Sources and versions

- `/config/kaihen-manager/` on the SD card has `sources.txt`, which the user edits, and
  `state.json`: the chosen source, and the release that was installed last. It cannot be in
  `/kaihen/kaihen-manager`, which every installation deletes.
- kaiHEN's `system.json` does not say which fork it is from, and forks reuse version
  numbers. So `state.json` also has the SHA-256 of the installed HEN. When that or the
  version differs, something else replaced kaiHEN, and its source counts as unknown.
- Between releases of one source the date decides which is newer. Another source's release
  is always offered. Only with an unknown source are version numbers compared.
- Releases have `bootstrap.bin` in `kaihen/bin/`, in `kaihen/`, beside `sdcard/`, or in two
  of these. `replaceOtherBootstrap` keeps an old copy from starting instead of the new one.
- What is in a zip decides whether it is kaiHEN: `inspectZip` only needs `HEN_FILE` in it. File
  names, tags and `system.json` were wrong or unusual before, so nothing is refused for them.
  When no zip of a release has a fitting name (`rankZip`), all its zips are listed, and
  `updateInstall` looks into the chosen one. `correctSystemFile` writes a missing `system.json`.
  `githubBareTag` drops the "v" of tags such as v1.1.0 before anything compares them. A tag that
  is no version, such as "stable", is offered unless it is the installed one.
- There is no "force install" button, on purpose: what is still refused is a damaged download, a zip
  without HEN, and an installation that cannot be backed up or finished. Better remove a check that
  is too strict than add a way around it.
- The real `kaihen_1_0_0.zip` is the zip of 20261201.1 with new programs in it. Its `system.json`
  still says "20261201.1" and has no `hen_reload`, which 2.7.0 refused. So
  the tag of a release counts, not the version in its zip, and for a zip on the SD card a name
  such as `kaihen_1_0_0.zip` (`readNameVersion`). Without `hen_reload`, HEN's program tells
  whether it has hot reload (`RELOAD_REPORT`). `correctSystemFile` writes both into the installed
  `system.json`, as everything else reads them there. A HEN also refuses by itself to reload into
  one that cannot take over.
- That zip has `bootstrap.bin` only beside `sdcard/`, not on the card as kaiHEN's source says.
  Loaders that read it from the card miss it after a copy by hand; this app puts it there.
- Where loaders read `bootstrap.bin`: civ-autoloader first in `kaihen/bin/`, seedsow-semi-untethered
  (`rushinz/seedsow-semi-untethered` on GitLab, 1.0.3) first in `kaihen/`, and each then in the other.
  So a copy in either place must never be older than the installed kaiHEN.
- After 1.0.0, kaiHEN's main builds `bootstrap.bin` as an NRO ("NRO0" at 0x10) with another layout, no longer as
  a flat binary (ouncebrew/kaihen#116). Loaders have the old layout built in, so an old one probably cannot start
  the new file. A reload does not use it, so nobody notices before the console restarts.
- seedsow-semi-untethered also needs `kaihen/bin/attach/subsdk`, and at each start it moves an unpacked
  release over the installed kaiHEN: from `/sdcard`, `/bootstrap.bin`, `/kaihen/sdcard`, and from folders
  `/kaihen…` with one of these in them. So this app must not leave such names on the SD card.
  It does so before kaiHEN starts, and the release is then gone from there, although its README says
  otherwise. So one that is still there when this app runs was unpacked after that start, or another
  loader started kaiHEN.
- `third_party/libkaihen` has protocol 14, and 1.0.0 has 15, which only adds to it.
- `install.py` installs the app from a computer, for new users who do not want to take the SD card out.
  The README tells people to give an AI agent only the repository's address, so its install section
  must be enough for one. An agent cannot answer the script's question for the console's address, but
  can start it again with that as its argument.
  It speaks nxlink: hbmenu's NetLoader (Y) and Sphaira's NXlink (on by default) save the file in
  `/switch` and open it. It is Python as kaiHEN's PC launcher `ns2jb` needs that for its window too, and
  uses only the standard library. 3.9 is the oldest version it was run with, and the one of macOS. It was
  tested against hbmenu's own `common/netloader.c` on a computer, and a Switch 2 with Sphaira took the app
  from it. NXlink only runs while Sphaira is open, and then opens what it gets without asking.
- hbmenu is updated with kaiHEN, since 2.7.0. Every release's `sdcard/hbmenu.nro`
  goes to `/hbmenu.nro` (`HBMENU_FILE`), also an older one from a fork. `hasOtherMenu` keeps a
  menu whose name does not end with "hbmenu": ouncebrew's is "nx-hbmenu", and Sphaira is
  "sphaira". By its source, the new menu copes with a kaiHEN that lacks its commands. Where
  Sphaira has put hbmenu aside (`SPARE_HBMENU_FILE`), that one is updated. It is in no backup:
  `source/backup.c` only restores what is in `kaihen/`, and `hbmenu.nro`.
- Some releases also have a zip of another version: it is left out when another one fits. The
  official 1.0.0 has `kaihen_1_0_0.zip`, not `kaiHEN-1.0.0.zip`: up to 2.6.0 the app did not see
  that release.
- After a console restart another program, the autoloader, starts kaiHEN. The notes of 1.0.0 say that most
  need an update for it. In use it started with all loaders, and only the plugins were not loaded. With
  which loaders that happens is not known. So the app asks the user to check it, before each installation
  (`LOADER_QUESTION`) and after it (`LOADER_NOTE`, which `finish` puts below every result), but not for a
  backup, which did start before. It says "check", not "update": of civ-autoloader, some users report that
  versions after 1.6.1 start kaiHEN less often.
- No checkbox such as "I have checked my loader" before an installation: people tick it without reading,
  and the question says it already. If they miss it, let the button say "I checked, install".
- Unlike KaiHEN Updater, an online installation accepts a release without hot reload, and
  asks for a restart. The official 20261201.1 is one.
- Not done: after an installation, files that only the previous fork had stay on the card,
  such as Ben216k's `kaihen/bin/creport/rtld`. A restoration does remove them.
- The idea is from [nx2upload](https://github.com/nx2upload/nx2upload). It is GPL-3.0, so
  none of its code can be copied here.

## Backups

- `replaceInstalled` in `source/update.c` is the only place that changes kaiHEN's files, and
  it calls `backupMake` first. Keep it so.
- A backup is a folder `NUMBER-kaiHEN-VERSION` in `/config/kaihen-manager/backups`. The
  number gives the order, as the console's clock can be wrong. It has a `kaihen` folder as on
  the SD card, for a person with a computer when kaiHEN does not start, and `backup.json`
  with each file's SHA-256. That is written last and deleted first: a folder without it is
  half a backup, and the next backup removes it.
- It has everything in `kaihen/bin` and `kaihen/lib`, `system.json`, `bootstrap.bin`,
  `/hbmenu.nro` beside its `kaihen` folder, and any other file that the installation is about to
  replace. This app up to 2.6.0 calls a backup with `hbmenu.nro` damaged, and changes nothing.
- A restoration leaves exactly the backup's files in those places, also without files that
  came later. They are in the backup that was made just before. Only hbmenu stays when the backup
  has none, as those of 2.6.0 and older: `backupListInstalled` must not list it.
- The newest three are kept (`BACKUPS_KEPT`), and one that was just restored. It was five up to
  3.0.1, more than anyone needs. One is too few: a kaiHEN that was reloaded into can still
  fail to start after a restart, and the next installation would delete the last one that did.
- `backupDelete` only takes the name of a backup's folder: with an empty one it would delete
  all of them. The question about it begins on "Cancel".
- The SD card ignores case in names, so `hasFile` does too.

## Plugins

- kaiHEN's rules are in its `libkaihen/PLUGINS.md`, but they differ between versions, and version
  numbers do not tell. `readRules` in `source/plugins.c` looks for texts in the installed
  `bootstrap.bin`, a flat binary: `flags/manual.flag` (Ben216k's 20261227.chlorine, and
  ouncebrew's main since 2026-12-28), `auto_start is false` (SeanHeuc's 20261219.1), or
  `@Sdcard:/kaihen/plugin-packages/` (all before these: only loose `NAME.nso` files start).
  With none of them it expects a new kaiHEN, with the flag. These texts are in the source of
  each of the three sources' releases up to 2026-12-29. They were not looked for in a
  released file.
- `flags/manual.flag` is written with all three, so that the choice survives an update.
- `toolbox.json` is the plugin's own file: only `auto_start` is changed in it, only for a kaiHEN
  that reads it, and it stays below the 1 KiB that kaiHEN accepts.
- kaiHEN has no place for a plugin's version. `findVersion` looks where Ultrahand does
  (`version` in libultrahand's `module_funcs.cpp`): after "NXVR" near the beginning of the
  `.nso`'s read-only data, which nx-ovlloader has, else for a text "NAME v1.2.0" in it. That
  data is packed with LZ4; `unpack` is this project's own. On 2026-12-29 it gave the data that
  the checksums in two files made with the console's `elf2nso` ask for, and found both kinds of
  version in one of them. No released plugin was tried.
- Start, stop and restart are HEN's `RunPluginAction`, in `source/main.c`. The whole
  Plugins screen is blocked for kaiHENs without it. `pluginsWork` asks the running HEN with
  `GetPluginProcess`, which came in the same releases; the name need not exist.
  `HEN_PROTOCOL_VERSION` is 14 with and without. The menu then says "They need a newer kaiHEN",
  and names the first releases that can, the official one since 1.0.0.
- A plugin is only ended by force after it did not close in 5 seconds, and the user said so. The
  questions about that and about deleting begin on the harmless button.
- The buttons are in each plugin's row, always at the same place (`Controls` in `source/ui.c`,
  `UiControl`), and work with the arrows and A, and by touch. 2.1.0 used the X and Y Buttons
  for this, which was confusing. There is no page for each plugin, on purpose. While HEN starts or
  stops one, the list stays on the screen (`staying` in `runScreen`).
- The memory that each plugin uses cannot be shown: `svcGetInfo`
  needs a handle of the plugin's process, and HEN 1.0.0 only gives its ID (`GetPluginProcess`). The
  system calls that make a handle of an ID are not allowed for homebrew. kaiHEN would need a command
  for it. The size of the `.nso` says nothing about the memory a plugin takes when it runs.
- The free memory for all plugins together can, below their list (`freeMemory` in `source/main.c`): total minus
  used of `svcGetInfo`. Both are of the process that is asked about, and this app runs in the place of a game,
  which has other memory. So it asks about the FS process, whose handle HEN gives (`GetFilesystemProcess`).
  That FS shares its limit with the plugins is how Atmosphère does it on the first Switch, and not yet
  confirmed here. To check: it must change when a plugin starts or stops, and be the number of
  `stevSTANY/kaihen-reload-overlay`, which asks about its own process, a plugin. By that project's README, a
  reload into the official 1.0.0 needs about 9 MB, and fails with 0x75c when there is less.
  kaiHEN asks the same about FS at its start (`qualifyFsImage`), and needs 6 MB there for LayeredFS.
- It is a bar that is filled by what is free, as a battery's (`drawMemory` in `source/ui.c`). How much there is in
  all is not known: the total above is only what is free and what that one process has, and the system calls for
  the limit itself need a handle that homebrew does not get. So `MEMORY_FULL`, 64 MB, is a guess, as
  plugins take tens of MB and then a reload can lack 9. Correct it with the number of a real console, best with all
  plugins stopped. Below `MEMORY_LOW` the bar is red, as a reload may fail then.
- The CPU time of each plugin cannot be shown either. The system counts it for each thread (`InfoType_ThreadTickCount`,
  with a handle of the thread), not for a process, so a handle of the process would not be enough. A
  plugin would have to count its own threads and report it. The load of a whole core could be shown
  (`InfoType_IdleTickCount`), but not which plugin causes it, and no game runs beside this app.
- Ben216k's 20261227.chlorine has plugins that are parts of games (`"attach": true`). HEN does not
  start these.

## Plugins that the app installs

- Ultrahand (`KNOWN_ULTRAHAND`) has code of its own. All others come from the
  catalog and share `source/listed.c`: to add one, add it to the catalog, not here. `fillPlugins`
  shows them in the first part of the list, installed or not: Sphaira, the
  catalog's apps, Ultrahand, the catalog's plugins. The second part, "Other plugins", has those that
  this app does not install. `UiRow.section` is the heading of a part. When that is scrolled away, it
  stands in the place of the title. Five rows and one heading fit on the screen, not two headings.
- Their row has the plugin's buttons too, since 2.4.1. `fillPlugins`
  then leaves out the plugin's own row; `g_row_known` and `g_row_plugins` say what a row has. The
  user only sees the name in the catalog (`pluginTitle`).
- `knownCheck` looks through the releases for the newest one with the file.
- It skips a version that the catalog says to avoid (`chooseLatest`), and offers the newest other one, which
  can be older than the installed one (`knownIsBetter`). A kept answer of `source/latest.c` with such a
  version no longer counts. The row, Info, the list of versions and the question before an installation show
  the reason in yellow, but nothing is blocked: the user can still choose it. The version must be the same
  text as the tag without its "v". So an app that writes its version in another way is not warned about once
  it is installed.
- Choose a version, behind Info, lists all of the last 20 releases with the file (`knownReleases`,
  `List_Versions`), so that a user can go back when a new version does not work. It is the same installer,
  so own files and the automatic start stay, and the list then offers the newer version as an update. There
  is no backup of the old version: its release is still on GitHub. Sphaira's from before 1.1.0 are left
  out, as they are for Switch 1 alone.
- A plugin says that it is ready before it does its work, so one that ends right after that has started
  well for HEN and this app. The list therefore asks once per second which ones run (`statesChanged`), but
  not in the moment when a button is pressed.
- `place` in `source/listed.c` says which files of a zip are installed: the plugin's folder, and what
  its entry has in `also`, which can only be below `switch/`. A zip with files elsewhere is refused,
  so a release that adds a place needs a change in the catalog. `toolbox.json`, if there is one,
  and `flags/` stay as the user has them.
- `/config/kaihen-manager/plugins/NAME.json` is the record of an installation: version, date, SHA-256
  of the download and of the `.nso`, and the other files. It is installed last, so after a power cut
  the update is offered again. An update removes the old files that the new release does not have,
  and `listedDelete` deletes the files in it: `readRecord` drops all that cannot be a plugin's.
- The versions of plugins follow no rule (1.1.10-s2.2), so a later date of the release counts as an
  update, or another SHA-256 with the same date. If the `.nso` is not the recorded one, the user or
  the plugin replaced it: the version is then unknown, and the newest is offered.
- An app of the catalog is one `.nro`, installed as `/switch/NAME/NAME.nro` (`source/apps.c`). Its
  name for the code is `switch/NAME`, which no plugin can have. Apps can update themselves, so the
  version in the file counts and there is no record: it must be the release's tag, or the update is
  offered again and again. Versions of this app before 3.2.0 ignore `apps`; 3.1.0 was tried.
- An entry with `nro` in the place of `app` is one file in /switch, `/switch/NRO`, and is called
  `switch/NRO` (`appFile`). That is for an app whose own instructions say so: then one that the user has
  copied there is known, and there is no second one. Versions before 3.4.0 ignore such entries.
- Each app and plugin has one place. Looking for apps in other places too, and a button that moves
  them, were tried and taken out again: too complicated for what they give.
- Apps have an Open button where plugins have Start and Stop (`UiRow.opens`). hbmenu's loader opens
  the app once this one has ended (`openNext`), and goes back to the menu after it. While the check
  for updates still runs, the row says "Opening" until that has ended: `endLook` could give up and
  close the loader too. The app of Discord Activity has no such button, as its row is full. This is
  for the few apps that this app installs, not a second hbmenu.
- The row's texts must be short, and `check.py` has the limits. They were measured with a wide font.

## Sphaira

- A homebrew menu, `NaGaa95/sphaira`, before that `ITotalJustice/sphaira`. It is GPL-3.0:
  none of its code can be copied here. `source/sphaira.c`. It is the first row of the Plugins
  screen, and an app (`KnownPlugin.app`) that kaiHEN does not start.
- `sphaira.zip` has the one for Switch 2 as `nx2/switch/sphaira/sphaira.nro` since 1.1.0. It goes to
  `/switch/sphaira/`, with the video plugin, as its own updater does it. `isSwitch2App` tells it from
  the one for Switch 1, which counts as not installed.
- The switch in its row copies it to `/hbmenu.nro`, or puts hbmenu back (`sphairaSetMenu`). Sphaira's
  own setting for this, "Replace hbmenu on exit", is hard to find. Both put hbmenu aside as
  `/switch/hbmenu.nro`. By its source, Sphaira as the menu updates `/hbmenu.nro` from
  `/switch/sphaira/` when that is newer, whatever that setting says.
- **Do not write into Sphaira's files.** A build kept that setting in step, and that was taken out,
  as a change in Sphaira could break it: the setting is off by default, so nothing needs it. A user
  who turned it on gets Sphaira back as the menu after opening it, as they asked it to do.
- Without a menu that starts, no homebrew opens, not even this app. So the app asks before, only
  after the first installation and at the switch, and begins on "Not now" with a warning when Sphaira
  was never opened: it makes `/config/sphaira/themes` when it is. hbmenu must be there or put aside.
- With only `/hbmenu.nro`, and `/switch/sphaira/` deleted by the user, it counts as not installed: the
  row and the screen behind Info say that its app is missing. Install puts the app back and replaces
  the menu's copy too.
- An update replaces both copies. Deleting it puts hbmenu back first. Restoring a backup never
  changes from one menu to the other.
- Its store shows the catalog of Brewstore (`HerXayah/brewstore-repo`). That offered kaiHEN 20261201.1 as the
  latest after 1.0.0 was out. It offers 1.0.0 since HerXayah/brewstore-repo#45, with `bootstrap.bin`. Its
  "kaiHEN" makes no backup. Its "kaiHEN shared libraries" also replace `system.json`, so this app then takes
  that version for the installed one. Installing the right kaiHEN again here corrects that.
- Its issue 520 says that it does not start with kaiHEN 1.0.0. Its developer said that it does after
  a hot reload, and asked about a fresh start. The real zip was not tried on a computer.

## Civ-Autoloader

- `SeanHeuc/civ-autoloader`: `Civ-Autoloader-S2.nro` writes an autoloader into the save of Civ VII.
  It is `/switch/Civ-Autoloader-S2.nro`, as its README says.
  This app only installs that app: the loader itself changes when the user opens it. Its README says
  that it is for updates: the first installation needs an ESP32 or a Switch 1. By its source it
  writes nothing before the user chooses that, and only when it runs in the place of a game (hold R
  on it): opened from this app, that is so if this app was. Its version is "1.7.8 beta" and the
  release's 1.7.8-beta, which `isNewer` takes for the same.
- Its `BRICK_RISKS.md` has a risk at each start of the loader, not only at an update, and its issue 27
  reports a brick. Some users report more failed starts since 1.7.0 (issues 29, 40, 41). Backups do
  not have the loader, and without a loader that works no app can put the old one back. It is in the
  list with a warning about this, for those who use it already. The warning begins with the check, and
  that the app must be opened to update the loader is said after the installation (`after`).
- It is among the other apps: a part of the list for loaders alone was tried, and is not worth a
  second heading for one entry.

## SW2Transfer

- `Rodpad/SW2Transfer`, the first app in the catalog, for moving files. It is a web page and FTP,
  only while it is open. It is GPL-3.0: copy none of its code. By its source it changes nothing in
  the system.
- It can install a background plugin itself. That is left to its own settings. By the
  source of 2.2.2 and kaiHEN 1.0.0, it looks for `/kaihen/plugins/sw2transfer.nso`, which kaiHEN
  moves into a folder: it then takes its plugin for not installed, and cannot delete it. The row of
  the plugin in this app can.
- On one network, uploads to a console with 2.2.2 worked in Chrome, but in Safari 27.2 they stopped after 1 to
  2 seconds. macOS's figures (`nettop`) for the six stuck connections: each sent one piece of 2 MB, got its
  answer, sent about 20 KB of the next one, and then nothing, with no loss and with room at the console. It is
  Rodpad/SW2Transfer issue 5, without these figures. Its developer cannot repeat it with 2.3.0 and Safari 27.4,
  and asks about a VPN, iCloud Private Relay and extensions. It may be that network, so neither the catalog nor
  the README warns about Safari. Only do so again if it also happens on another network.
- `ItsNerisma/sw2-webfile-manager` was looked at first, and not taken: a plugin that is always on,
  without a password, two days old then, and it changes code of the FS process, as Home Tiles did.
  Sphaira has FTP and MTP too, in its menu under Network, both off at first.

## Discord Activity

- `Pyro1992/switch2-discord-activity`, the first plugin in the catalog. Its first
  release for Switch 2 is v1.1.10-s2.2. The real zip was installed, recognized and deleted on a
  computer.
- Its README says that it looks up games in Nintendo's web store through 1.1.1.1 and 8.8.8.8, past
  90DNS, without data of the console or an account, and that it can upload a game's icon to a
  public site. That is why the entry has a warning.
- On a console, v1.1.10-s2.3 started and ended again by itself soon after, and its log spoke of
  gaming-sdk.com, Discord's address for all its requests. Going back to v1.1.10-s2.2 with this app fixed
  that.
- The cause is the stack. Since 1.0.0, kaiHEN starts a plugin as the `bsdsocket` program, with a main stack
  of 8 KiB, if it was built with that libkaihen. One that needs more must call `pluginRunWithStack`
  (kaiHEN's `libkaihen/PLUGINS.md`), and this one does not. By the files of both versions, a request takes
  at least 9.5 KB: 3.7 KB up to `sendRequest`, and most of the rest for curl's own printf. s2.3 has the code
  for that start (the command 0x4b480002). s2.2 has not, so kaiHEN falls back to the old one. No crash
  report was looked at. Any other plugin that is built again for 1.0.0 can fail in the same way.
- After 1.0.0, kaiHEN's main changed how it hands a plugin its sessions (`PluginRuntimeVersion` 3), and since
  its commit e6068c7 that works in both directions: plugins built for 1.0.0 go on working, and ones built with the
  new libkaihen also start on 1.0.0. So plugins do not have to be built again for the next kaiHEN.
- So the catalog says to avoid v1.1.10-s2.3, and the app offers v1.1.10-s2.2.
- The fix is in a pull request to the plugin, `Pyro1992/switch2-discord-activity#2`: `pluginRunWithStack()`
  with 0x16000 bytes. With it the plugin keeps running on a console with kaiHEN 1.0.0. The `avoid` entry stays
  after a fixed release, as it names only s2.3; a newer version is offered by itself.
- Three more are open there: the overlay's English names (#1), "Homebrew" instead of the game that hbmenu runs
  in (#3), and a list of games that never show up (#4, on top of #3). Their branches are in the fork
  `kusan-reveur/switch2-discord-activity`, which is only for pull requests: the catalog keeps pointing to
  Pyro1992's releases. Keeping a version of its own is worth it only if the pull requests stay unanswered.
- To build the plugin, its libkaihen must come from kaiHEN 1.0.0 or later. The devkit image here has 20261201.1,
  without `pluginRunWithStack()`: run `make install` in `libkaihen/` of kaiHEN's 1.0.0 tag inside the container first.
- It writes `/switchrpc_log.txt` anew at each start. Its repository has its issues turned off.
- It keeps settings and its login in `/config/switchrpc.ini` and `/config/switchrpc_token`. This app
  leaves them alone.

## Ultrahand

- It is `ppkantorski/Ultrahand-Overlay`, which has files for Switch 2 (`sdout-ounce.zip`) since
  2.7.0 of 2026-12-29, a prerelease. `releases/latest` was still one for Switch 1 alone, so
  `knownCheck` looks through the releases.
- It has two parts: the plugin `nx-ovlloader`, and the menu `/switch/.overlays/ovlmenu.ovl`. The
  menu is an NRO: its description has the version, and it ends with `ULTR2` when it is for
  Switch 2. So the version is right also after Ultrahand has updated itself.
- Its README asks for kaiHEN 1.0.0 or newer, which came out later on 2026-12-29. With another one
  the app warns, and selects "Not now" (`updateIsNumbered`). By their source, the older ones have
  what the plugin needs to start. Nobody has tried it.
- `place` in `source/ultrahand.c` says which files may be replaced. It refuses a zip with files
  elsewhere: a new release that needs others needs a change there. `hasOwnSounds` follows the
  `update.ini` of Ultrahand's own update.
- `pluginPlace` puts the plugin where the installed kaiHEN looks for it: kaiHENs without plugin
  folders do not start one that is only unpacked, as its README says to do.
- `ultrahandDelete` leaves what is the user's.
- The way to open it is `ULTRAHAND_OPEN`: from its README, and the user can change it.

## Home Tiles

- 2.6.0 to 2.7.1 installed and updated `ItsNerisma/sw2-home-tiles`. 2.8.0 took that out: it
  is a plugin like any other now, `sw2-home-tiles` in the list, without a check of the firmware or
  for SeedSwap. Do not add it again. The old code and all that was found
  about it are in commit `b8e0184`.
- Those versions left `home-tiles.txt` and `home-tiles-ids.txt` in `/config/kaihen-manager`. Nothing
  reads them now. The second one is a copy of the user's list of tiles, so the app does not delete it.
- It and SeedSwap's plugin `seedswap-sig` change the same code in the FS process, so only the one that
  starts first works. That stays until the console restarts, also after one of them is stopped or
  deleted. This was seen on a console.

## The screen behind Info

- For an app or a plugin, Info opens `List_Details` (`source/details.c`). Above are facts
  (`UiView.facts`): what it is, its version, where it is, and tips. Below are rows for what can be
  pressed: the release notes, which are the page below, the list of versions, and for Sphaira the homebrew
  menu's switch.
  `showApps` goes back to this screen or to the list, whichever was open.
- Only what can be pressed has a box. Facts in the same boxes looked like buttons.
- The release notes are the first row, and so the selected one: a press too much changes nothing.
- At most `UI_FACTS` facts are shown, which leaves 5 tips for each app, and 4 for Sphaira, which has a row
  more. The catalog's `check.py` refuses more.
- The tips are the catalog's `tips`, so that one can change without a release of this app. Versions
  before 3.4.0 ignore them. They say where another app has a setting, by its own menu's words: look
  these up in its source before you write one.
- **No switches for other apps' settings**, such as Sphaira's NXlink or SW2Transfer's background
  plugin: these would need code for each app, and break when that app changes its files. The one for
  the homebrew menu only copies files, and works too when Sphaira's own app is gone.

## The Info page

- `loadInfo` in `source/main.c`, `drawInfo` in `source/ui.c`. It is for what
  the app installs and for the sources of kaiHEN: only the latest release notes, and a QR code for
  everything else.
- libounce has functions for the console's own browser (`webPageCreate`). They are not used: nobody
  has tried them on Switch 2, and it is unknown what else that browser contacts.
- The rows of the sources have two buttons since then, Choose and Info. Info is at the row's end
  there, and at the left of the buttons for `Known` plugins (`controlRect` in `source/ui.c`).
- macOS's own scanner read the codes on the drawn screens.

## The update check beside the menu, and release notes

- `lookMain` in `source/main.c` runs in a thread of its own when the app opens, when another
  source is chosen, and when the menu comes back while something is not known yet. It only
  asks GitHub, with `managerCheck` and `updateLatest`, and gets the catalog.
- **The start:** `lookMain` asks about this app first. Until that answer is there, `UiScreen_Start` shows
  the logo in a ring, for at most `START_SECONDS`; B skips it. Then comes the question about a new version,
  or the menu, and the rest of the look goes on beside that. So the question never comes up while somebody
  is doing something. An answer that is late only shows in the menu.
- There is no such screen when the kept answer says that there is nothing new. When it says that there is,
  GitHub is asked again, as the new version's file and notes are not kept.
- A build with "test" in its version has neither this screen nor the question: any release counts as newer, and
  one press would replace what is to be tried. To see both, build with an old version, such as
  `make VERSION=3.6.9`.
- "Not now" counts for that version only: `latest.json` has it as `declined`, and the start asks again when
  there is a newer one. The menu still shows the update. The same button after Update this app counts too.
- This is only for this app. A new kaiHEN only shows in the menu, as the autoloader must support it.
- `source/sources.c` keeps its state in static variables and belongs to the screen's thread
  while the menu is there. So `lookMain` gets the source's name, and `showLatest` compares the
  release with the installed kaiHEN afterwards, with `updateCompare`.
- `source/http.c` has static buffers, and sockets are for one thread at a time: the worker
  thread waits until `lookMain` has ended. Nothing else may open sockets.
- `httpGet` uses the proxy of the console's internet settings (`readProxy`, from
  `nifmGetCurrentNetworkProfile`), so everything that the app asks goes through it. libounce does
  not do this by itself. For https the proxy only opens a tunnel (`CONNECT`): the ssl service still
  checks the server's certificate. The proxy looks up the server's name, not the console's DNS.
- A proxy that is on but does not work is an error, and nothing goes past it: the user may have it
  for a reason. If the setting cannot be read, the app connects directly, as before there was this.
- Only the login that the settings have is supported, sent as Basic. Digest and NTLM are not.
- Its author says that it works on their console, and with the proxy off, updating the app on another one
  works. To test it, use a proxy that works: with a normal website entered as the proxy, the app said that
  api.github.com was not found. The console was probably offline then, and without a network there is no
  profile to read.
- hbmenu takes the program's memory back at the exit. `endLook` waits up to 3 seconds, then
  closes the whole program instead, as a slow server can make it.
- A failure of this check is never shown: the console may be offline on purpose.
- `HTTP_BEFORE_ONLINE` in `source/http.h` ends every error of a console that may be offline: users
  should block Nintendo (90DNS or a private DNS) before they connect. IPv6 must be
  off as 90DNS's guide says for Switch 2. On 2026-12-29 both of its servers resolved GitHub's
  names and blocked Nintendo's.
- **GitHub allows 60 questions per hour, for a whole network together.** So `source/latest.c` keeps its
  answers in `/config/kaihen-manager/latest.json`, and the looks beside the screen only ask about what has
  no answer from the last 8 hours (`LATEST_HOURS`). Without that, each start cost two questions, and the
  list one for each installed app, which was soon too much for somebody who opens the app often. The
  catalog does not count.
- What the user presses always asks: Check for update, Update this app, and Update in a row. So there is no
  button to ask about everything again. A failure is not kept. The price: a new release can show up to 8
  hours late.
- An answer from the future does not count, as the console's clock can have been wrong, nor one about
  another repository or file than the catalog has now. What is installed is compared each time.
- Not taken: a file with all versions, made by a GitHub Action, as such an Action stops by itself after 60
  days without a change in its repository; GitHub's web pages, which do not count but are no API; and
  asking with an ETag, which only saves questions with an account.
- Tests against the real GitHub from a computer at home use up the same 60 as the console. `gh` does not.
- The list of apps and plugins has such a look of its own, `lookAppsMain` with `source/latest.c`, in
  the same thread's place. It begins when the list opens, asks once about each installed one that
  says its version and has no answer yet: one question each. Those without an
  answer are asked about when the list opens again, or once a job that has stopped the look is done.
- `latestAsk` works on copies, because the screen's thread can load the catalog and the rows again
  meanwhile. It ends after two failures, so that an offline console does not wait for each.
- A check beside the version says that it is the latest one, and none that this is not known: the
  console is offline, or nothing says the installed version.
- A row with an update keeps its buttons where they are: whoever presses one just then must not hit
  another. So the Update button stays without an update too, and asks again.
- `notesRead` turns the Markdown into plain lines, with a mark before headings. `uiSetNotes`
  breaks them to the screen's width, and keeps pointers into the text. The notes are other
  people's text: nothing in them may reach the screen as a control character.

## The look

- A line of a text that begins with `UI_WARN` is yellow, below a gap: for what must not be missed among the
  rest, such as the check of the autoloader and the `warning` of an app or a plugin. It is the last one, and
  there is only one, or it does not stand out. Only a version with a known problem has a second one, below
  the `warning`.
- Texts are short. A row says what the thing is, or what nobody can guess, such as Ultrahand's
  buttons: never how to open an app or hbmenu, which the user has just done. What to do after an
  installation (`KnownPlugin.use`, the catalog's `after`) shows once, when it is done. Versions before
  3.4.0 have it in the row too. Warnings stay, as short as they can be.
- It follows the logo: its night sky as the background, white, its blue, and thick lines with
  round ends. The colors are in `source/ui.h`. `UI_SELECTED` is darker than the logo's blue, so
  that white text on it is easy to read.
- There are no picture files, and none are needed: `Icons` in `source/ui.c` has each icon as a few
  lines and arcs, and `drawIcon` draws them at any size. Keep the app small.
- `uiMenuMove` and `MenuButtons` belong together: two buttons in each row, the first of them
  larger. The buttons have the order of the `Job_` names in `source/main.c`, and of `Icons`.
- The names of forks and versions can be long. Use `drawTextBlock`, `drawShortened` or
  `fittingSize` for them. `update3.ppm` of the example screens has the longest ones.
- The whole screen is drawn again for each frame. `blendRow` does most of that work.

## Updates of this app, and releases

- The app asks `MANAGER` in the Makefile, `kusan-reveur/kaihen-manager`, for its latest
  release. The repository must stay public for that.
- To make a release: raise `VERSION` in the Makefile, build, test, commit and push, then

      gh release create X.Y.Z build/kaihen-manager.nro -R kusan-reveur/kaihen-manager

  The tag must be `VERSION`, three numbers, and the file must have this name. The app
  refuses a file whose own description has another version than the tag. It does not see
  drafts and prereleases.
- Write what changed in its description, for users: the app shows it before the update.
- Make builds that are only for testing with `make VERSION=X.Y.Z-test`: any release counts as newer
  than that. A test build with the plain number is never offered the release.
- GitHub's API can go on naming the previous release for about a minute after you publish.
- Brewstore's and Sphaira's stores: the entry is `packages/kaihen-manager/manifest.json` in
  `HerXayah/brewstore-repo`, sent as its pull request 52. It follows the latest release by itself, about every
  8 hours. It needs the file name `kaihen-manager.nro` and `icon.jpg` on `main`: do not move these. It installs
  to `/switch`, like the README and `install.py`, so that there is no second copy. By Brewstore's source, it
  does not remove a copy that has updated itself, as that is not the file it installed.
- Publish one only after a clear yes: every copy of the app then offers it.
- `managerInstall` renames the old file to `kaihen-manager-old.nro`, then the new one into
  its place, and deletes the old one. After a power cut in between, hbmenu can open that.
- The app replaces the file that it was opened from (`argv[0]`), else the one in `/switch`.
  hbmenu's loader has read it completely by then, as this app has no RomFS.

## The blacklist

- It replaced a check of whether nintendo.com can be reached (versions 1.2.0 to 1.3.0).
- **Only ever read the lists.** Writing them may get a console banned.
- `blacklistRead` has all decisions and no console calls: the host test covers it.
  `blacklistCheck` reads the console's two lists, its firmware, and the version in use:
  the system's data `0400000000000828`, the download through `bcat:s` for
  `040000000000102E`, and `pl:s` command 106. The formats are on switchbrew.org
  (Shared Database services, BCAT services).
- The console uses the download only when its `version` is higher, and loads it when it starts.
- What could not be read is "unknown" and warns, never "allowed". Keep it so. "There is no
  download" is not an error: `isMissing` has the two results for that.
- The word is "allowed", not "startable": the app does not know whether the game is installed.
- An unknown kind of record counts as blocked. A record about another function than `Launch`
  does not count.
- The IDs in `Games` are of the editions that the public exploits use:
  SmileBASIC 4 `0100C9100B06A000`, demo `0100B4B00F9F6000`; Civilization VII (Switch 1)
  `0100C3601518C000`; Seedsow Lullaby `0100EE5021C9E000`, demo `010042D022AEA000`;
  Minecraft (Switch 1) `0100D71004694000`. Minecraft's Switch 2 edition `04008A90274EC000` is
  left out: the exploit is not for it.
- Not done: comparing a record's game version with the installed one.
- [blacklist-tool](https://github.com/s8n/blacklist-tool) has no license, so none of its code
  can be copied here.
- The screen's thread reads the lists in the menu, and the worker thread in `restartAdvice`,
  never both at once. `restartAdvice` must not run after a reload has begun: the sessions with
  the old HEN are gone then.

## Upstream

    git remote add upstream https://github.com/ouncebrew/kaihen-updater.git
    git fetch upstream && git merge upstream/main

Much of `source/update.c` and `source/main.c` differs by now, and its file functions are in
`source/files.c`: expect conflicts there.

`gh` may pick upstream for pull requests: pass `-R` with this repository's name.

## Test

    sh test.sh KAIHEN_RELEASE_ZIP

It expects Linux. On macOS it needs `brew install minizip json-c openssl@3`, their
folders in `CPATH` and `LIBRARY_PATH`, and GNU's `xargs` and `wc` in `PATH` (`findutils`
and `coreutils`).

### On a console

The easiest way is nxlink, and an agent can do all of it on the computer. Build with
`make VERSION=X.Y.Z-test`. Ask the user to open hbmenu and press Y, or to open Sphaira with NXlink on, and
wait until they say that it is open. Then, as `install.py` sends the app that is in its own folder:

    D=$(mktemp -d) && cp install.py build/kaihen-manager.nro "$D" && python3 "$D/install.py"

It replaces the installed app and opens at once. Say what to try. The way back is Update this app, which
always offers a test build the latest release. nxlink only sends one app: for a plugin's files, use the FTP
server of Sphaira or OunceShell.

## Screenshots

The README's pictures are not from a console. `tests/host_test.c` fills the screens with example
data and `source/ui.c` draws them. After a change to a screen, build `tests/host_test.c` as
`test.sh` does, but with the Makefile's `VERSION` as `MANAGER_VERSION`, then

    python3 tests/screenshots.py TEST TEXT_FONT SYMBOL_FONT

On macOS the two fonts are `Arial.ttf` and `Arial Unicode.ttf` in
`/System/Library/Fonts/Supplemental`. The script gives circled letters the console's codes for
the button symbols. The texts of `source/main.c` are copied into the example data: change both.

**The console's font seems to be wider than Arial.** On a console, a text ran into the button
hints that fits in these pictures. So also draw the screens (`TEST screens TEXT_FONT SYMBOL_FONT`, in an
empty folder) with a Japanese font, such as macOS's Hiragino Sans W4, whose `.ttc` in
`/System/Library/Fonts` has a Japanese name. Look at `unread.ppm` too: it has the longest
blacklist line. `drawFooter` and `drawBlacklist` measure the space that they have.

## What this app leaves out

- No problem report and no log for now. Questions about kaiHEN belong to its own developers, and
  problems with this app to the repository's Issues. The README says where to ask. Add logs when
  such reports need them.
- Mods for games (`/kaihen/contents`) do not belong in this app. KaiMods manages them.
- The catalog has a few homebrew apps that people need. It is no store: hpak, which comes with
  kaiHEN, and Brewstore, which Sphaira shows, have them all.
- A screen for `kaihen.ini`: few people change these settings.
- A list of which versions work with which kaiHEN. The catalog only has those that are known not to.
- Not decided: a check and repair of kaiHEN's files, and plugins from repositories that the user
  adds.

## State

- `main` is 3.8.0, which is not released. It looks for a new version of this app at the start, with a
  loading screen, and asks about it. The question was seen on a console. Users see them from the first release after
  3.8.0. It also shows the free memory below the list of plugins, which nobody has looked at on a console yet. Before
  the release, read it there with the usual plugins and with all stopped: it must change, and the second number
  should be `MEMORY_FULL`. 3.8.0-test2 is on a console for that. It also shows the results and numbers of
  `svcGetInfo` in the place of the list's last line, which is not in this source.
- The latest release is 3.7.0. It adds the proxy of the console's internet
  settings, and names kusan-reveur as the app's author, which hbmenu shows. That was "kaiHEN" before, from the
  app that this one began as, although this project is not affiliated with kaiHEN.
- 3.6.0 no longer offers the versions in the
  catalog's `avoid`. A test build of it was sent to a console before the release, but what was tried there
  is not recorded. On a computer, it chose the right version from GitHub's real list.
- 3.5.0 added Choose a version for apps and plugins, the list notices when a plugin ends by itself, and
  warnings are yellow. On a console, Choose a version put an older Discord Activity back, which then stayed
  on.
- 3.4.1 keeps GitHub's answers for 8 hours, and B also goes back from the screens with only a result, such
  as "No kaiHEN zip found". B does nothing where the button ends the app (`UiView.closes`): after a reload,
  and after an update of this app.
- 3.4.0 added the screen behind Info with tips, the look for updates of apps and plugins when their list
  opens, and apps that are one file in /switch (`nro` in the catalog), which Civ-Autoloader needs: older
  versions do not show it.
- The code of 3.4.0 and 3.4.1 was sent to a console as a test build before the release, but no list of what
  was tried there exists.
- 3.3.0 brought the Open button for apps, and the note about the autoloader. Whether Open works on a
  console is not known yet.
- 3.2.1 exits with + from every screen, but not while the worker thread runs, as it may be replacing
  files. After a reload that leads to the HOME Menu, as the button there does.
- `git log` and the release notes say what each version changed. 2.6.1, 2.7.2 and 2.9.0 were only
  test builds.
- `source/main.c` is not in the host test, so try each change there on a console. 2.8.0 and 3.0.0
  were tried on one Switch 2, but no list of what was tried exists. Of the later versions, only the
  installation of SW2Transfer is known to work there.
- The app has public users since 3.3.0, so a release must not break the update for them. Before each release
  since 3.4.0, all versions from 1.4.0 were built from their tags for a computer (`tests/host_test.c` with
  the real repository names) and updated themselves to the finished file with `manager SERVER ARGV0`, from a
  local server that gave GitHub's own answer with the new tag, size and SHA-256. Those from 3.0.0 also read
  the new catalog. Do the same again when `source/manager.c`, the form of a release or the catalog changes.
- The host test passes on macOS with a made-up kaiHEN zip, also with AddressSanitizer. It only has
  made-up files and blacklists.
- On a computer, the real zips of 20261219.1 and 1.0.0 were installed over each other and went back.
  GitHub's real lists of all three sources and of Ultrahand, and two real blacklists that a user of
  blacklist-tool published, were read correctly.
- It builds without warnings with ounce-devkit in Docker (devkitA64 GCC 16.2.0, libounce 20261127).
  Upstream's source built the same way has the same section sizes as its released NRO.
- **Keep the READMEs short.** Say what a user needs, once; how and why belongs here.
- The README begins with a disclaimer: beta, own risk, not affiliated with kaiHEN. Keep it there. It
  says that the app was tried on one console only: change that when it is no longer true.
- The logo is this project's own: a K with an arrow. `icon.svg` is the original, for the README too,
  and `icon.jpg` is what the NRO carries. After a change, draw the SVG at 256x256 and save it as a
  baseline JPEG without metadata.
- There is no CI.
