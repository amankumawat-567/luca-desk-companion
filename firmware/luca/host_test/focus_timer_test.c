//   cc -I../main -o /tmp/timer_test focus_timer_test.c ../main/time/focus_timer.c && /tmp/timer_test
#include <stdio.h>
#include "time/focus_timer.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

int main(void) {
  int failed = 0;
  focus_timer_t t = {0};
  CHECK(focus_timer_poll(&t, 5) == TIMER_READY);

  // 25 minutes at an uneven frame rate, with a pause in the middle.
  int64_t now = 1000, paused_for = 0;
  focus_timer_start(&t, TIMER_FOCUS, 25 * 60000, now);
  timer_phase_t ended = TIMER_READY;
  for (int i = 0; !ended; i++) {
    now += 25 + i % 13;
    if (i == 10000) {
      int32_t left = focus_timer_left_ms(&t, now);
      focus_timer_toggle(&t, now);
      now += 777777;
      paused_for = 777777;
      CHECK(focus_timer_poll(&t, now) == TIMER_READY && focus_timer_left_ms(&t, now) == left);
      focus_timer_toggle(&t, now);
      CHECK(focus_timer_left_ms(&t, now) == left);
    }
    ended = focus_timer_poll(&t, now);
  }
  int64_t took = now - 1000 - paused_for;
  CHECK(ended == TIMER_FOCUS && t.phase == TIMER_READY);
  CHECK(took >= 25 * 60000 && took < 25 * 60000 + 100);  // no drift
  // A whole day.
  focus_timer_start(&t, TIMER_PLAIN, TIMER_MAX_MS, now);
  CHECK(focus_timer_poll(&t, now + TIMER_MAX_MS - 1) == TIMER_READY);
  CHECK(focus_timer_poll(&t, now + TIMER_MAX_MS) == TIMER_PLAIN);
  printf("focus_timer: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
