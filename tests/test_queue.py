#!/usr/bin/env python3
"""The queue of whole pictures (view/picqueue.c) on this PC: order, wrapping at the end of its memory, overflow by number and by bytes, peaks.
Needs only a C compiler.
  python tests/test_queue.py"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
exe = os.path.join(tempfile.mkdtemp(), "queue_main")
build = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-g", "-I" + os.path.join(ROOT, "view"), "-o", exe,
                        os.path.join(HERE, "queue_main.c"), os.path.join(ROOT, "view", "picqueue.c")], capture_output=True, text=True)
if build.returncode:
    sys.exit("FAILED to compile: " + build.stderr)
run = subprocess.run([exe], capture_output=True, text=True, timeout=60)
print(run.stdout, end="")
if run.stderr:
    print(run.stderr[:3000])
sys.exit(1 if run.returncode or run.stderr else 0)
