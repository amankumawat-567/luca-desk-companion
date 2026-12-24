#include "face/mood_player.h"

#include <math.h>
#include <stdlib.h>
#include "face/anim_timeline.h"

// Each mood is a formula of how long it has been playing: `u` is that time in
// ms, and the result is a pose for both eyes.

// The eye at rest, which the theme decides.
static float s_w = 36, s_h = 44, s_n = 4;

void mood_player_set_shape(float w, float h, float n) {
  s_w = w;
  s_h = h;
  s_n = n;
}

static eye_params_t rest(void) {
  eye_params_t e = eye_params_neutral();
  e.w = s_w;
  e.h = s_h;
  e.n = s_n;
  return e;
}

static face_params_t both(eye_params_t e) {
  face_params_t f;
  f.l = e;
  f.r = e;
  f.zzz = 0;
  return f;
}

// Asleep: flat bars that breathe, sitting lower than the open eye, with "Z"s
// drifting up beside them (zzz_draw.h).
static face_params_t eval_asleep(uint32_t t) {
  float br = anim_wave((float)t, 3800.0f);
  eye_params_t e = rest();
  e.h = 7.0f;
  e.n = 4.0f;
  e.w = 36.0f + 2.0f * br;
  e.gy = 13.0f + 3.0f * br;
  face_params_t f = both(e);
  f.zzz = 1.0f;
  return f;
}

// Nodding off: droop, sink, jolt half open, give in — then settle into Asleep.
static face_params_t eval_drowsy(uint32_t t, uint32_t u_ms) {
  float u = (float)u_ms;
  float lid = 0.45f * anim_go(u, 300, 800) + 0.4f * anim_go(u, 1500, 2100) -
              0.5f * anim_go(u, 2400, 2650) + 0.5f * anim_go(u, 3500, 4600);
  eye_params_t e = rest();
  e.lid = lid;
  e.gy = 8.0f * lid;
  face_params_t f = both(e);
  if (u > 4600.0f) f = face_params_lerp(f, eval_asleep(t), anim_ease01((u - 4600.0f) / 900.0f));
  return f;
}

// Happy: squash, pop into arcs (the lower lid curves up and the shape goes
// rounder), bounce a couple of times, settle.
#define HAPPY_LEAD_MS 280  // skips the pause before the squash, so a pat shows at once
#define LOOK_UP 5.0f       // how far, when it hears its name
#define HAPPY_POP_MS 540   // arcs fully formed, bouncing starts
static face_params_t eval_happy(uint32_t u_ms) {
  float u = (float)u_ms;
  float hp = anim_go(u, 420, 540);
  float sq = anim_hold(u, 280, 380, 420, 520);
  float bob = hp * -5.0f * fabsf(anim_wave(u - 540.0f, 760.0f)) * (1.0f - anim_go(u, 1700, 2500));
  eye_params_t e = rest();
  e.gy = 5.0f * sq + bob;
  // The arcs are the same size in every theme.
  e.w = s_w + 6.0f * sq + (38.0f - s_w) * hp;
  e.h = s_h - 18.0f * sq + (40.0f - s_h) * hp;
  e.cheek = hp;
  e.n = s_n + (2.2f - s_n) * hp;
  return both(e);
}

// Dizzy: the eyes rattle, curl into spirals that wobble around each other,
// then shrink back and blink once. `spin_ms` is when the shrinking starts;
// another shake pushes it later.
#define DIZZY_LEAD_MS 200     // skips the pause before the rattle, so a shake shows at once
#define DIZZY_SPIN_MS 2700    // lead-in + 2.5s
#define DIZZY_BLINK_MS 250    // after spin_ms: spirals gone, blink
#define DIZZY_END_MS (DIZZY_BLINK_MS + 280)
static face_params_t eval_dizzy(uint32_t u_ms, uint32_t spin_ms) {
  float u = (float)u_ms, end = (float)spin_ms;
  float dz = anim_hold(u, 700, 860, end, end + 150.0f);
  float wob = 4.0f * dz;
  eye_params_t e = rest();
  e.gx = 7.0f * anim_hold(u, 200, 260, 650, 750) * anim_wave(u, 110.0f);
  e.h = s_h * (1.0f - 0.9f * anim_blink(u, end + DIZZY_BLINK_MS));
  e.spiral = dz;
  e.spin = fmodf(u, 850.0f) / 850.0f * 2.0f * 3.14159265f;
  face_params_t f = both(e);
  f.l.gx += wob * anim_wave(u, 1000.0f);
  f.l.gy += wob * anim_wave(u + 250.0f, 1000.0f);
  f.r.gx += wob * anim_wave(u + 500.0f, 1000.0f);
  f.r.gy += wob * anim_wave(u + 750.0f, 1000.0f);
  return f;
}

// Sad: outer corners slope, eyes sink and sway slowly, with a heavy blink
// now and then.
static face_params_t eval_sad(uint32_t u_ms) {
  float u = (float)u_ms;
  float sd = anim_go(u, 500, 900);
  float heavy = 0.0f;
  if (u > 2500.0f) heavy = anim_hold(fmodf(u - 2500.0f, 5000.0f), 0, 250, 350, 700);
  eye_params_t e = rest();
  e.gx = sd * 3.0f * anim_wave(u, 2800.0f);
  e.gy = sd * (6.0f + 2.0f * anim_wave(u, 1900.0f));
  e.h = s_h * (1.0f - 0.8f * heavy);
  e.lid = 0.34f * sd;
  e.slant = 0.55f * sd * (1.0f - heavy);
  return both(e);
}

static void idle_reset_timers(mood_player_t *mp, uint32_t now_ms) {
  mp->blinking = false;
  mp->glancing = false;
  mp->next_blink_at_ms = now_ms + 2000 + (uint32_t)(rand() % 4001);   // every 2-6s
  mp->next_glance_at_ms = now_ms + 4000 + (uint32_t)(rand() % 8001);  // every 4-12s
}

// Idle: the gaze wanders and never fully stops, the height breathes
// ~2%, and blinks/glances play on top.
static face_params_t eval_idle(mood_player_t *mp, uint32_t t_ms) {
  float t = (float)t_ms;

  float b = 0.0f;
  if (mp->blinking) {
    float ub = (float)(t_ms - mp->blink_t0_ms);
    b = anim_blink(ub, 0.0f);
    if (mp->blink_double) {
      float second = anim_blink(ub, 360.0f);
      if (second > b) b = second;
    }
    if (ub > (mp->blink_double ? 640.0f : 280.0f)) {
      mp->blinking = false;
      mp->next_blink_at_ms = t_ms + 2000 + (uint32_t)(rand() % 4001);
    }
  } else if (t_ms >= mp->next_blink_at_ms) {
    mp->blinking = true;
    mp->blink_t0_ms = t_ms;
    mp->blink_double = (rand() % 100) < 30;  // sometimes double
  }

  eye_params_t e = rest();
  e.gx = 5.0f * anim_wave(t, 6100.0f) + 3.0f * anim_wave(t, 3700.0f);  // stays within 8px
  e.gy = 3.0f * anim_wave(t, 4700.0f);
  e.h = (s_h + anim_wave(t, 2600.0f)) * (1.0f - 0.9f * b);
  e.w = s_w + 5.0f * b;
  face_params_t f = both(e);

  // Glance: both eyes dart sideways; the leading eye grows, the other shrinks.
  if (mp->glancing) {
    float ug = (float)(t_ms - mp->glance_t0_ms);
    float hold_end = (float)mp->glance_hold_ms;
    float g = mp->glance_dir * anim_hold(ug, 0, 120, hold_end, hold_end + 140.0f);
    float m = fabsf(g);
    // The wander gives way to the dart, so the two never add up past the edge.
    f.l.gx = f.r.gx = e.gx * (1.0f - m) + 14.0f * g;
    f.l.w += (g < 0) ? 5.0f * m : -10.0f * m;
    f.l.h += (g < 0) ? 6.0f * m : -13.0f * m;
    f.r.w += (g > 0) ? 5.0f * m : -10.0f * m;
    f.r.h += (g > 0) ? 6.0f * m : -13.0f * m;
    if (ug > hold_end + 140.0f) {
      mp->glancing = false;
      mp->next_glance_at_ms = t_ms + 4000 + (uint32_t)(rand() % 8001);
    }
  } else if (t_ms >= mp->next_glance_at_ms && !mp->blinking) {
    mp->glancing = true;
    mp->glance_t0_ms = t_ms;
    mp->glance_dir = (rand() % 2) ? 1.0f : -1.0f;
    mp->glance_hold_ms = 500 + (uint32_t)(rand() % 1001);  // held 0.5-1.5s
  }
  return f;
}

// How long to cross-fade when the mood changes: its own way-out time when
// returning to idle, its way-in time otherwise.
static uint32_t blend_ms_for(mood_t from, mood_t to) {
  if (to == MOOD_IDLE) {
    switch (from) {
      case MOOD_HAPPY: return 160;
      case MOOD_SAD: return 250;
      default: return 300;
    }
  }
  switch (to) {
    case MOOD_DROWSY: return 500;
    case MOOD_ASLEEP: return 300;
    case MOOD_HAPPY: return 220;
    case MOOD_SAD: return 400;
    default: return 200;
  }
}

// Leaving a reaction uses its own way-out time; entering one is quick, since
// a touch or shake has to change the face within 100ms.
static uint32_t layer_blend_ms(layer_t from, layer_t to) {
  if (to == LAYER_DIZZY) return 60;
  if (to == LAYER_HAPPY) return 100;
  return from == LAYER_HAPPY ? 160 : 200;
}

static void start_blend(mood_player_t *mp, uint32_t now_ms, uint32_t ms) {
  mp->blend_from = mp->current;  // whatever was on screen, mid-animation or not
  mp->blend_t0_ms = now_ms;
  mp->blend_ms = ms;
}

static void set_background(mood_player_t *mp, mood_t mood, uint32_t now_ms) {
  mood_scheduler_set(&mp->scheduler, mood, now_ms);
  mp->playing = mood;
  mp->mood_t0_ms = now_ms;
}

void mood_player_init(mood_player_t *mp, uint32_t now_ms) {
  *mp = (mood_player_t){0};
  set_background(mp, MOOD_IDLE, now_ms);
  mp->last_touched_ms = now_ms;
  mp->shown_layer = LAYER_BACKGROUND;
  mp->shown_mood = MOOD_IDLE;
  mp->current = face_params_neutral();
  idle_reset_timers(mp, now_ms);
}

static void start_happy(mood_player_t *mp, uint32_t now_ms) {
  mp->happy = true;
  mp->happy_t0_ms = now_ms - HAPPY_LEAD_MS;
}

void mood_player_press(mood_player_t *mp, uint32_t now_ms) {
  if (mp->dizzy || mp->happy) return;
  start_happy(mp, now_ms);
  mp->happy_until_ms = now_ms + 1000;
  mp->pressing = true;
}

void mood_player_press_cancel(mood_player_t *mp) {
  if (mp->pressing) mp->happy = false;
  mp->pressing = false;
}

mood_t mood_player_pat(mood_player_t *mp, uint32_t now_ms) {
  const mood_t was = mp->playing;
  mp->last_touched_ms = now_ms;
  if (!mp->chosen && (mp->playing == MOOD_SAD || mp->playing == MOOD_DROWSY || mp->playing == MOOD_ASLEEP)) {
    set_background(mp, MOOD_IDLE, now_ms);
  }
  if (mp->dizzy) return was;  // dizzy outranks happy

  if (!mp->happy) {
    start_happy(mp, now_ms);
  } else if (!mp->pressing && now_ms - mp->happy_t0_ms >= HAPPY_POP_MS) {
    mp->happy_t0_ms = now_ms - HAPPY_POP_MS;  // already arcs: bounce again
    start_blend(mp, now_ms, 100);
  }
  mp->pressing = false;
  mp->happy_until_ms = now_ms + 2000;
  return was;
}

void mood_player_name(mood_player_t *mp, uint32_t now_ms) {
  const bool was_happy = mp->happy;
  mood_player_pat(mp, now_ms);
  if (!mp->happy || mp->looking_up) return;
  // The ears spring up first; the eyes turn happy a third of a second later.
  if (!was_happy) mp->happy_t0_ms = now_ms - 70;
  mp->happy_until_ms = now_ms + 2300;
  mp->looking_up = true;
  mp->look_up_t0_ms = now_ms;
}

void mood_player_shake(mood_player_t *mp, uint32_t now_ms) {
  mp->last_touched_ms = now_ms;
  // Nobody sleeps through a shake. Sad is left alone: only a pat consoles it.
  if (!mp->chosen && (mp->playing == MOOD_DROWSY || mp->playing == MOOD_ASLEEP)) set_background(mp, MOOD_IDLE, now_ms);
  mp->happy = mp->pressing = false;

  uint32_t u = now_ms - mp->dizzy_t0_ms;
  if (mp->dizzy && u < mp->dizzy_spin_ms) {
    if (mp->dizzy_spin_ms < u + 2000) mp->dizzy_spin_ms = u + 2000;  // still going: keep spinning
    return;
  }
  if (mp->dizzy) start_blend(mp, now_ms, 60);  // already recovering: start over
  mp->dizzy = true;
  mp->dizzy_t0_ms = now_ms - DIZZY_LEAD_MS;
  mp->dizzy_spin_ms = DIZZY_SPIN_MS;
}

#ifndef SLEEP_AFTER_MS
#define SLEEP_AFTER_MS (10u * 60u * 1000u)
#endif

// Background mood: left alone for 10 minutes Luca falls asleep and stays that
// way until touched or shaken; otherwise the random scheduler decides.
static void background_tick(mood_player_t *mp, uint32_t now_ms) {
  if (mp->chosen) return;  // holds until Auto is picked
  if (mood_player_left_alone(mp, now_ms)) {
    if (mp->playing != MOOD_ASLEEP) set_background(mp, MOOD_ASLEEP, now_ms);
  } else if (mood_scheduler_tick(&mp->scheduler, now_ms)) {
    mp->playing = mp->scheduler.mood;
    mp->mood_t0_ms = now_ms;
  }
}

void mood_player_choose(mood_player_t *mp, mood_t mood, uint32_t now_ms) {
  mp->chosen = true;
  mp->last_touched_ms = now_ms;
  if (mood != mp->playing) set_background(mp, mood, now_ms);
}

void mood_player_auto(mood_player_t *mp, uint32_t now_ms) {
  if (mp->chosen) set_background(mp, MOOD_IDLE, now_ms);
  mp->chosen = false;
  mp->last_touched_ms = now_ms;
}

face_params_t mood_player_idle(mood_player_t *mp, uint32_t now_ms) { return eval_idle(mp, now_ms); }

face_params_t mood_still(mood_t mood) {
  switch (mood) {
    case MOOD_HAPPY: return eval_happy(5000);
    case MOOD_SAD: return eval_sad(1000);
    case MOOD_ASLEEP: return eval_asleep(0);
    case MOOD_DROWSY: {
      eye_params_t e = rest();
      e.lid = 0.5f;
      e.gy = 5.0f;
      return both(e);
    }
    default: return both(rest());
  }
}

face_params_t timer_pose(uint32_t now_ms, float fill) {
  eye_params_t e = rest();
  e.gx = 3.0f * anim_wave((float)(now_ms % 7000), 7000.0f);
  e.lid = 1.0f - fill;
  return both(e);
}

face_params_t alert_pose(uint32_t u_ms) {
  float u = (float)u_ms;
  float pop = anim_hold(u, 100, 230, 420, 560) + anim_hold(u, 640, 770, 960, 1100);
  float grow = 1.08f + 0.17f * pop;
  eye_params_t e = rest();
  e.w *= grow;
  e.h *= grow;
  e.gx = 3.0f * (anim_go(u, 100, 200) - anim_go(u, 1000, 1100)) * anim_wave(u, 170.0f);
  e.gy = -2.0f * pop;
  return both(e);
}

void mood_player_stay_awake(mood_player_t *mp, uint32_t now_ms) { mp->last_touched_ms = now_ms; }

bool mood_player_left_alone(const mood_player_t *mp, uint32_t now_ms) {
  return now_ms - mp->last_touched_ms >= SLEEP_AFTER_MS;
}

// The one place that decides what gets the screen.
static layer_t top_layer(mood_player_t *mp, uint32_t now_ms) {
  if (mp->dizzy && now_ms - mp->dizzy_t0_ms >= mp->dizzy_spin_ms + DIZZY_END_MS) mp->dizzy = false;
  if (mp->happy && (int32_t)(now_ms - mp->happy_until_ms) >= 0) mp->happy = false;
  if (!mp->happy) mp->looking_up = false;
  if (mp->dizzy) return LAYER_DIZZY;
  if (mp->happy) return LAYER_HAPPY;
  return LAYER_BACKGROUND;
}

face_params_t mood_player_tick(mood_player_t *mp, uint32_t now_ms) {
  background_tick(mp, now_ms);
  layer_t layer = top_layer(mp, now_ms);

  bool layer_changed = layer != mp->shown_layer;
  bool mood_changed = layer == LAYER_BACKGROUND && mp->playing != mp->shown_mood;
  if (layer_changed || mood_changed) {
    start_blend(mp, now_ms,
                layer_changed ? layer_blend_ms(mp->shown_layer, layer) : blend_ms_for(mp->shown_mood, mp->playing));
    if (layer == LAYER_BACKGROUND && mp->playing == MOOD_IDLE) idle_reset_timers(mp, now_ms);
    mp->shown_layer = layer;
  }
  if (layer == LAYER_BACKGROUND) mp->shown_mood = mp->playing;

  uint32_t u = now_ms - mp->mood_t0_ms;
  face_params_t target;
  if (layer == LAYER_DIZZY) {
    target = eval_dizzy(now_ms - mp->dizzy_t0_ms, mp->dizzy_spin_ms);
  } else if (layer == LAYER_HAPPY) {
    target = eval_happy(now_ms - mp->happy_t0_ms);
    if (mp->looking_up) {
      const float up = LOOK_UP * anim_go((float)(now_ms - mp->look_up_t0_ms), 0, 200);
      target.l.gy -= up;
      target.r.gy -= up;
    }
  } else {
    switch (mp->playing) {
      case MOOD_DROWSY: target = eval_drowsy(now_ms, u); break;
      case MOOD_ASLEEP: target = eval_asleep(now_ms); break;
      case MOOD_HAPPY: target = eval_happy(u + HAPPY_LEAD_MS); break;
      case MOOD_SAD: target = eval_sad(u); break;
      default: target = eval_idle(mp, now_ms); break;
    }
  }

  uint32_t b = now_ms - mp->blend_t0_ms;
  if (b < mp->blend_ms) {
    target = face_params_lerp(mp->blend_from, target, anim_ease01((float)b / (float)mp->blend_ms));
  }
  mp->current = target;
  return target;
}
