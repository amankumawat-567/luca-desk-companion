// Luca — draws one of the small things around the eyes into an A8 mask. No
// LVGL dependency.
#pragma once

#include "face/eye_params.h"
#include "face/mask.h"

// Room for the largest: a star in an eye, or a question mark.
#define PROP_W 56
#define PROP_H 56

// In the middle of the mask, which is cleared first.
void prop_draw(const mask_t *m, prop_kind_t kind, float k);
