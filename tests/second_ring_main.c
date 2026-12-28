/* second_ring_main.c - view/second_ring.c on this PC: test_second_ring.py compiles and runs it. Each check prints "ok" or "FAILED" and why. */
#include <stdio.h>
#include <string.h>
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
  /* the stream's settings (avcC) as units with start codes */
  {
    static const u8 avcc[] = { 1, 100, 0, 21, 0xFF, 0xE1, 0, 3, 0x67, 0x64, 0x15, 1, 0, 2, 0x68, 0xEF };
    static const u8 want[] = { 0, 0, 0, 1, 0x67, 0x64, 0x15, 0, 0, 0, 1, 0x68, 0xEF };
    u8 o[64];
    u32 m = 99, sn = 99;
    const u8 *sps = 0;
    CHECK("an avcC record becomes an SPS and a PPS, each with a start code in front", second_avcc_units(avcc, sizeof avcc, o, sizeof o, &m, &sps, &sn) && m == sizeof want && !memcmp(o, want, m));
    CHECK("the SPS is found inside the record, for its size", sps == avcc + 8 && sn == 3);
    CHECK("a room that is one byte too small refuses it", !second_avcc_units(avcc, sizeof avcc, o, sizeof want - 1, &m, &sps, &sn) && m <= sizeof want - 1);
    u8 bad[sizeof avcc];
    memcpy(bad, avcc, sizeof bad); bad[0] = 2;
    CHECK("another version is refused", !second_avcc_units(bad, sizeof bad, o, sizeof o, &m, &sps, &sn));
    memcpy(bad, avcc, sizeof bad); bad[7] = 200;
    CHECK("an SPS longer than the record is refused", !second_avcc_units(bad, sizeof bad, o, sizeof o, &m, &sps, &sn));
    memcpy(bad, avcc, sizeof bad); bad[13] = 9;
    CHECK("a PPS longer than the record is refused", !second_avcc_units(bad, sizeof bad, o, sizeof o, &m, &sps, &sn));
    memcpy(bad, avcc, sizeof bad); bad[5] = 0xE0;
    CHECK("a record without an SPS is refused (nothing to read the size from)", !second_avcc_units(bad, sizeof bad, o, sizeof o, &m, &sps, &sn));
    CHECK("a record that is too short is refused, and nothing beyond it is read", !second_avcc_units(avcc, 7, o, sizeof o, &m, &sps, &sn));
    CHECK("a unit of length 0 is refused", (memcpy(bad, avcc, sizeof bad), bad[7] = 0, !second_avcc_units(bad, sizeof bad, o, sizeof o, &m, &sps, &sn)));
  }
  return failed;
}
