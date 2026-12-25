#include "face/anim_timeline.h"

#include <math.h>
#include <stdbool.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

float anim_ease01(float x) {
  if (x <= 0.0f) return 0.0f;
  if (x >= 1.0f) return 1.0f;
  return x * x * (3.0f - 2.0f * x);
}

float anim_go(float u, float a, float b) {
  if (b <= a) return u >= b ? 1.0f : 0.0f;
  return anim_ease01((u - a) / (b - a));
}

float anim_hold(float u, float a, float b, float c, float d) {
  return anim_go(u, a, b) - anim_go(u, c, d);
}

float anim_wave(float u, float period_ms) {
  return sinf(u / period_ms * 2.0f * (float)M_PI);
}

float anim_blink(float u, float at) {
  return anim_hold(u, at, at + 90.0f, at + 130.0f, at + 280.0f);
}

static float lerpf(float a, float b, float t) { return a + (b - a) * t; }

static eye_params_t eye_lerp(eye_params_t a, eye_params_t b, float t) {
  eye_params_t o;
  o.gx = lerpf(a.gx, b.gx, t);
  o.gy = lerpf(a.gy, b.gy, t);
  o.w = lerpf(a.w, b.w, t);
  o.h = lerpf(a.h, b.h, t);
  o.lid = lerpf(a.lid, b.lid, t);
  o.slant = lerpf(a.slant, b.slant, t);
  o.cheek = lerpf(a.cheek, b.cheek, t);
  o.n = lerpf(a.n, b.n, t);
  o.spiral = lerpf(a.spiral, b.spiral, t);
  // Rotation isn't blended: a spiral keeps the angle of whichever pose has one.
  o.spin = b.spiral > 0.0f ? b.spin : a.spin;
  return o;
}

face_params_t face_params_lerp(face_params_t a, face_params_t b, float t) {
  face_params_t o;
  o.l = eye_lerp(a.l, b.l, t);
  o.r = eye_lerp(a.r, b.r, t);
  o.zzz = lerpf(a.zzz, b.zzz, t);
  o.perk = lerpf(a.perk, b.perk, t);
  o.tilt = lerpf(a.tilt, b.tilt, t);
  o.ear_gy = lerpf(a.ear_gy, b.ear_gy, t);
  // What is around the eyes goes first, and then comes what is new.
  const bool leaving = t < 0.5f && (a.prop[0].kind || a.prop[1].kind);
  for (int i = 0; i < FACE_PROPS; i++) {
    o.prop[i] = leaving ? a.prop[i] : b.prop[i];
    o.prop[i].show *= leaving ? 1.0f - 2.0f * t : t;
  }
  return o;
}
