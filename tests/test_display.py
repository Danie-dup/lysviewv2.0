#!/usr/bin/env python3
"""The driver display's logic (view/display_logic.c) on this PC: the chip table, the colours, which layers may be drawn in (never the 768 x 1024 middle screen,
nothing outside the unit's picture memory, no row that is not sane), where the next-turn card is, and how it is scaled. Needs only a C compiler.
  python tests/test_display.py"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
exe = os.path.join(tempfile.mkdtemp(), "display_main")
build = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-g", "-I" + os.path.join(ROOT, "view"), "-o", exe,
                        os.path.join(HERE, "display_main.c"), os.path.join(ROOT, "view", "display_logic.c")], capture_output=True, text=True)
if build.returncode:
    sys.exit("FAILED to compile: " + build.stderr)
run = subprocess.run([exe], capture_output=True, text=True, timeout=60)
print(run.stdout, end="")
if run.stderr:
    print(run.stderr[:3000])
sys.exit(1 if run.returncode or run.stderr else 0)
