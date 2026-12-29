# Notes for contributors and coding agents

KaiHEN Manager is a homebrew app for Switch 2, in C. It is a fork of
[ouncebrew/kaihen-updater](https://github.com/ouncebrew/kaihen-updater), made on
2026-12-29 from upstream commit `b3f1271`. What it does and how to build it:
[README.md](README.md).

## Layout

- `source/main.c`: the worker thread, the reload of kaiHEN, input and the main loop
- `source/update.c`: finds, compares, downloads, checks and installs kaiHEN releases
- `source/sources.c`: the list of sources, the chosen one, and what was installed
- `source/backup.c`: copies of the installed kaiHEN
- `source/plugins.c`: the plugins on the SD card, their versions and automatic start, and
  deleting them
- `source/nso.c`: finds texts in kaiHEN's program and in plugins, which are packed
- `source/known.c`: the plugins that the app installs and updates, with their texts, and the
  check of their releases
- `source/ultrahand.c`, `source/hometiles.c`: what is special about Ultrahand and Home Tiles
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
- `tests/qr.py`: reads the QR codes of `source/qr.c` in its own way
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
  the Makefile, `ouncebrew/kaihen`; the others are in `BuiltIn` in `source/sources.c`.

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
  `bareVersion` drops the "v" of tags such as v1.1.0 before anything compares them. A tag that
  is no version, such as "stable", is offered unless it is the installed one.
- The owner asked for a "force install" button. There is none, on purpose, and the owner agreed:
  what is still refused is a damaged download, a zip without HEN, and an installation that cannot
  be backed up or finished. Better remove a check that is too strict than add a way around it.
- The real `kaihen_1_0_0.zip` is the zip of 20261201.1 with new programs in it. Its `system.json`
  still says "20261201.1" and has no `hen_reload`, which 2.7.0 refused on the owner's console. So
  the tag of a release counts, not the version in its zip, and for a zip on the SD card a name
  such as `kaihen_1_0_0.zip` (`readNameVersion`). Without `hen_reload`, HEN's program tells
  whether it has hot reload (`RELOAD_REPORT`). `correctSystemFile` writes both into the installed
  `system.json`, as everything else reads them there. A HEN also refuses by itself to reload into
  one that cannot take over.
- That zip has `bootstrap.bin` only beside `sdcard/`, not on the card as kaiHEN's source says.
  Loaders that read it from the card miss it after a copy by hand; this app puts it there.
- `third_party/libkaihen` has protocol 14, and 1.0.0 has 15, which only adds to it.
- The owner wants hbmenu updated with kaiHEN, since 2.7.0. Every release's `sdcard/hbmenu.nro`
  goes to `/hbmenu.nro` (`HBMENU_FILE`), also an older one from a fork. `hasOtherMenu` keeps a
  menu whose name does not end with "hbmenu": ouncebrew's is "nx-hbmenu", and Sphaira is
  "sphaira". By its source, the new menu copes with a kaiHEN that lacks its commands.
- Some releases also have a zip of another version: it is left out when another one fits. The
  official 1.0.0 has `kaihen_1_0_0.zip`, not `kaiHEN-1.0.0.zip`: up to 2.6.0 the app did not see
  that release.
- After a console restart another program, the autoloader, starts kaiHEN: it runs `bootstrap.bin`
  and RO. The notes of 1.0.0 say that most need an update for it, so `updateNeedsNewLoader` adds
  `LOADER_WARNING` to the questions before it is installed over an older one. The reason is not
  known. By the source on 2026-12-29, what loaders use did not change since 20261201.1: the
  arguments (`bootstrap/source/startup.hpp`), the size limit of `bootstrap.bin`, and the paths. HEN now starts the plugins, not the bootstrap. Civ-Autoloader 1.7.7 and seedsow-semi-untethered
  read all files from the SD card, so they may work as they are; nobody had said so yet. When
  loaders are known to work, change the warning and the README.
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
- Start, stop and restart are HEN's `RunPluginAction`, in `source/main.c`. The owner wants the
  whole Plugins screen blocked for kaiHENs without it. `pluginsWork` asks the running HEN with
  `GetPluginProcess`, which came in the same releases; the name need not exist.
  `HEN_PROTOCOL_VERSION` is 14 with and without. The menu then says "They need a newer kaiHEN",
  and names the first releases that can, the official one since 1.0.0.
- A plugin is only ended by force after it did not close in 5 seconds, and the user said so. The
  questions about that and about deleting begin on the harmless button.
- The buttons are in each plugin's row, always at the same place (`Controls` in `source/ui.c`,
  `UiControl`), and work with the arrows and A, and by touch. The owner found the X and Y Buttons
  for this in 2.1.0 weird, and did not want a page for each plugin either. While HEN starts or
  stops one, the list stays on the screen (`staying` in `runScreen`).
- Ben216k's 20261227.chlorine has plugins that are parts of games (`"attach": true`). HEN does not
  start these.

## Plugins that the app installs

- They have fixed rows at the top of the list, in the order of `Known` in `source/known.h`. For
  another one, add it there and to `KnownPlugins`, with its own installation. `source/main.c`
  only differs where it says `Known_…`.
- Their row has the plugin's buttons too, as the owner missed them there in 2.4.0. `fillPlugins`
  then leaves out the plugin's own row, and `g_row_plugins` says which plugin a row has. The user
  only sees the name in `KnownPlugins` (`pluginTitle`).
- `knownCheck` looks through the releases for the newest one with the files.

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

- It is `ItsNerisma/sw2-home-tiles`, GPL-2.0-only as its README says. Its releases have loose
  files: the plugin, and since 0.2.0 `sw2-tile-manager.nro`, which hides tiles. Only read it, and
  copy no code from it.
- It needs firmware 23.0.1 (`knownFits`): with another one the app warns, selects "Not now", does
  not start it, and turns its automatic start off. It also needs a kaiHEN with `henGetFilesystemProcess` and cooperative stops.
  By their source, all that open the Plugins screen have both.
- Nothing in its files says a version. `config/kaihen-manager/home-tiles.txt` has the version and
  the plugin's SHA-256. It counts while the hash is right, and `homeTilesRecognize` writes it when
  the user had copied the release's file.
- `/switch/sw2-home-tiles/config` is the user's, and can have private keys in it: never delete,
  show or send it. `ids.txt` links apps to tiles, so an update copies it, as its README asks.
- It needs no console restart (its README has one, as a copied plugin only starts with kaiHEN): it
  looks for homebrew every 5 seconds, and adds and removes the menu's records while the console
  runs. But it patches the FS process, and these patches stay when it stops or kaiHEN reloads. It
  goes on with its own. With others, also those of its 0.1.0, it writes "reboot required" to its
  log and makes no tiles. Read in the source of 0.2.0 on 2026-12-29, not tried.
- One of those others is `seedswap-sig`, SeedSwap's plugin for games on the HOME Menu: both change
  the two header checks, the NCA reader and the code info in FS. Home Tiles gives up when SeedSwap
  was first. When it was first itself, SeedSwap leaves these places alone, and its games fail the
  header check. So `knownFits` also warns when that plugin is there (`HOME_TILES_RIVAL`). Look
  again when one of the two changes this.
- The owner's console had this on 2026-12-29, with Home Tiles first. `/kaihen/seedswap-sig-status.txt`
  then says `found: 0x34`, `already patched: 0x10` and "FS's code verification data was already
  changed by something else": both header checks and the code info are taken, which SeedSwap needs
  for HOME, and the reader is the same in both. Without Home Tiles, `found` should be `0x3f`.
  Stopping or deleting Home Tiles is not enough: its patches stay until the console restarts. The
  owner confirmed that: SeedSwap worked again only after a restart without Home Tiles. When both
  start with kaiHEN, Home Tiles is usually first, as SeedSwap's plugin waits for LayeredFS.
- A changed Home Tiles could live with SeedSwap, by the source of both on 2026-12-29. The reader
  patch is the same. The code info patches only differ in the 8-byte mark that they look for: with
  SeedSwap's mark in its tiles, that one would be the same too. The two header checks are the hard
  part: SeedSwap lets everything pass (NOP), Home Tiles only its tiles, and it stamps their storage
  there for later reads. That stamp needs another place in FS, so FS 23.0.1's code and tests on a
  console. Changing SeedSwap's plugin alone does not last: SeedSwap puts its own copy back.
- After an update the app does not restart it by itself: its README asks to close apps that were
  opened from a tile, and this app can be one. When it stops, it keeps the tile of a running app.

## The Info page

- `loadInfo` in `source/main.c`, `drawInfo` in `source/ui.c`. The owner wanted it for Ultrahand and
  the sources of kaiHEN (Home Tiles has it too), with only the latest release notes, and a QR code for everything else.
- libounce has functions for the console's own browser (`webPageCreate`). They are not used: nobody
  has tried them on Switch 2, and it is unknown what else that browser contacts.
- The rows of the sources have two buttons since then, Choose and Info. Info is at the row's end
  there, and at the left of the buttons for `Known` plugins (`controlRect` in `source/ui.c`).
- macOS's own scanner read the codes on the drawn screens, on 2026-12-29.

## The update check beside the menu, and release notes

- `lookMain` in `source/main.c` runs in a thread of its own when the app opens, when another
  source is chosen, and when the menu comes back while something is not known yet. It only
  asks GitHub, with `updateLatest` and `managerCheck`.
- `source/sources.c` keeps its state in static variables and belongs to the screen's thread
  while the menu is there. So `lookMain` gets the source's name, and `showLatest` compares the
  release with the installed kaiHEN afterwards, with `updateCompare`.
- `source/http.c` has static buffers, and sockets are for one thread at a time: the worker
  thread waits until `lookMain` has ended. Nothing else may open sockets.
- hbmenu takes the program's memory back at the exit. `endLook` waits up to 3 seconds, then
  closes the whole program instead, as a slow server can make it.
- A failure of this check is never shown: the console may be offline on purpose.
- `HTTP_BEFORE_ONLINE` in `source/http.h` ends every error of a console that may be offline: the
  owner wants users to block Nintendo (90DNS or a private DNS) before they connect. IPv6 must be
  off as 90DNS's guide says for Switch 2. On 2026-12-29 both of its servers resolved GitHub's
  names and blocked Nintendo's.
- Each start costs two of the 60 questions per hour that GitHub allows an address.
- `notesRead` turns the Markdown into plain lines, with a mark before headings. `uiSetNotes`
  breaks them to the screen's width, and keeps pointers into the text. The notes are other
  people's text: nothing in them may reach the screen as a control character.

## The look

- It follows the logo: its night sky as the background, white, its blue, and thick lines with
  round ends. The colors are in `source/ui.h`. `UI_SELECTED` is darker than the logo's blue, so
  that white text on it is easy to read.
- There are no picture files, and none are needed: `Icons` in `source/ui.c` has each icon as a few
  lines and arcs, and `drawIcon` draws them at any size. The owner wants the app to stay small.
- `uiMenuMove` and `MenuButtons` belong together: two buttons in each row, the first of them
  larger. The buttons have the order of the `Job_` names in `source/main.c`, and of `Icons`.
- The names of forks and versions can be long. Use `drawTextBlock`, `drawShortened` or
  `fittingSize` for them. `update3.ppm` of the example screens has the longest ones.
- The whole screen is drawn again for each frame. `blendRow` does most of that work.

## Updates of this app, and releases

- The app asks `MANAGER` in the Makefile, `kusan-reveur/kaihen-manager`, for its latest
  release. The repository must stay public for that.
- To make a release: raise `VERSION` in the Makefile, build, test, commit and push, then

      gh release create 2.7.2 build/kaihen-manager.nro -R kusan-reveur/kaihen-manager

  The tag must be `VERSION`, three numbers, and the file must have this name. The app
  refuses a file whose own description has another version than the tag. It does not see
  drafts and prereleases.
- Write what changed in its description, for users: the app shows it before the update.
- GitHub's API can go on naming the previous release for about a minute after you publish.
- Ask the owner before you publish one: every copy of the app then offers it.
- `managerInstall` renames the old file to `kaihen-manager-old.nro`, then the new one into
  its place, and deletes the old one. After a power cut in between, hbmenu can open that.
- The app replaces the file that it was opened from (`argv[0]`), else the one in `/switch`.
  hbmenu's loader has read it completely by then, as this app has no RomFS.

## The blacklist

- It replaced a check of whether nintendo.com can be reached (versions 1.2.0 to 1.3.0), as the
  owner asked. The owner also chose the four games.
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

## Screenshots

The README's pictures are not from a console. `tests/host_test.c` fills the screens with example
data and `source/ui.c` draws them. After a change to a screen, build `tests/host_test.c` as
`test.sh` does, but with the Makefile's `VERSION` as `MANAGER_VERSION`, then

    python3 tests/screenshots.py TEST TEXT_FONT SYMBOL_FONT

On macOS the two fonts are `Arial.ttf` and `Arial Unicode.ttf` in
`/System/Library/Fonts/Supplemental`. The script gives circled letters the console's codes for
the button symbols. The texts of `source/main.c` are copied into the example data: change both.

**The console's font seems to be wider than Arial.** The owner saw a text run into the button
hints that fits in these pictures. So also draw the screens (`TEST screens TEXT_FONT SYMBOL_FONT`, in an
empty folder) with a Japanese font, such as macOS's Hiragino Sans W4, whose `.ttc` in
`/System/Library/Fonts` has a Japanese name. Look at `unread.ppm` too: it has the longest
blacklist line. `drawFooter` and `drawBlacklist` measure the space that they have.

## State

- The repository is public since 2026-12-29. Its owner made it for their own use.
- The host test passes on macOS with a made-up kaiHEN zip, also with AddressSanitizer. The
  release lists were also checked against the three real sources.
- It builds without warnings with ounce-devkit in Docker (devkitA64 GCC 16.2.0, libounce
  20261127), on 2026-12-29. Upstream's source built the same way has the same section
  sizes as its released NRO.
- The owner said on 2026-12-29, just after the release of 2.0.0, that it works on their Switch 2.
  They did not say which functions they tried. Nothing is known about reloading from one fork
  into another, reading the console's blacklist, the thread of the update check, or scrolling by
  touch. `source/main.c` is not in the host test, so ask the owner about these before you rely
  on them.
- The owner has updated this app many times, as they said on 2026-12-29, and does not need a test
  of updating from older versions before a release. `test.sh` still covers `source/manager.c`.
- 2.1.0, with the plugins, 2.2.0, with the buttons in their rows, and 2.3.0, with their versions,
  were released on 2026-12-29 before anybody confirmed that they work on a console. The README and
  the release notes say so: change the README when the owner has confirmed it. The host test
  covers `source/plugins.c`, but not what `source/main.c` asks HEN. The code of 1.4.0, 1.5.0,
  2.0.0, 2.1.0 and 2.2.0 updated to the released 2.3.0 on a computer.
- 2.4.0, with Ultrahand, was released on 2026-12-29 too. Ultrahand's real list of releases was read
  correctly, and gave the prerelease 2.7.0. The installation was only tested with made-up zips that
  have the names of the real one's files, not with the real one or on a console.
- 2.4.1, with all buttons in Ultrahand's row, was released on 2026-12-29 too. Nobody has confirmed
  yet that these buttons work on a console.
- 2.5.0, with the Info page, was released on 2026-12-29 too. Nobody has confirmed yet that the page
  works on a console, or that a phone reads the code from its screen.
- 2.6.0, with Home Tiles and the blocked Plugins screen, was released on 2026-12-29 too. The
  real list of releases was read correctly, and gave 0.2.0. The installation was only tested with
  made-up files, not with the real ones or on a console.
- 2.7.0 warns about SeedSwap's plugin, no longer asks for a needless console restart, finds kaiHEN
  1.0.0 and warns about its autoloader, and installs hbmenu. It was released on 2026-12-29, and
  2.6.1 never was: the owner had two builds with that number. Nobody has confirmed yet that
  installing 1.0.0 or hbmenu works on a console; the owner wants to check that. It
  refused the real `kaihen_1_0_0.zip`, as the owner found.
- 2.7.1 installs that zip, and was released on 2026-12-29 too. On a computer, the host test
  installed the real one over the real 20261219.1, reloadable and with the right files, and went
  back. Nobody has confirmed yet that it works on a console.
- 2.7.2 no longer depends on names and `system.json`, as the notes on sources say. It is not
  released yet. With GitHub's real lists of all three sources it finds the same releases as
  2.7.1, and it installed the real zips of 20261219.1 and 1.0.0 on a computer, the latter also
  without its `system.json`. Not tried on a console.
- The host test uses made-up blacklists; two real ones that a user of blacklist-tool published
  were read correctly on 2026-12-29.
- The README begins with the owner's disclaimer: beta, own risk, not affiliated with kaiHEN. Keep
  it there. It says that the app was tried on one console only: change that when it is no longer
  true.
- The logo is this project's own, chosen by the owner: a K with an arrow. `icon.svg` is the
  original, for the README too, and `icon.jpg` is what the NRO carries. After a change, draw
  the SVG at 256x256 and save it as a baseline JPEG without metadata.
- There is no CI. The first release is 1.4.0, of 2026-12-29.
