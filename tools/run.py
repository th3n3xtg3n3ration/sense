#!/usr/bin/env python3
"""Opens Sezgi in a window. The disk is kept in disk.img."""
import os
import platform
import sys

from vm import ROOT, command, make_disk

disk = f"{ROOT}/disk.img"
if not os.path.exists(disk):
    make_disk(disk)
display = ["-display", "cocoa"] if platform.system() == "Darwin" else []
cmd = command(disk, [*display, "-name", "Sezgi", "-serial", "stdio", *sys.argv[1:]])
os.execvp(cmd[0], cmd)
