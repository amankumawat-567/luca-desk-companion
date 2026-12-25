// Luca — what it remembers across power loss.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "board/display.h"
#include "board/speaker.h"

#define FOCUS_STEP_MIN 5
#define FOCUS_MAX_MIN 90
#define BREAK_MAX_MIN 30

typedef enum { LISTEN_OFF, LISTEN_NAME, LISTEN_TALK } listen_t;

typedef struct {
  uint8_t brightness;  // 0..BRIGHTNESS_MAX; 0 is still readable, see backlight_set()
  uint8_t volume;      // 0..VOLUME_MAX
  uint8_t theme;       // index into THEMES
  uint8_t mood;        // 0 = Auto, else 1 + mood_t
  uint8_t focus_min;   // 5..90, in steps of 5
  uint8_t break_min;   // 1..30
  uint8_t listen;      // a listen_t
  uint8_t quiet;       // 1: only alarms make a sound, and Luca's voice
} settings_t;

// Loads what was saved, or defaults. NVS must be initialised.
settings_t settings_load(void);

// Call every frame. Writes to flash once the values have settled for a
// second, so dragging the slider costs one write rather than dozens.
void settings_tick(const settings_t *s, uint32_t now_ms);
