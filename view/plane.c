/* plane.c - the car's own decoder on an IHU 3.0, as carplay.c uses it: the unit's filters decode the pictures and show them on its video plane, which
 * lies under the window (graph30.c). No picture comes back to the program; video_pictures counts those that the plane has shown.
 *
 *   carplay.c -> plane_push -> the queue in graph30.c -> [graph thread] -> the unit's filters
 *
 * Joining the filters can take seconds, so it is done on a thread of its own. The queue takes pictures from plane_start() on.
 * From CarPlay Core (nis057489, GPL-2.0, core/plane.c), changed: when the filters do not join, carplay.c is told (plane_failure) and the
 * processor decodes that connection, where Core ended CarPlay. */
#include "unit.h"
#include "graph30.h"

static lock lk;
static HANDLE work, shut_event;
static struct { int w, h, x, cw; } want;
static volatile int asked, wanted, shut_for;           /* asked: counts start and stop. shut_for: up to which of them the filters have been let go */
static volatile int joining, joined, failure;          /* failure: PLANE_... */
static unsigned seen, ever_given, given_then, shown_then;
static char trouble[120];

static void why_not(void)
{
  fmt(trouble, sizeof trouble, "%s", graph30_error());
}

void plane_round(int looked)                           /* counts the pictures, and sees whether the filters still work */
{
  if (looked) graph30_tidy();
  if (!joined) return;
  lock_in(&lk);
  if (joined) {
    unsigned shown = graph30_shown();
    int state = graph30_state();
    video_pictures += shown - seen; seen = shown;
    if ((state == G30_FAILED || state == G30_HUNG) && failure != PLANE_BROKEN) {
      failure = PLANE_BROKEN; why_not();
      LOGE("[plane] there will be no picture: %s", trouble);
    }
  }
  lock_out(&lk);
}

static void let_go(void)
{
  if (!joined) return;
  plane_round(0);                                      /* the last ones count too */
  lock_in(&lk); joined = 0; lock_out(&lk);
  if (!graph30_close()) { why_not(); LOGE("[plane] the unit's filters do not let go: %s", trouble); failure = PLANE_BROKEN; }
}

static int join(void)                                  /* 0: not now, as the car has a picture of its own up, the camera's for one */
{
  u32 t = GetTickCount();
  lock_in(&lk); int w = want.w, h = want.h, x = want.x, cw = want.cw; lock_out(&lk);
  joining = 1;
  int r = graph30_open(w, h, x, cw, FULL_W, FULL_H);
  lock_in(&lk); seen = 0; joined = r > 0; lock_out(&lk);
  joining = 0;
  if (r > 0) LOG("[plane] joining the unit's filters took %u ms; %d pictures wait", GetTickCount() - t, graph30_waiting());
  if (!r) { why_not(); LOGE("[plane] the unit's filters do not join: %s", trouble); graph30_close(); failure = PLANE_NO_OPEN; }      /* what was made of them goes */
  return r >= 0;
}

static DWORD plane(void *unused)
{
  int done = 0, later = 0;
  (void)unused;
  touch_stack(8);
  for (;;) {
    WaitForSingleObject(work, later ? 1000 : 0xFFFFFFFFu);
    later = 0;
    if (done != asked) {
      done = asked;
      let_go();
      shut_for = done; SetEvent(shut_event);
    }
    if (wanted && done == asked && !joined && !failure && graph30_waiting()) later = !join();
    if (done != asked) SetEvent(work);
  }
  return 0;
}

void plane_start(int w, int h, int x, int cw)
{
  if (!work) {
    lock_init(&lk);
    shut_event = CreateEventW(0, 0, 0, 0); work = CreateEventW(0, 0, 0, 0);
    thread_start("plane", plane, 0, 256 * 1024, 246);
  }
  lock_in(&lk);
  want.w = w; want.h = h; want.x = x; want.cw = cw;
  graph30_expect(w, h);
  failure = PLANE_OK; wanted = 1; asked++;
  lock_out(&lk);
  SetEvent(work);
}

void plane_push(const u8 *p, u32 n)
{
  if (!wanted) return;
  ever_given++;
  graph30_give(p, n);
  if (!joined) SetEvent(work);
}

void plane_stop(void)
{
  if (!work) return;
  lock_in(&lk); wanted = 0; asked++; graph30_expect(0, 0); lock_out(&lk);
  SetEvent(work);
}

void plane_closed(void)
{
  enum { MOST_MS = 11000 };                            /* joining is not broken off, and has ten seconds itself */
  u32 t = GetTickCount();
  if (work) {
    plane_stop();
    while (shut_for != asked && GetTickCount() - t < MOST_MS) WaitForSingleObject(shut_event, 50);
    if (shut_for != asked) LOGE("[plane] the filters are not let go");
  }
  LOG("[plane] closed, waited for %u ms", GetTickCount() - t);
}

int plane_joining(void) { return joining; }

int plane_failure(const char **why)
{
  if (why) *why = trouble;
  return failure;
}

/* every ten seconds, from carplay.c: what was given to the filters, what the plane showed, and what waits, in the filters' queue and in ours */
void plane_report(u32 here)
{
  unsigned shown = graph30_shown();
  if (shown < shown_then) shown_then = 0;              /* the filters were made anew: their count began again */
  LOG("[plane] in ten seconds: %u pictures given, %u shown; %d wait in the filters' queue, %u in the app's; the display: %s", ever_given - given_then, shown - shown_then,
      graph30_waiting(), here, graph30_covered() ? "taken by the car" : "ours");
  given_then = ever_given; shown_then = shown;
}
