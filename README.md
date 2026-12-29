# KaiHEN Manager

Chooses, installs, updates and reloads [kaiHEN](https://github.com/ouncebrew/kaihen) and its forks on Switch 2, without a computer and mostly without restarting the console.

A fork of [KaiHEN Updater](https://github.com/ouncebrew/kaihen-updater) by ouncebrew, renamed and changed since 2026-12-29. It adds the choice between forks and versions. It is not an official kaiHEN project.

<img src="screenshots/menu.png" width="49%"> <img src="screenshots/done.png" width="49%">

(The screenshots are from KaiHEN Updater: they show its name and its shorter menu.)

## Use

There is no release yet: [build](#build) `kaihen-manager.nro`, copy it to `/switch/` on the SD card and open it from hbmenu.

- **Check for update:** gets the latest release from the chosen source and reloads into it.
- **Choose a version:** lists the source's releases, also older ones and prereleases. Releases before 20261128 are left out: they have no version file.
- **Change where kaiHEN comes from:** the official [ouncebrew/kaihen](https://github.com/ouncebrew/kaihen), or a fork: [SeanHeuc/kaihen](https://github.com/SeanHeuc/kaihen), [Ben216k/kaihen](https://github.com/Ben216k/kaihen), or one that you add. The app remembers the choice.
- **Install from release zip:** lists every zip with kaiHEN's files on the root of the SD card, whatever its name, and marks the latest. Choose one to install, and whether to keep or delete the zip.
- **Reload kaiHEN:** use it after replacing kaiHEN's files yourself.

To add a fork, write its `OWNER/NAME` on a line of `/config/kaihen-manager/sources.txt` on the SD card. It needs GitHub releases with a zip of kaiHEN's files. **A kaiHEN can do anything on your console, so only add forks of people that you trust.**

To reload without a restart, both the running kaiHEN and the new one need [hot reload](https://github.com/ouncebrew/kaihen/pull/65). A release without it is installed too, and the app then asks for a restart of the console.

It can be installed beside KaiHEN Updater: the two share no files of their own.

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
