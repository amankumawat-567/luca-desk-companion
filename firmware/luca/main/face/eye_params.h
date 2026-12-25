// Luca — everything that describes an eye at one moment. Every expression is
// the same rounded shape under different numbers; there are no pictures.
//
// Sizes are in "eye units": an eye at rest is 36 wide and 44 tall. On screen
// one unit is EYE_SCALE pixels below. No LVGL dependency.
#pragma once

#define EYE_SCALE 2.0f  // px per eye unit, at full size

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

// Small things around the eyes: notes, tears, stars. Places are eye units from
// the middle of the face.
typedef enum { PROP_NONE = 0, PROP_NOTE, PROP_HEART, PROP_DROP, PROP_STAR, PROP_QUESTION, PROP_BAR, PROP_BLUSH } prop_kind_t;
typedef enum { PROP_EYE = 0, PROP_WATER, PROP_BRIGHT, PROP_DARK, PROP_SOFT, PROP_GLINT } prop_color_t;

typedef struct {
  prop_kind_t kind;
  prop_color_t color;
  float x, y;
  float k;     // size, 1 as drawn
  float show;  // 0..1
} prop_t;

#define FACE_PROPS 2

// The two eyes are usually identical, but a glance grows the leading eye and
// shrinks the trailing one, so they're carried as a pair.
typedef struct {
  eye_params_t l, r;
  float zzz;  // 0..1, how visible the sleeping "Z"s are
  // The ears, when they are out.
  float perk;    // 0..1, sprung up
  float tilt;    // degrees, both leaning the same way
  float ear_gy;  // eye units they sit lower than the eyes take them
  prop_t prop[FACE_PROPS];
} face_params_t;

static inline eye_params_t eye_params_neutral(void) {
  eye_params_t p = {.gx = 0, .gy = 0, .w = 36, .h = 44, .lid = 0, .slant = 0, .cheek = 0, .n = 4, .spiral = 0, .spin = 0};
  return p;
}

static inline face_params_t face_params_neutral(void) {
  face_params_t f = {0};
  f.l = eye_params_neutral();
  f.r = f.l;
  return f;
}
