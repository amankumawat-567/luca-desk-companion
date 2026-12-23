// Luca Phase 1 — M3: weighted random background mood (idle 60% / drowsy 15% /
// happy 10% / sad 10% / asleep 5%, 20-60s between rolls). Pure logic, no
// LVGL/ESP-IDF dependency, so its distribution is tested on a host machine
// (see mood_scheduler_test.c) before it ever touches real hardware.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
  MOOD_IDLE = 0,
  MOOD_DROWSY,
  MOOD_HAPPY,
  MOOD_SAD,
  MOOD_ASLEEP,
  MOOD_COUNT,
} mood_t;

typedef struct {
  mood_t mood;
  uint32_t next_roll_at_ms;
} mood_scheduler_t;

void mood_scheduler_init(mood_scheduler_t *s, uint32_t now_ms);

// Call every tick. Rolls a new weighted-random mood once now_ms reaches the
// scheduled time, and reschedules the next roll 20-60s out. Returns true
// only when the rolled mood actually differs from the previous one — a
// same-mood reroll is a no-op for the caller.
// Sad always leaves within 30s: its hold is capped, and it can't roll twice
// in a row.
bool mood_scheduler_tick(mood_scheduler_t *s, uint32_t now_ms);

// Switches to `mood` now and schedules a fresh roll 20-60s out.
void mood_scheduler_set(mood_scheduler_t *s, mood_t mood, uint32_t now_ms);
