#!/usr/bin/env python3
"""The one pure piece of CarPlay+ 1.3.0's second screen (view/second_ring.c): whether a whole {length, kind} record can be taken from the
ring second30_in.c's reader writes into. Needs only a C compiler.
  python tests/test_second_ring.py

The rest of second30.c (checksumming and patching DiPO.exe, the reader thread copied into it) needs DiPO.exe or an emulator and is
exercised by tests/test_unit.py's "second"/"secondbad" stories instead; see that file's own comment on what it cannot reach (the cave's
own code never actually runs there, since the stand-in never executes DiPO.exe's instructions, only answers its memory calls)."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
exe = os.path.join(tempfile.mkdtemp(), "second_ring_main")
build = subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-g", "-I" + os.path.join(ROOT, "view"), "-o", exe,
                        os.path.join(HERE, "second_ring_main.c"), os.path.join(ROOT, "view", "second_ring.c")], capture_output=True, text=True)
if build.returncode:
    sys.exit("FAILED to compile: " + build.stderr)
run = subprocess.run([exe], capture_output=True, text=True, timeout=60)
print(run.stdout, end="")
if run.stderr:
    print(run.stderr[:3000])
sys.exit(1 if run.returncode or run.stderr else 0)
