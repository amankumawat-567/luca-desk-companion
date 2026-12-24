// The JD9853 screen and its backlight, with LVGL running on top.
#pragma once

#include <stdint.h>

// As viewed: x runs left to right, y top to bottom.
#define SCREEN_W 296
#define SCREEN_H 240

#define BRIGHTNESS_MAX 100

// Leaves the backlight off, so the first frame can be drawn first.
void display_init(void);

// `dim` (0..1) is how far night has fallen.
void backlight_set(int brightness, float dim);

// How many frames LVGL has drawn, as opposed to how often it was asked to.
uint32_t display_frames_drawn(void);
