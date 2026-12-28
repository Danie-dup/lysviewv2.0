/* picqueue.c - see picqueue.h */
#include "picqueue.h"

static u32 padded(u32 n) { return (n + 3) & ~3u; }

void pq_init(pic_queue *q, u8 *buf, u32 size, u32 max_count, void *(*copy)(void *, const void *, size_t))
{
  memset(q, 0, sizeof *q);
  q->buf = buf; q->size = size & ~3u; q->max_count = max_count; q->copy = copy ? copy : memcpy;
}

/* copies n bytes in at `at`, over the end of the memory if need be; gives where the next byte goes */
static u32 put(pic_queue *q, u32 at, const u8 *p, u32 n)
{
  u32 part = q->size - at < n ? q->size - at : n;
  if (n) { q->copy(q->buf + at, p, part); if (part < n) q->copy(q->buf, p + part, n - part); }
  at += n;
  return at >= q->size ? at - q->size : at;
}
static u32 get(pic_queue *q, u32 at, u8 *p, u32 n)
{
  u32 part = q->size - at < n ? q->size - at : n;
  if (n) { q->copy(p, q->buf + at, part); if (part < n) q->copy(p + part, q->buf, n - part); }
  at += n;
  return at >= q->size ? at - q->size : at;
}

int pq_push(pic_queue *q, const u8 *a, u32 an, const u8 *b, u32 bn)
{
  u32 n = an + bn;
  if (n < an || !q->buf || q->size < 8 || n > q->size - 8) return 0;      /* n < an: it wrapped round; and nothing larger than the memory can be kept */
  u32 need = 4 + padded(n);
  if (q->count >= q->max_count || need > q->size - q->used) return 0;
  static const u8 zeros[4];
  u32 at = put(q, q->head, (const u8 *)&n, 4);
  at = put(q, at, a, an);
  at = put(q, at, b, bn);
  at = put(q, at, zeros, padded(n) - n);
  q->head = at; q->used += need; q->count++;
  if (q->used > q->peak_used) q->peak_used = q->used;
  if (q->count > q->peak_count) q->peak_count = q->count;
  return 1;
}

int pq_pop(pic_queue *q, u8 *out, u32 room, u32 *n)
{
  u32 len;
  if (!q->count) return 0;
  get(q, q->tail, (u8 *)&len, 4);
  *n = len;
  if (len > room) return -1;
  get(q, (q->tail + 4) % q->size, out, len);
  q->tail = (q->tail + 4 + padded(len)) % q->size;
  q->used -= 4 + padded(len); q->count--;
  if (!q->count) q->head = q->tail = 0;                /* an empty queue begins at the start again: the next picture is in one piece */
  return 1;
}

void pq_clear(pic_queue *q) { q->head = q->tail = q->used = q->count = 0; }

void pq_peaks(pic_queue *q, u32 *count, u32 *bytes)
{
  *count = q->peak_count; *bytes = q->peak_used;
  q->peak_count = q->count; q->peak_used = q->used;
}
