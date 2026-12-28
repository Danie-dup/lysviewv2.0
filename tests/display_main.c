/* display_main.c - view/display_logic.c on this PC: test_display.py compiles and runs it. Each check prints "ok" or "FAILED" and a line of why. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "display_logic.h"

static int failed;
#define CHECK(what, cond) do { int ok_ = !!(cond); printf("%s %s\n", ok_ ? "ok    " : "FAILED", what); failed |= !ok_; } while (0)

static void colours(void)
{
  int r, g, b;
  yuv_rgb(235, 128, 128, &r, &g, &b); CHECK("white is white", r == 255 && g == 255 && b == 255);
  yuv_rgb(16, 128, 128, &r, &g, &b); CHECK("black is black", !r && !g && !b);
  yuv_rgb(81, 90, 240, &r, &g, &b); CHECK("red is red", r == 255 && g == 0 && b == 0);
  yuv_rgb(145, 54, 34, &r, &g, &b); CHECK("green is green", r < 8 && g > 245 && b < 8);
  yuv_rgb(41, 240, 110, &r, &g, &b); CHECK("blue is blue", r < 8 && g < 8 && b > 245);
  yuv_rgb(0, 255, 255, &r, &g, &b); CHECK("what is beyond the range is cut, not wrapped", r >= 0 && r <= 255 && g >= 0 && g <= 255 && b >= 0 && b <= 255);
  CHECK("RGB565: white 0xFFFF, red 0xF800, blue 0x001F", colour(RGB565, 255, 255, 255) == 0xFFFF && colour(RGB565, 255, 0, 0) == 0xF800 && colour(RGB565, 0, 0, 255) == 0x1F);
  CHECK("ARGB1555: white 0xFFFF, red 0xFC00, black has the alpha bit", colour(ARGB1555, 255, 255, 255) == 0xFFFF && colour(ARGB1555, 255, 0, 0) == 0xFC00 && colour(ARGB1555, 0, 0, 0) == 0x8000);
  CHECK("ARGB8888: red 0xFFFF0000, 0x12 0x34 0x56", colour(ARGB8888, 255, 0, 0) == 0xFFFF0000u && colour(ARGB8888, 0x12, 0x34, 0x56) == 0xFF123456u);
}

static void chips(void)
{
  const du_chip *h1 = du_chip_for(0x3B10), *h2 = du_chip_for(0x4500);
  CHECK("PRR 0x3B is the H1 of an IHU 3.0, at 0xFFF80000", h1 && h1->du_base == 0xFFF80000u && !h1->zephyre && h1->outputs == 2);
  CHECK("H1: one clock bit (3) of MSTPSR1 at 0xFFC80044 for both outputs", h1 && h1->cpg_base == 0xFFC80000u && h1->mstpsr_off == 0x44 && h1->stop_mask[0] == 8 && h1->stop_mask[1] == 8);
  CHECK("PRR 0x45 is the H2 of a 3.2, with Zephyre's numbers", h2 && h2->du_base == 0xFEB00000u && h2->zephyre && h2->mstpsr_off == 0x1C4 && h2->stop_mask[0] == 1u << 24 && h2->order_reg[2] == 0x51020 && h2->ram_lo == 0x40000000u);
  CHECK("another PRR is not known", !du_chip_for(0x4F00) && !du_chip_for(0) && !du_chip_for(0xFFFFFFFFu));
  CHECK("768 x 1024 and 1024 x 768 are the middle screen", du_size_class(768, 1024) == DU_MIDDLE && du_size_class(1024, 768) == DU_MIDDLE);
  CHECK("640 x 480 and 960 x 540 may be the driver display", du_size_class(640, 480) == DU_DRIVER && du_size_class(960, 540) == DU_DRIVER);
  CHECK("another size is neither", du_size_class(800, 480) == DU_OTHER && du_size_class(0, 0) == DU_OTHER);
}

/* a layer of a 3.0 as it would be: 640 x 480, four bytes a dot, in the driver's window */
static plane_regs good(void) { plane_regs r = { 1, 1, 640, 640, 480, 0, 0, 0x7B200000u, 0x7B400000u }; return r; }

static int verdict(plane_regs r, int out_class, int ow, int oh, int strict, u32 lo, u32 hi)
{
  plane_geo g;
  plane_geometry(&g, &r, strict);
  return plane_accept(&g, out_class, ow, oh, lo, hi, strict);
}

static void layers(void)
{
  const u32 lo = 0x7B100000u, hi = 0x7F300000u;
  plane_regs r = good();
  plane_geo g;
  plane_geometry(&g, &r, 1);
  CHECK("a 640 x 480 layer of a 3.0: 32 bits, row 2560, bytes as far as its last dot", g.kind == ARGB8888 && g.stride == 2560 && g.bytes == 2560u * 479 + 640 * 4 && g.at == 0x7B200000u && g.also == 0x7B400000u);
  CHECK("it may be drawn in", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_OK);
  CHECK("a 3.2 layer: 16 bits, the row counted in dots", (r.format = 0, r.mode = 1, plane_geometry(&g, &r, 0), g.kind == RGB565 && g.stride == 1280));

  r = good(); r.dsx = 768; r.dsy = 1024; r.mwr = 768;
  CHECK("768 x 1024 is refused, on any output", verdict(r, DU_DRIVER, 768, 1024, 1, lo, hi) == PA_MIDDLE && verdict(r, DU_OTHER, 640, 480, 0, lo, hi) == PA_MIDDLE);
  r = good(); r.dsx = 1024; r.dsy = 768; r.mwr = 1024;
  CHECK("1024 x 768 too", verdict(r, DU_DRIVER, 1024, 768, 1, lo, hi) == PA_MIDDLE);
  CHECK("a layer of the middle screen's output is refused whatever its size", verdict(good(), DU_MIDDLE, 768, 1024, 1, lo, hi) == PA_MIDDLE && verdict(good(), DU_MIDDLE, 768, 1024, 0, lo, hi) == PA_MIDDLE);
  CHECK("a 3.0 draws only on an output that is the size of a driver display", verdict(good(), DU_OTHER, 800, 480, 1, lo, hi) == PA_ROLE);
  CHECK("a 3.2 does not ask (Zephyre's: any output that is not the middle screen)", verdict(good(), DU_OTHER, 800, 480, 0, 0x40000000u, 0xC0000000u) == PA_OK);

  r = good(); r.dsa0 = 0x7B0FFFF0u;
  CHECK("a picture below the window is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_RANGE);
  r = good(); r.dsa0 = 0x8000000u * 0 + 0x40000000u;
  CHECK("a picture in RAM, but outside the 3.0's window, is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_RANGE);
  r = good(); r.dsa0 = hi - 0x1000;
  CHECK("one that begins inside and ends outside is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_RANGE);
  r = good(); r.dsa0 = 0xFF000000u;
  CHECK("registers are not RAM", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_RANGE);
  r = good(); r.dsa0 = 0;
  CHECK("address 0 is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_RANGE);
  r = good(); r.dsa0 = 0x7B200008u;
  CHECK("an address that is not a multiple of 16 is cut to one that is, as Zephyre's", (plane_geometry(&g, &r, 1), g.at == 0x7B200000u));

  r = good(); r.mwr = 100;
  CHECK("a row shorter than the layer is wide is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_STRIDE);
  r = good(); r.mwr = 5000;
  CHECK("a row of more than 16384 bytes is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_STRIDE);
  r = good(); r.mwr = 645;
  CHECK("a row that is not a multiple of 16 bytes is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_STRIDE);
  r = good(); r.dsx = 0;
  CHECK("a layer 0 wide is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_SIZE);
  r = good(); r.dsy = 3000;
  CHECK("a layer 3000 high is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_SIZE);
  r = good(); r.dsx = 960; r.mwr = 960;
  CHECK("a 3.0's layer that is larger than its output is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_SIZE);
  r = good(); r.spy = 9000;
  CHECK("a source offset that is not sane is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_SIZE);
  r = good(); r.format = 0; r.mode = 0;
  CHECK("a format that is not known (8 bits) is refused", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_FORMAT);
  r = good(); r.format = 2;
  CHECK("24 bits a dot: refused on a 3.0, 32 bits as Zephyre has it on a 3.2", verdict(r, DU_DRIVER, 640, 480, 1, lo, hi) == PA_FORMAT && verdict(r, DU_DRIVER, 640, 480, 0, lo, hi) == PA_OK);
  r = good(); r.dsx = 2048; r.dsy = 2048; r.mwr = 2048;
  CHECK("more than 8 MiB is refused", verdict(r, DU_OTHER, 2048, 2048, 0, 0x40000000u, 0xC0000000u) == PA_RANGE);
  CHECK("window: the last byte in, one more out", in_window(hi - 64, 64, lo, hi) && !in_window(hi - 64, 65, lo, hi) && !in_window(lo - 16, 32, lo, hi));
  r = good(); r.spy = 2;
  CHECK("a 32-bit layer counts its source row double: 2 is one row down", (plane_geometry(&g, &r, 1), g.start == 2560u));
}

static void card(void)
{
  dim_rect c = card_crop(748, 856), f;
  CHECK("the map in a 748 x 856 picture: 0, 40, 748 x 588, the shape of what the display shows", c.x == 0 && c.y == 40 && c.w == 748 && c.h == 588);
  c = card_crop(1122, 1284);
  CHECK("in the sharper picture it is 1.5 times as large, in whole pairs of dots", c.x == 0 && c.y == 60 && c.w == 1122 && c.h == 882 && !(c.w & 1) && !(c.h & 1));
  c = card_crop(748, 480);
  CHECK("in the small picture it is cut to the picture's height", c.w == 748 && c.h == 328);
  c = card_crop(0, 0);
  CHECK("no picture: no card", !c.w);
  c = card_crop(1, 1);
  CHECK("a picture of one dot: no card", !c.w);

  f = card_fit(374, 300, 640, 480, 0);
  CHECK("it fits: dot for dot, in the middle", f.w == 374 && f.h == 300 && f.x == 133 && f.y == 90);
  f = card_fit(374, 300, 640, 480, 12);
  CHECK("with the display's own line on top (a twelfth) it is in the middle of what is left", f.w == 374 && f.h == 300 && f.y == 40 + (440 - 300) / 2);
  f = card_fit(374, 300, 200, 150, 0);
  CHECK("too large: smaller, the aspect kept, centred (187 x 150)", f.w == 187 && f.h == 150 && f.x == 6 && f.y == 0);
  f = card_fit(374, 300, 374, 100, 0);
  CHECK("too high only: 124 x 100", f.h == 100 && f.w == 124 && f.x == 125 && f.y == 0);
  f = card_fit(374, 300, 100, 480, 0);
  CHECK("too wide only: 100 x 80", f.w == 100 && f.h == 80 && f.x == 0 && f.y == 200);
  f = card_fit(374, 300, 0, 0, 0);
  CHECK("a layer of nothing: nothing", !f.w);
  f = card_fit(374, 300, 640, 480, 12);
  CHECK("the card is always inside the layer", f.x >= 0 && f.y >= 0 && f.x + f.w <= 640 && f.y + f.h <= 480);
  dim_rect v = card_visible(640, 480);
  CHECK("what the display shows of a 640 x 480 layer: 96, 16, 448 x 352", v.x == 96 && v.y == 16 && v.w == 448 && v.h == 352);
  f = card_fit(748, 588, v.w, v.h, 0);
  CHECK("the map fills what can be seen", f.w >= 446 && f.h >= 351 && f.x <= 1 && f.y <= 1);
}

static void render(void)
{
  enum { W = 8, H = 8 };
  u8 y[4 * 4], u[2 * 2], v[2 * 2];
  u32 out[W * H];
  card_src s = { y, u, v, 4, 2, 4, 4 };
  dim_rect to = { 2, 3, 4, 4 };
  for (int i = 0; i < 16; i++) y[i] = 235;
  for (int i = 0; i < 4; i++) u[i] = v[i] = 128;
  for (int i = 0; i < 4; i++) y[i] = 16;               /* the first row is black */
  y[15] = 81; u[3] = 90; v[3] = 240;                   /* the last dot, with the last pair of colours, is red */
  card_render(out, W, H, &to, &s);
  CHECK("rendered 1:1: black round it", out[0] == 0xFF000000u && out[W * H - 1] == 0xFF000000u && out[3 * W + 1] == 0xFF000000u && out[3 * W + 6] == 0xFF000000u);
  CHECK("rendered 1:1: its first row is black, the second white", out[3 * W + 2] == 0xFF000000u && out[4 * W + 2] == 0xFFFFFFFFu && out[4 * W + 5] == 0xFFFFFFFFu);
  CHECK("rendered 1:1: the last dot is red, the one of the other pair of colours is white", out[6 * W + 5] == 0xFFFF0000u && out[6 * W + 3] == 0xFFFFFFFFu);
  CHECK("rendered 1:1: nothing below it", out[7 * W + 2] == 0xFF000000u);
  dim_rect small = { 0, 0, 2, 2 };
  card_render(out, W, H, &small, &s);                  /* four dots of the 4 x 4 picture: rows 1 and 3, columns 1 and 3 */
  CHECK("made smaller: the nearest dots, and only its own place is drawn", out[0] == 0xFFFFFFFFu && out[1] == 0xFFFFFFFFu && out[W + 1] == 0xFFFF0000u && out[2] == 0xFF000000u && out[2 * W] == 0xFF000000u);
  dim_rect bad = { 6, 6, 4, 4 };
  card_render(out, W, H, &bad, &s);
  CHECK("a place that is outside the layer draws nothing", out[6 * W + 6] == 0xFF000000u && out[7 * W + 7] == 0xFF000000u);
}

/* the car's decoder's picture: NV12 in rows of 2048, the phone's picture from a column, the card cut out of it and made into planar colours */
static u8 y_of(int j, int i) { return (u8)(j * 7 + i * 3); }
static u8 u_of(int j, int k) { return (u8)(j * 5 + k + 1); }
static u8 v_of(int j, int k) { return (u8)(j * 11 + k * 2 + 3); }
static void nv12(void)
{
  enum { PITCH = 2048, ROWS = 864 };
  u8 *pic = malloc((size_t)PITCH * ROWS * 3 / 2), *out = malloc(8 * 6 * 3 / 2 + 16), *big = malloc((size_t)748 * 588 * 3 / 2 + 16);
  u8 *uv = pic + (size_t)PITCH * ROWS;
  for (int j = 0; j < ROWS; j++) for (int i = 0; i < PITCH; i++) pic[j * PITCH + i] = y_of(j, i);
  for (int j = 0; j < ROWS / 2; j++) for (int k = 0; k < PITCH / 2; k++) { uv[j * PITCH + 2 * k] = u_of(j, k); uv[j * PITCH + 2 * k + 1] = v_of(j, k); }
  dim_rect c = { 2, 4, 8, 6 };
  int right = 1;
  memset(out, 0xEE, 8 * 6 * 3 / 2 + 16);
  CHECK("NV12: a crop of 8 x 6 at 2,4 of a picture that starts at column 6 is done", card_nv12(out, pic, uv, PITCH, 6, &c, memcpy));
  for (int j = 0; j < 6; j++) for (int i = 0; i < 8; i++) right &= out[j * 8 + i] == y_of(4 + j, 6 + 2 + i);
  CHECK("NV12: the brightness is the rows 4 to 9, the columns 8 to 15 of the buffer", right);
  right = 1;
  for (int j = 0; j < 3; j++) for (int k = 0; k < 4; k++) right &= out[48 + j * 4 + k] == u_of(2 + j, (6 + 2) / 2 + k) && out[48 + 12 + j * 4 + k] == v_of(2 + j, (6 + 2) / 2 + k);
  CHECK("NV12: U then V, each 4 x 3, from the pairs in rows 2 to 4 of the colours, as many columns in", right);
  CHECK("NV12: nothing is written beyond w x h x 3 / 2", out[72] == 0xEE && out[87] == 0xEE);
  dim_rect odd = { 1, 4, 8, 6 }, wide = { 2, 4, 8, 6 };
  memset(out, 0xEE, 8 * 6 * 3 / 2);
  CHECK("NV12: an odd crop is refused, and nothing is written", !card_nv12(out, pic, uv, PITCH, 6, &odd, memcpy) && out[0] == 0xEE);
  CHECK("NV12: an odd first column is refused", !card_nv12(out, pic, uv, PITCH, 5, &wide, memcpy) && out[0] == 0xEE);
  CHECK("NV12: a crop that goes beyond the row is refused, one that ends in the last column is not", !card_nv12(out, pic, uv, PITCH, PITCH - 9, &wide, memcpy) && card_nv12(out, pic, uv, PITCH, PITCH - 10, &wide, memcpy));
  CHECK("NV12: a crop wider than one row of colours can be is refused", !card_nv12(big, pic, uv, 4096, 0, &(dim_rect){ 0, 0, 2050, 2 }, memcpy));
  dim_rect card = card_crop(748, 856);
  CHECK("NV12: the card of the phone's picture is 748 x 588 at 0,40", card_nv12(big, pic, uv, PITCH, 0, &card, memcpy));
  CHECK("NV12: its first and last dot of brightness, and its last colours", big[0] == y_of(40, 0) && big[748 * 588 - 1] == y_of(40 + 587, 747) && big[748 * 588 + 374 * 294 - 1] == u_of(20 + 293, 373) && big[748 * 588 + 374 * 294 * 2 - 1] == v_of(20 + 293, 373));
  free(pic); free(out); free(big);
}

/* the picture's address of the car's decoder: only a 16-aligned one that has all of what is read in RAM is taken (display.c asks in_window with the RAM's bounds) */
static void nv12_place(void)
{
  const u32 lo = 0x40000000u, hi = 0xC0000000u, bytes = 2048u * 896 * 3 / 2;
  CHECK("an address in RAM, 16-aligned, with all the rows in RAM, is taken", in_window(0x90000000u, bytes, lo, hi) && in_window(hi - bytes, bytes, lo, hi));
  CHECK("one that is a virtual address of the program (below RAM), or registers, is not", !in_window(0x30000000u, bytes, lo, hi) && !in_window(0xFF000000u, bytes, lo, hi) && !in_window(0, bytes, lo, hi));
  CHECK("one with its last row beyond RAM is not, nor one that is not 16-aligned", !in_window(hi - bytes + 16, bytes, lo, hi) && !in_window(0x90000008u, bytes, lo, hi));
}

/* ---- the card from the renderer's own RGB picture (run 5: layer 4, 748 x 856 at 10,56, three pictures of 768 x 1024 x 4 bytes) ---- */
enum { MWR = 768, PITCH32 = 3072, ROWS = 1024 };
static u32 dot_of(int x, int y) { return 0xFF000000u | (u32)((x * 3 + y) & 255) << 16 | (u32)((x + y * 5) & 255) << 8 | (u32)((x * 7 + y * 2) & 255); }      /* 0xXXRRGGBB */
static vplane video_plane(int n, int x, int y, int w, int h) { vplane v = { n, x, y, w, h, 0x4001, 2, MWR, 0, 0, { 0x7AD00000u, 0x7AA00000u, 0x7A700000u } }; return v; }

static void video_find(void)
{
  const char *why;
  vplane v[4] = { video_plane(5, 0, 0, 768, 1024), video_plane(4, 10, 56, 748, 856), video_plane(1, 0, 0, 768, 1024), video_plane(2, 0, 0, 640, 480) };
  CHECK("the layer with CarPlay's place and size is picked (layer 4 of run 5)", video_pick(v, 4, 10, 56, 748, 856, &why) == 1);
  v[1].x = 12;
  CHECK("one that is not in the same place, but is 748 wide and is not layer 1 or 5, is taken", video_pick(v, 4, 10, 56, 748, 856, &why) == 1 && strstr(why, "as wide"));
  v[1].n = 5; v[1].w = 748;
  CHECK("layers 1 and 5 are never taken by width alone", video_pick(v, 4, 10, 56, 748, 856, &why) == -1);
  CHECK("nothing like it: none, and why", video_pick(v, 0, 10, 56, 748, 856, &why) == -1 && strstr(why, "no layer"));
  v[1].n = 4; v[1].x = 10; v[0].x = 10; v[0].y = 56; v[0].w = 748; v[0].h = 856;
  CHECK("the first of the exact ones wins", video_pick(v, 4, 10, 56, 748, 856, &why) == 0);
}

static void video_buffers(void)
{
  const u32 dsa[3] = { 0x7AD00000u, 0x7AA00000u, 0x7A700000u }, none[3] = { 0, 0, 0 }, only1[3] = { 0, 0x7AA00000u, 0 };
  const char *how;
  CHECK("DSSR bit n + 15 clear: DSA0R is the one on show", video_shown(dsa, 0, 4, &how) == 0 && strstr(how, "DSA0R"));
  CHECK("DSSR bit 19 set for layer 4: DSA1R", video_shown(dsa, 1u << 19, 4, &how) == 1);
  CHECK("another layer's bit does not count", video_shown(dsa, 1u << 17, 4, &how) == 0 && video_shown(dsa, 0xFFFFFFFFu & ~(1u << 19), 4, &how) == 0);
  CHECK("no address: none; only DSA1R: that one", video_shown(dsa, 0, 4, &how) == 0 && video_shown(none, 0, 4, &how) == -1 && video_shown(only1, 0, 4, &how) == 1);
  CHECK("its bit set but DSA1R not set: DSA0R", video_shown((u32[3]){ 0x7AD00000u, 0, 0 }, 1u << 19, 4, &how) == 0);
  const u32 ram_lo = 0x40000000u, ram_hi = 0xC0000000u, win_lo = 0x7B100000u, win_hi = 0x7F300000u, bytes = (u32)PITCH32 * ROWS;
  CHECK("the three pictures of run 5 may be read", video_buffer_ok(0x7AD00000u, bytes, ram_lo, ram_hi, win_lo, win_hi) && video_buffer_ok(0x7AA00000u, bytes, ram_lo, ram_hi, win_lo, win_hi) && video_buffer_ok(0x7A700000u, bytes, ram_lo, ram_hi, win_lo, win_hi));
  CHECK("one that is inside the display driver's picture window is not, nor one that reaches into it", !video_buffer_ok(win_lo, bytes, ram_lo, ram_hi, win_lo, win_hi) && !video_buffer_ok(0x7C000000u, bytes, ram_lo, ram_hi, win_lo, win_hi) && !video_buffer_ok(win_lo - 0x1000, bytes, ram_lo, ram_hi, win_lo, win_hi) && video_buffer_ok(win_lo - bytes, bytes, ram_lo, ram_hi, win_lo, win_hi) && video_buffer_ok(win_hi, bytes, ram_lo, ram_hi, win_lo, win_hi));
  CHECK("below RAM, registers, not 16-aligned, address 0, or with the end beyond RAM: not", !video_buffer_ok(0x30000000u, bytes, ram_lo, ram_hi, win_lo, win_hi) && !video_buffer_ok(0xFF000000u, bytes, ram_lo, ram_hi, win_lo, win_hi) && !video_buffer_ok(0x7AD00008u, bytes, ram_lo, ram_hi, win_lo, win_hi) && !video_buffer_ok(0, bytes, ram_lo, ram_hi, win_lo, win_hi) && !video_buffer_ok(ram_hi - 0x1000, bytes, ram_lo, ram_hi, win_lo, win_hi));
}

static u8 *picture32(void)
{
  u8 *pic = malloc((size_t)PITCH32 * ROWS);
  for (int j = 0; j < ROWS; j++) for (int i = 0; i < PITCH32 / 4; i++) { u32 d = dot_of(i, j); memcpy(pic + (size_t)j * PITCH32 + (size_t)i * 4, &d, 4); }
  return pic;
}

static void rgb(void)
{
  vplane v = video_plane(4, 10, 56, 748, 856);
  rgb_layout l = rgb_layout_of(&v, 4), l2 = rgb_layout_of(&v, 2);
  CHECK("32-bit layout of run 5: rows of 3072 bytes (MWR 768 dots), starts at 0; shifts 16, 8, 0", l.bpp == 4 && l.pitch == PITCH32 && l.start == 0 && l.rs == 16 && l.gs == 8 && l.bs == 0);
  CHECK("16-bit layout: rows of 1536 bytes, RGB565", l2.bpp == 2 && l2.pitch == 1536 && l2.rs == 11 && l2.gs == 5 && l2.bs == 0);
  v.spx = 3; v.spy = 4;
  l = rgb_layout_of(&v, 4); l2 = rgb_layout_of(&v, 2);
  CHECK("a source offset: 32 bits count SPYR double (2 rows down for 4), 16 bits do not", l.start == 2u * PITCH32 + 12 && l2.start == 4u * 1536 + 6);
  v.mwr = 0; CHECK("MWR 0 is not sane", rgb_layout_of(&v, 4).pitch == 0);
  v = video_plane(4, 10, 56, 748, 856); v.spy = 9000; CHECK("a source offset that is not sane is refused", rgb_layout_of(&v, 4).pitch == 0);

  v = video_plane(4, 10, 56, 748, 856);
  l = rgb_layout_of(&v, 4);
  u8 *pic = picture32(), *card = malloc((size_t)748 * 588 * 4);
  dim_rect c = card_crop(748, 856);
  CHECK("the card is copied: 748 x 588 from 0,40 of a 3072-byte-row picture", card_rgb(card, pic, (u32)PITCH32 * ROWS, &l, &c, memcpy));
  u32 first, last, mid;
  memcpy(&first, card, 4); memcpy(&last, card + (size_t)748 * 588 * 4 - 4, 4); memcpy(&mid, card + ((size_t)300 * 748 + 400) * 4, 4);
  CHECK("its first dot is the picture's (0, 40), the last (747, 627), one in the middle (400, 340)", first == dot_of(0, 40) && last == dot_of(747, 627) && mid == dot_of(400, 340));
  CHECK("a picture that is too short for the rows is refused, and nothing is copied", !card_rgb(card, pic, (u32)PITCH32 * 600, &l, &c, memcpy) && card_rgb(card, pic, (u32)PITCH32 * 628, &l, &c, memcpy));
  v.spx = 8; l = rgb_layout_of(&v, 4);
  CHECK("a card that begins 8 dots in still fits the row (8 + 748 of 768 dots)", card_rgb(card, pic, (u32)PITCH32 * ROWS, &l, &c, memcpy));
  v.spx = 30; l = rgb_layout_of(&v, 4);
  CHECK("... and one that begins so far in that its row goes past the picture's row (30 + 748 of 768) is not", !card_rgb(card, pic, (u32)PITCH32 * ROWS, &l, &c, memcpy));
  v = video_plane(4, 10, 56, 748, 856); v.spx = 4; v.spy = 2; l = rgb_layout_of(&v, 4);
  dim_rect small = { 2, 4, 6, 3 };
  CHECK("an offset moves the card: 4 dots, 1 row (SPYR 2) in", card_rgb(card, pic, (u32)PITCH32 * ROWS, &l, &small, memcpy));
  memcpy(&first, card, 4); memcpy(&last, card + (size_t)(6 * 3 - 1) * 4, 4);
  CHECK("... its first dot is (2 + 4, 4 + 1), its last (11, 7)", first == dot_of(6, 5) && last == dot_of(6 + 5, 5 + 2));

  /* scaling */
  enum { W = 12, H = 10 };
  u32 out[W * H];
  u8 src[4 * 4 * 4];
  rgb_layout q = { 4, 16, 0, 16, 8, 0 };
  for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { u32 d = i < 2 ? 0xFFFF0000u : 0xFF0000FFu; if (j >= 2) d = i < 2 ? 0xFF00FF00u : 0xFFFFFFFFu; memcpy(src + (j * 4 + i) * 4, &d, 4); }
  dim_rect to = { 2, 3, 4, 4 };
  card_render_rgb(out, W, H, &to, src, 4, 4, &q);
  CHECK("rendered 1:1: red, blue, green, white, in their places, black round it", out[3 * W + 2] == 0xFFFF0000u && out[3 * W + 5] == 0xFF0000FFu && out[6 * W + 2] == 0xFF00FF00u && out[6 * W + 5] == 0xFFFFFFFFu && out[0] == 0xFF000000u && out[2 * W + 2] == 0xFF000000u && out[7 * W + 2] == 0xFF000000u && out[3 * W + 6] == 0xFF000000u);
  dim_rect two = { 1, 1, 2, 2 };
  card_render_rgb(out, W, H, &two, src, 4, 4, &q);
  CHECK("made half as small: each dot is the mean of 2 x 2 (here whole colours)", out[1 * W + 1] == 0xFFFF0000u && out[1 * W + 2] == 0xFF0000FFu && out[2 * W + 1] == 0xFF00FF00u && out[2 * W + 2] == 0xFFFFFFFFu);
  u32 mix[4] = { 0xFF000000u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFF000000u };
  u8 chess[16];
  memcpy(chess, mix, 16);
  rgb_layout q1 = { 4, 8, 0, 16, 8, 0 };
  dim_rect one = { 0, 0, 1, 1 };
  card_render_rgb(out, W, H, &one, chess, 2, 2, &q1);
  CHECK("a chessboard made one dot is mid grey, not black or white (a mean, not the nearest dot)", out[0] == 0xFF808080u);
  u8 row[3 * 4]; u32 r3[3] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u };
  memcpy(row, r3, 12);
  rgb_layout q3 = { 4, 12, 0, 16, 8, 0 };
  dim_rect fit = { 0, 0, 5, 1 };
  card_render_rgb(out, W, H, &fit, row, 3, 1, &q3);
  CHECK("larger: the nearest dots to the middle of each, every one drawn (5 from 3: B B G R R)", out[0] == 0xFF0000FFu && out[1] == 0xFF0000FFu && out[2] == 0xFF00FF00u && out[3] == 0xFFFF0000u && out[4] == 0xFFFF0000u && out[5] == 0xFF000000u);
  dim_rect bad = { 10, 8, 4, 4 };
  card_render_rgb(out, W, H, &bad, src, 4, 4, &q);
  CHECK("a place that is outside the layer draws nothing", out[9 * W + 11] == 0xFF000000u && out[8 * W + 10] == 0xFF000000u);

  /* the whole card, as it is made: 748 x 588 into the 448 x 352 that can be seen of a 640 x 480 layer */
  u32 *layer = malloc(640 * 480 * 4);
  dim_rect seen = card_visible(640, 480), fitted = card_fit(748, 588, seen.w, seen.h, 0);
  fitted.x += seen.x; fitted.y += seen.y;
  card_render_rgb(layer, 640, 480, &fitted, card, 748, 588, &(rgb_layout){ 4, 748 * 4, 0, 16, 8, 0 });
  CHECK("the whole card fills what can be seen, black round it", fitted.w >= 446 && fitted.h >= 351 && layer[0] == 0xFF000000u && layer[(fitted.y - 1) * 640 + fitted.x + 10] == 0xFF000000u && layer[(fitted.y + fitted.h) * 640 + fitted.x + 10] == 0xFF000000u && layer[(fitted.y + 10) * 640 + fitted.x + 10] != 0xFF000000u);
  free(layer);
  free(pic); free(card);

  /* 16 bits a dot */
  u16 p16[8 * 8];
  for (int i = 0; i < 64; i++) p16[i] = (u16)(i < 32 ? 0xF800 : 0x001F);                      /* the upper half red, the lower blue */
  rgb_layout s16 = { 2, 16, 0, 11, 5, 0 };
  u8 *card16 = malloc(8 * 8 * 2);
  dim_rect all = { 0, 0, 8, 8 };
  CHECK("16-bit: the card is copied", card_rgb(card16, (u8 *)p16, sizeof p16, &s16, &all, memcpy) && !memcmp(card16, p16, sizeof p16));
  card_render_rgb(out, W, H, &(dim_rect){ 0, 0, 4, 4 }, card16, 8, 8, &s16);
  CHECK("16-bit: red and blue at full strength (RGB565 expanded: 31 -> 255)", out[0] == 0xFFFF0000u && out[3 * W] == 0xFF0000FFu && out[3 * W + 3] == 0xFF0000FFu);
  p16[0] = 0x07E0; p16[1] = 0xFFFF; p16[8] = 0x0000; p16[9] = 0x07E0;
  card_render_rgb(out, W, H, &(dim_rect){ 0, 0, 4, 4 }, (u8 *)p16, 8, 8, &s16);
  CHECK("16-bit: the mean of 2 x 2 (green, white, black, green) is 0x40, 0xBF, 0x40", out[0] == 0xFF40BF40u);
  free(card16);
}

static void stats(void)
{
  rgb_layout l = { 4, 64 * 4, 0, 16, 8, 0 }, l2 = { 2, 64 * 2, 0, 11, 5, 0 };
  u32 pic[64 * 64];
  u16 p16[64 * 64];
  rgb_stats s;
  for (int j = 0; j < 64; j++) for (int i = 0; i < 64; i++) pic[j * 64 + i] = 0xFF000000u | (u32)(200 + j / 8) << 16 | (u32)(100 + i / 8) << 8 | 50;
  rgb_stats_of(&s, (u8 *)pic, 64, 64, &l);
  CHECK("a smooth picture: the averages are the colours (R 203, G 103, B 50), the X byte is the same everywhere, nothing rough", s.r >= 202 && s.r <= 204 && s.g >= 102 && s.g <= 104 && s.b == 50 && s.same == 100 && s.rough < 5 && rgb_plausible(&s));
  srand(7);
  for (int i = 0; i < 64 * 64; i++) pic[i] = (u32)rand() ^ (u32)rand() << 15 ^ (u32)rand() << 24;
  rgb_stats_of(&s, (u8 *)pic, 64, 64, &l);
  CHECK("noise: the X byte is all over the place, dots differ by about 85, it does not look like a picture", s.same < 20 && s.rough > 60 && !rgb_plausible(&s));
  for (int i = 0; i < 64 * 64; i++) pic[i] = (pic[i] | 0xFF000000u) & 0xFFFFFFFFu;
  rgb_stats_of(&s, (u8 *)pic, 64, 64, &l);
  CHECK("noise with an X byte that is always the same: still rough, still not a picture", s.same == 100 && s.rough > 60 && !rgb_plausible(&s));
  for (int i = 0; i < 64 * 64; i++) pic[i] = 0xFF000000u | (u32)(i % 2 ? 0x30 : 0x31) << 16 | 0x4040;
  for (int i = 0; i < 64 * 64; i += 3) pic[i] = (pic[i] & 0x00FFFFFFu) | (u32)(i & 255) << 24;
  rgb_stats_of(&s, (u8 *)pic, 64, 64, &l);
  CHECK("smooth colours but an X byte that varies: the 32-bit reading is not taken", s.same < 75 && !rgb_plausible(&s));
  for (int i = 0; i < 64 * 64; i++) p16[i] = (u16)(0x4208 + (i / 64) / 8);
  rgb_stats_of(&s, (u8 *)p16, 64, 64, &l2);
  CHECK("16-bit: no X byte (100 of 100), a smooth picture is one", s.same == 100 && rgb_plausible(&s) && s.rough < 5);
  rgb_stats_of(&s, (u8 *)p16, 1, 1, &l2);
  CHECK("a card of one dot has no statistics, and is not a picture", !s.same && !rgb_plausible(&s));
}

int main(void)
{
  colours(); chips(); layers(); card(); render(); nv12(); nv12_place(); video_find(); video_buffers(); rgb(); stats();
  printf("%s\n", failed ? "FAILED" : "all ok");
  return failed;
}
