#!/usr/bin/env python3
"""Runs the very file for the unit (CarPlay+, ViewProcess of app.conf: Lysview.exe), in an ARM emulator.

  python build.py && python build.py --fake30 && python tests/test_unit.py [story] [-v]        needs: pip install "unicorn>=2"

Windows CE, Qt, OpenGL ES and the decoder are stand-ins, from SensusAuto's tests/emulate.py (GPL 2.0). The unit's CarPlay program, its menu,
its player and the iPhone are stand-ins too, made after what the programs of an IHU 3.2 and a 3.0 do; in the stories of the car's own decoder on a 3.0
(PLANE_STORIES), a stand-in takes the place of view/graph30.c as well (test_graph30.py is for that). So this shows that the program does what it
should with them, not that the unit behaves like them. Time is made up."""
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

STORIES = ["show", "small", "menu", "jam", "silent", "nothing", "gone", "stale", "other", "closed", "refused", "back", "busy", "chosen", "words", "leave", "own", "faster", "clock", "swipes", "broken", "early", "again", "replug", "handed", "nolist"]
STORIES += [s + "@3.0" for s in STORIES] + ["soft@3.0", "hurt@3.0", "lag@3.0", "late@3.0", "slow", "slow@3.0", "race", "race@3.0", "race2@3.0", "quick", "quick@3.0", "steady@3.0"]
PLANE_STORIES = ["plane", "covered", "coveredlong", "notjoined", "nokey", "opening", "playerless", "planecpu", "planebroken", "planedim", "planeprobe", "planeguide", "planeidle", "planesum", "planeaside", "covernative", "coverback"]      # the car's own decoder, on a 3.0 that has no libomxr_core.dll
STORIES += [s + "@3.0" for s in PLANE_STORIES]              # the same with the other known unit, and its own: no decoder library
SECOND_STORIES = ["second", "secondbad", "secondalias", "secondaliasbad", "secondoff", "secondstrikes"]     # CarPlay+ 1.3.0's second screen (view/second30.c): IHU 3.0 only
STORIES += [s + "@3.0" for s in SECOND_STORIES]
OWN_STORIES = ["ownpicture", "ownguard", "ownprocessor"]      # stage 3: the iPhone's own picture decoded by video.c while the car's decoder shows the main one (the driver display has a chip, and DiPO.exe has a fake DipoClient.dll)
STORIES += [s + "@3.0" for s in OWN_STORIES]
if len(sys.argv) < 2 or sys.argv[1] not in STORIES:
    with ThreadPoolExecutor(min(len(STORIES), os.cpu_count() or 1)) as pool:       # each story is a program of its own
        done = list(pool.map(lambda s: subprocess.run([sys.executable, __file__, s] + sys.argv[1:], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT), STORIES))
    print("".join(d.stdout for d in done), end="")
    sys.exit("FAILED" if any(d.returncode for d in done) else 0)

from unicorn import Uc, UcError, UC_ARCH_ARM, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_MODE_THUMB  # noqa: E402
from unicorn.arm_const import *  # noqa: E402, F403

(STORY, _, MODEL), VERBOSE = sys.argv[1].partition("@"), "-v" in sys.argv
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLANE = STORY in PLANE_STORIES or STORY in OWN_STORIES
DIM_STORIES = ("planedim", "planeprobe", "planeguide", "planeidle", "planesum", "planeaside", "secondalias", "secondaliasbad") + tuple(OWN_STORIES)      # the driver display has the unit's memory and a chip (Phys)
PKG = os.path.join(ROOT, "build", "fake30" if PLANE else "", "pkg")
UNIT = os.path.join(ROOT, "build", "test", sys.argv[1])
HOME = "\\HDD3\\Qt\\0x000000B9\\"
EXE = "Lysview.exe"
STUBS, HEAP, HEAP_SIZE, STACKS, STACK, BACK, SHARED = 0x70000000, 0x20000000, 0x08000000, 0x60000000, 0x100000, 0x700FFF00, 0x58000000
R = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3]
NEVER = float("inf")


def real(path): return os.path.join(UNIT, *[p for p in path.split("\\") if p])


def put(path, data=b""):
    os.makedirs(os.path.dirname(real(path)), exist_ok=True)
    open(real(path), "wb").write(data)


shutil.rmtree(UNIT, ignore_errors=True)
shutil.copytree(PKG, real(HOME + "app"))

# ---- the processor and its memory ----
uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A9 if MODEL else UC_CPU_ARM_CORTEX_A15)      # a 3.0's refuses sdiv, udiv and vfma
uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | (0xF << 20))
uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
u32 = lambda a: struct.unpack("<I", uc.mem_read(a, 4))[0]
i32 = lambda a: struct.unpack("<i", uc.mem_read(a, 4))[0]
s32 = lambda v: v - (1 << 32) if v >> 31 else v
w32 = lambda a, *v: uc.mem_write(a, struct.pack("<%dI" % len(v), *[x & 0xFFFFFFFF for x in v]))
wput = lambda a, t: uc.mem_write(a, t.encode("utf-16le") + b"\0\0")
for at, n in ((HEAP, HEAP_SIZE), (STUBS, 0x100000), (STACKS, 32 * STACK), (SHARED, 0x100000)): uc.mem_map(at, n)
heap_at, sizes, spare = HEAP, {}, {}


def cstr(a):
    b = b""
    while b"\0" not in b: b += bytes(uc.mem_read(a + len(b), 16))
    return b[:b.index(b"\0")].decode("latin-1")


def wstr(a, n=None):
    out = ""
    while n is None or len(out) < n:
        c = struct.unpack("<H", uc.mem_read(a + 2 * len(out), 2))[0]
        if n is None and not c: break
        out += chr(c)
    return out


def alloc(n):
    global heap_at
    n = max(8, (n + 7) & ~7)
    if spare.get(n): a = spare[n].pop(); uc.mem_write(a, b"\0" * n)
    else:
        a, heap_at = heap_at, heap_at + n + 16
        assert heap_at < HEAP + HEAP_SIZE, "out of memory"
        uc.mem_write(a + n, b"\xA5" * 16)                # a fence behind each block
    sizes[a] = n
    return a


# ---- the program ----
exe = open(os.path.join(PKG, EXE), "rb").read()
pe = struct.unpack_from("<I", exe, 0x3C)[0]
opt = pe + 24
entry, base = struct.unpack_from("<I", exe, opt + 16)[0], struct.unpack_from("<I", exe, opt + 28)[0]
uc.mem_map(base, (struct.unpack_from("<I", exe, opt + 56)[0] + 0xFFF) & ~0xFFF)
for i in range(struct.unpack_from("<H", exe, pe + 6)[0]):
    vs, va, rs, ro = struct.unpack_from("<4I", exe, opt + struct.unpack_from("<H", exe, pe + 20)[0] + 40 * i + 8)
    uc.mem_write(base + va, exe[ro:ro + min(rs, vs)])
names, by_name = [], {}


def stub(name):
    if name not in by_name:
        by_name[name] = STUBS + 4 * len(names)
        uc.mem_write(by_name[name], b"\x70\x47\x00\xbf")      # bx lr
        names.append(name)
    return by_name[name] | 1


o = base + struct.unpack_from("<I", exe, opt + 104)[0]
while u32(o + 12):
    ilt, iat, k = base + (u32(o) or u32(o + 16)), base + u32(o + 16), 0
    while u32(ilt + 4 * k):
        n = cstr(base + u32(ilt + 4 * k) + 2)
        w32(iat + 4 * k, alloc(32) if n.startswith("?staticMetaObject") else stub(n))
        k += 1
    o += 20

# ---- threads: one runs until it waits ----
now, stop, in_call, ended = 1000.0, None, 0, None
threads, current, stacks, born, pending = [], None, list(range(32)), [], []


class Thread:
    def __init__(self, fn, args, name):
        self.name, self.wake, self.on, self.then, self.waits_for = name, now, None, None, None
        self.place = stacks.pop(0)
        for r in R: uc.reg_write(r, 0)
        for r, a in zip(R, args): uc.reg_write(r, a & 0xFFFFFFFF)
        sp = STACKS + STACK * (self.place + 1) - 64
        for i, a in enumerate(args[4:]): w32(sp + 4 * i, a)
        uc.reg_write(UC_ARM_REG_SP, sp)
        uc.reg_write(UC_ARM_REG_LR, BACK | 1)
        uc.reg_write(UC_ARM_REG_PC, fn)
        self.ctx, self.pc = uc.context_save(), fn


def run(t, result=None):
    global current, stop
    current, stop = t, None
    uc.context_restore(t.ctx)
    if result is not None: uc.reg_write(R[0], result & 0xFFFFFFFF)
    try: uc.emu_start(t.pc, BACK)
    except UcError as e:
        print("CRASH in", t.name, e, "pc %x lr %x sp %x" % tuple(uc.reg_read(r) for r in (UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_SP)))
        raise
    if stop is None:
        t.wake = NEVER
        if t in threads: threads.remove(t); stacks.append(t.place)
        return "ended"
    t.pc, t.ctx = uc.reg_read(UC_ARM_REG_LR), uc.context_save()
    if stop != "Wait": t.waits_for = None
    return stop


def pause(why, until_, on=None, then=None):
    global stop
    assert not in_call, "the first thread waits in " + why
    assert not held, "asleep with the unit's lock %s" % held
    stop = why
    current.wake, current.on, current.then = until_, on, then
    uc.emu_stop()


def call(fn, *args):
    """a function of the program on the first thread, which waits in exec()"""
    global in_call, current
    before, current = current, gui
    uc.context_restore(gui.ctx)
    for r, v in zip(R, args): uc.reg_write(r, v & 0xFFFFFFFF)
    uc.reg_write(UC_ARM_REG_LR, BACK | 1)
    in_call = 1
    uc.emu_start(fn, BACK)
    in_call = 0; current = before
    return uc.reg_read(R[0])


# ---- the stand-ins ----
files, events, next_handle, locks, last_error, held, soon_done = {}, {}, 100, {}, 0, [], []
wrote = {}                                             # bytes into each file
props, links, timers, drawn, updates, tiles = {}, {}, {}, {}, 0, []
layout = (0, 0, 0, 0, 0, 0, 0)
running, free_mb = ["nk.exe", "QtArbiter.exe", "DiPO.exe", EXE], 2000
MAY_WRITE = re.compile(r"\\HDD3\\Qt\\0x000000B9\\(data|app\\log\.txt)|\\UH2\\lysview\\", re.I)


class Decoder:
    comp, cb, state, ports, buffers, inputs, free_out, given, made, freed, delay, deaf, ready = 0, 0, 1, {}, {0: [], 1: []}, [], [], [], 0, 0, 0, False, 0
    use, open_, takes = "", 0, 100


def arg(i): return uc.reg_read(R[i]) if i < 4 else u32(uc.reg_read(UC_ARM_REG_SP) + 4 * (i - 4))


def handle(v):
    global next_handle
    next_handle += 4
    files[next_handle] = v
    return next_handle


def changes(path):
    assert MAY_WRITE.match(path), "it writes to " + path
    return real(path)


def find_data(a, d, name):
    p = os.path.join(d, name)
    uc.mem_write(a, b"\0" * 560)
    w32(a, 0x10 if os.path.isdir(p) else 0x80); w32(a + 28, 0, os.stat(p).st_size)
    wput(a + 40, name)


def omx_state(d, new): d.state = new; pending.append((u32(d.cb), (d.comp, 0, 0, 0, new, 0)))


def on_call(_uc, at, _size, _):
    global updates, last_error
    n = names[(at - STUBS) // 4]
    r = 0
    if n.startswith("omx."): dec = Decoder; assert dec.use and dec.comp == arg(0)
    elif n == "OMX_Deinit": assert not Decoder.use
    if n == "EnterCriticalSection":
        o = locks.get(arg(0))
        assert o is None or o[0] is current, "%s waits for a lock that %s holds while it sleeps" % (current.name, o[0].name)
        locks[arg(0)] = (current, (o[1] if o else 0) + 1); return
    if n == "LeaveCriticalSection":
        o = locks[arg(0)]; assert o[0] is current
        locks[arg(0)] = (current, o[1] - 1) if o[1] > 1 else None; return
    if n == "WriteFile": wrote[files[arg(0)].name] = wrote.get(files[arg(0)].name, 0) + arg(2)
    if n == "GetTickCount": r = int(now + GPU.lost)
    elif n == "LocalAlloc": r = alloc(arg(1))
    elif n == "LocalFree": spare.setdefault(sizes.pop(arg(0)), []).append(arg(0))
    elif n == "memcpy":
        if 0x90000000 <= arg(0) < 0x90C00000 or 0x7A700000 <= arg(0) < 0x7B000000: Phys.wrote.append(arg(0))      # the decoder's buffers and the renderer's pictures are only read
        uc.mem_write(arg(0), bytes(uc.mem_read(arg(1), arg(2))))
        return
    elif n == "Sleep": return pause("Sleep", now + max(1, arg(0)))
    elif n == "CreateEventW": r = handle("event " + (wstr(arg(3)) if arg(3) else "")); events[r] = bool(arg(2))
    elif n == "CreateMutexW": r = handle("mutex " + (wstr(arg(2)) if arg(2) else ""))
    elif n == "ReleaseMutex": held.remove(files[arg(0)]); r = 1
    elif n == "EventModify":
        events[arg(0)] = arg(1) == 3; r = 1
        if files[arg(0)] == "event DIPOQUEUEEVENT": events[arg(0)] = False; Car.signal()
        if files[arg(0)] == "event UI_FUNCDB_SERVER_FUNCWAIT_07": Car.signalled = True
        if files[arg(0)] == "event EVHANDLER_EVNAME_7": Car.woken = True
    elif n == "WaitForSingleObject":
        e, ms = arg(0), arg(1)
        if files[e] == "mutex UI_FUNCDB_QUEUE_SYNC_FUNCTION_07" and Car.locked:
            def ours(): held.append(files[e]); return 0
            return pause("Wait", now + ms, lambda: not Car.locked, lambda: 258 if Car.locked else ours())
        if files[e][:5] == "mutex": held.append(files[e]); uc.reg_write(R[0], 0); return      # pause() sees to it that none is held in sleep

        def end():
            if events.get(e): events[e] = False; return 0
            return 258
        current.waits_for = files[e]
        return pause("Wait", NEVER if ms == 0xFFFFFFFF else now + ms, lambda: events.get(e), end)
    elif n in ("GetLocalTime", "GetSystemTime"): uc.mem_write(arg(0), struct.pack("<8H", 2026, 12, 6, 26, 12, 30, 15, 0))
    elif n == "GetLastError": r = last_error
    elif n == "SetLastError": last_error = arg(0)
    elif n == "GetDiskFreeSpaceExW": uc.mem_write(arg(1), struct.pack("<Q", free_mb << 20)); r = 1
    elif n == "GetModuleFileNameW": wput(arg(1), HOME + "app\\" + EXE); r = len(HOME) + 4 + len(EXE)
    elif n == "CreateFileMappingW": r = handle(wstr(arg(5))); last_error = 183 if files[r] in Car.shared else 0
    elif n == "MapViewOfFile": r = Car.shared[files[arg(0)]]
    elif n == "UnmapViewOfFile": assert arg(0) in Car.shared.values(); r = 1
    # files
    elif n == "CreateFileW":
        name, w, how = wstr(arg(0)), arg(1) & 0x40000000, arg(4)
        p = "" if name == "DTD1:" else changes(name) if w else real(name)
        try:
            r = handle("dtd") if name == "DTD1:" and STORY in DIM_STORIES else handle(open(p, "rb" if not w else "r+b" if how == 3 or how == 4 and os.path.exists(p) else "w+b"))      # DTD1: the unit's display driver
        except OSError: r, last_error = 0xFFFFFFFF, 2
    elif n == "ReadFile": d = files[arg(0)].read(arg(2)); uc.mem_write(arg(1), d); w32(arg(3), len(d)); r = 1
    elif n == "WriteFile": files[arg(0)].write(bytes(uc.mem_read(arg(1), arg(2)))); w32(arg(3), arg(2)); r = 1
    elif n == "SetFilePointer": files[arg(0)].seek(s32(arg(1)), arg(3)); r = files[arg(0)].tell()
    elif n == "GetFileSize":
        f = files[arg(0)]
        if f.writable(): f.flush()
        r = os.fstat(f.fileno()).st_size
    elif n == "FlushFileBuffers": files[arg(0)].flush(); r = 1
    elif n in ("CloseHandle", "CloseToolhelp32Snapshot", "FindClose"):
        f = files.pop(arg(0), None); r = 1
        if hasattr(f, "close"): f.close()
    elif n in ("DeleteFileW", "MoveFileW", "CreateDirectoryW"):
        p = changes(wstr(arg(0)))
        try: os.remove(p) if n[0] == "D" else os.mkdir(p) if n[0] == "C" else os.rename(p, changes(wstr(arg(1)))); r = 1
        except OSError: pass
    elif n == "GetFileAttributesW": p = real(wstr(arg(0))); r = 0xFFFFFFFF if not os.path.exists(p) else 0x10 if os.path.isdir(p) else 0x80
    elif n == "FindFirstFileW":
        d, _, pat = wstr(arg(0)).rpartition("\\")
        d = real(d); pat = pat.rstrip("*").lower()
        got = sorted(f for f in os.listdir(d) if f.lower().startswith(pat)) if os.path.isdir(d) else []
        if got: find_data(arg(1), d, got[0]); r = handle([d, got[1:]])
        else: r = 0xFFFFFFFF
    elif n == "FindNextFileW":
        d, rest = files[arg(0)]
        if rest: find_data(arg(1), d, rest.pop(0)); r = 1
    elif n == "wsprintfW":
        f, k, out, i = wstr(arg(1)), 2, "", 0
        while i < len(f):
            if f[i] != "%": out += f[i]; i += 1; continue
            j = i + 1
            while f[j] in "0123456789": j += 1
            out += wstr(arg(k)) if f[j] == "s" else ("%" + f[i + 1:j + 1]) % arg(k); k += 1; i = j + 1
        wput(arg(0), out); r = len(out)
    # programs and libraries
    elif n == "CreateThread": r = handle("thread"); born.append((arg(2), arg(3))); arg(5) and w32(arg(5), 0x500)
    elif n in ("CeSetThreadPriority", "AddVectoredExceptionHandler"): r = 1
    elif n == "LoadLibraryW": r = 0 if (REAL or PLANE) and wstr(arg(0)) == "libomxr_core.dll" else handle(wstr(arg(0)))
    elif n == "GetProcAddressW": r = stub(wstr(arg(1)))
    elif n == "LoadKernelLibrary": r = handle("PhysicalMemory.dll") if STORY in DIM_STORIES else 0
    elif n == "KernelLibIoControl": r = Phys.control()
    elif n == "DeviceIoControl" and files.get(arg(0)) == "dtd":      # the unit's display driver, DTD1:, says where its picture memory is
        assert arg(1) in (0x80000058, 0x80000074, 0x8000000C), "DTD1: is only asked for its window, and by the probe for a layer's registers and the register table (which this stand-in has as zeros)"
        if arg(1) == 0x80000058: w32(arg(4), 0x7B100000, 0x7F300000 - 0x7B100000)
        w32(arg(6), {0x80000058: 8, 0x80000074: 20, 0x8000000C: 4}[arg(1)]); r = 1
    elif n == "NGFX_CreatePixmapSurface" and STORY == "planeaside": Phys.pieces.append((arg(0), arg(1))); r = 0x5000      # the unit's library gives a piece of video memory (a 3.0's, as aaayd's plane.h): w, h, a description
    elif n == "?GetCurrent3DRenderAddress@NSurface@@QAAKXZ" and STORY == "planeaside": r = Phys.PIECE
    elif n == "NGFX_DeletePixmapSurface" and STORY == "planeaside": Phys.freed.append(arg(0)); r = 1
    elif n == "CeGetTotalProcessors": r = 4
    elif n == "CeGetIdleTimeEx": assert 1 <= arg(0) <= 4; w32(arg(1), int(now) * arg(0) // 5); r = 1
    elif n == "GetCurrentProcessorNumber":            # asked once for each picture that the program has decoded itself
        if STORY == "lag": return pause("Sleep", now + Decoder.takes)
    elif n == "CeGetProcessAffinity": w32(arg(1), 1); r = 1
    elif n == "CeSetProcessAffinity": assert arg(1) == 0; r = 1
    elif n == "??_FIPI_ExternalInterface@@QAAXXZ": uc.mem_write(arg(0), b"\1" * 0x600); Car.interface = arg(0)
    elif n == "?GetInstance@IPI_ExternalInterface@@KAPAV1@XZ": r = Car.interface
    elif n == "CreateToolhelp32Snapshot": r = handle([list(enumerate(running)), 0])
    elif n in ("Process32First", "Process32Next"):
        have, i = s = files[arg(0)]
        s[1] += 1
        if i < len(have): a = arg(1); assert u32(a) == 564, u32(a); r = 1; w32(a + 8, 0x100 + have[i][0]); wput(a + 36, have[i][1])
    # the unit's CarPlay program
    elif n == "OpenProcess": assert arg(2) == Car.ID; r = 0 if STORY == "closed" else handle("DiPO.exe"); last_error = 5
    elif n == "ReadProcessMemory":
        a, size = arg(1), arg(3)
        assert files[arg(0)] == "DiPO.exe"
        if Alias.covers(a): uc.mem_write(arg(2), bytes(uc.mem_read(Alias.AT + (a - Car.SECOND_LIB), size))); w32(arg(4), size); r = 1
        elif Car.lives and Car.LOW <= a and a + size <= Car.HIGH: uc.mem_write(arg(2), bytes(Car.mem[a:a + size])); w32(arg(4), size); r = 1
    elif n == "WriteProcessMemory":
        a, size = arg(1), arg(3); assert files[arg(0)] == "DiPO.exe"
        assert a >= (0xB8000 if MODEL else 0xC0000), "it writes into the code: %x" % a
        if Car.lives and STORY != "refused":
            data = bytes(uc.mem_read(arg(2), size))
            Car.mem[a:a + size] = data
            if Alias.covers(a): uc.mem_write(Alias.AT + (a - Car.SECOND_LIB), data)      # the same page ReadProcessMemory now reads back
            Car.written.append((a, size)); w32(arg(4), size); r = 1
    elif n == "VirtualAllocEx": assert files[arg(0)] == "DiPO.exe"; r = Car.SECOND_AT      # view/second30.c's one block; one story installs it at most once
    elif n == "VirtualProtectEx":
        assert files[arg(0)] == "DiPO.exe"
        if STORY in ("secondalias", "secondaliasbad"): r, last_error = 0, 87      # error 87, ERROR_INVALID_PARAMETER: what the car's run actually showed for a shared, read-only code page
        else: w32(arg(4), 0x20); r = 1      # old protection PAGE_EXECUTE_READ: this stand-in does not enforce page protection either way
    elif n == "VirtualFreeEx": assert files[arg(0)] == "DiPO.exe"; r = 1
    elif n == "FlushInstructionCache": assert files[arg(0)] == "DiPO.exe"; r = 1
    elif n == "LoadLibraryExW":
        # the physical-alias path's own local mapping of DipoClient.dll: this stand-in serves DiPO.exe's ReadProcessMemory/WriteProcessMemory for the same
        # address range out of the very same Unicorn memory (Alias.AT, below) rather than Car.mem, which is exactly the real claim being tested - that
        # the two mappings are one physical page, not merely two processes that happen to agree
        r = 0 if STORY == "secondaliasbad" else Alias.open_()
    elif n == "LockPages":
        page, size, out, flags = arg(0), arg(1), arg(2), arg(3)
        assert size == 4096 and flags == 0x0004, (size, flags)      # second30.c's own LOCKFLAG_QUERY_ONLY guess; this pins the number down for when a real one is confirmed
        pfn = Alias.lock(page)
        if pfn: w32(out, pfn); r = 1
    elif n == "UnlockPages": r = 1
    elif n == "?NotifyTouchEvent@IPI_DiPO@@SA?AW4IPI_RESULT@@EPAKK@Z":
        assert Car.interface, "IPILib without its object: the program would end here"
        Car.name_finger(arg(0), u32(arg(1)), arg(2))
    # the car's own signals (view/car.c): the library's own "unknown" sentinel (unit {4,2,2}, see car.c), so "there" stays false and the
    # collapsed-tile stories above are not disturbed by a car no story here asks about
    elif n == "?GetInfo@QVICIFCarSignal@@QBA?AUQVICIF_CarSignal_Info@@XZ":      # car_info {int light; char night; u8 tyre[4]; int unit[3], value[4];}, offsets 0,4,5,12,24
        out = arg(1)
        w32(out, 0); uc.mem_write(out + 4, b"\0"); uc.mem_write(out + 5, bytes(4)); w32(out + 12, 4, 2, 2); w32(out + 24, 0, 0, 0, 0)
    elif n == "?GetInfoExtension@QVICIFCarSignal@@QBA?AUQVICIF_CarSignal_Info_Extension@@XZ":      # car_more {u8 part[10], climate[2], air, spare;}
        uc.mem_write(arg(1), bytes(14))
    # the decoder
    elif n == "OMX_FreeHandle": dec = Decoder; assert dec.comp == arg(0); assert not any(dec.buffers.values()); dec.freed += 1; dec.use = ""
    elif n == "OMX_GetHandle":
        assert cstr(arg(1)) == "OMX.RENESAS.VIDEO.DECODER.H264"
        dec = Decoder; assert not dec.use; dec.use = "used"
        c = dec.comp = alloc(0x80); dec.cb = arg(3); dec.state = 1; dec.inputs = []; dec.free_out = []; dec.buffers = {0: [], 1: []}
        dec.ports = {0: [0x60, 0, 0, 0, 4, 2, 0x80000] + [0] * 17, 1: [0x60, 0, 1, 1, 6, 4, 1 << 20] + [0] * 17}
        for off, f in ((0x14, "omx.command"), (0x18, "omx.get"), (0x1C, "omx.set"), (0x38, "omx.allocate"), (0x3C, "omx.free"), (0x40, "omx.empty"), (0x44, "omx.fill")): w32(c + off, stub(f))
        w32(arg(0), c)
    elif n == "omx.command": omx_state(dec, arg(2)) if arg(2) != 2 or dec.state == 3 else setattr(dec, "want_idle", True)
    elif n in ("omx.get", "omx.set"):
        what, a = arg(1), arg(2)
        if what == 0x01000004: w32(a + 8, 2, 0)
        elif what == 0x02000001:
            p = dec.ports[u32(a + 8)]
            if n == "omx.get": w32(a, *p)
            else:
                p[:] = struct.unpack("<24I", uc.mem_read(a, 96))
                if p[2]: p[6] = p[14] * p[15] * 3 // 2
    elif n == "omx.allocate":
        b = alloc(0x4C); w32(b, 0x4C, 0, alloc(arg(4)), arg(4)); w32(arg(1), b); dec.buffers[arg(2)].append(b)
        if sum(len(x) for x in dec.buffers.values()) == 10: omx_state(dec, 2)
    elif n == "omx.free": assert dec.state == 1; b = arg(2); dec.buffers[arg(1)].remove(b); [spare.setdefault(sizes.pop(x), []).append(x) for x in (u32(b + 8), b)]
    elif n == "omx.fill": dec.free_out.append(arg(1))
    elif n == "omx.empty": b = arg(1); assert dec.state == 3; dec.inputs.append((bytes(uc.mem_read(u32(b + 8), u32(b + 0x10))), b)); assert u32(b + 0x40) == 0x10
    # Qt
    elif n == "?fromWCharArray@QString@@SA?AV1@PBGH@Z": t = wstr(arg(1), arg(2)); a = alloc(2 * len(t) + 2); wput(a, t); w32(arg(0), a); r = arg(0)
    elif n.startswith("?utf16@"): r = u32(arg(0))
    elif n.startswith("?fromLocalFile"): w32(arg(0), u32(arg(1))); r = arg(0)
    elif n.startswith("?setSource"): props["source"] = wstr(u32(arg(1)))
    elif n == "??0QVariant@@QAA@H@Z": w32(arg(0), arg(1)); r = arg(0)
    elif n == "??0QVariant@@QAA@ABVQString@@@Z": w32(arg(0), u32(arg(1))); r = arg(0)
    elif n.startswith("?GetInstance@QVICIF"): r = 0x7000F100
    elif n.startswith("?setProperty"): props[cstr(arg(1))] = i32(arg(2)); r = 1
    elif n.startswith("?rootObject"): r = 0x7000F000
    elif n.startswith("?connect@"): links[cstr(arg(2))[1:]] = (arg(3), cstr(arg(4))[1:], arg(5)); w32(arg(0), 1); r = arg(0)
    elif n.startswith("?startTimer"): timers[len(timers) + 1] = [arg(1), now + arg(1), arg(0)]; r = len(timers)
    elif n.startswith("?killTimer"): timers[arg(1)][1] = NEVER
    elif n.startswith("?timerId"): r = u32(arg(0))
    elif n.startswith("?update@"): updates += 1
    elif n.startswith("?exec@"): return pause("exec", NEVER)
    elif n == "?getWidgetAttribute@QIVIBuiltInSystemUI@@QBA?AUSystemUI_LayoutInfo@@XZ": w32(arg(1), *layout); r = arg(1)
    elif n.startswith("?requestGetStartUp"): w32(arg(1), 0, 0, 0, 0); r = arg(1)
    elif n.startswith("?registerApp"): tiles.append((wstr(u32(arg(1))), wstr(u32(arg(2)))))      # name and second line
    elif n.startswith("??0"): r = arg(0)
    # OpenGL ES
    elif n in ("glTexImage2D", "glTexSubImage2D") and arg(8) and (arg(3) if n == "glTexImage2D" else arg(4)) * {0x1909: 1, 0x190A: 2}.get(arg(6), 4) % 4: raise AssertionError("OpenGL steps whole words from row to row")
    elif n in ("glGetShaderiv", "glGetProgramiv"): w32(arg(2), 1)
    elif n == "glGetIntegerv": w32(arg(1), *((0, 0, 768, 1024) if arg(0) == 0x0BA2 else (4,) if arg(0) == 0x0CF5 else (7,)))
    elif n == "glGetVertexAttribiv": w32(arg(2), 0)
    elif n in ("glCreateShader", "glCreateProgram"): r = 5
    elif n == "glGenTextures": w32(arg(1), *range(11, 11 + arg(0)))
    elif n == "glGetString": r = alloc(400); uc.mem_write(r, b"GL_FIRST " + b"x" * 200 + b" GL_LAST\0")
    elif n == "glActiveTexture": GPU.unit = arg(0) & 3
    elif n == "glBindTexture": GPU.bound[GPU.unit] = arg(1)
    elif n == "glTexImage2D" and arg(6) == 0x80E1 and GPU.no_bgra: GPU.error = 0x500
    elif n == "glTexImage2D" and not arg(8): GPU.size[GPU.bound[GPU.unit]] = arg(3), arg(4), arg(6)
    elif REAL and n in ("glTexImage2D", "glTexSubImage2D"):
        w, h, form = (arg(3), arg(4), arg(6)) if n == "glTexImage2D" else (arg(4), arg(5), arg(6))
        plane = GPU.unit; row = w * {0x1909: 1, 0x190A: 2}.get(form, 4); all_ = bytes(uc.mem_read(arg(8), row * h))
        GPU.planes[plane] = b"".join(all_[y * row:y * row + (374 if plane else 748)] for y in range(h))      # the rows are longer than the picture is wide
        if len(GPU.planes) == 3:
            pairs = bytearray(2 * len(GPU.planes[1])); pairs[::2], pairs[1::2] = GPU.planes[1], GPU.planes[2]
            shown.append(hashlib.md5(GPU.planes[0] + pairs).hexdigest()); GPU.planes.clear()
    elif n == "glTexSubImage2D" and not REAL: GPU.fill(arg(4), arg(5), arg(6), arg(8))
    elif n == "glGetError": r, GPU.error = GPU.error, 0
    elif n == "glTexImage2D": drawn[arg(6)] = (arg(3), arg(4), bytes(uc.mem_read(arg(8), 8))); GPU.fill(arg(3), arg(4), arg(6), arg(8))
    elif n == "glViewport": drawn["last"] = tuple(arg(i) for i in range(4))
    elif n == "glDrawArrays": drawn["at"] = drawn["last"]; drawn["n"] = drawn.get("n", 0) + 1; drawn["when"] = now; GPU.draws += 1; GPU.draw()
    uc.reg_write(R[0], int(r) & 0xFFFFFFFF)


# ---- the unit's CarPlay program DiPO.exe, the menu, the player, and an iPhone ----
def bits(*parts): return "".join(format(v, "0%db" % n) for v, n in parts)
def ue(v): return "0" * (len(bin(v + 1)) - 3) + bin(v + 1)[2:]


def settings(w, h):
    """H.264's settings (SPS, PPS) for this size, as an iPhone made them"""
    mw, mh = (w + 15) // 16, (h + 15) // 16
    b = bits((100, 8), (0, 8), (31, 8)) + ue(0) + ue(1) + ue(0) + ue(0) + "00" + ue(0) + ue(2) + ue(4) + "0" + ue(mw - 1) + ue(mh - 1) + "11" + "1" + ue(0) + ue((mw * 16 - w) // 2) + ue(0) + ue((mh * 16 - h) // 2) + "0" + "1"
    b += "0" * (-len(b) % 8)
    raw = bytes(int(b[i:i + 8], 2) for i in range(0, len(b), 8))
    return [b"\x27" + re.sub(b"\0\0(?=[\0-\3])", b"\0\0\3", raw), b"\x28\xee\x3c\x80"]


class GPU:
    """what is bound, what each texture is of, and how long it takes to fill one. Textures 11 to 19 are brightness and one or two colours of the three ways"""
    unit, bound, size, of, lost, wrong, error, no_bgra = 0, [0] * 4, {}, {}, 0, [], 0, False
    planes = {}
    draws = 0                                         # how often the window drew a picture of its own
    cost = 0, 0, 0                                    # ms, for each way

    @staticmethod
    def fill(w, h, form, at):
        t = GPU.bound[GPU.unit]
        if GPU.size.get(t) != (w, h, form): GPU.wrong.append((t, w, h, form))
        bytes_ = w * h * {0x1909: 1, 0x190A: 2}.get(form, 4)
        GPU.of[t] = at - (2 * bytes_ if (t - 11) % 3 else 0)                           # where its picture begins: the colour is half as much, after the brightness
        GPU.lost += GPU.cost[(t - 11) // 3]

    @staticmethod
    def draw():
        a, b = GPU.bound[:2]
        if (b != a + 1 or GPU.of.get(a) is None or GPU.of[a] != GPU.of.get(b)): GPU.wrong.append(("of two pictures", a, b))


REAL, shown = STORY in ("soft", "hurt", "lag", "notjoined", "planecpu", "ownguard", "ownprocessor"), []         # a real video, decoded by the program itself
if REAL or STORY in OWN_STORIES:
    DATA = os.path.join(ROOT, "tests", "data")
    WANT = open(os.path.join(DATA, "phone.md5")).read().split()
    UNITS, VIDEO = [u for u in re.split(rb"\x00?\x00\x00\x01", open(os.path.join(DATA, "phone.h264"), "rb").read()) if u], [[]]
    for unit in UNITS:                               # one list for each picture: what comes before it, and itself
        VIDEO[-1].append(unit)
        if unit[0] & 31 in (1, 5): VIDEO.append([])
    VIDEO.pop()


class Car:
    LOW, HIGH, ID, RING = 0x10000, (0x400000 if STORY in ("second", "secondbad", "secondalias", "secondaliasbad") or STORY in OWN_STORIES else 0x300000), 0x102, 0x70800
    CLIENT, SCREEN, INPUT, THREAD, LIST, TOLD = 0x200000, 0x201000, 0x202000, 0x203000, 0x204000, 0x205000
    # what differs between a 3.0 and a 3.2: two globals, two places in the client, and the number for "something else is on the screen"
    STATUS, GLOBALS, AT_TOLD, AT_SETTINGS, OTHER = (0xBBA60, 0xC9150, 0x24, 0x34, 4) if MODEL else (0xC2ADC, 0xD038C, 0x2C, 0x3C, 6)
    never, relaxed = False, 0                                                                   # how often the car has allowed the phone to take the screen, unasked by the menu
    CODE_IN_DLL, DLL_LIST, LISTED_TOLD = 0x220000, 0x220000 + 0x1E8E8, 0x206000     # a 3.0's list of what its iPhones were told
    SECOND_LIB, SECOND_AT, SECOND_UI_AT = 0x260000, 0x300000, 0x3B644      # a fake DipoClient.dll for view/second30.c's own stories, and where its injected block goes
    APP_GLOBAL, OWNER, APP, APP_CODE, APP_SUM = 0xC9174, 0xC9134, 0x207000, 0x15D00, 0x66BBD1E0        # a 3.0's AppState: the global that points to it, the screen's owner, the object (+8: who guides), the code that is checksummed again, its sum
    SESSION, ASK_KIND, ASK, ASK_NOT, STREAM = GLOBALS + 4, GLOBALS + 0xC, GLOBALS + 0x2D, GLOBALS + 0x30, GLOBALS + 0x61
    UNIT, OURS = (748, 480, 134, 86, 8, 60), (748, 856, 134, 153, 8, 30)
    mem, lives, written, says, asked_menu, asked_phone, fingers, sent, lost = bytearray(HIGH), True, [], [], [], [], [], [], 0
    signalled, woken, locked, waits, todo, busy, slow = False, False, False, False, [], 0, 0
    answers, plays, phone_sends, stream, size, touches = True, True, True, False, None, []
    interface, event_set, player, played = 0, False, "none", 0      # player: "waits" for the ring's event, "reads", "failed", "none"
    shared = {"UI_FUNCDB_SHAREDINFO_MEMORY": SHARED, "UI_FUNCDB_QUEUE_FUNCTION_07": SHARED + 0x8000, "DIPOQUEUEMEM": SHARED + 0x20000}
    LISTED, QUEUE, DATA = SHARED + 4, SHARED + 0x8000, SHARED + 0x20000

    def get(a): return struct.unpack_from("<I", Car.mem, a)[0]
    def put(a, *v): struct.pack_into("<%dI" % len(v), Car.mem, a, *v)

    def begin():
        c, total = Car, 0x811C9DC5
        for i in range(0x1A000 // 4 - 1): total = total * 0x01000193 & 0xFFFFFFFF                      # its code is zeros here, and a last word that makes the sum right
        target = 0xD9E75D0D if MODEL else 0x4971FD1F
        c.put(0x38000 - 4, total ^ (target * pow(0x01000193, -1, 1 << 32) & 0xFFFFFFFF) if STORY != "other" else 1)
        if MODEL:                                                                                    # the second checksum, of the code that notes who guides; zeros, and a last word that makes the sum right (planesum: another)
            total = 0x811C9DC5
            for i in range(338): total = total * 0x01000193 & 0xFFFFFFFF
            c.put(c.APP_CODE + 339 * 4 - 4, total ^ (c.APP_SUM * pow(0x01000193, -1, 1 << 32) & 0xFFFFFFFF) if STORY != "planesum" else 1)
            c.put(c.APP_GLOBAL, c.APP); c.put(c.OWNER, 1); c.put(c.APP, 0, 0, 1, 0xFFFFFFFF, 0x300000, 0x300004, 0)       # the iPhone guides, and has the screen; speech mode -1, and two pointers
        c.put(c.STATUS, c.OTHER); c.put(c.GLOBALS, c.CLIENT); c.put(Car.SESSION, 1); c.put(c.GLOBALS + 0x1C, c.SCREEN, c.INPUT); c.mem[Car.ASK_NOT] = 1
        c.put(c.CLIENT + c.AT_TOLD, 0); c.put(c.CLIENT + c.AT_SETTINGS, c.CLIENT + 0x100); c.put(c.CLIENT + 0x160, *c.UNIT); c.put(c.INPUT + 0xC, 10, 424, 748, 480)
        if MODEL: c.put(0xB810C, c.CODE_IN_DLL); c.put(c.DLL_LIST, 0)
        c.locked, c.waits, c.todo = False, False, []; c.hum()
        w32(c.LISTED + 0x80, 9)
        for i in range(9): wput(c.LISTED + 0x88 + 128 * i, "DIPO" if i == 7 else "PROGRAM%d" % i); wput(c.LISTED + 0x1488 + 128 * i, "EVHANDLER_EVNAME_%d" % i); w32(c.LISTED + 0x2888 + 4 * i, c.ID if i == 7 else 0x200 + i)
        w32(c.QUEUE, 0x10410, 0x10400, 12, 12, 0)                   # as the last call left it
        w32(c.DATA, 0x11435612, 0x70700, 0x70700, 0, 2)             # so that the first pictures go over its end

    def connect():
        """the first iPhone is told what the settings say; that is noted down (_SetupAirPlay), and all that follow are told what is noted"""
        c = Car
        n = c.get(c.DLL_LIST) and c.get(c.LISTED_TOLD + 0x1C)                                          # a 3.0 adds one for each connection, and uses the first
        if MODEL or not c.get(c.CLIENT + c.AT_TOLD):
            new = c.TOLD + 0x100 * n
            w, h, wm, hm, _, rate = struct.unpack_from("<6I", c.mem, c.CLIENT + 0x160); c.put(new + 0xC, 8, rate, 0, w, h, wm, hm); c.put(c.CLIENT + c.AT_TOLD, new)
            if MODEL: c.put(c.DLL_LIST, c.LISTED_TOLD); c.put(c.LISTED_TOLD, 0x156); c.put(c.LISTED_TOLD + 0x1C, n + 1, c.LISTED_TOLD + 0x100); c.put(c.LISTED_TOLD + 0x100 + 4 * n, new)
        c.size = struct.unpack_from("<2I", c.mem, c.TOLD + 0x18); c.put(Car.SESSION, 2)
        if MODEL: c.never = True; c.put(c.SCREEN + 8, 1, 500, 1000, 500, 0)                                            # getInitialModeParam: the car has the screen, and the phone may never take it
        soon_done.append((now + 300, lambda: c.put(Car.SESSION, 4)))
    def unplug(): MODEL and Car.put(Car.CLIENT + Car.AT_TOLD, 0); Car.put(Car.SESSION, 1); Car.put(Car.SCREEN + 0x1C, 0); Car.stop()
    def phone(): return Car.get(Car.SESSION) in (3, 4)

    def round():
        """DiPO.exe's one thread for calls and events (UI_FunctionDBServer::DoAction, NEventHandler::EventWaitLoop). After a call it waits for the
        caller's second signal, without a limit, and does nothing else"""
        c, q = Car, Car.QUEUE
        if now < c.busy or c.locked or not c.answers: return
        if c.waits:
            if not c.signalled: return
            c.signalled = c.waits = False; c.woken = True
        if not c.woken: return
        if u32(q + 16):
            assert u32(q + 16) == 1 and (u32(q + 8), u32(q + 12), u32(q + 20)) == (8, 0, 0), "another function: %s" % [u32(q + 4 * i) for i in range(7)]
            v = u32(q + 24)
            if c.never and v == c.OTHER: c.relaxed += 1
            else: c.says.append(v)
            slow, c.slow = c.slow, 0
            c.todo += [lambda: setattr(c, "busy", now + slow), lambda: c.said(v)]; w32(q + 8, 0, 0); w32(q + 16, 4)
            c.locked = True; soon_done.append((now + 2, c.answered)); return
        c.woken = False
        while c.todo and now >= c.busy: c.todo.pop(0)()
        c.woken = bool(c.todo)

    def hum(): Car.woken = True; soon_done.append((now + 700, Car.hum))      # there is always something else for it
    def answered(): Car.signalled = Car.locked = False; Car.waits = True
    def event(what): Car.todo.append(what); Car.woken = True
    def menu(v): Car.waits = False; Car.event(lambda: Car.said(v))      # the menu's own call, with both signals

    def said(v):
        """notifyApplicationScreenStatus"""
        c, before = Car, Car.get(Car.STATUS)
        if MODEL and not 0 <= v <= 4: return                                                            # it says "invalid number" and drops it
        if v != before:
            owner, popup = c.get(c.SCREEN + 0x1C), c.get(c.SCREEN + 0x58) == 3 and v == 5
            if popup: pass
            elif v in (2, 4, 6):
                if MODEL and owner in (2, 3): c.never = False; c.put(c.SCREEN + 8, 1, 500, 500, 100, 0)               # 0x76210: the phone may take it if the user wants it
                c.car_takes(0)
            elif v in (0, 1): c.car_takes(1 if MODEL else 2)
            elif v == 3 and owner != 3: c.mem[Car.ASK] = 1; c.never = False; MODEL and c.put(c.SCREEN + 8, 2, 0, 0, 0, 0)      # it gives the screen up
            if not popup: c.put(c.SCREEN + 0x58, v)
            c.put(Car.STATUS, v)
        if not c.phone(): return
        c.put(c.INPUT + 0x38, int(v == 3))
        if v == 3 and not c.get(c.INPUT + 8): c.put(c.INPUT + 8, c.THREAD); c.mem[c.THREAD + 0xF0:c.THREAD + 0x100] = c.mem[c.INPUT + 0xC:c.INPUT + 0x1C]; c.put(c.THREAD + 0x108, c.LIST, c.LIST, c.LIST + 2000)
        if c.mem[Car.ASK]:
            c.mem[Car.ASK] = 0
            if not c.mem[Car.ASK_NOT] and c.get(Car.ASK_KIND) == 0: c.asked_phone.append(now); soon_done.append((now + 300, lambda: c.event(c.phone_takes)))
        if v != 3 or not c.mem[Car.STREAM]: c.mem[Car.ASK_NOT] = 0

    def car_takes(owner): Car.put(Car.SCREEN + 0x1C, owner); Car.stop()

    def phone_takes():
        """notifyModesChanged: the phone has the screen"""
        c = Car
        if not c.phone(): return
        if c.never:                                                                                     # seen in a car: the phone says that the car has it
            if c.get(c.SCREEN + 0x1C) in (2, 3): c.put(c.SCREEN + 0x1C, 0); c.put(c.SCREEN + 8, 3, 500, 0, 0, 500)
            return
        if c.get(c.SCREEN + 0x1C) in (0, 1): c.asked_menu.append(True); c.put(c.SCREEN + 0x1C, 3)      # the menu would switch to the unit's own CarPlay view
        if not c.phone_sends or c.stream: return
        c.stream, c.mem[Car.STREAM], c.player = True, 1, "waits"
        assert not u32(c.DATA + 20), "the player would end at once: the last one's stop is still set"
        sent = [0]

        def picture():
            if not c.stream: return
            n = sent[0]; sent[0] += 1
            units = (settings(*c.size) if not n else []) + [(b"\x21" if n else b"\x25") + bytes([1 + (len(c.sent) * 7 + i) % 255 for i in range(200)]) * (n % 7 * 9 + 1 if n else 150) + b"\7" * (n % 4)]
            if REAL:
                if STORY == "lag": n %= len(VIDEO)
                if n >= len(VIDEO): return
                units = [u[:len(u) // 3] if STORY == "hurt" and n == 1 and not shown[1:] else u for u in VIDEO[n]] + ([b"\x0c" + b"\xff" * 12000] if STORY == "lag" else [])
            wait = c.write(struct.pack("<Q", 0), b"".join(struct.pack(">I", len(u)) + u for u in units))      # each with its length in front
            if not wait: c.sent.append(b"".join(b"\0\0\0\1" + u for u in units))
            soon_done.append((now + (wait or 33), picture))
        soon_done.append((now + 200, picture))

    def stop():
        c = Car
        if c.stream and c.player == "waits": w32(c.DATA + 20, 1); c.signal(); soon_done.append((now + 40, c.stopped))
        c.stream = False; c.mem[Car.STREAM] = 0
    def stopped(): assert Car.player == "none" and not u32(Car.DATA + 20), "the player waits for its end for ever"

    def signal():
        """the ring's event: one of those who wait is woken, the most urgent one, and that is not the player"""
        mine = [t for t in threads if t.waits_for == "event DIPOQUEUEEVENT" and t.on]
        if mine: next(events.__setitem__(e, True) for e, f in files.items() if f == "event DIPOQUEUEEVENT")
        elif Car.player == "waits": Car.player = "reads"; soon_done.append((now + 1, Car.play))
        else: Car.event_set = True

    def play():
        """as DipoSourceFilter.dll reads the ring, and the unit's decoder what it gets"""
        c, h = Car, Car.DATA
        assert not [x for x in held if "DIPOQUEUE" in x]
        if not u32(h + 12):
            if u32(h + 20): w32(h + 20, 0); c.player = "none"; return
            c.player = "waits"
            if c.event_set: c.event_set = False; c.signal()
            return
        if not c.plays: return
        got, two = u32(h + 8), []
        for _ in range(2):
            got %= c.RING; n = u32(h + 24 + got); got += 4
            two.append(bytes(uc.mem_read(h + 24 + (got + i) % c.RING, 1)[0] for i in range(min(n, 40)))); got += n + 3 & ~3
            if got > c.RING: got -= c.RING
            w32(h + 12, u32(h + 12) - 4 - (n + 3 & ~3))
        assert len(two[0]) == 8 and len(two[1]) > 8, "half a pair for the player: %s" % two
        w32(h + 8, got); c.played += 1
        if two[1][4] == 0x27 and two[1][4:4 + len(settings(748, 480)[0])] != settings(748, 480)[0]: c.player = "failed"; return
        c.play()

    def write(*records):
        """as DipoClient.dll writes the ring"""
        c, h = Car, Car.DATA
        need = sum(4 + (len(r) + 3 & ~3) for r in records)
        assert not [x for x in held if "DIPOQUEUE" in x]
        if c.RING - u32(h + 12) < need: c.lost += 1; return 500
        for r in records:
            at = u32(h + 4)
            if at == c.RING: at = 0
            w32(h + 24 + at, len(r)); at += 4; w32(h + 4, at)
            pad, part = -len(r) % 4, c.RING - at
            w32(h + 12, u32(h + 12) + 4 + len(r) + pad)
            uc.mem_write(h + 24 + at, r[:part]); uc.mem_write(h + 24, r[part:])
            w32(h + 4, at + len(r) + pad if len(r) <= part else len(r) + pad - part)
        c.signal()
        return 0

    def touch(finger, *points):
        """a finger as the touch thread sees it: ten milliseconds from point to point, the last one lets go"""
        c, t = Car, Car.THREAD

        def one(x, y, down):
            ax, ay, w, h = struct.unpack_from("<4I", c.mem, t + 0xF0)
            if not (ax <= x <= ax + w and ay <= y <= ay + h): x, y, down = ax, ay, 0
            if c.get(t + 0x100) == finger:
                c.touches.append((down, x - ax, y - ay))
                if not down: c.put(t + 0x100, 0)
            else: end = c.get(t + 0x10C); c.put(end, finger, int(now) & 0xFFFF, down, x, y); c.put(t + 0x10C, end + 20)
        for i, (x, y) in enumerate(points): soon_done.append((now + 10 * i, lambda x=x, y=y, d=int(i < len(points) - 1): one(x, y, d)))

    def name_finger(n, finger, since):
        c, t = Car, Car.THREAD
        assert n == 1 and c.get(c.INPUT + 0x38), "touches are not wanted"
        c.fingers.append(finger); ax, ay = struct.unpack_from("<2I", c.mem, c.INPUT + 0xC)
        if not c.get(t + 0x100): c.put(t + 0x100, finger)
        for at in range(c.get(t + 0x108), c.get(t + 0x10C), 20):
            f, when, down, x, y = struct.unpack_from("<5I", c.mem, at)
            if f == finger and when >= since:
                c.touches.append((down, x - ax, y - ay))
                if not down: c.put(t + 0x100, 0)
        c.put(t + 0x10C, c.get(t + 0x108))


uc.hook_add(UC_HOOK_CODE, on_call, begin=STUBS, end=STUBS + 0xEFFF)


class Plane:
    """an IHU 3.0's filters and its video plane, as far as view/graph30.h promises: tests/fake_graph30.c. What it is given and shows is noted where the
    stories look for it on a 3.2: Decoder.given, Decoder.freed, drawn"""
    BOX, NONE, READY, PICTURE, FAILED = 0x71000000, 0, 2, 3, 4
    state, opened, place, places, shown, waiting, begun, settings, checked, tidied, ended, uncovered = 0, [], None, [], 0, 0, False, b"", 0, 0, 0, 0
    due, early, anew, ends = None, [], 0, []          # the size that is expected, and what of it came before the filters were joined
    joins, busy_until, covered, gone, wants_key, alone, deaf, broken = True, 0, False, False, False, False, False, False      # what the stories set

    def open(*a):
        p = Plane; assert p.state == p.NONE and not p.ended, "it is open"
        if p.covered or now < p.busy_until: return -1
        assert a[0] <= 748 and a[2:] == (0, a[0], 748, 856), "opened for %s" % (a,)
        p.opened.append(a); p.shown, p.waiting, p.begun, p.settings, p.gone, p.state = 0, 0, False, b"", False, p.READY if p.joins else p.FAILED
        assert p.due == a[:2], "opened for %s, and %s is expected" % (a[:2], p.due)
        early, p.early = p.early, []
        if p.joins: [p.take(b) for b in early]
        return int(p.joins)
    def give(at, n, *_):
        p, b = Plane, bytes(uc.mem_read(at, n)); assert p.due, "nothing is expected"
        if p.state == p.NONE or p.old: p.early.append(b)
        else: p.take(b)
        return 0
    old = False                                       # the filters that are there are those of the last stream
    def expect(w, h, *_): p = Plane; p.due, p.early, p.old = (w, h) if w else None, [], p.state != p.NONE; return 0
    def fresh(*_): Plane.anew += 1; return 0
    def take(b):
        p = Plane; kinds = [b[i + 4] & 31 for i in range(len(b) - 4) if b[i:i + 4] == b"\0\0\0\1"]
        assert p.state in (p.READY, p.PICTURE), "nothing is open"
        if not {1, 5} & set(kinds): p.settings += b; return 0
        Decoder.given.append(p.settings + b); p.settings = b""
        p.begun |= 5 in kinds; p.waiting += p.begun; p.show(); return 0
    def show():                                                              # what came before there was a place for it is kept
        p = Plane
        if p.covered and p.state != p.NONE: p.gone = True                                            # it steps aside, and what is made anew begins with a whole picture
        if p.waiting and p.place and not p.deaf and not p.gone: p.shown += p.waiting; p.waiting, p.state = 0, p.PICTURE; drawn["at"] = place_of(*p.place); drawn["n"] = p.shown
    def close(*_):
        p = Plane
        if p.state != p.NONE: p.state, p.gone, p.old = p.NONE, False, False; Decoder.freed += 1; p.at_close = p.place
        return 1
    def put(x, y, w, h, *_): Plane.place = (x, y, w, h) if w else None; Plane.places.append(Plane.place); Plane.show(); return 0
    def tidy(*_): Plane.tidied += 1; return 0
    def uncover(*_): Plane.uncovered += 1; Plane.covered = False; return 0                    # the car's own CarPlay page is on the display, not the camera: graph30 lets go of the display
    def check(*_): Plane.checked += 1; return 0
    def end(*_): Plane.ended += 1; Plane.size_then = picture_size(), told(); assert Plane.state == Plane.NONE, "the decoder is still open"; return 1
    def state_now(*_): return Plane.FAILED if Plane.broken else Plane.state
    BUFFERS, where = [0x90000000 + 0x400000 * i for i in range(3)], None                # the decoder turns three buffers; where: the story says that it is elsewhere
    def picture(which, *_):                                                            # graph30_picture, field by field: address, number, w, h, from, the stream's own w and h
        p = Plane
        return p.where or p.BUFFERS[p.shown % 3] if which == 0 else p.shown if which == 1 else (0, 0, 748, 856, 0, 752, 864)[which]
    CALLS = [open, give, close, state_now, lambda *_: Plane.shown, lambda *_: Plane.alone, lambda *_: len(Plane.early) or Plane.waiting, lambda *_: 120 - len(Plane.early), lambda *_: Plane.wants_key or Plane.gone and not Plane.covered, put, tidy, lambda *_: Plane.covered, check, end, expect, fresh, picture, uncover]

    def called(_uc, _kind, _at, _size, what, _): w32(Plane.BOX, int(Plane.CALLS[what - 1](*struct.unpack("<6i", uc.mem_read(Plane.BOX + 4, 24)))))


if PLANE:
    uc.mem_map(Plane.BOX, 0x1000)
    uc.hook_add(UC_HOOK_MEM_WRITE, Plane.called, begin=Plane.BOX + 28, end=Plane.BOX + 28)


class Phys:
    """the unit's physical memory and the display chip of a 3.0, for planedim: PhysicalMemory.dll's map gives the same address (made on first use, as zeros), and the
    chip has what display.c looks at: an R-Car H1, a 640 x 480 output with layer 1 (ARGB8888) on it, the middle screen's output with layers 5 and 4 as run 5 had them (4: the
    renderer's picture of CarPlay, 748 x 856 at 10,56, three pictures of 768 x 1024 x 4 bytes), and two layers that are in no list"""
    pages, maps, unmaps, wrote, pieces, freed = set(), [], [], [], [], []
    DU, PICTURE, ROWS, PIECE = 0xFFF80000, [None], 864, 0x7E000000      # PIECE: where the library's piece of memory is, in the display's picture window
    def ensure(at, n):
        start = None
        for pg in range((at >> 12), ((at + n - 1) >> 12) + 2):
            new = pg <= (at + n - 1) >> 12 and pg not in Phys.pages
            if new and start is None: start = pg
            if not new and start is not None: uc.mem_map(start << 12, (pg - start) << 12); Phys.pages.update(range(start, pg)); start = None
    def control(*_):
        code = arg(1)
        if code == 1:
            at, n = struct.unpack("<2I", uc.mem_read(arg(2), 8)); Phys.maps.append((at, n)); Phys.ensure(at, n); w32(arg(4), at)
        else: Phys.unmaps.append(u32(arg(2)))
        return 1
    def setup():
        for at, n in ((0xFF000000, 4096), (0xFFC80000, 4096), (Phys.DU, 0x40000)): Phys.ensure(at, n)
        w32(0xFF000044, 0x3B00)                                                        # PRR: an H1; the clock's register stays 0: it runs
        reg = lambda at, v: w32(Phys.DU + at, v)
        reg(0x44, 640); reg(0x4C, 480); reg(0x30044, 768); reg(0x3004C, 1024); reg(0x11020, 1)
        reg(0x100, 1); reg(0x104, 640); reg(0x110, 640); reg(0x114, 480); reg(0x120, 0x7B200000); reg(0x124, 0x7B400000); reg(0x190, 1)      # layer 1: MR, MWR, DSXR, DSYR, DSA0R, DSA1R, DDCR4
        reg(0x720, 0x7C000000); reg(0x710, 1024); reg(0x714, 768)                      # layer 7: where the picture of ours is made ready
        reg(0x11024, 0x54)                                                              # the middle screen's output lists layers 5 and 4
        reg(0x500, 0x5081); reg(0x504, 768); reg(0x510, 768); reg(0x514, 1024); reg(0x520, 0x7D000000); reg(0x524, 0x7D300000); reg(0x590, 1)      # layer 5: the whole screen
        reg(0x400, 0x4001); reg(0x404, 768); reg(0x410, 748); reg(0x414, 856); reg(0x418, 10); reg(0x41C, 56); reg(0x490, 2)      # layer 4: MR, MWR (dots), DSXR, DSYR, DPXR, DPYR, DDCR4 (RGB888)
        Phys.video_show(0, 0)
        for i, b in enumerate(Phys.VIDEO): Phys.ensure(b, 0x300000); uc.mem_write(b, Phys.picture32(i))
        y, uv, green, left, right = bytearray(b"\x10") * (2048 * Phys.ROWS), bytearray(b"\x80") * (2048 * Phys.ROWS // 2), 145, 235, 81
        for j in range(856):
            inside = 40 <= j < 628
            y[2048 * j:2048 * j + 748] = bytes([green]) * 748 if not inside else bytes([left]) * 374 + bytes([right]) * 374
            if j % 2 == 0: uv[1024 * j:1024 * j + 748] = (bytes([54, 34]) * 374) if not inside else (b"\x80\x80" * 187 + bytes([90, 240]) * 187)
        Phys.PICTURE[0] = bytes(y + uv)
        for b in Plane.BUFFERS: Phys.ensure(b, 0x400000); uc.mem_write(b, Phys.PICTURE[0])      # the decoder's own buffers: what the probe looks at
        uc.hook_add(UC_HOOK_MEM_WRITE, lambda _uc, _kind, at, size, _v, _d: Phys.wrote.append(at), begin=Plane.BUFFERS[0], end=Plane.BUFFERS[-1] + 0x3FFFFF)
        uc.hook_add(UC_HOOK_MEM_WRITE, lambda _uc, _kind, at, size, _v, _d: Phys.wrote.append(at), begin=Phys.VIDEO[-1], end=Phys.VIDEO[0] + 0x2FFFFF)
    VIDEO = [0x7AD00000, 0x7AA00000, 0x7A700000]                                       # the renderer's three pictures, 0x300000 apart, as in run 5
    LOOKS = [(0xF0F0F0, 0xC03030), (0x2060C0, 0xF0C020), (0x30A050, 0x8030A0)]         # the card of each: left half, right half; the X byte is 0 in the first and last, FF in the second
    def picture32(i, x=None):
        """768 x 1024 dots of 32 bits, rows of 3072 bytes; the picture 748 x 856 at the top left: green above and below the card (rows 40 to 627), blue elsewhere"""
        x, rows = (0xFF if i == 1 else 0) << 24 if x is None else x << 24, bytearray()
        d = lambda c, n: struct.pack("<I", c | x) * n
        for j in range(1024):
            if j >= 856: rows += d(0x0000FF, 768)
            elif j < 40 or j >= 628: rows += d(0x00FF00, 748) + d(0x0000FF, 20)
            else: rows += d(Phys.LOOKS[i][0], 374) + d(Phys.LOOKS[i][1], 374) + d(0x0000FF, 20)
        return bytes(rows)
    def picture16():
        """the same 768 x 1024 as 16 bits a dot, rows of 1536 bytes: a grey that grows from the left (RGB565), as a picture that is read as 32 bits wrongly"""
        rows = bytearray()
        for j in range(1024):
            rows += b"".join(struct.pack("<H", (v >> 3) << 11 | (v >> 2) << 5 | v >> 3) for v in (min(255, i * 255 // 747) for i in range(768)))
        return bytes(rows)
    def video_show(buf, slot):
        """picture `buf` is the one on show, as the chip says it: as DSA0R and bit 19 of the middle screen's DSSR clear, or as DSA1R and the bit set; the other two take the rest"""
        rest = [b for b in range(3) if b != buf]
        dsa = [Phys.VIDEO[buf] if k == slot else Phys.VIDEO[rest.pop(0)] for k in range(3)]
        for k in range(3): w32(Phys.DU + 0x420 + 4 * k, dsa[k])
        w32(Phys.DU + 0x30008, 0x4900 | slot << 19)
    def dot(at, x, y): return u32(at + 2560 * y + 4 * x)                              # a dot of layer 1: rows of 2560 bytes


def decode(d_):
    while d_.state == 3 and d_.inputs and d_.free_out and now >= d_.ready:
        d_.ready = now + d_.delay
        d, b = d_.inputs.pop(0)
        d_.given.append(d)
        pending.append((u32(d_.cb + 4), (d_.comp, 0, b)))
        if d_.deaf: continue
        out, p = d_.free_out.pop(0), d_.ports[1]
        for i in range(0, p[14] * p[13], p[14] * 100): uc.mem_write(u32(out + 8) + i, b"\x51" * 8)
        uc.mem_write(u32(out + 8) + p[14] * p[15], b"\xC0" * 8)
        w32(out + 0x10, p[14] * p[15] * 3 // 2); w32(out + 0x40, 0x10); d_.made += 1
        pending.append((u32(d_.cb + 8), (d_.comp, 0, out)))


# ---- Qt's side of the signals: the slot is found by name in the program's hand-written meta-object, as Qt does it ----
SCRATCH = alloc(256)


def emit(signal, *values):
    receiver, slot, _how = links[signal]
    meta = call(u32(u32(receiver)), receiver)
    strings, data = u32(meta + 4), u32(meta + 8)
    text = lambda i: bytes(uc.mem_read(strings + 16 * i + i32(strings + 16 * i + 12), i32(strings + 16 * i + 4))).decode()
    ids = {text(u32(data + 4 * (u32(data + 20) + 5 * i))) + "()": i for i in range(u32(data + 16))}
    w32(SCRATCH, 0, *[SCRATCH + 64 + 4 * i for i in range(len(values))])
    if values: w32(SCRATCH + 64, *values)
    call(u32(meta + 12), receiver, 0, ids[slot], SCRATCH)


def advance(ms):
    """lets the unit run for this long"""
    global now, updates
    end = now + ms
    while True:
        decode(Decoder)
        Car.round()
        for x in sorted((x for x in soon_done if x[0] <= now), key=lambda x: x[0]): soon_done.remove(x); x[1]()
        while pending: fn, a = pending.pop(0); threads.append(Thread(fn, a, "callback"))
        while born: fn, a = born.pop(0); threads.append(Thread(fn, (a,), "thread at %x" % fn))
        ran = False
        for t in list(threads):
            if t in threads and (t.wake <= now or (t.on and t.on())):
                then, t.on, t.then = t.then, None, None
                run(t, then() if then else None); ran = True
        for i, t in list(timers.items()):
            if t[1] <= now: t[1] = now + t[0]; w32(SCRATCH + 128, i); call(u32(u32(t[2]) + 24), t[2], SCRATCH + 128)
        if updates: updates = 0; emit("afterRendering()"); emit("frameSwapped()"); now += GPU.lost; GPU.lost = 0
        if ran and any(t.wake <= now or (t.on and t.on()) for t in threads) or born or pending: continue
        if now >= end: return
        soon = [end] + [t.wake for t in threads if t.wake > now] + [t[1] for t in timers.values() if t[1] > now] + [x[0] for x in soon_done]
        soon += [Decoder.ready] * (Decoder.ready > now)
        now = max(now + .01, min(soon))


def until(what, ms=20000):
    end = now + ms
    while now < end and not what(): advance(50)
    return bool(what())


def place(state):
    global layout
    layout = {2: (0, 0, 0, 0, 0, 0, 2), 3: (8, 320, 748, 576, 8, 499, 3), 4: (10, 56, 748, 856, 10, 56, 4)}[state]
    emit("notifyWillSetWidgetState()"); advance(100); emit("notifyDidSetWidgetState()")


def the_log():
    d = real(HOME + "data\\out")
    return "".join(open(os.path.join(d, f), encoding="latin-1", newline="").read() for f in sorted(os.listdir(d)) if re.match(r"view-\d+\.log", f))


fails = []


def check(what, ok, detail=""):
    print(("ok    " if ok else "FAILED") + " " + what + ("" if ok else "   " + str(detail)))
    if not ok: fails.append(what)


def start(before=lambda: None):
    global gui, layout
    os.makedirs(real("\\HDD7\\Qt"));
    for old in ("SD2#APL#DiPO.exe", "programs.txt", "copy-0001.log"): put(HOME + "data\\out\\" + old, b"old")
    layout = (8, 320, 748, 576, 8, 499, 3)
    cmd = alloc(256); wput(cmd, '0x00000004 0x000000B9 "" "" 0:3:1:0:0x0a:2')
    if MODEL and STORY in ("soft", "hurt", "lag", "planecpu", "ownprocessor"): put(HOME + "data\\settings", b"001100011")      # the decoder: the processor's; else the car's would be asked for, which these stories do not have
    Car.begin(); before()
    gui = Thread(base + entry, (1, 0, cmd), "first thread")
    check(EXE + " starts", run(gui) == "exec")
    advance(3500)


press = lambda what, value: emit("command(int,int)", what, value)
now_is = lambda *names: tuple(props.get(n) for n in names)
place_of = lambda x, y, w, h: (x, 1024 - y - h, w, h)              # OpenGL counts from the bottom
picture_size = lambda: struct.unpack_from("<6I", Car.mem, Car.CLIENT + 0x160)
told = lambda: struct.unpack_from("<4I", Car.mem, Car.TOLD + 0x18)      # what each further iPhone gets


def connected(first_size=True):
    """full view, and an iPhone connected; first_size False: before the app was started"""
    start(before=(lambda: None) if first_size else Car.connect); place(4); advance(900)
    if first_size: check("the size is set", now_is("car", "size") == (1, 2) and picture_size() == Car.OURS, (props, picture_size())); Car.connect(); advance(1200)


def live(where=(10, 56, 748, 856)):
    drawn.pop("at", None); press(2, 1); advance(250)
    check("the page says that it asks", props["live"] == 1, props)
    check("the picture comes, in its place", until(lambda: "at" in drawn, 5000) and drawn["at"] == place_of(*where) and now_is("live", "pictureHeight") == (2, where[3]), (drawn, props))


def show():
    connected()
    check("shown on the page: size and iPhone", now_is("car", "size", "live") == (2, 2, 0), props)
    check("only this run's log is there", sorted(os.listdir(real(HOME + "data\\out"))) == ["view-0001.log"])
    check("nothing is said to the unit unasked", not Car.says and not any(a < 0x200000 for a, n in Car.written), (Car.says, Car.written))
    live(); advance(20000)
    check("the unit is told once that CarPlay is on the screen, and its menu is not asked to switch", Car.says == [3] and not Car.asked_menu, (Car.says, Car.asked_menu))
    check("and still knows what the menu itself said", Car.get(Car.STATUS) == Car.OTHER)
    check("the unit's player gets none of the large pictures, and goes on waiting", Car.played == 0 and Car.player == "waits" and Car.lost == 0, (Car.played, Car.player, Car.lost))
    n = len(Decoder.given)
    check("every picture reaches the decoder, whole and in order, also over the end of the ring", n > 550 and Decoder.given == Car.sent[:n] and len(Car.sent) - n < 4, (n, len(Car.sent)))
    check("30 a second on the screen, in whole blocks for the decoder", drawn["n"] > 550 and Decoder.ports[1][12:14] == [752, 864] and GPU.size[11][:2] == (748, 856) and GPU.size[14][:2] == (187, 856) and GPU.size[15][:2] == (187, 428), (drawn["n"], Decoder.ports[1]))
    area = (10, 56, 748, 856)
    check("touches are taken where the picture is", struct.unpack_from("<4I", Car.mem, Car.INPUT + 0xC) == area == struct.unpack_from("<4I", Car.mem, Car.THREAD + 0xF0))
    Car.touch(5, (110, 156), (110, 156)); advance(3); press(3, 1); advance(300)
    check("a short tap", Car.touches == [(1, 100, 100), (0, 100, 100)] and Car.fingers == [5], (Car.touches, Car.fingers))
    Car.touches.clear(); way = [(200 + 5 * i, 700 - 10 * i) for i in range(40)]
    Car.touch(5, *way); advance(25); press(3, 1); advance(600)
    check("a swipe of the same finger, from its very start, and nothing of the tap", Car.touches == [(int(i < 39), x - 10, y - 56) for i, (x, y) in enumerate(way)], Car.touches)
    Car.touches.clear(); press(3, 1); advance(1000); check("a press that the unit does not have does nothing", not Car.touches and len(Car.fingers) == 2)
    place(3); advance(1500)
    check("away from full view the car takes the screen back, and the phone stops", Car.says == [3, Car.OTHER] and Car.get(Car.SCREEN + 0x1C) == 0 and not Car.stream and Car.get(Car.STATUS) == Car.OTHER, Car.says)
    check("the touches' place is as before", struct.unpack_from("<4I", Car.mem, Car.INPUT + 0xC) == (10, 424, 748, 480) and Decoder.freed == 1 and props["live"] == 0)
    place(4); check("back in full view it goes on by itself", until(lambda: props["live"] == 2, 5000) and Car.says == [3, Car.OTHER, 3])
    os.makedirs(real("\\UH1")); place(3); advance(7000); check("nothing is written to a stick", not os.listdir(real("\\UH1")))
    check("DiPO.exe is called with both signals, and let go at once", not Car.waits and max(int(x) for x in re.findall(r"(?:done|taken in) after (\d+) ms", the_log())) < 20, re.findall(r".* after \d+ ms", the_log()))
    Car.unplug(); advance(600)
    check("the player was let go", Car.player == "none")


def soft():
    connected(); live(); advance(3000)
    check("the unit has no decoder for us: every picture is decoded by the program itself, to the last bit", shown == WANT, (len(shown), [a == b for a, b in zip(shown, WANT)]))
    check("the unit's own is left alone", not Decoder.comp and "ERROR" not in the_log())
    place(3); advance(1500); shown.clear(); place(4)
    check("it stops and begins again", until(lambda: len(shown) == len(WANT), 5000) and shown == WANT and props["live"] == 2, (len(shown), props))
    check("the car allowed the phone to take the screen once, and that was enough", Car.relaxed == 1, Car.relaxed)
    Car.unplug(); advance(1500); shown.clear(); Car.connect()
    check("the next iPhone is allowed too", until(lambda: len(shown) == len(WANT), 6000) and Car.relaxed == 2, (len(shown), Car.relaxed))
    place(3); advance(1500); shown.clear(); press(25, 1); place(4)
    check("with a third processor it is the same picture", until(lambda: len(shown) == len(WANT), 6000) and shown == WANT, len(shown))
    check("and what else runs goes first", re.findall(r"(\d) pictures at a time, priority (\d+)", the_log())[-2:] == [("2", "251"), ("3", "252")], re.findall(r".* pictures at a time.*", the_log()))


def hurt():
    connected(); live()
    check("after a broken picture the phone is asked for a new beginning, soon", until(lambda: len(shown) > 20, 3000), (len(shown), props))
    check("and nothing is shown that is built on the broken one", shown == WANT[:1] + WANT[:len(shown) - 1], shown)


def lag():
    connected(); live(); advance(20000)
    asked = len(Car.asked_phone)
    check("the processor is too slow, but the ring is read all the same: no gap, the phone is asked once", props["live"] in (1, 2) and asked == 1 and len(shown) > 240 and "once more" not in the_log(), (asked, len(shown), props))
    peak = [int(x) for x in re.findall(r"\[queue\] in ten seconds at most (\d+) pictures", the_log())]
    check("the pictures wait in a queue of the program's own, and the log says how many", len(peak) >= 1 and max(peak) > 100, peak)
    check("the log says how much of each processor is left", re.search(r"idle 19% 39% (?:59|60)% (?:79|80)%", the_log()), re.findall("processors used.*", the_log()))      # the stand-in's idle time follows its clock, which the log's flush at a change of the screen's owner moves by a millisecond or two
    check("what is left of the old stream is not taken for the new one", "the stream has ended" not in the_log())
    advance(60000)
    check("a queue that is full ends it the old way: asked anew, and the log says so", "[queue] full" in the_log() and "once more: a piece is missing" in the_log() and len(Car.asked_phone) > asked, (len(Car.asked_phone), props))


def late():
    connected(); Car.slow = 4000; press(2, 1)
    check("DiPO.exe is late when the phone is to be allowed: it is not asked, as it would refuse", until(lambda: props["live"] == -2, 8000) and not Car.asked_phone and not Car.asked_menu, (props, Car.asked_phone))
    advance(5000); check("the car has the screen, and the menu's word is as it was", Car.get(Car.SCREEN + 0x1C) == 0 and Car.get(Car.STATUS) == Car.OTHER)
    live()
    place(3); advance(1500); Car.never = True; Car.put(Car.SCREEN + 8, 3, 500, 0, 0, 500)      # as a refusal leaves it
    place(4); check("after a refusal the phone is allowed again", until(lambda: props["live"] == 2, 5000), props)


def slow():
    connected(); live(); advance(1500); Car.slow = 4000; place(3); advance(12000)
    check("DiPO.exe is late when the screen is given back: it is given back all the same", Car.get(Car.SCREEN + 0x1C) == 0 and not Car.stream, (Car.get(Car.SCREEN + 0x1C), Car.get(Car.STATUS), Car.stream))


def menu_interrupts(when):
    """the menu says "camera" right after our "something else" """
    said = Car.said
    def both(v):
        said(v)
        if v == Car.OTHER and Car.said is both: Car.said = said; said(0)
    Car.said = both; when()


def race():
    connected(); live(); advance(1500); menu_interrupts(lambda: place(3)); advance(5000)
    check("the camera comes just as the screen is given back: the menu's word stays", Car.get(Car.STATUS) == 0 and Car.get(Car.SCREEN + 0x1C) in (1, 2), (Car.get(Car.STATUS), Car.says))


def race2():
    connected(); menu_interrupts(lambda: press(2, 1)); advance(5000)
    check("the camera comes just as the phone is to be allowed: its word stays, and CarPlay does not come over it", Car.get(Car.STATUS) == 0 and Car.get(Car.SCREEN + 0x1C) == 1 and not Car.asked_phone and props["live"] == 1, (Car.get(Car.STATUS), props))
    Car.menu(Car.OTHER); check("after it the picture comes", until(lambda: props["live"] == 2, 6000), props)


def ways(best, turns):
    connected(); live(); advance(20000)
    lines = [x for x in the_log().splitlines() if "[screen]" in x]
    check("each way of handing a picture over was measured, as often as the others", len([x for x in lines if ", %d pictures: " % (19 * (18 // turns - 1)) in x]) == turns, lines)
    check("what the unit's OpenGL can do is in the log, to its end", any("can: GL_FIRST" in x for x in lines) and any(x.endswith("GL_LAST") for x in lines), lines)
    check("the quickest is kept: " + best, any("from now on: " + best in x for x in lines), lines)
    check("brightness and colour are always of the same picture", not GPU.wrong and GPU.of, GPU.wrong[:5])


def quick():
    GPU.cost = 12, 5, 3; ways("four in one, BGRA", 3)


def steady():
    GPU.cost, GPU.no_bgra = (3, 5, 0), True; ways("a point each", 2)


def small():
    connected(first_size=False)
    check("an iPhone that was there before keeps its size, touches with it, and that is said", now_is("car", "size") == (2, 1) and picture_size() == Car.UNIT and told() == Car.OURS[:4], (props, told()))
    live((10, 56 + 188, 748, 480))
    advance(300)                                       # until there is a picture, fingers() looks five times a second
    Car.touch(9, (10, 244), (757, 723)); advance(3); press(3, 1); advance(200)
    check("touches count from the small picture's corner", Car.touches == [(1, 0, 0), (0, 747, 479)], Car.touches)
    check("the unit's player gets every picture of its own size", len(Car.sent) - Car.played < 2 and Car.player in ("waits", "reads"), (Car.played, len(Car.sent)))
    Car.unplug(); advance(1500)
    check("the iPhone is pulled out: now the size is set", now_is("car", "size", "live") == (1, 2, 0) and picture_size() == Car.OURS and Decoder.freed == 1 and Car.says == [3], (props, Car.says))
    Car.connect(); check("and comes back with the full size, shown at once", until(lambda: props["pictureHeight"] == 856, 6000) and drawn["at"] == place_of(10, 56, 748, 856), props)


AUTO = 1 << 8                                      # the setting after the driver display
OWNPIC = 1 << 10                                   # the iPhone's own picture, on by default, one bit above the decoder (which the driver display's own two bits push up by one)


def chosen():
    kept = lambda: open(real(HOME + "data\\settings")).read()
    connected(); check("what is chosen is told to the page: the iPhone's own picture is off by default (task-1.3.2.md)", props["chosen"] == (0b01100 | AUTO), props)
    press(20, 1); advance(500); check("three points for two: kept, and for the next connection of the iPhone", until(lambda: told() == (1122, 1284, 134, 153), 2000) and kept() == "1011000100" and picture_size() == Car.OURS and props["chosen"] == (0b01101 | AUTO), (told(), kept(), props))
    Car.put(Car.CLIENT + 0x160, *Car.UNIT); live(); advance(1000)      # as when the app was closed and opened again
    check("an iPhone that is connected keeps the size it has, whatever is chosen", picture_size() == Car.OURS and told() == (1122, 1284, 134, 153), (picture_size(), told()))
    press(2, 0); advance(500); Car.unplug(); advance(1500); Car.connect()
    check("the iPhone gets it", until(lambda: now_is("car", "size") == (2, 2), 4000) and Car.size == (1122, 1284) and picture_size() == (1122, 1284, 134, 153, 8, 30), (Car.size, picture_size(), props))
    live(); advance(1500)
    check("its picture is drawn smaller, over the same place", drawn["at"] == place_of(10, 56, 748, 856) and Decoder.ports[1][12:14] == [1136, 1296] and GPU.size[11][1] == 1284 and 1122 <= GPU.size[11][0] <= 1152, (drawn, Decoder.ports, GPU.size))
    check("and touches are taken there", struct.unpack_from("<4I", Car.mem, Car.INPUT + 0xC) == (10, 56, 748, 856))
    press(20, 0); press(21, 1); check("back, and 60 a second", until(lambda: told() == Car.OURS[:4], 2000) and kept() == "0111000100" and picture_size()[0] == 1122, (told(), kept(), picture_size()))
    press(2, 0); Car.unplug(); advance(1500); check("without an iPhone the settings follow", picture_size() == Car.OURS[:5] + (60,), picture_size())
    press(23, 0); Car.connect(); advance(1500); GPU.of.clear(); live(); advance(1500); check("the plain way only", set(GPU.of) == {11, 12} and kept() == "0110000100", (GPU.of, kept()))
    press(26, 2); advance(500); check("the driver display: on is kept as a 2, and told to the page as two bits", kept() == "0110002100" and until(lambda: props["chosen"] >> 6 & 3 == 2, 2000), (kept(), props))
    press(26, 9); advance(500); check("a value that is too large is 2", kept() == "0110002100", kept())
    check("with no memory of the unit to read, the driver display does nothing else", "[layer] the unit's memory cannot be had" in the_log() and "[dim]" not in the_log() and "[screen] output" not in the_log(), the_log()[-600:])
    press(26, 0); advance(500); check("and off again", kept() == "0110000100", kept())
    press(27, 0); advance(500); check("open CarPlay at once is the digit after it, and a bit above its two bits", kept() == "0110000000" and until(lambda: props["chosen"] == 0b00110, 2000), (kept(), props))
    press(28, 1); advance(500); check("the decoder is the digit after that, and a bit above that one", kept() == "0110000010" and until(lambda: props["chosen"] == (0b00110 | 1 << 9), 2000), (kept(), props))
    press(28, 7); advance(500); check("a switch is 0 or 1, whatever it is told", kept() == "0110000010", kept())
    press(29, 1); advance(500); check("the iPhone's own picture is the last digit, one above the decoder - off until the owner turns it on (task-1.3.2.md)", kept() == "0110000011" and until(lambda: props["chosen"] == (0b00110 | 1 << 9 | OWNPIC), 2000), (kept(), props))
    press(29, 0); advance(500); check("and back off, its own default", kept() == "0110000010" and until(lambda: props["chosen"] == (0b00110 | 1 << 9), 2000), (kept(), props))


def menu():
    connected()
    w32(Car.QUEUE + 8, 4, 0, 0); soon_done.append((now + 40, lambda: w32(Car.QUEUE + 8, 8, 0, 2))); soon_done.append((now + 90, lambda: w32(Car.QUEUE + 8, 0, 0, 0)))
    live(); advance(1000)
    for name, first, wait in (("the reversing camera", 0, 5000), ("a call", 1, 3000), ("a message over the picture", 5, 2000))[:2 if MODEL else 3]:      # a 3.0 has no number for a message
        n = len(Car.says); Car.menu(first); advance(wait)
        check(name + ": left alone", len(Car.says) == n and Car.get(Car.STATUS) == first, Car.says)
        Car.menu(Car.OTHER); given = len(Decoder.given); advance(4000)
        check("and after it the picture comes back", Car.says[n:] == [3] and len(Decoder.given) > given + 60 and Decoder.given[-1] in Car.sent[-3:], (Car.says[n:], len(Decoder.given) - given))
    Car.car_takes(0); advance(1500)
    check("the phone gives the screen back: the page is there again", props["live"] == 0 and Car.says[-1] == 3 and Decoder.freed == 1, (props, Car.says))
    advance(5000); check("and it stays", props["live"] == 0 and not Car.stream)
    live(); Car.menu(3); place(2); advance(1500)
    check("the unit's own CarPlay view comes: nothing is said against it", Car.says[-1] == 3 and Car.get(Car.STATUS) == 3 and Car.stream, Car.says)
    check("the menu was never asked to switch", not Car.asked_menu)


def jam():
    Car.plays = False
    connected(first_size=False); live((10, 56 + 188, 748, 480)); advance(30000)
    check("a player that does not read does not hold up the picture", len(Decoder.given) > 850 and Decoder.given == Car.sent[:len(Decoder.given)] and Car.lost < 3, (len(Decoder.given), len(Car.sent), Car.lost))
    check("said once", the_log().count("the ring is emptied") == 1)


def silent():
    Car.answers = False
    connected(); press(2, 1)
    check("DiPO.exe does not answer", until(lambda: props["live"] == -2, 8000), props)
    check("the screen's owner is as before, and the queue is free", Car.get(Car.SCREEN + 0x1C) == 0 and u32(Car.QUEUE + 16) == 0)
    advance(5000); check("it is not tried again by itself", the_log().count("the car has the screen" if MODEL else "asking the phone") == 1 and not Car.asked_phone)      # a 3.0 is not even asked, as it did not take the first call


def nothing():
    Car.phone_sends = False
    connected(); press(2, 1)
    check("the phone sends nothing: three tries, then it is said", until(lambda: props["live"] == -3, 60000) and Car.says == [3, Car.OTHER] * 3, (props, Car.says))
    check("no decoder was asked for", Decoder.comp == 0)


def gone():
    connected(); live(); Car.lives = False; running.remove("DiPO.exe"); advance(3000)
    check("DiPO.exe ends", now_is("car", "live") == (0, 0) and Decoder.freed == 1, props)
    Car.lives = True; running.insert(2, "DiPO.exe"); Car.stop(); Car.begin(); Car.connect()
    check("and is found again", until(lambda: props["car"] == 2 and props["size"] == 0, 5000), props)


def stale():
    connected(); Car.mem[Car.ASK_NOT] = 0; Car.menu(3); advance(2000)
    check("the unit's own CarPlay view has the picture", Car.stream and Car.asked_menu)
    n = len(Car.says); press(2, 1)
    check("the menu never said that it is gone: the picture is asked for anew, as it has no beginning", until(lambda: props["live"] == 2, 40000) and Car.says[n:] == [3, Car.OTHER, 3], (props, Car.says))


def back():
    start(); Car.put(Car.CLIENT + 0x160, *Car.OURS); Car.connect(); advance(700); place(4); advance(500)
    check("the app ended meanwhile, and the iPhone has the full size", now_is("car", "size") == (2, 2), props)
    live()
    check("the menu does not switch to the unit's own CarPlay", len(Car.asked_phone) == 1 and not Car.asked_menu)


def busy():
    connected(); Car.slow = 9000; press(2, 1)
    check("DiPO.exe has something else to do for nine seconds", until(lambda: props["live"] == -2, 8000), props)
    advance(9000); Car.menu(2); advance(3000)
    check("late as it is, it does not ask the phone any more, and the unit's own CarPlay does not come up", not Car.asked_phone and not Car.asked_menu and Car.get(Car.SCREEN + 0x1C) == 0, (Car.asked_phone, Car.says))
    Car.busy = now + 9000; press(2, 1)
    check("nor when it does not even take the call", until(lambda: props["live"] == -2, 8000), props)
    advance(9000); Car.menu(Car.OTHER); advance(3000); check("again nothing comes up", not Car.asked_phone and not Car.asked_menu)
    live()


def words():
    start(); place(4); advance(900)
    check("the program of the car's CarPlay is there, and no iPhone", now_is("car") == (1,), props)
    place(2); advance(500)
    check("the collapsed tile says that CarPlay waits for an iPhone, in its name", tiles and tiles[-1][0] == "CarPlay+ \u00b7 Connect the iPhone" and tiles[-1][1] == "", tiles)
    n = len(tiles); Car.connect(); advance(8000)
    check("the iPhone comes: the name follows, once, a few seconds later and not at every look", len(tiles) == n + 1 and tiles[-1][0] == "CarPlay+ \u00b7 iPhone connected", tiles[n:])
    advance(8000); check("and nothing is registered again while nothing changes", len(tiles) == n + 1, tiles[n:])
    place(3); advance(300); check("with the app open the tile is empty", tiles[-1] == ("", ""), tiles[-1])
    place(2); advance(300); check("and given again after a change of the widget's state", tiles[-1][0] == "CarPlay+ \u00b7 iPhone connected", tiles[-1])
    check("the log says what was given", 'name "CarPlay+ \xc2\xb7 iPhone connected", second line ""' in the_log(), the_log()[-400:])
    check("never more than 63 characters", all(len(a) < 64 and len(b) < 64 for a, b in tiles), tiles)


def leave():
    connected(); live()
    timers.clear(); threads.append(gui); gui.wake, gui.then = now, lambda: 0; advance(3000)
    check("the page is ended: the next iPhone gets the car's own size", picture_size() == Car.UNIT and told() == Car.UNIT[:4], (picture_size(), told()))
    check("and the program does end", "exit 0" in the_log() and gui not in threads)
    check("no mark is left", not os.path.exists(real(HOME + "data\\full-try")))


def replug():
    start(before=lambda: (Car.connect(), Car.unplug())); place(4); advance(900)
    check("an iPhone was there and went before the app was started: the size is set all the same", told() == Car.OURS[:4] and picture_size() == Car.OURS, (told(), picture_size()))
    press(2, 1)
    for i in range(3):
        if i: Car.unplug(); advance(1500)
        Car.connect(); check("it gets the full size, and is shown", Car.size == (748, 856) and until(lambda: props["live"] == 2 and props["pictureHeight"] == 856, 6000), (Car.size, props))
    timers.clear(); threads.append(gui); gui.wake, gui.then = now, lambda: 0; advance(8000)
    check("the page is ended: the next iPhone gets the car's own size", picture_size() == Car.UNIT and told() == Car.UNIT[:4], (picture_size(), told()))
    check("and the screen is given back before the program ends", Car.says[-1] == Car.OTHER and "exit 0" in the_log() and u32(Car.QUEUE + 16) == 0, Car.says)


def handed():
    connected(); live(); Car.put(Car.SCREEN + 0x1C, 2 if MODEL else 3); place(2); advance(1500)      # a 3.0 also has 2 for the phone
    check("the screen is given back however the phone has it", Car.says == [3, Car.OTHER] and Car.get(Car.SCREEN + 0x1C) == 0, Car.says)


def nolist():
    start(before=lambda: MODEL and Car.put(0xB810C, 0x7FFF0000)); place(4); advance(900); Car.connect(); advance(1200); live()
    check("a list out of reach is said, and the first iPhone still gets the full size", Car.size == (748, 856) and ("cannot be read (7fff0000" in the_log()) == bool(MODEL))


def own():
    connected(); Car.mem[Car.ASK_NOT] = 0; Car.menu(3); advance(3000)
    check("the unit's own CarPlay view asks for the large picture: its player gets none of it", Car.stream and len(Car.sent) > 50 and Car.played == 0 and Car.player == "waits", (len(Car.sent), Car.played, Car.player))


def faster():
    connected(); signal = Car.signal

    def first():
        Car.signal = signal
        if Car.player == "waits": Car.player = "reads"; soon_done.append((now + .5, Car.play))
        else: signal()
    Car.signal = first; live(); advance(5000)
    check("the unit's player is faster once and fails: the picture stays all the same", Car.player == "failed" and drawn["n"] > 100 and Car.lost == 0, (Car.player, drawn, Car.lost))


def tap(x=300, y=400, told=True):
    Car.touches.clear(); Car.touch(1, (x, y), (x, y)); advance(3)
    if told: press(3, 1)
    advance(700); return Car.touches == [(1, x - 10, y - 56), (0, x - 10, y - 56)]


def clock():
    global now
    connected(); live(); got = []
    for wait in (1, 30000, 34000, 40000, 66000, 100, 20000, 131000): now += wait; advance(300); got.append(tap())      # skipped, not run through
    check("taps arrive at any time, though the unit's touch times begin anew every 65.5 seconds", all(got), got)
    place(3); advance(1500); place(4); until(lambda: props["live"] == 2, 5000); check("and after the home screen", tap())
    Car.unplug(); advance(1500); Car.connect(); advance(1500); press(2, 1); until(lambda: props["live"] == 2, 5000); check("and after the iPhone was unplugged", tap())


def swipes():
    connected(); live(); advance(500); named = lambda: len(Car.fingers)
    way = [(600 - 10 * i, 500) for i in range(40)]; Car.touch(1, *way); advance(1000)
    check("a swipe that the page is not told of arrives whole, and once", Car.touches == [(int(i < 39), x - 10, y - 56) for i, (x, y) in enumerate(way)] and named() == 1, Car.touches)
    check("a tap that the page is not told of does not: it may be the unit's own", not tap(told=False) and named() == 1, Car.touches)
    Car.touch(1, *[(700, 20 + 10 * i) for i in range(40)]); advance(1000)
    check("nor a swipe that comes in from outside the picture", named() == 1, Car.touches)
    advance(5000); press(3, 1); advance(1000)
    check("and those are not passed on later", named() == 1, Car.touches)
    check("then a tap as ever", tap())


def broken():
    connected(); live(); advance(2000); Car.stop(); n = len(Car.sent); advance(300)
    check("the stream ends by itself: the page says that it asks again", props["live"] == 1 and props["pictureHeight"] == 0, props)
    check("and the picture is back soon, with touches", until(lambda: props["live"] == 2, 4000) and len(Car.sent) > n and tap(), props)
    Car.phone_sends = False; Car.stop(); advance(3000); Car.unplug(); advance(2000); Car.phone_sends = True; Car.connect()
    check("the iPhone's connection ends too: once it is back, so is the picture, without a tap", until(lambda: props["live"] == 2, 8000), props)


def early():
    begin = Car.begin
    Car.begin = lambda: (begin(), Car.put(Car.SESSION, 2))          # the first iPhone is just connecting, and has not been told a size
    start(); check("the full size is set at once, without a tap", picture_size() == Car.OURS, picture_size())
    Car.connect(); advance(1200); check("so the first iPhone after the unit's start has the full size", Car.size == (748, 856) and now_is("car", "size") == (2, 2), (Car.size, props))
    place(4); live()
    check("a mark says that it is being tried", os.path.exists(real(HOME + "data\\full-try")))
    advance(60000); check("and is gone after a minute", not os.path.exists(real(HOME + "data\\full-try")))


def again():
    os.makedirs(real("\\UH2\\lysview")); put(HOME + "data\\out\\view-0008.log", b"the run before"); put(HOME + "data\\out\\view-0006.log", b"long ago")
    put(HOME + "data\\full-try"); start(); advance(4000)
    on_stick = {f: open(real("\\UH2\\lysview\\" + f), "rb").read() for f in os.listdir(real("\\UH2\\lysview"))}
    check("a stick with a lysview folder gets this log and those of the runs before", sorted(on_stick) == ["log.txt", "view.1.log", "view.3.log"] and (on_stick["view.1.log"], on_stick["view.3.log"]) == (b"the run before", b"long ago") and b"[view]" in on_stick["log.txt"], on_stick.keys())
    press(2, 0); advance(20000); at = real("\\UH2\\lysview\\log.txt"), real(HOME + "app\\log.txt")
    texts = [open(f, "rb").read() for f in at]
    check("both copies of the log grow by what is new, and nothing is written twice", all(len(t) > len(on_stick["log.txt"]) and t.decode("latin-1") in the_log() and wrote[f] == len(t) for f, t in zip(at, texts)), [(len(t), wrote.get(f)) for f, t in zip(at, texts)])
    os.remove(at[0]); advance(4000); check("a stick that has lost it gets all of it again", len(open(at[0], "rb").read()) >= len(texts[0]))
    check("no picture of the car yet", not props.get("photo"), props)
    put("\\UH2\\lysview\\car.jpg", b"a picture"); advance(4000); mine = real(HOME + "data\\car.png")
    check("one on the stick is taken, and the page told", props.get("photo") == 1 and open(mine, "rb").read() == b"a picture" and wrote[mine.replace(".png", ".new")] == 9, (props, wrote))
    advance(8000); check("once", wrote[mine.replace(".png", ".new")] == 9); put("\\UH2\\lysview\\car.png", b"another picture"); advance(4000); check("a new one takes its place", open(mine, "rb").read() == b"another picture")
    put("\\UH2\\lysview\\car.png", b"\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR" + struct.pack(">2I", 8000, 8000) + b"flat"); advance(8000); check("one that takes too much memory to open does not", open(mine, "rb").read() == b"another picture" and the_log().count("is too large") == 1)
    put("\\UH2\\lysview\\car.png", b"\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR" + struct.pack(">2I", 1290, 2796) + b"a screenshot"); advance(4000); check("a screenshot of an iPhone does, and nothing else is left", open(mine, "rb").read().endswith(b"a screenshot") and not os.path.exists(real(HOME + "data\\car.new")))
    check("the unit went down within a minute of the last start: the size is left alone", not Car.written and props["size"] == 0, Car.written)
    check("but only this once", not os.path.exists(real(HOME + "data\\full-try")))
    press(1, 1); advance(600); check("and a tap sets it", picture_size() == Car.OURS)


def other():
    start(); place(4); advance(300); Car.connect(); press(1, 1); press(2, 1); advance(3000)
    check("another DiPO.exe is not touched", now_is("car", "size", "live") == (-2, 0, 0) and not Car.written and not Car.says, (props, Car.written))


def closed():
    start(); place(4); press(1, 1); press(2, 1); advance(3000)
    check("no way in", props["car"] == -1 and not Car.written, props)


def refused():
    start(); place(4); press(1, 1); advance(600)
    check("nothing can be written: said, and nothing more is tried", now_is("car", "size") == (-1, 0), props)
    Car.connect(); advance(700); press(2, 1); advance(3000); check("not by Show CarPlay either", not Car.says and props["live"] == 0)


# ---- the car's own decoder on a 3.0 (PLANE_STORIES): the filters are the stand-in Plane ----
def end_it(): timers.clear(); threads.append(gui); gui.wake, gui.then = now, lambda: 0; advance(3000)


def plane():
    """the whole way on an IHU 3.0 with the car's decoder"""
    connected()
    check("before a stream is known nothing lies under the page", now_is("car", "size", "live", "under") == (2, 2, 0, 0), props)
    check("what a run that died may have left on the display is looked after, once, at the start", Plane.checked == 1, Plane.checked)
    check("nothing is said to the unit unasked", not Car.says and not Car.relaxed and not any(a < 0x200000 for a, n in Car.written), (Car.says, Car.relaxed, Car.written))
    live(); advance(20000)
    check("the page knows that the picture lies under it", now_is("live", "under") == (2, 1), props)
    check("the car allowed the phone to take the screen, then is told once that CarPlay is on it; its menu is not asked to switch", Car.relaxed == 1 and Car.says == [3] and not Car.asked_menu, (Car.relaxed, Car.says, Car.asked_menu))
    check("and still knows what the menu itself said", Car.get(Car.STATUS) == Car.OTHER)
    check("CarPlay asked for from the beginning is told to the filters", Plane.anew == 1, Plane.anew)
    check("the filters are joined once, for the picture as it is", Plane.opened == [(748, 856, 0, 748, 748, 856)], Plane.opened)
    check("the picture has its place before the page says that it is there", [x for x in Plane.places if x] == [(10, 56, 748, 856)], Plane.places)
    check("the unit's player gets none of the large pictures, and goes on waiting", Car.played == 0 and Car.player == "waits" and Car.lost == 0, (Car.played, Car.player, Car.lost))
    n = len(Decoder.given)
    check("every picture reaches the filters, whole and in order, with start codes, also over the end of the ring", n > 550 and Decoder.given == Car.sent[:n] and len(Car.sent) - n < 4, (n, len(Car.sent)))
    check("30 a second", re.findall(r"in ten seconds: (\d+) pictures given, (\d+) shown", the_log())[-1] in (("299", "299"), ("300", "300"), ("298", "298")) or all(150 < int(a) < 330 and a == b for a, b in re.findall(r"in ten seconds: (\d+) pictures given, (\d+) shown", the_log())[1:]), re.findall(r"\[plane\].*", the_log())[-3:])
    check("the log says how it goes every ten seconds", len(re.findall(r"\[plane\] in ten seconds: \d+ pictures given, \d+ shown; \d+ wait in the filters' queue, \d+ in the app's", the_log())) >= 2, re.findall(r"\[plane\].*", the_log()))
    check("OpenGL draws nothing of it, and OpenMAX is not asked for", GPU.draws == 0 and Decoder.comp == 0 and "[video]" not in the_log(), (GPU.draws, Decoder.comp))
    area = (10, 56, 748, 856)
    check("touches are taken where the picture is", struct.unpack_from("<4I", Car.mem, Car.INPUT + 0xC) == area == struct.unpack_from("<4I", Car.mem, Car.THREAD + 0xF0))
    check("a tap", tap())
    place(3); advance(1500)
    check("away from full view the picture goes, and the car takes the screen back", Plane.place is None and Car.says == [3, Car.OTHER] and Car.get(Car.SCREEN + 0x1C) == 0 and not Car.stream and Car.get(Car.STATUS) == Car.OTHER, (Plane.place, Car.says))
    check("the touches' place is as before, and the filters are let go", struct.unpack_from("<4I", Car.mem, Car.INPUT + 0xC) == (10, 424, 748, 480) and Decoder.freed == 1 and now_is("live", "pictureHeight") == (0, 0), props)
    place(4); check("back in full view it goes on by itself", until(lambda: props["live"] == 2, 5000) and Car.says == [3, Car.OTHER, 3] and len(Plane.opened) == 2)
    advance(1000); end_it()
    check("the app ends: the screen and the display are the car's again before the program is gone", Car.says[-1] == Car.OTHER and Plane.ended == 1 and Plane.place is None and Decoder.freed == 2 and "exit 0" in the_log(), (Car.says, Plane.ended, Plane.place, Decoder.freed))
    Car.unplug(); advance(600); check("the unit's player was let go", Car.player == "none")


def covered():
    """the display goes to something else, the camera for one, and the menu says nothing of it"""
    connected(); live(); advance(1000)
    n, freed = len(Car.says), Decoder.freed; Plane.covered = True; advance(25000)
    check("the menu and the phone are left alone, however long it takes", len(Car.says) == n and len(Plane.opened) == 1 and Decoder.freed == freed and props["live"] == 2 and Car.get(Car.STATUS) == Car.OTHER, (Car.says[n:], Plane.opened, props))
    Plane.covered = False
    check("it is over: the filters are let go", until(lambda: Decoder.freed == freed + 1, 3000), Decoder.freed)
    check("and with new ones CarPlay is back by itself", until(lambda: len(Plane.opened) == 2 and props["live"] == 2, 8000), (props, Car.says[n:]))
    check("what may have been left on the display is looked after", Plane.tidied > 100)


def coveredlong():
    """the menu says that the camera is over, and the display is not given back yet"""
    connected(); live(); advance(1000)
    n = len(Car.says); Car.menu(0); Plane.covered = True; advance(3000); Car.menu(Car.OTHER); advance(6000)
    check("nothing is asked and nothing is opened, whatever the menu says", len(Car.says) == n and len(Plane.opened) == 1 and props["live"] == 1, (Car.says[n:], props))
    Plane.covered = False
    check("the display is given back: CarPlay comes by itself", until(lambda: len(Plane.opened) == 2 and props["live"] == 2, 8000) and Car.says[n:] == [3], (props, Car.says[n:]))


def covernative():
    """the camera, and then the car's own CarPlay page, whose display mode graph30 takes for the camera's for ever: the menu says CarPlay, so the display is let go, the car is made to
    leave its (black) page, and the phone is asked again"""
    connected(); live(); advance(1000)
    n, freed = len(Car.says), Decoder.freed; Car.menu(0); Plane.covered = True; advance(3000)
    check("the camera: nothing is asked, and nothing is let go", len(Car.says) == n and not Plane.uncovered and len(Plane.opened) == 1, (Car.says[n:], Plane.uncovered, Plane.opened))
    Car.menu(3); advance(800)
    check("the menu says CarPlay for a short while: that may be its own call, nothing happens yet", not Plane.uncovered and len(Car.says) == n, (Plane.uncovered, Car.says[n:]))
    check("it stays: graph30 is told that the display is the car's own page's", until(lambda: Plane.uncovered == 1, 4000), Plane.uncovered)
    check("the car is made to leave its page, then the phone is asked for its screen", until(lambda: Car.says[n:] == [Car.OTHER, 3], 4000), Car.says[n:])
    check("the display is told that the mode that is there is the car's own", Plane.anew == 2, Plane.anew)
    check("and CarPlay is back, with new filters", until(lambda: len(Plane.opened) == 2 and props["live"] == 2, 12000), (props, Plane.opened))
    log = the_log()
    check("the log says what happened, and what was said is on the disk as it happened", re.search(r"\[car\] the display is taken by something else \(the camera, say\): the menu says \d+, the screen's owner is \d+", log) and "[car] the display is given back: the menu says 3" in log and "[car] after the camera: the menu says 3 (CarPlay)" in log and "the car has left its CarPlay page" in log, re.findall(r".*\[car\].*(?:display|camera|CarPlay page).*", log))


def coverback():
    """the camera is over, graph30 has the display back, and the car is on its own CarPlay page all the same: the same, without the display to let go"""
    connected(); live(); advance(1000)
    n = len(Car.says); Car.menu(0); Plane.covered = True; advance(3000)
    Car.menu(3); Plane.covered = False
    check("the car is made to leave its page, then the phone is asked, with no more than a second of waiting", until(lambda: Car.says[n:] == [Car.OTHER, 3], 2500) and not Plane.uncovered, (Car.says[n:], Plane.uncovered))
    check("and CarPlay is back", until(lambda: len(Plane.opened) == 2 and props["live"] == 2, 12000), (props, Plane.opened))
    check("the display was given back, and said so", "[car] the display is given back: the menu says" in the_log(), re.findall(r".*\[car\] the display.*", the_log()))


def notjoined():
    """the filters do not join: the processor decodes this connection, and says why"""
    Plane.joins = False; connected(); live(); advance(1000)
    check("the filters do not join: the log says why, and that the processor takes over", len(Plane.opened) == 1 and "the car's decoder cannot be had (the test says so)" in the_log() and "the car's decoder does not join" in the_log(), (Plane.opened, re.findall(r".*\[(?:car|plane)\].*", the_log())[-6:]))
    check("it is not tried again by itself", until(lambda: props["live"] == 2 and len(shown) > 20, 12000) and len(Plane.opened) == 1 and Plane.state == Plane.NONE, (props, len(shown), Plane.opened))
    check("and the picture is the processor's: every one decoded by the program itself, drawn by OpenGL, nothing under the page", shown[:20] == WANT[:20] and GPU.draws > 20 and props["under"] == 0, (len(shown), props))
    Car.unplug(); advance(2000); Plane.joins = True; Car.connect(); press(2, 1)
    check("with the next connection of the iPhone the car's decoder is tried again", until(lambda: len(Plane.opened) == 2 and props["live"] == 2 and props["under"] == 1, 12000), (Plane.opened, props))


def nokey():
    connected(); live(); advance(2000); n = len(Car.says); Plane.wants_key = True; Plane.deaf = True
    check("the renderer waits for a whole picture: the phone is asked again, as it sends one only at the start", until(lambda: len(Car.says) > n, 3000) and Car.says[n:n + 2] == [Car.OTHER, 3][:len(Car.says) - n], Car.says)
    Plane.wants_key = Plane.deaf = False; check("and it is back", until(lambda: props["live"] == 2 and len(Plane.opened) == 2, 6000), props)


def opening():
    connected(); Plane.busy_until = now + 5000; press(2, 1); advance(4000)
    check("a picture of the car's own is up: what comes meanwhile waits", not Plane.opened and props["live"] == 1 and len(Car.says) == 1 and Car.lost == 0, (Plane.opened, props, Car.says, Car.lost))
    check("then nothing is missing", until(lambda: props["live"] == 2, 6000) and Decoder.given == Car.sent[:len(Decoder.given)] and Car.says == [3], (props, len(Decoder.given), Car.says))


def playerless():
    """the unit's own player has been ended for our picture, and pictures of its own size come"""
    Plane.alone = True; Car.plays = False; connected(first_size=False); live((10, 56 + 188, 748, 480)); before = Car.lost; advance(9000)
    check("the ring is emptied before it is full: the phone's stream never waits", Car.lost == before == 0 and Decoder.given == Car.sent[:len(Decoder.given)] and len(Decoder.given) > 280, (before, Car.lost, len(Decoder.given)))
    check("the small picture's place is the middle of the full one", [x for x in Plane.places if x][:1] == [(10, 56 + 188, 748, 480)] and Plane.opened[0][:2] == (748, 480), (Plane.places[:3], Plane.opened))


def planecpu():
    """the setting says the processor: the car's decoder is not asked for"""
    connected(); live(); advance(3000)
    check("the processor decodes it, and the log says that it is what is chosen", "the picture is decoded by the processor: that is what is chosen" in the_log() and shown == WANT[:len(shown)] and len(shown) > 20, (len(shown), re.findall(r".*the picture is decoded.*", the_log())))
    check("no filters, no place, nothing under the page", not Plane.opened and not Plane.places and props["under"] == 0 and Plane.anew == 0 and GPU.draws > 20, (Plane.opened, Plane.places, props, GPU.draws))


def planebroken():
    """the filters fail while CarPlay runs: it ends, and the page says why"""
    connected(); live(); advance(2000); Plane.broken = True
    check("a failure of the filters ends CarPlay, and says that it was theirs", until(lambda: props["live"] == -5, 5000) and "there will be no picture" in the_log() and Plane.place is None, (props, Plane.place))
    advance(3000); check("and the car has the screen back, with nothing open", Car.says == [3, Car.OTHER] and Plane.state == Plane.NONE, (Car.says, Plane.state))


def planedim():
    """the driver display on, and the car's decoder: the card is cut out of the picture that the unit's renderer puts on the middle screen (layer 4, RGB, 32 bits a dot, rows of 3072
    bytes), read from the address that the chip shows. The decoder's own address (an NV12 picture that is not linear) is not read for it"""
    Phys.setup(); connected(); press(26, 2); live(); advance(3000)
    log = the_log()
    drawn_from = lambda: {m for m in Phys.maps if 0x7A000000 <= m[0] < 0x7B000000}
    dot = lambda dx, dy: Phys.dot(u32(Phys.DU + 0x120), 96 + dx, 16 + dy)              # the visible part of the layer is 96,16 448 x 352; the card, 447 x 352, begins in it
    check("the log says that the card is read from the decoder's picture", "the car's decoder is in use: the card is read from its picture" in log and "no picture for the driver display" not in log, re.findall(r".*\[dim\].*", log))
    check("the layer is found by its place and size, and logged with its registers", "[dim] the card is read from layer 4 of output 1 (the middle screen): 748 x 856 at 10,56 from 0,0, mode 4001, format 2, MWR 768: its place and size are CarPlay's" in log, re.findall(r".*\[dim\] the card is.*", log))
    check("the three addresses, DSSR and the one on show are logged", "[dim] layer 4: DSA0R 7ad00000 DSA1R 7aa00000 DSA2R 7a700000, DSSR 4900 (the group's 0): the chip shows DSSR says DSA0R -> picture 0" in log, re.findall(r".*\[dim\] layer 4.*", log))
    check("the first 16 dots of rows 0, 428 and 800 are logged, as the words that they are", "[dim] row 0, the first 16 dots, 4 bytes a dot, rows of 3072 bytes: 0000ff00 0000ff00" in log and "[dim] row 428, the first 16 dots, 4 bytes a dot, rows of 3072 bytes: 00f0f0f0 00f0f0f0" in log and "[dim] row 800, the first 16 dots, 4 bytes a dot, rows of 3072 bytes: 0000ff00" in log, re.findall(r".*\[dim\] row.*", log))
    check("the averages of the card are logged, and that it is read as 32 bits", re.search(r"as 32-bit dots: averages R 21[5-7] G 14[3-5] B 14[3-5]; 100 of 100 dots have the most common X byte; a dot differs from its neighbour by [0-2]: looks like a picture", log) and "[dim] the card is read as 32-bit dots, rows of 3072 bytes" in log, re.findall(r".*\[dim\] the card.*", log))
    check("the bars come first: the white frame, and the second bar, yellow", until(lambda: Phys.dot(u32(Phys.DU + 0x120), 100, 240) == 0xFFFFFF00 and Phys.dot(u32(Phys.DU + 0x120), 3, 3) == 0xFFFFFFFF, 2000), (hex(u32(Phys.DU + 0x120)),))
    advance(5000)
    check("the bars are over after six seconds", "[dim] the bars are over: the card from now on" in the_log(), re.findall(r".*bars.*", the_log()))
    advance(2000)
    led = u32(Phys.DU + 0x120)
    check("the layer is led to the memory of ours (layer 7), and the card of the first picture is in it: the left half grey, the right half red", 0x7C000000 <= led < 0x7C000000 + 0x300000 and dot(100, 176) == 0xFFF0F0F0 and dot(350, 176) == 0xFFC03030, (hex(led), hex(dot(100, 176)), hex(dot(350, 176))))
    check("its first and last row are the crop's (above and below it the picture is green), the X byte is no colour, and what is outside the card is black", dot(100, 0) == 0xFFF0F0F0 and dot(100, 351) == 0xFFF0F0F0 and dot(350, 0) == 0xFFC03030 and dot(350, 351) == 0xFFC03030 and Phys.dot(led, 5, 5) == 0xFF000000 and dot(100, 352) == 0xFF000000, [hex(dot(100, 0)), hex(dot(100, 351)), hex(dot(100, 352))])
    Phys.video_show(2, 1); advance(2500)                                                # the renderer turns to its third picture, shown as DSA1R: DSSR's bit says it
    check("what the chip shows is the card: the third picture, as DSA1R (not DSA0R, the first)", dot(100, 176) == 0xFF30A050 and dot(350, 176) == 0xFF8030A0 and dot(100, 0) == 0xFF30A050 and "the chip shows DSSR says DSA1R -> picture 1" in the_log(), (hex(dot(100, 176)), hex(dot(350, 176))))
    Phys.video_show(1, 0); advance(2500)
    check("then the second one, as DSA0R again, with an X byte of FF that is no colour", dot(100, 176) == 0xFF2060C0 and dot(350, 176) == 0xFFF0C020 and dot(100, 351) == 0xFF2060C0, (hex(dot(100, 176)), hex(dot(350, 176))))
    maps = [m for m in Phys.maps if 0x7A000000 <= m[0] < 0x7B000000]
    check("the three pictures are mapped from their own pages, 3072 x 1024 bytes each, once each, and nothing else of RAM; the decoder's own buffers are not read", sorted(maps) == sorted((b, 0x300000) for b in Phys.VIDEO) and not [m for m in Phys.maps if 0x90000000 <= m[0] < 0xA0000000], ([(hex(a), n) for a, n in Phys.maps if 0x30000000 <= a < 0xF0000000],))
    check("each is logged once, and the program never wrote to any of them", len(re.findall(r"\[dim\] the picture at 7a[0-9a-f]{6} is mapped, for reading only: 3145728 bytes", the_log())) == 3 and not Phys.wrote, (re.findall(r".*is mapped.*", the_log()), Phys.wrote[:3]))
    check("the decoder's address is not logged in this mode", "the decoder's picture" not in the_log(), re.findall(r".*the decoder's picture.*", the_log())[:2])
    nv = lambda: len([m for m in Phys.maps if 0x7A000000 <= m[0] < 0x7B000000]); n = nv()      # (layer 7's memory of ours is mapped again whenever the layer is led anew)
    for at, why in ((0x7C000000, "inside the display's picture window"), (0x30000000, "not in RAM"), (0x7AD00008, "not 16-aligned"), (0xFF000000, "not in RAM")):
        Phys.video_show(0, 0); w32(Phys.DU + 0x420, at); advance(2500)                  # the shown one is at an address that is not to be read: the card goes, the layer is the car's again
        check("an address that is %s is logged, not mapped, not read, and the card is taken away" % why, "[dim] the picture at %x (3145728 bytes) is not read: %s" % (at, why) in the_log() and nv() == n and u32(Phys.DU + 0x120) == 0x7B200000, (hex(at), nv() - n, hex(u32(Phys.DU + 0x120))))
    Phys.video_show(0, 0); advance(2500)
    check("the next good address brings the card back, without a new map", dot(100, 176) == 0xFFF0F0F0 and nv() == n, (hex(dot(100, 176)), nv() - n))
    w32(Phys.DU + 0x418, 12); advance(1500)                                              # not in CarPlay's place any more, but the layer is as wide
    check("a layer that is not exactly in CarPlay's place, but as wide and not 1 or 5, is taken, and the log says so", "[dim] the card is read from layer 4 of output 1 (the middle screen): 748 x 856 at 12,56 from 0,0, mode 4001, format 2, MWR 768: no layer has CarPlay's place and size exactly; it is not layer 1 or 5 and is as wide" in the_log(), re.findall(r".*\[dim\] the card is read from.*", the_log()))
    w32(Phys.DU + 0x410, 700); advance(2500)
    check("one that is not as wide: no card, and the log says that no layer is CarPlay's", "no layer of the middle screen is CarPlay's picture (10,56 748x856)" in the_log() and u32(Phys.DU + 0x120) == 0x7B200000, (re.findall(r".*no layer of the middle.*", the_log()), hex(u32(Phys.DU + 0x120))))
    w32(Phys.DU + 0x410, 748); w32(Phys.DU + 0x418, 10)
    for i, b in enumerate(Phys.VIDEO): uc.mem_write(b, Phys.picture16())                # the picture is 16 bits a dot, rows of 1536 bytes, and the registers still say 32 (EDF 2)
    Phys.video_show(0, 0); advance(2500)
    grey = lambda x: round(min(255, x * 255 // 747) // 8 * 255 / 31)                      # RGB565 expanded: 5 bits to 8
    got = (dot(100, 176) & 255, dot(350, 176) & 255)
    want = (grey(100 * 748 // 447), grey(350 * 748 // 447))
    check("a picture that looks wrong as 32 bits is read as 16 (RGB565, rows of 1536 bytes): a grey that grows from the left, as it is", "[dim] the card is read as 16-bit dots, rows of 1536 bytes" in the_log() and all(abs(a - b) <= 12 for a, b in zip(got, want)) and got[0] < got[1] - 60, (got, want, re.findall(r".*\[dim\] the card.*", the_log())))
    check("both readings are logged with their averages when it turns to the other", len(re.findall(r"the card \(748 x 588 at 0,40\) as (?:32|16)-bit dots: averages", the_log())) == 3, re.findall(r".*the card \(748.*", the_log()))


def guided(n):
    """who guides, as DiPO.exe notes it (0: no one, 1: the iPhone, 2: the car's own navigation)"""
    Car.put(Car.APP + 8, n)


def planeguide():
    """the driver display on, and the iPhone guides, then does not, then does again: drawn, the car's own picture back, drawn again but not with the bars"""
    Phys.setup(); connected(); press(26, 2); live(); advance(1500)
    layer = lambda: (u32(Phys.DU + 0x120), u32(Phys.DU + 0x124))
    bars = lambda: Phys.dot(u32(Phys.DU + 0x120), 100, 240) == 0xFFFFFF00
    check("the iPhone guides: the layer is led to ours and the bars are on it", 0x7C000000 <= layer()[0] < 0x7C300000 and until(bars, 500) and "the iPhone's turn-by-turn entity is 1 (the iPhone guides); the screen's owner is 1" in the_log(), (hex(layer()[0]), re.findall(r".*turn-by-turn.*", the_log())))
    guided(0); advance(1500)
    check("it does not guide any more: the layer's addresses are the car's again, and the log says so", layer() == (0x7B200000, 0x7B400000) and "[dim] the iPhone does not guide a route: the car's own picture is back" in the_log() and "the iPhone's turn-by-turn entity is 0 (none)" in the_log(), (tuple(map(hex, layer())), re.findall(r".*iPhone.*", the_log())))
    advance(2000); check("and it stays so", layer() == (0x7B200000, 0x7B400000), tuple(map(hex, layer())))
    guided(1); advance(1500)
    dot = lambda dx, dy: Phys.dot(u32(Phys.DU + 0x120), 96 + dx, 16 + dy)
    check("it guides again: the card is drawn, at once and without the bars", 0x7C000000 <= layer()[0] < 0x7C300000 and dot(100, 176) == 0xFFF0F0F0 and dot(350, 176) == 0xFFC03030 and not bars() and "[dim] the iPhone guides a route: the map is drawn" in the_log(), (hex(layer()[0]), hex(dot(100, 176))))
    advance(6000)
    check("the bars were not begun a second time: they never ran out", "[dim] the bars are over" not in the_log(), re.findall(r".*bars.*", the_log()))
    guided(2); advance(1500)
    check("the car's own navigation guides: not drawn, and the car's own picture is back", layer() == (0x7B200000, 0x7B400000), tuple(map(hex, layer())))
    check("it is logged when the value changes, not at each look", len(re.findall(r"turn-by-turn entity is", the_log())) == 4 and len(re.findall(r"is another one", the_log())) == 0, re.findall(r".*turn-by-turn.*", the_log()))
    check("nothing of AppState, its global or the code that is checksummed was written", not [w for w in Car.written if w[0] in (Car.APP_GLOBAL, Car.OWNER) or Car.APP <= w[0] < Car.APP + 28 or Car.APP_CODE <= w[0] < Car.APP_CODE + 339 * 4], Car.written)


def planeidle():
    """the driver display on, and the iPhone does not guide from the start: nothing is drawn, and nothing of the display is touched; it guides, and the bars come"""
    Phys.setup(); connected(); guided(0); press(26, 2); live(); advance(4000)
    layer = lambda: (u32(Phys.DU + 0x120), u32(Phys.DU + 0x124))
    check("not guiding: no layer is led anywhere, no memory is taken, and no layer is looked for", layer() == (0x7B200000, 0x7B400000) and not [m for m in Phys.maps if 0x70000000 <= m[0] < 0x80000000] and "has a picture at" not in the_log() and "no layer that may be drawn in" not in the_log(), (tuple(map(hex, layer())), Phys.maps))
    guided(1); advance(1500)
    check("it guides: the layer is led to ours, with the bars first", 0x7C000000 <= layer()[0] < 0x7C300000 and until(lambda: Phys.dot(u32(Phys.DU + 0x120), 100, 240) == 0xFFFFFF00, 500), tuple(map(hex, layer())))


def planesum():
    """the code that notes who guides is not the known one: it is not read, and the map is always drawn, as before; the log says so once"""
    Phys.setup(); connected(); press(26, 2); live(); advance(3000)
    log = the_log()
    check("the other code is logged, once", len(re.findall(r"\[car\] the code at 15d00 that notes what the phone guides is another one", log)) == 1 and "turn-by-turn entity" not in log, re.findall(r".*(?:another one|turn-by-turn).*", log))
    check("whether the iPhone guides is not known: the map is drawn, and the log says so once", len(re.findall(r"whether the iPhone guides is not known here: the map is always shown", log)) == 1 and 0x7C000000 <= u32(Phys.DU + 0x120) < 0x7C300000, (hex(u32(Phys.DU + 0x120)), re.findall(r".*iPhone guides.*", log)))
    guided(1); advance(1500)
    check("it is not asked again, with the same DiPO.exe", len(re.findall(r"is another one", the_log())) == 1, re.findall(r".*another one.*", the_log()))


def planeaside():
    """a 3.0 as run 10 showed it: layer 7 and layer 6 both hold a picture, so no spare layer's memory is free to lead the driver display's layer to; the unit's GraphicsLib gives a piece
    of video memory instead. The car's own pictures are never written; when the car sets the layer's addresses again, as it did while it drove, the layer is led back at once, as often as that
    happens, and it is not given up"""
    Phys.setup(); Phys.ensure(0x7C000000, 0x300000); uc.mem_write(0x7C000000, b"\x11" * 4096)        # layer 7 has a picture
    connected(); press(26, 2); live(); advance(9000)
    layer = lambda: (u32(Phys.DU + 0x120), u32(Phys.DU + 0x124))
    ours = lambda: Phys.PIECE <= layer()[0] < Phys.PIECE + 0x300000 and layer()[0] == layer()[1]
    dot = lambda dx, dy: Phys.dot(layer()[0], 96 + dx, 16 + dy)
    log = the_log()
    check("the layer is led to the library's piece, and the log says from where", ours() and "[screen] output 0, plane 1 is led from 7b200000, 7b400000 to memory of our own 0, 7e000000" in log and "has a picture: not taken" not in log, (tuple(map(hex, layer())), re.findall(r".*\[screen\].*", log)))
    check("the card is drawn there: the left half grey, the right half red", dot(100, 176) == 0xFFF0F0F0 and dot(350, 176) == 0xFFC03030, (hex(dot(100, 176)), hex(dot(350, 176))))
    check("the piece is asked for once, as one piece of the layer's two pictures and a note", len(Phys.pieces) == 1 and Phys.pieces[0][0] == 640 and Phys.pieces[0][1] * 2560 >= 2 * 1228800 + 16, Phys.pieces)
    bad = []
    for i in range(40):                                                                    # the car sets the layer up again, 40 times: each is put right within a look
        w32(Phys.DU + 0x120, 0x7B200000, 0x7B400000); advance(120)
        if not ours() or dot(100, 176) != 0xFFF0F0F0: bad.append((i, tuple(map(hex, layer())), hex(dot(100, 176))))
    check("each time the layer is led back to ours, with the card still in it, and the layer is never given up", not bad and "is given back" not in the_log() and "[screen] the car has set the layer up again: 7b200000, 7b400000" in the_log(), (bad[:3], re.findall(r".*\[screen\].*", the_log())[-4:]))
    check("the log tells the first few, not every one", len(re.findall(r"the car has set the layer up again", the_log())) <= 6, len(re.findall(r"the car has set the layer up again", the_log())))
    check("the car's own pictures were never mapped, so never written", not [m for m in Phys.maps if 0x7B100000 <= m[0] < 0x7C000000], [(hex(a), n) for a, n in Phys.maps])
    w32(Phys.DU + 0x120, 0x7B300000, 0x7B500000); advance(300)
    guided(0); advance(1500)
    check("the iPhone does not guide any more: the layer has the car's addresses that it last had, not the first ones, and the piece is given back", layer() == (0x7B300000, 0x7B500000) and len(Phys.freed) == 1, (tuple(map(hex, layer())), Phys.freed))


def planeprobe():
    """the driver display only looks: the renderer's layer is found and its picture read and logged, the decoder's own address as well; nothing is drawn, nothing is written"""
    Phys.setup(); connected(); press(26, 1); live(); advance(4000)
    log = the_log()
    check("the probe finds the layer and logs it", "[dim] the card is read from layer 4 of output 1 (the middle screen): 748 x 856 at 10,56" in log and "[dim] layer 4: DSA0R 7ad00000 DSA1R 7aa00000 DSA2R 7a700000" in log and "the card is read as 32-bit dots, rows of 3072 bytes" in log, re.findall(r".*\[dim\] (?:the card|layer 4).*", log))
    check("it logs whether the iPhone guides", "[dim] the iPhone guides a route: 1 (1 yes, 0 no, -1 not known here)" in log, re.findall(r".*iPhone guides.*", log))
    check("it also logs where the decoder's own picture lies", "the decoder's picture" in log and "at 90000000: in RAM, outside the display's picture window" in log and "(after 864 rows of 2048 bytes, a guess for the stream's 864)" in log, re.findall(r".*\[dim\] the decoder.*", log))
    maps = {m for m in Phys.maps if 0x7A000000 <= m[0] < 0x7B000000 or 0x90000000 <= m[0] < 0xA0000000}
    check("only RAM that the pictures are in is mapped, and nothing is written there", maps <= {(b, 0x300000) for b in Phys.VIDEO} | {(b & ~0xFFF, 2048 * 896 * 3 // 2) for b in Plane.BUFFERS} and not Phys.wrote, ([(hex(a), n) for a, n in maps], Phys.wrote[:3]))
    check("nothing is drawn: the layer's addresses are the car's", u32(Phys.DU + 0x120) == 0x7B200000 and u32(Phys.DU + 0x124) == 0x7B400000 and "the bars are over" not in log, (hex(u32(Phys.DU + 0x120)),))


# ---- view/second30.c: CarPlay+ 1.3.0's second screen. A fake DipoClient.dll (Car.SECOND_LIB), with the same words at the same RVAs
# that re/dim30/tools/ss_dis.py read from dump/originals/DipoClient.dll (second30.c's own CODE[] table) - this only reaches second30.c's
# install()/known()/patch_one(): nothing of second30_in.c (the code copied into DiPO.exe) ever runs here, since this stand-in, like the
# rest of this file, never executes DiPO.exe's own instructions - it only ever answers ReadProcessMemory/WriteProcessMemory. Whether the
# phone really gets offered, and answers, stream 111 can only be learned on a car. ----
def marker(name): return real(HOME + "data\\" + name)      # the crash mark and its strike count (task-1.3.1.md): real files, as second30.c's own file_mark()/strikes_read() make them


class Alias:
    """the physical-alias patch path's own backing (task-1.3.1.md, run8's error 87): one real block of Unicorn memory standing in for
    DipoClient.dll's shared code page, seen three ways at once as the real unit would - DiPO.exe's own copy (ReadProcessMemory /
    WriteProcessMemory, once opened), this process's own local mapping (LoadLibraryExW), and the "physical" address
    KernelLibIoControl hands back (identity: nothing here depends on physical and virtual actually differing)"""
    AT, SIZE = 0x29000000, 0x44000
    opened = False

    def open_():
        if not Alias.opened:
            uc.mem_map(Alias.AT, Alias.SIZE)
            Phys.pages.update(range(Alias.AT >> 12, (Alias.AT + Alias.SIZE) >> 12))      # so Phys.ensure() (KernelLibIoControl's map) does not try to map it again
            uc.mem_write(Alias.AT, bytes(Car.mem[Car.SECOND_LIB:Car.SECOND_LIB + Alias.SIZE]))
            Alias.opened = True
        return Alias.AT

    def lock(page):
        return page // 4096 if Alias.opened and Alias.AT <= page < Alias.AT + Alias.SIZE else 0

    def covers(a): return STORY == "secondalias" and Alias.opened and Car.SECOND_LIB <= a < Car.SECOND_LIB + Alias.SIZE


DIPOCLIENT_WORDS = (
    (0x1BB0, (0xE1A01005, 0xE1A00004, 0xEB00416F)),          # H1 site (and the two instructions before it)
    (0x522C, (0xE1A04005,)),                                 # H2 site
    (0xBC70, (0x1A000035,)),                                 # H4 site
    (0x1217C, (0xEA00036C, 0xEA00036E)), (0x1210C, (0xE52DE004, 0xE24DD004, 0xE1A01002, 0xE3A03000)),
    (0x123D4, (0xE92D4010, 0xE24DD008, 0xE3A04000, 0xE28DE004)), (0x12420, (0xE52DE004, 0xE24DD004, 0xE3A03000, 0xE28D2000)),
    (0x12444, (0xEA000907, 0xEA000956, 0xEA000999, 0xEA00050F)), (0x120B4, (0xEA0002A8, 0xEA0002CC)),
    (0x125A4, (0xE92D4070, 0xE24DD004, 0xE1A05002, 0xE1A06001)), (0x1A380, (0xE92D40F0, 0xE24DD004, 0xE1A04003, 0xE1B0E002)),
    (0x1A59C, (0xE92D4070, 0xE1A05001, 0xE1A06000, 0xE1A00002)), (0xC528, (0xE92D43F0, 0xE24DD010, 0xE1A08001, 0xE59F32D4)),
    (0x1A564, (0xE92D4010, 0xE1A04002, 0xEBFFDFAB, 0xE1B00000)), (0x29FC0, (0xE92D4FF0, 0xE24DD040, 0xE1A09001, 0xE58D9010)),
    (0xE278, (0xE92D41F0, 0xE24DD018, 0xE1A05003, 0xE1A04002)), (0x1E5A4, (0xE92D4030, 0xE1A05002, 0xE1A02001, 0xE1A04000)),
    (0x1E138, (0xE92D4FF0, 0xE24DD010, 0xE1A0A003, 0xE1B06002)), (0x1E34C, (0xE92D4010, 0xE1A04000, 0xE5943004, 0xE1B03003)),
    (0x7214, (0xE92D4070, 0xE1A05001, 0xE1A06000, 0xEB002BAF)),
)


def dipoclient_setup(bad=False):
    for base, words in DIPOCLIENT_WORDS:
        ws = list(words)
        if bad and base == 0x1E5A4: ws[0] ^= 1      # one wrong word, in a function the cave only calls (not one of the three patch sites themselves)
        Car.put(Car.SECOND_LIB + base, *ws)
    Car.put(0xB810C, Car.SECOND_LIB + Car.SECOND_UI_AT)


def second_words():
    def rd(a): return u32(Alias.AT + (a - Car.SECOND_LIB)) if Alias.covers(a) else Car.get(a)      # the alias path's own writes never pass through WriteProcessMemory to reach Car.mem
    return (rd(Car.SECOND_LIB + 0x1BB8), rd(Car.SECOND_LIB + 0x522C), rd(Car.SECOND_LIB + 0xBC70))


def branch_target(site, word):
    """the ARM branch/bl/bne word's own target, the same math second30.c's branch_word() does in reverse"""
    delta = word & 0xFFFFFF
    if delta & 0x800000: delta -= 0x1000000
    return (site + 8 + delta * 4) & 0xFFFFFFFF


def second():
    """a DipoClient.dll whose words all match: the three sites (0x1BB8, 0x522C, 0xBC70) are redirected into thunks in its own free .text
    tail (RVA 0x43670), and a block of memory for the reader appears in DiPO.exe; unplugging the iPhone puts the three words back"""
    connected(); dipoclient_setup(); press(29, 1); press(26, 2); live(); advance(3000)
    log = the_log()
    check("the checksum passes: it is installed", "[second] in place" in log and "is another one" not in log, re.findall(r".*\[second\].*", log))
    h1, h2, h4 = second_words()
    check("the three sites no longer hold their original words", (h1, h2, h4) != (0xEB00416F, 0xE1A04005, 0x1A000035), (hex(h1), hex(h2), hex(h4)))
    check("each is still the same kind of instruction (bl, b, bne)", h1 >> 24 == 0xEB and h2 >> 24 == 0xEA and h4 >> 24 == 0x1A, (hex(h1), hex(h2), hex(h4)))
    tail = Car.SECOND_LIB + 0x43670
    targets = (branch_target(Car.SECOND_LIB + 0x1BB8, h1), branch_target(Car.SECOND_LIB + 0x522C, h2), branch_target(Car.SECOND_LIB + 0xBC70, h4))
    check("H1 goes to the first thunk in the free tail, H2 to the second, H4 to the third", targets == (tail, tail + 16, tail + 32), ([hex(t) for t in targets], hex(tail)))
    check("the crash mark went on once the first word actually changed, not at connection (task-1.3.1.md: it used to be set for nothing)", os.path.exists(marker("second-try")), marker("second-try"))
    Car.unplug(); advance(3000)
    check("unplugging puts the three words back", second_words() == (0xEB00416F, 0xE1A04005, 0x1A000035), second_words())
    check("and the crash mark goes with them: all three are written back", not os.path.exists(marker("second-try")), marker("second-try"))


def secondbad():
    """a DipoClient.dll where one called function's words do not match (0x1E5A4, AES_BEGIN): nothing is patched, and the log says why"""
    connected(); dipoclient_setup(bad=True); press(29, 1); press(26, 2); live(); advance(3000)
    log = the_log()
    check("the checksum fails: it is not installed", "[second] in place" not in log and "is another one" in log, re.findall(r".*\[second\].*", log))
    check("the three sites keep their original words: the driver display's own 1.2.2 behaviour is not touched by this", second_words() == (0xEB00416F, 0xE1A04005, 0x1A000035), second_words())
    check("and the crash mark is never set: nothing was ever going to be written", not os.path.exists(marker("second-try")), marker("second-try"))


def secondalias():
    """VirtualProtectEx is refused with error 87 (run8, the car's own log: a shared, read-only code page on this unit's WinCE) - the
    physical-alias path takes over: LoadLibraryExW's own local mapping of DipoClient.dll (here, truly the same memory this stand-in
    serves DiPO.exe's ReadProcessMemory/WriteProcessMemory from, once opened) gives LockPages a page to read the PFN of, and the write
    through display.c's own PhysicalMemory.dll mapping really does show up when DiPO.exe's own handle reads it back - the one proof
    second30.c insists on before it ever trusts the alias"""
    connected(); dipoclient_setup(); press(29, 1); press(26, 2); live(); advance(3000)
    log = the_log()
    check("VirtualProtectEx is refused, as the car's run showed", re.search(r"\[second\] [0-9a-f]+ cannot be made writable, error 87", log), re.findall(r".*cannot be made writable.*", log))
    check("it is written through the alias instead, and said once", log.count("writing through the physical alias") == 1 and "[second] in place" in log, re.findall(r".*\[second\].*", log))
    h1, h2, h4 = second_words()
    check("the three sites no longer hold their original words", (h1, h2, h4) != (0xEB00416F, 0xE1A04005, 0x1A000035), (hex(h1), hex(h2), hex(h4)))
    check("the crash mark is on while the alias-written patches are in", os.path.exists(marker("second-try")), marker("second-try"))
    Car.unplug(); advance(3000)
    check("unplugging puts the three words back through the same alias path", second_words() == (0xEB00416F, 0xE1A04005, 0x1A000035), second_words())
    check("and the crash mark goes with them", not os.path.exists(marker("second-try")), marker("second-try"))


def secondaliasbad():
    """VirtualProtectEx is refused the same way, and the alias path has no DipoClient.dll to map locally either (LoadLibraryExW fails):
    the whole unit is given up for this DiPO.exe after one attempt, not the 2 s retry spam run8 showed. (That one attempt's own
    best-effort revert of the thunk tail, once the whole patch gives up, logs the same refusal a second time at the very same instant -
    that is not the spam this task is about; the spam is a NEW attempt every 2 s, which is what the second advance() below rules out.)"""
    connected(); dipoclient_setup(); press(29, 1); press(26, 2); live(); advance(3000)
    first = re.findall(r".*cannot be made writable.*", the_log())
    check("VirtualProtectEx is refused, and the alias path is tried and gives up too", first and "[second] DipoClient.dll cannot be mapped into this process either, error 87" in the_log(), the_log())
    advance(6000)
    check("no new attempt after the first one gives up: the 2 s retry loop is gone", re.findall(r".*cannot be made writable.*", the_log()) == first, (first, re.findall(r".*cannot be made writable.*", the_log())))
    check("nothing is installed, and the three sites are untouched", "[second] in place" not in the_log() and second_words() == (0xEB00416F, 0xE1A04005, 0x1A000035), second_words())
    check("the crash mark was never set: no word of DipoClient.dll ever changed", not os.path.exists(marker("second-try")), marker("second-try"))


def secondoff():
    """task-1.3.2.md, point 1: the iPhone's own picture is off by default. With the driver display on but this sub-option never
    touched, install() is never tried, no byte of the fake DipoClient region moves, and the crash mark is never set - exactly 1.2.2's
    own copied-card behaviour, as if second30.c were not there at all"""
    connected(); dipoclient_setup(); press(26, 2); live(); advance(3000)
    log = the_log()
    check("nothing is installed: the setting is off by default, so install() is never tried", "[second] in place" not in log and "about to patch" not in log, re.findall(r".*\[second\].*", log))
    check("the three sites keep their original words: the fake DipoClient region is never written", second_words() == (0xEB00416F, 0xE1A04005, 0x1A000035), second_words())
    check("and the crash mark is never set: nothing was ever going to be written", not os.path.exists(marker("second-try")), marker("second-try"))


def secondstrikes():
    """task-1.3.2.md, point 3: the owner already had the driver display and the iPhone's own picture on (a settings file from an
    earlier run), second-try is still marked, and one strike is already on record - this run's own crash_check_once() makes it strike
    2 of 2 before install() is ever tried: no new patch word goes in, and the setting is forced off on disk, not merely ignored for
    this one run (so a plain restart, with no further action, now shows it off too)"""
    def seed():
        put(HOME + "data\\second-try", b"")
        put(HOME + "data\\second-strikes", b"1")
        put(HOME + "data\\settings", b"0011002101")      # driver display On (2), the iPhone's own picture on (last digit 1) - as the owner left it
    start(before=seed); place(4); advance(900)
    check("the size is set", now_is("car", "size") == (1, 2) and picture_size() == Car.OURS, (props, picture_size()))
    Car.connect(); advance(1200)
    dipoclient_setup(); live(); advance(3000)
    log = the_log()
    check("strike 2 is logged, with the plain warning the owner reads", "strike 2 of 2" in log and "the last two starts stopped CarPlay while patching; the second screen is off until you turn it on again" in log, re.findall(r".*\[second\].*", log))
    check("install() was never tried: nothing in place, and the three sites are untouched", "[second] in place" not in log and second_words() == (0xEB00416F, 0xE1A04005, 0x1A000035), second_words())
    kept = open(marker("settings")).read()
    check("the strike count is 2, the crash mark itself is cleared (this run did not crash), and the setting is kept off on disk, not just in memory", open(marker("second-strikes")).read() == "2" and not os.path.exists(marker("second-try")) and kept[-1] == "0", (open(marker("second-strikes")).read(), marker("second-try"), kept))


# ---- CarPlay+ 1.3.0, stage 3: the iPhone's own picture, decoded by video.c (the processor's decoder, idle while the car's own shows the main picture) and drawn whole into
# the driver display's layer. The stand-in does not run the reader that is copied into DiPO.exe, so these stories play it: they write what it writes (the records {length,
# kind} and the data, behind `put`; second30.h's struct) into the block that second30.c put into DiPO.exe, a picture every 33 ms. What is real is everything else: the
# ring's reading, avcC into start codes, video.c's decoding (FFmpeg, in this emulator), and display.c drawing into the chip's layer. ----
OWN_AT = {"ring": 112, "on": 116, "asked": 128, "came": 136, "ended": 140, "put": 896}      # second30.h's struct: offsets in the block (checked by a compiler for the unit in this session; magic and `on` are checked below)


def own_send(kind, payload):
    """one record into the ring, as second30_in.c's reader writes it"""
    at, size = Car.SECOND_AT, 384 << 10
    ring, put = Car.get(at + OWN_AT["ring"]), Car.get(at + OWN_AT["put"])
    rec = struct.pack("<II", len(payload), kind) + payload + b"\0" * (-len(payload) % 4)
    k = put & (size - 1); first = min(len(rec), size - k)
    Car.mem[ring + k:ring + k + first] = rec[:first]; Car.mem[ring:ring + len(rec) - first] = rec[first:]
    Car.put(at + OWN_AT["put"], put + len(rec))


def own_open():
    Car.put(Car.SECOND_AT + OWN_AT["asked"], 1); Car.put(Car.SECOND_AT + OWN_AT["came"], 1)


def own_clip(path):
    """the pictures of a clip, one list of units for each, and the settings as the iPhone sends them (avcC)"""
    units = [u for u in re.split(rb"\x00?\x00\x00\x01", open(os.path.join(ROOT, "tests", "data", path), "rb").read()) if u]
    groups = [[]]
    for u in units:
        groups[-1].append(u)
        if u[0] & 31 in (1, 5): groups.append([])
    groups.pop()
    sps = next(u for u in units if u[0] & 31 == 7); pps = next(u for u in units if u[0] & 31 == 8)
    avcc = bytes([1, sps[1], sps[2], sps[3], 0xFF, 0xE1]) + struct.pack(">H", len(sps)) + sps + b"\1" + struct.pack(">H", len(pps)) + pps
    return avcc, [b"".join(struct.pack(">I", len(u)) + u for u in g if u[0] & 31 not in (7, 8)) for g in groups]      # each unit with its length in front


def own_play(clip, again=False):
    """the settings, then a picture every 33 ms; again: round and round, until the story ends"""
    avcc, pictures = clip
    own_send(1, avcc)
    n = [0]

    def one():
        if n[0] >= len(pictures) and not again: return
        own_send(0, pictures[n[0] % len(pictures)]); n[0] += 1
        soon_done.append((now + 33, one))
    soon_done.append((now + 33, one))


def rgb(v): return (v >> 16 & 255, v >> 8 & 255, v & 255)
def near(v, want, by=70): return all(abs(a - b) <= by for a, b in zip(rgb(v), want))
LEFT, TOP, SEEN_W, SEEN_H = 96, 16, 448, 352                  # card_visible(640, 480): the part of the driver display's layer that is seen


def own_ready(extra=lambda: None):
    """the unit with CarPlay on the car's decoder, the driver display drawing, and the second screen in place; the log says so"""
    Phys.setup(); connected(); dipoclient_setup(); press(29, 1); press(26, 2); live(); advance(1000); extra()
    check("the second screen is in place, its magic is in the block, and the three hooks are switched on (`on` was never written before)", until(lambda: "[second] in place" in the_log(), 3000) and Car.get(Car.SECOND_AT) == 0x53324330 and Car.get(Car.SECOND_AT + OWN_AT["on"]) == 1, (re.findall(r".*\[second\].*", the_log()), hex(Car.get(Car.SECOND_AT))))
    check("the main picture is on the car's decoder: the processor's decoder is idle", len(Plane.opened) == 1 and "[video]" not in the_log(), (Plane.opened, re.findall(r".*\[video\].*", the_log())))


def ownpicture():
    """the main picture is on the car's decoder; the iPhone's own picture (748 x 856, then 448 x 352) is decoded by the processor's decoder and drawn into the driver display's
    layer: scaled to fit the first time, dot for dot the second; the bars come first, and what was drawn before it is not what is there"""
    own_ready()
    layer = lambda: u32(Phys.DU + 0x120)
    own_open(); own_play(own_clip("phone.h264")); advance(1200)
    log = the_log()
    check("the log says that it decodes the iPhone's own picture, with its size", re.search(r"\[second\] decoding the iPhone's own picture: 748x856, profile 100", log), re.findall(r".*\[second\].*", log))
    check("the processor's decoder runs for it, and the car's decoder still has the main picture", "[video] the stream's settings" in log and len(Plane.opened) == 1 and Plane.state == Plane.PICTURE, (len(Plane.opened), Plane.state))
    check("the bars stay before anything else, as the first six seconds of the driver display: the white frame, and the yellow bar", Phys.dot(layer(), 100, 240) == 0xFFFFFF00 and Phys.dot(layer(), 3, 3) == 0xFFFFFFFF, (hex(Phys.dot(layer(), 100, 240)),))
    check("the display says that it draws the iPhone's own picture", "[dim] the iPhone's own picture is drawn: 748x856, whole, into the part of the layer that is seen" in log, re.findall(r".*\[dim\].*own.*", log))
    advance(7000)
    check("the bars are over", "[dim] the bars are over: the card from now on" in the_log(), re.findall(r".*bars.*", the_log()))
    led = layer()
    row = 345                                                  # 800 of the picture's 856 rows: below everything but the colour bars; scaled 748 x 856 -> 307 x 352, centred in 448 x 352
    xs = [LEFT + 70 + x for x in (26, 77, 128, 179, 230, 282)]      # the middle of each bar
    want = [(255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255)]      # the iPhone's picture: red, green, yellow, blue, magenta, cyan
    got = [rgb(Phys.dot(led, x, row)) for x in xs]
    check("the layer has the picture, scaled to fit the seen part and centred: its colour bars, left to right", all(near(Phys.dot(led, x, row), w) for x, w in zip(xs, want)), got)
    check("what is outside the picture, inside the seen part, is black, and so is what is not seen", Phys.dot(led, LEFT + 10, row) == 0xFF000000 and Phys.dot(led, LEFT + SEEN_W - 10, row) == 0xFF000000 and Phys.dot(led, 5, 5) == 0xFF000000, (hex(Phys.dot(led, LEFT + 10, row)),))
    check("it is not the copied card of the main picture (grey and red halves)", not near(Phys.dot(led, LEFT + 100, TOP + 176), (0xF0, 0xF0, 0xF0), 20), hex(Phys.dot(led, LEFT + 100, TOP + 176)))
    # the iPhone sends a picture of another size: the decoder is started anew, and 448 x 352 goes in dot for dot
    advance(2500)                                              # ten seconds of decoding have gone by: the report is in the log (the next stream restarts the count)
    check("the log says how many pictures were decoded and drawn, every ten seconds", re.search(r"\[second\] in ten seconds: (2[0-4]) pictures decoded, ([1-9]\d*) drawn; 2[0-4] in all", the_log()), re.findall(r".*\[second\] in ten.*", the_log()))
    n = len(re.findall(r"decoding the iPhone's own picture", the_log()))
    own_play(own_clip("own.h264")); advance(1500)
    check("a stream of another size is decoded anew, and logged", len(re.findall(r"decoding the iPhone's own picture", the_log())) == n + 1 and "decoding the iPhone's own picture: 448x352" in the_log(), re.findall(r".*(?:\[second\]|\[dim\]).*", the_log())[-5:])
    led = layer()
    at = lambda x, y: Phys.dot(led, LEFT + x, TOP + y)
    check("448 x 352 goes dot for dot into the seen part: the four colours of its quadrants, red, green, blue, yellow", near(at(100, 100), (255, 0, 0), 40) and near(at(300, 100), (0, 255, 0), 40) and near(at(100, 250), (0, 0, 255), 40) and near(at(300, 250), (255, 255, 0), 40), [rgb(at(*p)) for p in ((100, 100), (300, 100), (100, 250), (300, 250))])
    check("and exactly where they are: the edge between two quadrants is at dot 224 and at row 176, and the white marker is at 32..47", near(at(223, 100), (255, 0, 0), 40) and near(at(224, 100), (0, 255, 0), 40) and near(at(100, 175), (255, 0, 0), 40) and near(at(100, 176), (0, 0, 255), 40) and near(at(40, 40), (255, 255, 255), 40) and near(at(31, 40), (255, 0, 0), 40) and near(at(48, 40), (255, 0, 0), 40), [rgb(at(*p)) for p in ((223, 100), (224, 100), (100, 175), (100, 176), (40, 40), (31, 40), (48, 40))])
    # the stream ends: nothing more is decoded, the copied card is back (the iPhone still guides)
    Car.put(Car.SECOND_AT + OWN_AT["ended"], 1); advance(1500)
    check("the stream ends: the log says why it stopped, and the driver display goes back to the copied card (grey and red halves)", "[second] the iPhone's own picture is not decoded any more: the stream has ended" in the_log() and "[dim] the iPhone's own picture is not there any more" in the_log() and until(lambda: near(Phys.dot(layer(), LEFT + 100, TOP + 176), (0xF0, 0xF0, 0xF0), 12), 2500), (re.findall(r".*(?:\[second\]|\[dim\]).*", the_log())[-3:], hex(Phys.dot(layer(), LEFT + 100, TOP + 176))))
    Car.unplug(); advance(3000)
    check("the iPhone goes: the three patches are put back", second_words() == (0xEB00416F, 0xE1A04005, 0x1A000035), second_words())
    check("the main picture's counter was never touched by the second stream's pictures", len(Plane.opened) == 1 and Decoder.freed <= 1, (Plane.opened, Decoder.freed))


def ownguard():
    """the main picture must never share video.c with the second one: while the second stream is decoded, the car's decoder does not join for the next stream; the processor
    decodes the main picture, which takes video.c over, and the second stream is not decoded any more (the log says so, and the copy path is there); the main picture is whole"""
    own_ready()
    own_open(); own_play(own_clip("phone.h264"), again=True); advance(2500)
    check("it decodes the iPhone's own picture at first", "[second] decoding the iPhone's own picture: 748x856" in the_log() and "[dim] the iPhone's own picture is drawn" in the_log(), re.findall(r".*(?:\[second\]|\[dim\]).*", the_log()))
    place(3); advance(1500)
    check("CarPlay's main picture ends: its video_stop does not end the second stream's use", props["live"] == 0 and "[second] the iPhone's own picture is not decoded any more" not in the_log() and Plane.state == Plane.NONE, (props, re.findall(r".*\[second\].*", the_log())[-3:]))
    Plane.joins = False; place(4)
    check("the car's decoder does not join for the next stream: the processor takes the main picture", until(lambda: "the car's decoder does not join" in the_log() and "[second] the iPhone's own picture is not decoded any more: the main picture took the decoder" in the_log(), 12000), re.findall(r".*(?:\[second\]|\[car\]).*", the_log())[-6:])
    check("the second stream is given up for the rest of the connection, and the log says why", "[second] the iPhone's own picture is not decoded for the rest of this connection: the main picture is decoded by the processor now: the copied card is used" in the_log(), re.findall(r".*\[second\].*", the_log())[-4:])
    check("the display has the copy path again: its layer is led to ours, the card is drawn (the bars first), and the iPhone's own picture is not drawn again", until(lambda: 0x7C000000 <= u32(Phys.DU + 0x120) < 0x7C300000, 4000) and len(re.findall(r"the iPhone's own picture is drawn", the_log())) == 1, (hex(u32(Phys.DU + 0x120)), re.findall(r".*\[dim\].*", the_log())[-3:]))
    check("and the main picture is whole: every one of the first 20 pictures is decoded to the last bit, none of them the second stream's", until(lambda: len(shown) > 20, 12000) and shown[:20] == WANT[:20] and props["live"] == 2, (len(shown), props))
    n = len(re.findall(r"decoding the iPhone's own picture", the_log())); advance(3000)
    check("the second stream is not started again by the pictures that keep coming", len(re.findall(r"decoding the iPhone's own picture", the_log())) == n == 1 and shown[:20] == WANT[:20], n)


def ownprocessor():
    """the main picture is decoded by the processor from the start (the setting says so): video.c is the main picture's, the second stream is not decoded, and the log says why"""
    Phys.setup(); connected(); dipoclient_setup(); press(29, 1); press(26, 2); live(); advance(1500)
    check("it is in place, and the main picture is the processor's", "[second] in place" in the_log() and not Plane.opened and until(lambda: len(shown) > 20, 8000), (len(shown), Plane.opened))
    own_open(); own_play(own_clip("phone.h264")); advance(2000)
    log = the_log()
    check("the second stream is not decoded, and the log says why", "decoding the iPhone's own picture" not in log and "[second] the iPhone's own picture is not decoded for the rest of this connection: the main picture is decoded by the processor (the car's decoder is not in use): the copied card is used" in log, re.findall(r".*\[second\].*", log))
    check("the main picture is whole: decoded to the last bit, and drawn by OpenGL", shown[:20] == WANT[:20] and GPU.draws > 20, (len(shown), GPU.draws))
    check("the driver display never takes the second stream's picture", "the iPhone's own picture is drawn" not in log, re.findall(r".*\[dim\].*", log))


print("----", STORY)
globals()[STORY]()
broken = [hex(a) for a, n in sizes.items() if bytes(uc.mem_read(a + n, 16)) != b"\xA5" * 16]
check("no write behind a block of memory", not broken, broken)
errors = [x for x in the_log().splitlines() if ("ERROR" in x or " there is no " in x) and "[layer] the unit's memory cannot be had" not in x]      # the stand-in has no PhysicalMemory.dll: the driver display (chosen) ends there
if VERBOSE: print(the_log())
check("no errors in the log but those expected", STORY in ("hurt", "lag", "late", "slow", "race", "race2", "nolist", "broken", "silent", "busy", "nothing", "gone", "stale", "other", "closed", "refused", "notjoined", "nokey", "planebroken", "coveredlong", "covered", "secondbad", "secondalias", "secondaliasbad", "secondstrikes", "ownguard") or not errors, errors)
sys.exit(1 if fails else 0)
