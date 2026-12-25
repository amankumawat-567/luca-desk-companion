// Luca — everything on screen that isn't the eyes: the settings pages and the
// brief volume readout. Call with
// the LVGL lock held.
#pragma once

#include <stdbool.h>
#include <time.h>
#include "time/alarm.h"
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
  SET_QUIET,
  SET_COUNT,
} set_page_t;

void ui_create(lv_obj_t *screen);

// Shows one settings page, or none, filled in from the settings.
void ui_settings_show(set_page_t page, const settings_t *s, bool plugged_in);

// Just the slider and its number, cheap enough for every frame of a drag.
void ui_brightness_set(int brightness);

// Fills in the time and date pages. Cheap to call every frame.
void ui_time_set(const struct tm *t);

// Fills in the Wi-Fi page. Cheap to call every frame.
void ui_wifi_set(const wifi_time_status_t *w);

// Fills in the voice page. Cheap to call every frame.
typedef enum {
  VOICE_UI_OFF,
  VOICE_UI_NAME,
  VOICE_UI_TALK,
  VOICE_UI_NO_HELPER,
  VOICE_UI_WRONG_TOKEN,
  VOICE_UI_STARTING,
  VOICE_UI_HEARD,
  VOICE_UI_FAILED,
} voice_ui_t;
void ui_voice_set(int listen, voice_ui_t state);  // listen: a listen_t
void ui_quiet_set(bool on);  // the same for the quiet mode page

// Where touches land.
bool ui_on_slider(int y);
int ui_brightness_at(int x);
int ui_voice_at(int x, int y);  // a listen_t, or -1
int ui_mood_at(int x, int y);  // a settings_t mood, or -1
clock_field_t ui_time_field_at(set_page_t page, int x);  // on the time and date pages

// The timer page's text and controls.
typedef enum { TIMER_UI_NONE, TIMER_UI_READY, TIMER_UI_RUNNING, TIMER_UI_PAUSED } timer_ui_t;
void ui_timer_show(timer_ui_t mode, bool is_break, int value);  // minutes when ready, else seconds left

// NULL hides it. `alarms`: some are on, and can't ring until the time is set.
void ui_clock_show(const struct tm *t, bool is_set, bool alarms);  // Cheap to call every frame.

// ui_time.c: alarms and the stopwatch. All cheap to call every frame.
#define UI_ALARM_ROWS 3
void ui_time_create(lv_obj_t *screen);
void ui_alarm_list(const alarm_list_t *list, int top, uint32_t color);  // NULL hides it
int ui_alarm_row_at(int y);                                            // or -1
bool ui_alarm_on_switch(int x);

typedef enum {
  ALARM_PART_HOUR_UP,
  ALARM_PART_HOUR_DOWN,
  ALARM_PART_MINUTE_UP,
  ALARM_PART_MINUTE_DOWN,
  ALARM_PART_LABEL,
  ALARM_PART_DELETE,
  ALARM_PART_DAY,  // Sunday, and the six after it
  ALARM_PART_NONE = ALARM_PART_DAY + 7,
} alarm_part_t;
void ui_alarm_edit(const alarm_t *a, uint32_t color);  // NULL hides it
alarm_part_t ui_alarm_part_at(int x, int y);

typedef enum { ALARM_NOTE_NONE, ALARM_NOTE_RINGING, ALARM_NOTE_MISSED } alarm_note_t;
void ui_alarm_note(alarm_note_t note, const alarm_t *a);  // under the eyes
void ui_stopwatch(int64_t ms, bool running);              // below 0 hides it

// ui_talk.c: a question that needs your yes, and why Luca can't talk.
void ui_talk_create(lv_obj_t *screen);
void ui_question_set(const char *text);
void ui_question_show(bool on, uint32_t color);
bool ui_question_is_long(void);      // so long that the eyes have to make room
int ui_question_at(int x, int y);  // 1 yes, 0 no, -1 neither
void ui_steps(int of, int done, uint32_t color);  // a dot for each step of a job; 0 hides them. Cheap, too.
void ui_sorry(const char *text, const char *hint);  // under the eyes, the hint only if there is room; NULL hides it. Cheap to call every frame.

// ui_music.c: under the eyes; NULL hides it. Cheap to call every frame.
void ui_music_create(lv_obj_t *screen);
void ui_music(const char *title, const char *hint);  // the hint must stay where it is

typedef enum { DICE_UI_NONE, DICE_UI_WAITING, DICE_UI_ROLLING, DICE_UI_LANDED } dice_ui_t;
void ui_dice_show(dice_ui_t mode, int total);  // Cheap to call every frame.
void ui_coin_show(dice_ui_t mode, bool heads);
void ui_dice_corner(int shows);  // 0 nothing, 1 a coin to tap, 2 a die to go back
bool ui_on_dice_corner(int x, int y);

void ui_message_show(const char *msg);  // under the eyes; NULL hides it
void ui_face_bar(float left);           // time left as a thin bar, 0..1; negative hides it
void ui_set_theme(int theme);

void ui_volume_show(int volume);
void ui_volume_hide(void);
