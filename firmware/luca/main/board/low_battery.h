// Luca — is the battery about to give out? Pure logic, fed with what
// board_supply_mv() reads every few seconds.
//
// The board can't tell how full the battery is: the reading stays at its
// highest for hours, and falls only once the 3.3 V supply itself gives way. In
// the one run measured so far (25 Dec 2026, 3 h 21 min) it went under 4000
// three minutes before the end, and never came back.
#pragma once

#include <stdbool.h>

#define BATTERY_LOOK_MS 5000
#define BATTERY_LOW_MV 4000
#define BATTERY_FINE_MV 4800
#define BATTERY_SURE 4  // readings in a row: a loud moment can pull the supply down, too

typedef struct {
  bool low;
  int against;  // readings in a row that say otherwise
} low_battery_t;

// mv 0: no reading, which says nothing. True if `low` changed.
static inline bool low_battery_look(low_battery_t *b, int mv, bool on_computer) {
  if (on_computer) {
    const bool was = b->low;
    *b = (low_battery_t){0};
    return was;
  }
  if (!mv) return false;
  if (b->low ? mv < BATTERY_FINE_MV : mv >= BATTERY_LOW_MV) {
    b->against = 0;
    return false;
  }
  if (++b->against < BATTERY_SURE) return false;
  b->low = !b->low;
  b->against = 0;
  return true;
}
