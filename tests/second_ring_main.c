/* second_ring_main.c - view/second_ring.c on this PC: test_second_ring.py compiles and runs it. Each check prints "ok" or "FAILED" and why. */
#include <stdio.h>
#include "second_ring.h"

static int failed;
#define CHECK(what, cond) do { int ok_ = !!(cond); printf("%s %s\n", ok_ ? "ok    " : "FAILED", what); failed |= !ok_; } while (0)

int main(void)
{
  u32 whole = 999;
  CHECK("an empty ring (behind 0) has nothing: the length cannot fit", !second_frame_fits(0, 0, 100, 1024, &whole));
  CHECK("exactly one whole record fits: a length of 0, rounded up to 0, plus the 8-byte header", second_frame_fits(8, 0, 100, 1024, &whole) && whole == 0);
  CHECK("a length that rounds up to a multiple of 4 is reported", second_frame_fits(8 + 13 + 3, 13, 100, 1024, &whole) && whole == 16);
  CHECK("one byte short of the rounded length does not fit", !second_frame_fits(8 + 13 + 2, 13, 100, 1024, &whole));
  CHECK("a length over the room a picture may use is refused, however much is behind", !second_frame_fits(1 << 20, 101, 100, 1024, &whole));
  CHECK("a length exactly at the room's edge is allowed", second_frame_fits(8 + 100, 100, 100, 1024, &whole) && whole == 100);
  CHECK("one byte short of a ring behind is still read", second_frame_fits(1023, 0, 100, 1024, &whole));
  CHECK("exactly a ring behind is still the writer's very last byte, not yet overwritten", second_frame_fits(1024, 0, 100, 1024, &whole));
  CHECK("one byte more than a ring behind means the writer has already gone past this reader: refused, not read as garbage", !second_frame_fits(1025, 0, 100, 1024, &whole));
  CHECK("the largest 32-bit length does not overflow the rounding (wraps to 0, still refused for want of room)", !second_frame_fits(0xFFFFFFFFu, 0xFFFFFFFCu, 100, 1024, &whole));
  CHECK("a behind value near 2^32 (the writer's counter has wrapped once more than this reader's) is still just a distance, not a crash", !second_frame_fits(0xFFFFFFFFu, 0, 100, 0x100000, &whole));
  return failed;
}
