/* tile_main.c - view/tile_text.c on this PC: test_tile.py compiles and runs it. Each check prints "ok" or "FAILED" and a line of why. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tile_text.h"

static int failed;
#define CHECK(what, cond) do { int ok_ = !!(cond); printf("%s %s\n", ok_ ? "ok    " : "FAILED", what); failed |= !ok_; } while (0)

/* the car's words as qml/Car.qml has them: any, 14 now (doors/boot, windows/roof, tyres), 3 units, 4 values, night */
static char says[200];
static void make(const int *now, int fuel_unit, int dist_unit, int reach)
{
  int o = snprintf(says, sizeof says, "1");
  for (int i = 0; i < 14; i++) o += snprintf(says + o, sizeof says - (size_t)o, " %d", now[i]);
  snprintf(says + o, sizeof says - (size_t)o, " %d 0 %d 85 45 70 %d 0", fuel_unit, dist_unit, reach);
}
static const int SHUT[14] = { 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 220, 220, 220, 220 };      /* doors/boot closed (2), windows/roof closed (1), tyres nominal */
static char name[TILE_TEXT], second[TILE_TEXT];
#define IS(n, s2) (!strcmp(name, n) && !strcmp(second, s2))
static void run(const char *text, int cp) { memset(name, 'x', sizeof name); memset(second, 'x', sizeof second); tile_text(name, second, text, cp); }

static void without_the_car(void)
{
  run("", TILE_IPHONE); CHECK("an iPhone and no word from the car", IS("CarPlay+ \xC2\xB7 iPhone connected", ""));
  run("", TILE_NO_IPHONE); CHECK("CarPlay without an iPhone", IS("CarPlay+ \xC2\xB7 Connect the iPhone", ""));
  run("", TILE_NO_CARPLAY); CHECK("neither: the app's name", IS("CarPlay+", ""));
  run("1 1 2 3", TILE_IPHONE); CHECK("too few numbers are no word", IS("CarPlay+ \xC2\xB7 iPhone connected", ""));
  run("hello", TILE_IPHONE); CHECK("not numbers either", IS("CarPlay+ \xC2\xB7 iPhone connected", ""));
}

static void how_the_car_stands(void)
{
  int now[14];
  memcpy(now, SHUT, sizeof now);
  make(now, 0, 0, 290); run(says, TILE_IPHONE);
  CHECK("all shut, and how far it goes: the name, and the second line", IS("CarPlay+ \xC2\xB7 290 km \xC2\xB7 All shut", "290 km to empty \xC2\xB7 All shut"));
  make(now, 0, 1, 180); run(says, TILE_NO_CARPLAY);
  CHECK("miles are miles", IS("CarPlay+ \xC2\xB7 180 mi \xC2\xB7 All shut", "180 mi to empty \xC2\xB7 All shut"));
  make(now, 0, 0, 0); run(says, TILE_IPHONE);
  CHECK("no range told: all shut alone, judged at once, no learning needed", IS("CarPlay+ \xC2\xB7 All shut", "All shut"));
}

static void warnings(void)
{
  int now[14];
  memcpy(now, SHUT, sizeof now); now[0] = 1; make(now, 0, 0, 290); run(says, TILE_IPHONE);      /* door 0 (driver): 1 is open */
  CHECK("an open door: the name is the warning, and the second line the rest", IS("Open: driver door", "290 km to empty \xC2\xB7 iPhone connected"));
  memcpy(now, SHUT, sizeof now); now[4] = 1; make(now, 0, 0, 290); run(says, TILE_NO_IPHONE);
  CHECK("the boot", IS("Open: boot", "290 km to empty \xC2\xB7 Connect the iPhone"));
  memcpy(now, SHUT, sizeof now); now[1] = 1; now[2] = 1; make(now, 0, 0, 0); run(says, TILE_NO_CARPLAY);
  CHECK("two doors", IS("Open: front passenger and behind driver", ""));
  memcpy(now, SHUT, sizeof now); now[0] = now[1] = now[3] = 1; make(now, 0, 0, 0); run(says, TILE_NO_CARPLAY);
  CHECK("three are counted", IS("Open: 3 doors", ""));
  memcpy(now, SHUT, sizeof now); now[7] = 0; make(now, 0, 0, 290); run(says, TILE_IPHONE);      /* window 2 (behind driver): anything but 1 is open */
  CHECK("a window", !strcmp(name, "A window is open"));
  memcpy(now, SHUT, sizeof now); now[12] = 150; make(now, 0, 0, 290); run(says, TILE_IPHONE);   /* tyre 2 (rear left): below 200 is a warning */
  CHECK("a tyre", !strcmp(name, "Check the tyres"));
  memcpy(now, SHUT, sizeof now); now[0] = 1; now[7] = 0; now[12] = 150; make(now, 0, 0, 290); run(says, TILE_IPHONE);
  CHECK("a door before a window before a tyre", !strcmp(name, "Open: driver door"));
  memcpy(now, SHUT, sizeof now); make(now, 0, 0, 60); run(says, TILE_IPHONE);
  CHECK("low fuel: under 80 km", !strcmp(name, "Low fuel") && !strcmp(second, "60 km to empty \xC2\xB7 iPhone connected"));
  make(now, 0, 0, 80); run(says, TILE_IPHONE); CHECK("80 km is not low", strcmp(name, "Low fuel") != 0);
  make(now, 0, 1, 40); run(says, TILE_IPHONE); CHECK("under 50 miles is low", !strcmp(name, "Low fuel"));
  make(now, 0, 1, 60); run(says, TILE_IPHONE); CHECK("60 miles is not", strcmp(name, "Low fuel") != 0);
  memcpy(now, SHUT, sizeof now); now[10] = 0; now[11] = 200; make(now, 0, 0, 290); run(says, TILE_IPHONE);
  CHECK("a tyre of 0 (not known) and one of exactly 200 are not a warning", strcmp(name, "Check the tyres") != 0);
  int none[14] = { 0 }; make(none, 0, 0, 290); run(says, TILE_IPHONE);
  CHECK("the parts all 0: doors are shut (0 is not 1) but the windows are open (0 is not 1 either)", !strcmp(name, "A window is open"));
}

static int utf8_whole(const char *s)
{
  for (; *s; s++) {
    if ((*s & 0xE0) == 0xC0) { if ((s[1] & 0xC0) != 0x80) return 0; s++; }
    else if (*s & 0x80) return 0;
  }
  return 1;
}

static void always_fits(void)
{
  static const char pool[] = "0123456789  -1";
  int ok = 1, bad = 0;
  srand(3);
  for (int i = 0; i < 20000; i++) {
    char t[300];
    int n = rand() % 120, mode = rand() % 3;
    if (mode == 0) { for (int k = 0; k < n; k++) t[k] = pool[rand() % (int)(sizeof pool - 1)]; t[n] = 0; }
    else { int now[14]; for (int k = 0; k < 10; k++) now[k] = rand() % 3; for (int k = 10; k < 14; k++) now[k] = rand() % 300; make(now, rand() % 4, rand() % 3, rand() % 12000 - 100); strcpy(t, says); }
    run(t, rand() % 3);
    if (strlen(name) > 63 || strlen(second) > 63 || !utf8_whole(name) || !utf8_whole(second) || !name[0]) { ok = 0; bad++; }
  }
  CHECK("whatever the car says: never more than 63 bytes, never half a character, the name is never empty", ok && !bad);
}

int main(void)
{
  without_the_car(); how_the_car_stands(); warnings(); always_fits();
  printf(failed ? "FAILED\n" : "all ok\n");
  return failed;
}
