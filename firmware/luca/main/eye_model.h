// Luca — one eye, drawn as the PRD animation sheet draws it: a superellipse
//
//     |x/a|^n + |y/b|^n <= 1
//
// clipped by an upper lid line (lid, slant) and a lower lid curve (cheek).
// All eight animations are this one shape with different parameters — no
// per-mood sprites, no separate pupil.
//
// Rendering: each eye owns an LVGL canvas holding an A8 alpha mask that we
// rasterise ourselves, recoloured to Luca's eye colour. LVGL blends an
// untransformed A8 image as a plain mask fill (its fastest path), and
// invalidating only the canvas keeps the redraw to the eye's own box rather
// than the whole screen — the PRD's 28ms-per-full-frame speed limit (M11).
//
// Screen mapping: the device is viewed in landscape, so LVGL's rotated
// 296x240 canvas is exactly what the viewer sees — x is horizontal, y is
// vertical. The eyes sit side by side along x.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "dice.h"
#include "eye_params.h"
#include "lvgl.h"

// Sheet units -> device pixels. 2.0 reproduces the sheet's composition
// almost exactly (the eye pair spans 176 of 296px = 59%, the sheet's 55%)
// while keeping every extreme — a glance's 14px dart with the leading eye
// grown — inside the 24px edge margin this LCD needs when rotated.
#define EYE_SCALE 2.0f

// Canvas big enough for any theme's pose: the widest is Cream mid-glance, the
// tallest Sky when sad.
#define EYE_CANVAS_W 160
#define EYE_CANVAS_H 136

typedef struct {
  lv_obj_t *canvas;
  uint8_t *buf;
  int w, h, stride;
  int cx, cy;   // socket centre, LVGL screen coordinates
  float scale;  // px per sheet unit
  float side;   // +1 left eye, -1 right eye — mirrors `slant` so sad drops both OUTER corners
  eye_params_t params;
  lv_area_t prev_dirty;  // last frame's drawn box, so it gets cleared
  bool has_prev;
  bool is_die;  // showing `die`, not `params`
  die_t die;
} eye_t;

// The canvas is w x h px (EYE_CANVAS_W/H to hold any pose); `buf` must hold
// that many bytes and be 4-byte aligned.
void eye_create(eye_t *eye, lv_obj_t *parent, int socket_cx, int socket_cy, float side, uint8_t *buf, int w, int h);

// Rasterises the new pose and invalidates just this eye's canvas.
void eye_set_params(eye_t *eye, const eye_params_t *p);

// Draws a die there instead of an eye.
void eye_set_die(eye_t *eye, const die_t *d);

void eye_show(eye_t *eye, bool show);
void eye_set_color(eye_t *eye, uint32_t rgb);

// Moves the eye, and resizes it (EYE_SCALE is full size).
void eye_place(eye_t *eye, int socket_cx, int socket_cy, float scale);
