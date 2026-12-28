/* picqueue.h - a queue of whole pictures, in one block of memory that is used as a ring. carplay.c drains the unit's ring into it, so that the
 * writer in DiPO.exe never laps us while the decoder is slow, and feeds the decoder from it as it has room. It needs neither the unit nor
 * Windows: tests/test_queue.py runs it on a PC. */
#pragma once
#include "util.h"

/* A record is its length (4 bytes), the picture, and zeros up to a multiple of 4. A picture may be in two pieces in the memory that the
 * caller gives, but is kept whole: push takes it in up to two parts, pop gives it back in one. */
typedef struct {
  u8 *buf;
  u32 size;                                            /* of buf, a multiple of 4 */
  u32 max_count;                                       /* most pictures at once */
  u32 head, tail;                                      /* where the next record is written, where the oldest one is read */
  u32 used, count;                                     /* bytes and pictures that are in it now */
  u32 peak_used, peak_count;                           /* the most of either since pq_peaks */
  void *(*copy)(void *, const void *, size_t);         /* the unit's quick memcpy; 0: memcpy */
} pic_queue;

void pq_init(pic_queue *q, u8 *buf, u32 size, u32 max_count, void *(*copy)(void *, const void *, size_t));
/* 1: kept. 0: there is no room (by bytes or by number); then nothing was kept */
int pq_push(pic_queue *q, const u8 *a, u32 an, const u8 *b, u32 bn);
/* 1: the oldest picture was copied to out, its length is in *n. 0: none. -1: out is too small (room), and the picture stays; *n is its length */
int pq_pop(pic_queue *q, u8 *out, u32 room, u32 *n);
void pq_clear(pic_queue *q);                           /* all pictures are dropped; the peaks stay */
void pq_peaks(pic_queue *q, u32 *count, u32 *bytes);   /* the most since the last call, then begun anew from what is in it now */
