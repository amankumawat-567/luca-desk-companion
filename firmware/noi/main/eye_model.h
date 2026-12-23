// Noi — one eye, drawn as the PRD animation sheet draws it: a superellipse
//
//     |x/a|^n + |y/b|^n <= 1
//
// clipped by an upper lid line (lid, slant) and a lower lid curve (cheek).
// All eight animations are this one shape with different parameters — no
// per-mood sprites, no separate pupil.
//
// Rendering: each eye owns an LVGL canvas holding an A8 alpha mask that we
// rasterise ourselves, recoloured to Noi's eye colour. LVGL blends an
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
#include "eye_params.h"
#include "lvgl.h"

// Noi's own eye colour — the PRD is explicit that Noi uses its own shape,
// colour and sounds rather than copying Deskimon's.
#define NOI_EYE_COLOR 0x4FE0C8

// Sheet units -> device pixels. 2.0 reproduces the sheet's composition
// almost exactly (the eye pair spans 176 of 296px = 59%, the sheet's 55%)
// while keeping every extreme — a glance's 14px dart with the leading eye
// grown — inside the 24px edge margin this LCD needs when rotated.
#define EYE_SCALE 2.0f

// Canvas big enough for any pose: half-width 45px plus a 28px glance
// across, half-height 58px plus a 16px sad/asleep droop.
#define EYE_CANVAS_W 144  // along LVGL x = horizontal, as viewed
#define EYE_CANVAS_H 120  // along LVGL y = vertical, as viewed

typedef struct {
  lv_obj_t *canvas;
  uint8_t *buf;
  int w, h, stride;
  int cx, cy;   // socket centre, LVGL screen coordinates
  float side;   // +1 left eye, -1 right eye — mirrors `slant` so sad drops both OUTER corners
  eye_params_t params;
  lv_area_t prev_dirty;  // last frame's drawn box, so it gets cleared
  bool has_prev;
} eye_t;

// `buf` must hold at least EYE_CANVAS_W * EYE_CANVAS_H bytes and be 4-byte aligned.
void eye_create(eye_t *eye, lv_obj_t *parent, int socket_cx, int socket_cy, float side, uint8_t *buf);

// Rasterises the new pose and invalidates just this eye's canvas.
void eye_set_params(eye_t *eye, const eye_params_t *p);

void eye_show(eye_t *eye, bool show);
