# Verified API/ABI notes

Research findings this project's own code depends on, kept here so later work does not re-derive them. See `doc-research.md`'s rule: check this
file before searching externally.

## CarPlay+ 1.3.0: the second screen (view/second30.h, second30.c, second30_in.c)

Verified **2026-12-28..29** against `dump/originals/DipoClient.dll` (this repo does not carry that file; it is the IHU 3.0's own DLL, dumped
separately into `openihu-xc90/dump/originals/DipoClient.dll`) using `openihu-xc90/re/dim30/tools/ss_dis.py` (`dis`, `str`). Every word quoted
below was read directly from the binary in this session, not copied from the prior study (`openihu-xc90/re/dim30/second-screen-30.md`) without
re-checking; where the two agree it is noted.

### Why three instructions, not one function pointer

`openihu-xc90/re/dim30/dipoclient-map.md`'s "Architecture verdict" (independent prior session) found no `SERVER_COPY`/`SERVER_SESSION`/`S_SETUP`
equivalent on the 3.0: the `/info` display list and the SETUP answer are built by fixed calls, not through a swappable pointer the way
Zephyre195's `inside.c`/`map.c` hook the 3.2. So the only lever is redirecting one existing `bl`/`b`/`bne` instruction per site to a cave,
instead of overwriting a stored function pointer.

### Hook sites (DipoClient.dll RVAs; VA = `lib + RVA`, `lib` = the DLL's base as loaded in DiPO.exe)

| Site | RVA | Original word | Meaning | Verified via |
|---|---|---|---|---|
| H1 | `0x1BB8` | `0xEB00416F` (`bl 0x1217C`) | `CFArrayAppendValue(array=r0, dict1=r1)` in the `/info` `displays` builder (`0x1B40`'s "displays" branch) | `ss_dis.py dis 1bb0 8` |
| H2 | `0x522C` | `0xE1A04005` (`mov r4,r5`) | the common exit of the `/info` dict builder (`0x4908`); r5 = the whole response dict | `ss_dis.py dis 522c 8` |
| H4 | `0xBC70` | `0x1A000035` (`bne 0xBD4C`) | the SETUP stream-type dispatch (`0xB94C`'s loop): taken for every type that is not 100/101/110 | `ss_dis.py dis bc50 20` |

H3 (`enabledFeatures` in the first SETUP answer, RVA `0xBE20`, `str r11,[r5]` = `0xE585B000`, derived by hand and cross-checked against the
binary - matches) is **not patched** in 1.3.0: the exact stack layout feeding that site (`[sp+0x2C]`, per the prior study) was not
independently re-verified this session. See `second30.c`'s header comment for the ceiling and upgrade path.

### Registers live at each site (read directly from the disassembly, not inferred)

- H1 (`0x1BB8`): r0 = array, r1 = dict1 (set by the two preceding instructions, `mov r1,r5`/`mov r0,r4`).
- H2 (`0x522C`): r5 = response dict (consumed by `mov r4,r5` and, after resuming at `0x5230`, by `mov r0,r4`); r10, sp must be untouched.
- H4 (`0xBC70`): r4 = stream type, r5 = stream dict, r8 = session, r9 = loop count, r10 = loop index, r11 = answer dict (verified: `0xBE20`
  stores `r11` to `*r5` earlier in the same function, and r11 is still live here); r7 = a log-related value, not used by this cave.

### Functions the cave calls (first words, independently re-read this session; `docs` column cites where the shape/role was first proposed)

| Role | RVA | First words (hex) | Shape | Source |
|---|---|---|---|---|
| ARRAY_APPEND | `0x1217C` | `EA00036C EA00036E` (thunk: `b 0x12f34`) | `(array, value)` | second-screen-30.md §1 |
| ARRAY_NEW | `0x1210C` | `E52DE004 E24DD004 E1A01002 E3A03000` | `(0, 0, callbacks=0x47178)` | second-screen-30.md §1 |
| DICT_NEW | `0x123D4` | `E92D4010 E24DD008 E3A04000 E28DE004` | `(0, 0, keyCB=0x471A0, valCB=0x471B8)` | second-screen-30.md §1 |
| DICT_GET | `0x12420` | `E52DE004 E24DD004 E3A03000 E28D2000` | `(dict, key)` + internal error slot | this session (0x522C region) |
| DICT_SET | `0x12444` | `EA000907 EA000956 EA000999 EA00050F` (thunk: `b 0x14868`) | `(dict, key, value)` | second-screen-30.md §1 |
| RELEASE | `0x120B4` | `EA0002A8 EA0002CC` (thunk: `b 0x12b5c`) | `(obj)` | second-screen-30.md §1/dipoclient-map.md |
| TEXT_NEW | `0x125A4` | `E92D4070 E24DD004 E1A05002 E1A06001` | `(0, cstr, 0x08000100 /* UTF8 */)` | this session (disassembled the `0x1A380` call site) |
| SET_CSTRING | `0x1A380` | `E92D40F0 E24DD004 E1A04003 E1B0E002` | `(dict, key, cstr, len_or_-1)` | second-screen-30.md §1 |
| SET_NUMBER | `0x1A59C` | `E92D4070 E1A05001 E1A06000 E1A00002` | `(dict, key, lo, hi)` | second-screen-30.md §1 |
| DISPLAY_BUILD | `0xC528` | `E92D43F0 E24DD010 E1A08001 E59F32D4` | `(r0 ignored, &err)` -> dict | second-screen-30.md §1 |
| DICT_NUMBER64 | `0x1A564` | `E92D4010 E1A04002 EBFFDFAB E1B00000` | `(dict, key, &err)` -> `u64` in r0:r1 | second-screen-30.md §2, dipoclient-map.md K_ID |
| LISTEN | `0x29FC0` | `E92D4FF0 E24DD040 E1A09001 E58D9010` | `(family, 1, 6, 0, &port, bufsize, &sock)` | second-screen-30.md §2, dipoclient-map.md LISTEN (verified by exact arg match) |
| KEY_OLD | `0xE278` | `E92D41F0 E24DD018 E1A05003 E1A04002` | `(session+0xD4, 16, id_lo, id_hi, &key[16], &iv[16])`; its own caller never checks a return value | second-screen-30.md §2, dipoclient-map.md KEY_OLD |
| AES_BEGIN | `0x1E5A4` | `E92D4030 E1A05002 E1A02001 E1A04000` | `(ctx[0x30], key[16], iv[16])` -> 0 ok | second-screen-30.md §2 |
| AES_RUN | `0x1E138` | `E92D4FF0 E24DD010 E1A0A003 E1B06002` | `(ctx, in, len, out)` XORs in place; its own caller (the 110 path, `0xCBBC`) never checks a return value | second-screen-30.md §2 |
| AES_END | `0x1E34C` | `E92D4010 E1A04000 E5943004 E1B03003` | `(ctx)` | second-screen-30.md §2 |
| ADD_STREAM | `0x7214` | `E92D4070 E1A05001 E1A06000 EB002BAF` | `(answer, streamDict)`; get-or-creates the `"streams"` array and appends | this session (full disassembly of `0x7214`; dipoclient-map.md marked it "not found") |

Key dictionary RVAs (CFString-ish "struct" layout, `dipoclient-map.md`'s convention: `struct = text_RVA - 8`), all independently re-confirmed
with `ss_dis.py str`: `type` = `0x440D0`, `uuid` = `0x44200`, `features` = `0x44984`, `dataPort` = `0x45C18`, `streamConnectionID` =
`0x461A8`, `widthPixels` = `0x46530`, `heightPixels` = `0x46518`, `widthPhysical` = `0x4655C`, `heightPhysical` = `0x46544`, `maxFPS` =
`0x46574`. `extendedFeatures`, `altScreen`, `viewAreas` do not exist in this DLL (confirmed absent, matches `dipoclient-map.md`) - built at
run time via `TEXT_NEW` from plain C strings, the same way Zephyre's `inside.c` does for the keys the 3.2's library also lacks.

### Checksum gate (`second30.c`'s `CODE[]`/`S30_CODE_SUM`)

`S30_CODE_SUM = 0x7C211092`, FNV-1a over 69 words (the three site words plus the first words of every function above, in table order),
`sum = 0x811C9DC5; sum = (sum ^ word) * 0x01000193` for each word - the same algorithm `carplay.c`'s `known()` and Zephyre's `map.c`'s
`known()` already use. Recomputed independently in this session directly from the binary; re-derive before trusting it against a different
DipoClient.dll build.

### The free `.text` tail used for the thunks

`dump/originals/DipoClient.dll`'s `.text` section (RVA `0x1000`, raw size `0x42800`) ends in 400 zero bytes at RVA `0x43670..0x43800`,
confirmed in this session by reading the file directly (`second-screen-30.md` found the same range independently). 48 bytes are used (three
16-byte thunks, Zephyre's own `inside_begin`/thunk shape: `ldr r12,[pc,#0]; ldr pc,[pc,#0]; .word ctx; .word target`, ARM mode - this is
what lets an ARM call site reach this file's Thumb-2-compiled cave code regardless of where `VirtualAllocEx` happens to put it, since the
thunk's `target` word is an absolute 32-bit load, not a PC-relative branch, and only the *thunk itself* needs to be within the branch's
+-32 MB range of the patch site - which it is, being in the same module).

### ARM<->Thumb and the branch encoding

This project's own code is Thumb-2 (`ihu/toolchain.py`: `-target thumb-windows-msvc -mthumb`); DipoClient.dll's code is ARM (confirmed by
`ss_dis.py`'s own disassembly convention and every instruction read this session). The patch words are computed as plain PC-relative ARM
branches (`branch_word()` in `second30.c`): `0xEB000000 | imm24` (bl, H1), `0xEA000000 | imm24` (b, H2), `0x1A000000 | imm24` (bne, H4),
`imm24 = (target - (site + 8)) >> 2`. No `.reloc` entry is needed because the encoding is PC-relative, unlike an absolute literal-pool
write. Interworking (ARM -> Thumb) happens at the thunk's `ldr pc,[pc,#0]`, which on ARMv7-A writes PC and switches state based on the
loaded value's bit 0 (set, since the cave's own compiled function addresses already carry it); the return trip (Thumb `pop {r0-r11,pc}`)
switches back to ARM the same way, using the `lr` the original `bl` set.

### What is still a SHORTCUT

- H3 not patched (see above). Ceiling: the phone may not see `enabledFeatures` before offering stream 111. Upgrade path: disassemble RVA
  `0xBE1C..0xBE24` to confirm the stack slot, then add a fourth hook following the same pattern.
- The iPhone's own picture is decoded by `video.c`'s one decoder (no second FFmpeg instance: `ihu/h264/h264.c` keeps its worker threads and allocator in
  file-scope globals), so only while the main picture is on the car's own decoder (`carplay_plane`) and `video.c` is idle. If the main picture
  needs `video.c`, the second stream is dropped for the rest of the connection and the 1.2.2 copy path is used. Ceiling: a processor-decoded main
  picture (setting, or the car's decoder not joining) never has a second screen. No key picture is asked for (the iPhone sends one at the start of its stream
  only), so a stream that starts before the main picture is on the car's decoder waits in the 384 KB ring and is given up if that takes too long.
  Upgrade path: keep the last key picture while waiting, or find the 3.0's SEND_COMMAND address and ask for one.
- The driver display's physical size in millimetres for the IHU 3.0 (`second30.c`'s `wanted_size()`) is a proportional guess from the
  centre screen's own measured 134 x 86 mm, not a measurement of the driver display's own glass. Upgrade path: measure it on a car.

### Stage 3: how the iPhone's own picture is decoded and drawn (view/video.c, second30.c, display.c)

Nothing here calls an outside API that was not already used: `video_start`/`video_push` and `video_dims`/`video_crop` are this project's own (view/unit.h).
- Ring record `{u32 length, u32 kind, data padded to 4}`; kind 1 is the settings, an `avcC` record (`01 profile compat level FF E1 <u16 len> SPS 01 <u16 len> PPS`), kind 0 a
  picture as the iPhone sends it: units each with a 4-byte big-endian length (`set_start_codes`, carplay.c, turns them into start codes, as for the main picture).
  `second_avcc_units` (second_ring.c, tested on a PC) turns the settings into SPS + PPS with start codes; the SPS gives the size (`h264_read_sps`).
- `video.c` has one user at a time. `video_second_start/push/stop/owns/free/dims/crop` are the second stream's; `video_start` (the main picture) takes the decoder over
  from it (`claim()`), after which `video_second_push` returns 0, and `video_stop` (main) does nothing while the second stream has it. The second stream's pictures are
  counted in `video_second_pictures`, never in `video_pictures` (carplay.c's watch over the main stream reads that), and `video_take` (the window) returns nothing for it.
- The 3.0's `DipoClient.dll` hooks were found never to switch on (`second30.on` was never written); `install()` now writes 1 and `second_beat()` writes the setting.
- Tests: `tests/test_unit.py ownpicture ownguard ownprocessor` (`@3.0`), with `tests/data/own.h264` (448 x 352, four colour quadrants and a white marker, made with
  `x264 --input-res 448x352 --fps 30 --profile high --keyint 30 --bframes 0 --ref 1 --qp 12 --no-scenecut --frames 6`) and `tests/data/phone.h264` (748 x 856).

### CarPlay+ 1.3.1: the physical-alias patch path (view/second30.c, task-1.3.1.md)

Run8 on the car (`openihu-xc90/docs/car-results/carplay-plus-run8-second/log.txt`): `VirtualProtectEx` on `DipoClient.dll`'s own pages fails
with `error 87` (`ERROR_INVALID_PARAMETER`), twice every 2 s - this unit's WinCE keeps shared code pages read-only across process
boundaries, so making DiPO.exe's own mapping writable is refused outright. `second30.c`'s `poke_code()` now falls back to writing through
the *physical* page the code already sits on instead, reusing `display.c`'s own `PhysicalMemory.dll`/`KernelLibIoControl` mapping
(`display_phys_map`/`display_phys_unmap`, exported for this one purpose).

- `LoadLibraryExW(name, 0, DONT_RESOLVE_DLL_REFERENCES=1)` loads the same `DipoClient.dll` into CarPlay+'s own process without running its
  `DllMain` - standard Win32 (not WinCE-specific), confirmed by long-standing convention; the value `1` for `DONT_RESOLVE_DLL_REFERENCES` is
  not WinCE-specific either.
- `LockPages(addr, size, &pfn, fOptions)` and the idiom `pfn << UserKInfo[KINX_PFN_SHIFT]` to turn a page frame number into a physical
  address are real and in production WinCE driver code: cross-checked against an OSR community driver-porting thread (`LockPages(data,
  length, &pfn, LOCKFLAG_READ | LOCKFLAG_WRITE)`) and an IDA symbol-naming script that places `KINX_PFN_SHIFT` at kernel-info index 2
  (`KINX_PROCARRAY=0, KINX_PAGESIZE=1, KINX_PFN_SHIFT=2, KINX_PFN_MASK=3, ...`). **Not independently re-verified this session**: the exact
  numeric value of `LOCKFLAG_QUERY_ONLY` (used so the call reads the PFN without pinning the page) - no coredll header or doc surfaced it.
  `second30.c` uses `0x0004`, continuing the `WRITE=1, READ=2` pattern one bit further, and unconditionally calls `UnlockPages` afterwards
  so a wrong guess costs nothing worse than a page that was briefly, needlessly locked. **SHORTCUT**, ceiling and upgrade path in
  `second30.c`'s own comment at the `LOCKFLAG_QUERY_ONLY` enum.
- `second30.c` does not read `UserKInfo[KINX_PFN_SHIFT]` itself; it assumes a 4 KB page (`ALIAS_PAGE`), the same assumption `display.c`
  already makes everywhere it calls `map()`/`KernelLibIoControl`.
- Nothing is trusted on the strength of "the same bytes": `alias_poke()` compares its own local read against `ReadProcessMemory(dipo, ...)`
  before writing, and after writing re-reads through `ReadProcessMemory` again - only that second read proves the physical page really is
  DiPO.exe's and not merely two processes that happen to agree.

The crash mark (`data\second-try`) used to be written as soon as an iPhone connected, regardless of whether anything was ever patched - run8
logged a strike for a connection where nothing had been written. It is now written only once the first actual write (`poke_code()` for the
free-tail thunk) succeeds, by either path, and cleared only once `uninstall()` has written all three sites and the thunk back. The 2 s retry
loop that produced run8's repeated `error 87` lines is replaced by a one-try-per-`HANDLE dipo` gate (`second_beat()`'s `tried_for`): `install()`
now returns `-1`, not `0`, for every failure once `known()` has confirmed this really is the studied DLL, and `second_beat()` remembers that
`HANDLE` and does not call `install()` again for it.

Tests: `tests/test_unit.py second secondbad secondalias secondaliasbad` (`@3.0`). `secondalias`/`secondaliasbad` model the shared-page
refusal with a real block of Unicorn memory that doubles as both DiPO.exe's own `ReadProcessMemory`/`WriteProcessMemory` view and this
process's own `LoadLibraryExW` mapping (`Alias` class, `tests/test_unit.py`) - the same physical page claim being tested, not two
independent copies kept in sync by the test itself.

## CarPlay+ 1.3.1: judging the car's doors, windows and tyres directly (view/car.c, qml/Car.qml, view/tile_text.c, task-1.3.1.md)

The owner's own reading of the car's `QVICIFCarSignal` numbers (no document describes them; `openihu-xc90/re/carsignal/carsignal.md` has
the layout, not the meaning): doors and the boot (`car_more.part[0..4]`) - 1 open, 2 closed. Windows and the roof (`part[5..9]`) - 1
closed, anything else open. Tyres (`car_info.tyre[0..3]`) - a pressure value; below 200 is a warning for that tyre, 0 is not known (no
warning); 255 on this owner's car with all four seated normally.

This replaces the "Set as all shut" baseline (`car_normal()`, the `data\car-normal` file, command `8`, the `allShut`/`learnAgain` QML
buttons) entirely - judging the numbers directly needs no baseline, so none of that is reachable from the UI any more and all of it was
removed, not just the button, since nothing else used it (checked: `grep -rn "\.known\|car_normal" qml view`, zero hits left after this
change). `car_says`'s wire format therefore shrank from 38 numbers (`any`, `is_normal`, 14 now, 14 "when shut", 3 units, 4 values, night)
to 23 (`any`, 14 now, 3 units, 4 values, night) - every index in `qml/Car.qml` and `view/tile_text.c` that read the unit/value/night tail
shifted down by 15. `n[0]` (`any`/`there`) is unchanged; `n[1..14]` are the 14 "now" numbers (doors/boot `n[1..5]`, windows/roof `n[6..10]`,
tyres `n[11..14]`); `n[15..17]` are the units (fuel, speed, distance); `n[18..21]` are the values (average fuel, average speed, fuel now,
distance to empty); `n[22]` is night.

Tests: `tests/test_page.py`'s car section (`car_says()` helper builds the 23-number fixture directly, judged values rather than a learned
baseline), `tests/tile_main.c`/`test_tile.py` (`SHUT` now uses 2 for closed doors and 1 for closed windows, matching the real meaning
instead of an arbitrary sentinel), and `tests/test_unit.py`'s stand-in for `QVICIFCarSignal::GetInfo`/`GetInfoExtension` (added: the
library's own "unknown" sentinel, `unit = {4, 2, 2}`, so the collapsed-tile stories keep seeing "no word from the car" as they did before -
previously true only by the coincidence of two independently-zeroed buffers and a learned-baseline gate that is now gone).

## CarPlay+ 1.3.3: the driver-display map stays still, and CarPlay comes back after the camera (view/display.c, graph30.c, carplay.c, task-1.3.3.md)

Read from the car's run 10 (`openihu-xc90/docs/car-results/carplay-plus-run10/`) and from aaayd's AA+ for an IHU 3.0 (`openihu-xc90/sensuscarplay-ihu30/src/plane.h`, which
ran in a car). Not tried in a car yet.

* Run 10, run 5: `the car's own picture changed 61 times in 170510 ms; looked back 88 times, ours 61, another 27` on the copy path, and on every run `layer 7 has a picture:
  not taken`, `layer 6 has a picture: not taken`, `no memory that is not in use`. So the aside of 1.2.0 never had memory on this car: a 3.0's spare layers both hold a picture.
* The memory now comes from the unit's own `GraphicsLib.dll` on a 3.0 too, as AA+ takes it there: `NGFX_CreatePixmapSurface(w, h, &surface)` (a surface description of up to 16
  words, so `display.c` gives it room for 16), the piece's address from `NSurface::GetCurrent3DRenderAddress`, `NGFX_DeletePixmapSurface` to give it back. It is still checked to
  lie in the display's picture window (DTD1: 0x80000058) and to be page-aligned; if it is not, or the library gives none, the old spare layers (7, 6) are tried, then the copy path.
  AA+ points the display with the driver's own register write (0x80000008, registers 0x1b6/0x1b7); here it is DSA0R/DSA1R of the layer directly, which `display.c` already wrote.
* A car that sets the layer's addresses again (`[screen] the car has set the layer up again`) is answered within about 40 ms (`AGAIN_MS`, a guess: SHORTCUT in `draw_loop`) by
  leading the layer back to the picture that is still there, with no copy. The number of times does not end it any more (before: more than 20 times, and it was given back for good).
  `[dim] over: ...` now ends with how often the car did that. On the copy path (no memory at all) a picture painted over is drawn again at once (nine dots are compared), and counted.
* The camera: graph30 waits for `mode` (the display's own) after a cover, and a third mode is taken for the camera's for ever. The car's own CarPlay page is such a mode, and
  carplay.c kept `changed = now` while graph30 said covered, so nothing was asked: a black page. Now, if the menu says CarPlay (3) while nothing of ours is up for 1.5 s
  (`NATIVE_MS`), `graph30_uncover()` lets go of the display; and, from the display's return (or that), `leave_native()` has the car end the page as `give_back()` does
  (`car_takes()`), `graph30_anew()` takes the mode that is then there as the car's own, and `take()` asks the phone. The wait for an out-of-date CarPlay status is 500 ms
  instead of 3 s after a camera.
* The log is flushed (`log_sync`) at every `[car] iPhone N, on the screen S, owner O` change, at "the menu now says", at the display's being taken and given back
  (`[car] the display is ...`), and at every graph30 display change (`sync_wanted`, done by the graph thread and `graph30_tidy`, never under the renderer's lock or on Qt's thread).

Tests: `tests/test_unit.py planeaside covernative coverback` (`@3.0`), and `tests/graph30_test.c` (the display's change is on the disk; `graph30_uncover`).
