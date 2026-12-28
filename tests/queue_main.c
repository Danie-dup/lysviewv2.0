/* queue_main.c - view/picqueue.c on this PC: test_queue.py compiles and runs it. Each check prints "ok" or "FAILED" and a line of why. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "picqueue.h"

static int failed;
#define CHECK(what, cond) do { int ok_ = !!(cond); printf("%s %s\n", ok_ ? "ok    " : "FAILED", what); failed |= !ok_; } while (0)

static u8 mem[1024], out[1024];
static void fill(u8 *p, u32 n, u32 seed) { for (u32 i = 0; i < n; i++) p[i] = (u8)(seed * 31 + i * 7); }
static int same(const u8 *p, u32 n, u32 seed) { for (u32 i = 0; i < n; i++) if (p[i] != (u8)(seed * 31 + i * 7)) return 0; return 1; }
static int push_n(pic_queue *q, u32 n, u32 seed) { u8 b[1024]; fill(b, n, seed); return pq_push(q, b, n, 0, 0); }

static void order(void)
{
  pic_queue q;
  u32 n = 0, i, ok = 1;
  pq_init(&q, mem, sizeof mem, 8, 0);
  CHECK("an empty queue has nothing", pq_pop(&q, out, sizeof out, &n) == 0 && !q.count && !q.used);
  for (i = 0; i < 5; i++) ok &= push_n(&q, 10 + i * 13, i);
  CHECK("five pictures go in", ok && q.count == 5);
  ok = 1;
  for (i = 0; i < 5; i++) ok &= pq_pop(&q, out, sizeof out, &n) == 1 && n == 10 + i * 13 && same(out, n, i);
  CHECK("they come out whole and in the order they went in", ok && !q.count && !q.used);
  CHECK("then it is empty again", pq_pop(&q, out, sizeof out, &n) == 0);
}

static void two_parts(void)
{
  pic_queue q;
  u8 a[40], b[25], whole[65];
  u32 n = 0;
  pq_init(&q, mem, sizeof mem, 8, 0);
  fill(a, 40, 1); fill(b, 25, 2); memcpy(whole, a, 40); memcpy(whole + 40, b, 25);
  CHECK("a picture in two parts is kept as one", pq_push(&q, a, 40, b, 25) && pq_pop(&q, out, sizeof out, &n) == 1 && n == 65 && !memcmp(out, whole, 65));
  CHECK("a part that is empty is no matter", pq_push(&q, a, 40, 0, 0) && pq_push(&q, 0, 0, b, 25) && pq_pop(&q, out, sizeof out, &n) == 1 && n == 40 && pq_pop(&q, out, sizeof out, &n) == 1 && n == 25 && !memcmp(out, b, 25));
}

static void overflow(void)
{
  pic_queue q;
  u32 n = 0, i, ok = 1;
  pq_init(&q, mem, sizeof mem, 4, 0);
  for (i = 0; i < 4; i++) ok &= push_n(&q, 20, i);
  CHECK("four pictures fill a queue of four", ok);
  CHECK("a fifth is refused: too many", !push_n(&q, 20, 9) && q.count == 4);
  ok = 1;
  for (i = 0; i < 4; i++) ok &= pq_pop(&q, out, sizeof out, &n) == 1 && n == 20 && same(out, n, i);
  CHECK("and what was in is not touched by the refusal", ok);
  pq_init(&q, mem, 256, 100, 0);
  ok = push_n(&q, 100, 1) && push_n(&q, 100, 2);      /* 2 * 104 of 256 */
  CHECK("by bytes: two of 100 fit in 256", ok);
  CHECK("by bytes: a third of 100 does not, a small one still does", !push_n(&q, 100, 3) && push_n(&q, 40, 4) && q.used == 252);
  ok = pq_pop(&q, out, sizeof out, &n) == 1 && n == 100 && same(out, n, 1);
  CHECK("room is made by taking one out", ok && push_n(&q, 100, 5));
  pq_init(&q, mem, 256, 100, 0);
  CHECK("one larger than the memory is refused, at any size", !push_n(&q, 249, 1) && !push_n(&q, 1000, 1) && push_n(&q, 248, 1) && q.used == 252);
  CHECK("a length that wraps round is refused", !pq_push(&q, mem, 0xFFFFFFF0u, mem, 0x20));
  u8 small[8];
  pq_clear(&q);
  push_n(&q, 30, 7);
  CHECK("an out that is too small leaves the picture, and says its length", pq_pop(&q, small, sizeof small, &n) == -1 && n == 30 && q.count == 1 && pq_pop(&q, out, sizeof out, &n) == 1 && same(out, 30, 7));
}

static void wrapping(void)
{
  pic_queue q;
  u32 n = 0, i, ok = 1;
  pq_init(&q, mem, 200, 100, 0);
  /* pictures of 45, 46, 47 ... bytes round and round a memory of 200: they are cut at its end, and must come out whole */
  for (i = 0; i < 400 && ok; i++) {
    u32 len = 20 + i % 37;
    ok &= push_n(&q, len, i) && pq_push(&q, 0, 0, 0, 0) == 1;      /* an empty one after each */
    ok &= pq_pop(&q, out, sizeof out, &n) == 1 && n == len && same(out, n, i);
    ok &= pq_pop(&q, out, sizeof out, &n) == 1 && n == 0;
    if (i % 3 == 0) ok &= push_n(&q, len, i + 1000) && pq_pop(&q, out, sizeof out, &n) == 1 && same(out, n, i + 1000);
  }
  CHECK("pictures that are cut at the end of the memory come out whole", ok && !q.count);
  /* keep it almost full while it goes round */
  static u32 lens[4096];
  pq_init(&q, mem, 200, 100, 0);
  u32 in = 0, got = 0, len;
  ok = 1;
  for (i = 0; i < 2000 && ok; i++) {
    len = 5 + i * 7 % 40;
    if (push_n(&q, len, in)) lens[in++] = len;
    if (i % 2 && pq_pop(&q, out, sizeof out, &n) == 1) { ok &= n == lens[got] && same(out, n, got); got++; }
  }
  while (pq_pop(&q, out, sizeof out, &n) == 1) { ok &= n == lens[got] && same(out, n, got); got++; }
  CHECK("always nearly full, and still in order and whole", ok && got == in && in > 500);
}

static void random_against_a_list(void)
{
  enum { MAX = 64 };
  static u32 lens[MAX], seeds[MAX];
  pic_queue q;
  u32 head = 0, count = 0, bytes = 0, i, n = 0, ok = 1, refused = 0;
  srand(7);
  pq_init(&q, mem, 512, 12, 0);
  for (i = 0; i < 20000 && ok; i++) {
    if (rand() % 100 < 55) {
      u32 len = (u32)rand() % 90 + 1, need = 4 + ((len + 3) & ~3u);
      int fits = count < 12 && bytes + need <= 512, took = push_n(&q, len, i);
      ok &= fits == took;
      if (took) { lens[(head + count) % MAX] = len; seeds[(head + count) % MAX] = i; count++; bytes += need; } else refused++;
    } else if (count) {
      u32 len = lens[head], seed = seeds[head];
      ok &= pq_pop(&q, out, sizeof out, &n) == 1 && n == len && same(out, n, seed);
      bytes -= 4 + ((len + 3) & ~3u); head = (head + 1) % MAX; count--;
    } else ok &= pq_pop(&q, out, sizeof out, &n) == 0;
    ok &= q.count == count && q.used == bytes;
  }
  CHECK("20000 random pushes and pops agree with a plain list, also in what is refused", ok && refused > 100);
}

static void peaks(void)
{
  pic_queue q;
  u32 c, b, n;
  pq_init(&q, mem, sizeof mem, 8, 0);
  push_n(&q, 10, 1); push_n(&q, 20, 2); push_n(&q, 30, 3);
  pq_pop(&q, out, sizeof out, &n); pq_pop(&q, out, sizeof out, &n);
  pq_peaks(&q, &c, &b);
  CHECK("the peaks are the most that was in it: 3 pictures, 16 + 24 + 36 bytes", c == 3 && b == 16 + 24 + 36);
  pq_peaks(&q, &c, &b);
  CHECK("then they begin from what is in it now: 1 picture of 36 bytes", c == 1 && b == 36);
  pq_clear(&q);
  CHECK("clearing empties it and the next picture goes in", !q.count && !q.used && push_n(&q, 8, 4) && pq_pop(&q, out, sizeof out, &n) == 1 && n == 8);
}

int main(void)
{
  order(); two_parts(); overflow(); wrapping(); random_against_a_list(); peaks();
  printf(failed ? "FAILED\n" : "all ok\n");
  return failed;
}
