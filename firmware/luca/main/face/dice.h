// Luca — the dice page: the eyes become a pair of dice, or one coin. No LVGL
// dependency.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "face/mask.h"

#define DICE_ROLL_MS 900

typedef struct {
  float dx, dy;  // offset from where it rests, px
  float rot;     // radians
  float open;    // height, 0..1: they blink while waiting
  int face;      // 1..6, or 0 for blank
  bool coin;     // round, and `face` is a COIN_ side
} die_t;

// How die `i` (0 or 1) looks `age_ms` after a roll that lands on `result`; a
// `result` of 0 means nothing has been rolled yet.
die_t dice_pose(int i, uint32_t now_ms, uint32_t age_ms, int result);

enum { COIN_HEADS = 1, COIN_TAILS };  // heads is a face, tails a star of dots
die_t coin_pose(uint32_t now_ms, uint32_t age_ms, int side);

#define DIE_HALF 44.0f          // half its width, px
#define DIE_REACH 56.0f         // furthest a corner gets from its centre as it turns
void dice_draw(const mask_t *m, const die_t *d, float cx, float cy);
