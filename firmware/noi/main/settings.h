// Noi — brightness and volume, remembered across power loss (M10).
#pragma once

#include <stdint.h>

#define BRIGHTNESS_MAX 100
#define VOLUME_MAX 10  // steps; 0 is silent

typedef struct {
  uint8_t brightness;  // 0..BRIGHTNESS_MAX; 0 is still readable, see backlight_set()
  uint8_t volume;      // 0..VOLUME_MAX
} settings_t;

// Loads what was saved, or defaults. NVS must be initialised.
settings_t settings_load(void);

// Call every frame. Writes to flash once the values have settled for a
// second, so dragging the slider costs one write rather than dozens.
void settings_tick(const settings_t *s, uint32_t now_ms);
