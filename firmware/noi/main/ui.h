// Noi — everything on screen that isn't the eyes: the settings page and the
// brief volume readout. Call with the LVGL lock held.
#pragma once

#include <stdbool.h>
#include "lvgl.h"

void ui_create(lv_obj_t *screen);
void ui_settings_show(bool show, int brightness);
void ui_settings_set_brightness(int brightness);

// Turns a touch's x on the settings page into a brightness.
int ui_brightness_at(int x);

void ui_volume_show(int volume);
void ui_volume_hide(void);
