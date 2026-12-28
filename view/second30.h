/* second30.h - what view/second30.c (runs in CarPlay+) and view/second30_in.c (copied into the IHU 3.0's DiPO.exe, see second30.c's
 * install()) have in common. CarPlay+ 1.3.0: the iPhone's own instrument-cluster picture (CarPlay stream type 111), IHU 3.0 only.
 *
 * The 3.0's DipoClient.dll has no function-pointer slot to swap, unlike Zephyre195's 3.2 (openihu-xc90/re/dim30/dipoclient-map.md,
 * "Architecture verdict"): /info's second-display entry and the SETUP answer are built by fixed calls. So three single-instruction
 * call sites are redirected instead (openihu-xc90/re/dim30/second-screen-30.md, section 4): a `bl`/`b`/`bne` is replaced by the same
 * instruction aimed at a tiny ARM thunk placed in the 400 free bytes at the end of DipoClient.dll's own .text (RVA 0x43670..0x43800,
 * confirmed empty by reading dump/originals/DipoClient.dll directly) - within the +-32MB branch range of the patch site, unlike this
 * struct's own memory, which VirtualAllocEx puts wherever DiPO.exe's address space has room. The thunk is Zephyre's own two-word
 * absolute jump (ldr r12,[pc]; ldr pc,[pc]; .word ctx; .word target): no branch-range limit, and it is what gives Thumb/ARM
 * interworking (the target's bit 0 set means Thumb), since this file and the rest of CarPlay+ are compiled Thumb-2 and
 * DipoClient.dll's own code is ARM.
 *
 * Rules here: as inside.h says for Zephyre's own file - no variable, no text, no function from outside this file is reachable from
 * second30_in.c. Everything it needs is in `second30`. */
#pragma once
#include "util.h"

enum { SECOND_MAGIC = 0x53324330u };                   /* "S2C0" - raised whenever this struct's shape changes */
enum { SECOND_ROOM = 192u << 10, SECOND_RING = 384u << 10, SECOND_SETTINGS = 512 };   /* an instrument-cluster picture is far smaller than CarPlay's own */
enum { SECOND_MAP_STREAM = 111 };
enum { SECOND_DOES_ACCEPT, SECOND_DOES_RECV, SECOND_DOES_CLOSESOCKET, SECOND_DOES_IOCTL, SECOND_DOES_SELECT, SECOND_DOES_THREAD, SECOND_DOES_WAIT, SECOND_DOES_CLOSE, SECOND_DOES };
enum { SECOND_OP_PICTURE = 0, SECOND_OP_SETTINGS = 1 };
enum { SECOND_NO_SOCKET = -1 };
#define SECOND_FIONBIO 0x8004667Eu

/* DipoClient.dll RVAs used by second30_in.c, verified against dump/originals/DipoClient.dll with re/dim30/tools/ss_dis.py (see
 * docs/tech.md for the exact words read back). VA = lib + RVA, `lib` found at install time (second30.c, same way carplay.c's
 * told_first() already does: the pointer at DiPO.exe's dipo_command_request_ui import slot, minus its RVA in the dll). */
enum {
  S30_K_TYPE = 0x440D0, S30_K_UUID = 0x44200, S30_K_FEATURES = 0x44984, S30_K_PORT = 0x45C18, S30_K_STREAMCONNID = 0x461A8,
  S30_K_WIDTH = 0x46530, S30_K_HEIGHT = 0x46518, S30_K_WIDE = 0x4655C, S30_K_HIGH = 0x46544, S30_K_FPS = 0x46574,
  S30_ARRAY_CB = 0x47178, S30_DICT_KEY_CB = 0x471A0, S30_DICT_VAL_CB = 0x471B8,
  S30_ARRAY_APPEND = 0x1217C, S30_ARRAY_NEW = 0x1210C, S30_DICT_NEW = 0x123D4, S30_DICT_GET = 0x12420, S30_DICT_SET = 0x12444, S30_RELEASE = 0x120B4,
  S30_TEXT_NEW = 0x125A4, S30_SET_CSTRING = 0x1A380, S30_SET_NUMBER = 0x1A59C, S30_DISPLAY_BUILD = 0xC528,
  S30_DICT_NUMBER64 = 0x1A564, S30_LISTEN = 0x29FC0, S30_KEY_OLD = 0xE278, S30_AES_BEGIN = 0x1E5A4, S30_AES_RUN = 0x1E138,
  S30_AES_END = 0x1E34C, S30_ADD_STREAM = 0x7214,
  S30_HOOK1_SITE = 0x1BB8, S30_HOOK2_SITE = 0x522C, S30_HOOK2_RESUME = 0x5230, S30_HOOK4_SITE = 0xBC70,
  S30_HOOK4_SKIP = 0xBD8C, S30_HOOK4_FALL = 0xBD4C,
  S30_FREE_TAIL = 0x43670, S30_FREE_TAIL_BYTES = 0x190,                /* 400 B; 48 B used (3 thunks x 16 B) */
  S30_S_FAMILY = 0x50, S30_S_KEY = 0xD4,                               /* session+.. : network family (u16); the shared secret for KEY_OLD */
};
/* Original words at the three patch sites - the pre-image check (dipoclient-map.md section 6's style: compare, don't just checksum).
 * site+8 does not need a separate check: every one of these is immediately followed by code this cave itself replicates and verifies
 * by its own effect (the array gains exactly one more entry, etc.), so a mismatch here is caught at run time too, not only here. */
enum { S30_HOOK1_WORD = 0xEB00416Fu, S30_HOOK2_WORD = 0xE1A04005u, S30_HOOK4_WORD = 0x1A000035u };

/* ARM: ldr r12,[pc,#0]; ldr pc,[pc,#0]; .word ctx; .word target - Zephyre's own thunk shape (lysview-zephyre/view/map.c, install()). */
enum { S30_THUNK_LDR_R12 = 0xE59FC000u, S30_THUNK_LDR_PC = 0xE59FF000u };

typedef struct {
  /* written by second30.c before anything else runs */
  u32 magic, bytes;                                    /* bytes: of this struct plus room and ring */
  u32 lib;                                             /* DipoClient.dll's base in DiPO.exe */
  u32 does[SECOND_DOES];                                /* coredll.dll/ws2.dll functions, resolved in CarPlay+'s own process: on this unit they are at the same address everywhere */
  u32 reader;                                          /* second_reader's address in this block, Thumb bit set */
  u32 width, height, wide_mm, high_mm, fps;            /* what is advertised for the second display: the driver display's visible part (view/display_logic.h's card_visible) */
  char uuid[40];
  u8 *room, *ring;
  /* written by second30.c at any time (the owner's setting, polled by the cave's SETUP handler) */
  volatile u32 on;
  /* written by the cave (second30_in.c); only ever read by second30.c */
  volatile u32 infos;                                  /* /info answers served since install (H2 ran) */
  volatile u32 setups;                                 /* SETUP requests seen (H4's site reached, for any stream type) */
  volatile u32 asked;                                  /* of those, how many listed stream type 111 */
  volatile u32 started;                                /* how many times a listener + reader thread were started for one */
  volatile u32 came, ended;                            /* streams that connected; that ended */
  volatile u32 bad;                                    /* frames that failed to decrypt or parse */
  volatile u32 port;                                   /* of the most recent listener */
  volatile u32 error;                                  /* the last step that failed, 0: none; see the S30_ERR_* list in second30.c */
  u32 session, thread, listener, conn;
  u32 aes[12];                                          /* the library's own AES-CTR context (0x30 bytes, S30_AES_BEGIN/_RUN/_END) */
  u8 key[16], iv[16], head[128];                        /* the wire header: length (native byte order, as read) at [0..3], kind at [4]; the rest is reserved (Zephyre's inside.c: "128 bytes with the length, the kind at 4, then the data") */
  volatile u32 settings_bytes;
  u8 settings[SECOND_SETTINGS];                        /* the stream's avcC-style settings, for a CarPlay+ that starts reading later */
  volatile u32 put;                                     /* counts all bytes ever put into the ring (length, kind, then the data, padded to 4) */
  volatile u32 start;                                   /* what `put` was when this stream began */
} second30;

#ifdef __cplusplus
extern "C" {
#endif
void second_h1_begin(void), second_h1_end(void);       /* inside_begin/inside_end's role: the range of second30_in.c's compiled code to copy */
void second_h1(void), second_h2(void), second_h4(void);      /* the HOOK-generated wrappers in second30_in.c, taken by address only (never called from here) */
u32 second_reader(second30 *p);
#ifdef __cplusplus
}
#endif
