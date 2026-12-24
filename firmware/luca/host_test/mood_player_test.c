// Host-side checks of the reaction rules and of "any animation can
// interrupt any other with no jump".
//
//   cc -I../main -o /tmp/player_test mood_player_test.c ../main/face/mood_player.c \
//      ../main/face/mood_scheduler.c ../main/face/anim_timeline.c -lm
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "face/mood_player.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

static float eye_step(eye_params_t a, eye_params_t b) {
  float d[] = {a.gx - b.gx, a.gy - b.gy, a.w - b.w, a.h - b.h, 20 * (a.lid - b.lid),
               20 * (a.slant - b.slant), 20 * (a.cheek - b.cheek), 20 * (a.spiral - b.spiral)};
  float m = 0;
  for (int i = 0; i < 8; i++) if (fabsf(d[i]) > m) m = fabsf(d[i]);
  return m;
}
static void force(mood_player_t *mp, mood_t m, uint32_t t) {
  mood_scheduler_set(&mp->scheduler, m, t);
  mp->playing = m;
  mp->mood_t0_ms = t;
}
static uint32_t run(mood_player_t *mp, uint32_t t, uint32_t ms) {
  for (uint32_t e = t + ms; t < e; t++) mood_player_tick(mp, t);
  return t;
}

int main(void) {
  srand(7);
  mood_player_t mp;
  uint32_t t;

  // A pat clears sad/drowsy/asleep, shows happy for 2s, then idle.
  mood_t clears[] = {MOOD_SAD, MOOD_DROWSY, MOOD_ASLEEP};
  for (int i = 0; i < 3; i++) {
    mood_player_init(&mp, 0);
    force(&mp, clears[i], 0);
    t = run(&mp, 0, 1500);
    face_params_t before = mp.current;
    mood_player_pat(&mp, t);
    t = run(&mp, t, 60);
    CHECK(mp.shown_layer == LAYER_HAPPY && eye_step(before.l, mp.current.l) > 2);  // visibly moving
    t = run(&mp, t, 1900);
    CHECK(mp.shown_layer == LAYER_HAPPY && mp.current.l.cheek > 0.99f);
    t = run(&mp, t, 100);
    CHECK(mp.shown_layer == LAYER_BACKGROUND && mp.playing == MOOD_IDLE);
  }

  // Dizzy outranks happy, and gives the screen back (sad survives a shake).
  mood_player_init(&mp, 0);
  force(&mp, MOOD_SAD, 0);
  t = run(&mp, 0, 1500);
  mood_player_shake(&mp, t);
  t = run(&mp, t, 1000);
  CHECK(mp.shown_layer == LAYER_DIZZY && mp.current.l.spiral > 0.99f);
  t = run(&mp, t, 2100);
  CHECK(mp.shown_layer == LAYER_BACKGROUND && mp.playing == MOOD_SAD);
  mood_player_shake(&mp, t);
  mood_player_pat(&mp, t + 1);
  t = run(&mp, t + 2, 500);
  CHECK(mp.shown_layer == LAYER_DIZZY && mp.playing == MOOD_IDLE);

  // Asleep after 10 minutes alone, and it stays asleep.
  mood_player_init(&mp, 0);
  t = run(&mp, 0, 600002);
  CHECK(mp.playing == MOOD_ASLEEP);
  t = run(&mp, t, 300000);
  CHECK(mp.playing == MOOD_ASLEEP && mp.current.zzz == 1.0f);
  mood_player_pat(&mp, t);
  t = run(&mp, t, 200);
  CHECK(mp.current.zzz == 0.0f);  // no "Z"s once woken

  // Its name wakes it, and it looks up, happy, for 2s.
  mood_player_init(&mp, 0);
  t = run(&mp, 0, 600002);
  mood_player_name(&mp, t);
  t = run(&mp, t, 1000);
  CHECK(mp.shown_layer == LAYER_HAPPY && mp.playing == MOOD_IDLE && mp.current.l.cheek > 0.99f);
  CHECK(mp.current.l.gy < -4.5f && mp.current.l.gy > -11.0f);
  t = run(&mp, t, 1400);
  CHECK(mp.shown_layer == LAYER_BACKGROUND && !mp.looking_up);
  mood_player_pat(&mp, t);
  t = run(&mp, t, 1000);
  CHECK(!mp.looking_up);  // a pat doesn't look up

  // Sad never lasts 30s; hammer random moods, pats and shakes at 1ms steps
  // and look for any discontinuity.
  mood_player_init(&mp, 0);
  uint32_t sad_since = 0;
  float worst = 0;
  face_params_t prev = mood_player_tick(&mp, 0);
  for (t = 1; t < 7200000; t++) {
    // Two-minute stretches: hammered, then left to the scheduler.
    if ((t / 120000) % 2 == 0) {
      int r = rand() % 3000;
      if (r < 2) mood_player_pat(&mp, t);
      else if (r == 4) mood_player_press(&mp, t);
      else if (r == 6) mood_player_name(&mp, t);
      else if (r == 5) mood_player_press_cancel(&mp);
      else if (r == 2) mood_player_shake(&mp, t);
      else if (r == 3) {
        mood_t m = (mood_t)(rand() % MOOD_COUNT);
        if (m != mp.playing) force(&mp, m, t);  // the scheduler never restarts the mood it's in
      }
    }
    face_params_t f = mood_player_tick(&mp, t);
    float s = fmaxf(fmaxf(eye_step(prev.l, f.l), eye_step(prev.r, f.r)), 20 * fabsf(prev.zzz - f.zzz));
    if (s > 1.5f) printf("jump %.1f at %u layer=%d mood=%d\n", s, t, mp.shown_layer, mp.playing);
    if (s > worst) worst = s;
    prev = f;
    if (mp.playing != MOOD_SAD) sad_since = t;
    else if (mp.mood_t0_ms > sad_since) sad_since = mp.mood_t0_ms;
    if (t - sad_since > 30000) { CHECK(!"sad lasted over 30s"); break; }
  }
  printf("largest change in 1ms: %.2f units\n", worst);
  CHECK(worst < 1.5f);
  printf("mood_player: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
