// Luca — tells taps from swipes. Pure logic; host_test/gesture_test.c replays
// touches recorded on the device.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
  GESTURE_NONE = 0,
  GESTURE_PRESS,         // a finger is resting: probably a pat, may still become a swipe
  GESTURE_PRESS_CANCEL,  // ...and it did; the swipe is reported on the next frame
  GESTURE_TAP,
  GESTURE_SWIPE_UP,
  GESTURE_SWIPE_DOWN,
  GESTURE_SWIPE_LEFT,
  GESTURE_SWIPE_RIGHT,
} gesture_type_t;

#define SWIPE_THRESHOLD_PX 24

// The touch chip holds the first position for up to 90ms before it admits a
// finger is moving. So a resting finger only counts as a tap once that time
// is well past, and PRESS lets the face react sooner (M4's 100ms).
#define PRESS_MS 50
#define HOLD_TAP_MS 150
#define PRESS_STILL_PX 8

typedef struct {
  bool down;
  bool tap_done, swipe_done;  // already reported for this contact
  bool pressed;               // PRESS sent, and neither TAP nor PRESS_CANCEL since
  uint32_t press_ms;
  int press_x, press_y;  // where the contact began
  int x, y;              // where it was last seen
} gesture_t;

// Call once a frame. A swipe is reported as soon as it has moved far enough,
// a tap on release or after HOLD_TAP_MS. Never both for one contact, so a
// swipe never counts as a pat (M8).
gesture_type_t gesture_poll(gesture_t *g, bool touched, int x, int y, uint32_t now_ms);

// A finger already down won't produce anything more until it lifts.
void gesture_consume(gesture_t *g);
