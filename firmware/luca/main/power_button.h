// Luca — turns the power button's raw level into "short press". A long hold
// is somebody switching the device off, not asking for settings, and the
// press that switched it on doesn't count either.
//
// Pure logic; see host_test/power_button_test.c.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define POWER_SHORT_PRESS_MAX_MS 1000

typedef struct {
  bool ready;  // has been seen released since boot
  bool down;
  uint32_t down_ms;
} power_button_t;

// Call every frame. True once, on release, for a short press.
static inline bool power_button_poll(power_button_t *b, bool down, uint32_t now_ms) {
  bool pressed = false;
  if (!b->ready) {
    b->ready = !down;
  } else if (down && !b->down) {
    b->down_ms = now_ms;
  } else if (!down && b->down) {
    pressed = now_ms - b->down_ms < POWER_SHORT_PRESS_MAX_MS;
  }
  b->down = down && b->ready;
  return pressed;
}
