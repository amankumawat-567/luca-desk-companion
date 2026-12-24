#include "face/mood_model.h"

#include <math.h>

#define MIDDLE 50.0f
#define MARGIN 5.0f          // past the middle before it counts, so it doesn't flicker there
#define MARGIN_BACK 2.0f     // and to stop counting; near enough to rest to get there within the hour
#define SLEEPY_BELOW 30.0f
#define ONE_SHAKE_MS 1500    // the detector reports a long shake several times
#define SHAKES_IN_MS 60000

static float limit(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static bool above(float v, bool was) { return v > MIDDLE + (was ? -MARGIN_BACK : MARGIN); }

static void find_zone(mood_model_t *m) {
  const bool was_happy = m->zone == ZONE_CONTENT || m->zone == ZONE_LIVELY;
  const bool was_lively = m->zone == ZONE_LIVELY || m->zone == ZONE_ANNOYED;
  const bool happy = above(m->happiness, was_happy), lively = above(m->energy, was_lively);
  if (happy) m->zone = lively ? ZONE_LIVELY : ZONE_CONTENT;
  else if (m->zone != ZONE_ANNOYED) m->zone = lively ? ZONE_ANNOYED : ZONE_LOW;  // annoyed doesn't tire into sad
}

void mood_model_init(mood_model_t *m, uint32_t now_ms) {
  *m = (mood_model_t){.energy = MOOD_REST_ENERGY, .happiness = MOOD_REST_HAPPINESS, .last_ms = now_ms};
}

static void add(mood_model_t *m, float energy, float happiness) {
  m->energy = limit(m->energy + energy, 0, 100);
  m->happiness = limit(m->happiness + happiness, 0, 100);
}

static void shake(mood_model_t *m, uint32_t now_ms) {
  const bool same = m->shake_count && now_ms - m->shaken_ms < ONE_SHAKE_MS;
  m->shaken_ms = now_ms;
  if (same) return;
  add(m, 5, -10);
  m->shakes[m->shake_count++ % 4] = now_ms;
  if (m->shake_count < 4 || now_ms - m->shakes[m->shake_count % 4] > SHAKES_IN_MS) return;
  // Four in a minute is annoying however happy it was.
  m->happiness = limit(m->happiness, 0, 25);
  m->energy = limit(m->energy, 60, 100);
}

void mood_model_feel(mood_model_t *m, feel_t what, uint32_t now_ms) {
  switch (what) {
    case FEEL_PAT:
      add(m, 2, 8);
      if (m->zone == ZONE_ANNOYED) {
        m->happiness = limit(m->happiness, MIDDLE + MARGIN + 3, 100);  // one pat, and all is forgiven
        m->energy = limit(m->energy, 0, MIDDLE - MARGIN);
        m->shake_count = 0;
      }
      break;
    case FEEL_SONG: add(m, 5, 5); break;
    case FEEL_GOAL: add(m, 0, 10); break;
    case FEEL_SHAKE: shake(m, now_ms); break;
  }
  find_zone(m);
}

void mood_model_nudge(mood_model_t *m, float happiness) {
  add(m, 0, limit(happiness, -10, 10));
  find_zone(m);
}

void mood_model_tick(mood_model_t *m, uint32_t now_ms) {
  const uint32_t took = now_ms - m->last_ms;
  if (took < 1000) return;  // a frame's share is too small to add up well
  m->last_ms = now_ms;
  const float keep = powf(0.5f, (float)took / MOOD_HALVES_MS);
  const float energy = m->late ? MOOD_REST_ENERGY_LATE : MOOD_REST_ENERGY;
  m->energy = energy + (m->energy - energy) * keep;
  m->happiness = MOOD_REST_HAPPINESS + (m->happiness - MOOD_REST_HAPPINESS) * keep;
  find_zone(m);
}

bool mood_model_sleepy(const mood_model_t *m) { return m->energy < SLEEPY_BELOW; }
