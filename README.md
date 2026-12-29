# KaiHEN Manager

Updates or reloads [kaiHEN](https://github.com/ouncebrew/kaihen) on Switch 2 without restarting the console.

A fork of [KaiHEN Updater](https://github.com/ouncebrew/kaihen-updater) by ouncebrew, renamed on 2026-12-29. So far only the name differs. It is not an official kaiHEN project.

<img src="screenshots/menu.png" width="49%"> <img src="screenshots/done.png" width="49%">

(The screenshots are from KaiHEN Updater and still show its name.)

## Use

There is no release yet: [build](#build) `kaihen-manager.nro`, copy it to `/switch/` on the SD card and open it from hbmenu.

- **Check for update:** downloads the latest kaiHEN and reloads into it.
- **Install from release zip:** lists every zip with kaiHEN's files on the root of the SD card, whatever its name, and marks the latest. Choose one to install, and whether to keep or delete the zip.
- **Reload kaiHEN:** use it after replacing kaiHEN's files yourself.

Needs a kaiHEN with [hot reload](https://github.com/ouncebrew/kaihen/pull/65).

It can be installed beside KaiHEN Updater: the two share no files of their own.

## Build

`make`, with [ounce-devkit](https://github.com/ouncebrew/ounce-devkit), `switch-libjson-c` and `switch-zlib`. The result is `build/kaihen-manager.nro`.

## License

[GPL-2.0-only](LICENSE), as KaiHEN Updater. `third_party/` has its own licenses.
