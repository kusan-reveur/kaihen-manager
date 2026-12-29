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
- `source/files.c`, `source/paths.h`: files and paths that several of these use
- `source/manager.c`: the updates of this app itself
- `source/github.c`: asks GitHub's API, and downloads with a check of the SHA-256
- `source/http.c`: a small HTTP client
- `source/network.c`: whether Google and Nintendo can be reached, and what the screen says
- `source/ui.c`: draws the screens
- `tests/`, `test.sh`: the host test, which needs no console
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
- Some releases also have a zip of another version: `rankZip` leaves it out.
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
- It has everything in `kaihen/bin` and `kaihen/lib`, `system.json`, `bootstrap.bin`, and any
  other file that the installation is about to replace.
- A restoration leaves exactly the backup's files in those places, also without files that
  came later. They are in the backup that was made just before.
- The SD card ignores case in names, so `hasFile` does too.

## Updates of this app, and releases

- The app asks `MANAGER` in the Makefile, `kusan-reveur/kaihen-manager`, for its latest
  release. The repository must stay public for that.
- To make a release: raise `VERSION` in the Makefile, build, test, commit and push, then

      gh release create 1.3.0 build/kaihen-manager.nro -R kusan-reveur/kaihen-manager

  The tag must be `VERSION`, three numbers, and the file must have this name. The app
  refuses a file whose own description has another version than the tag. It does not see
  drafts and prereleases.
- Ask the owner before you publish one: every copy of the app then offers it.
- `managerInstall` renames the old file to `kaihen-manager-old.nro`, then the new one into
  its place, and deletes the old one. After a power cut in between, hbmenu can open that.
- The app replaces the file that it was opened from (`argv[0]`), else the one in `/switch`.
  hbmenu's loader has read it completely by then, as this app has no RomFS.

## The connection status

- The owner chose two lines, OK or NOK, for `google.com` and `nintendo.com`, and not to
  contact Nintendo's update servers. Keep it so.
- It is a TLS connection without a request, not an ICMP ping: DNS blockers can answer in
  Nintendo's place, and only the certificate tells them apart. Google is the reference: when
  its certificate is accepted and Nintendo's is not, Nintendo is blocked. When neither is, the
  clock can be wrong, so the status is "unclear" and warns.
- The app never says that a restart is safe, and `nintendo.com: NOK` is not green.
- `checkMain` in `source/main.c` runs beside the menu. `socketInitialize` works for one
  thread at a time, so the worker thread waits for it first. Nothing else may open sockets.
- hbmenu takes the program's memory back at the exit. `endCheck` waits for the check, or
  closes the whole program when it takes too long, as a slow DNS server can make it.
- Texts that ask for a restart use `restartAdvice` where they can, which checks again. It
  must not run after a reload has begun: the sessions with the old HEN are gone then.
  There the red line at the top right still shows the last status.
- `F_GETFL` may not be allowed on the console: `connectSoon` does without it.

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

## State

- The repository is public since 2026-12-29. Its owner made it for their own use.
- The host test passes on macOS with a made-up kaiHEN zip, also with AddressSanitizer. The
  release lists were also checked against the three real sources.
- It builds without warnings with ounce-devkit in Docker (devkitA64 GCC 16.2.0, libounce
  20261127), on 2026-12-29. Upstream's source built the same way has the same section
  sizes as its released NRO.
- It has not been run on a console yet. Reloading from one fork into another is untested, and
  so is the connection status with the console's own TLS: the host test has none. Both sites'
  certificate authorities are in libounce's list of the console's.
- The screenshots are upstream's and show the old name and menu. The icon is upstream's too.
- Opening the new version after an update of this app is untested as well.
- There is no CI. For releases see GitHub: on 2026-12-29 there was none.
