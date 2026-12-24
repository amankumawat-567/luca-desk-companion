// Luca — what's going on right now, and the parts that act on it. Shared by
// the files in this folder only; everything below them knows nothing of it.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "app/settings.h"
#include "face/mood_player.h"
#include "input/gesture.h"
#include "time/focus_timer.h"
#include "ui/ui.h"

typedef enum { PAGE_DICE = 0, PAGE_FACE, PAGE_CLOCK, PAGE_TIMER, PAGE_COUNT } page_t;  // left to right

typedef struct {
  settings_t settings;
  mood_player_t mood;
  gesture_t gesture;

  page_t page;
  set_page_t set_page;        // SET_NONE: settings are closed
  uint32_t settings_used_ms;  // last touch or button while open

  focus_timer_t timer;
  bool edit_break;      // the ready page is setting the break's length
  timer_phase_t alert;  // which phase ended; TIMER_READY: no alert
  uint32_t alert_t0_ms;

  int dice[2];          // what they landed on; 0: not rolled yet
  uint32_t dice_t0_ms;  // when they were last rolled

  uint32_t heard_ms;  // when it last heard its name; 0: not yet

  bool night;  // asleep from being left alone, and dimmed
} app_t;

extern app_t app;

// app.c: start up, then once a frame.
void app_init(uint32_t now_ms);
void app_frame(bool touched, int x, int y, bool shaken, uint32_t now_ms);
void react_to_pat(uint32_t now_ms);
void react_to_name(uint32_t now_ms);
void react_to_shake(uint32_t now_ms);
void roll_dice(uint32_t now_ms);
void change_volume(int step, uint32_t now_ms);

// view.c: what's on screen. The alert covers settings, which cover the page.
typedef enum { VIEW_DICE, VIEW_FACE, VIEW_CLOCK, VIEW_TIMER, VIEW_SETTINGS, VIEW_THEME, VIEW_ALERT } view_t;

view_t view_current(void);
void view_create(void);                // LVGL lock held
void view_apply_theme(void);           // LVGL lock held
void view_draw(uint32_t now_ms);       // one frame; LVGL lock held
void view_show(uint32_t now_ms);       // rearranges the screen after a change
void view_go_to(page_t page, uint32_t now_ms);

// settings_pages.c
static inline bool settings_are_open(void) { return app.set_page != SET_NONE; }
void settings_open(set_page_t page, uint32_t now_ms);  // SET_NONE closes them
void settings_touch(bool touched, int x, gesture_type_t g, uint32_t now_ms);
void settings_apply_mood(uint32_t now_ms);
void set_brightness(int brightness, uint32_t now_ms);

// timer_page.c: the focus timer and its alert.
void timer_start(timer_phase_t phase, uint32_t now_ms);
void timer_gesture(gesture_type_t g, uint32_t now_ms);
void timer_tick(uint32_t now_ms);
void alert_answer(uint32_t now_ms);
void alert_end(page_t page, uint32_t now_ms);

// selftest.c: runs a script instead of waiting for touches. Only built with
// idf.py -DLUCA_SELFTEST=1.
void selftest_tick(uint32_t now_ms);
