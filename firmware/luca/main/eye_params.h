// Luca — the eye's continuous parameter set, taken straight from the PRD's
// animation sheet: every one of the eight animations is the same pair of
// superellipse eyes with these knobs moved, nothing else. Keeping the
// sheet's own units (an eye is 36 x 44 there, centres 26 apart) means the
// numbers in mood_player.c can be read against the PRD line by line;
// eye_model.c scales to the device once, via EYE_SCALE.
//
// No LVGL/ESP-IDF dependency, so the animation math stays host-testable.
#pragma once

typedef struct {
  float gx, gy;  // eye-centre offset from its socket (+ = right / down, as viewed)
  float w, h;    // eye size
  float lid;     // 0 = open, 1 = upper lid fully closed (blink, drowsy, sad)
  float slant;   // upper-lid tilt; drops the OUTER corner of each eye (sad)
  float cheek;   // 0..1 lower lid rising in a curve (happy's arcs)
  float n;       // superellipse exponent: 4 = tall rounded rect, 2 = plain ellipse
  float spiral;  // 0 = eye, 1 = full spiral (dizzy); the eye shrinks away as it grows
  float spin;    // spiral rotation, radians
} eye_params_t;

// The two eyes are usually identical, but a glance grows the leading eye and
// shrinks the trailing one, so they're carried as a pair.
typedef struct {
  eye_params_t l, r;
  float zzz;  // 0..1, how visible the sleeping "Z"s are
} face_params_t;

static inline eye_params_t eye_params_neutral(void) {
  eye_params_t p = {.gx = 0, .gy = 0, .w = 36, .h = 44, .lid = 0, .slant = 0, .cheek = 0, .n = 4, .spiral = 0, .spin = 0};
  return p;
}

static inline face_params_t face_params_neutral(void) {
  face_params_t f;
  f.l = eye_params_neutral();
  f.r = f.l;
  f.zzz = 0;
  return f;
}
