// Noi — turns the weighted background mood (mood_scheduler) into the actual
// eye pose each tick. Every mood is a closed-form function of how long it
// has been playing, ported from the PRD's animation sheet; switching moods
// blends from the last pose actually shown into the new animation, so an
// animation can be interrupted at any frame without a jump (M1).
//
// Reactions to touch and shake play as layers on top of the background mood,
// which carries on underneath and gets the screen back when they end.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "eye_params.h"
#include "mood_scheduler.h"

// Lowest to highest priority; the highest active layer is the one shown. The
// PRD ranks two more above these: pages, which hide the eyes altogether (see
// cheeko_noi.c), and the timer alert (Phase 4).
typedef enum {
  LAYER_BACKGROUND = 0,
  LAYER_HAPPY,  // from a pat
  LAYER_DIZZY,  // from a shake
} layer_t;

typedef struct {
  mood_scheduler_t scheduler;
  mood_t playing;  // background mood
  uint32_t mood_t0_ms;
  uint32_t last_touched_ms;  // last pat or shake

  bool happy, dizzy;  // which reactions are active
  uint32_t happy_t0_ms, happy_until_ms;
  uint32_t dizzy_t0_ms, dizzy_spin_ms;  // spin_ms: when the spirals start to shrink

  layer_t shown_layer;  // what `current` was drawn from, to spot a change
  mood_t shown_mood;
  face_params_t current;
  face_params_t blend_from;
  uint32_t blend_t0_ms;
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

// A pat: clears sad, drowsy or asleep, and cheers Noi up for 2s (further
// pats extend it). Returns the background mood it was in. A shake: dizzy for 2.5s, then one blink.
mood_t mood_player_pat(mood_player_t *mp, uint32_t now_ms);
void mood_player_shake(mood_player_t *mp, uint32_t now_ms);

face_params_t mood_player_tick(mood_player_t *mp, uint32_t now_ms);
