// Host-side test for mood_scheduler.c's M3 pass criterion: "Over 1,000
// simulated changes, each mood is within 3 points of its set chance."
// Pure logic, no ESP-IDF/LVGL — compiles and runs on a dev machine:
//
//   cc -I../main -o /tmp/mood_scheduler_test mood_scheduler_test.c ../main/mood_scheduler.c
//   /tmp/mood_scheduler_test
//
// mood_scheduler_tick() sets s->mood to the newly rolled value even when it
// returns false (a reroll of the same mood) — see mood_scheduler.c — so
// jumping now_ms straight to each scheduled roll and reading s->mood after
// every tick() samples the true per-roll weighted distribution, not just
// the "did it change" subset.
#include <stdio.h>
#include <stdlib.h>
#include "mood_scheduler.h"

int main(void) {
  srand(42);  // deterministic across runs

  mood_scheduler_t s;
  uint32_t now_ms = 0;
  mood_scheduler_init(&s, now_ms);

  const int N = 1000;
  int counts[MOOD_COUNT] = {0};
  for (int i = 0; i < N; i++) {
    now_ms = s.next_roll_at_ms;  // jump exactly to the next due roll
    mood_scheduler_tick(&s, now_ms);
    counts[s.mood]++;
  }

  static const char *names[MOOD_COUNT] = {"idle", "drowsy", "happy", "sad", "asleep"};
  static const int target_pct[MOOD_COUNT] = {60, 15, 10, 10, 5};

  int failed = 0;
  for (int m = 0; m < MOOD_COUNT; m++) {
    double pct = 100.0 * counts[m] / N;
    double diff = pct - target_pct[m];
    if (diff < 0) diff = -diff;
    int ok = diff <= 3.0;
    if (!ok) failed = 1;
    printf("%-7s target=%2d%%  observed=%5.1f%%  (n=%4d)  %s\n", names[m], target_pct[m], pct, counts[m],
           ok ? "OK" : "FAIL");
  }
  return failed;
}
