#include "face/mood_scheduler.h"
#include <stdlib.h>

int mood_chance(mood_zone_t zone, bool sleepy, mood_t mood) {
  // Each row adds up to 100. Idle, drowsy, happy, sad, asleep, annoyed.
  static const uint8_t CHANCE[][MOOD_ANNOYED + 1] = {
      [ZONE_CONTENT] = {90, 0, 10, 0, 0, 0},
      [ZONE_LIVELY] = {65, 0, 35, 0, 0, 0},
      [ZONE_ANNOYED] = {0, 0, 0, 0, 0, 100},
      [ZONE_LOW] = {25, 40, 0, 35, 0, 0},
  };
  static const uint8_t SLEEPY[MOOD_ANNOYED + 1] = {55, 40, 5, 0, 0, 0};  // content, but tired
  if (mood > MOOD_ANNOYED) return 0;
  return zone == ZONE_CONTENT && sleepy ? SLEEPY[mood] : CHANCE[zone][mood];
}

static mood_t roll(mood_zone_t zone, bool sleepy) {
  int r = rand() % 100;
  for (mood_t m = MOOD_IDLE; m <= MOOD_ANNOYED; m++) {
    r -= mood_chance(zone, sleepy, m);
    if (r < 0) return m;
  }
  return MOOD_IDLE;  // unreachable if a row adds up to 100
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

bool mood_scheduler_tick(mood_scheduler_t *s, mood_zone_t zone, bool sleepy, uint32_t now_ms) {
  if ((int32_t)(now_ms - s->next_roll_at_ms) < 0) return false;  // wrap-safe
  const mood_t prev = s->mood;
  mood_t next;
  do {
    next = roll(zone, sleepy);
  } while (prev == MOOD_SAD && next == MOOD_SAD);
  mood_scheduler_set(s, next, now_ms);
  return next != prev;
}
