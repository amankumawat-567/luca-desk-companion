// Noi — turns the weighted background mood (mood_scheduler) into the actual
// eye pose each tick. Every mood is a closed-form function of how long it
// has been playing, ported from the PRD's animation sheet; switching moods
// blends from the last pose actually shown into the new animation, so an
// animation can be interrupted at any frame without a jump (M1).
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "eye_params.h"
#include "mood_scheduler.h"

typedef struct {
  mood_scheduler_t scheduler;
  mood_t playing;
  uint32_t mood_t0_ms;
  face_params_t current;
  face_params_t blend_from;
  uint32_t blend_ms;

  // Idle's own sub-behaviours (M2), scheduled on the PRD's intervals
  // rather than the sheet's fixed demo loop.
  bool blinking;
  bool blink_double;
  uint32_t blink_t0_ms;
  uint32_t next_blink_at_ms;
  bool glancing;
  uint32_t glance_t0_ms;
  uint32_t glance_hold_ms;
  float glance_dir;
  uint32_t next_glance_at_ms;
} mood_player_t;

void mood_player_init(mood_player_t *mp, uint32_t now_ms);
face_params_t mood_player_tick(mood_player_t *mp, uint32_t now_ms);
