# KaiHEN Manager

Chooses, installs, updates and reloads [kaiHEN](https://github.com/ouncebrew/kaihen) and its forks on Switch 2, without a computer and mostly without restarting the console.

A fork of [KaiHEN Updater](https://github.com/ouncebrew/kaihen-updater) by ouncebrew, renamed and changed since 2026-12-29. It adds the choice between forks and versions, backups, a status of the connection to Google and Nintendo, and updates of the app itself. It is not an official kaiHEN project.

<img src="screenshots/menu.png" width="49%"> <img src="screenshots/done.png" width="49%">

(The screenshots are from KaiHEN Updater: they show its name and its shorter menu.)

> **Not tested on a real console yet.** Its tests run on a computer. Copy the SD card's `kaihen` folder to a computer before you try it.

## Use

Copy `kaihen-manager.nro` to `/switch/` on the SD card and open it from hbmenu. It is in the [latest release](https://github.com/kusan-reveur/kaihen-manager/releases/latest); while there is none, [build](#build) it.

- **Check for update:** gets the latest release from the chosen source and reloads into it.
- **Choose a version:** lists the source's releases, also older ones and prereleases. Releases before 20261128 are left out: they have no version file.
- **Change where kaiHEN comes from:** the official [ouncebrew/kaihen](https://github.com/ouncebrew/kaihen), or a fork: [SeanHeuc/kaihen](https://github.com/SeanHeuc/kaihen), [Ben216k/kaihen](https://github.com/Ben216k/kaihen), or one that you add. The app remembers the choice.
- **Install from release zip:** lists every zip with kaiHEN's files on the root of the SD card, whatever its name, and marks the latest. Choose one to install, and whether to keep or delete the zip.
- **Backups:** goes back to a kaiHEN that you had, or backs up the installed one now.
- **Reload kaiHEN:** use it after replacing kaiHEN's files yourself.
- **Update this app:** gets the latest release of KaiHEN Manager, checks it, replaces the app's own file and opens it again. kaiHEN stays as it is.

To add a fork, write its `OWNER/NAME` on a line of `/config/kaihen-manager/sources.txt` on the SD card. It needs GitHub releases with a zip of kaiHEN's files. **A kaiHEN can do anything on your console, so only add forks of people that you trust.**

To reload without a restart, both the running kaiHEN and the new one need [hot reload](https://github.com/ouncebrew/kaihen/pull/65). A release without it is installed too, and the app then asks for a restart of the console.

### Backups

Before it installs or restores anything, the app copies the installed kaiHEN to `/config/kaihen-manager/backups` on the SD card and checks the copy. Without a good copy it changes nothing. A backup has about 27 MB: kaiHEN's programs and libraries, but not your settings, plugins and mods, which no installation changes. The same kaiHEN is only backed up once, and the newest five are kept.

This app needs a kaiHEN that starts. **When kaiHEN no longer starts, use a computer:**

1. Turn the console off, and put its SD card in the computer.
2. In `/config/kaihen-manager/backups`, open the folder of a kaiHEN that worked. A higher number is newer.
3. Open the `kaihen` folder in it. Copy what is *inside* (`bin`, `lib` and the files) into the `kaihen` folder of the SD card, and replace what is there.

Do not replace the SD card's whole `kaihen` folder: your plugins, settings and mods are in it. The backups folder has these steps in `README.txt` too.

### Connection status

The top right shows which sites the console can reach:

- `google.com: OK` or `NOK`: whether the console is online.
- `nintendo.com: OK (console restart might block kaiHEN)` or `NOK`. While Nintendo can be reached, a system update could install and remove kaiHEN, so do not restart the console.

`nintendo.com: unclear` is rare: something answers, but the console accepts neither site's certificate. Its clock may be wrong. Do not restart it then either.

The app checks when it opens, when you come back to it from the HOME Menu, before it tells you to restart, and when you press Y in the menu. While both are NOK it checks again every 10 seconds. It only connects: it sends no request, and nothing about the console.

**`nintendo.com: NOK` does not prove that a restart is safe.** The servers for system updates are others, which the app does not contact, and an update can have been downloaded before.

### Beside KaiHEN Updater

Both can be installed: they share no files of their own.

## Build

`make`, with [ounce-devkit](https://github.com/ouncebrew/ounce-devkit), `switch-libjson-c` and `switch-zlib`. The result is `build/kaihen-manager.nro`.

Or with Docker, which needs nothing else on the computer:

```sh
git clone https://github.com/ouncebrew/ounce-devkit.git ../ounce-devkit
docker build -t ounce-devkit ../ounce-devkit
docker build -t kaihen-manager-build - < Dockerfile
docker run --rm -v "$PWD:/build/app" -w /build/app kaihen-manager-build make
```

Only the last line is needed for the next builds.

## License

[GPL-2.0-only](LICENSE), as KaiHEN Updater. `third_party/` has its own licenses.
