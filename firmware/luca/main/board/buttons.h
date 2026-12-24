// The power, + and - buttons, and the charging signal.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  bool power;   // a short press, on release
  int volume;   // +1, -1 or 0
} button_events_t;

void buttons_init(void);

// Call once a frame, which is also all the debouncing these need. `touched`
// is whether a finger is on the screen.
button_events_t buttons_poll(bool touched, uint32_t now_ms);

bool board_charging(void);
