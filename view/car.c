/* car.c - what the car says about itself: doors, tailgate, windows, roof, tyres, and its trip computer. Read only.
 *
 * From Zephyre195's Lysview 2.0 (GPL 2.0), for this fork. The unit hands this to every app in its QtVictoriaIF.dll (QVICIFCarSignal), so it
 * needs no account, key or internet. What a door's number means is written nowhere: so the page asks once for the numbers while everything is
 * shut and right, and after that says what differs. Layouts: see openihu-xc90/re/carsignal/carsignal.md for the IHU 3.0. */
#include "unit.h"

typedef struct { int light; char night; u8 tyre[4]; int unit[3], value[4]; } car_info;      /* units: fuel, speed, distance; values: average fuel, average speed, fuel now, distance to empty */
typedef struct { u8 part[10], climate[2], air, spare; } car_more;                            /* four doors and the tailgate, four windows, the roof */
typedef char sizes[sizeof(car_info) == 0x28 && __builtin_offsetof(car_info, unit) == 0xC && sizeof(car_more) == 0xE ? 1 : -1];
enum { PARTS = 14 };                                   /* of car_more.part and car_info.tyre */

char car_says[220];
static u8 now[PARTS], normal[PARTS];
static int is_normal;
static wchar_t file[300];

void car_normal(void)                                  /* everything is shut and right at this moment */
{
  DWORD n = 0;
  memcpy(normal, now, PARTS);
  is_normal = 1;
  HANDLE f = CreateFileW(file, 0x40000000, 0, 0, 2, 0x80, 0);
  if (f != INVALID_HANDLE_VALUE) { WriteFile(f, normal, PARTS, &n, 0); CloseHandle(f); }
  char t[60];
  LOG("[car] all shut: %s, %s", hex_text(t, sizeof t, normal, PARTS, PARTS), n == PARTS ? "kept" : "not kept");
}

void car_beat(void)                                    /* once a second, on the window's thread. 1st time: finds the library */
{
  /* as C++ members that return a structure: the object in r0, where the structure goes in r1 */
  static void *(*instance)(void), *(*get)(void *, car_info *), *(*get_more)(void *, car_more *);
  static int begun;
  static u32 trip_told, lines;
  static car_info told = { .unit = { 4, 2, 2 } };         /* the library's own "unknown" */
  car_info i[2];                                       /* SHORTCUT: one spare structure of room, should the 3.0's be larger than the 3.2's; carsignal.md says */
  car_more m[2];
  if (!begun) {
    begun = 1;
    HANDLE lib = dll_load("QtVictoriaIF.dll");
    void (*init)(void *) = dll_function(lib, "?Initialize@QVICIFCarSignal@@QAAXXZ");
    instance = dll_function(lib, "?GetInstance@QVICIFCarSignal@@SAPAV1@XZ");
    get = dll_function(lib, "?GetInfo@QVICIFCarSignal@@QBA?AUQVICIF_CarSignal_Info@@XZ");
    get_more = dll_function(lib, "?GetInfoExtension@QVICIFCarSignal@@QBA?AUQVICIF_CarSignal_Info_Extension@@XZ");
    if (instance && init) init(instance());            /* does nothing where Qt has done it already */
    wsprintfW(file, L"%scar-normal", g_data);
    HANDLE f = CreateFileW(file, 0x80000000, 1, 0, 3, 0, 0);
    DWORD n = 0;
    if (f != INVALID_HANDLE_VALUE) { is_normal = ReadFile(f, normal, PARTS, &n, 0) && n == PARTS; CloseHandle(f); }
    LOG("[car] the car's signals: %s", instance && get && get_more ? "there" : "not in this unit");
  }
  if (!instance || !get || !get_more) return;
  memset(i, 0, sizeof i); memset(m, 0, sizeof m);
  get(instance(), i); get_more(instance(), m);
  u8 was[PARTS];
  memcpy(was, now, PARTS);
  memcpy(now, m[0].part, 10); memcpy(now + 10, i[0].tyre, 4);
  char t[60];
  if (memcmp(was, now, PARTS) && lines < 300) { lines++; LOG("[car] doors, windows, roof, tyres: %s", hex_text(t, sizeof t, now, PARTS, PARTS)); }
  if (memcmp(&told.unit, &i[0].unit, sizeof i[0].unit + sizeof i[0].value) && (!trip_told || GetTickCount() - trip_told >= 60000)) {
    trip_told = GetTickCount() | 1; told = i[0];
    LOG("[car] units %d %d %d, average fuel %d, average speed %d, fuel now %d, to empty %d", i[0].unit[0], i[0].unit[1], i[0].unit[2], i[0].value[0], i[0].value[1], i[0].value[2], i[0].value[3]);
  }
  int any = i[0].unit[0] != 4 || i[0].unit[1] != 2 || i[0].unit[2] != 2;
  for (int k = 0; k < PARTS; k++) any |= now[k] != 0;
  int n = fmt(car_says, sizeof car_says, "%d %d", any, is_normal);
  for (int k = 0; k < PARTS; k++) n += fmt(car_says + n, (int)sizeof car_says - n, " %d", now[k]);
  for (int k = 0; k < PARTS; k++) n += fmt(car_says + n, (int)sizeof car_says - n, " %d", normal[k]);
  for (int k = 0; k < 3; k++) n += fmt(car_says + n, (int)sizeof car_says - n, " %d", i[0].unit[k]);
  for (int k = 0; k < 4; k++) n += fmt(car_says + n, (int)sizeof car_says - n, " %d", i[0].value[k]);
  fmt(car_says + n, (int)sizeof car_says - n, " %d", i[0].night != 0);
  static int night = -1;
  if (any && night != i[0].night && lines < 300) { lines++; night = i[0].night; LOG("[car] night %d, light %d", night, i[0].light); }
}
