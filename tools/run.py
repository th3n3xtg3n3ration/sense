#!/usr/bin/env python3
# Copyright 2026 The Sense Authors
# SPDX-License-Identifier: MIT

"""Opens Sense in a window. The disk is kept in disk.img."""
import os
import platform
import sys

from vm import ROOT, command, find_model, make_disk

disk = f"{ROOT}/disk.img"
if not os.path.exists(disk):
    make_disk(disk)
display = ["-display", "cocoa"] if platform.system() == "Darwin" else []
model = find_model()
if not model:
    print("No language model was found, so Sense starts without its assistant. The README tells how to give it one.")
way = {"Darwin": "coreaudio", "Linux": "pa"}.get(platform.system())
cmd = command(disk, [*display, "-name", "Sense", "-serial", "stdio", *sys.argv[1:]], model=model, way=way)
os.execvp(cmd[0], cmd)
