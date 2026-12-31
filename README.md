<img src="icon.svg" width="128" alt="KaiHEN Manager's logo: a K whose upper arm is an arrow">

# KaiHEN Manager

Installs, updates and reloads [kaiHEN](https://github.com/ouncebrew/kaihen) and its forks on Switch 2, and manages its plugins. No computer needed, and mostly no restart.

> [!WARNING]
> **Beta software. It can break your console. Use it at your own risk**, without any [warranty](LICENSE). It works on the author's Switch 2, and has not been tested on others.

> [!IMPORTANT]
> **We do not develop kaiHEN, its forks, or the plugins and apps, and are not affiliated with them or with Nintendo.** The app downloads them from their authors' GitHub releases. We do not check what they publish.

<img src="screenshots/menu.png" width="49%" alt="The menu, with an available update, and the blacklist's status at the top right"> <img src="screenshots/update.png" width="49%" alt="An update with its release notes">
<img src="screenshots/releases.png" width="49%" alt="The list of a fork's releases"> <img src="screenshots/sources.png" width="49%" alt="The list of sources">
<img src="screenshots/backups.png" width="49%" alt="The list of backups"> <img src="screenshots/blacklist.png" width="49%" alt="What the blacklist says about each game">
<img src="screenshots/updates.png" width="49%" alt="The list of apps and plugins: two have an update, and two have a check as they are up to date"> <img src="screenshots/info_sphaira.png" width="49%" alt="Info about Sphaira: its version, where it is installed, a tip, its release notes, its versions, and a switch that makes it the homebrew menu">

<sub>Example data, drawn on a computer. The console's font looks a little different.</sub>

## Install

You need a Switch 2 that already runs kaiHEN: this app does not hack the console.

The easiest way is to ask an AI agent on your computer, such as Claude Code or Codex: `Help me install https://github.com/kusan-reveur/kaihen-manager on my Switch 2`. Or follow these steps:

1. **Before the console goes online, set its DNS to [90DNS](https://gitlab.com/a/90dns#usage-on-switch), or to a private DNS that blocks Nintendo, and turn off IPv6.** Otherwise it may be banned.
2. Install the app in one of these ways:
   - **With the SD card in your computer:** copy `kaihen-manager.nro` from the [latest release](https://github.com/kusan-reveur/kaihen-manager/releases/latest) to `/switch/` on the card. Easiest while you set up kaiHEN.
   - **Over your network, with Python 3.9 or newer:** on the console, open hbmenu and press Y, or open Sphaira with NXlink on (in its menu, under Network). Leave that open. On your computer, download [install.py](https://github.com/kusan-reveur/kaihen-manager/blob/main/install.py) and run `python3 install.py`, or `py install.py` on Windows. It installs the latest release and opens it.
   - **Over your network, with an FTP app** such as FileZilla: open OunceShell from hbmenu, which comes with kaiHEN, and press −. Connect to the address that it shows, and copy `kaihen-manager.nro` to `/switch/`.
3. Later, open it from hbmenu.

## What it does

- **Updates kaiHEN** and hbmenu to the latest release, shows the release notes first, and reloads without a restart if both versions can. Before you restart the console, check that your autoloader supports the new version. Another menu in place of hbmenu stays.
- **Installs other versions**, also older ones, or a release zip from the root of the SD card, which works offline.
- **Forks:** choose the official kaiHEN, [SeanHeuc's](https://github.com/SeanHeuc/kaihen) or [Ben216k's](https://github.com/Ben216k/kaihen). To add your own, write its `OWNER/NAME` into `/config/kaihen-manager/sources.txt`.
- **Plugins:** installs, updates, starts, stops and deletes them.
- **Shows which apps and plugins have an update** when you open their list. Info says where each one is installed, with tips, and can install an older version. Versions with a known problem are not offered.
- **[Sphaira](https://github.com/NaGaa95/sphaira):** installs, updates and opens this homebrew menu. A switch makes it your menu, or puts hbmenu back.
- **[SW2Transfer](https://github.com/Rodpad/SW2Transfer):** installs, updates and opens this app, which sends files to and from a web browser on your network. Set a password in it. Uploads from Safari [stop after a few seconds](https://github.com/Rodpad/SW2Transfer/issues/5): use another browser.
- **[Civ-Autoloader](https://github.com/SeanHeuc/civ-autoloader):** installs, updates and opens this app, which updates a Civ VII loader that you already have. Check first that the new loader supports your kaiHEN. It has a [small risk of a brick](https://github.com/SeanHeuc/civ-autoloader/blob/main/BRICK_RISKS.md).
- **Backups:** keeps your last three kaiHENs.
- **Blacklist:** shows whether Nintendo's list on your console blocks the games that can start kaiHEN: SmileBASIC, Civ 7, Seedsow and Minecraft. If yours is blocked, do not restart the console.
- **Updates itself.**
- **Proxy:** downloads go through the one in the console's internet settings, if it is on.

## Plugins

Needs the official kaiHEN from 1.0.0, SeanHeuc's from 20261208.1, or Ben216k's from 20261207.chlorine. With some autoloaders, plugins do not load after a restart of the console.

The app can install these, and more plugins and apps as they come into the [kaiHEN catalog](https://github.com/kusan-reveur/kaihen-catalog):

- [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) by ppkantorski, an overlay that opens on top of any game: press ZL + ZR + Down, or hold the C button.
- [Discord Activity](https://github.com/Pyro1992/switch2-discord-activity) by Pyro1992, which shows your game as your Discord status. It asks Nintendo's web store for names and icons, also when your DNS blocks Nintendo.

Copy others to `/kaihen/plugins` on the SD card yourself. The switch in each row is the automatic start with kaiHEN. Your settings stay when you update a plugin.

## Backups

The app makes one before it changes kaiHEN. Your settings, plugins and mods are not in it, and no installation touches them.

If kaiHEN no longer starts, use a computer:

1. On the SD card, open the newest folder that worked in `/config/kaihen-manager/backups`.
2. Copy what is **inside** its `kaihen` folder into the SD card's `kaihen` folder. Do not replace the whole folder.
3. If there is an `hbmenu.nro`, copy it to the root of the SD card.

## Problems

- Sphaira is your menu and does not start: on a computer, copy `/switch/hbmenu.nro` over `/hbmenu.nro` on the SD card.
- With this app: [open an issue](https://github.com/kusan-reveur/kaihen-manager/issues) with the exact message, and your versions of the app, kaiHEN and the firmware.
- With kaiHEN, a fork, an autoloader, a plugin or another app: ask the people who make it.

## Build

`make`, with [ounce-devkit](https://github.com/ouncebrew/ounce-devkit), `switch-libjson-c` and `switch-zlib`. Or with Docker:

```sh
git clone https://github.com/ouncebrew/ounce-devkit.git ../ounce-devkit
docker build -t ounce-devkit ../ounce-devkit
docker build -t kaihen-manager-build - < Dockerfile
docker run --rm -v "$PWD:/build/app" -w /build/app kaihen-manager-build make
```

[AGENTS.md](AGENTS.md) explains the code.

## License

[GPL-2.0-only](LICENSE). A fork of [KaiHEN Updater](https://github.com/ouncebrew/kaihen-updater) by ouncebrew, changed since 2026-12-29. The idea of the blacklist check is from [blacklist-tool](https://github.com/s8n/blacklist-tool). `third_party/` has its own licenses.
