/* second30.c - CarPlay+ 1.3.0's half of the second screen that runs here, not in DiPO.exe: patches the IHU 3.0's running DiPO.exe
 * (memory only, never a file - carplay.c's own handle and peek/poke are reused) to advertise a second display and, when the iPhone
 * asks, answer its CarPlay stream 111 (the iPhone's own instrument-cluster picture) with a port; an injected reader thread
 * (second30_in.c, copied whole into DiPO.exe, the same way Zephyre195's map.c copies inside.c for an IHU 3.2 - GPL-2.0, see
 * NOTICE.txt) decrypts what comes in with the library's own AES-CTR and writes it into a ring this file reads.
 *
 * Three single-instruction call sites are redirected instead of one function pointer, because this library's /info and SETUP
 * builders have none to swap (openihu-xc90/re/dim30/dipoclient-map.md, "Architecture verdict"): second-screen-30.md section 4 calls
 * them H1 (a second `displays` entry), H2 (root `extendedFeatures`) and H4 (the SETUP answer for type 111); H3 (`enabledFeatures` in
 * the first SETUP answer) is a SHORTCUT left out of this release - its exact stack layout at that one site was not independently
 * confirmed (the one annotation for it in the study is [L], not [V]); ceiling: the phone may not see an explicit acknowledgement of
 * altScreen/viewAreas before it first offers stream 111; upgrade path: disassemble dump/originals/DipoClient.dll at RVA 0xBE1C..0xBE24
 * with re/dim30/tools/ss_dis.py to pin down what the first SETUP answer's stack holds there, then add the fourth hook the same way
 * as the three below.
 *
 * Every patch is gated on a word-for-word pre-image check (turnbyturn.md's own convention: compare, do not just trust a sum) and a
 * wider checksum over every function the cave calls (CODE[]/CODE_SUM below, read from dump/originals/DipoClient.dll with
 * re/dim30/tools/ss_dis.py; the exact words and how they were read are in docs/tech.md). A DipoClient.dll that does not match is left
 * untouched, and so is anything that is not the IHU 3.0 at all (carplay_dipo_ready() checks that first).
 *
 * The iPhone's own picture is decoded by the same CPU decoder that decodes the main CarPlay picture when the car has none of its own (view/video.c): on
 * an IHU 3.0 the main picture is normally on the car's own decoder (plane.c, carplay_plane), and then video.c is idle, so the second stream uses it
 * (video_second_*). A second FFmpeg instance would need its own renamed symbols (ihu/h264/h264.c keeps its threads and allocator in file-scope globals);
 * this way there is only one, and only one user at a time. The main picture always wins: if it ever needs video.c (the car's decoder did not join,
 * or is chosen against, or the picture is larger than it is given), video_start takes the decoder over, the next push of the second stream is
 * refused, and the second stream is not decoded for the rest of that connection: the driver display keeps doing what 1.2.2 did (display.c's own card, copied
 * from the main picture). display.c draws the decoded picture whole into the driver display's layer (second_live()).
 *
 * SHORTCUT: no key picture is asked for. The iPhone sends one at the start of its stream only; if this side starts late (the car's decoder was not showing the
 * main picture yet and the ring was overrun meanwhile) the stream is given up until the next connection. Ceiling: a second screen that starts a few seconds after
 * the connection may be missed; upgrade path: keep the last key picture and what follows it while waiting, or ask for a new key picture (SEND_COMMAND has no
 * verified 3.0 address, see second30.h).
 */
#include "unit.h"
#include "second30.h"
#include "second_ring.h"
#include "display_logic.h"
#include "h264.h"

extern int carplay_dipo_peek(u32 at, void *to, u32 n);
extern int carplay_dipo_poke(u32 at, const void *from, u32 n);
extern int carplay_dipo_ready(void);                   /* 1: DiPO.exe is open and known as the IHU 3.0 */
extern u32 carplay_dipo_ui_import(void);               /* DiPO.exe's IAT slot bound to DipoClient.dll!dipo_command_request_ui */
extern int carplay_dipo_session(void);                 /* 3, 4: an iPhone is connected with CarPlay */
extern HANDLE carplay_dipo_handle(void);                /* the real process handle, for VirtualAllocEx et al. */

enum { UI_AT = 0x3B644 };                              /* dipo_command_request_ui's RVA in DipoClient.dll (dipoclient-map.md: PE export table, [V]) */
enum { SECOND_ASK_MS = 20000 };                        /* the plan's own number: give the iPhone 20 s after a connection to ask for 111 */
enum { MEM_COMMIT_RESERVE = 0x3000, PAGE_RWX = 0x40, PAGE_RX = 0x20, MEM_RELEASE = 0x8000 };
enum { DONT_RESOLVE_DLL_REFERENCES = 1 };              /* a plain, long-standing Win32 value, not a WinCE-specific guess */
/* SHORTCUT: LOCKFLAG_QUERY_ONLY's own number was not found in any coredll header or doc reachable this session - only that LockPages
 * exists, that its shape is (addr, bytes, &pfn, fOptions), and that real WinCE drivers call it as LockPages(addr, n, &pfn, LOCKFLAG_READ
 * | LOCKFLAG_WRITE) with READ=2, WRITE=1 (a driver forum post, cross-checked against the public KINX_PFN_SHIFT symbol this file also
 * uses). 4 continues that same bit upward. If the next car log shows LockPages pinning the page rather than only reading its PFN,
 * unlock_pages() right below still lets it go either way; the ceiling is a wrong flag, not a wrong call. Upgrade path: a real CE 7
 * pkfuncs.h, or DaVinci-dump the actual effect and adjust this one number. */
enum { LOCKFLAG_QUERY_ONLY = 0x0004 };
enum { ALIAS_PAGE = 4096, ALIAS_MAX = 64 };            /* a page, as the rest of display.c already assumes everywhere (no UserKInfo[KINX_PFN_SHIFT] read); the largest single poke_code() write (the 12-word thunk table) */

static int peek(u32 at, void *to, u32 n) { return carplay_dipo_peek(at, to, n); }
static int poke(u32 at, const void *from, u32 n) { return carplay_dipo_poke(at, from, n); }
static u32 word(u32 at) { u32 v = 0; return peek(at, &v, 4) ? v : 0; }

/* ---- the checksum gate: every function this cave calls or redirects into, first words, read from dump/originals/DipoClient.dll
 * with re/dim30/tools/ss_dis.py and independently re-summed by this same session (docs/tech.md) - 69 words, FNV-1a as map.c's
 * known() already uses (sum = 0x811C9DC5; sum = (sum ^ word) * 0x01000193). ---- */
static const struct { u32 at, n; } CODE[] = {
  { S30_HOOK1_SITE - 8, 3 }, { S30_HOOK2_SITE, 1 }, { S30_HOOK4_SITE, 1 },
  { S30_ARRAY_APPEND, 2 }, { S30_ARRAY_NEW, 4 }, { S30_DICT_NEW, 4 }, { S30_DICT_GET, 4 }, { S30_DICT_SET, 4 }, { S30_RELEASE, 2 },
  { S30_TEXT_NEW, 4 }, { S30_SET_CSTRING, 4 }, { S30_SET_NUMBER, 4 }, { S30_DISPLAY_BUILD, 4 }, { S30_DICT_NUMBER64, 4 },
  { S30_LISTEN, 4 }, { S30_KEY_OLD, 4 }, { S30_AES_BEGIN, 4 }, { S30_AES_RUN, 4 }, { S30_AES_END, 4 }, { S30_ADD_STREAM, 4 },
};
#define S30_CODE_SUM 0x7C211092u

static u32 lib, there, ring_at;                        /* DipoClient.dll's base; where this file's block is in DiPO.exe (0: not installed); the ring's own address */
static int patched;                                    /* 1: the three sites currently point at the thunks in DipoClient.dll's free .text tail */

static int known(void)
{
  u32 sum = 0x811C9DC5u, w[4];
  for (unsigned i = 0; i < sizeof CODE / sizeof *CODE; i++) {
    if (!peek(lib + CODE[i].at, w, CODE[i].n * 4)) { LOGE("[second] the library cannot be read at %x", CODE[i].at); return 0; }
    for (u32 k = 0; k < CODE[i].n; k++) sum = (sum ^ w[k]) * 0x01000193u;
  }
  if (sum != S30_CODE_SUM) { LOGE("[second] this DipoClient.dll is another one: %x. Nothing is changed", sum); return 0; }
  return 1;
}

/* ---- the IHU 3.0's instrument-cluster size: the driver display's visible part (display_logic.h's card_visible, the same rectangle
 * display.c already draws the copied card into), not the whole 640 x 480 layer - so the iPhone sends only as much as will be shown. ---- */
static void wanted_size(u32 *w, u32 *h, u32 *wide_mm, u32 *high_mm)
{
  dim_rect r = card_visible(640, 480);
  *w = (u32)r.w; *h = (u32)r.h;
  /* SHORTCUT: scaled from the centre screen's own 134 x 86 mm (carplay.c's unit_size); the driver display's own glass has not been
   * measured on a car. Ceiling: the iPhone sizes its UI by this guess. Upgrade path: measure the driver display and replace this. */
  *wide_mm = (u32)r.w * 134u / 748u;
  *high_mm = (u32)r.h * 86u / 480u;
}

/* ---- crash marks (the plan's Stage 4): data\\second-try exists while the patches are meant to be in for this connection, left by
 * an earlier run that ended abnormally (DiPO.exe or the unit went down) - the same shape Zephyre's map_trying()/"map-try-2" already
 * uses, two files deep: data\\second-strikes holds one digit, how many times in a row that happened. At 2 the second screen turns
 * itself off until the owner turns the setting off and on. ---- */
static int file_there(const wchar_t *name)
{
  wchar_t path[300];
  wsprintfW(path, L"%s%s", g_data, name);
  return GetFileAttributesW(path) != 0xFFFFFFFFu;
}
/* task-1.3.2.md: the mark must be on disk, not merely asked for - FlushFileBuffers before the handle closes, the same durability
 * log.c's own WriteFile/FlushFileBuffers pairs already rely on, so a crash right after this call still finds the mark next boot. */
static void file_mark(const wchar_t *name, int on)
{
  wchar_t path[300];
  wsprintfW(path, L"%s%s", g_data, name);
  if (!on) { DeleteFileW(path); return; }
  HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h != INVALID_HANDLE_VALUE) { FlushFileBuffers(h); CloseHandle(h); }
}
static int strikes_read(void)
{
  wchar_t path[300];
  char c = '0';
  DWORD n = 0;
  wsprintfW(path, L"%ssecond-strikes", g_data);
  HANDLE h = CreateFileW(path, GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
  if (h != INVALID_HANDLE_VALUE) { ReadFile(h, &c, 1, &n, 0); CloseHandle(h); }
  return n == 1 && c >= '0' && c <= '9' ? c - '0' : 0;
}
static void strikes_write(int v)
{
  wchar_t path[300];
  char c = (char)('0' + (v < 0 ? 0 : v > 9 ? 9 : v));
  DWORD n = 0;
  wsprintfW(path, L"%ssecond-strikes", g_data);
  HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h != INVALID_HANDLE_VALUE) { WriteFile(h, &c, 1, &n, 0); FlushFileBuffers(h); CloseHandle(h); }
}

static int given_up;                                   /* 1: two strikes; the setting is ignored until it is turned off and on again */
static int setting_was_on;                             /* setting[SET_OWNPIC] (and driver display not Off) as it was looked at last time, for the off-then-on reset */

static void crash_check_once(void)
{
  static int done;
  if (done) return;
  done = 1;
  if (file_there(L"second-try")) {
    int s = strikes_read() + 1;
    strikes_write(s);
    file_mark(L"second-try", 0);
    LOGE("[second] the last run ended while the second-screen patches were in - strike %d of 2", s);
    if (s >= 2) {
      given_up = 1;
      LOGE("[second] the last two starts stopped CarPlay while patching; the second screen is off until you turn it on again");
      settings_set(SET_OWNPIC, 0);      /* force the sub-option off, not just this run's given_up: the page shows it off too */
    }
  } else strikes_write(0);
}

/* ---- install: VirtualAllocEx in DiPO.exe, copy second30_in.c's compiled code and this struct, write three 16-byte thunks into
 * DipoClient.dll's own free .text tail (RVA 0x43670..0x43800, 400 B, confirmed empty), then redirect the three sites to them. ---- */
static void *(*virtual_alloc)(HANDLE, void *, u32, u32, u32);
static int (*virtual_free)(HANDLE, void *, u32, u32);
static int (*virtual_protect)(HANDLE, void *, u32, u32, u32 *);
static int (*flush_cache)(HANDLE, const void *, u32);

static int tools(void)
{
  if (virtual_alloc) return 1;
  HANDLE core = dll_load("coredll.dll");
  virtual_alloc = dll_function(core, "VirtualAllocEx");
  virtual_free = dll_function(core, "VirtualFreeEx");
  virtual_protect = dll_function(core, "VirtualProtectEx");
  flush_cache = dll_function(core, "FlushInstructionCache");
  return virtual_alloc && virtual_free && virtual_protect && flush_cache;
}

/* ---- the second way to write a patch word (task-1.3.1.md): DipoClient.dll's own code pages are shared and read-only on this unit
 * (VirtualProtectEx fails with error 87, ERROR_INVALID_PARAMETER, seen on the car), so instead of making DiPO.exe's mapping writable,
 * this maps the *physical* page the code already lives on and writes through that: LoadLibraryExW(DONT_RESOLVE_DLL_REFERENCES) loads
 * the same DipoClient.dll into this process without running its DllMain (CarPlay+ never calls into it), which gives a local virtual
 * address on the same shared physical page the car's DiPO.exe already has mapped; LockPages(LOCKFLAG_QUERY_ONLY) on that local address
 * reads its physical page number without needing to lock anything; display.c's own PhysicalMemory.dll mapping (display_phys_map, the
 * same one display.c reads the renderer's layers through) opens that physical page a second time, writable, for the one word this
 * file already checked. Nothing is trusted until ReadProcessMemory on DiPO.exe shows the write landed there too - that is the only
 * real proof the two mappings are the same page, not merely two processes with identical bytes. ---- */
static HANDLE (*load_library_ex)(const wchar_t *, HANDLE, u32);
static int (*lock_pages)(void *, u32, u32 *, int);
static int (*unlock_pages)(void *, u32);
static HANDLE alias_lib;                               /* this process's own mapping of DipoClient.dll; 0: not opened yet */
static int alias_said;                                  /* logged once, ever: which path is actually in use on this unit */

static int alias_tools(void)
{
  if (load_library_ex) return 1;
  HANDLE core = dll_load("coredll.dll");
  load_library_ex = dll_function(core, "LoadLibraryExW");
  lock_pages = dll_function(core, "LockPages");
  unlock_pages = dll_function(core, "UnlockPages");
  return load_library_ex && lock_pages;                /* unlock_pages is best effort: its only job is to undo a lock this flag may not even take */
}

static int alias_poke(HANDLE dipo, u32 at, const void *from, u32 n)
{
  u8 have[ALIAS_MAX], want[ALIAS_MAX], back[ALIAS_MAX];
  (void)dipo;                                           /* the alias path never touches DiPO.exe directly - only ReadProcessMemory, through peek(), proves it landed there */
  if (n > ALIAS_MAX) return 0;
  if (!alias_tools()) { LOGE("[second] no physical-alias path either: LockPages is not in coredll.dll"); return 0; }
  if (!alias_lib && !(alias_lib = load_library_ex(L"DipoClient.dll", 0, DONT_RESOLVE_DLL_REFERENCES))) {
    LOGE("[second] DipoClient.dll cannot be mapped into this process either, error %u", GetLastError());
    return 0;
  }
  u32 local = (u32)(size_t)alias_lib + (at - lib);       /* the same RVA, read straight out of our own process - no ReadProcessMemory needed here */
  if ((local & (ALIAS_PAGE - 1)) + n > ALIAS_PAGE) { LOGE("[second] %x crosses a page: the alias path is not written for that", at); return 0; }
  if (!peek(at, want, n)) return 0;
  memcpy(have, (const void *)(size_t)local, n);
  if (memcmp(have, want, n)) { LOGE("[second] %x reads differently in this process: not the same page, giving up", at); return 0; }
  u32 page = local & ~(ALIAS_PAGE - 1), pfn = 0;
  if (!lock_pages((void *)(size_t)page, ALIAS_PAGE, &pfn, LOCKFLAG_QUERY_ONLY)) { LOGE("[second] LockPages on %x failed, error %u", page, GetLastError()); return 0; }
  /* What LockPages gives is a page number on some units and an address on others (KINX_PFN_SHIFT). Both are tried, and a page is written
   * only if the WHOLE page, read through the alias, equals the page in this process: never a write into a page that is not this code */
  const u32 tries[2] = { pfn * ALIAS_PAGE, pfn & ~(ALIAS_PAGE - 1) };
  u8 *alias = 0;
  for (int k = 0; k < 2 && !alias; k++) {
    if (k && tries[1] == tries[0]) break;
    u8 *a = display_phys_map(tries[k], ALIAS_PAGE);
    if (!a) continue;
    if (!memcmp(a, (const void *)(size_t)page, ALIAS_PAGE)) { alias = a; if (!alias_said) LOG("[second] the physical page of %x is %x (LockPages said %x, read as %s)", page, tries[k], pfn, k ? "an address" : "a page number"); }
    else display_phys_unmap(a);
  }
  if (!alias) LOGE("[second] no physical page found that holds %x's code (LockPages said %x): nothing written", page, pfn);
  int ok = 0;
  if (alias) {
    memcpy(alias + (local & (ALIAS_PAGE - 1)), from, n);
    display_phys_unmap(alias);
    ok = peek(at, back, n) && !memcmp(back, from, n);    /* the only proof this was really DiPO.exe's page: it shows the write too */
  }
  if (unlock_pages) unlock_pages((void *)(size_t)page, ALIAS_PAGE);
  if (!ok) { LOGE("[second] the alias write at %x did not reach DiPO.exe: not the same physical page", at); return 0; }
  if (!alias_said) { alias_said = 1; LOG("[second] writing through the physical alias (LockPages + PhysicalMemory.dll), not VirtualProtectEx"); }
  return 1;
}

/* WriteProcessMemory into DipoClient.dll's own pages needs them writable first - unlike every other poke() in this codebase, which
 * only ever touches heap/data the unit's own code already treats as read-write. task-1.3.2.md: every write through here is read back
 * and compared before it is trusted, on this path as much as the alias path already does - a write call that "succeeds" with the
 * wrong bytes is exactly the case that must not be mistaken for success. */
static int poke_code(HANDLE dipo, u32 at, const void *from, u32 n)
{
  u32 old = 0;
  if (virtual_protect(dipo, (void *)(size_t)at, n, PAGE_RWX, &old)) {
    int ok = poke(at, from, n);
    if (ok) { u8 back[ALIAS_MAX]; ok = n <= sizeof back && peek(at, back, n) && !memcmp(back, from, n); if (!ok) LOGE("[second] %x did not read back what was written: not trusted", at); }
    virtual_protect(dipo, (void *)(size_t)at, n, old, &old);
    if (ok) flush_cache(dipo, (void *)(size_t)at, n);
    return ok;
  }
  LOGE("[second] %x cannot be made writable, error %u", at, GetLastError());
  return alias_poke(dipo, at, from, n);
}

static u32 branch_word(u32 opcode_base, u32 site_va, u32 target_va)      /* opcode_base: 0xEB000000 bl, 0xEA000000 b, 0x1A000000 bne - all PC-relative, no .reloc entry needed */
{
  int delta = (int)(target_va - (site_va + 8));
  return opcode_base | ((u32)(delta >> 2) & 0xFFFFFFu);
}

static int patch_one(HANDLE dipo, u32 site, u32 expect, u32 opcode_base, u32 target)
{
  u32 now = word(site);
  if (now != expect) { LOGE("[second] %x is %x, not %x: not patched", site, now, expect); return 0; }
  u32 w = branch_word(opcode_base, site, target);
  return poke_code(dipo, site, &w, 4);
}

static int install(HANDLE dipo)
{
  static u32 said_bad;
  u32 ui = word(carplay_dipo_ui_import());
  if (!ui) return 0;                                   /* DipoClient.dll has not loaded into DiPO.exe yet (no iPhone has connected this run) */
  u32 new_lib = ui - UI_AT;
  if (new_lib & 0xFFF) {
    /* not an error worth alarming over: with the whole unit already checksum-matched (carplay_dipo_ready()), this should not happen on
     * a real car, but it costs nothing to carry on quietly and try again at the next connection */
    if (new_lib != said_bad) { said_bad = new_lib; LOGD("[second] %x is not a page: DipoClient.dll was not found this way", new_lib); }
    return 0;
  }
  lib = new_lib;
  if (!known()) return 0;
  /* from here on this really is the studied IHU 3.0's DipoClient.dll: any failure below is the write itself failing, not "not ready
   * yet", so it earns the caller's one-try-per-process gate instead of a quiet retry every 2 s */
  if (!tools()) { LOGE("[second] VirtualAllocEx's family is not all there"); return -1; }

  HANDLE core = dll_load("coredll.dll"), ws = dll_load("ws2.dll");
  u32 does[SECOND_DOES];
  does[SECOND_DOES_ACCEPT] = (u32)dll_function(ws, "accept");
  does[SECOND_DOES_RECV] = (u32)dll_function(ws, "recv");
  does[SECOND_DOES_CLOSESOCKET] = (u32)dll_function(ws, "closesocket");
  does[SECOND_DOES_IOCTL] = (u32)dll_function(ws, "ioctlsocket");
  does[SECOND_DOES_SELECT] = (u32)dll_function(ws, "select");
  does[SECOND_DOES_THREAD] = (u32)dll_function(core, "CreateThread");
  does[SECOND_DOES_WAIT] = (u32)dll_function(core, "WaitForSingleObject");
  does[SECOND_DOES_CLOSE] = (u32)dll_function(core, "CloseHandle");
  for (int i = 0; i < SECOND_DOES; i++) if (!does[i]) { LOGE("[second] a function it needs is missing"); return -1; }

  u32 from = (u32)second_h1_begin & ~1u, code = ((u32)second_h1_end & ~1u) - from;
  u32 data = (sizeof(second30) + 15) & ~15u, front = (data + code + 4095) & ~4095u, all = front + SECOND_ROOM + SECOND_RING;
  u8 *mine = ihu_alloc(front), *back = ihu_alloc(front);
  if (!mine || !back) { if (mine) ihu_free(mine); if (back) ihu_free(back); return -1; }
  u32 at = (u32)(size_t)virtual_alloc(dipo, 0, all, MEM_COMMIT_RESERVE, PAGE_RWX);
  if (!at) { LOGE("[second] no memory in DiPO.exe, error %u", GetLastError()); ihu_free(mine); ihu_free(back); return -1; }

  second30 *p = (second30 *)(void *)mine;
  memset(mine, 0, data);
  p->magic = SECOND_MAGIC; p->bytes = all; p->lib = lib;
  memcpy(p->does, does, sizeof does);
  p->room = (u8 *)(size_t)(at + front); p->ring = p->room + SECOND_ROOM;
  p->reader = at + data + ((u32)second_reader - from);
  wanted_size(&p->width, &p->height, &p->wide_mm, &p->high_mm);
  p->fps = 30;
  p->on = 1;                                            /* the three hooks do nothing until this is 1; second_beat() writes it again if the setting changes while this is in place */
  fmt(p->uuid, sizeof p->uuid, "b8000000-5056-4932-8000-0000000000c0");      /* "PV" for a second screen, distinct from Zephyre's own b8..b8 */
  p->listener = p->conn = (u32)-1;
  memcpy(mine + data, (const void *)from, code);

  u32 h1 = at + data + ((u32)second_h1 - from), h2 = at + data + ((u32)second_h2 - from), h4 = at + data + ((u32)second_h4 - from);
  if (!poke(at, mine, front) || !peek(at, back, front) || memcmp(mine, back, front)) {
    LOGE("[second] it did not arrive whole");
    virtual_free(dipo, (void *)(size_t)at, 0, MEM_RELEASE);
    ihu_free(mine); ihu_free(back);
    return -1;
  }
  flush_cache(dipo, (void *)(size_t)at, front);
  ihu_free(mine); ihu_free(back);

  u32 tail = lib + S30_FREE_TAIL, zero[S30_FREE_TAIL_BYTES / 4];
  if (!peek(tail, zero, sizeof zero)) { virtual_free(dipo, (void *)(size_t)at, 0, MEM_RELEASE); return -1; }
  for (unsigned i = 0; i < sizeof zero / sizeof *zero; i++) if (zero[i]) {
    LOGE("[second] the free space at %x is not empty: another program is there, or this build differs", tail);
    virtual_free(dipo, (void *)(size_t)at, 0, MEM_RELEASE);
    return -1;
  }
  {
    u32 thunk[12] = {
      S30_THUNK_LDR_R12, S30_THUNK_LDR_PC, at, h1 | 1,
      S30_THUNK_LDR_R12, S30_THUNK_LDR_PC, at, h2 | 1,
      S30_THUNK_LDR_R12, S30_THUNK_LDR_PC, at, h4 | 1,
    };
    u32 h1site = lib + S30_HOOK1_SITE, h2site = lib + S30_HOOK2_SITE, h4site = lib + S30_HOOK4_SITE;
    /* task-1.3.2.md: named and on disk before a single word of DipoClient.dll changes - run9's crash ate the unflushed tail of the
     * log and left no trace of which patch word was about to go in, or whether the alias path was even going to be tried. */
    LOG("[second] about to patch DipoClient.dll at %x: the free tail at %x (page %x), the physical alias is %s, sites %x, %x, %x",
        lib, tail, tail & ~(ALIAS_PAGE - 1), alias_tools() ? "ready, if VirtualProtectEx is refused" : "not available on this unit", h1site, h2site, h4site);
    log_sync();
    file_mark(L"second-try", 1);      /* set and flushed to disk before a byte of DipoClient.dll is touched: a crash mid-patch always leaves this */

    int wrote = poke_code(dipo, tail, thunk, sizeof thunk);
    int p1 = wrote && patch_one(dipo, h1site, S30_HOOK1_WORD, 0xEB000000u, tail);
    int p2 = p1 && patch_one(dipo, h2site, S30_HOOK2_WORD, 0xEA000000u, tail + 16);
    int p4 = p2 && patch_one(dipo, h4site, S30_HOOK4_WORD, 0x1A000000u, tail + 32);
    if (!p4) {
      /* all-or-nothing: put back every word a write was attempted for (h1 was attempted whenever `wrote`, h2 whenever `p1`, h4
       * whenever `p2` - the chain's own && short-circuit means none of these can be true unless the one before it was attempted) */
      u32 w;
      if (p2) { w = S30_HOOK4_WORD; poke_code(dipo, h4site, &w, 4); }
      if (p1) { w = S30_HOOK2_WORD; poke_code(dipo, h2site, &w, 4); }
      if (wrote) { w = S30_HOOK1_WORD; poke_code(dipo, h1site, &w, 4); u32 zero12[12] = { 0 }; poke_code(dipo, tail, zero12, sizeof zero12); }
      int clean = word(h1site) == (u32)S30_HOOK1_WORD && word(h2site) == (u32)S30_HOOK2_WORD && word(h4site) == (u32)S30_HOOK4_WORD;
      if (clean && wrote) { u32 chk[12] = { 0 }; clean = peek(tail, chk, sizeof chk); for (int i = 0; clean && i < 12; i++) if (chk[i]) clean = 0; }
      LOGE("[second] a patch word failed to write or read back correctly: every word already written is put back%s", clean ? "" : " - not fully; DipoClient.dll may be left part-patched");
      if (clean) file_mark(L"second-try", 0);      /* only now: the mark must outlive an unclean revert, so the next boot still strikes it */
      log_sync();
      virtual_free(dipo, (void *)(size_t)at, 0, MEM_RELEASE);
      return -1;
    }
  }
  there = at; ring_at = (u32)(size_t)p->ring; patched = 1;
  LOG("[second] in place: DipoClient.dll at %x (checked, %u words), our block %u KB at %x, advertising %u x %u", lib, (unsigned)(sizeof CODE / sizeof *CODE), all >> 10, at, p->width, p->height);
  log_sync();
  return 1;
}

static void stop_decoding(const char *why);

/* ---- uninstall: the three sites first (making the cave unreachable), only then the free-tail thunks and this block's memory - the
 * order the plan asks for ("never leave a cave reachable after freeing its memory"). ---- */
static void uninstall(HANDLE dipo)
{
  stop_decoding("the second screen is taken out of DiPO.exe");
  if (patched) {
    u32 w;
    w = S30_HOOK1_WORD; poke_code(dipo, lib + S30_HOOK1_SITE, &w, 4);
    w = S30_HOOK2_WORD; poke_code(dipo, lib + S30_HOOK2_SITE, &w, 4);
    w = S30_HOOK4_WORD; poke_code(dipo, lib + S30_HOOK4_SITE, &w, 4);
    u32 zero[12] = { 0 };
    poke_code(dipo, lib + S30_FREE_TAIL, zero, sizeof zero);
    patched = 0;
    file_mark(L"second-try", 0);                        /* all three are written back: the mark that would strike a crash mid-patch no longer applies */
    LOG("[second] the three patches are put back");
  }
  if (there && tools()) virtual_free(dipo, (void *)(size_t)there, 0, MEM_RELEASE);
  there = 0; ring_at = 0;
}

/* ---- the host side's reading of the ring, and the decoder it feeds. second_ring.c has what needs no unit (whether a record is whole, the settings' units). ---- */
static u8 *record;
static u32 at_ring, frames;
static int over;                                       /* 1: the stream is given up for this connection, whatever the reason (said once) */
static volatile int decoding;                          /* 1: video.c has been started for the second stream, and not stopped */
static int need_key;                                   /* only a whole picture helps: the stream begins with one, and nothing is asked for again */
static h264_sps shape;
static u32 reported, reported_pictures, reported_drawn, decoded_from, told_wait;
static volatile u32 drawn;

static void give_up(const char *why)
{
  if (!over) LOG("[second] the iPhone's own picture is not decoded for the rest of this connection: %s", why);
  over = 1;
}

static void stop_decoding(const char *why)
{
  if (!decoding) return;
  decoding = 0;
  video_second_stop();
  LOG("[second] the iPhone's own picture is not decoded any more: %s (%u pictures decoded, %u drawn)", why, video_second_pictures - decoded_from, drawn);
}

/* what the car's decoder is doing with the main picture says whether this may start: the car's own decoder has it (carplay_plane) and video.c is idle */
static int may_start(void)
{
  if (carplay_plane && video_second_free()) return 1;
  if (carplay_w && !carplay_plane && !decoding) give_up("the main picture is decoded by the processor (the car's decoder is not in use): the copied card is used");
  return 0;
}

static int begin_decoding(const h264_sps *s)
{
  if (!video_second_start((s->width + 15) & ~15, (s->height + 15) & ~15, 0, 0, s->width, s->height)) {
    give_up("the processor's decoder is the main picture's");
    return 0;
  }
  shape = *s; decoding = 1; need_key = 1; reported = GetTickCount(); decoded_from = reported_pictures = video_second_pictures; reported_drawn = drawn = 0;
  LOG("[second] decoding the iPhone's own picture: %dx%d, profile %d, level %d", s->width, s->height, s->profile, s->level);
  return 1;
}

static void lost_decoder(void)                         /* video.c is the main picture's now: the second stream is not decoded for the rest of this connection */
{
  give_up("the main picture is decoded by the processor now: the copied card is used");
  stop_decoding("the main picture took the decoder");
}

static int right_size(const h264_sps *s) { return s->width >= 16 && s->height >= 16 && s->width <= 1280 && s->height <= 1024; }

static void second_settings(const u8 *a, u32 n, u32 now)      /* an "avcC" record: the stream's settings */
{
  static u8 units[SECOND_SETTINGS + 64];
  u32 m = 0, sps_n = 0;
  const u8 *sps = 0;
  h264_sps s;
  char h[120];
  LOGD("[second] settings, %u bytes: %s", n, hex_text(h, sizeof h, a, n, 38));
  if (!second_avcc_units(a, n, units, sizeof units, &m, &sps, &sps_n) || !h264_read_sps(&s, sps, sps_n) || !right_size(&s)) { LOGE("[second] settings that cannot be read, or a picture that cannot be shown"); return; }
  if (!decoding || s.width != shape.width || s.height != shape.height) { if (!begin_decoding(&s)) return; }
  if (!video_second_push(units, m, now, 1)) lost_decoder();
}

static void second_picture(u8 *p, u32 n, u32 now)
{
  h264_info i;
  if (!decoding) return;
  set_start_codes(p, n);
  h264_look(&i, p, n);
  if (!i.starts || i.bad) return;
  if (i.sps) {                                         /* settings in the picture itself: the size may have changed */
    h264_sps s;
    if (h264_read_sps(&s, i.sps, i.sps_bytes) && right_size(&s) && (s.width != shape.width || s.height != shape.height)) { if (!begin_decoding(&s)) return; }
  }
  if (need_key && !(i.types & 1 << 5)) return;
  need_key = 0; frames++;
  if (!video_second_push(p, n, now, i.body == ~0u)) lost_decoder();
}

static void second_take_record(u8 *p, u32 n, u32 kind)
{
  u32 now = GetTickCount();
  if (kind == SECOND_OP_SETTINGS) second_settings(p, n, now); else if (kind == SECOND_OP_PICTURE) second_picture(p, n, now);
}

static int from_ring(u8 *to, u32 from, u32 n)
{
  u32 k = from & (SECOND_RING - 1), first = SECOND_RING - k < n ? SECOND_RING - k : n;
  if (!peek(ring_at + k, to, first)) return 0;
  return first == n || peek(ring_at, to + first, n - first);
}

/* Takes the records that are there, as far as the decoder has room. Before the main picture is on the car's decoder they wait in the ring (it holds 384 KB), as the
 * cluster's picture is small, and nothing is lost unless that takes long. */
static void second_take(u32 put)
{
  if (!record && !(record = ihu_alloc(SECOND_ROOM + 8))) return;
  while (at_ring != put && !over) {
    u32 head2[2], whole = 0;
    if (decoding && !video_second_owns()) { lost_decoder(); return; }
    if (!decoding && !may_start()) { if (!told_wait && !over) { told_wait = 1; LOGD("[second] the iPhone's picture waits until the car's decoder shows the main picture"); } return; }
    if (decoding && video_room() < 2) return;          /* the decoder has no room: the rest waits in the ring */
    int ok = from_ring((u8 *)head2, at_ring, 8) && second_frame_fits(put - at_ring, head2[0], SECOND_ROOM, SECOND_RING, &whole) && from_ring(record, at_ring + 8, whole);
    if (!ok) { LOGE("[second] too late for a frame: given up until the next connection"); over = 1; stop_decoding("the ring was overtaken"); return; }
    at_ring += 8 + whole;
    second_take_record(record, head2[0], head2[1]);
  }
}

int second_live(void)
{
  int w, h;
  return decoding && video_second_owns() && video_second_dims(&w, &h);
}
void second_drew(void) { drawn++; }

/* ---- the connection/timeout state machine ---- */
static int phone_was;
static u32 connected_since;                            /* when session became 3/4; 0: not now, or already logged for this connection */
typedef struct { u32 infos, setups, asked, started, came, ended, bad, port, error; } second_counters;
static second_counters was;

static void second_beat(void)
{
  static u32 looked, install_tried;
  static int on_now;
  static HANDLE tried_for;                              /* a DiPO.exe that already refused the write once: no retry until a new one opens (no 2 s spam) */
  u32 now = GetTickCount();
  crash_check_once();

  if (!carplay_dipo_ready()) return;                    /* another unit, or DiPO.exe is not open yet: nothing is touched */
  HANDLE dipo = carplay_dipo_handle();
  if (!dipo) return;

  int phone = carplay_dipo_session() == 3 || carplay_dipo_session() == 4;
  int owner_on = setting[SET_OWNPIC] != 0 && setting[SET_DIM] != DIM_OFF;
  if (owner_on && !setting_was_on) given_up = 0;
  setting_was_on = owner_on;
  if (given_up) owner_on = 0;

  if (!phone && phone_was) stop_decoding("the iPhone is gone");
  if (!phone && phone_was && there) uninstall(dipo);    /* the plan's rule: only between connections */
  if (phone && !phone_was) { connected_since = now | 1; frames = 0; at_ring = 0; over = 0; told_wait = 0; }      /* the crash mark itself is now set in install(), right before the first word changes */
  phone_was = phone;

  if (owner_on && phone && !there && dipo != tried_for && (!install_tried || now - install_tried > 2000)) {
    install_tried = now;
    int r = install(dipo);
    if (r > 0) on_now = 1; else if (r < 0) tried_for = dipo;      /* the write itself failed: one try is enough for this DiPO.exe */
  }
  if (!owner_on && there && !phone) uninstall(dipo);
  if (!owner_on) stop_decoding("the setting is off");
  if (there && patched && owner_on != on_now) { u32 v = (u32)owner_on; on_now = owner_on; poke(there + __builtin_offsetof(second30, on), &v, 4); }

  if (now - looked < (decoding ? 30u : 500u)) return;
  looked = now;
  second_counters is;
  if (!there || !peek(there + __builtin_offsetof(second30, infos), &is, sizeof is)) return;
  if (memcmp(&is, &was, sizeof is))
    LOG("[second] /info served %u, SETUPs seen %u, asked for 111 %u, listeners started %u; connected %u, ended %u, bad %u; port %u, error %u",
        is.infos, is.setups, is.asked, is.started, is.came, is.ended, is.bad, is.port, is.error);
  if (connected_since && now - connected_since > SECOND_ASK_MS && is.asked == 0) {
    LOG("[second] the iPhone has not asked for stream 111 within %u s of this connection: the driver display keeps using the copied card", SECOND_ASK_MS / 1000);
    connected_since = 0;                                /* said once per connection */
  }
  if (is.asked && !was.asked) { LOG("[second] the iPhone asks for its own instrument-cluster picture"); connected_since = 0; }
  if (is.came != was.came) { u32 start = 0; peek(there + __builtin_offsetof(second30, start), &start, 4); stop_decoding("a new stream begins"); at_ring = start; over = 0; told_wait = 0; }
  u32 put = at_ring;
  if (is.came != 0 && peek(there + __builtin_offsetof(second30, put), &put, 4)) second_take(put);
  if (is.came == is.ended && is.came != 0 && (at_ring == put || over)) stop_decoding("the stream has ended");
  if (decoding && now - reported >= 10000) {
    unsigned made = video_second_pictures;
    LOG("[second] in ten seconds: %u pictures decoded, %u drawn; %u in all", made - reported_pictures, drawn - reported_drawn, made);
    reported = now; reported_pictures = made; reported_drawn = drawn;
  }
  if (frames && frames % 300 == 0) LOGD("[second] %u pictures given to the decoder", frames);
  was = is;
}

static DWORD second_worker(void *unused)
{
  (void)unused;
  touch_stack(2);
  for (;;) { second_beat(); Sleep(decoding ? 20 : 200); }
  return 0;
}

void second_start(void) { thread_start("second screen", second_worker, 0, 0, 252); }
void second_end(void)
{
  HANDLE dipo = carplay_dipo_handle();
  if (there && dipo) uninstall(dipo);
}
int second_wanted(void) { return there != 0 && patched; }
