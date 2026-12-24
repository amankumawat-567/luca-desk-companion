// Luca — the shape of its ears, and how they move. Ears mean it is listening
// for its name. No LVGL dependency.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "face/eye_params.h"

typedef enum { EAR_CAT, EAR_BEAR, EAR_BUNNY } ear_shape_t;

// Where one ear is and how it's bent. x and y are the middle of its base.
typedef struct {
  float x, y;
  float side;    // -1 left ear, +1 right ear
  float rot;     // degrees it tips outwards
  float sx, sy;  // scale
} ear_pose_t;

typedef struct {
  ear_pose_t l, r;
} ears_pose_t;

// The pair on the face. `cx`, `cy` is the middle of the eyes at rest, `gap`
// each eye's distance from it and `eye_h` the height of a resting eye, in px.
// `out` is 0 tucked away to 1 out; `heard_ms` is how long ago Luca heard its
// name, or negative.
ears_pose_t ears_on_face(ear_shape_t shape, float cx, float cy, float gap, float eye_h, const face_params_t *f,
                         float out, int32_t heard_ms, uint32_t now_ms);

// A tiny pair for the corner of the other pages.
ears_pose_t ears_in_corner(ear_shape_t shape, float cx, float cy, float out, int32_t heard_ms, uint32_t now_ms);

// The box an ear needs, in screen px, and its picture: w * h RGB565 pixels
// over a plain background. ear_draw() takes the box from ear_box().
typedef struct {
  int x, y, w, h;
} ear_box_t;
ear_box_t ear_box(ear_shape_t shape, const ear_pose_t *p);
void ear_draw(uint16_t *px, ear_shape_t shape, const ear_pose_t *p, const ear_box_t *b, uint32_t back, uint32_t outer,
              uint32_t inner);
