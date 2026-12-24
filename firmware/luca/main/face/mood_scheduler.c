#include "face/mood_scheduler.h"
#include <stdlib.h>

// Must sum to 100, in mood_t order (idle, drowsy, happy, sad, asleep).
static const int WEIGHTS[MOOD_COUNT] = {60, 15, 10, 10, 5};

static mood_t roll_weighted(void) {
  int r = rand() % 100;
  int cumulative = 0;
  for (int m = 0; m < MOOD_COUNT; m++) {
    cumulative += WEIGHTS[m];
    if (r < cumulative) return (mood_t)m;
  }
  return MOOD_IDLE;  // unreachable if WEIGHTS sums to 100
}

static uint32_t roll_interval_ms(mood_t mood) {
  if (mood == MOOD_SAD) return 20000 + (uint32_t)(rand() % 9001);  // 20-29s, so sad never nags
  return 20000 + (uint32_t)(rand() % 40001);                       // 20-60s inclusive
}

void mood_scheduler_set(mood_scheduler_t *s, mood_t mood, uint32_t now_ms) {
  s->mood = mood;
  s->next_roll_at_ms = now_ms + roll_interval_ms(mood);
}

void mood_scheduler_init(mood_scheduler_t *s, uint32_t now_ms) { mood_scheduler_set(s, MOOD_IDLE, now_ms); }

bool mood_scheduler_tick(mood_scheduler_t *s, uint32_t now_ms) {
  if ((int32_t)(now_ms - s->next_roll_at_ms) < 0) return false;  // wrap-safe
  mood_t prev = s->mood;
  mood_t next;
  do {
    next = roll_weighted();
  } while (prev == MOOD_SAD && next == MOOD_SAD);
  mood_scheduler_set(s, next, now_ms);
  return next != prev;
}
