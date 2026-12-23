// Luca — colours, and the three themes from the PRD (S6). A theme is an eye
// colour and shape; everything else on screen is shared.
#pragma once

#include <stdint.h>

#define COLOR_BG 0x100B08
#define COLOR_TEXT 0xFFF1E4
#define COLOR_TRACK 0x36261B       // slider and progress tracks, tiles
#define COLOR_DOT 0x8A6D59         // page dots that aren't current
#define COLOR_TEXT_QUIET 0xB89C88

typedef struct {
  const char *name;
  uint32_t eye;
  float w, h, n;  // eye shape at rest, in eye_params.h's units
} theme_t;

#define THEME_COUNT 3

static const theme_t THEMES[THEME_COUNT] = {
    {"Lucky", 0xFF9B49, 36, 44, 4.0f},  // matches the Lucky Orange shell
    {"Cream", 0xFFE8D1, 42, 42, 2.2f},
    {"Sky", 0x6FC6FF, 28, 50, 3.0f},
};
