// Luca — puts zzz_draw.h's "Z"s on screen. Call with the LVGL lock held.
#pragma once

#include <stdint.h>
#include "lvgl.h"

void zzz_create(lv_obj_t *screen, int face_cx, int face_cy);

// Draws them at time t_ms; amount 0 takes them off the screen.
void zzz_update(uint32_t t_ms, float amount);

void zzz_set_color(uint32_t rgb);
