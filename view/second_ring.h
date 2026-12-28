/* second_ring.h - the one piece of view/second30.c's ring-reading that needs neither Windows nor DiPO.exe: whether a whole record (the
 * {length, kind} header plus its data, as second30_in.c's reader writes it) can be taken from where this reader is. tests/test_second_ring.py
 * runs it on a PC. */
#pragma once
#include "util.h"

/* behind: how far the writer (`put`) is ahead of this reader (`at`), in bytes - an unsigned difference, so it is correct even where the
 * ring's own 32-bit counters have wrapped past each other. length: the record's own length word, already read. room_max: the most a
 * payload may be (SECOND_ROOM). ring_bytes: the ring's size (SECOND_RING; a power of two in second30.c, but not assumed here).
 * *whole: set to length rounded up to a multiple of 4 - the bytes of data behind the 8-byte header. Returns 1: there really is a whole
 * record to take; 0: not - either `length` is not sane, or this reader has fallen a ringful or more behind the writer (the writer has
 * already overwritten what it would read) and must give up rather than read garbage. */
int second_frame_fits(u32 behind, u32 length, u32 room_max, u32 ring_bytes, u32 *whole);

/* The stream's settings as the iPhone sends them, an "avcC" record (version 1, the lengths of the units in 2 bytes each: SPS count in the low 5 bits of byte 5, then the SPS, then
 * a PPS count and the PPS), as units with a start code in front (what video.c is given): o, of `room` bytes, gets them, *m how many. *sps is the first SPS inside `a` (not in o)
 * and *sps_n its length, for h264_read_sps. 1: done; 0: not an avcC record, or a length does not fit (nothing may be used). */
int second_avcc_units(const u8 *a, u32 n, u8 *o, u32 room, u32 *m, const u8 **sps, u32 *sps_n);
