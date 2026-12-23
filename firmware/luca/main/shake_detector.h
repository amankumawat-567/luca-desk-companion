// Luca — tells a deliberate shake from a desk bump (M5). A shake is a hand
// swinging the device back and forth: several strong swings, each opposing
// the last, spread over time. A bump is one hit whose ringing dies out
// within a tenth of a second or so, however hard it is.
//
// Pure logic with no ESP-IDF dependency; see host_test/shake_detector_test.c.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Starting values, to tune on the device.
#define SHAKE_SWING_MG 600         // how hard a swing must be, gravity removed
#define SHAKE_SWINGS 5             // opposing swings needed
#define SHAKE_MIN_GAP_MS 40        // closer than this is ringing, not a hand
#define SHAKE_MAX_GAP_MS 300       // a longer pause starts the count again
#define SHAKE_REFRACTORY_MS 600    // one shake is reported once

typedef struct {
  bool primed;
  float gx, gy, gz;  // slow average = gravity, mg
  float sx, sy, sz;  // direction of the last counted swing
  int swings;
  uint32_t last_swing_ms;
  uint32_t quiet_until_ms;
  float peak_mg;  // strongest motion since the caller last cleared it, for tuning
} shake_detector_t;

// Feed one accelerometer sample (mg), every 10ms. True when a shake completes.
bool shake_detector_feed(shake_detector_t *d, float x, float y, float z, uint32_t t_ms);
