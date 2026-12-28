/* second_ring.c - see second_ring.h */
#include "second_ring.h"

int second_frame_fits(u32 behind, u32 length, u32 room_max, u32 ring_bytes, u32 *whole)
{
  if (behind > ring_bytes || length > room_max) return 0;
  *whole = (length + 3) & ~3u;
  return *whole + 8 <= behind;
}

int second_avcc_units(const u8 *a, u32 n, u8 *o, u32 room, u32 *m, const u8 **sps, u32 *sps_n)
{
  u32 k = 6;
  *m = 0; *sps = 0; *sps_n = 0;
  if (n < 8 || a[0] != 1) return 0;
  for (int set = 0; set < 2; set++) {
    u32 count = set ? (k < n ? a[k++] : 0u) : (u32)(a[5] & 31);
    for (; count > 0; count--) {
      if (k + 2 > n) return 0;
      u32 l = (u32)a[k] << 8 | a[k + 1];
      if (l == 0 || l > n - k - 2 || *m + 4 + l > room) return 0;
      o[*m] = o[*m + 1] = o[*m + 2] = 0; o[*m + 3] = 1;
      memcpy(o + *m + 4, a + k + 2, l);
      if (!set && !*sps) { *sps = a + k + 2; *sps_n = l; }
      *m += 4 + l; k += 2 + l;
    }
  }
  return *sps != 0;
}
