// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#ifndef SD_ROOT
#define SD_ROOT "sdmc:"
#endif
/// kaiHEN's own files, below the SD card's root.
#define SYSTEM_FILE "kaihen/system.json"
#define HEN_FILE "kaihen/bin/hen/main"
/// Whatever starts kaiHEN reads the first of these that is there. Releases have
/// one of them, or both.
#define BOOTSTRAP_FILE "kaihen/bin/bootstrap.bin"
#define OTHER_BOOTSTRAP_FILE "kaihen/bootstrap.bin"
/// The menu, which is a separate program in kaiHEN's releases.
#define HBMENU_FILE "hbmenu.nro"
/// Where Sphaira puts it when it takes its place.
#define SPARE_HBMENU_FILE "switch/hbmenu.nro"
/// This app's own files. No installation touches them.
#define CONFIG_FOLDER "/config/kaihen-manager"
