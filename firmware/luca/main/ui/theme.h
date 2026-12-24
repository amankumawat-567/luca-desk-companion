// Luca — colours, and the three themes. A theme is the colour
// and shape of the eyes and ears; everything else on screen is shared.
#pragma once

#include <stdint.h>
#include "face/ears_draw.h"

#define COLOR_BG 0x100B08
#define COLOR_TEXT 0xFFF1E4
#define COLOR_TRACK 0x36261B       // slider and progress tracks, tiles
#define COLOR_DOT 0x8A6D59         // page dots that aren't current
#define COLOR_TEXT_QUIET 0xB89C88

typedef struct {
  const char *name;
  uint32_t eye;
  float w, h, n;  // eye shape at rest, in eye_params.h's units
  ear_shape_t ears;
  uint32_t ear_inside;
  int ear_room;  // px the eyes sit lower while the ears are out
} theme_t;

#define THEME_COUNT 3

static const theme_t THEMES[THEME_COUNT] = {
    {"Lucky", 0xFF9B49, 36, 44, 4.0f, EAR_CAT, 0xA8541C, 15},  // matches the Lucky Orange shell
    {"Cream", 0xFFE8D1, 42, 42, 2.2f, EAR_BEAR, 0xD99F7C, 15},
    {"Sky", 0x6FC6FF, 28, 50, 3.0f, EAR_BUNNY, 0x2C73A3, 28},
};
