// Luca — puts ears_draw.h's ears on screen. Call with the LVGL lock held.
#pragma once

#include <stddef.h>
#include "face/ears_draw.h"
#include "lvgl.h"

// Each buffer has to hold the biggest ear, EAR_BYTES; the tiny pair brings its
// own. They're only written while the pair on the face shows, so they can be
// shared with something that never shows at the same time.
#define EAR_BYTES (72 * 72 * 2)

void ears_create(lv_obj_t *screen, void *buf_l, void *buf_r);
void ears_set_theme(ear_shape_t shape, uint32_t back, uint32_t outer, uint32_t inner);

void ears_show(const ears_pose_t *pose, bool tiny);  // NULL hides them
