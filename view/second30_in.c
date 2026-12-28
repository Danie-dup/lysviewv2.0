/* second30_in.c - the code that second30.c copies into the IHU 3.0's DiPO.exe (see its install()). This file's code does not run in
 * CarPlay+ itself: it only ever runs inside DiPO.exe, called from three places CarPlay+ patches in DipoClient.dll's own code (see
 * second30.h's S30_HOOK*_SITE). Ported from Zephyre195's lysview-zephyre/view/inside.c (GPL-2.0, same licence; see NOTICE.txt) for
 * the IHU 3.0's different DipoClient.dll: no function-pointer slot exists here, so three single instructions are redirected instead
 * of one struct field, the key/cipher functions differ, and there is no ChaCha/paired path on this build (verified: second-screen-30.md
 * section 2, "This build has no second (paired/ChaCha) branch").
 *
 * No variable, no text and no function from outside this file: everything needed is in the `second30` struct (second30.h), which
 * second30.c fills in before any of this can run.
 *
 * SHORTCUT: the three call sites and every function address below were read out of dump/originals/DipoClient.dll with
 * re/dim30/tools/ss_dis.py and cross-checked word for word (see docs/tech.md); none of it has run on a car. second30.c's install()
 * compares the same words again, in the running DiPO.exe, before writing anything - ceiling: a DipoClient.dll build this was not
 * checked against is refused, not guessed at. */
#include "second30.h"

#define HERE __attribute__((section(".text$s2_m"), used))
#define LIB(p, at) ((p)->lib + (at))
#define FN(type, at) ((type)(at))
typedef u32 (*f1)(u32); typedef u32 (*f2)(u32, u32); typedef u32 (*f3)(u32, u32, u32); typedef u32 (*f4)(u32, u32, u32, u32);
typedef u32 (*f5)(u32, u32, u32, u32, u32); typedef u32 (*f6)(u32, u32, u32, u32, u32, u32); typedef u32 (*f7)(u32, u32, u32, u32, u32, u32, u32);
typedef u64 (*g3)(u32, u32, u32);

/* `name` is called by a thunk this file never sees (second30.c writes it into DipoClient.dll's own free .text tail): r12 holds the
 * `second30 *` and lr the return address the original `bl` set (for a call-type site) or whatever the enclosing function's own lr
 * already was (for a branch-type site, where `does` must itself decide where to resume and must not touch regs[12], the saved lr,
 * unless it means to). does(ctx, regs): regs[0..11] are the live r0-r11 at the patch site, regs[12] is lr; a return of 0 means
 * "pop everything back, including anything `does` changed in regs[], and return to the caller normally" (only right for a call-type
 * site); any other return is an absolute address to resume at, with regs[] already restored first. */
#define HOOK(name, does) \
  __attribute__((naked, section(".text$s2_m"), used)) void name(void) { \
    __asm__("push {r0-r11, lr}\n mov r4, sp\n bic r5, r4, #7\n mov sp, r5\n mov r1, r4\n mov r0, r12\n bl " #does "\n mov sp, r4\n mov r12, r0\n cbz r0, 1f\n pop {r0-r11, lr}\n bx r12\n 1: pop {r0-r11, pc}\n"); }

__attribute__((naked, section(".text$s2_a"), used)) void second_h1_begin(void) { __asm__("bx lr\n"); }      /* the linker sorts by what is behind the $ */
__attribute__((naked, section(".text$s2_z"), used)) void second_h1_end(void) { __asm__("bx lr\n"); }

/* ---- the small CF-lite primitives second-screen-30.md section 1/4 found by their call shape, reused as is ---- */
HERE static u32 s_dict(second30 *p) { return FN(f4, LIB(p, S30_DICT_NEW))(0, 0, LIB(p, S30_DICT_KEY_CB), LIB(p, S30_DICT_VAL_CB)); }
HERE static u32 s_array(second30 *p) { return FN(f3, LIB(p, S30_ARRAY_NEW))(0, 0, LIB(p, S30_ARRAY_CB)); }
HERE static u32 s_text(second30 *p, const char *s) { return FN(f3, LIB(p, S30_TEXT_NEW))(0, (u32)s, 0x08000100u /* UTF8, confirmed: 0x1A380 calls this with the same constant */); }
HERE static void s_drop(second30 *p, u32 thing) { if (thing) FN(f1, LIB(p, S30_RELEASE))(thing); }
HERE static void s_number(second30 *p, u32 dict, u32 key, u32 v) { FN(f4, LIB(p, S30_SET_NUMBER))(dict, key, v, 0); }

/* ---- H1: 0x1BB8, `bl 0x1217C` (CFArrayAppendValue(array, dict1)) stolen. Appends a second display entry after the first. ---- */
HERE static u32 second_on_h1(u32 ctx, u32 *regs)
{
  second30 *p = (second30 *)ctx;
  u32 array = regs[0], dict1 = regs[1];
  FN(f2, LIB(p, S30_ARRAY_APPEND))(array, dict1);      /* the call this site used to make, replicated first */
  if (p->on) {
    u32 err = 0;
    u32 dict2 = FN(f2, LIB(p, S30_DISPLAY_BUILD))(0, (u32)&err);      /* a fresh copy of display 0's fields (0xC528 ignores its first argument) */
    if (dict2 && !err) {
      FN(f4, LIB(p, S30_SET_CSTRING))(dict2, LIB(p, S30_K_UUID), (u32)p->uuid, (u32)-1);
      s_number(p, dict2, LIB(p, S30_K_FEATURES), 0);   /* 0: no touch/knob flags for this one, as Zephyre's own second entry has */
      s_number(p, dict2, LIB(p, S30_K_WIDTH), p->width);
      s_number(p, dict2, LIB(p, S30_K_HEIGHT), p->height);
      s_number(p, dict2, LIB(p, S30_K_WIDE), p->wide_mm);
      s_number(p, dict2, LIB(p, S30_K_HIGH), p->high_mm);
      s_number(p, dict2, LIB(p, S30_K_FPS), p->fps);
      FN(f2, LIB(p, S30_ARRAY_APPEND))(array, dict2);
      p->infos++;
    }
    s_drop(p, dict2);
  }
  return 0;                                            /* resume right after the original bl, as a normal call would */
}

/* ---- H2: 0x522C, `mov r4,r5` stolen (the common exit of the /info builder; r5 is the whole response dict). Adds extendedFeatures,
 * unless something already put one there (features(), Zephyre's own guard against overwriting). ---- */
HERE static u32 second_on_h2(u32 ctx, u32 *regs)
{
  second30 *p = (second30 *)ctx;
  u32 dict = regs[5];
  regs[4] = dict;                                      /* the stolen instruction, replicated: resuming at 0x5230 needs r4 == r5 */
  if (p->on && dict) {
    u32 key = s_text(p, "extendedFeatures");           /* not one of the library's own keys (dipoclient-map.md: absent from this DLL) */
    if (key) {
      if (!FN(f2, LIB(p, S30_DICT_GET))(dict, key)) {  /* 0: nothing is there under this key yet (features(), Zephyre's own guard) */
        u32 arr = s_array(p), s1 = s_text(p, "altScreen"), s2 = s_text(p, "viewAreas");
        if (arr && s1 && s2) {
          FN(f2, LIB(p, S30_ARRAY_APPEND))(arr, s1);
          FN(f2, LIB(p, S30_ARRAY_APPEND))(arr, s2);
          FN(f3, LIB(p, S30_DICT_SET))(dict, key, arr);
        }
        s_drop(p, s2); s_drop(p, s1); s_drop(p, arr);
      }
      s_drop(p, key);
    }
  }
  return LIB(p, S30_HOOK2_RESUME);
}

/* ---- the stream: accept, decrypt, write into the ring. No out-of-band command is sent (SEND_COMMAND has no verified 3.0 address -
 * second-screen-30.md's open items); whether the iPhone needs one to start drawing to this display is an open question for a car run. ---- */
HERE static int second_all(second30 *p, u8 *to, u32 n)
{
  while (n) {
    int k = (int)FN(f4, p->does[SECOND_DOES_RECV])(p->conn, (u32)to, n, 0);
    if (k <= 0) return 0;
    to += k; n -= (u32)k;
  }
  return 1;
}
HERE static void second_into_ring(second30 *p, u32 at, const u8 *from, u32 n)      /* n: a multiple of 4 */
{
  for (u32 i = 0; i < n; i += 4) *(volatile u32 *)(p->ring + ((at + i) & (SECOND_RING - 1))) = *(const u32 *)(const void *)(from + i);
}
HERE static int second_more(second30 *p)
{
  u32 set[2] = { 1, p->conn }, time[2] = { 0, 200000 };
  return FN(f5, p->does[SECOND_DOES_SELECT])(0, (u32)set, 0, 0, (u32)time) ? second_all(p, p->head, 128) : 0;
}

HERE u32 second_reader(second30 *p)
{
  u32 no = 0;
  FN(f3, p->does[SECOND_DOES_IOCTL])(p->listener, SECOND_FIONBIO, (u32)&no);      /* non-blocking, as the library's own 110 reader does */
  p->conn = FN(f3, p->does[SECOND_DOES_ACCEPT])(p->listener, 0, 0);
  FN(f1, p->does[SECOND_DOES_CLOSESOCKET])(p->listener);
  p->listener = (u32)SECOND_NO_SOCKET;
  if (p->conn == (u32)SECOND_NO_SOCKET) { p->ended++; return 0; }
  FN(f3, p->does[SECOND_DOES_IOCTL])(p->conn, SECOND_FIONBIO, (u32)&no);
  p->start = p->put;
  p->came++;
  while (second_more(p)) {
    u32 n = *(u32 *)(void *)p->head, kind = p->head[4], head2[2];
    if (n > SECOND_ROOM - 4 || !second_all(p, p->room, n)) break;
    if (kind == SECOND_OP_PICTURE) FN(f4, LIB(p, S30_AES_RUN))((u32)p->aes, (u32)p->room, n, (u32)p->room);      /* its own caller (the 110 path at 0xCBBC) never checks a return value either */
    if (kind == SECOND_OP_SETTINGS && n <= SECOND_SETTINGS) {
      p->settings_bytes = 0;
      for (u32 i = 0; i < n; i++) p->settings[i] = p->room[i];
      __sync_synchronize();
      p->settings_bytes = n;
    }
    if (kind == SECOND_OP_PICTURE || kind == SECOND_OP_SETTINGS) {
      u32 at = p->put, whole = (n + 3) & ~3u;
      head2[0] = n; head2[1] = kind;
      second_into_ring(p, at, (const u8 *)head2, 8);
      second_into_ring(p, at + 8, p->room, whole);
      __sync_synchronize();
      p->put = at + 8 + whole;
    }
  }
  FN(f1, p->does[SECOND_DOES_CLOSESOCKET])(p->conn);
  p->conn = (u32)SECOND_NO_SOCKET;
  p->ended++;
  return 0;                                            /* p->thread is left as is: still_reading() (below) joins and clears it before the next stream */
}

HERE static int second_still_reading(second30 *p)      /* the reader before this one, if any: 1: still running, refuse a new stream */
{
  if (!p->thread) return 0;
  if (p->listener != (u32)SECOND_NO_SOCKET) FN(f1, p->does[SECOND_DOES_CLOSESOCKET])(p->listener);
  if (p->conn != (u32)SECOND_NO_SOCKET) FN(f1, p->does[SECOND_DOES_CLOSESOCKET])(p->conn);
  if (FN(f2, p->does[SECOND_DOES_WAIT])(p->thread, 2000)) return 1;
  FN(f1, p->does[SECOND_DOES_CLOSE])(p->thread);
  p->thread = 0;
  return 0;
}

/* ---- H4: 0xBC70, `bne 0xBD4C` stolen (the SETUP loop's dispatch for anything that is not type 100/101/110). type!=111 must behave
 * exactly as before: fall through to 0xBD4C's "unsupported" log. type==111 answers with a port and starts the reader thread. ---- */
HERE static u32 second_on_h4(u32 ctx, u32 *regs)
{
  second30 *p = (second30 *)ctx;
  u32 type = regs[4];
  p->setups++;
  if (type != SECOND_MAP_STREAM || !p->on) return LIB(p, S30_HOOK4_FALL);
  p->asked++;
  if (second_still_reading(p)) { p->error = 1; return LIB(p, S30_HOOK4_FALL); }      /* a previous 111 stream has not finished yet */
  u32 stream = regs[5], session = regs[8], answer = regs[11], err = 0;
  u64 id = FN(g3, LIB(p, S30_DICT_NUMBER64))(stream, LIB(p, S30_K_STREAMCONNID), (u32)&err);
  if (err || !id) { p->error = 2; return LIB(p, S30_HOOK4_FALL); }
  u32 id_lo = (u32)id, id_hi = (u32)(id >> 32);
  FN(f6, LIB(p, S30_KEY_OLD))(session + S30_S_KEY, 16, id_lo, id_hi, (u32)p->key, (u32)p->iv);      /* its own caller never checks a return value either - none is relied on here */
  if (FN(f3, LIB(p, S30_AES_BEGIN))((u32)p->aes, (u32)p->key, (u32)p->iv)) { p->error = 4; return LIB(p, S30_HOOK4_FALL); }
  u32 port = 0;
  u16 family = *(volatile u16 *)(session + S30_S_FAMILY);
  p->listener = p->conn = (u32)SECOND_NO_SOCKET;
  if (FN(f7, LIB(p, S30_LISTEN))(family, 1, 6, 0, (u32)&port, (u32)(-176 * 1024), (u32)&p->listener)) {
    FN(f1, LIB(p, S30_AES_END))((u32)p->aes); p->error = 5; return LIB(p, S30_HOOK4_FALL);
  }
  p->session = session; p->port = port;
  p->thread = FN(f6, p->does[SECOND_DOES_THREAD])(0, 32768, p->reader, ctx, 0, 0);
  if (!p->thread) {
    FN(f1, p->does[SECOND_DOES_CLOSESOCKET])(p->listener); p->listener = (u32)SECOND_NO_SOCKET;
    FN(f1, LIB(p, S30_AES_END))((u32)p->aes); p->error = 6; return LIB(p, S30_HOOK4_FALL);
  }
  u32 d = s_dict(p);
  if (d) { s_number(p, d, LIB(p, S30_K_TYPE), 111); s_number(p, d, LIB(p, S30_K_PORT), port); FN(f2, LIB(p, S30_ADD_STREAM))(answer, d); s_drop(p, d); }
  p->started++;
  return LIB(p, S30_HOOK4_SKIP);                        /* straight to the loop's next iteration: no "unsupported" log for this one */
}

HOOK(second_h1, second_on_h1)
HOOK(second_h2, second_on_h2)
HOOK(second_h4, second_on_h4)
