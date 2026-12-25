// Checks that over 4,000 picks each mood comes up within 3 points of its
// chance, whatever Luca feels, and that sad never comes twice in a row.
#include <stdio.h>
#include <stdlib.h>
#include "face/mood_scheduler.h"

int main(void) {
  srand(42);  // the same every run
  int failed = 0;
  for (int k = 0; k < 5; k++) {
    const mood_zone_t zone = k < 4 ? (mood_zone_t)k : ZONE_CONTENT;
    const bool sleepy = k == 4;
    int sum = 0;
    for (int m = 0; m < MOOD_COUNT; m++) sum += mood_chance(zone, sleepy, (mood_t)m);
    if (sum != 100) { printf("FAIL zone %d adds up to %d\n", zone, sum); failed = 1; }

    mood_scheduler_t s;
    mood_scheduler_init(&s, 0);
    int counts[MOOD_COUNT] = {0}, picks = 0;
    for (int i = 0; i < 4000; i++) {
      const mood_t was = s.mood;
      mood_scheduler_tick(&s, zone, sleepy, s.next_roll_at_ms);  // jump to the next pick
      if (was == MOOD_SAD) {
        if (s.mood == MOOD_SAD) { printf("FAIL sad twice in a row\n"); failed = 1; }
        continue;  // picked from the others only, so it says nothing about the chances
      }
      counts[s.mood]++;
      picks++;
    }
    for (int m = 0; m < MOOD_COUNT; m++) {
      const double pct = 100.0 * counts[m] / picks, want = mood_chance(zone, sleepy, (mood_t)m);
      if (pct < want - 3 || pct > want + 3) { printf("FAIL zone %d mood %d: %.1f%%, not %.0f%%\n", zone, m, pct, want); failed = 1; }
    }
  }
  printf("mood_scheduler: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
