// Luca — picks the resting mood: every 20 to 60s one of those that suit how it
// feels (mood_model.h). Pure logic; tested by host_test/mood_scheduler_test.c.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "face/mood_model.h"

typedef enum {
  MOOD_IDLE = 0,
  MOOD_DROWSY,
  MOOD_HAPPY,
  MOOD_SAD,
  MOOD_ASLEEP,
  // Settings store moods by number: add new ones at the end only.
  MOOD_ANNOYED,
  MOOD_CURIOUS,
  MOOD_EXCITED,
  MOOD_LOVE,
  MOOD_VIBING,
  MOOD_LISTENING,
  MOOD_THINKING,
  MOOD_SPEAKING,
  // While music plays: the style picks the face (more_faces.c).
  MOOD_POP,
  MOOD_DANCE,
  MOOD_HIPHOP,
  MOOD_ROCK,
  MOOD_LOFI,
  MOOD_ROMANTIC,
  MOOD_SAD_SONG,
  MOOD_FOCUS,
  // Everyday ones, shown for a few seconds. Bored is a resting mood.
  MOOD_SURPRISED,
  MOOD_LAUGHING,
  MOOD_CRYING,
  MOOD_CONFUSED,
  MOOD_PROUD,
  MOOD_SHY,
  MOOD_WINK,
  MOOD_COOL,
  MOOD_WORRIED,
  MOOD_STARSTRUCK,
  MOOD_BORED,
  MOOD_COUNT,
} mood_t;

#define MOOD_LAST_TO_CHOOSE MOOD_ASLEEP  // the settings page offers those up to here

typedef struct {
  mood_t mood;
  uint32_t next_roll_at_ms;
} mood_scheduler_t;

void mood_scheduler_init(mood_scheduler_t *s, uint32_t now_ms);

// The chance of each resting mood, in percent.
int mood_chance(mood_zone_t zone, bool sleepy, mood_t mood);

// Call every tick. Picks again once now_ms reaches the scheduled time. Returns
// true only when the mood actually differs from the previous one.
// Sad always leaves within 30s: its hold is capped, and it can't be picked
// twice in a row.
bool mood_scheduler_tick(mood_scheduler_t *s, mood_zone_t zone, bool sleepy, uint32_t now_ms);

// Switches to `mood` now and picks again 20-60s later.
void mood_scheduler_set(mood_scheduler_t *s, mood_t mood, uint32_t now_ms);
