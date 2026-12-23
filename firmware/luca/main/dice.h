// Luca — the dice page (S8): the eyes become a pair of dice. No LVGL
// dependency; the motion is the PRD's playable design's.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "mask.h"

#define DICE_ROLL_MS 900

typedef struct {
  float dx, dy;  // offset from where it rests, px
  float rot;     // radians
  float open;    // height, 0..1: they blink while waiting
  int face;      // 1..6, or 0 for blank
} die_t;

// How die `i` (0 or 1) looks `age_ms` after a roll that lands on `result`; a
// `result` of 0 means nothing has been rolled yet.
die_t dice_pose(int i, uint32_t now_ms, uint32_t age_ms, int result);

#define DIE_HALF 44.0f          // half its width, px
#define DIE_REACH 56.0f         // furthest a corner gets from its centre as it turns
void dice_draw(const mask_t *m, const die_t *d, float cx, float cy);
