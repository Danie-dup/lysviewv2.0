/* display.c - the driver display: the next turn of the iPhone's map, on the screen behind the wheel.
 *
 * Ported from Zephyre195's display.c (GPL 2.0, the same licence), which draws the iPhone's own map on an IHU 3.2, whose display chip is a
 * Renesas R-Car H2. Here the picture is a part of the CarPlay picture the car already decodes (view/video.c), the place where Apple Maps and Google
 * Maps show the next-turn card. An IHU 3.0 has an R-Car H1: other addresses, one clock bit, two outputs (openihu-xc90/re/dim30/display-map.md).
 * display_logic.c has what needs no unit: the chip table, whether a layer may be drawn in, where the card is and how it is turned into colours.
 *
 * The chip is told by PRR, and nothing else is touched if it is not one that is known. The clock of the display unit is looked at before anything of it
 * is read, and again before every look. Each output is told by its size: 768 x 1024 is the middle screen and is never written; on a 3.0 the one that is
 * 640 x 480 (or 960 x 540) is the driver display, and only a layer of it is drawn in. On both chips the layer is led aside (Zephyre's way, below): it is shown a picture
 * that no one else draws in, and the only registers written are that layer's DSA0R and DSA1R, put back when it ends, and set again if the car sets them anew. Only if there
 * is no memory for that, on a 3.0, the memory of a layer that passes every check (plane_accept) is drawn in, and what was there is put back when it ends.
 *
 *   DIM_PROBE: reads and logs only, once when CarPlay's picture is there and every 30 seconds after: PRR, the clock, the outputs, the layers, what the
 *              unit's own driver (DTD1:) says of them, and whether the layers' addresses change. Nothing is written, nowhere.
 *   DIM_ON:    draws the card, while the iPhone guides a route (carplay_guiding): when it does not, the car's own picture is back, as when it is off. Where that is not known, always.
 *
 * With the car's own decoder (an IHU 3.0, carplay_plane) the picture is not the program's. Run 5 showed that the decoder's own buffer (graph30_picture) is not linear NV12 (it
 * is noise read so), so the card is cut out of what the unit's renderer puts on the middle screen: the layer of that output that has CarPlay's place and size, whose picture
 * is plain RGB. Its address is read from the layer's registers each time, mapped for reading only (each distinct buffer once, through the same library), never written, and
 * only if it is in RAM and not in the picture memory that we draw into. The decoder's own address (NV12) is still looked at and logged by DIM_PROBE. No other change is made for it.
 *
 * Nothing here runs before it is asked for. */
#include "unit.h"
#include "graph30.h"
#include "display_logic.h"

volatile int display_state;                            /* DISPLAY_... */

enum { PRR_PAGE = 0xFF000000, PRR_AT = 0x44 };
enum { MOST_PLANES = 16, MOST_BUFFERS = 12, PICTURE_MS = 200, GUIDE_MS = 500, PROBE_MS = 30000, WATCH_MS = 100, FULL_EVERY = 20, SEEN = 30, AGAIN_MS = 40 };
#define DTD_FB_INFO 0x80000058u                        /* DDI_Get_Fb_Info: out {base, size} of the picture memory */
#define DTD_PLANE 0x80000074u                          /* in: a layer's number 1 to 8; out: DSXR, DSYR, MWR, DSA0R, DSA1R */
#define DTD_REG_READ 0x8000000Cu                       /* DDI_Input_Reg: in: a number in the driver's register table; out: its value. 0x80000004 and 08 WRITE: never used */

static volatile int wanted, running, failed_mode;

/* ---- the memory of the unit, through the library its own video renderer uses; not cached ---- */
static HANDLE memory;
static BOOL (*library)(HANDLE, DWORD, void *, DWORD, void *, DWORD, DWORD *);

static int memory_open(void)
{
  if (memory) return 1;
  HANDLE core = dll_load("coredll.dll");
  HANDLE (*load)(const wchar_t *) = dll_function(core, "LoadKernelLibrary");
  library = dll_function(core, "KernelLibIoControl");
  HANDLE m = load && library ? load(L"PhysicalMemory.dll") : 0;
  if (!m || m == INVALID_HANDLE_VALUE) { LOGE("[layer] the unit's memory cannot be had, error %u", GetLastError()); return 0; }
  memory = m;
  return 1;
}
static u8 *map(u32 at, u32 bytes)
{
  u32 where[2] = { at, bytes }, va = 0;
  if (!library(memory, 1, where, sizeof where, &va, sizeof va, 0) || !va) { LOGE("[layer] %x cannot be had, error %u", at, GetLastError()); return 0; }
  return (u8 *)va;
}
static void unmap(u8 *va)
{
  u32 where[2] = { (u32)va, 0 };
  library(memory, 2, where, sizeof where, 0, 0, 0);
}

/* ---- for second30.c's physical-alias patch path (task-1.3.1.md): the same PhysicalMemory.dll mapping this file already opens to
 * read the renderer's layers, reused instead of reimplemented. Unlike every other use in this file, the caller writes through it. ---- */
u8 *display_phys_map(u32 at, u32 bytes) { return memory_open() ? map(at, bytes) : 0; }
void display_phys_unmap(u8 *va) { unmap(va); }

/* ---- which chip, and is it clocked ---- */
static const du_chip *chip;
static u32 prr, stopped, window_lo, window_hi;         /* window: where a layer's picture may be */
static volatile u8 *du, *cpg;
#define REG(at) (*(volatile u32 *)(du + (at)))

static int identify(void)                              /* 1: a chip that is known. PRR is read and nothing else */
{
  if (!memory_open()) return 0;
  u8 *r = map(PRR_PAGE, 4096);
  if (!r) return 0;
  prr = *(volatile u32 *)(r + PRR_AT);
  unmap(r);
  chip = du_chip_for(prr);
  LOG("[dim] PRR %x: %s", prr, chip ? chip->name : "not a chip that is known: nothing else is touched");
  return chip != 0;
}

static int clock_runs(void)                            /* every look at the display unit is after this: a unit with no clock hangs the bus */
{
  if (!cpg) return 0;
  stopped = *(volatile u32 *)(cpg + chip->mstpsr_off);
  return !(stopped & chip->stop_mask[0]);
}

static int du_open(void)
{
  if (!identify()) return 0;
  if (chip->zephyre && !dll_load("libomxr_core.dll")) { LOG("[dim] a 3.2 chip, but the unit has not the library of a 3.2: not touched"); return 0; }
  if (!cpg && !(cpg = map(chip->cpg_base, 4096))) return 0;
  if (!clock_runs()) { LOG("[dim] clock %x: the display unit has none, and is not read", stopped); return 0; }
  if (!du && !(du = map(chip->du_base, chip->du_bytes))) return 0;
  window_lo = chip->ram_lo; window_hi = chip->ram_hi;
  return 1;
}

/* ---- the unit's own driver, DTD1:. Only the codes that read ---- */
static DWORD dtd_error;
static HANDLE dtd_open(void)
{
  HANDLE h = CreateFileW(L"DTD1:", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
  dtd_error = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
  return h == INVALID_HANDLE_VALUE ? 0 : h;
}
static int dtd_call(HANDLE h, DWORD code, const u32 *in, DWORD in_n, u32 *out, DWORD out_n, DWORD *got)      /* out: zeroed first */
{
  DWORD g = 0;
  memset(out, 0, out_n);
  int ok = DeviceIoControl(h, code, (void *)in, in_n, out, out_n, &g, 0);
  dtd_error = ok ? 0 : GetLastError();
  if (got) *got = g;
  return ok;
}
static int driver_window(u32 *base, u32 *size)         /* 1: the unit's driver says where its picture memory is, and it is sane */
{
  u32 out[16];
  DWORD got = 0;
  HANDLE h = dtd_open();
  if (!h) { LOG("[dim] DTD1: cannot be opened, error %u", dtd_error); return 0; }
  int ok = dtd_call(h, DTD_FB_INFO, 0, 0, out, sizeof out, &got);
  CloseHandle(h);
  *base = out[0]; *size = out[1];
  if (!ok || got < 8) { LOG("[dim] DTD1: the window is not told, error %u", dtd_error); return 0; }
  if (*base < 0x40000000u || *base >= 0xC0000000u || (*base & 4095) || !*size || *size > 0xC0000000u - *base) { LOG("[dim] DTD1: the window %x, %x is not sane", *base, *size); return 0; }
  return 1;
}

/* ---- the display chip ---- */
typedef struct { int out, n, w, h, kind, middle, shown, hidden, why, cls, window; u32 at, also, start, stride, bytes, mode, format; } plane;
static int map_layer;                                  /* the layer that was last seen on the driver display */
static int drivers;                                    /* outputs that have the size of a driver display */

static int planes(plane *p, int tell)
{
  int n = 0;
  drivers = 0;
  for (int out = 0; out < chip->outputs; out++) {
    if (stopped & chip->stop_mask[out]) continue;
    u32 order = REG(chip->order_reg[out]), t = chip->out_off[out], g = chip->group_off[out];
    int hidden = 0;
    if (chip->zephyre && out == 1 && !order) {         /* the car hides its map while it has none to show. Which one it was, or the one that every IHU 3.2 so far has for it */
      /* shortcut: a car with the small driver display has this layer too, unseen; ask the car which display it has if one turns up */
      hidden = map_layer ? map_layer : REG(0x210) == 640 && REG(0x214) == 480 && REG(0x220) != REG(0x224) ? 2 : 0;
      if (hidden) order = (u32)hidden << (hidden - 1) * 4;
    } else if (chip->zephyre && out == 1) for (int i = 0; i < 8; i++) if (order >> (i * 4) & 15) map_layer = (int)(order >> (i * 4) & 15);
    int w = (int)(REG(t + 0x44) - REG(t + 0x40)), h = (int)(REG(t + 0x4C) - REG(t + 0x48)), cls = du_size_class(w, h);
    drivers += cls == DU_DRIVER;
    if (tell) LOG("[screen] output %d: %d x %d, control %x, order %x, %x: %s", out, w, h, REG(t), order, REG(g + 0x18), cls == DU_MIDDLE ? "the middle screen" : cls == DU_DRIVER ? "the size of a driver display" : "another size");
    for (int i = 7; i >= 0 && n < MOST_PLANES; i--) {  /* four bits each: which plane, 0: none. The 3.2: 50001 for the middle screen, 20 for the other */
      int which = (int)(order >> (i * 4) & 15);
      if (which < 1 || which > 8) continue;
      plane q = { .out = out, .n = which, .cls = cls, .hidden = hidden != 0 };
      u32 r = g + (u32)q.n * 0x100;
      plane_regs rg = { REG(r), REG(r + 0x90), REG(r + 4), REG(r + 0x10), REG(r + 0x14), REG(r + 0x30), REG(r + 0x34), REG(r + 0x20), REG(r + 0x24) };
      plane_geo geo;
      plane_geometry(&geo, &rg, !chip->zephyre);
      q.mode = rg.mode; q.format = rg.format; q.w = geo.w; q.h = geo.h; q.at = geo.at; q.stride = geo.stride; q.start = geo.start;
      q.window = in_window(geo.at, geo.bytes, window_lo, window_hi);
      q.shown = (int)(REG(chip->dssr_off[out]) >> (q.n + 15) & 1);      /* DSSR: which of them is on show */
      q.why = plane_accept(&geo, cls, w, h, window_lo, window_hi, !chip->zephyre);
      q.middle = q.why == PA_MIDDLE;
      q.kind = q.why ? NOT_DRAWN : geo.kind;
      q.bytes = q.why ? 0 : geo.bytes;
      q.also = q.why || geo.also == geo.at || !in_window(geo.also, geo.bytes, window_lo, window_hi) ? 0 : geo.also;      /* the second picture: the unit changes from one to the other without a new address */
      if (tell) LOG("[screen]   plane %d: %d x %d at %d,%d from %u,%u, row %u, mode %x, format %x, alpha %x, pictures at %x %x %x, on show %d, in the window %s: %s", q.n, q.w, q.h, REG(r + 0x18), REG(r + 0x1C), rg.spx, rg.spy, q.stride,
                    q.mode, q.format, REG(r + 8), REG(r + 0x20), REG(r + 0x24), REG(r + 0x28), q.shown, q.window ? "yes" : "no", plane_why(q.why));
      p[n++] = q;
    }
  }
  return n;
}

/* ---- drawing over the other screens ---- */
static struct { u32 at, bytes, stamp; u8 *va, *old; } buffer[MOST_BUFFERS];
static int buffers;

/* What a layer is to show is first made ready in memory of our own, and then goes over in one piece: the layer is on show meanwhile, so the
 * shorter that takes the less of a half new picture is seen. When the car changes to its other picture only the second step is done again. */
static u32 *ready;
static u32 ready_dots, ready_number;
static int ready_plane = -1;

/* the card: the part of the picture that was copied last */
static u8 *card_cur, *card_tmp;
static u32 card_room;
static dim_rect card_dim;                              /* w 0: none yet */

/* ---- the car's own decoder: its picture is read where it lies, never written. graph30_picture says where; it is the address of rows of PITCH bytes, NV12 ---- */
#define RAM_LO 0x40000000u                             /* where the unit's RAM is; nothing else is ever mapped for a picture */
#define RAM_HI 0xC0000000u
enum { PITCH = 2048, MOST_PICTURES = 8, MOST_ROWS = 1088, TRIED_MOST = 896 };
/* SHORTCUT: where the colours begin is a guess, not read from the unit: after this many rows of brightness, by the stream's coded height (from its SPS); one that is not here:
 * the height rounded up to 16. The first picture's log says the colours' average if the rows were each of UV_TRY: the one near 128, 128 (grey) is right. A table, to be changed
 * after a car has said. */
static const struct { int coded, rows; } UV_AFTER[] = { { 864, 864 }, { 856, 864 } };
static const int UV_TRY[] = { 856, 864, 880, 896 };
typedef struct { u32 at, bytes; u8 *base, *va; } ram_map;      /* va 0: not mapped, and not asked again */
typedef struct { ram_map e[MOST_PICTURES]; int n, next; } ram_maps;      /* one map for each distinct address: the decoder turns a few buffers */
static ram_maps pic_maps_of, video_maps;               /* the decoder's own NV12 (probe only), and the renderer's RGB */
static int pic_logs;
static u32 video_plane_said;                           /* a number for the layer and its place that was logged; 0: none */
static int video_none_said, video_k = -1, video_k_logs, rgb_bpp, rgb_said, rgb_logs;      /* what of the renderer's picture was logged, once each; rgb_bpp: the dots that looked right (0: not decided) */
static u32 video_rejected;

static int uv_rows(int coded_h)
{
  for (unsigned i = 0; i < sizeof UV_AFTER / sizeof UV_AFTER[0]; i++) if (UV_AFTER[i].coded == coded_h) return UV_AFTER[i].rows;
  return (coded_h + 15) & ~15;
}

static void maps_release(ram_maps *t)
{
  while (t->n) { t->n--; if (t->e[t->n].base) unmap(t->e[t->n].base); }
  memset(t, 0, sizeof *t);
}

static void pictures_release(void)
{
  maps_release(&pic_maps_of); maps_release(&video_maps);
  pic_logs = video_plane_said = video_none_said = video_k_logs = rgb_bpp = rgb_said = rgb_logs = 0;
  video_k = -1; video_rejected = 0;
}

/* the memory of a picture, mapped for reading (one map for each address, kept in t); 0: it is not to be read. Only if all of it is in RAM, 16-aligned, and none of it is in the
 * display driver's picture memory, which is what we draw into. fresh: set to 1 if this address was not mapped before */
static const u8 *ram_read(ram_maps *t, u32 at, u32 bytes, int *fresh)
{
  int i = 0;
  while (i < t->n && (t->e[i].at != at || t->e[i].bytes != bytes)) i++;
  *fresh = i == t->n;
  if (i == t->n) {
    if (t->n < MOST_PICTURES) t->n++;
    else { i = t->next; t->next = (t->next + 1) % MOST_PICTURES; if (t->e[i].base) unmap(t->e[i].base); }
    t->e[i].at = at; t->e[i].bytes = bytes; t->e[i].base = t->e[i].va = 0;
    if (video_buffer_ok(at, bytes, RAM_LO, RAM_HI, window_lo, window_hi)) {      /* the map begins at a page */
      u32 page = at & ~4095u;
      t->e[i].base = map(page, at - page + bytes);
      if (t->e[i].base) t->e[i].va = t->e[i].base + (at - page);
    }
  }
  return t->e[i].va;
}

static const char *range_of(u32 at)
{
  return at >= window_lo && at < window_hi ? "inside the display's picture window" : at >= RAM_LO && at < RAM_HI ? "in RAM, outside the display's picture window"
       : at < RAM_LO ? "below RAM: no physical address, perhaps a virtual one of a process" : "above RAM: registers or nothing";
}

static void average(const u8 *p, int col, int w, int rows, int step_x, int step_y, int pair, int *a, int *b)      /* every step_y-th row, every step_x-th byte; pair: U and V, else one number */
{
  u32 sa = 0, sb = 0, n = 0;
  for (int j = 0; j < rows; j += step_y)
    for (int i = 0; i + pair < w; i += step_x) { const volatile u8 *q = p + (size_t)j * PITCH + (size_t)(col + i); sa += q[0]; sb += pair ? q[1] : 0; n++; }
  *a = n ? (int)(sa / n) : 0; *b = n ? (int)(sb / n) : 0;
}

static void picture_log(u32 at, const g30_picture *g, int rows, const u8 *va)      /* what the picture's address is, and what is in it: so that a wrong guess is seen in the log */
{
  char line[260], bytes[120];
  int o = fmt(line, sizeof line, "[dim] the decoder's picture %u at %x: %s; %dx%d from column %d, the stream %dx%d; equal to the DSA0R or DSA1R of:", g->number, at, range_of(at), g->w, g->h, g->from, g->coded_w, g->coded_h), any = 0;
  if (du && clock_runs()) for (int n = 1; n <= 8; n++) {
    u32 r = chip->group_off[0] + (u32)n * 0x100, a0 = REG(r + 0x20) & ~15u, a1 = REG(r + 0x24) & ~15u;
    if (a0 == at || a1 == at) { o += fmt(line + o, (int)sizeof line - o, " layer %d (%s)", n, a0 == at ? "DSA0R" : "DSA1R"); any = 1; }
  }
  fmt(line + o, (int)sizeof line - o, "%s", any ? "" : " no layer");
  LOG("%s", line);
  if (!va) { LOG("[dim] it is not in RAM, or not 16-aligned, or does not map: not read"); return; }
  const u8 *y = va + g->from, *uv = va + (size_t)PITCH * (size_t)rows;
  int ly, cu, cv, dummy;
  average(va, g->from, g->w, g->h, 8, 8, 0, &ly, &dummy);
  average(va + (size_t)PITCH * (size_t)rows, g->from, g->w, g->h / 2, 16, 4, 1, &cu, &cv);
  LOG("[dim] luma at the picture's start: %s", hex_text(bytes, sizeof bytes, y, 32, 32));
  LOG("[dim] colours at %x (after %d rows of %d bytes, a guess for the stream's %d): %s", at + (u32)PITCH * (u32)rows, rows, PITCH, g->coded_h, hex_text(bytes, sizeof bytes, uv + g->from, 32, 32));
  o = fmt(line, sizeof line, "[dim] averages: luma %d, U %d, V %d. If the colours came after N rows, U V would be:", ly, cu, cv);
  for (unsigned i = 0; i < sizeof UV_TRY / sizeof UV_TRY[0]; i++) {
    int u, v, h = g->h < UV_TRY[i] ? g->h : UV_TRY[i];
    average(va + (size_t)PITCH * (size_t)UV_TRY[i], g->from, g->w, h / 2, 16, 4, 1, &u, &v);
    o += fmt(line + o, (int)sizeof line - o, " %d: %d %d;", UV_TRY[i], u, v);
  }
  LOG("%s", line);
}

/* the decoder's own picture (NV12 by the guess above), mapped for reading. say: log it again, whatever was logged before */
static const u8 *picture_at(const g30_picture *g, int rows, int say)
{
  u32 at = g->address, maprows = (u32)(rows > TRIED_MOST ? rows : TRIED_MOST), bytes = (u32)PITCH * maprows * 3 / 2;
  int fresh;
  const u8 *va = ram_read(&pic_maps_of, at, bytes, &fresh);
  if ((fresh && pic_logs < MOST_PICTURES) || say) { pic_logs += fresh; picture_log(at, g, rows, va); }
  return va;
}

static int picture_rows(const g30_picture *g)         /* 0: the numbers are not sane */
{
  int rows = uv_rows(g->coded_h > 0 ? g->coded_h : g->h);
  return g->w >= 2 && g->h >= 2 && g->from >= 0 && !(g->from & 1) && g->from + g->w <= PITCH && rows >= g->h && rows <= MOST_ROWS ? rows : 0;
}

static void picture_look(int say)                      /* DIM_PROBE: the picture's address is mapped and looked at, nothing else */
{
  g30_picture g;
  int rows;
  if (!graph30_picture(&g)) { if (say) LOG("[dim] the car's decoder has published no picture yet"); return; }
  rows = picture_rows(&g);
  if (!rows) { if (say) LOG("[dim] the decoder's picture %u at %x: its size %dx%d from column %d, the stream %dx%d, is not sane", g.number, g.address, g.w, g.h, g.from, g.coded_w, g.coded_h); return; }
  picture_at(&g, rows, say);
}

/* ---- the car's decoder, from the picture that its renderer puts on the middle screen: a layer with CarPlay's place and size, plain RGB, rows of MWR dots ----
 * Run 5: the layer was 748 x 856 at 10,56, mode 4001 (DDDF 16/32 bit, no transparent colour), format 2 (EDF RGB888), row 1536 as the log said it (MWR 768 counted as 16-bit dots),
 * three pictures 0x300000 = 768 * 1024 * 4 apart: so 32 bits a dot, rows of 3072 bytes. Only that is a guess; the first log says what was read. */
#define DIM_NV12 0                                     /* 1: the card is cut from the decoder's own address (graph30_picture) as NV12. SHORTCUT: off since run 5, whose buffer is not linear NV12 (tiled?); the probe still logs it */
enum { VIDEO_ROWS = 1024, VIDEO_LOGS = 8 };
typedef struct { vplane v; u32 at, bytes; int w, h; const u8 *va; } video_pic;      /* w, h: the layer's picture, as CarPlay's size */

static const char *why_not_read(u32 at)
{
  return at & 15 ? "not 16-aligned" : at >= window_lo && at < window_hi ? "inside the display's picture window" : at < RAM_LO || at >= RAM_HI ? "not in RAM" : "not all of it is in RAM, or it does not map";
}

/* 1: the layer that is CarPlay's picture was found by its registers, and the one of its pictures that the chip shows is mapped, for reading only. say: log it all again */
static int video_source(video_pic *vp, int say)
{
  vplane v[MOST_PLANES];
  u32 dssr[MOST_PLANES], group_dssr[MOST_PLANES];
  int count = 0, outs[MOST_PLANES];
  const int x = carplay_x, y = carplay_y, w = carplay_w, h = carplay_h;
  if (!chip || !du || !w || !clock_runs()) return 0;
  for (int out = 0; out < chip->outputs; out++) {
    if (stopped & chip->stop_mask[out]) continue;
    u32 t = chip->out_off[out], g = chip->group_off[out], order = REG(chip->order_reg[out]);
    if (du_size_class((int)(REG(t + 0x44) - REG(t + 0x40)), (int)(REG(t + 0x4C) - REG(t + 0x48))) != DU_MIDDLE) continue;      /* the middle screen's output */
    for (int i = 7; i >= 0 && count < MOST_PLANES; i--) {      /* the layers that it lists */
      int n = (int)(order >> (i * 4) & 15);
      if (n < 1 || n > 8) continue;
      u32 r = g + (u32)n * 0x100;
      vplane q = { n, (int)REG(r + 0x18), (int)REG(r + 0x1C), (int)REG(r + 0x10), (int)REG(r + 0x14), REG(r), REG(r + 0x90), REG(r + 4), REG(r + 0x30), REG(r + 0x34), { REG(r + 0x20), REG(r + 0x24), REG(r + 0x28) } };
      v[count] = q; outs[count] = out; dssr[count] = REG(chip->dssr_off[out]); group_dssr[count++] = REG(g + 8);
    }
  }
  const char *why = "", *how = "";
  int k = video_pick(v, count, x, y, w, h, &why);
  if (k < 0) {
    if (say || !video_none_said) { video_none_said = 1; video_plane_said = 0; LOG("[dim] no layer of the middle screen is CarPlay's picture (%d,%d %dx%d): %s; %d layers are listed", x, y, w, h, why, count); }
    return 0;
  }
  video_none_said = 0;
  const vplane *q = &v[k];
  int shown = video_shown(q->dsa, dssr[k], q->n, &how);
  u32 key = (((((u32)q->n * 31 + (u32)q->x) * 31 + (u32)q->y) * 31 + (u32)q->w) * 31 + (u32)q->h) | 1;      /* this layer in this place */
  if (say || video_plane_said != key) {
    video_plane_said = key;
    LOG("[dim] the card is read from layer %d of output %d (the middle screen): %d x %d at %d,%d from %u,%u, mode %x, format %x, MWR %u: %s", q->n, outs[k], q->w, q->h, q->x, q->y, q->spx, q->spy, q->mode, q->format, q->mwr, why);
  }
  if (say || shown != video_k) {                       /* the first look, and then each time that the chip is seen to show another one, a few times */
    if (video_k_logs < VIDEO_LOGS || say) LOG("[dim] layer %d: DSA0R %x DSA1R %x DSA2R %x, DSSR %x (the group's %x): the chip shows %s -> picture %d", q->n, q->dsa[0], q->dsa[1], q->dsa[2], dssr[k], group_dssr[k], how, shown);
    video_k_logs += !say; video_k = shown;
  }
  if (shown < 0 || q->w < 1 || q->h < 1 || q->h > 2048 || !q->mwr || q->mwr > 4096) return 0;
  u32 rows = (u32)q->h + q->spy > VIDEO_ROWS ? (u32)q->h + q->spy : VIDEO_ROWS, at = q->dsa[shown], bytes = q->mwr * 4 * rows;      /* the 32-bit rows; the 16-bit reading is inside them */
  if (!video_buffer_ok(at, bytes, RAM_LO, RAM_HI, window_lo, window_hi)) {
    if (video_rejected != at || say) { video_rejected = at; LOG("[dim] the picture at %x (%u bytes) is not read: %s", at, bytes, why_not_read(at)); }
    return 0;
  }
  int fresh;
  const u8 *va = ram_read(&video_maps, at, bytes, &fresh);
  if (fresh) LOG("[dim] the picture at %x is mapped, for reading only: %u bytes (%d of the layer's pictures)", at, bytes, video_maps.n);
  if (!va) return 0;
  vp->v = *q; vp->at = at; vp->bytes = bytes; vp->w = q->w; vp->h = q->h; vp->va = va;
  return 1;
}

static void dots_log(const video_pic *vp, const rgb_layout *l, int row)      /* the first 16 dots of a row, as the words that they are */
{
  char line[260];
  u32 at = l->start + (u32)row * (u32)l->pitch;
  int o = fmt(line, sizeof line, "[dim] row %d, the first 16 dots, %d bytes a dot, rows of %d bytes:", row, l->bpp, l->pitch);
  if (l->pitch < 1 || (u64)at + 16u * (u64)l->bpp > vp->bytes) { LOG("%s outside the picture", line); return; }
  for (int i = 0; i < 16; i++)
    o += l->bpp == 4 ? fmt(line + o, (int)sizeof line - o, " %08x", *(volatile const u32 *)(vp->va + at + 4 * i)) : fmt(line + o, (int)sizeof line - o, " %04x", *(volatile const u16 *)(vp->va + at + 2 * i));
  LOG("%s", line);
}

static void stats_log(const rgb_layout *l, const rgb_stats *s, const dim_rect *c)
{
  LOG("[dim] the card (%d x %d at %d,%d) as %d-bit dots: averages R %d G %d B %d; %d of 100 dots have the most common X byte; a dot differs from its neighbour by %d: %s", c->w, c->h, c->x, c->y, l->bpp * 8,
      s->r, s->g, s->b, s->same, s->rough, rgb_plausible(s) ? "looks like a picture" : "looks wrong");
}

/* The card's rows of the picture, copied to out (c.w * c.h * bpp bytes) as 32-bit dots, or as 16-bit ones (RGB565, rows of MWR * 2 bytes) if the 32-bit reading looks wrong: noise,
 * or an X byte that is all over the place. SHORTCUT: a guess that has two readings and no more; the byte order of 32-bit dots is rgb_layout_of's (B G R X in memory). The first
 * log has 16 dots of three rows and the averages, which say which reading is wrong; a table of orders if a car log asks for it.
 * Returns the bytes a dot (4 or 2) and the layout, 0: nothing is copied. */
static int video_copy(const video_pic *vp, const dim_rect *c, u8 *out, rgb_layout *taken)
{
  const u32 edf = vp->v.format & 7;
  const int first = rgb_bpp ? rgb_bpp : edf >= 1 && edf <= 3 ? 4 : 2, bpp[2] = { first, 6 - first };      /* the registers: EDF 1 to 3 is 32 bits */
  rgb_layout l[2];
  rgb_stats st[2] = { { 0, 0, 0, 255, 0 }, { 0, 0, 0, 255, 0 } };
  int ok[2] = { 0, 0 }, tried = 0, pick = 0;
  if (!rgb_said) { l[0] = rgb_layout_of(&vp->v, first); dots_log(vp, &l[0], 0); dots_log(vp, &l[0], 428); dots_log(vp, &l[0], 800); }
  for (int k = 0; k < 2; k++) {
    l[k] = rgb_layout_of(&vp->v, bpp[k]);
    ok[k] = card_rgb(out, vp->va, vp->bytes, &l[k], c, copy_fast);
    tried = k + 1;
    if (ok[k]) rgb_stats_of(&st[k], out, c->w, c->h, &l[k]);
    if (ok[0] && rgb_plausible(&st[0])) break;         /* the first reading is a picture */
  }
  if (tried == 2 && ok[1] && (!ok[0] || (rgb_plausible(&st[1]) && st[1].rough < st[0].rough))) pick = 1;      /* the other only if it is one, and smoother */
  if (!ok[pick]) return 0;
  if (pick != tried - 1) card_rgb(out, vp->va, vp->bytes, &l[pick], c, copy_fast);
  if (rgb_plausible(&st[pick])) rgb_bpp = bpp[pick];
  if (!rgb_said || (rgb_said != bpp[pick] && rgb_logs++ < VIDEO_LOGS)) {
    for (int k = 0; k < tried; k++) if (ok[k]) stats_log(&l[k], &st[k], c);
    if (pick) { dots_log(vp, &l[pick], 0); dots_log(vp, &l[pick], 428); dots_log(vp, &l[pick], 800); }      /* the first reading's dots were logged before */
    LOG("[dim] the card is read as %d-bit dots, rows of %d bytes%s", bpp[pick] * 8, l[pick].pitch, rgb_plausible(&st[pick]) ? "" : ": neither reading looks like a picture, this is the smoother");
    rgb_said = bpp[pick];
  }
  *taken = l[pick];
  return bpp[pick];
}

static int own_picture;                                /* 1: the iPhone's own instrument-cluster picture (second30.c, decoded by video.c) is what is drawn, whole, in place of the copied card */
static unsigned latest(void)                           /* a number that changes with each new picture */
{
  g30_picture g;
  if (own_picture) return video_second_pictures;
#if DIM_NV12
  return carplay_plane ? (graph30_picture(&g) ? g.number : 0) : video_pictures;
#else
  return carplay_plane ? (graph30_picture(&g) ? g.number : 0) + GetTickCount() / 1000 : video_pictures;      /* the renderer shows a picture a little after the decoder has made it: so the card is also looked at once a second */
#endif
}

static u8 card_bpp;                                    /* 0: the card is NV12 planes (the processor's decoder), else the bytes a dot of the copy */
static rgb_layout card_layout;

static void video_look(void)                           /* DIM_PROBE: the layer is found, its picture mapped for reading and looked at, and logged; nothing else */
{
  video_pic vp;
  rgb_layout l;
  memset(&vp, 0, sizeof vp);
  if (!carplay_w || !video_source(&vp, 1)) return;
  dim_rect c = card_crop(vp.w, vp.h);
  u8 *tmp = c.w ? ihu_alloc((u32)c.w * (u32)c.h * 4) : 0;
  if (!tmp) return;
  video_copy(&vp, &c, tmp, &l);
  ihu_free(tmp);
}

static int card_fetch(unsigned *number)                /* 1: a new card, 0: as it was, -1: there is none */
{
  int pw = 0, ph = 0, bpp = 0;
  video_pic vp;
  rgb_layout layout = { 0 };
  const int plane = carplay_plane;
  const unsigned seen = latest();
  memset(&vp, 0, sizeof vp);
  if (own_picture) {                                   /* the iPhone decided what to show: all of it, the card is the picture */
    if (!video_second_dims(&pw, &ph)) return -1;
    dim_rect whole = { 0, 0, pw & ~1, ph & ~1 };
    if (whole.w < 2 || whole.h < 2) return -1;
    u32 want = (u32)whole.w * (u32)whole.h / 2 * 3;
    if (want > card_room) {
      if (card_cur) ihu_free(card_cur);
      if (card_tmp) ihu_free(card_tmp);
      card_cur = ihu_alloc(want); card_tmp = ihu_alloc(want); card_room = card_cur && card_tmp ? want : 0; card_dim.w = 0;
      if (!card_room) { LOGE("[dim] no memory for the card"); return -1; }
    }
    if (!video_second_crop(0, 0, whole.w, whole.h, card_tmp, card_room, number)) return -1;
    if (card_dim.w == whole.w && card_dim.h == whole.h && !card_bpp && !memcmp(card_cur, card_tmp, want)) return 0;
    u8 *old = card_cur;
    card_cur = card_tmp; card_tmp = old; card_dim = whole; card_bpp = 0;
    return 1;
  }
#if DIM_NV12
  int rows = 0;
  g30_picture g = { 0 };
  if (plane ? !graph30_picture(&g) || !(rows = picture_rows(&g)) : !video_dims(&pw, &ph)) return -1;
  if (plane) { pw = g.w; ph = g.h; }
#else
  if (plane ? !video_source(&vp, 0) : !video_dims(&pw, &ph)) return -1;
  if (plane) { pw = vp.w; ph = vp.h; }
#endif
  dim_rect c = card_crop(pw, ph);
  if (!c.w) return -1;
  u32 need = plane && !DIM_NV12 ? (u32)c.w * (u32)c.h * 4 : (u32)c.w * (u32)c.h / 2 * 3;
  if (need > card_room) {
    if (card_cur) ihu_free(card_cur);
    if (card_tmp) ihu_free(card_tmp);
    card_cur = ihu_alloc(need); card_tmp = ihu_alloc(need); card_room = card_cur && card_tmp ? need : 0; card_dim.w = 0;
    if (!card_room) { LOGE("[dim] no memory for the card"); return -1; }
  }
  if (plane) {
#if DIM_NV12
    const u8 *va = picture_at(&g, rows, 0);
    if (!va || !card_nv12(card_tmp, va, va + (size_t)PITCH * (size_t)rows, PITCH, g.from, &c, copy_fast)) return -1;
    *number = g.number;
#else
    if (!(bpp = video_copy(&vp, &c, card_tmp, &layout))) return -1;
    *number = seen;
#endif
  } else {
    if (!video_crop(c.x, c.y, c.w, c.h, card_tmp, card_room, number)) return -1;
    *number = video_pictures;
  }
  need = bpp ? (u32)c.w * (u32)c.h * (u32)bpp : (u32)c.w * (u32)c.h / 2 * 3;
  if (card_dim.w == c.w && card_dim.h == c.h && card_bpp == bpp && !memcmp(card_cur, card_tmp, need)) return 0;
  u8 *keep = card_cur;
  card_cur = card_tmp; card_tmp = keep; card_dim = c; card_bpp = (u8)bpp; card_layout = layout;
  return 1;
}

/* the first seconds of DIM_ON: eight bars in bright colours, with a white frame, over the whole layer. Unmistakable behind the wheel, whatever
 * CarPlay shows: run 4 drew the card and nothing was seen. */
static u32 pattern_until;
static void pattern(const plane *p)
{
  static const u32 bar[8] = { 0xFFFFFFFFu, 0xFFFFFF00u, 0xFF00FFFFu, 0xFF00FF00u, 0xFFFF00FFu, 0xFFFF0000u, 0xFF0000FFu, 0xFF202020u };
  for (int j = 0; j < p->h; j++)
    for (int i = 0; i < p->w; i++)
      ready[j * p->w + i] = i < 8 || j < 8 || i >= p->w - 8 || j >= p->h - 8 ? 0xFFFFFFFFu : bar[i * 8 / p->w];
}

static int make_ready(const plane *p)
{
  u32 dots = (u32)p->w * (u32)p->h;
  if (dots > ready_dots) {
    if (ready) ihu_free(ready);
    ready = ihu_alloc(dots * 4); ready_dots = ready ? dots : 0;
    if (!ready) return 0;
  }
  dim_rect seen = card_visible(p->w, p->h), to = card_fit(card_dim.w, card_dim.h, seen.w, seen.h, 0);      /* into what can be seen; the rest black */
  to.x += seen.x; to.y += seen.y;
  card_src s = { card_cur, card_cur + card_dim.w * card_dim.h, card_cur + card_dim.w * card_dim.h + card_dim.w / 2 * (card_dim.h / 2), card_dim.w, card_dim.w / 2, card_dim.w, card_dim.h };
  if (pattern_until && (int)(pattern_until - GetTickCount()) > 0) pattern(p);
  else if (card_bpp) card_render_rgb(ready, p->w, p->h, &to, card_cur, card_dim.w, card_dim.h, &card_layout);
  else card_render(ready, p->w, p->h, &to, &s);
  return 1;
}

/* whether what was written is there, and stays there: the middle dot of a layer's picture, against ours */
static u32 checks, same, over;
static void check_back(const plane *p, const u8 *va, const char *when)
{
  if (!va || !ready || p->kind != ARGB8888) return;
  u32 off = p->start + (u32)(p->h / 2) * p->stride + (u32)(p->w / 2) * 4, want = ready[(p->h / 2) * p->w + p->w / 2], got = *(volatile const u32 *)(va + off);
  checks++; if (got == want) same++; else over++;
  if (checks <= 6 || checks % 50 == 0) LOG("[dim] %s: plane %d middle %x, ours %x, on show %d, DSSR %x; %u of %u as ours", when, p->n, got, want, p->shown, REG(chip->group_off[p->out] + 8), same, checks);
}

/* whether the picture that is on show still has our dots, at nine places: the car repaints the layer while it drives, and what is not led aside is painted over again */
static int ours_still(const plane *p, const u8 *va)
{
  if (!va || !ready || p->kind != ARGB8888) return 1;
  for (int k = 0; k < 9; k++) {
    int x = p->w * (k % 3 * 2 + 1) / 6, y = p->h * (k / 3 * 2 + 1) / 6;
    if (*(volatile const u32 *)(va + p->start + (u32)y * p->stride + (u32)x * 4) != ready[y * p->w + x]) return 0;
  }
  return 1;
}

static void go_over(const plane *p, u8 *to)
{
  static u16 small[2048];
  if (!to) return;
  for (int j = 0; j < p->h; j++) {
    const u32 *row = ready + j * p->w;
    u8 *o = to + p->start + (u32)j * p->stride;
    if (p->kind == ARGB8888) { copy_fast(o, row, (u32)p->w * 4); continue; }
    for (int i = 0; i < p->w; i++) small[i] = (u16)colour(p->kind, row[i] >> 16 & 255, row[i] >> 8 & 255, row[i] & 255);
    copy_fast(o, small, (u32)p->w * 2);
  }
}

static int buffer_of(const plane *p, u32 at)
{
  int i = 0;
  while (i < buffers && (buffer[i].at != at || buffer[i].bytes != p->bytes)) i++;
  if (i < buffers) return i;
  if (i == MOST_BUFFERS) return -1;
  u8 *old = ihu_alloc(p->bytes), *va = old ? map(at, p->bytes) : 0;
  if (!va) { if (old) ihu_free(old); return -1; }
  copy_fast(old, va, p->bytes);
  buffer[i].at = at; buffer[i].bytes = p->bytes; buffer[i].va = va; buffer[i].old = old; buffer[i].stamp = 0;
  buffers++;
  LOG("[screen] output %d, plane %d has a picture at %x", p->out, p->n, at);
  return i;
}

/* ---- a 3.2 only: memory for the two pictures. A piece that the unit's GraphicsLib.dll gives out, as Android Auto+ has it for its map in cars. If it gives none, the
 * first picture of layer 7, or 6, which the unit keeps ready but has never drawn in (blank in every copy from a car).
 * Behind them is noted where the layer was led to before, for a start after this program was ended by force. The library does not take such a piece back then. */
enum { NOTE = 0x4E4F5445 };
static struct { int on, slot, layer, shows; volatile u32 *reg; void *piece; u8 *va; u32 at, room, was[2], *note, led, again; } aside;      /* layer 0: the memory is `piece`; shows: how often the layer was hidden and is shown by us */
static int aside_never;
static u32 aside_reset, repainted;                    /* for the log: how often the car set the layer's addresses anew, and a picture that the car had painted over was drawn again */

static int ours(u32 at) { return at == aside.at || at == aside.at + aside.room; }
static void lead(volatile u32 *reg, u32 first, u32 second) { reg[0] = first; reg[1] = second; }      /* DSA0R, DSA1R: taken over by the chip between two pictures */
void display_crashed(void) { if (aside.on) lead(aside.reg, aside.was[0], aside.was[1]); }

static int in_use(int layer)
{
  for (int out = 0; out < 2; out++) for (int i = 0; i < 8; i++) if ((int)(REG(chip->order_reg[out]) >> (i * 4) & 15) == layer) return 1;      /* the third output has layers of its own */
  return 0;
}
static int taken_back(void) { return aside.layer && in_use(aside.layer); }

/* ---- the library: surfaces that are on no screen, w a multiple of 16, four bytes a dot, in one piece ---- */
static struct { void *(*make)(int, int, u32 *), *(*end)(void *); u32 (*where)(void *); } gfx;
static void mark(const wchar_t *name, int on)          /* a file in data\\: left while the unit is asked for memory, for a start after the program was ended by force */
{
  wchar_t path[320];
  wsprintfW(path, L"%s%s", g_data, name);
  if (!on) { DeleteFileW(path); return; }
  HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}
static int marked(const wchar_t *name)
{
  wchar_t path[320];
  wsprintfW(path, L"%s%s", g_data, name);
  return GetFileAttributesW(path) != 0xFFFFFFFFu;
}

static void *piece_of(u32 stride, u32 all, u32 *at)
{
  static int tried;
  u32 about[16] = { 0 };                               /* the library writes a surface's description: six words on a 3.2, up to 16 on a 3.0 (aaayd's plane.h, a car's run), so room for 16 */
  if (tried < 0 || stride & 63) return 0;
  if (!tried) {
    tried = -1;
    if (marked(L"memory-try")) { LOGE("[screen] an earlier start ended while it asked the unit for memory: not asked again"); return 0; }
    HANDLE g = dll_load("GraphicsLib.dll");
    if (!g) return 0;
    gfx.make = dll_function(g, "NGFX_CreatePixmapSurface"); gfx.end = dll_function(g, "NGFX_DeletePixmapSurface"); gfx.where = dll_function(g, "?GetCurrent3DRenderAddress@NSurface@@QAAKXZ");
    if (!gfx.make || !gfx.end || !gfx.where) return 0;
    tried = 1;
  }
  mark(L"memory-try", 1);
  void *piece = gfx.make((int)(stride / 4), (int)((all + stride - 1) / stride), about);
  *at = piece ? gfx.where(piece) : 0;
  if (piece && (!in_window(*at, all, window_lo, window_hi) || *at & 4095)) { LOG("[screen] the unit's memory at %x cannot be used", *at); gfx.end(piece); piece = 0; }
  mark(L"memory-try", 0);
  return piece;
}

static int aside_from(const plane *p, u8 *va, u32 at, u32 room, int layer, void *piece)
{
  aside.va = va; aside.at = at; aside.room = room; aside.note = (u32 *)(va + room * 2); aside.layer = layer; aside.piece = piece;
  aside.slot = 0; aside.again = 0; aside.shows = 0; aside.led = GetTickCount();
  aside.reg = &REG((u32)p->n * 0x100 + 0x20);
  aside.was[0] = p->at; aside.was[1] = p->also;
  aside.note[1] = p->at; aside.note[2] = p->also; aside.note[3] = p->at ^ p->also; aside.note[0] = NOTE;
  aside.on = 1;
  LOG("[screen] output %d, plane %d is led from %x, %x to %s %d, %x", p->out, p->n, p->at, p->also, layer ? "layer" : "memory of our own", layer, at);
  return 1;
}

static int led_before(const plane *p, u32 room)        /* by an earlier start that was ended by force: 1: given back */
{
  volatile u32 *reg = &REG((u32)p->n * 0x100 + 0x20);
  for (u32 k = 1; k <= 2; k++) {                       /* its second picture is on show, or its first */
    u32 at = p->at - (2 - k) * room, all = room * 2 + 16, n[4];
    u8 *va = in_window(at, all, window_lo, window_hi) ? map(p->at + k * room, 16) : 0;
    if (!va) continue;
    memcpy(n, va, 16);
    unmap(va);
    int is = n[0] == NOTE && n[3] == (n[1] ^ n[2]) && n[1] != n[2] && in_window(n[1], p->bytes, window_lo, window_hi) && in_window(n[2], p->bytes, window_lo, window_hi);
    if (!is) continue;
    LOG("[screen] the last start was ended while the layer was led aside: given back to %x, %x", n[1], n[2]);
    lead(reg, n[1], n[2]);
    Sleep(40);
    if ((va = map(at, all))) { memset(va, 0, all); unmap(va); }
    return 1;
  }
  return 0;
}

static int aside_begin(const plane *p)
{
  if (aside.on) return 1;
  /* a 3.0 (run 5): drawn into the car's own pictures, ours and its map took turns while the car moved. So there too the layer is led to a picture that no one
   * draws in: the only two registers written on a 3.0 are this layer's DSA0R and DSA1R, and they are put back on every way out */
  if (aside_never || p->kind != ARGB8888 || chip->group_off[p->out]) return 0;
  if (!chip->zephyre && p->cls != DU_DRIVER) return 0;      /* the middle screen is never led anywhere */
  u32 room = (p->bytes + 4095) & ~4095u, all = room * 2 + 16, at = 0;
  if (!p->also && led_before(p, room)) return 0;       /* with the next look, from the car's own addresses */
  /* a 3.0 too (run 10: layers 7 and 6 both hold a picture there, so the memory of a spare layer is never free): the unit's GraphicsLib.dll gives out a piece of video memory
   * as aaayd's AA+ takes it on a 3.0 (NGFX_CreatePixmapSurface, GetCurrent3DRenderAddress). If it gives none, the layers below */
  void *piece = p->also ? piece_of(p->stride, all, &at) : 0;
  if (piece) {
    u8 *va = map(at, all);
    if (va) return aside_from(p, va, at, room, 0, piece);
    gfx.end(piece);
  }
  for (int layer = 7; layer >= 6; layer--) {
    volatile u32 *r = &REG((u32)layer * 0x100);
    at = r[8] & ~15u;
    if (in_use(layer) || r[4] * r[5] * 4 < all || r[4] > 2048 || r[5] > 2048 || !in_window(at, all, window_lo, window_hi)) continue;
    u8 *va = map(at, all);
    if (!va) continue;
    u32 *note = (u32 *)(va + room * 2);
    if (note[0] == NOTE && note[3] == (note[1] ^ note[2])) memset(va, 0, all);      /* left by such a start; the layer is not led there any more */
    if (!p->also) { unmap(va); continue; }              /* what the other picture is, is not known */
    u32 some[256], used = 0;
    for (u32 i = 0; i < all && !used; i += sizeof some) {
      u32 n = all - i < sizeof some ? all - i : sizeof some;
      copy_fast(some, va + i, n);
      for (u32 k = 0; k < n / 4; k++) used |= some[k];
    }
    if (used) { LOG("[screen] layer %d has a picture: not taken", layer); unmap(va); continue; }
    return aside_from(p, va, at, room, layer, 0);
  }
  aside_never = 1;
  LOG("[screen] no memory that is not in use: the car's pictures are painted over");
  return 0;
}

static void aside_end(void)
{
  if (!aside.on) return;
  if (aside.shows) for (int i = 0; i < 2; i++) {       /* the car had hidden it, and an old map of its own is not to come back */
    u8 *va = map(aside.was[i], aside.room);
    if (va) { memset(va, 0, aside.room); unmap(va); }
  }
  lead(aside.reg, aside.was[0], aside.was[1]);
  aside.on = 0;
  Sleep(40);                                           /* the last picture is on show until the chip has taken over the addresses */
  if (!taken_back()) memset(aside.va, 0, aside.room * 2 + 16); else memset(aside.note, 0, 16);
  unmap(aside.va);
  if (aside.piece) { gfx.end(aside.piece); aside.piece = 0; }
}

static void aside_show(const plane *p)                 /* what is ready goes where nothing is on show, then the layer is led there: no half picture is seen */
{
  aside.slot ^= 1;
  u8 *to = aside.va + (aside.slot ? aside.room : 0);
  go_over(p, to);
  (void)*(volatile u32 *)(to + p->bytes - 4);          /* read back: all has arrived there */
  lead(aside.reg, aside.at + (aside.slot ? aside.room : 0), aside.at + (aside.slot ? aside.room : 0));
  aside.led = GetTickCount();
  if (chip->zephyre && p->hidden && aside.shows < 20 && !REG(chip->order_reg[1])) {      /* shown only now that our picture is there. A car that hides it again and again has its reason */
    if (!aside.shows++) LOG("[screen] the car had hidden the layer: shown");
    REG(chip->order_reg[1]) = (u32)p->n << (p->n - 1) * 4;
  }
}

static void put_back(void)
{
  aside_end();
  while (buffers) {
    buffers--;
    copy_fast(buffer[buffers].va, buffer[buffers].old, buffer[buffers].bytes);
    unmap(buffer[buffers].va);
    ihu_free(buffer[buffers].old);
  }
}

/* ---- DIM_ON ---- */
static void draw_loop(int *end)
{
  static plane p[MOST_PLANES];
  u32 before[MOST_PLANES] = { 0 }, began = GetTickCount(), since = began, guide_at = 0, drawn = 0, changed = 0, spent = 0, number = 1, last = 0, cost = 0, shown = 0, fetched = 0, fetch_at = 0;
  int have_card = 0, guide = -2, barred = 0, unknown = 0;      /* guide: carplay_guiding() last, -2: not asked yet. barred: the bars were begun, in the first run of drawing only. unknown: said so */
  ready_plane = -1;
  card_dim.w = 0; own_picture = 0;
  aside_never = 0; aside_reset = repainted = 0;          /* a run of its own: what failed before may work now */
  pattern_until = 0; checks = same = over = 0;
  if (!chip->zephyre) {                                /* the unit's own driver must say the same of its picture memory as the table does, or nothing is drawn */
    u32 base = 0, size = 0;
    if (!driver_window(&base, &size)) { *end = DISPLAY_NONE; return; }
    if (base != chip->ram_lo || base + size != chip->ram_hi) { LOG("[dim] the driver's picture memory %x, %x is not the one that is known: nothing is drawn", base, size); *end = DISPLAY_NONE; return; }
  }
  planes(p, 1);
  if (!chip->zephyre && drivers != 1) { LOG("[dim] %d outputs have the size of a driver display, not one: nothing is drawn", drivers); *end = DISPLAY_NONE; return; }
  for (;;) {
    u32 t = GetTickCount();
    if (wanted != DISPLAY_DRAW) break;
    int own = second_live();                           /* the iPhone's own picture is decoded: it is drawn, and the copied card (and whether the iPhone guides) does not matter */
    if (own != own_picture) {
      own_picture = own; have_card = 0; fetched = 0; fetch_at = 0; shown = 0; number++; ready_plane = -1; card_dim.w = 0;
      if (own) { int w = 0, h = 0; video_second_dims(&w, &h); LOG("[dim] the iPhone's own picture is drawn: %dx%d, whole, into the part of the layer that is seen", w, h); }
      else LOG("[dim] the iPhone's own picture is not there any more: the copied card again, while the iPhone guides");
    }
    if ((int)(t - guide_at) >= 0) {                    /* twice a second: does the iPhone guide a route? */
      int g = carplay_guiding();
      guide_at = t + GUIDE_MS;
      if (g < 0 && !unknown) { unknown = 1; LOG("[dim] whether the iPhone guides is not known here: the map is always shown"); }
      if (g == 0 && guide != 0) LOG("[dim] the iPhone does not guide a route: the car's own picture is back");
      if (g != 0 && guide == 0) { LOG("[dim] the iPhone guides a route: the map is drawn"); aside_never = 0; since = t; have_card = 0; fetched = 0; fetch_at = 0; shown = 0; number++; ready_plane = -1; }      /* again, from a new look */
      if (g != 0 && !barred) { barred = 1; pattern_until = t + 6000; since = t; }      /* the bars, the first time only */
      if (g == 0) pattern_until = 0;
      guide = g < 0 ? -1 : g;
    }
    if (!guide && !own_picture) {                      /* not guiding: nothing of ours is on the display, and nothing is read */
      if (buffers || aside.on) put_back();
      Sleep(50);
      continue;
    }
    if (!clock_runs()) { Sleep(200); continue; }       /* the display unit has no clock: it is not read */
    int n = planes(p, 0), there = 0;
    for (int i = 0; i < n; i++) there |= !p[i].middle && p[i].kind && !(p[i].hidden && aside_never);
    if (!there && t - since > 2000) { LOG("[dim] no layer that may be drawn in: nothing is drawn"); *end = DISPLAY_NONE; break; }
    if (fetched != latest() && t - fetch_at >= PICTURE_MS && t - last >= 2 * cost) {      /* at most five a second, and only if the picture is a new one */
      unsigned at_number = 0;
      fetch_at = t;
      int got = card_fetch(&at_number);
      if (got >= 0) fetched = at_number;
      have_card = got >= 0 && card_dim.w;
      if (got < 0 && (buffers || aside.on)) put_back();
      if (got > 0) { number++; last = t; }
    }
    if (pattern_until && (int)(pattern_until - t) <= 0) { pattern_until = 0; number++; LOG("[dim] the bars are over: the card from now on"); }      /* drawn again, as the card */
    if (!have_card) { Sleep(50); continue; }
    for (int i = 0; i < n; i++) {
      if (p[i].middle || !p[i].kind || (p[i].hidden && aside_never)) continue;      /* a hidden one painted over would show the car's own map at every change */
      if (aside.on && (taken_back() || p[i].bytes > aside.room)) { LOG("[screen] layer %d is given back: %u bytes, set up again %u times", aside.layer, p[i].bytes, aside.again); aside_never = 1; put_back(); break; }      /* with the next look the other way */
      int was_on = aside.on;
      if (aside_begin(&p[i])) {
        if (!was_on) shown = 0;
        if (aside.reg != &REG((u32)p[i].n * 0x100 + 0x20)) continue;      /* one layer is led aside; a car has no second one there */
        int again = 0;
        /* SHORTCUT: 40 ms is a guess for "two pictures of the chip later", so that our own write is not read as the car's; a car that sets the addresses at every picture is
         * corrected within that and within a poll (10 ms). A wrong guess costs one more look, not a picture: nothing is drawn again for it, see below */
        if (shown && t - aside.led >= AGAIN_MS) for (int j = 0; j < 2; j++) {      /* after the car has drawn its next picture, say: the addresses are the car's again */
          u32 at = aside.reg[j] & ~15u;
          if (!ours(at)) { again = 1; if (in_window(at, p[i].bytes, window_lo, window_hi)) aside.note[1 + j] = aside.was[j] = at; }
        }
        if (again) {
          aside.note[3] = aside.was[0] ^ aside.was[1]; aside.again++; aside_reset++;
          if (aside.again <= 5 || aside.again % 100 == 0) LOG("[screen] the car has set the layer up again: %x, %x (%u times since it was led aside)", aside.was[0], aside.was[1], aside.again);
        }
        if (before[i] != 1u + (u32)p[i].shown) { before[i] = 1u + (u32)p[i].shown; changed++; }      /* unseen now */
        if (shown == number && !(p[i].hidden && aside.shows < 20)) {
          if (again) { u32 at = aside.at + (aside.slot ? aside.room : 0); lead(aside.reg, at, at); aside.led = GetTickCount(); }      /* the picture is still there, in the memory that the car does not draw in: only the layer is led back, no copy */
          continue;
        }
        u32 s = GetTickCount();
        if (!make_ready(&p[i])) continue;
        aside_show(&p[i]);
        shown = number; drawn++; cost = GetTickCount() - s; spent += cost;
        if (own_picture) second_drew();
        continue;
      }
      if (chip->zephyre && aside_never == 0 && p[i].kind == ARGB8888 && !chip->group_off[p[i].out]) continue;      /* just given back: look again */
      if (p[i].hidden) continue;
      int b = buffer_of(&p[i], p[i].at), c = p[i].also ? buffer_of(&p[i], p[i].also) : -1;
      if (b < 0) continue;
      u32 now = p[i].at + (u32)p[i].shown;
      int flipped = before[i] != now;
      if (flipped) { before[i] = now; changed++; }
      int mine = ready_plane != i || ready_number != number || ours_still(&p[i], buffer[p[i].shown && c >= 0 ? c : b].va);      /* not led aside: if the car painted over it, it is drawn again at once, not at the next change */
      if (!flipped && buffer[b].stamp == number && mine) {
        static u32 looked;
        if (t - looked >= 1000) { looked = t; check_back(&p[i], buffer[p[i].shown && c >= 0 ? c : b].va, "a second later"); }
        continue;
      }
      u32 s = GetTickCount();
      if (ready_plane != i || ready_number != number) {
        ready_plane = -1;
        if (!make_ready(&p[i])) continue;
        ready_plane = i; ready_number = number;
      }
      int other = c >= 0 && p[i].shown;                /* the one on show first */
      repainted += buffer[b].stamp == number && !flipped;
      go_over(&p[i], buffer[other ? c : b].va);
      if (c >= 0) go_over(&p[i], buffer[other ? b : c].va);
      check_back(&p[i], buffer[other ? c : b].va, "written");
      buffer[b].stamp = number;
      drawn++; cost = GetTickCount() - s; spent += cost;
      if (own_picture) second_drew();      /* never more than half of the time: the middle screen comes first */
    }
    Sleep(10);
  }
  put_back();
  LOG("[dim] over: drawn %u times in %u ms, the car's own picture changed %u times in %u ms; looked back %u times, ours %u, another %u; led aside: the car set the layer up again %u times; not led aside: painted over and drawn again %u times", drawn, spent, changed, GetTickCount() - began, checks, same, over, aside_reset, repainted);
}

/* ---- DIM_PROBE: reads only ---- */
/* what the layers' registers say now, six a layer: MR, DSA0R, DSA1R, DSXR, DSYR, MWR; before them DS1PR and DS2PR */
enum { WATCHED = 2 + 8 * 6 };
static u32 watched[WATCHED], changes[WATCHED], logged;
static const char *const watched_name[6] = { "MR", "DSA0R", "DSA1R", "DSXR", "DSYR", "MWR" };

static u32 sample(int note)                            /* a number that says if what a layer shows has changed (not MR, which may change at every picture) */
{
  u32 now[WATCHED], digest = 2166136261u;
  now[0] = REG(chip->order_reg[0]); now[1] = REG(chip->order_reg[1]);
  for (u32 n = 1; n <= 8; n++) {
    u32 r = chip->group_off[0] + n * 0x100, *v = now + 2 + (n - 1) * 6;
    v[0] = REG(r); v[1] = REG(r + 0x20); v[2] = REG(r + 0x24); v[3] = REG(r + 0x10); v[4] = REG(r + 0x14); v[5] = REG(r + 4);
  }
  for (int i = 0; i < WATCHED; i++) {
    if (note && now[i] != watched[i]) {
      changes[i]++;
      if (logged++ < 40) {
        if (i < 2) LOG("[dim] changed: DS%dPR %x -> %x", i + 1, watched[i], now[i]);
        else LOG("[dim] changed: plane %d %s %x -> %x", (i - 2) / 6 + 1, watched_name[(i - 2) % 6], watched[i], now[i]);
      }
    }
    watched[i] = now[i];
    if (i < 2 || (i - 2) % 6) digest = (digest ^ now[i]) * 16777619u;
  }
  return digest;
}

static void say_changes(void)                          /* how often each changed since the last time */
{
  char line[300];
  int o = fmt(line, sizeof line, "[dim] changes since the last report:");
  int any = 0;
  for (int i = 0; i < WATCHED; i++) if (changes[i]) {
    any = 1;
    o += i < 2 ? fmt(line + o, (int)sizeof line - o, " DS%dPR %u", i + 1, changes[i]) : fmt(line + o, (int)sizeof line - o, " plane %d %s %u", (i - 2) / 6 + 1, watched_name[(i - 2) % 6], changes[i]);
    changes[i] = 0;
  }
  if (!any) fmt(line + o, (int)sizeof line - o, " none");
  LOG("%s", line);
}

static void probe_registers(void)                      /* a 3.0: what display-map.md section 8 lists. Every one is a register of the table in DTD.dll, or of the group's block */
{
  char line[200];
  LOG("[dim] DS1PR %x DS2PR %x DORCR %x DPTSR %x DAPTSR %x", REG(0x11020), REG(0x11024), REG(0x11000), REG(0x11004), REG(0x11008));
  for (int out = 0; out < chip->outputs; out++) {
    u32 t = chip->out_off[out];
    LOG("[dim] output %d: DSYSR %x DSMR %x (interlaced %d) DSSR %x, HDSR %x HDER %x VDSR %x VDER %x HCR %x VCR %x DESR %x DEWR %x", out, REG(t), REG(t + 4), (int)(REG(t + 4) >> 19 & 1), REG(t + 8),
        REG(t + 0x40), REG(t + 0x44), REG(t + 0x48), REG(t + 0x4C), REG(t + 0x50), REG(t + 0x58), REG(t + 0x78), REG(t + 0x7C));
  }
  int o = fmt(line, sizeof line, "[dim] a layer's number: in DS1PR, in DS2PR, DPTSR bit (0: DU0, 1: DU1):");
  for (int n = 1; n <= 8; n++) {
    int a = 0, b = 0;
    for (int i = 0; i < 8; i++) { a |= (int)(REG(0x11020) >> (i * 4) & 15) == n; b |= (int)(REG(0x11024) >> (i * 4) & 15) == n; }
    o += fmt(line + o, (int)sizeof line - o, " %d: %d%d%d", n, a, b, (int)(REG(0x11004) >> (n - 1) & 1));
  }
  LOG("%s", line);
  for (u32 a = 0; a < 2; a++) {
    u32 r = 0xA100 + a * 0x100;
    LOG("[dim] alpha plane %d: MR %x DSXR %x DSYR %x DSA0R %x DSA1R %x", a + 1, REG(r), REG(r + 0x10), REG(r + 0x14), REG(r + 0x20), REG(r + 0x24));
  }
  LOG("[dim] capture: %x %x", REG(0xC104), REG(0xC120));
  if (cpg && chip->smstpcr_off) LOG("[dim] clock registers: MSTPSR %x (the DU's bit: %d), SMSTPCR %x", stopped, (stopped & chip->stop_mask[0]) != 0, *(volatile u32 *)(cpg + chip->smstpcr_off));
}

static void dtd_regs(HANDLE h, u32 first, u32 count)
{
  char line[200];
  for (u32 i = 0; i < count; i += 8) {
    int o = fmt(line, sizeof line, "[dim] DTD1 register %u..:", first + i);
    for (u32 k = i; k < i + 8 && k < count; k++) {
      u32 in = first + k, out[4];
      DWORD got = 0;
      o += dtd_call(h, DTD_REG_READ, &in, 4, out, sizeof out, &got) ? fmt(line + o, (int)sizeof line - o, " %08x", out[0]) : fmt(line + o, (int)sizeof line - o, " --------");
    }
    LOG("%s", line);
  }
}

static void probe_driver(void)                         /* what the unit's own driver says: the same layers, through its own mapping */
{
  u32 out[16], in = 0;
  DWORD got = 0;
  HANDLE h = dtd_open();
  if (!h) { LOG("[dim] DTD1: cannot be opened, error %u", dtd_error); return; }
  int ok = dtd_call(h, DTD_FB_INFO, 0, 0, out, sizeof out, &got);
  LOG("[dim] DTD1 %x (window): %s, error %u, %u bytes: %08x %08x %08x %08x", DTD_FB_INFO, ok ? "ok" : "failed", dtd_error, got, out[0], out[1], out[2], out[3]);
  for (in = 1; in <= 8; in++) {
    ok = dtd_call(h, DTD_PLANE, &in, 4, out, sizeof out, &got);
    LOG("[dim] DTD1 %x (layer %u: DSXR DSYR MWR DSA0R DSA1R): %s, error %u, %u bytes: %08x %08x %08x %08x %08x %08x %08x %08x", DTD_PLANE, in, ok ? "ok" : "failed", dtd_error, got,
        out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);
  }
  LOG("[dim] DTD1 %x: the driver's register table, by number; 368 is DSYSR, 407 + 22 a layer is its MR, if the table is as DTD.dll's code says", DTD_REG_READ);
  dtd_regs(h, 368, 39);
  for (u32 n = 0; n < 8; n++) dtd_regs(h, 407 + 22 * n, 24);
  CloseHandle(h);
}

static void probe_memory(const plane *p, int n)        /* what a layer that may be drawn in shows now: read, through a map of its own, and not kept */
{
  for (int i = 0; i < n; i++) {
    if (p[i].why || p[i].bytes == 0) continue;
    u32 bytes = p[i].bytes < 65536 ? p[i].bytes : 65536, used = 0, first[16] = { 0 };
    volatile u32 *va = (volatile u32 *)map(p[i].at, bytes);
    if (!va) continue;
    for (u32 k = 0; k < bytes / 4; k++) { u32 v = va[k]; used += v != 0; if (k < 16) first[k] = v; }
    unmap((u8 *)va);
    LOG("[dim] layer %d at %x: %u of the first %u words are not 0; the first: %08x %08x %08x %08x %08x %08x %08x %08x", p[i].n, p[i].at, used, bytes / 4, first[0], first[1], first[2], first[3], first[4], first[5], first[6], first[7]);
  }
}

static void probe_report(int full)
{
  static plane p[MOST_PLANES];
  LOG("[dim] the iPhone guides a route: %d (1 yes, 0 no, -1 not known here)", carplay_guiding());
  if (!full) { say_changes(); return; }
  LOG("[dim] ---- probe ---- the display library of a 3.2: %s, the unit's memory: %s", LoadLibraryW(L"libomxr_core.dll") ? "there" : "not there", memory ? "there" : "not there");
  if (!identify()) return;                             /* PRR again; the chip does not change */
  if (!clock_runs()) { LOG("[dim] clock %x: the display unit has none, and is not read", stopped); return; }
  int n = planes(p, 1);
  LOG("[dim] outputs of the size of a driver display: %d", drivers);
  if (!chip->zephyre) { probe_registers(); probe_driver(); probe_memory(p, n); }
  if (carplay_plane) { video_look(); picture_look(1); }      /* the car's decoder: the renderer's picture, and where the decoder's own lies, read through a map that is only read */
  say_changes();
}

static void probe_loop(int *end)
{
  u32 round = 0, next = 0, printed = 0;
  if (!du_open()) { *end = DISPLAY_NONE; return; }
  sample(0);
  memset(changes, 0, sizeof changes);
  logged = 0;
  for (;;) {
    u32 t = GetTickCount();
    if (wanted != DISPLAY_PROBE) break;
    if (!clock_runs()) { LOG("[dim] clock %x: the display unit has none, and is not read", stopped); Sleep(1000); continue; }
    u32 digest = sample(1);
    if (carplay_plane && round) picture_look(0);       /* a new address of the decoder's, as it turns its buffers: once each */
    if (!round || (int)(t - next) >= 0) {              /* once, and then every 30 seconds: all of it if the layers have changed, or now and then */
      int full = !round || digest != printed || round % FULL_EVERY == 0;
      LOG("[dim] probe %u: %s", round, full ? "all of it" : "the layers are as they were");
      probe_report(full);
      printed = digest; next = t + PROBE_MS; round++;
    }
    Sleep(WATCH_MS);
  }
  LOG("[dim] probe over after %u reports; nothing was written", round);
}

/* ---- the thread ---- */
static DWORD show_thread(void *unused)
{
  int what = wanted, end = DISPLAY_OFF;
  (void)unused;
  touch_stack(8);
  if (what == DISPLAY_PROBE) probe_loop(&end);
  else if (du_open()) draw_loop(&end);
  else end = DISPLAY_NONE;
  if (what != DISPLAY_PROBE) put_back();               /* nothing, if it was not begun */
  pictures_release();
  if (end == DISPLAY_NONE) failed_mode = what;         /* not asked again until it is turned off */
  display_state = end;
  running = 0;
  return 0;
}

void display_show(int what)                            /* DISPLAY_...; 0: off */
{
  if (!what) { wanted = 0; failed_mode = 0; return; }
  wanted = what;
  if (running) return;                                 /* a thread of another kind ends itself, and the next look starts this one */
  running = 1;
  display_state = what;
  if (!thread_start("driver display", show_thread, 0, 0, 254)) { running = 0; display_state = DISPLAY_NONE; failed_mode = what; }
}

void display_end(void)
{
  display_show(0);
  for (u32 t = GetTickCount(); running && GetTickCount() - t < 1500; ) Sleep(10);
}

void display_poll(void)
{
  static int said;
  int want = DISPLAY_OFF;
  if (carplay_live == LIVE_YES && carplay_w) {
    want = setting[SET_DIM] == DIM_ON ? DISPLAY_DRAW : setting[SET_DIM] == DIM_PROBE ? DISPLAY_PROBE : DISPLAY_OFF;
    if (want == DISPLAY_DRAW && carplay_plane && !said) { said = 1; LOG("[dim] the car's decoder is in use: the card is read from its picture"); }
  } else said = 0;
  if (!want) { if (wanted || failed_mode) display_show(0); return; }
  if (want == failed_mode) return;
  if (wanted != want || !running) display_show(want);
}
