/* tile_text.h - what the collapsed tile on the home screen says: a name, and a second line. It needs neither the unit nor Windows:
 * tests/test_tile.py runs it on a PC. */
#pragma once
#include "util.h"

enum { TILE_TEXT = 64 };                               /* the room of each text on the unit: 63 bytes and the end */
enum { TILE_NO_CARPLAY, TILE_NO_IPHONE, TILE_IPHONE }; /* the car's CarPlay program is not there / there without an iPhone / with one */

/* Both are UTF-8 (the dot between the parts is U+00B7), at most TILE_TEXT - 1 bytes, always ended; the second one may be empty.
 * says: view/car.c's car_says, "" if the car has not said anything yet. The name says it all on its own: a warning of the car first
 * ("Open: driver door", "Low fuel"), else CarPlay and how the car stands ("CarPlay · 290 km · All shut"). */
#ifdef __cplusplus
extern "C" {
#endif
void tile_text(char *name, char *second, const char *says, int carplay);
#ifdef __cplusplus
}
#endif
