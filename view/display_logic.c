/* display_logic.c - see display_logic.h. Nothing here touches the unit. From Zephyre195's display.c (GPL 2.0) for the 3.2; the 3.0's chip from
 * openihu-xc90/re/dim30/display-map.md. */
#include "display_logic.h"

static const du_chip CHIPS[] = {
  { "R-Car H2 (IHU 3.2)", 0x45, 0xFEB00000, 0x70000,
    0xE6150000, 0x1C4, 0, { 1u << 24, 1u << 23, 1u << 22 }, 3,
    { 0x00000, 0x30000, 0x40000 }, { 0x00000, 0x00000, 0x40000 }, { 0x00008, 0x00008, 0x40008 }, { 0x11020, 0x11024, 0x51020 },
    0x40000000, 0xC0000000, 1, 12 },
  /* one clock bit for both outputs (MSTPSR1 bit 3); the window is the one the unit's own driver says (DTD1: 0x80000058), checked again by display.c; top_div:
   * a line of the display's own is not known there */
  { "R-Car H1 (IHU 3.0)", 0x3B, 0xFFF80000, 0x40000,
    0xFFC80000, 0x044, 0x034, { 1u << 3, 1u << 3, 0 }, 2,
    { 0x00000, 0x30000, 0 }, { 0, 0, 0 }, { 0x00008, 0x30008, 0 }, { 0x11020, 0x11024, 0 },
    0x7B100000, 0x7F300000, 0, 0 },
};

const du_chip *du_chip_for(u32 prr)
{
  for (unsigned i = 0; i < sizeof CHIPS / sizeof CHIPS[0]; i++) if (CHIPS[i].prr_id == (prr >> 8 & 255)) return &CHIPS[i];
  return 0;
}

int du_size_class(int w, int h)
{
  if ((w == 768 && h == 1024) || (w == 1024 && h == 768)) return DU_MIDDLE;
  if ((w == 640 && h == 480) || (w == 960 && h == 540)) return DU_DRIVER;
  return DU_OTHER;
}

int in_window(u32 at, u32 bytes, u32 lo, u32 hi)
{
  return !(at & 15) && bytes && bytes <= MOST_BYTES && at >= lo && at < hi && bytes <= hi - at;
}

int plane_kind(u32 mode, u32 format, int strict)
{
  u32 edf = format & 7;
  if (strict && edf > 1) return NOT_DRAWN;             /* 24 bits and 18 bits a dot are not drawn on a 3.0 */
  if (edf >= 1 && edf <= 3) return ARGB8888;
  return (mode & 3) == 1 ? RGB565 : (mode & 3) == 2 ? ARGB1555 : NOT_DRAWN;
}

void plane_geometry(plane_geo *g, const plane_regs *r, int strict)
{
  int deep;
  memset(g, 0, sizeof *g);
  g->w = (int)r->dsx; g->h = (int)r->dsy;
  g->kind = plane_kind(r->mode, r->format, strict);
  deep = g->kind == ARGB8888;
  g->at = r->dsa0 & ~15u; g->also = r->dsa1 & ~15u;
  g->stride = r->mwr * (deep ? 4 : 2);                 /* the register counts dots */
  if (g->w < 1 || g->w > 2048 || g->h < 1 || g->h > 2048 || g->stride > 16384 || r->spx > 4096 || r->spy > 8192) return;
  g->start = (deep ? r->spy / 2 : r->spy) * g->stride + r->spx * (deep ? 4 : 2);      /* a 32-bit layer counts its first row double */
  g->bytes = g->start + g->stride * (u32)(g->h - 1) + (u32)g->w * (deep ? 4 : 2);      /* not a byte more: what comes after is not the picture's */
}

const char *plane_why(int pa)
{
  static const char *const text[] = { "can be drawn", "the middle screen", "not on the driver display", "format not known", "size not sane", "row not sane", "not in the picture memory" };
  return pa >= 0 && pa <= PA_RANGE ? text[pa] : "?";
}

int plane_accept(const plane_geo *g, int out_class, int out_w, int out_h, u32 lo, u32 hi, int driver_only)
{
  int bpp = g->kind == ARGB8888 ? 4 : 2;
  if (out_class == DU_MIDDLE || du_size_class(g->w, g->h) == DU_MIDDLE) return PA_MIDDLE;      /* never, whatever its output is said to be */
  if (driver_only && out_class != DU_DRIVER) return PA_ROLE;
  if (!g->kind) return PA_FORMAT;
  if (g->w < 1 || g->h < 1 || g->w > 2048 || g->h > 2048 || (driver_only && (g->w > out_w || g->h > out_h))) return PA_SIZE;
  if (g->stride < (u32)g->w * (u32)bpp || g->stride > 16384 || g->stride & 15) return PA_STRIDE;
  if (!g->bytes) return PA_SIZE;                       /* the numbers of the source offset were not sane */
  if (!in_window(g->at, g->bytes, lo, hi)) return PA_RANGE;
  return PA_OK;
}

/* ---- the card ---- */

/* What goes to the driver display: the map of the 748 x 856 picture as wide as it is, 4:3 like the driver display (640 x 480), from below the top
 * edge to above the dock (photo of run 7: the dock is the lowest 90 rows). Scaled down to fill the display, like the bars at the start.
 * SHORTCUT: one place for every map app; a row for each if they differ. */
static const dim_rect CARD = { 0, 40, 748, 588 };      /* 448:352, the shape of what can be seen of the layer (below) */

/* What can be seen of a 640 x 480 layer between the gauges and below the top line of the driver display: measured by Zephyre195 on a photo of
 * the test colours (12.3" display): 463 of the 640 dots at the narrowest place. Run 8 (3.0, the same display): a map that filled the layer was
 * seen only in its middle. Other sizes: the same parts of them. */
dim_rect card_visible(int plane_w, int plane_h)
{
  dim_rect r = { 96 * plane_w / 640, 16 * plane_h / 480, 448 * plane_w / 640, 352 * plane_h / 480 };
  return r;
}

dim_rect card_crop(int picture_w, int picture_h)
{
  dim_rect r = { CARD.x * picture_w / CARD_PICTURE_W, CARD.y * picture_h / CARD_PICTURE_H, CARD.w * picture_w / CARD_PICTURE_W, CARD.h * picture_h / CARD_PICTURE_H };
  r.x &= ~1; r.y &= ~1; r.w &= ~1; r.h &= ~1;          /* whole pairs of dots: the colours are given to two by two */
  if (picture_w < 2 || picture_h < 2 || r.x + r.w > picture_w || r.y + r.h > picture_h || r.w < 2 || r.h < 2) { dim_rect none = { 0, 0, 0, 0 }; return none; }
  return r;
}

dim_rect card_fit(int w, int h, int plane_w, int plane_h, int top_div)
{
  int top = top_div > 0 ? plane_h / top_div : 0, room_h = plane_h - top;
  dim_rect r = { 0, 0, w, h };
  if (w < 1 || h < 1 || plane_w < 1 || room_h < 1) { dim_rect none = { 0, 0, 0, 0 }; return none; }
  if (w > plane_w || h > room_h) {                     /* not larger than it is: what fits stays as it is */
    if (w * room_h > h * plane_w) { r.w = plane_w; r.h = h * plane_w / w; }
    else { r.h = room_h; r.w = w * room_h / h; }
    if (r.w < 1) r.w = 1;
    if (r.h < 1) r.h = 1;
  }
  r.x = (plane_w - r.w) / 2;
  r.y = top + (room_h - r.h) / 2;
  return r;
}

int card_nv12(u8 *out, const u8 *y, const u8 *uv, int pitch, int col, const dim_rect *c, void *(*copy)(void *, const void *, size_t))
{
  static u8 pairs[2048];                               /* one row of colours; one thread draws */
  if (!out || !y || !uv || !copy || col < 0 || c->x < 0 || c->y < 0 || c->w < 2 || c->h < 2 || ((c->x | c->y | c->w | c->h | col) & 1) || c->w > (int)sizeof pairs || pitch < 2 || col + c->x + c->w > pitch) return 0;
  u8 *u = out + c->w * c->h, *v = u + c->w / 2 * (c->h / 2);
  for (int j = 0; j < c->h; j++) copy(out + j * c->w, y + (size_t)(c->y + j) * (size_t)pitch + (size_t)(col + c->x), (size_t)c->w);
  for (int j = 0; j < c->h / 2; j++) {
    copy(pairs, uv + (size_t)(c->y / 2 + j) * (size_t)pitch + (size_t)(col + c->x), (size_t)c->w);      /* two bytes for each two dots across: U then V */
    for (int i = 0; i < c->w / 2; i++) { u[j * (c->w / 2) + i] = pairs[2 * i]; v[j * (c->w / 2) + i] = pairs[2 * i + 1]; }
  }
  return 1;
}

static int byte_of(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

void yuv_rgb(int y, int u, int v, int *r, int *g, int *b)      /* BT.601, 16 to 235 */
{
  int l = (y - 16) * 298 + 128;
  u -= 128; v -= 128;
  *r = byte_of((l + 409 * v) >> 8); *g = byte_of((l - 100 * u - 208 * v) >> 8); *b = byte_of((l + 516 * u) >> 8);
}

u32 colour(int kind, int r, int g, int b)
{
  if (kind == RGB565) return (u32)(r >> 3 << 11 | g >> 2 << 5 | b >> 3);
  if (kind == ARGB1555) return 0x8000u | (u32)(r >> 3 << 10 | g >> 3 << 5 | b >> 3);
  return 0xFF000000u | (u32)(r << 16 | g << 8 | b);
}

void card_render(u32 *out, int plane_w, int plane_h, const dim_rect *to, const card_src *s)
{
  static u16 from_x[2048];                             /* SHORTCUT: nearest dot when it is made smaller; a mean of the dots if the card's writing looks rough. One thread draws */
  for (int i = 0; i < plane_w * plane_h; i++) out[i] = 0xFF000000u;
  if (to->w < 1 || to->h < 1 || to->w > 2048 || to->x < 0 || to->y < 0 || to->x + to->w > plane_w || to->y + to->h > plane_h || s->w < 1 || s->h < 1) return;
  for (int i = 0; i < to->w; i++) from_x[i] = (u16)(to->w == s->w ? i : (2 * i + 1) * s->w / (2 * to->w));
  for (int j = 0; j < to->h; j++) {
    int k = to->h == s->h ? j : (2 * j + 1) * s->h / (2 * to->h);
    const u8 *l = s->y + k * s->y_row, *u = s->u + k / 2 * s->uv_row, *v = s->v + k / 2 * s->uv_row;
    u32 *row = out + (to->y + j) * plane_w + to->x;
    for (int i = 0; i < to->w; i++) {
      int x = from_x[i], r, g, b;
      yuv_rgb(l[x], u[x / 2], v[x / 2], &r, &g, &b);
      row[i] = colour(ARGB8888, r, g, b);
    }
  }
}

/* ---- the card from the renderer's own picture (RGB) ---- */

int video_pick(const vplane *v, int count, int x, int y, int w, int h, const char **why)
{
  for (int i = 0; i < count; i++)
    if (v[i].x == x && v[i].y == y && v[i].w == w && v[i].h == h) { *why = "its place and size are CarPlay's"; return i; }
  for (int i = 0; i < count; i++)
    if (v[i].n != 1 && v[i].n != 5 && v[i].w == w) { *why = "no layer has CarPlay's place and size exactly; it is not layer 1 or 5 and is as wide"; return i; }
  *why = "no layer of the middle screen has CarPlay's place, or its width";
  return -1;
}

int video_shown(const u32 dsa[3], u32 dssr, int n, const char **how)
{
  int bit = n >= 1 && n <= 8 ? (int)(dssr >> (n + 15) & 1) : 0;
  if (!dsa[0] && !dsa[1]) { *how = "no picture address"; return -1; }
  if (bit && dsa[1]) { *how = "DSSR says DSA1R"; return 1; }
  if (dsa[0]) { *how = bit ? "DSSR says DSA1R, which is not set: DSA0R" : "DSSR says DSA0R"; return 0; }
  *how = "DSA0R is not set: DSA1R"; return 1;
}

int video_buffer_ok(u32 at, u32 bytes, u32 ram_lo, u32 ram_hi, u32 win_lo, u32 win_hi)
{
  return in_window(at, bytes, ram_lo, ram_hi) && (at + bytes <= win_lo || at >= win_hi);
}

rgb_layout rgb_layout_of(const vplane *v, int bpp)
{
  rgb_layout l = { bpp, 0, 0, 16, 8, 0 };
  if (bpp != 2 && bpp != 4) { l.bpp = 4; return l; }
  if (bpp == 2) { l.rs = 11; l.gs = 5; }
  if (!v->mwr || v->mwr > 4096 || v->spx > 4096 || v->spy > 8192) return l;
  l.pitch = (int)v->mwr * bpp;
  l.start = (bpp == 4 ? v->spy / 2 : v->spy) * (u32)l.pitch + v->spx * (u32)bpp;
  return l;
}

int card_rgb(u8 *out, const u8 *pic, u32 bytes, const rgb_layout *l, const dim_rect *c, void *(*copy)(void *, const void *, size_t))
{
  if (!out || !pic || !copy || l->pitch < 1 || (l->bpp != 2 && l->bpp != 4) || c->x < 0 || c->y < 0 || c->w < 1 || c->h < 1) return 0;
  if ((u64)(l->start % (u32)l->pitch) + (u64)(c->x + c->w) * (u64)l->bpp > (u64)l->pitch) return 0;      /* a row of the card is within a row of the picture */
  if ((u64)l->start + (u64)(c->y + c->h - 1) * (u64)l->pitch + (u64)(c->x + c->w) * (u64)l->bpp > bytes) return 0;
  for (int j = 0; j < c->h; j++)
    copy(out + (size_t)j * (size_t)c->w * (size_t)l->bpp, pic + (size_t)l->start + (size_t)(c->y + j) * (size_t)l->pitch + (size_t)c->x * (size_t)l->bpp, (size_t)c->w * (size_t)l->bpp);
  return 1;
}

static int dist(int a, int b) { return a < b ? b - a : a - b; }

static void dot_rgb(const u8 *p, const rgb_layout *l, int *r, int *g, int *b)
{
  if (l->bpp == 2) {
    u32 v = (u32)p[0] | (u32)p[1] << 8, r5 = v >> 11 & 31, g6 = v >> 5 & 63, b5 = v & 31;
    *r = (int)(r5 << 3 | r5 >> 2); *g = (int)(g6 << 2 | g6 >> 4); *b = (int)(b5 << 3 | b5 >> 2);
  } else {
    u32 v = (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
    *r = (int)(v >> l->rs & 255); *g = (int)(v >> l->gs & 255); *b = (int)(v >> l->bs & 255);
  }
}

/* the source dots that dot i of n covers, out of m: [*lo, *hi). Smaller: all of them; larger: the one that is nearest to its middle */
static void span(int i, int n, int m, int *lo, int *hi)
{
  if (n > m) { *lo = (2 * i + 1) * m / (2 * n); *hi = *lo + 1; return; }
  *lo = i * m / n; *hi = (i + 1) * m / n;
}

void card_render_rgb(u32 *out, int plane_w, int plane_h, const dim_rect *to, const u8 *src, int w, int h, const rgb_layout *l)
{
  static u16 lo_x[2048], hi_x[2048];                   /* one thread draws */
  for (int i = 0; i < plane_w * plane_h; i++) out[i] = 0xFF000000u;
  if (to->w < 1 || to->h < 1 || to->w > 2048 || to->x < 0 || to->y < 0 || to->x + to->w > plane_w || to->y + to->h > plane_h || w < 1 || h < 1 || w > 4096 || (l->bpp != 2 && l->bpp != 4)) return;
  for (int i = 0; i < to->w; i++) { int a, b; span(i, to->w, w, &a, &b); lo_x[i] = (u16)a; hi_x[i] = (u16)b; }
  for (int j = 0; j < to->h; j++) {
    int y0, y1;
    u32 *row = out + (to->y + j) * plane_w + to->x;
    span(j, to->h, h, &y0, &y1);
    for (int i = 0; i < to->w; i++) {
      int r, g, b;
      u32 sr = 0, sg = 0, sb = 0, n = (u32)(y1 - y0) * (u32)(hi_x[i] - lo_x[i]);
      for (int y = y0; y < y1; y++)
        for (int x = lo_x[i]; x < hi_x[i]; x++) { dot_rgb(src + ((size_t)y * (size_t)w + (size_t)x) * (size_t)l->bpp, l, &r, &g, &b); sr += (u32)r; sg += (u32)g; sb += (u32)b; }
      row[i] = colour(ARGB8888, (int)((sr + n / 2) / n), (int)((sg + n / 2) / n), (int)((sb + n / 2) / n));
    }
  }
}

void rgb_stats_of(rgb_stats *s, const u8 *src, int w, int h, const rgb_layout *l)
{
  u32 sr = 0, sg = 0, sb = 0, diff = 0, n = 0, seen[256] = { 0 }, most = 0;
  memset(s, 0, sizeof *s);
  if (w < 2 || h < 1 || (l->bpp != 2 && l->bpp != 4)) return;
  for (int j = 0; j < h; j += 4)
    for (int i = 0; i + 1 < w; i += 4) {
      const u8 *p = src + ((size_t)j * (size_t)w + (size_t)i) * (size_t)l->bpp;
      int r, g, b, r2, g2, b2;
      dot_rgb(p, l, &r, &g, &b); dot_rgb(p + l->bpp, l, &r2, &g2, &b2);
      sr += (u32)r; sg += (u32)g; sb += (u32)b;
      diff += (u32)(dist(r, r2) + dist(g, g2) + dist(b, b2));
      if (l->bpp == 4) seen[p[3]]++;
      n++;
    }
  if (!n) return;
  for (int k = 0; k < 256; k++) if (seen[k] > most) most = seen[k];
  s->r = (int)(sr / n); s->g = (int)(sg / n); s->b = (int)(sb / n);
  s->rough = (int)(diff / (3 * n));
  s->same = l->bpp == 4 ? (int)(most * 100 / n) : 100;
}

int rgb_plausible(const rgb_stats *s)
{
  return s->same >= 75 && s->rough < 60;
}
