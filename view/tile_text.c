/* tile_text.c - see tile_text.h. The car's words are read as qml/Car.qml reads them: 38 numbers, any word, whether "all shut" was learned,
 * 14 now, 14 when all was shut, 3 units, 4 values, night. */
#include "tile_text.h"

enum { SAYS = 38, BYTES = TILE_TEXT - 1 };

typedef struct { int n[SAYS]; int there, known; } car_words;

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
  c->known = c->there && c->n[1] == 1;
  return c->there;
}

/* the names of the parts from `from` that differ from when all was shut; only once the car has said anything about them */
static int differ(const car_words *c, int from, int count, int *which)
{
  int heard = 0, k, found = 0;
  for (k = 2; k < 12; k++) if (c->n[k]) heard = 1;
  if (!c->known || !heard) return 0;
  for (k = 0; k < count; k++) if (c->n[2 + from + k] != c->n[16 + from + k]) which[found++] = k;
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
  if (out[0]) add(out, " - ");      /* plain ASCII: run 6 showed an empty row with a middle dot in it */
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
  if (c.there && c.n[36] > 0 && c.n[36] < 10000 && (c.n[32] == 0 || c.n[32] == 1)) {
    const char *km = c.n[32] == 1 ? "mi" : "km";
    fmt(reach, sizeof reach, "%d %s", c.n[36], km);
    fmt(empty, sizeof empty, "%d %s to empty", c.n[36], km);
  }
  doors_open = differ(&c, 0, 5, which);
  if (doors_open == 1) fmt(warn, sizeof warn, which[0] == 4 ? "Open: boot" : "Open: %s door", doors[which[0]]);
  else if (doors_open == 2) fmt(warn, sizeof warn, "Open: %s and %s", doors[which[0]], doors[which[1]]);
  else if (doors_open) fmt(warn, sizeof warn, "Open: %d doors", doors_open);
  else if (differ(&c, 5, 5, which)) fmt(warn, sizeof warn, "A window is open");
  else if (differ(&c, 10, 4, which)) fmt(warn, sizeof warn, "Check the tyres");
  else if (c.there && empty[0] && c.n[36] < (c.n[32] == 1 ? 50 : 80)) fmt(warn, sizeof warn, "Low fuel");
  if (carplay == TILE_IPHONE) fmt(phone, sizeof phone, "iPhone connected");
  else if (carplay == TILE_NO_IPHONE) fmt(phone, sizeof phone, "Connect the iPhone");

  if (warn[0]) {
    join(name, warn);
    join(second, empty); join(second, phone);
    return;
  }
  join(name, carplay == TILE_NO_CARPLAY ? "Lysview" : "CarPlay");
  if (reach[0] || c.known) { join(name, reach); if (c.known) join(name, "All shut"); }
  else join(name, phone);
  join(second, empty);                                 /* with neither, the name has said all there is */
  if (c.known) join(second, "All shut");
}
