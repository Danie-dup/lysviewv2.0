/* shell.cpp - the app's dealings with the unit's HMI: where on the screen it may draw, and when. Also what goes
 * between the page (qml/) and the rest: the buttons, and how things stand.
 *
 * From SPAppstore, view/shell.cpp, by way of SensusAuto and SensusMirror. The sequence follows sls13n's sensus-sdk.
 *
 * Built with ihu/toolchain.py and no Qt headers, so the object that receives Qt signals has its
 * meta-object written out by hand below (what moc would generate for a class with six slots). */
#include "view.h"
#include "web.h"
#include "tile_text.h"

/* ---- meta-object of ViewShell ------------------------------------------------ */

static const struct {
  QByteArrayData data[8];
  char chars[56];
} shell_strings = {
  { /* offset = where the text starts, counted from its own entry */
    { -1, 9, 0, 8 * 16 - 0 * 16 + 0 },       /* 0 "ViewShell" */
    { -1, 6, 0, 8 * 16 - 1 * 16 + 10 },      /* 1 "onWill" */
    { -1, 0, 0, 8 * 16 - 2 * 16 + 17 },      /* 2 "" */
    { -1, 5, 0, 8 * 16 - 3 * 16 + 18 },      /* 3 "onDid" */
    { -1, 7, 0, 8 * 16 - 4 * 16 + 24 },      /* 4 "onFrame" */
    { -1, 6, 0, 8 * 16 - 5 * 16 + 32 },      /* 5 "onFull" */
    { -1, 9, 0, 8 * 16 - 6 * 16 + 39 },      /* 6 "onCommand" */
    { -1, 6, 0, 8 * 16 - 7 * 16 + 49 },      /* 7 "onDraw" */
  },
  "ViewShell\0onWill\0\0onDid\0onFrame\0onFull\0onCommand\0onDraw"
};

static const unsigned shell_data[] = {
  7,        /* revision */
  0,        /* class name */
  0, 0,     /* class info */
  6, 14,    /* methods: count, offset */
  0, 0,     /* properties */
  0, 0,     /* enums */
  0, 0,     /* constructors */
  0,        /* flags */
  0,        /* signal count */
  /* slots: name, argc, parameters, tag, flags (public slot) */
  1, 0, 44, 2, 0x0a,
  3, 0, 45, 2, 0x0a,
  4, 0, 46, 2, 0x0a,
  5, 0, 47, 2, 0x0a,
  6, 0, 48, 2, 0x0a,
  7, 0, 49, 2, 0x0a,
  /* parameters: return type only (QMetaType::Void) */
  43, 43, 43, 43, 43, 43,
  0
};

class ViewShell;
static void shell_static_metacall(QObject *o, QMetaObject::Call c, int id, void **a);
static QMetaObject shell_meta = { { 0 /* QObject's, set at start */, &shell_strings, shell_data, shell_static_metacall, 0, 0 } };

/* ---- the collapsed tile ----------------------------------------------------------- */

/* What the home screen shows while the app's tile is collapsed, or another app is in it, is what the app itself
 * registers: a name and a picture (QIVIBuiltInSystemUI::registerAppDescriptions). The manifest's icons are for the
 * menu. The unit draws the last description over the open app too, so there it has to be empty. (As in sls13n's
 * sensus-capture, MIT licence, whose tile shows both on a car.)
 * The three strings are passed as addresses, and the function called destroys them. Each text has room for 63 bytes.
 * The name says something useful on its own (tile_text.c: a warning of the car, or CarPlay and how the car stands). What the second string is
 * is not known: the first of the two is called "spoken" in the call, and the radio's tile has two lines ("JACRANDA", "Your No.1 Feel Good Station").
 * So it gets a second line, which the log says was given, and the name does not depend on it. */
typedef void (*register_fn)(void *ui, void *name, void *spoken, void *picture, int slider, unsigned, unsigned, unsigned, int);
static register_fn register_app;
static wchar_t tile_picture[320];

static void put_text(void *at, const wchar_t *s) { new (at) QString(QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s))); }

enum { TILE_AGAIN_MS = 5000 };                          /* the tile's words are looked at again no sooner than this after they were given */
static char tile_name[TILE_TEXT], tile_second[TILE_TEXT];      /* what was last given, UTF-8 */
static unsigned tile_at;                               /* when */

static void tile_now(char *name, char *second)
{
  tile_text(name, second, car_says, carplay_link == LINK_PHONE ? TILE_IPHONE : carplay_link == LINK_READY ? TILE_NO_IPHONE : TILE_NO_CARPLAY);
}

static void widen(wchar_t *to, const char *utf8)       /* only one- and two-byte characters are in tile_text.c's words */
{
  int o = 0;
  for (const u8 *p = (const u8 *)utf8; *p && o < TILE_TEXT - 1; p++) {
    if ((*p & 0xE0) == 0xC0 && p[1]) { to[o++] = (wchar_t)((p[0] & 0x1F) << 6 | (p[1] & 0x3F)); p++; }
    else to[o++] = *p;
  }
  to[o] = 0;
}

static void describe(QIVIBuiltInSystemUI *ui, bool collapsed)
{
  void *text[3];
  wchar_t name[TILE_TEXT], second[TILE_TEXT];
  if (!register_app) return;
  tile_at = GetTickCount();
  if (collapsed) { tile_now(tile_name, tile_second); widen(name, tile_name); widen(second, tile_second); }
  else tile_name[0] = tile_second[0] = 0;
  put_text(&text[0], collapsed ? name : L"");
  put_text(&text[1], collapsed ? second : L"");
  put_text(&text[2], collapsed ? tile_picture : L"");
  register_app(ui, &text[0], &text[1], &text[2], 0, 0, 0, 0, 0);
  if (collapsed) LOG("[view] tile: name and picture given; name \"%s\", second line \"%s\"", tile_name, tile_second);
  else LOG("[view] tile: cleared, the app is open");
}

/* the words of the tile are different from what was given, and it was given a while ago */
static bool tile_changed()
{
  char name[TILE_TEXT], second[TILE_TEXT];
  if (GetTickCount() - tile_at < TILE_AGAIN_MS) return false;
  tile_now(name, second);
  return !str_eq(name, tile_name) || !str_eq(second, tile_second);
}

static bool same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

enum { SET_FROM = 20 };                                   /* the page's commands from here on are settings */
enum { WEB_TOP = 100 };                                  /* where the page begins in the app: below qml/Browser.qml's address line */

/* ---- the handshake --------------------------------------------------------------- */

class ViewShell : public QObject {
public:
  QQuickView *const view;

  ViewShell(QQuickView *v, QIVIBuiltInSystemUI *ui)
    : QObject(0), view(v), sysui(ui), timer(0), ticks(0), changing(false), allowed(false), loaded(false), frames(0), blank(0), beat(0),
      described(0), beats(0), seen(0), shown(0), last() {}

  const QMetaObject *metaObject() const override { return &shell_meta; }
  void *qt_metacast(const char *name) override { return name && same(name, "ViewShell") ? this : QObject::qt_metacast(name); }
  int qt_metacall(QMetaObject::Call c, int id, void **a) override
  {
    id = QObject::qt_metacall(c, id, a);
    if (id < 0) return id;
    if (c == QMetaObject::InvokeMetaMethod) {
      if (id < 6) shell_static_metacall(this, c, id, a);
      id -= 6;
    }
    return id;
  }

  QObject *root() { return reinterpret_cast<QObject *>(view->rootObject()); }
  void set(const char *name, int v) { if (root()) root()->setProperty(name, QVariant(v)); }
  void set_text(const char *name, const u16 *s) { if (root()) root()->setProperty(name, QVariant(QString::fromWCharArray(s, (int)ihu_wcslen((const wchar_t *)s)))); }
  void set_ascii(const char *name, const char *s)
  {
    u16 w[280];
    int i = 0;
    while (i < 279 && s[i]) w[i] = (u8)s[i], i++;
    w[i] = 0;
    set_text(name, w);
  }
  /* The HMI is about to change this app's place, or the user has begun to swipe to another pane: say "go
   * ahead" and stay on the screen, as Volvo's own apps do. onDid says how it ended. */
  void onWill()
  {
    LOG("[view] notifyWillSetWidgetState");
    changing = true;
    described = 0;                                     /* given anew after every change, as the unit may have shown another app */
    watch();
    sysui->reportWillSetWidgetStateCompleted(QIVIBuiltInSystemUI::PausingResultNoCapture);
  }

  /* the change is done: take the new place and report at once */
  void onDid()
  {
    LOG("[view] notifyDidSetWidgetState");
    changing = false;
    applyLayout();
    sysui->reportDidSetWidgetStateCompleted(QIVIBuiltInSystemUI::DrawingResultFirstDrawCompleted);
    watch();
  }

  void onFrame() { screen_swapped(); if (!frames++) LOG("[view] first frame drawn"); }

  void onFull()
  {
    LOG("[view] full screen asked for");
    if (sysui) sysui->requestFullScreenView();
  }

  /* command(int what, int value) of main.qml */
  void onCommand(void **a)
  {
    if (!a || !a[1] || !a[2]) return;
    int what = *(int *)a[1], v = *(int *)a[2];
    if (what < WEB_CHAR) LOG("[view] button %d, %d", what, v);      /* not what is typed */
    if (what >= SET_FROM && what < SET_FROM + SETTINGS) {
      settings_set(what - SET_FROM, v);
      if (what - SET_FROM <= SET_RATE) carplay_resize();      /* the next connection of the iPhone is told */
    }
    else if (what == 1) carplay_resize();
    else if (what == 2) carplay_show(v);
    else if (what == 3) carplay_press();
    else if (what == 8) car_normal();
    else if (what >= WEB_OPEN) {
      if (what == WEB_OPEN && v != 0) web_height = v;
      if (what == WEB_HEIGHT) web_height = v;
      web_command_in(what, what == WEB_OPEN && v ? 1 : v);
      if (what == WEB_OPEN) { web_open = v != 0; web_command_in(WEB_HEIGHT, web_height); }
      if (what == WEB_OPEN || what == WEB_HEIGHT) show();
    }
  }

  /* the QML is there: show the window if the unit already gave the app its place */
  void start()
  {
    loaded = true;
    beat = startTimer(10, Qt::CoarseTimer);
    if (!sysui) {                                      /* no way to ask the unit: just show it */
      last.x = 10; last.y = 56; last.width = 748; last.height = 856; last.layoutState = 4;
      place(last);
      render(true);
      return;
    }
    applyLayout();
    watch();
  }

  /* The window covers the whole screen and stays there; the app moves inside it (qml/main.qml). */
  void applyLayout()
  {
    if (!sysui) return;
    SystemUI_LayoutInfo l = sysui->getWidgetAttribute();
    int now = l.layoutState == 2 ? 1 : 2;
    if (described != now) { described = now; describe(sysui, now == 1); }
    if (changing && l.layoutState != 3 && l.layoutState != 4) return;      /* on its way out: as it is until onDid */
    if (l.x != last.x || l.y != last.y || l.width != last.width || l.height != last.height || l.secondaryY != last.secondaryY || l.layoutState != last.layoutState) {
      last = l;
      LOG("[view] layout x=%d y=%d w=%d h=%d free from %d,%d state=%u", l.x, l.y, l.width, l.height, l.secondaryX, l.secondaryY, l.layoutState);
      place(l);
    }
    render(l.layoutState == 3 || l.layoutState == 4);    /* on the home screen, full screen */
  }

  void place(const SystemUI_LayoutInfo &l)
  {
    int top = l.layoutState == 3 && l.secondaryY > l.y && l.secondaryY < l.y + l.height - 100 ? l.secondaryY : l.y;     /* a banner of the unit covers what is above */
    free_top = top;
    set("safeX", l.x); set("safeY", l.y); set("safeWidth", l.width); set("safeHeight", l.height); set("freeY", top); set("layoutState", (int)l.layoutState);
    show();
  }

  /* where the phone's picture is: in full view, or in the half tile on the home screen (state 3) if the setting says so; 0: nowhere */
  int view_of_picture() const { return last.layoutState == 4 ? VIEW_FULL : last.layoutState == 3 && setting[SET_TILE] ? VIEW_TILE : VIEW_NONE; }
  int picture_key() const { return view_of_picture() != VIEW_NONE && carplay_live == LIVE_YES ? carplay_w * 4096 + carplay_h + view_of_picture() * 0x10000000 : 0; }

  /* The tile shows the lower part of the picture at the size it has, as wide as the tile: the picture's bottom is on the tile's bottom, and
   * what is above `freeY` (where the unit's banner covers) or above the picture is clipped. */
  void place_in_tile()
  {
    int bottom = last.y + last.height, x = last.x + (last.width - carplay_w) / 2, top = free_top > last.y ? free_top : last.y, y = bottom - carplay_h;
    screen_clip(x, top > y ? top : y, carplay_w, bottom - (top > y ? top : y));
    screen_place(x, y, carplay_w, carplay_h, 0);
  }

  /* the phone's picture is only there in full view, and in the tile */
  void show()
  {
    int where = view_of_picture();
    bool full = where == VIEW_FULL;
    carplay_view(viewed = where);
    shown = picture_key();
    bool web = full && !shown && web_open && web_state >= WEB_LOADING;
    web_shown = web;
    screen_clip(0, 0, 0, 0);
    if (shown && !full) place_in_tile();
    else if (shown) screen_place(carplay_x, carplay_y, carplay_w, carplay_h, 0);
    else if (web) screen_place(last.x, last.y + WEB_TOP, WEB_W, web_height, 1);
    else screen_place(0, 0, 0, 0, 0);
    set("live", carplay_live); set("pictureHeight", shown ? carplay_h : 0);
    view->quickWindow()->update();
  }

protected:
  /* right after a change the unit may not have settled the place yet: ask again for six seconds */
  void timerEvent(QTimerEvent *e) override
  {
    if (e->timerId() == beat) { onBeat(); return; }
    applyLayout();
    /* shown for two seconds and nothing drawn: the window is hidden and shown again, which brought the first frame of SPAppstore's early versions */
    if (allowed && !frames && ++blank % 8 == 0) {
      LOG("[view] no frame drawn yet: the window is shown again");
      view->window()->hide();
      view->window()->show();
      view->window()->requestActivate();
      if (blank < 40) ticks = 24;
    }
    if (--ticks <= 0 && timer) { killTimer(timer); timer = 0; LOG("[view] settled: state %u, %u frames drawn", last.layoutState, frames); }
  }

private:
  /* a hundred times a second: a new picture is reason to draw the window again. Five times a second: how things stand */
  void onBeat()
  {
    if (shown != picture_key() || viewed != view_of_picture()) show();
    if (shown && allowed && seen != video_pictures) { seen = video_pictures; view->quickWindow()->update(); }
    web_beat();
    if (web_shown != (web_open && last.layoutState == 4 && !shown && web_state >= WEB_LOADING)) show();
    if (web_shown && allowed && web_seen != web_picture()) { web_seen = web_picture(); view->quickWindow()->update(); }
    if (beats++ % 20) return;
    display_poll();                                    /* the driver display follows the setting and CarPlay's picture */
    set("webState", web_state); set("webProgress", web_progress()); set("webTyping", web_typing());
    const u16 *url = 0, *title = 0;
    unsigned text = web_text(&url, &title);
    if (text != web_words && url) { web_words = text; set_text("webUrl", url); set_text("webTitle", title); }
    static int photo;
    if (photo != car_photo) { photo = car_photo; set("photo", 0); set("photo", 1); }      /* 0 first, so that it is read again */
    int chosen = 0;
    for (int i = 0; i < SETTINGS; i++) chosen |= setting[i] << (i > SET_DIM ? i + 1 : i);      /* the driver display has two bits: the ones after it begin one higher */
    set("chosen", chosen); set("rate", video_rate); set("took", video_took);
    set("car", carplay_link); set("size", carplay_size); set("live", carplay_live);
    if (beats % 100 == 1) { car_beat(); set_ascii("carSays", car_says); }      /* about once a second */
    if (sysui && described == 1 && tile_changed()) describe(sysui, true);      /* the tile is collapsed: its words follow the car and the iPhone, not too often */
  }

  void watch()
  {
    ticks = 24;
    if (!timer) timer = startTimer(250, Qt::CoarseTimer);
  }

  void render(bool on)
  {
    if (on == allowed || (on && !loaded)) return;
    allowed = on;
    LOG("[view] window %s", on ? "shown" : "hidden");
    if (!on) { view->window()->hide(); return; }
    view->window()->show();
    view->window()->requestActivate();
  }

  QIVIBuiltInSystemUI *sysui;
  int timer, ticks;
  bool changing, allowed, loaded;
  unsigned frames, blank;
  int beat;                                            /* the timer of onBeat */
  int described;                                       /* the tile: 0 to be given, 1 name and picture, 2 empty */
  unsigned beats, seen;
  int viewed = VIEW_NONE;                              /* what carplay_view was last told */
  int shown;                                           /* the size of the picture that is on the screen, 0: none */
  bool web_open = false, web_shown = false;            /* the browser's page is open; its picture is on the screen */
  int web_height = 0;
  unsigned web_seen = 0, web_words = 0;
  SystemUI_LayoutInfo last;
  int free_top = 0;                                    /* where the app's place is free of the unit's banner: freeY of the page */
};

static void shell_static_metacall(QObject *o, QMetaObject::Call c, int id, void **a)
{
  ViewShell *s = static_cast<ViewShell *>(o);
  if (c != QMetaObject::InvokeMetaMethod) return;
  if (id == 0) s->onWill();
  else if (id == 1) s->onDid();
  else if (id == 2) s->onFrame();
  else if (id == 3) s->onFull();
  else if (id == 4) s->onCommand(a);
  else if (id == 5) screen_draw();                     /* on Qt's drawing thread: touches nothing of the object */
}

static bool link_signal(QObject *sender, const char *signal, QObject *receiver, const char *slot, const char *what, Qt::ConnectionType how = Qt::AutoConnection)
{
  /* "2" and "1" are what Qt's SIGNAL() and SLOT() macros put in front */
  QMetaObject::Connection c = QObject::connect(sender, signal, receiver, slot, how);
  LOG("[view] connect %s: %s", what, c.d_ptr ? "ok" : "FAILED");
  return c.d_ptr != 0;
}

/* ---- IVIExtension.dll, loaded while running ------------------------------------------ */

struct LateImport { void **slot; const char *name; };
extern "C" LateImport late_IVIExtension[];                /* made by ihu/toolchain.py from qt.imports */

static bool load_ivi()
{
  HANDLE m = LoadLibraryW(L"IVIExtension.dll");
  if (!m) { LOG("[view] IVIExtension.dll cannot be loaded, error %u", GetLastError()); return false; }
  for (LateImport *f = late_IVIExtension; f->slot; f++) {
    wchar_t w[200];
    int i = 0;
    for (; f->name[i] && i < 199; i++) w[i] = (wchar_t)f->name[i];
    w[i] = 0;
    *f->slot = GetProcAddressW(m, w);
    if (!*f->slot) { LOG("[view] IVIExtension.dll has no %s", f->name); return false; }
  }
  register_app = (register_fn)GetProcAddressW(m, L"?registerAppDescriptions@QIVIBuiltInSystemUI@@QAAXVQString@@00W4SliderType@1@III_N@Z");
  if (!register_app) LOG("[view] IVIExtension.dll cannot register a name for the tile");
  wsprintfW(tile_picture, L"%sapp\\tile_icon.png", g_base);
  LOG("[view] IVIExtension.dll loaded");
  return true;
}

/* ---- setting it up ------------------------------------------------------------------- */

ViewShell *shell_start(QQuickView *view)
{
  QIVIBuiltInSystemUI *sysui = load_ivi() ? new (ihu_alloc(1024)) QIVIBuiltInSystemUI() : 0;
  shell_meta.d.superdata = qobject_meta_import;
  ViewShell *shell = new (ihu_alloc(sizeof(ViewShell) + 64)) ViewShell(view, sysui);
  link_signal(view->object(), "2frameSwapped()", shell, "1onFrame()", "frameSwapped", Qt::DirectConnection);
  if (screen_start()) link_signal(view->object(), "2afterRendering()", shell, "1onDraw()", "afterRendering", Qt::DirectConnection);
  if (sysui) {
    link_signal(sysui->object(), "2notifyWillSetWidgetState()", shell, "1onWill()", "notifyWillSetWidgetState");
    link_signal(sysui->object(), "2notifyDidSetWidgetState()", shell, "1onDid()", "notifyDidSetWidgetState");
    SystemUI_StartUpInfo st = sysui->requestGetStartUpInformation();
    LOG("[view] start-up info: resume=%u category=%u audio=%u", st.isResume, st.appCategory, st.audioPriority);
    sysui->requestSwitchImageOperationOnTile(true);
  }
  return shell;
}

void shell_qml_loaded(ViewShell *shell)
{
  QObject *root = reinterpret_cast<QObject *>(shell->view->rootObject());
  if (root) {
    link_signal(root, "2fullScreenAsked()", shell, "1onFull()", "fullScreenAsked");
    link_signal(root, "2command(int,int)", shell, "1onCommand()", "command");
  }
  else LOG("[view] the QML did not load");
  shell->start();
}
