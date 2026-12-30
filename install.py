#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Installs KaiHEN Manager on a Switch 2 over your network, with hbmenu's NetLoader.

1. On the console, open hbmenu and press Y, or open Sphaira with NXlink on. Leave that open.
2. On a computer in the same network, run: python3 install.py (Windows: py install.py)

It downloads the latest release, finds the console, and opens the app there. If it does not
find the console, give it the address on the console's screen: python3 install.py ADDRESS
It needs Python 3.9 or newer, and no other packages.
"""

import os
import socket
import struct
import sys
import time
import urllib.request
import zlib

NAME = "kaihen-manager.nro"
URL = "https://github.com/kusan-reveur/kaihen-manager/releases/latest/download/" + NAME
PORT = 28280  # NetLoader's, for the search and for the file.
REPLY_PORT = 28771  # NetLoader answers a search there.
CHUNK = 16 * 1024  # The most that NetLoader takes at once.


class Failed(Exception):
    pass


def get_app():
    """Reads the app from this script's folder, or downloads it."""
    beside = os.path.join(os.path.dirname(os.path.abspath(__file__)), NAME)
    if os.path.exists(beside):
        print("Using the", NAME, "in this folder.")
        with open(beside, "rb") as file:
            data = file.read()
    else:
        print("Downloading KaiHEN Manager...")
        try:
            with urllib.request.urlopen(URL, timeout=30) as answer:
                data = answer.read()
        except Exception as error:
            raise Failed(f"The download failed: {error}\nDownload it with your browser into "
                         f"this script's folder, and try again:\n{URL}")
    if data[16:20] != b"NRO0":
        raise Failed(f"{NAME} is damaged. Download it again.")
    return data


def find_console():
    """Asks the whole network for a console with NetLoader open."""
    print("Looking for the console...")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as search:
        try:
            search.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            search.settimeout(0.5)
            search.bind(("", REPLY_PORT))
            for _ in range(10):
                try:
                    search.sendto(b"nxboot", ("255.255.255.255", PORT))
                    data, sender = search.recvfrom(256)
                    if data.startswith(b"bootnx"):
                        return sender[0]
                except socket.timeout:
                    pass
                except OSError:  # The network can be gone for a moment.
                    time.sleep(0.5)
        except OSError:
            pass
    print("Not found. On the console, open hbmenu and press Y, or open Sphaira with NXlink on.")
    return input("Then type the IP address that it shows: ").strip()


def read_result(connection):
    data = b""
    while len(data) < 4:
        part = connection.recv(4 - len(data))
        if not part:
            raise OSError("the console closed the connection")
        data += part
    result = struct.unpack("<i", data)[0]
    if result:
        raise OSError(f"the console could not save the file ({result})")


def send(address, data):
    """Sends the app. The console saves it in /switch and opens it."""
    name = NAME.encode()
    packed = zlib.compress(data)
    with socket.create_connection((address, PORT), timeout=30) as connection:
        connection.sendall(struct.pack("<i", len(name)) + name + struct.pack("<i", len(data)))
        read_result(connection)
        for start in range(0, len(packed), CHUNK):
            part = packed[start:start + CHUNK]
            connection.sendall(struct.pack("<i", len(part)) + part)
        read_result(connection)
        connection.sendall(struct.pack("<i", 0))  # No arguments for the app.


def main():
    data = get_app()
    address = sys.argv[1] if len(sys.argv) > 1 else find_console()
    print(f"Sending it to {address}...")
    try:
        send(address, data)
    except (OSError, UnicodeError) as error:  # UnicodeError: an address that cannot be one.
        raise Failed(f"It was not installed: {error}\n"
                     "On the console, open hbmenu and press Y, or open Sphaira with NXlink on. "
                     "Then try again.")
    print("Done. KaiHEN Manager opens on the console, and is in its menu from now on.")


if __name__ == "__main__":
    failure = None
    try:
        main()
    except Failed as error:
        failure = str(error)
    except (KeyboardInterrupt, EOFError):
        failure = "\nCancelled."
    if failure:
        print(failure, file=sys.stderr)
    # A double click on Windows opens a window that closes with the script.
    if os.name == "nt" and sys.stdin.isatty():
        input("Press Enter to close.")
    sys.exit(1 if failure else 0)
