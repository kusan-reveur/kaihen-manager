# SPDX-License-Identifier: GPL-2.0-only
# Everything that builds KaiHEN Manager: ounce-devkit's image, which has to be
# built first from https://github.com/ouncebrew/ounce-devkit, and two libraries.
# README.md has the commands.
FROM ounce-devkit

RUN dkp-pacman -Sy --needed --noconfirm switch-libjson-c switch-zlib
