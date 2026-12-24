// Luca — everything on screen that isn't the eyes: the settings pages and the
// brief volume readout. Call with
// the LVGL lock held.
#pragma once

#include <stdbool.h>
#include <time.h>
#include "time/clock.h"
#include "lvgl.h"
#include "app/settings.h"
#include "time/wifi_time.h"

typedef enum {
  SET_NONE = -1,
  SET_BRIGHTNESS = 0,
  SET_MOOD,
  SET_THEME,
  SET_TIME,
  SET_DATE,
  SET_WIFI,
  SET_VOICE,
  SET_COUNT,
} set_page_t;

void ui_create(lv_obj_t *screen);

// Shows one settings page, or none, filled in from the settings.
void ui_settings_show(set_page_t page, const settings_t *s, bool charging);

// Just the slider and its number, cheap enough for every frame of a drag.
void ui_brightness_set(int brightness);

// Fills in the time and date pages. Cheap to call every frame.
void ui_time_set(const struct tm *t);

// Fills in the Wi-Fi page. Cheap to call every frame.
void ui_wifi_set(const wifi_time_status_t *w);

// Fills in the voice page. Cheap to call every frame.
typedef enum { VOICE_UI_OFF, VOICE_UI_LISTENING, VOICE_UI_HEARD, VOICE_UI_PAUSED, VOICE_UI_FAILED } voice_ui_t;
void ui_voice_set(bool on, voice_ui_t state);

// Where touches land.
bool ui_on_slider(int y);
int ui_brightness_at(int x);
int ui_mood_at(int x, int y);  // a settings_t mood, or -1
clock_field_t ui_time_field_at(set_page_t page, int x);  // on the time and date pages

// The timer page's text and controls.
typedef enum { TIMER_UI_NONE, TIMER_UI_READY, TIMER_UI_RUNNING, TIMER_UI_PAUSED } timer_ui_t;
void ui_timer_show(timer_ui_t mode, bool is_break, int value);  // minutes when ready, else seconds left

void ui_clock_show(const struct tm *t, bool is_set);  // NULL hides it. Cheap to call every frame.

typedef enum { DICE_UI_NONE, DICE_UI_WAITING, DICE_UI_ROLLING, DICE_UI_LANDED } dice_ui_t;
void ui_dice_show(dice_ui_t mode, int total);  // Cheap to call every frame.

void ui_message_show(const char *msg);  // under the eyes; NULL hides it
void ui_face_bar(float left);           // time left as a thin bar, 0..1; negative hides it
void ui_set_theme(int theme);

void ui_volume_show(int volume);
void ui_volume_hide(void);
