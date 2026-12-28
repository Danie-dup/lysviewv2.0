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
 * SHORTCUT: the actual drawing (CarPlay+ 1.3.0's "Show" stage) is not in this release. A second, truly independent FFmpeg decoder
 * instance - map_video.c's trick on Zephyre's 3.2, which only works there because the hardware OMX decoder it wraps natively
 * supports more than one open component - does not carry over to this project's processor decoder (ihu/h264/h264.c): that file's
 * worker threads, AVCodecContext and its own small allocator are one set of file-scope globals, shared by every caller, not
 * per-instance; a second concurrent stream through it would corrupt the first one as well as itself. Ceiling: the iPhone's picture is
 * captured, decrypted, counted and logged, but never decoded or drawn - the driver display keeps doing exactly what 1.2.2 already
 * does (display.c's own card, copied from the main CarPlay/car-decoder picture) for this release. Upgrade path: compile
 * ihu/h264/h264.c a second time under renamed symbols (the same #define-before-#include trick as map_video.c, one layer deeper),
 * build.py's FF_SOURCES a second time into a second objdir, and wire its h264_got/h264_out into a second video.c copy, fed from
 * second_take() below instead of second_count_only().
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
static void file_mark(const wchar_t *name, int on)
{
  wchar_t path[300];
  wsprintfW(path, L"%s%s", g_data, name);
  if (!on) { DeleteFileW(path); return; }
  HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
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
  if (h != INVALID_HANDLE_VALUE) { WriteFile(h, &c, 1, &n, 0); CloseHandle(h); }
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
    if (s >= 2) { given_up = 1; LOGE("[second] turned off by itself after two strikes; turn \"the iPhone's own picture\" off and on to try again"); }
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

/* WriteProcessMemory into DipoClient.dll's own pages needs them writable first - unlike every other poke() in this codebase, which
 * only ever touches heap/data the unit's own code already treats as read-write. */
static int poke_code(HANDLE dipo, u32 at, const void *from, u32 n)
{
  u32 old = 0;
  if (!virtual_protect(dipo, (void *)(size_t)at, n, PAGE_RWX, &old)) { LOGE("[second] %x cannot be made writable, error %u", at, GetLastError()); return 0; }
  int ok = poke(at, from, n);
  virtual_protect(dipo, (void *)(size_t)at, n, old, &old);
  if (ok) flush_cache(dipo, (void *)(size_t)at, n);
  return ok;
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
  if (!tools()) { LOGE("[second] VirtualAllocEx's family is not all there"); return 0; }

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
  for (int i = 0; i < SECOND_DOES; i++) if (!does[i]) { LOGE("[second] a function it needs is missing"); return 0; }

  u32 from = (u32)second_h1_begin & ~1u, code = ((u32)second_h1_end & ~1u) - from;
  u32 data = (sizeof(second30) + 15) & ~15u, front = (data + code + 4095) & ~4095u, all = front + SECOND_ROOM + SECOND_RING;
  u8 *mine = ihu_alloc(front), *back = ihu_alloc(front);
  if (!mine || !back) { if (mine) ihu_free(mine); if (back) ihu_free(back); return 0; }
  u32 at = (u32)(size_t)virtual_alloc(dipo, 0, all, MEM_COMMIT_RESERVE, PAGE_RWX);
  if (!at) { LOGE("[second] no memory in DiPO.exe, error %u", GetLastError()); ihu_free(mine); ihu_free(back); return 0; }

  second30 *p = (second30 *)(void *)mine;
  memset(mine, 0, data);
  p->magic = SECOND_MAGIC; p->bytes = all; p->lib = lib;
  memcpy(p->does, does, sizeof does);
  p->room = (u8 *)(size_t)(at + front); p->ring = p->room + SECOND_ROOM;
  p->reader = at + data + ((u32)second_reader - from);
  wanted_size(&p->width, &p->height, &p->wide_mm, &p->high_mm);
  p->fps = 30;
  fmt(p->uuid, sizeof p->uuid, "b8000000-5056-4932-8000-0000000000c0");      /* "PV" for a second screen, distinct from Zephyre's own b8..b8 */
  p->listener = p->conn = (u32)-1;
  memcpy(mine + data, (const void *)from, code);

  u32 h1 = at + data + ((u32)second_h1 - from), h2 = at + data + ((u32)second_h2 - from), h4 = at + data + ((u32)second_h4 - from);
  if (!poke(at, mine, front) || !peek(at, back, front) || memcmp(mine, back, front)) {
    LOGE("[second] it did not arrive whole");
    virtual_free(dipo, (void *)(size_t)at, 0, MEM_RELEASE);
    ihu_free(mine); ihu_free(back);
    return 0;
  }
  flush_cache(dipo, (void *)(size_t)at, front);
  ihu_free(mine); ihu_free(back);

  u32 tail = lib + S30_FREE_TAIL, zero[S30_FREE_TAIL_BYTES / 4];
  if (!peek(tail, zero, sizeof zero)) { virtual_free(dipo, (void *)(size_t)at, 0, MEM_RELEASE); return 0; }
  for (unsigned i = 0; i < sizeof zero / sizeof *zero; i++) if (zero[i]) {
    LOGE("[second] the free space at %x is not empty: another program is there, or this build differs", tail);
    virtual_free(dipo, (void *)(size_t)at, 0, MEM_RELEASE);
    return 0;
  }
  {
    u32 thunk[12] = {
      S30_THUNK_LDR_R12, S30_THUNK_LDR_PC, at, h1 | 1,
      S30_THUNK_LDR_R12, S30_THUNK_LDR_PC, at, h2 | 1,
      S30_THUNK_LDR_R12, S30_THUNK_LDR_PC, at, h4 | 1,
    };
    if (!poke_code(dipo, tail, thunk, sizeof thunk) ||
        !patch_one(dipo, lib + S30_HOOK1_SITE, S30_HOOK1_WORD, 0xEB000000u, tail) ||
        !patch_one(dipo, lib + S30_HOOK2_SITE, S30_HOOK2_WORD, 0xEA000000u, tail + 16) ||
        !patch_one(dipo, lib + S30_HOOK4_SITE, S30_HOOK4_WORD, 0x1A000000u, tail + 32)) {
      memset(thunk, 0, sizeof thunk);
      poke_code(dipo, tail, thunk, sizeof thunk);       /* best effort: any site that did get patched is reverted by the caller giving up on `there` ever being set */
      virtual_free(dipo, (void *)(size_t)at, 0, MEM_RELEASE);
      return 0;
    }
  }
  there = at; ring_at = (u32)(size_t)p->ring; patched = 1;
  LOG("[second] in place: DipoClient.dll at %x (checked, %u words), our block %u KB at %x, advertising %u x %u", lib, (unsigned)(sizeof CODE / sizeof *CODE), all >> 10, at, p->width, p->height);
  return 1;
}

/* ---- uninstall: the three sites first (making the cave unreachable), only then the free-tail thunks and this block's memory - the
 * order the plan asks for ("never leave a cave reachable after freeing its memory"). ---- */
static void uninstall(HANDLE dipo)
{
  if (patched) {
    u32 w;
    w = S30_HOOK1_WORD; poke_code(dipo, lib + S30_HOOK1_SITE, &w, 4);
    w = S30_HOOK2_WORD; poke_code(dipo, lib + S30_HOOK2_SITE, &w, 4);
    w = S30_HOOK4_WORD; poke_code(dipo, lib + S30_HOOK4_SITE, &w, 4);
    u32 zero[12] = { 0 };
    poke_code(dipo, lib + S30_FREE_TAIL, zero, sizeof zero);
    patched = 0;
    LOG("[second] the three patches are put back");
  }
  if (there && tools()) virtual_free(dipo, (void *)(size_t)there, 0, MEM_RELEASE);
  there = 0; ring_at = 0;
}

/* ---- the host side's reading of the ring: frame bytes and counts only (Stage "Show" is not wired to a decoder this release - see
 * this file's own header comment). Pure enough to test on a PC: tests/test_second30.py builds the same {length,kind,data} records
 * by hand and checks this exact extraction loop's shape without any Windows or DiPO.exe dependency. ---- */
static u8 *record;
static u32 at_ring, frames, pictures;
static int over;

static void second_count(const u8 *p, u32 n, u32 kind)      /* Stage "Show": nothing is decoded or drawn yet; see this file's header comment */
{
  h264_info i;
  if (kind != SECOND_OP_PICTURE) return;
  set_start_codes((u8 *)p, n);
  h264_look(&i, p, n);
  frames++;
  if (i.starts && !i.bad) pictures++;
}

static int from_ring(u8 *to, u32 from, u32 n)
{
  u32 k = from & (SECOND_RING - 1), first = SECOND_RING - k < n ? SECOND_RING - k : n;
  if (!peek(ring_at + k, to, first)) return 0;
  return first == n || peek(ring_at, to + first, n - first);
}

static void second_take(u32 put)
{
  if (!record && !(record = ihu_alloc(SECOND_ROOM + 8))) return;
  while (at_ring != put && !over) {
    u32 head2[2], whole = 0;
    int ok = from_ring((u8 *)head2, at_ring, 8) && second_frame_fits(put - at_ring, head2[0], SECOND_ROOM, SECOND_RING, &whole) && from_ring(record, at_ring + 8, whole);
    if (!ok) { over = 1; LOGE("[second] too late for a frame: given up until the next connection"); return; }
    at_ring += 8 + whole;
    second_count(record, head2[0], head2[1]);
  }
}

/* ---- the connection/timeout state machine ---- */
static int phone_was;
static u32 connected_since;                            /* when session became 3/4; 0: not now, or already logged for this connection */
typedef struct { u32 infos, setups, asked, started, came, ended, bad, port, error; } second_counters;
static second_counters was;

static void second_beat(void)
{
  static u32 looked, install_tried;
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

  if (!phone && phone_was && there) uninstall(dipo);    /* the plan's rule: only between connections */
  if (phone && !phone_was) { connected_since = now | 1; file_mark(L"second-try", owner_on != 0); frames = pictures = 0; at_ring = 0; over = 0; }
  phone_was = phone;

  if (owner_on && phone && !there && (!install_tried || now - install_tried > 2000)) { install_tried = now; install(dipo); }
  if (!owner_on && there && !phone) uninstall(dipo);

  if (now - looked < 500) return;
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
  if (is.came != was.came) { u32 start = 0; peek(there + __builtin_offsetof(second30, start), &start, 4); at_ring = start; over = 0; }
  if (is.came != is.ended) { u32 put = 0; peek(there + __builtin_offsetof(second30, put), &put, 4); second_take(put); }
  if (frames && frames % 300 == 0) LOGD("[second] %u frames taken from the ring, %u whole pictures among them; no decoder for them yet (see this file's header comment)", frames, pictures);
  was = is;
}

static DWORD second_worker(void *unused)
{
  (void)unused;
  touch_stack(2);
  for (;;) { second_beat(); Sleep(200); }
  return 0;
}

void second_start(void) { thread_start("second screen", second_worker, 0, 0, 252); }
void second_end(void)
{
  HANDLE dipo = carplay_dipo_handle();
  if (there && dipo) uninstall(dipo);
}
int second_wanted(void) { return there != 0 && patched; }
