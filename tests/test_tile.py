#!/usr/bin/env python3
"""What the collapsed tile on the home screen says (view/tile_text.c) on this PC: a warning of the car first, else CarPlay and how the car stands;
never more than 63 bytes. Needs only a C compiler.
  python tests/test_tile.py"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
exe = os.path.join(tempfile.mkdtemp(), "tile_main")
build = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-g", "-I" + os.path.join(ROOT, "view"), "-o", exe,
                        os.path.join(HERE, "tile_main.c"), os.path.join(ROOT, "view", "tile_text.c"), os.path.join(ROOT, "view", "util.c")], capture_output=True, text=True)
if build.returncode:
    sys.exit("FAILED to compile: " + build.stderr)
run = subprocess.run([exe], capture_output=True, text=True, timeout=60)
print(run.stdout, end="")
if run.stderr:
    print(run.stderr[:3000])
sys.exit(1 if run.returncode or run.stderr else 0)
