// Luca — puts a face's notes, tears and stars on screen. Call with the LVGL
// lock held.
#pragma once

#include <stdint.h>
#include "face/eye_params.h"
#include "lvgl.h"

void props_create(lv_obj_t *screen);

// `eye` and `soft` are the theme's; `dark` is the ground.
void props_set_theme(uint32_t eye, uint32_t soft, uint32_t dark);

// Around the face's middle at (cx, cy). NULL takes them off the screen.
void props_update(const face_params_t *f, int cx, int cy);
