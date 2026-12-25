// A scripted day, and how long it takes to get over things.
#include <stdio.h>
#include "face/mood_model.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s (energy %.0f, happiness %.0f, zone %d)\n", __LINE__, #c, m.energy, m.happiness, m.zone); failed = 1; } } while (0)
static mood_model_t m;
static uint32_t now;
static int changes;
static void wait_s(int s) {
  for (uint32_t end = now + (uint32_t)s * 1000; now < end; now += 30) {
    const mood_zone_t was = m.zone;
    mood_model_tick(&m, now);
    changes += m.zone != was;
  }
}
static void feel(feel_t what, int times, int gap_s) {
  for (int i = 0; i < times; i++) { mood_model_feel(&m, what, now); wait_s(gap_s); }
}

int main(void) {
  int failed = 0;
  // 08:00: wakes content, and is still so after two quiet hours.
  mood_model_init(&m, now);
  wait_s(2 * 3600);
  CHECK(m.zone == ZONE_CONTENT && !mood_model_sleepy(&m) && m.happiness > 64 && m.energy > 39);
  // 10:00: one shake is not a grudge.
  feel(FEEL_SHAKE, 1, 5);
  CHECK(m.zone == ZONE_CONTENT);
  wait_s(3600);
  // 11:00: a focus session finished, some pats and a few songs: lively.
  feel(FEEL_GOAL, 1, 60); feel(FEEL_PAT, 3, 10); feel(FEEL_SONG, 4, 180);
  CHECK(m.zone == ZONE_LIVELY);
  wait_s(3600);
  CHECK(m.zone == ZONE_CONTENT);  // back within the hour
  // 13:30: four shakes in a minute, in the best of moods.
  m.happiness = 100;
  feel(FEEL_SHAKE, 3, 10);
  CHECK(m.zone != ZONE_ANNOYED);
  feel(FEEL_SHAKE, 1, 1);
  CHECK(m.zone == ZONE_ANNOYED);
  wait_s(40 * 60);
  CHECK(m.zone == ZONE_ANNOYED);
  changes = 0;
  wait_s(30 * 60);
  CHECK(m.zone == ZONE_CONTENT && changes == 1);  // straight there, not by way of sad
  // 15:00: annoyed again, and one pat is enough.
  feel(FEEL_SHAKE, 4, 5);
  CHECK(m.zone == ZONE_ANNOYED);
  feel(FEEL_PAT, 1, 1);
  CHECK(m.zone == ZONE_CONTENT);
  feel(FEEL_SHAKE, 1, 2);
  CHECK(m.zone != ZONE_ANNOYED);  // forgiven means the count starts over
  // One long shake is one shake, though the detector reports it every 0.6s.
  mood_model_init(&m, now);
  for (int i = 0; i < 8; i++) { mood_model_feel(&m, FEEL_SHAKE, now); now += 600; }
  CHECK(m.zone == ZONE_CONTENT && m.happiness > 54);
  // Slowly shaken all afternoon: low or annoyed, and over it within the hour.
  mood_model_init(&m, now);
  feel(FEEL_SHAKE, 3, 120);
  CHECK(m.zone != ZONE_CONTENT && m.zone != ZONE_LIVELY);
  wait_s(3600);
  CHECK(m.zone == ZONE_CONTENT);
  // 22:00: tired, but not unhappy; rested again by morning.
  m.late = true;
  wait_s(90 * 60);
  CHECK(m.zone == ZONE_CONTENT && mood_model_sleepy(&m));
  m.late = false;
  wait_s(90 * 60);
  CHECK(!mood_model_sleepy(&m));
  // No flicker right at an edge.
  changes = 0;
  for (int i = 0; i < 100; i++) { m.happiness = i % 2 ? 49 : 51; wait_s(1); }
  CHECK(changes <= 1);
  // The AI can only nudge.
  mood_model_init(&m, now);
  mood_model_nudge(&m, -80);
  CHECK(m.happiness == 55);
  mood_model_nudge(&m, 80);
  CHECK(m.happiness == 65);
  // Never out of range.
  feel(FEEL_PAT, 50, 0); feel(FEEL_SONG, 50, 0);
  CHECK(m.happiness == 100 && m.energy == 100);
  feel(FEEL_SHAKE, 30, 2);
  CHECK(m.happiness >= 0 && m.energy <= 100);
  printf("mood_model: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
