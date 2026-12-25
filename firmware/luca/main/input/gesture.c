#include "input/gesture.h"

#include <stdlib.h>

void gesture_consume(gesture_t *g) {
  g->tap_done = g->swipe_done = true;
  g->pressed = false;
}

gesture_type_t gesture_poll(gesture_t *g, bool touched, int x, int y, uint32_t now_ms) {
  const bool was_down = g->down;
  g->down = touched;
  if (touched && !was_down) {
    g->press_x = x;
    g->press_y = y;
    g->press_ms = now_ms;
    g->tap_done = g->swipe_done = g->pressed = false;
  }
  if (touched) {
    g->x = x;
    g->y = y;
  }
  const int dx = g->x - g->press_x, dy = g->y - g->press_y;
  const int far = abs(dx) > abs(dy) ? abs(dx) : abs(dy);

  if (!g->swipe_done && !g->tap_done && far >= SWIPE_THRESHOLD_PX) {
    if (g->pressed) {
      g->pressed = false;
      return GESTURE_PRESS_CANCEL;
    }
    gesture_consume(g);
    if (abs(dx) >= abs(dy)) return dx > 0 ? GESTURE_SWIPE_RIGHT : GESTURE_SWIPE_LEFT;
    return dy > 0 ? GESTURE_SWIPE_DOWN : GESTURE_SWIPE_UP;
  }
  if (g->tap_done) return GESTURE_NONE;

  const uint32_t held = now_ms - g->press_ms;
  const uint32_t enough = g->holds ? HOLD_MS : HOLD_TAP_MS;
  if ((!touched && was_down) || (touched && held >= enough && far < PRESS_STILL_PX)) {
    gesture_consume(g);
    return touched && g->holds ? GESTURE_HOLD : GESTURE_TAP;
  }
  if (touched && !g->pressed && held >= PRESS_MS && far < PRESS_STILL_PX) {
    g->pressed = true;
    return GESTURE_PRESS;
  }
  return GESTURE_NONE;
}
