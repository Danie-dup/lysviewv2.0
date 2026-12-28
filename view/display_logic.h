/* display_logic.h - the part of the driver display (display.c) that needs neither the unit nor its memory: which chip it is, what an output and a
 * layer ("plane") are by their registers' numbers, whether a layer may be drawn in, which part of the iPhone's picture is the next-turn card, and
 * how it is scaled and turned into colours. tests/test_display.py runs it on a PC. */
#pragma once
#include "util.h"

enum { NOT_DRAWN, RGB565, ARGB1555, ARGB8888 };        /* what a layer's dots are */
enum { DU_OTHER, DU_MIDDLE, DU_DRIVER };               /* what an output is, by its size: 768 x 1024 is the middle screen, 640 x 480 or 960 x 540 may be the driver display */
enum { PA_OK, PA_MIDDLE, PA_ROLE, PA_FORMAT, PA_SIZE, PA_STRIDE, PA_RANGE };      /* why a layer may not be drawn in */
enum { MOST_BYTES = 8 << 20 };                         /* a layer of more than this is not believed */

/* One row per chip. Offsets are bytes from the DU's base; see openihu-xc90/re/dim30/display-map.md, section 6. */
typedef struct {
  const char *name;
  u32 prr_id;                                          /* (PRR >> 8) & 255; PRR is at 0xFF000044 on both */
  u32 du_base, du_bytes;
  u32 cpg_base, mstpsr_off, smstpcr_off;               /* the page that has the clock-stop register, where in it; smstpcr_off: the one beside it, only looked at (0: none) */
  u32 stop_mask[3];                                    /* per output: the bit in it that says the DU has no clock (1: stopped) */
  int outputs;
  u32 out_off[3], group_off[3], dssr_off[3], order_reg[3];
  u32 ram_lo, ram_hi;                                  /* where a layer's picture may be */
  int zephyre;                                         /* 1: the 3.2 as Zephyre195's display.c has it: the car's own layer is led aside, no driver display is looked for by size */
  int top_div;                                         /* the display has a line of its own at the top, this part of its height (0: none) */
} du_chip;
const du_chip *du_chip_for(u32 prr);                   /* 0: not a chip that is known */
int du_size_class(int w, int h);

/* a layer, from its registers */
typedef struct { u32 mode, format, mwr, dsx, dsy, spx, spy, dsa0, dsa1; } plane_regs;      /* PnMR, PnDDCR4, PnMWR, PnDSXR, PnDSYR, PnSPXR, PnSPYR, PnDSA0R, PnDSA1R */
typedef struct { int w, h, kind; u32 at, also, start, stride, bytes; } plane_geo;      /* bytes 0: the numbers are not sane */
int plane_kind(u32 mode, u32 format, int strict);      /* strict: only what the 3.0 is known to have */
void plane_geometry(plane_geo *g, const plane_regs *r, int strict);
int plane_accept(const plane_geo *g, int out_class, int out_w, int out_h, u32 lo, u32 hi, int driver_only);      /* PA_OK, or why not */
int in_window(u32 at, u32 bytes, u32 lo, u32 hi);
const char *plane_why(int pa);

/* the next-turn card: a part of the iPhone's picture, in the place of a 748 x 856 one */
typedef struct { int x, y, w, h; } dim_rect;
enum { CARD_PICTURE_W = 748, CARD_PICTURE_H = 856 };
dim_rect card_crop(int picture_w, int picture_h);      /* the card's place in a picture of this size, whole dots of colour; w 0: there is none */
dim_rect card_fit(int w, int h, int plane_w, int plane_h, int top_div);      /* where it goes in a layer: dot for dot if it fits, else smaller, centred, the aspect kept */
dim_rect card_visible(int plane_w, int plane_h);       /* the part of a layer that the driver display shows */
typedef struct { const u8 *y, *u, *v; int y_row, uv_row, w, h; } card_src;      /* the card's pieces: 4:2:0, u and v half as wide and high */
/* The card out of a picture that the car's decoder made: NV12, a plane of brightness and then one of U and V in pairs, both in rows of `pitch` bytes; the phone's picture starts
 * at column `col` of a row, and c is the card's place in that picture (card_crop; x, y, w, h even). out: w x h of brightness, then w/2 x h/2 of U, then of V, with no gaps (as
 * video_crop gives it). `copy` reads the rows: memcpy, or the unit's own on the unit, for memory that is not cached. 1: done; 0: the numbers do not fit, nothing is read. */
int card_nv12(u8 *out, const u8 *y, const u8 *uv, int pitch, int col, const dim_rect *c, void *(*copy)(void *, const void *, size_t));
void card_render(u32 *out, int plane_w, int plane_h, const dim_rect *to, const card_src *s);      /* ARGB8888, the rest black */
u32 colour(int kind, int r, int g, int b);
void yuv_rgb(int y, int u, int v, int *r, int *g, int *b);
