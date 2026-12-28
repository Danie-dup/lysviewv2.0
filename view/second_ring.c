/* second_ring.c - see second_ring.h */
#include "second_ring.h"

int second_frame_fits(u32 behind, u32 length, u32 room_max, u32 ring_bytes, u32 *whole)
{
  if (behind > ring_bytes || length > room_max) return 0;
  *whole = (length + 3) & ~3u;
  return *whole + 8 <= behind;
}
