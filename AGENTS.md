# Notes for contributors and coding agents

KaiHEN Manager is a homebrew app for Switch 2, in C. It is a fork of
[ouncebrew/kaihen-updater](https://github.com/ouncebrew/kaihen-updater), made on
2026-12-29 from upstream commit `b3f1271`. What it does and how to build it:
[README.md](README.md).

## Layout

- `source/main.c`: the worker thread, the reload of kaiHEN, input and the main loop
- `source/update.c`: finds, downloads, checks and installs kaiHEN releases
- `source/http.c`: a small HTTP client
- `source/ui.c`: draws the screens
- `tests/`, `test.sh`: the host test, which needs no console
- `third_party/`: copies of other projects' files; do not edit them

## Names

- The app is called "KaiHEN Manager" on screen, `kaihen-manager` in file names, and
  `KaiHEN-Manager` as the HTTP user agent.
- Its temporary folder on the SD card is `/kaihen/kaihen-manager`. `test.sh` checks that
  nothing is left in it, so change both together.
- `Update...` in the code means an update of kaiHEN, not the app's old name. It was kept
  so that upstream's changes still merge easily.
- kaiHEN itself still comes from `ouncebrew/kaihen` (`REPOSITORY` in the Makefile).

## Upstream

    git remote add upstream https://github.com/ouncebrew/kaihen-updater.git
    git fetch upstream && git merge upstream/main

`gh` may pick upstream for pull requests: pass `-R` with this repository's name.

## Test

    sh test.sh KAIHEN_RELEASE_ZIP

It expects Linux. On macOS it needs `brew install minizip json-c openssl@3`, their
folders in `CPATH` and `LIBRARY_PATH`, and GNU's `xargs` and `wc` in `PATH` (`findutils`
and `coreutils`).

## State

- The repository is private: the fork is for its owner's own use.
- The host test passes, on macOS and with a made-up kaiHEN zip.
- The renamed app has not been built with ounce-devkit or run on a console yet.
- The screenshots are upstream's and show the old name. The icon is upstream's too.
- There is no release and no CI.
