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
               a.n - b.n, 20 * (a.slant - b.slant), 20 * (a.cheek - b.cheek), 20 * (a.spiral - b.spiral)};
  float m = 0;
  for (int i = 0; i < 9; i++) if (fabsf(d[i]) > m) m = fabsf(d[i]);
  return m;
}
static float ear_step(face_params_t a, face_params_t b) {
  return fmaxf(fmaxf(20 * fabsf(a.perk - b.perk), 0.5f * fabsf(a.tilt - b.tilt)), fabsf(a.ear_gy - b.ear_gy));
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

  // Bored after 5 minutes, until touched.
  mood_player_init(&mp, 0);
  t = run(&mp, 0, 299000);
  CHECK(mp.playing != MOOD_BORED);
  t = run(&mp, t, 3000);
  CHECK(mp.playing == MOOD_BORED && mp.current.l.lid > 0.4f);
  mood_player_stay_awake(&mp, t);
  t = run(&mp, t, 400);
  CHECK(mp.playing != MOOD_BORED && mp.shown_layer == LAYER_BACKGROUND);

  // The style picks the face, and things around the eyes come and go with it.
  mood_player_init(&mp, 0);
  mood_player_style(&mp, MOOD_ROMANTIC);
  mood_player_music(&mp, true, 0);
  t = run(&mp, 0, 3000);
  CHECK(mp.shown_mood == MOOD_ROMANTIC && mp.current.prop[0].kind == PROP_HEART);
  mood_player_show(&mp, MOOD_WINK, t);
  t = run(&mp, t, 700);
  CHECK(mp.shown_mood == MOOD_WINK && mp.current.prop[0].kind == PROP_STAR && mp.current.r.h < 10);
  t = run(&mp, t, 1200);
  CHECK(mp.shown_mood == MOOD_ROMANTIC);
  mood_player_music(&mp, false, t);
  t = run(&mp, t, 1000);
  CHECK(!mp.current.prop[0].kind);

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

  // Four pats in 5s is love, for 4s; four in 8s is only happy.
  mood_player_init(&mp, 0);
  t = run(&mp, 0, 1000);
  for (int i = 0; i < 4; i++) { CHECK((mood_player_pat(&mp, t) == MOOD_LOVE) == (i == 3)); t = run(&mp, t, 1200); }
  CHECK(mp.shown_layer == LAYER_REACTION && mp.shown_mood == MOOD_LOVE);
  t = run(&mp, t, 2900);
  CHECK(mp.shown_layer == LAYER_BACKGROUND);
  t = run(&mp, t, 10000);
  for (int i = 0; i < 4; i++) { CHECK(mood_player_pat(&mp, t) != MOOD_LOVE); t = run(&mp, t, 2000); }

  // Four shakes: annoyed once the spinning stops, still so after half an hour, and a pat melts it.
  mood_player_init(&mp, 0);
  t = 0;
  for (int i = 0; i < 4; i++) { mood_player_shake(&mp, t); t = run(&mp, t, 5000); }
  CHECK(mp.shown_layer == LAYER_BACKGROUND && mp.playing == MOOD_ANNOYED && mp.current.l.slant < -0.2f);
  for (int i = 0; i < 6; i++) { mood_player_stay_awake(&mp, t); t = run(&mp, t, 300000); }
  CHECK(mp.playing == MOOD_ANNOYED);
  CHECK(mood_player_pat(&mp, t) == MOOD_ANNOYED);
  t = run(&mp, t, 2300);
  CHECK(mp.playing != MOOD_ANNOYED && mp.shown_mood != MOOD_ANNOYED);

  // Talking covers reactions and gives way to dizzy; the voice moves the eyes.
  mood_player_init(&mp, 0);
  mood_player_react(&mp, MOOD_CURIOUS, 3000, 0);
  mood_player_talk(&mp, MOOD_SPEAKING, 0);
  t = run(&mp, 0, 600);
  CHECK(mp.shown_layer == LAYER_TALK);
  const float quiet_h = mp.current.l.h;
  mood_player_voice(&mp, 1);
  t = run(&mp, t, 300);
  CHECK(mp.current.l.h > quiet_h + 5);
  mood_player_shake(&mp, t);
  t = run(&mp, t, 200);
  CHECK(mp.shown_layer == LAYER_DIZZY);
  t = run(&mp, t, 4000);
  CHECK(mp.shown_layer == LAYER_TALK);
  mood_player_talk(&mp, MOOD_IDLE, t);
  t = run(&mp, t, 100);
  CHECK(mp.shown_layer == LAYER_BACKGROUND);

  // A song: a curious look, then vibing on the beat, and never asleep meanwhile.
  mood_player_music(&mp, true, t);
  t = run(&mp, t, 1000);
  CHECK(mp.shown_mood == MOOD_CURIOUS);
  mood_player_beat(&mp, 400, 0);
  t = run(&mp, t, 1000);
  CHECK(mp.shown_mood == MOOD_VIBING);
  int bounces = 0;
  float low = 0;
  for (int i = 0; i < 8000; i++, t++) {
    const float gy = mood_player_tick(&mp, t).l.gy;
    if (low < -3 && gy > 0) bounces++, low = 0;
    if (gy < low) low = gy;
  }
  CHECK(bounces == 20);
  t = run(&mp, t, 900000);
  CHECK(mp.shown_mood == MOOD_VIBING);
  mood_player_music(&mp, false, t);
  t = run(&mp, t, 1000);
  CHECK(mp.shown_mood != MOOD_VIBING);

  // Chosen by hand: nothing passes over it by itself, however long.
  mood_player_init(&mp, 0);
  mood_player_choose(&mp, MOOD_HAPPY, 0);
  for (t = 0; t < 1200000; t++) { mood_player_tick(&mp, t); if (mp.shown_layer != LAYER_BACKGROUND) { CHECK(!"it moved on"); break; } }

  // Sad never lasts 30s; hammer random moods, pats and shakes at 1ms steps
  // and look for any discontinuity.
  mood_player_init(&mp, 0);
  uint32_t sad_since = 0;
  float worst = 0;
  face_params_t prev = mood_player_tick(&mp, 0);
  for (t = 1; t < 7200000; t++) {
    // Two-minute stretches: hammered, then left to the scheduler.
    if ((t / 120000) % 2 == 0) {
      int r = rand() % 4000;
      if (r < 2) mood_player_pat(&mp, t);
      else if (r == 4) mood_player_press(&mp, t);
      else if (r == 6) mood_player_name(&mp, t);
      else if (r == 5) mood_player_press_cancel(&mp);
      else if (r == 2) mood_player_shake(&mp, t);
      else if (r == 7) mood_player_react(&mp, rand() % 2 ? (mood_t)(MOOD_CURIOUS + rand() % 3) : (mood_t)(MOOD_SURPRISED + rand() % 10), 1000 + rand() % 3000, t);
      else if (r == 8) mood_player_talk(&mp, rand() % 2 ? MOOD_IDLE : (mood_t)(MOOD_LISTENING + rand() % 3), t);
      else if (r == 9) { mood_player_style(&mp, (mood_t)(MOOD_POP + rand() % 8)); mood_player_music(&mp, rand() % 2, t); }
      else if (r == 10) mood_player_beat(&mp, 300 + rand() % 700, rand() % 300);
      else if (r == 11) mood_player_goal(&mp, t);
      else if (r >= 12 && r < 30) mood_player_voice(&mp, rand() % 101 / 100.0f);
      else if (r == 3) {
        mood_t m = (mood_t)(rand() % (MOOD_ANNOYED + 1));
        if (m != mp.playing) force(&mp, m, t);  // the scheduler never restarts the mood it's in
      }
    }
    face_params_t f = mood_player_tick(&mp, t);
    float s = fmaxf(fmaxf(eye_step(prev.l, f.l), eye_step(prev.r, f.r)), fmaxf(20 * fabsf(prev.zzz - f.zzz), ear_step(prev, f)));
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
