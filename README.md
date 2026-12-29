<img src="icon.svg" width="128" alt="KaiHEN Manager's logo: a K whose upper arm is an arrow">

# KaiHEN Manager

> [!WARNING]
> **This is beta software. It can break your console. Use it at your own risk.**
>
> It changes the files of a homebrew enabler. The author tested version 2.8.0 on their own Switch 2, and it works there. We know of nobody who has tried it on another console, and its automatic tests run on a computer. Nobody is liable for a console that no longer starts, a ban, or lost data. There is no warranty: see the [license](LICENSE). Copy the SD card's `kaihen` folder to a computer before you try it.

> [!IMPORTANT]
> **We do not develop or provide kaiHEN, and are not affiliated with it.** This is an independent app. It downloads kaiHEN from the GitHub releases of its own developers, or of the fork that you choose, and plugins from those of their authors. We do not check, change or support what they publish. We are not affiliated with those projects, KaiHEN Updater, Nintendo, or the makers of the games named here either.

Chooses, installs, updates and reloads [kaiHEN](https://github.com/ouncebrew/kaihen) and its forks on Switch 2, without a computer and mostly without restarting the console.

A fork of [KaiHEN Updater](https://github.com/ouncebrew/kaihen-updater) by ouncebrew, renamed and changed since 2026-12-29. It adds the choice between forks and versions, backups, plugin management, a [catalog](https://github.com/kusan-reveur/kaihen-catalog) of forks and plugins, a check of Nintendo's blacklist, release notes, and updates of the app itself.

<img src="screenshots/menu.png" width="49%" alt="The menu, with an available update, and the blacklist's status at the top right"> <img src="screenshots/update.png" width="49%" alt="An update with its release notes">
<img src="screenshots/releases.png" width="49%" alt="The list of a fork's releases"> <img src="screenshots/sources.png" width="49%" alt="The list of sources">
<img src="screenshots/backups.png" width="49%" alt="The list of backups"> <img src="screenshots/blacklist.png" width="49%" alt="What the blacklist says about each game">
<img src="screenshots/plugins.png" width="49%" alt="Ultrahand and the list of plugins, with buttons to start, stop, restart and delete them and a switch for the automatic start"> <img src="screenshots/info.png" width="49%" alt="The Info page: a project's latest release notes, and a QR code for its GitHub page">

(Drawn on a computer by the app's own code, with example data. The console's font and button symbols look a little different.)

## Use

Copy `kaihen-manager.nro` to `/switch/` on the SD card and open it from hbmenu. It is in the [latest release](https://github.com/kusan-reveur/kaihen-manager/releases/latest), or [build](#build) it.

- **Check for update:** gets the latest release from the chosen source, installs its kaiHEN and [hbmenu](#hbmenu), and reloads into it.
- **Plugins:** starts, stops, restarts and deletes your plugins, and chooses which ones start with kaiHEN. It can install and update [Ultrahand](#ultrahand) and [others](#plugins-from-the-catalog) too. It needs a [newer kaiHEN](#plugins).
- **Choose a version:** lists the source's releases, also older ones and prereleases. Releases before 20261128 are left out.
- **Change where kaiHEN comes from:** the official [ouncebrew/kaihen](https://github.com/ouncebrew/kaihen), or a fork: [SeanHeuc/kaihen](https://github.com/SeanHeuc/kaihen), [Ben216k/kaihen](https://github.com/Ben216k/kaihen), others that come into the [catalog](#sources), or one that you add. The app remembers the choice.
- **Install from release zip:** lists every zip with kaiHEN's files on the root of the SD card, whatever its name, and marks the latest. Choose one to install, and whether to keep or delete the zip.
- **Backups:** goes back to a kaiHEN that you had, backs up the installed one now, or deletes a backup.
- **Reload kaiHEN:** use it after replacing kaiHEN's files yourself.
- **Update this app:** gets the latest release of KaiHEN Manager, checks it, replaces the app's own file and opens it again. kaiHEN stays as it is.

To reload without a restart, both the running kaiHEN and the new one need [hot reload](https://github.com/ouncebrew/kaihen/pull/65). A release without it is installed too, and the app then asks for a restart of the console.

### kaiHEN 1.0.0 and your autoloader

kaiHEN is gone after every restart of the console. An autoloader, such as the ones for Civilization VII, Minecraft or Seedsow Lullaby, or [ns2jb](https://github.com/ouncebrew/ns2jb) with SmileBASIC 4, then starts it again. They are not a part of kaiHEN, and other people make most of them.

[The notes of kaiHEN 1.0.0](https://github.com/ouncebrew/kaihen/releases/tag/1.0.0) say that most autoloaders need an update to start it, and that only SmileBASIC 4 is officially supported. So **look at your autoloader's page before you install 1.0.0**. The app reminds you before it installs it over an older one. If your autoloader cannot start it, go back to your old kaiHEN with a [backup](#backups): in the app while kaiHEN still runs, or else with a computer.

The zip of 1.0.0 still says in its `system.json` that it is 20261201.1, without hot reload. The app writes the right version there when it installs it, so that other apps see it too. It changes nothing else in kaiHEN's files. A zip without a `system.json` gets one, and its version is "unknown" when its name does not say it either.

### hbmenu

hbmenu is the menu that opens your homebrew. Every kaiHEN release has one, and 1.0.0 has a new one. The app installs it together with kaiHEN, as `/hbmenu.nro` on the SD card, and puts the old one into the backup. An older version, or a fork, brings its own hbmenu, which can be an older one.

If you have another menu in that place, such as Sphaira, the app leaves it alone, and says so.

The other programs in the zip, such as OunceShell, stay as you have them. To get those, copy them from the zip's `sdcard` folder to the SD card with a computer.

### Before you connect the console

**Set the console's DNS to [90DNS](https://gitlab.com/a/90dns), or to a private DNS that blocks Nintendo, and turn off IPv6 in the same settings.** Otherwise the console talks to Nintendo, which may ban it or send it a system update. The app shows this warning when it finds no connection.

Follow [90DNS's own steps](https://gitlab.com/a/90dns#usage-on-switch) exactly: their order matters, and they include a restart of the console, so do this before you start kaiHEN. KaiHEN Manager works with 90DNS, which does not block GitHub. Other people run 90DNS, and no DNS is a guarantee against a ban.

To stay offline, copy a release zip to the SD card with a computer and use **Install from release zip**.

### Update check and release notes

When the app opens, it asks GitHub for the latest release of kaiHEN from the chosen source, and of the app itself. The menu says under **Check for update** and **Update this app** whether there is something new. You can use the menu meanwhile, and nothing is downloaded or installed without a question. Without a connection the menu just does not say anything about updates; the app asks again when you come back to it from the HOME Menu.

It also gets the list of forks and plugins from the [kaiHEN catalog](https://github.com/kusan-reveur/kaihen-catalog), which is on GitHub too. A copy of it stays on the SD card for when there is no connection.

Before every installation from GitHub, also of an older version, the app shows what the release's authors wrote about it. Scroll with Up and Down, or with a finger. Very long notes are cut off: the rest is on GitHub.

### Sources

In the list of sources, **Choose** picks one. **Info** shows the notes of its latest release, and a QR code that opens its full GitHub page on a phone. The console itself does not open web pages.

The forks are in the [kaiHEN catalog](https://github.com/kusan-reveur/kaihen-catalog), so a new one appears without an update of the app. The official kaiHEN is always there. When the fork that you chose is taken out of the catalog, the app goes back to the official one, and asks before it installs anything.

To add a fork yourself, write its `OWNER/NAME` on a line of `/config/kaihen-manager/sources.txt` on the SD card. It needs GitHub releases with a zip of kaiHEN's files, whatever the zip's name. The app looks into it before it installs anything. **A kaiHEN can do anything on your console, so only add forks of people that you trust.**

### Backups

Before it installs or restores anything, the app copies the installed kaiHEN to `/config/kaihen-manager/backups` on the SD card and checks the copy. Without a good copy it changes nothing. A backup has about 27 MB: kaiHEN's programs and libraries and, since 2.7.0, hbmenu, but not your settings, plugins and mods, which no installation changes. The same kaiHEN is only backed up once, and the newest five are kept.

To delete a backup yourself, select it and press X. The app asks first: a deleted backup cannot be brought back. The installed kaiHEN stays as it is.

This app needs a kaiHEN that starts. **When kaiHEN no longer starts, use a computer:**

1. Turn the console off, and put its SD card in the computer.
2. In `/config/kaihen-manager/backups`, open the folder of a kaiHEN that worked. A higher number is newer.
3. Open the `kaihen` folder in it. Copy what is *inside* (`bin`, `lib` and the files) into the `kaihen` folder of the SD card, and replace what is there.
4. If there is an `hbmenu.nro` beside that `kaihen` folder, copy it to the top of the SD card, not into a folder.

Do not replace the SD card's whole `kaihen` folder: your plugins, settings and mods are in it. The backups folder has these steps in `README.txt` too.

### Plugins

This screen only opens when the running kaiHEN can start and stop plugins. The official one from 1.0.0, SeanHeuc's from 20261208.1 and Ben216k's from 20261207.chlorine can. The older official releases cannot.

The list has every plugin in `/kaihen/plugins` on the SD card. To add one, copy it there with a computer, as `NAME.nso` or as a folder `NAME` with `NAME.nso` in it.

Beside a plugin's name is its version, if its file has one. Many plugins have none: kaiHEN has no rule for it. The app looks for updates only of Ultrahand and of the plugins in the catalog, as nothing in the others says where they came from.

Each plugin has its buttons in its row. Touch one, or choose it with the arrows and press A:

- **Start**, **Stop** and **Restart** do that at once.
- **Automatic start** is a switch: whether kaiHEN starts the plugin by itself. This changes nothing that runs now. It counts when kaiHEN starts next, and still does after an update of kaiHEN.
- **The trash can** deletes the plugin and everything in its folder. The app asks first: it cannot be brought back, and backups have no plugins.

#### Ultrahand

[Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) is a menu by ppkantorski that opens over any game. The first row of the Plugins screen installs it, and updates it later. **To open it, press ZL + ZR + Down, or hold the C button for half a second.** Both can be changed in its settings.

- It says that it needs kaiHEN 1.0.0 or newer. With an older one, or a fork whose version is a date, it may not work: the app warns you before it installs it. If it makes trouble, turn off its automatic start or delete it in the list.
- The app takes the newest release that has files for Switch 2 (`sdout-ounce.zip`) from its GitHub page, and checks the download. It takes a prerelease only when no other release has these files.
- **Info** shows the notes of that release, and a QR code for its full GitHub page. This works before you install it, too.
- An update keeps your settings, packages, other overlays and chosen sounds.
- Its row has the same buttons as the other plugins. kaiHEN runs it as the plugin `nx-ovlloader`, which is not in the list a second time.
- After the installation it runs at once.
- **The trash can** deletes its menu and its plugin. Your settings, packages and other overlays stay.

#### Plugins from the catalog

The [kaiHEN catalog](https://github.com/kusan-reveur/kaihen-catalog) lists plugins that the app can install and update. Those that you do not have are at the end of the Plugins screen, with an **Install** button. A new one appears there without an update of the app. Now it has:

| Plugin | |
| --- | --- |
| [Discord Activity](https://github.com/Pyro1992/switch2-discord-activity) by Pyro1992 | Shows your game as your Discord status. It gets the games' names and icons from Nintendo's web store, also when your DNS blocks Nintendo |

- **They are other people's, and a plugin can do anything on your console.** That it is in the list does not mean that we have checked it. Look at its page before you install it: **Info** shows a QR code for that. When there is something that you should know, such as which servers a plugin talks to, the app says it before it installs it, and "Not now" is selected.
- The app takes the newest release from the plugin's GitHub page, checks the download, and installs the plugin with its app and overlay, if it has them. When a release has files in other places, it installs nothing.
- An update keeps the automatic start as you chose it, and files that are not the plugin's own. It removes the ones that the new version no longer has.
- If you copied the plugin there yourself, the app cannot tell which release it is, and offers the newest one.
- **The trash can** deletes the plugin, everything in its folder, and what the app installed with it. Settings that it keeps elsewhere stay.

To suggest a plugin or a fork, [open an issue in the catalog](https://github.com/kusan-reveur/kaihen-catalog/issues).

#### When something does not work

When a plugin does not close within 5 seconds, the app asks whether to end it at once. When kaiHEN could not start one, the list says why.

How the automatic start is turned off depends on the installed kaiHEN, and the app does what that one needs: a file `flags/manual.flag` in the plugin's folder, `"auto_start": false` in its `toolbox.json`, or, for versions without plugin folders, moving `NAME.nso` into a folder.

### Blacklist

After a restart of the console, kaiHEN has to be started again with a game. Nintendo's blacklist can keep a game from starting, so a restart can lock you out of kaiHEN. The top right shows the games that kaiHEN can be started with:

- `allowed`: the blacklist on this console does not block it. The app does not check whether you have the game.
- `blocked`: it does. **Do not restart the console if you start kaiHEN with this game.**
- `unknown`: a list could not be read, so do not rely on a restart either.

| Name | Game |
| --- | --- |
| SmileBASIC | SmileBASIC 4, and its demo |
| Civ 7 | Sid Meier's Civilization VII for Switch 1 |
| Seedsow | Seedsow Lullaby, and its demo |
| Minecraft | Minecraft for Switch 1 |

Press Y in the menu to read the list again and to see the reasons: up to which system version a game is blocked, whether that is only the full game or only the demo, and whether the console already uses this list or only after its next restart. "Blocked without an update of the game" does not look at the version that you have.

The console has one list from its system, and can download a newer one by itself while it is online. The app reads both, and shows what the newer one says. It never changes them and connects to nothing for this.

**`allowed` is about the list that is on the console now.** While the console can reach Nintendo, it can download another list or a system update at any time, also just before a restart.

According to [switchbrew](https://switchbrew.org/wiki/Shared_Database_services#FunctionBlackList), the download of 2026-11-12 (list 13) blocks SmileBASIC 4, its demo and Civilization VII up to system 23.0.1. The idea is from [blacklist-tool](https://github.com/s8n/blacklist-tool), which can also change the list. This app contains none of its code.

### Beside KaiHEN Updater

Both can be installed: they share no files of their own.

## Questions and problems

- **With this app**, such as an installation that fails, or a screen that is wrong: [open an issue here](https://github.com/kusan-reveur/kaihen-manager/issues). Write the exact message on the screen, the versions of this app, kaiHEN and the console's firmware, and where your kaiHEN comes from.
- **With kaiHEN itself**, such as a game or homebrew that does not start with it: ask its developers. For the official one, that is [ouncebrew/kaihen](https://github.com/ouncebrew/kaihen/issues). Do not ask them about a fork: ask the people who make it.
- **With an autoloader or a plugin**: ask the people who make it.

Never post keys, or files with your console's data in them.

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
