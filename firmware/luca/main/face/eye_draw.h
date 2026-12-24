// Luca — draws one eye pose into an A8 mask. No LVGL dependency.
#pragma once

#include "face/eye_params.h"
#include "face/mask.h"

// Half the width and height of what eye_draw() will draw, in px.
typedef struct {
  float w, h;
} eye_extent_t;
eye_extent_t eye_extent(const eye_params_t *p, float scale);

// Adds the eye to the mask with its socket centred at (cx, cy); the pose's
// own offset is applied on top. side is +1 for the left eye, -1 for the right.
void eye_draw(const mask_t *m, const eye_params_t *p, float side, float cx, float cy, float scale);
