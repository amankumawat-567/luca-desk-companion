#include "mood_player.h"

#include <math.h>
#include <stdlib.h>
#include "anim_timeline.h"

// Every formula below is the PRD animation sheet's, in its units, so the
// two can be read against each other. Where the sheet loops a fixed demo
// cycle but the PRD's behaviour table asks for randomness (blink every
// 2-6s, glance every 4-12s held 0.5-1.5s), the timing is randomised here
// and the sheet's SHAPE is kept.

static face_params_t both(eye_params_t e) {
  face_params_t f;
  f.l = e;
  f.r = e;
  return f;
}

// Asleep: flat bars that breathe, sitting lower than the open eye.
// (The PRD's drifting "Z"s aren't drawn yet — they live outside the eye
// canvases and are a decorative extra, not part of the eye model.)
static face_params_t eval_asleep(uint32_t t) {
  float br = anim_wave((float)t, 3800.0f);
  eye_params_t e = eye_params_neutral();
  e.h = 7.0f;
  e.w = 36.0f + 2.0f * br;
  e.gy = 13.0f + 3.0f * br;
  return both(e);
}

// Nodding off: droop, sink, jolt half open, give in — then settle into Asleep.
static face_params_t eval_drowsy(uint32_t t, uint32_t u_ms) {
  float u = (float)u_ms;
  float lid = 0.45f * anim_go(u, 300, 800) + 0.4f * anim_go(u, 1500, 2100) -
              0.5f * anim_go(u, 2400, 2650) + 0.5f * anim_go(u, 3500, 4600);
  eye_params_t e = eye_params_neutral();
  e.lid = lid;
  e.gy = 8.0f * lid;
  face_params_t f = both(e);
  if (u > 4600.0f) f = face_params_lerp(f, eval_asleep(t), anim_ease01((u - 4600.0f) / 900.0f));
  return f;
}

// Happy: squash, pop into arcs (the lower lid curves up and the shape goes
// rounder), bounce a couple of times, settle.
static face_params_t eval_happy(uint32_t u_ms) {
  float u = (float)u_ms;
  float hp = anim_go(u, 420, 540);
  float sq = anim_hold(u, 280, 380, 420, 520);
  float bob = hp * -5.0f * fabsf(anim_wave(u - 540.0f, 760.0f)) * (1.0f - anim_go(u, 1700, 2500));
  eye_params_t e = eye_params_neutral();
  e.gy = 5.0f * sq + bob;
  e.w = 36.0f + 6.0f * sq + 2.0f * hp;
  e.h = 44.0f - 18.0f * sq - 4.0f * hp;
  e.cheek = hp;
  e.n = 4.0f - 1.8f * hp;
  return both(e);
}

// Sad: outer corners slope, eyes sink and sway slowly, with a heavy blink
// now and then (the sheet blinks once; a held mood repeats it).
static face_params_t eval_sad(uint32_t u_ms) {
  float u = (float)u_ms;
  float sd = anim_go(u, 500, 900);
  float heavy = 0.0f;
  if (u > 2500.0f) heavy = anim_hold(fmodf(u - 2500.0f, 5000.0f), 0, 250, 350, 700);
  eye_params_t e = eye_params_neutral();
  e.gx = sd * 3.0f * anim_wave(u, 2800.0f);
  e.gy = sd * (6.0f + 2.0f * anim_wave(u, 1900.0f));
  e.h = 44.0f * (1.0f - 0.8f * heavy);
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

// Idle (M2): the gaze wanders and never fully stops, the height breathes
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
    mp->blink_double = (rand() % 100) < 30;  // PRD: "sometimes double"
  }

  eye_params_t e = eye_params_neutral();
  e.gx = 5.0f * anim_wave(t, 6100.0f) + 3.0f * anim_wave(t, 3700.0f);  // stays within 8px
  e.gy = 3.0f * anim_wave(t, 4700.0f);
  e.h = (44.0f + anim_wave(t, 2600.0f)) * (1.0f - 0.9f * b);
  e.w = 36.0f + 5.0f * b;
  face_params_t f = both(e);

  // Glance: both eyes dart sideways; the leading eye grows, the other shrinks.
  if (mp->glancing) {
    float ug = (float)(t_ms - mp->glance_t0_ms);
    float hold_end = (float)mp->glance_hold_ms;
    float g = mp->glance_dir * anim_hold(ug, 0, 120, hold_end, hold_end + 140.0f);
    float m = fabsf(g);
    f.l.gx += 14.0f * g;
    f.r.gx += 14.0f * g;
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

// How long to cross-fade when the mood changes: the PRD's way-out time when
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

void mood_player_init(mood_player_t *mp, uint32_t now_ms) {
  mood_scheduler_init(&mp->scheduler, now_ms);
  mp->playing = MOOD_IDLE;
  mp->mood_t0_ms = now_ms;
  mp->current = face_params_neutral();
  mp->blend_from = mp->current;
  mp->blend_ms = 0;
  idle_reset_timers(mp, now_ms);
}

face_params_t mood_player_tick(mood_player_t *mp, uint32_t now_ms) {
  if (mood_scheduler_tick(&mp->scheduler, now_ms)) {
    mp->blend_from = mp->current;  // whatever was on screen, mid-animation or not
    mp->blend_ms = blend_ms_for(mp->playing, mp->scheduler.mood);
    mp->playing = mp->scheduler.mood;
    mp->mood_t0_ms = now_ms;
    if (mp->playing == MOOD_IDLE) idle_reset_timers(mp, now_ms);
  }

  uint32_t u = now_ms - mp->mood_t0_ms;
  face_params_t target;
  switch (mp->playing) {
    case MOOD_DROWSY: target = eval_drowsy(now_ms, u); break;
    case MOOD_ASLEEP: target = eval_asleep(now_ms); break;
    case MOOD_HAPPY: target = eval_happy(u); break;
    case MOOD_SAD: target = eval_sad(u); break;
    default: target = eval_idle(mp, now_ms); break;
  }

  if (mp->blend_ms && u < mp->blend_ms) {
    target = face_params_lerp(mp->blend_from, target, anim_ease01((float)u / (float)mp->blend_ms));
  }
  mp->current = target;
  return target;
}
