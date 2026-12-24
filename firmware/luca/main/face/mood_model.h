// Luca — how it feels: energy and happiness, 0 to 100. What happens to Luca
// moves them, and they drift back to rest, halfway every 30 minutes. Where
// they are decides which moods come up. Pure logic.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MOOD_REST_ENERGY 40.0f
#define MOOD_REST_ENERGY_LATE 20.0f  // after 22:00
#define MOOD_REST_HAPPINESS 65.0f
#define MOOD_HALVES_MS (30.0f * 60 * 1000)

typedef enum {
  ZONE_CONTENT = 0,  // calm and happy: where it rests
  ZONE_LIVELY,
  ZONE_ANNOYED,  // until a pat, or about an hour
  ZONE_LOW,
} mood_zone_t;

typedef enum { FEEL_PAT, FEEL_SONG, FEEL_GOAL, FEEL_SHAKE } feel_t;  // GOAL: a focus session finished

typedef struct {
  float energy, happiness;
  mood_zone_t zone;
  bool late;
  uint32_t last_ms;
  uint32_t shaken_ms;           // when the shaking was last seen
  uint32_t shakes[4];           // when the latest separate shakes began
  int shake_count;
} mood_model_t;

void mood_model_init(mood_model_t *m, uint32_t now_ms);
void mood_model_feel(mood_model_t *m, feel_t what, uint32_t now_ms);
void mood_model_nudge(mood_model_t *m, float happiness);  // by the AI: 10 at most, either way
void mood_model_tick(mood_model_t *m, uint32_t now_ms);   // call every frame
bool mood_model_sleepy(const mood_model_t *m);
