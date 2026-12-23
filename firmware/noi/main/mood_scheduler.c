#include "mood_scheduler.h"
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

static uint32_t roll_interval_ms(void) {
  return 20000 + (uint32_t)(rand() % 40001);  // 20-60s inclusive
}

void mood_scheduler_init(mood_scheduler_t *s, uint32_t now_ms) {
  s->mood = MOOD_IDLE;
  s->next_roll_at_ms = now_ms + roll_interval_ms();
}

bool mood_scheduler_tick(mood_scheduler_t *s, uint32_t now_ms) {
  if (now_ms - s->next_roll_at_ms >= 0x80000000u) return false;  // not due yet (handles ms wraparound)
  mood_t next = roll_weighted();
  s->next_roll_at_ms = now_ms + roll_interval_ms();
  if (next == s->mood) return false;
  s->mood = next;
  return true;
}
