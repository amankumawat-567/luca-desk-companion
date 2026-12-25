// The power, + and - buttons, and whether a computer is plugged in.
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

// A plain charger can't be seen: the pin for that is taken by the PSRAM.
bool board_on_computer(void);
