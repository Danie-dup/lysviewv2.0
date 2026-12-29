/* tile_text.c - see tile_text.h. The car's words are read as qml/Car.qml reads them: any word, 14 numbers now (doors and boot, windows and
 * roof, tyres), 3 units, 4 values, night. */
#include "tile_text.h"

enum { SAYS = 23, BYTES = TILE_TEXT - 1 };

typedef struct { int n[SAYS]; int there; } car_words;

static int read_says(car_words *c, const char *s)
{
  int count = 0;
  memset(c, 0, sizeof *c);
  while (*s) {
    while (*s == ' ') s++;
    if (!*s) break;
    if (count == SAYS) return 0;
    if (!(*s == '-' || (*s >= '0' && *s <= '9'))) return 0;
    int neg = *s == '-', v = 0;
    if (neg) s++;
    for (; *s >= '0' && *s <= '9'; s++) if (v < 100000) v = v * 10 + *s - '0';      /* a number of a few digits; a longer one is cut, not wrapped */
    c->n[count++] = neg ? -v : v;
  }
  c->there = count == SAYS && c->n[0] == 1;
  return c->there;
}

/* the owner's own reading of a car with everything shut: doors and the boot (`from` 0..4), 1 is open; windows and the roof (`from` 5..9),
 * anything but 1 is open. Judged directly from the one number the car sends for each part - no baseline needs to be learned first. */
static int open_part(const car_words *c, int i) { return i < 5 ? c->n[1 + i] == 1 : c->n[1 + i] != 1; }

static int open_parts(const car_words *c, int from, int count, int *which)      /* the names (by index, 0-based within this group) of the parts from `from` that are open */
{
  int found = 0;
  if (!c->there) return 0;
  for (int k = 0; k < count; k++) if (open_part(c, from + k)) which[found++] = k;
  return found;
}

static void add(char *out, const char *s)              /* at the end of out, as far as it fits: whole characters only */
{
  int o = (int)strlen(out);
  while (*s && o < BYTES) {
    int len = (*s & 0xE0) == 0xC0 ? 2 : 1;            /* only two-byte characters are used here */
    if (o + len > BYTES) break;
    for (int i = 0; i < len && s[i]; i++) out[o++] = *s++;
  }
  out[o] = 0;
}
static void join(char *out, const char *part)         /* the parts are told apart by a dot */
{
  if (!part[0]) return;
  if (out[0]) add(out, " \xC2\xB7 ");
  add(out, part);
}

void tile_text(char *name, char *second, const char *says, int carplay)
{
  static const char *const doors[5] = { "driver", "front passenger", "behind driver", "behind passenger", "boot" };
  car_words c;
  char reach[24] = "", empty[40] = "", warn[48] = "", phone[40] = "";
  int which[5], doors_open;
  name[0] = second[0] = 0;
  read_says(&c, says);
  /* how far it goes: only while the number and its unit are plausible, as Car.qml has it */
  if (c.there && c.n[21] > 0 && c.n[21] < 10000 && (c.n[17] == 0 || c.n[17] == 1)) {
    const char *km = c.n[17] == 1 ? "mi" : "km";
    fmt(reach, sizeof reach, "%d %s", c.n[21], km);
    fmt(empty, sizeof empty, "%d %s to empty", c.n[21], km);
  }
  doors_open = open_parts(&c, 0, 5, which);
  if (doors_open == 1) fmt(warn, sizeof warn, which[0] == 4 ? "Open: boot" : "Open: %s door", doors[which[0]]);
  else if (doors_open == 2) fmt(warn, sizeof warn, "Open: %s and %s", doors[which[0]], doors[which[1]]);
  else if (doors_open) fmt(warn, sizeof warn, "Open: %d doors", doors_open);
  else if (open_parts(&c, 5, 5, which)) fmt(warn, sizeof warn, "A window is open");
  else {
    int tyre_warn = 0;
    for (int k = 0; k < 4; k++) if (c.there && c.n[11 + k] > 0 && c.n[11 + k] < 200) tyre_warn = 1;      /* tyre[0..3], n[11..14]: a pressure value, 0 not known */
    if (tyre_warn) fmt(warn, sizeof warn, "Check the tyres");
    else if (c.there && empty[0] && c.n[21] < (c.n[17] == 1 ? 50 : 80)) fmt(warn, sizeof warn, "Low fuel");
  }
  if (carplay == TILE_IPHONE) fmt(phone, sizeof phone, "iPhone connected");
  else if (carplay == TILE_NO_IPHONE) fmt(phone, sizeof phone, "Connect the iPhone");

  if (warn[0]) {
    join(name, warn);
    join(second, empty); join(second, phone);
    return;
  }
  join(name, "CarPlay+");
  if (reach[0] || c.there) { join(name, reach); if (c.there) join(name, "All shut"); }
  else join(name, phone);
  join(second, empty);                                 /* with neither, the name has said all there is */
  if (c.there) join(second, "All shut");
}
