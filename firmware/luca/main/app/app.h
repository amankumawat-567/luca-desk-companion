// Luca — what's going on right now, and the parts that act on it. Shared by
// the files in this folder only; everything below them knows nothing of it.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "app/settings.h"
#include "cJSON.h"
#include "face/mood_player.h"
#include "input/gesture.h"
#include "time/alarm.h"
#include "time/focus_timer.h"
#include "time/stopwatch.h"
#include "ui/ui.h"

typedef enum { PAGE_DICE = 0, PAGE_FACE, PAGE_MUSIC, PAGE_CLOCK, PAGE_TIMER, PAGE_STOPWATCH, PAGE_COUNT } page_t;  // left to right; music only while there is some

typedef enum { ALARM_PAGE_NONE = 0, ALARM_PAGE_LIST, ALARM_PAGE_EDIT } alarm_page_t;  // over the clock

#define TIMER_LABEL 25

typedef struct {
  settings_t settings;
  mood_player_t mood;
  gesture_t gesture;

  page_t page;
  set_page_t set_page;        // SET_NONE: settings are closed
  uint32_t settings_used_ms;  // last touch or button while open

  focus_timer_t timer;
  char timer_label[TIMER_LABEL];  // only set by voice
  bool edit_break;      // the ready page is setting the break's length
  timer_phase_t alert;  // which phase ended; TIMER_READY: no alert
  uint32_t alert_t0_ms;

  alarm_list_t alarms;
  alarm_state_t alarm;
  alarm_page_t alarm_page;
  int alarm_top, alarm_edit;  // first one in view; the one being changed

  stopwatch_t stopwatch;

  int dice[2];          // what they landed on; 0: not rolled yet
  uint32_t dice_t0_ms;  // when they were last rolled
  bool double_six;  // not shown off yet
  bool coin;            // the page shows a coin instead
  int coin_side;        // COIN_HEADS, COIN_TAILS, or 0: not flipped yet
  uint32_t coin_t0_ms;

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
void flip_coin(uint32_t now_ms);
void volume_show(uint32_t now_ms);  // the level, for a moment
void change_volume(int step, uint32_t now_ms);

// view.c: what's on screen. A ringing alarm covers the timer's alert, which
// covers settings, which cover a question that needs your yes, then a low
// battery, the alarm pages and the page.
typedef enum { VIEW_DICE, VIEW_FACE, VIEW_CLOCK, VIEW_TIMER, VIEW_SETTINGS, VIEW_THEME, VIEW_ALERT,
               VIEW_STOPWATCH, VIEW_ALARMS, VIEW_ALARM_EDIT, VIEW_RINGING, VIEW_QUESTION, VIEW_SORRY, VIEW_MUSIC, VIEW_BATTERY } view_t;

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
void timer_start_plain(int32_t ms, uint32_t now_ms);  // up to TIMER_MAX_MS; replaces what was running
void timer_gesture(gesture_type_t g, uint32_t now_ms);
void timer_tick(uint32_t now_ms);
void alert_answer(uint32_t now_ms);
void alert_end(page_t page, uint32_t now_ms);

// alarm_pages.c: the alarms, and the stopwatch.
void alarms_load(void);  // NVS must be initialised
void alarms_save(void);
void alarms_open(alarm_page_t page, uint32_t now_ms);
void alarms_touch(bool touched, gesture_type_t g, uint32_t now_ms);
void alarm_tick(uint32_t now_ms);
bool alarm_is_ringing(void);
void alarm_answer(bool stop, uint32_t now_ms);  // or snooze
int64_t app_stopwatch_ms(void);
void stopwatch_gesture(gesture_type_t g);

// talking.c: a conversation with the helper.
void talking_init(void);
void talking_tick(uint32_t now_ms);
bool talking(void);
bool talking_name(bool was_asleep, uint32_t now_ms);  // it heard its name: true if that starts one
void talking_stop(const char *reason, uint32_t now_ms);
bool talking_touch(gesture_type_t g, uint32_t now_ms);
bool talking_is_asking(void);
const char *talking_sorry(void);  // why it can't talk, for the screen; or NULL
int talking_job_steps(void);  // of the job at work, while you talk; 0: none
int talking_job_done(void);
void talking_sorry_seen(uint32_t now_ms);
void talking_tell(cJSON *message);  // to the helper, and frees it

// playing.c: music, picked by the helper.
typedef enum { PLAYING_NONE, PLAYING_OPENING, PLAYING_ON, PLAYING_PAUSED, PLAYING_LOST } playing_t;
playing_t playing(void);
const char *playing_title(void);
bool playing_needs_wifi(void);
bool playing_is_song(void);  // it has a beginning and an end, unlike a station
bool playing_start(const char *id, const char *title, const char *url, const char *style, bool is_song, uint32_t now_ms);
bool playing_pause(uint32_t now_ms);  // false if there is no music
bool playing_resume(uint32_t now_ms);
bool playing_stop(uint32_t now_ms);
void playing_tap(uint32_t now_ms);
void playing_tick(uint32_t now_ms);

// battery_page.c: asks for the cable, a few minutes before the battery gives out.
void battery_tick(uint32_t now_ms);
bool battery_is_asking(void);
void battery_seen(uint32_t now_ms);

// voice_tools.c: what the helper can ask of Luca. Writes the answer into text.
bool voice_tool(const char *name, const cJSON *args, char *text, size_t size, uint32_t now_ms);
void voice_tools_forget(void);

// selftest.c: runs a script instead of waiting for touches. Only built with
// idf.py -DLUCA_SELFTEST=1.
void selftest_tick(uint32_t now_ms);
