#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Makes up what Sphaira's releases have.

  sphaira.py zip ZIP VERSION [without=FILE] [swapped]
      The zip of a release. With swapped, the program for Switch 1 is in the place of the
      other one.
  sphaira.py app FILE NAME VERSION CONSOLE
      A homebrew app for the console 1 or 2, or for 0 one that does not say it.
"""
import struct
import sys
import zipfile

APP = "switch/sphaira/sphaira.nro"
VIDEO = "config/sphaira/plugins/video.plugin"


def app(name, version, console):
    records = b"LNY0" + bytes(8) + b"LNY2" + struct.pack("<II", 1, 0)
    if console:
        records += b"OUN0" + struct.pack("<II", console, 1)
    module = b"MOD0" + bytes(0x18) + records
    start = struct.pack("<II", 0, 0x80) + bytes(8) + b"NRO0" + struct.pack("<II", 0, 0x200)
    code = (start.ljust(0x80, b"\0") + module).ljust(0x200, b"\0")
    nacp = bytearray(0x4000)
    nacp[:len(name)] = name.encode()
    nacp[0x3060:0x3060 + len(version)] = version.encode()
    head = b"ASET" + struct.pack("<I6Q", 0, 0x38, 4, 0x3c, 0x4000, 0, 0)
    return code + head + b"icon" + bytes(nacp)


def main():
    if sys.argv[1] == "app":
        with open(sys.argv[2], "wb") as file:
            file.write(app(sys.argv[3], sys.argv[4], int(sys.argv[5])))
        return
    target, version, *more = sys.argv[2:]
    files = {"nx2/" + APP: app("sphaira", version, 1 if "swapped" in more else 2),
             "nx2/switch/": b"", APP: app("sphaira", version, 0),
             VIDEO: f"video {version}".encode()}
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as result:
        for name, data in files.items():
            if f"without={name}" not in more:
                result.writestr(zipfile.ZipInfo(name), data)


main()
