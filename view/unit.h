/* unit.h - what the files of CarPlay+ share. Everything here is C; the window is C++ (shell.cpp). */
#pragma once
#include <ihu/ihu.h>
#include "util.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- log.c ---- */
enum { LOG_ERROR, LOG_INFO, LOG_DETAIL };
void log_start(void);                                  /* data\out\view-NNNN.log */
void log_run(void);                                    /* the thread that writes it */
void log_sync(void);                                   /* waits until everything is on the disk: before a step that may end badly */
extern volatile int car_photo;                         /* goes up when there is a new data\\car.png, the owner's picture of the car */
void log_export(void);                                 /* copy the log to \UH*\lysview\log.txt on any stick that has a lysview folder */
void log_line(int level, const char *f, ...);          /* from any thread, never waits for the disk */
#define LOGE(...) log_line(LOG_ERROR, __VA_ARGS__)
#define LOG(...) log_line(LOG_INFO, __VA_ARGS__)
#define LOGD(...) log_line(LOG_DETAIL, __VA_ARGS__)
extern const wchar_t *g_data;                          /* "...\0x000000B9\data\" */
extern wchar_t g_out[300];                             /* "...\0x000000B9\data\out" */
extern wchar_t g_base[260];                            /* "...\0x000000B9\" */

typedef struct { int cs[8]; } lock;                    /* CRITICAL_SECTION */
#define lock_init(l) InitializeCriticalSection(l)
#define lock_in(l) EnterCriticalSection(l)
#define lock_out(l) LeaveCriticalSection(l)
HANDLE thread_start(const char *name, DWORD (*fn)(void *), void *arg, DWORD stack, int priority);     /* 251: normal; smaller is more urgent */
int thread_priority(HANDLE thread, int priority);
void *dll_function(HANDLE dll, const char *name);      /* with a line in the log if it is not there */
HANDLE dll_load(const char *name);
extern void *(*copy_fast)(void *, const void *, size_t);    /* the unit's own memcpy */
void touch_stack(int pages);                           /* before a function with large frames runs on a thread */

/* ---- settings.c: what the page lets one choose, kept in data\\settings ---- */
enum { SET_SHARP, SET_RATE, SET_CORES, SET_DRAWING, SET_FIRST, SET_THIRD, SET_DIM, SET_AUTO, SET_DECODER, SET_OWNPIC, SETTINGS };
enum { DIM_OFF, DIM_PROBE, DIM_ON };                   /* the values of SET_DIM, the only one that is not 0 or 1 */
/* SHARP 1: the iPhone draws 1.5 times as fine; RATE 1: 60 pictures a second are asked for, not 30; CORES 1: two pictures are decoded at a time;
 * DRAWING 1: the quickest way to hand a picture to OpenGL is looked for, 0: the plain one; FIRST 1: the picture goes before other programs;
 * THIRD 1: with CORES, three pictures are decoded at a time; DIM: the driver display, DIM_OFF, DIM_PROBE (only looks and logs) or DIM_ON (shows the next turn);
 * AUTO 1: CarPlay opens by itself in full view, as soon as an iPhone is connected (qml/main.qml does it; on by default);
 * DECODER 0: the car's own decoder, which is used on an IHU 3.0 only (plane.c, graph30.c); 1: the processor's (video.c), as before. From the next CarPlay on.
 * OWNPIC 1: with the driver display not off, try the iPhone's own instrument-cluster picture (CarPlay stream 111, view/second30.c, IHU 3.0 only) before
 * falling back to the copied card; OFF by default (CarPlay+ 1.3.2: an experiment that patches DiPO.exe's own DipoClient.dll in memory and crashed CarPlay
 * on run9 - the owner opts in). A new one goes to the end: what is kept is in this order */
extern volatile int setting[SETTINGS];
void settings_load(void);
void settings_set(int which, int to);
/* ---- carplay.c ---- */
enum { FULL_X = 10, FULL_Y = 56, FULL_W = 748, FULL_H = 856 };       /* the place an app gets in full view */
enum { LINK_OTHER = -2, LINK_CLOSED, LINK_NONE, LINK_READY, LINK_PHONE };
enum { LIVE_NO_PLANE = -5, LIVE_NO_DECODER = -4, LIVE_NO_PICTURE, LIVE_NO_ANSWER, LIVE_NO_RING, LIVE_NO, LIVE_ASKED, LIVE_YES };
extern volatile int carplay_link;                      /* the unit's CarPlay program: not the one we know, cannot be reached, not found yet, there, there with an iPhone */
extern volatile int carplay_size;                      /* 0: the unit's own; 1: ours from the next connection on; 2: ours; 3: the unit's own from the next connection on */
extern volatile int carplay_live;                      /* below 0: why it ended */
extern volatile int carplay_plane;                     /* 1: this picture is the car's own decoder's, on the unit's video plane under the window: nothing is drawn for it */
extern volatile int carplay_x, carplay_y, carplay_w, carplay_h;      /* where the picture is. carplay_w 0: there is none */
int carplay_guiding(void);                             /* only an IHU 3.0: 1: the iPhone guides a route, 0: it does not, -1: not known. Reads DiPO.exe, writes nothing */
void carplay_start(void);
void carplay_resize(void);                             /* the full size, for the next iPhone that connects; carplay_start does it too */
void carplay_show(int on);                             /* it is shown whenever the app is in full view, until 0 or until it fails */
void carplay_full(int on);                             /* whether the app is in full view */
void carplay_press(void);                              /* a finger has come down on the picture */
void carplay_end(void);                                /* before the program ends: the unit's own size again */

void set_start_codes(u8 *p, u32 n);                    /* in place of each unit's length */
/* ---- video.c ---- */
extern volatile int video_failed;                      /* 1: the decoder cannot be had */
extern volatile int video_broken;                      /* 1: a picture was not whole, and none can be shown until the next key picture, which the phone only sends when it begins anew */
extern volatile unsigned video_pictures;               /* how many have been decoded */
void video_start(int width, int height, int crop_x, int crop_y, int crop_w, int crop_h);     /* a new stream */
void video_push(const u8 *p, u32 n, u32 ts, int config);
int video_room(void);                                  /* how many more video_push takes now */
void video_stop(void);
extern volatile int video_rate, video_took;            /* of the last 300: pictures in ten seconds, ms from in to out (0: the unit's decoder does it) */
/* the newest picture; 0: none. Drawing thread only; it stays valid until the next call. */
typedef struct { const u8 *y, *u, *v; int row, uv_row, w, h, fresh; } video_picture;      /* row, uv_row: bytes in a row, perhaps more than are seen. v 0: u has pairs of both */
int video_take(video_picture *p);
/* For display.c, any thread: the size of the newest picture, 0: there is none */
int video_dims(int *w, int *h);
/* A piece of the newest picture, copied: w x h of brightness, then w/2 x h/2 of U, then of V, with no gaps. x, y, w, h even. 0: there is no such picture.
 * number: how many pictures had been decoded then */
int video_crop(int x, int y, int w, int h, u8 *out, u32 room, unsigned *number);

/* The same decoder, for the iPhone's own instrument-cluster picture (CarPlay stream 111, view/second30.c) while the car's own decoder (plane.c) shows the main picture and this one is idle.
 * The main picture always has the first claim: video_start takes the decoder over from it, and video_stop does not end the second stream's use. Its pictures are counted in
 * video_second_pictures, not in video_pictures (carplay.c watches that for the main stream). Only one of the two is ever in use. */
extern volatile unsigned video_second_pictures;
int video_second_free(void);                           /* 1: the main picture is not using video.c now (and a second stream may start) */
int video_second_start(int width, int height, int crop_x, int crop_y, int crop_w, int crop_h);      /* 0: the main picture is using it */
int video_second_push(const u8 *p, u32 n, u32 ts, int config);      /* 0: it is not the second stream's any more (the main picture took the decoder): stop pushing */
void video_second_stop(void);
int video_second_owns(void);                           /* 1: the second stream has started and has not been stopped or put out of the decoder */
int video_second_dims(int *w, int *h);                 /* as video_dims and video_crop, for the second stream's newest picture; 0: there is none (or the decoder is the main picture's) */
int video_second_crop(int x, int y, int w, int h, u8 *out, u32 room, unsigned *number);

/* ---- plane.c: the car's own decoder of an IHU 3.0, see graph30.h for the filters ---- */
enum { PLANE_OK, PLANE_NO_OPEN, PLANE_BROKEN };        /* the filters did not join, so the processor can still do it; they have failed or hang, and no picture will come */
void plane_start(int w, int h, int x, int cw);         /* a new stream of w x h, of which cw columns from x are shown */
void plane_push(const u8 *p, u32 n);                   /* a picture with start codes, copied */
void plane_stop(void);                                 /* the stream is over: the filters are let go, on a thread of their own */
void plane_closed(void);                               /* the app ends: waits until they are let go */
void plane_round(int looked);                          /* now and then, from one thread that is not Qt's: counts the pictures into video_pictures */
int plane_joining(void);
int plane_failure(const char **why);                   /* PLANE_... */
void plane_report(u32 here);                           /* every ten seconds: into the log */

/* ---- screen.c ---- */
void screen_swapped(void);                             /* after each time the window was drawn */
int screen_start(void);
void screen_place(int x, int y, int w, int h);        /* where the iPhone's picture goes; w 0: nowhere */
void screen_draw(void);
extern volatile unsigned screen_drawn;

/* ---- display.c: the driver display behind the wheel; display_logic.c is what needs no unit ---- */
enum { DISPLAY_NONE = -1, DISPLAY_OFF, DISPLAY_PROBE, DISPLAY_DRAW };
extern volatile int display_state;                     /* what it is doing; DISPLAY_NONE: it ended, because this unit cannot */
void display_poll(void);                               /* five times a second, any thread: starts and ends it as the setting and CarPlay's picture say */
void display_show(int what);                           /* DISPLAY_...; 0 ends it, and the layer is put back */
void display_end(void);                                /* the same, and waits until it is put back: before the program ends */
void display_crashed(void);                            /* in a crash: if a layer was led aside, the car's own addresses */
u8 *display_phys_map(u32 at, u32 bytes);               /* for second30.c's physical-alias patch path: PhysicalMemory.dll's own map(), writable; 0: it could not be had */
void display_phys_unmap(u8 *va);

/* ---- car.c: doors, windows, tyres and the trip computer, from the unit's QtVictoriaIF.dll ---- */
extern char car_says[220];                             /* numbers for qml/Car.qml, "": none yet */
void car_beat(void);                                   /* once a second, on the window's thread */

/* ---- second30.c: CarPlay+ 1.3.0's second screen (IHU 3.0 only) - advertises a second display and captures the iPhone's own
 * instrument-cluster picture (stream 111) into a ring; display.c and carplay.c only need to know whether it is in place. See
 * second30.c's own header comment for what is, and is not, in this release. */
void second_start(void);                               /* starts its own thread; does nothing on any other unit */
void second_end(void);                                  /* puts the three patches back before the program ends */
int second_wanted(void);                                /* 1: the patches are in DiPO.exe right now */
int second_live(void);                                  /* 1: the iPhone's own picture is decoded (video_second_*) and there is one to draw: display.c shows it, as it is, in place of the copied card */
void second_drew(void);                                 /* display.c: one picture of it went into the driver display's layer (counted for the log) */

#ifdef __cplusplus
}
#endif
