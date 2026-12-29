#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Writes a made-up Ultrahand zip: ultrahand.py ZIP VERSION [switch1] [without=FILE] [FILE...]

It has the files and folders of 2.7.0's sdout-ounce.zip, with "new" in most of them, and the
FILEs. With switch1, the menu is the one for Switch 1.
"""
import struct
import sys
import zipfile

PLUGIN = "kaihen/plugins/nx-ovlloader/nx-ovlloader.nso"
MENU = "switch/.overlays/ovlmenu.ovl"
FILES = [PLUGIN, "config/ultrahand/flags/NTP_SYNC_PENDING.flag",
         "config/ultrahand/flags/notifications/", "config/ultrahand/wallpapers/atmosphere.rgba",
         "config/ultrahand/sounds/move.wav", "config/ultrahand/sounds/on.wav",
         "config/ultrahand/lang/en.json", "config/ultrahand/.sounds/default.zip",
         "config/ultrahand/assets/ppkantorski-1.rgba", "config/ultrahand/assets/notifications/",
         "config/ultrahand/downloads/", "config/ultrahand/themes/ultra.ini",
         "config/ultrahand/notifications/", "switch/.packages/",
         "switch/Ultrahand-Reload/Ultrahand-Reload.nro", MENU]


def menu(version, end):
    code = b"\0" * 16 + b"NRO0" + struct.pack("<II", 0, 0x200) + b"\0" * (0x200 - 28)
    nacp = bytearray(0x4000)
    nacp[0x3060:0x3060 + len(version)] = version.encode()
    head = b"ASET" + struct.pack("<I6Q", 0, 0x38, 4, 0x3c, 0x4000, 0, 0)
    return code + head + b"icon" + bytes(nacp) + end


def main():
    target, version, *more = sys.argv[1:]
    switch1 = "switch1" in more
    without = [name[8:] for name in more if name.startswith("without=")]
    files = [name for name in FILES if name not in without]
    files += [name for name in more if name != "switch1" and not name.startswith("without=")]
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as result:
        for name in files:
            data = b"" if name.endswith("/") else b"new"
            if name == MENU:
                data = menu(version, b"ULTR" if switch1 else b"ULTR2")
            result.writestr(zipfile.ZipInfo(name), data)


main()
