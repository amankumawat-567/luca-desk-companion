#include "app/app.h"

#include <stdlib.h>
#include "board/buttons.h"
#include "board/display.h"
#include "board/speaker.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_random.h"
#include "face/anim_timeline.h"
#include "face/dice.h"
#include "time/clock.h"
#include "time/wifi_time.h"
#include "voice/talk.h"
#include "voice/voice.h"

static const char *TAG = "luca";

#define VOLUME_SHOW_MS 1500

app_t app = {.page = PAGE_FACE, .set_page = SET_NONE};

static bool s_volume_shown;
static uint32_t s_volume_shown_ms;

void react_to_pat(uint32_t now_ms) {
  mood_t was = mood_player_pat(&app.mood, now_ms);
  if (was == MOOD_ASLEEP) {
    mood_player_show(&app.mood, MOOD_SURPRISED, now_ms);
    sound_play(&SND_WAKE);
  } else if (was == MOOD_SAD || was == MOOD_ANNOYED || was == MOOD_LOVE) sound_play(&SND_COMFORT);
  else sound_play_pat();
  ESP_LOGI(TAG, "pat");
}

// Without a sound: Luca never makes noise unless it is touched, shaken or
// talked to, its timer ends, or its battery does.
void react_to_name(uint32_t now_ms) {
  mood_player_name(&app.mood, now_ms);
  app.heard_ms = now_ms;
  app.settings_used_ms = now_ms;
  ESP_LOGI(TAG, "name");
}

// Setting up Wi-Fi needs the memory listening uses, so listening waits: on the
// Wi-Fi page already, so the memory is free before setup can start.
static void voice_tick(uint32_t now_ms) {
  const bool setup = app.set_page == SET_WIFI || wifi_time_status().state == WIFI_TIME_SETUP;
  voice_listen(app.settings.listen && !setup);
  if (!voice_take_heard() || !app.settings.listen) return;
  if (app.alert || alarm_is_ringing()) {
    talk_end();
  } else if (!talking()) {
    const bool was_asleep = app.mood.playing == MOOD_ASLEEP;
    react_to_name(now_ms);
    talking_name(was_asleep, now_ms);
  }
}

void react_to_shake(uint32_t now_ms) {
  mood_player_shake(&app.mood, now_ms);
  sound_play(&SND_DIZZY);
  ESP_LOGI(TAG, "shake");
}

void roll_dice(uint32_t now_ms) {
  for (int i = 0; i < 2; i++) app.dice[i] = 1 + (int)(esp_random() % 6);
  app.dice_t0_ms = now_ms;
  app.double_six = app.dice[0] == 6 && app.dice[1] == 6;
  mood_player_stay_awake(&app.mood, now_ms);
  sound_play(&SND_DICE);
  ESP_LOGI(TAG, "dice %d %d", app.dice[0], app.dice[1]);
}

void flip_coin(uint32_t now_ms) {
  app.coin_side = esp_random() % 2 ? COIN_HEADS : COIN_TAILS;
  app.coin_t0_ms = now_ms;
  mood_player_stay_awake(&app.mood, now_ms);
  sound_play(&SND_DICE);
  ESP_LOGI(TAG, "coin %s", app.coin_side == COIN_HEADS ? "heads" : "tails");
}

// Two sixes: once they have been seen, they turn into a cool look for a while.
static void double_six_tick(uint32_t now_ms) {
  if (!app.double_six || now_ms - app.dice_t0_ms < DICE_ROLL_MS + 700) return;
  app.double_six = false;
  if (view_current() == VIEW_DICE && !app.coin) mood_player_show(&app.mood, MOOD_COOL, now_ms);
}

static void dice_gesture(gesture_type_t g, bool shaken, uint32_t now_ms) {
  if (g == GESTURE_TAP && ui_on_dice_corner(app.gesture.press_x, app.gesture.press_y)) {
    app.coin = !app.coin;
    sound_play(&SND_TAP);
    view_show(now_ms);
  } else if (app.coin && (shaken || g == GESTURE_TAP)) {
    flip_coin(now_ms);
  } else if (shaken) {
    roll_dice(now_ms);
  }
}

void volume_show(uint32_t now_ms) {
  s_volume_shown = true;
  s_volume_shown_ms = now_ms;
  if (lvgl_port_lock(0)) {
    ui_volume_show(app.settings.volume);
    lvgl_port_unlock();
  }
}

void change_volume(int step, uint32_t now_ms) {
  int v = app.settings.volume + step;
  if (v >= 0 && v <= VOLUME_MAX) app.settings.volume = (uint8_t)v;
  mood_player_stay_awake(&app.mood, now_ms);
  app.settings_used_ms = now_ms;
  volume_show(now_ms);
  speaker_set_volume(app.settings.volume);
  sound_play(&SND_TAP);
  ESP_LOGI(TAG, "volume %d", app.settings.volume);
}

// Once Luca has fallen asleep from being left alone, the light fades over 3s;
// anything that wakes it brings the light straight back.
static void night_tick(uint32_t now_ms) {
  static uint32_t t0;
  static float was;
  const bool night =
      view_current() == VIEW_FACE && app.mood.playing == MOOD_ASLEEP && mood_player_left_alone(&app.mood, now_ms);
  if (night != app.night) {
    app.night = night;
    t0 = now_ms;
    ESP_LOGI(TAG, "night %d", night);
  }
  const float dim = night ? anim_go((float)(now_ms - t0), 0, 3000) : 0.0f;
  if (dim != was) backlight_set(app.settings.brightness, dim);
  was = dim;
}

static void power_pressed(uint32_t now_ms) {
  const bool was_night = app.night;
  mood_player_stay_awake(&app.mood, now_ms);
  if (alarm_is_ringing()) alarm_answer(false, now_ms);
  else if (talking()) talking_stop("button", now_ms);
  else if (was_night) react_to_pat(now_ms);          // just wakes it
  else if (app.alert) alert_end(PAGE_FACE, now_ms);  // enough: no break, no fuss
  else settings_open(settings_are_open() ? SET_NONE : SET_BRIGHTNESS, now_ms);
}

void app_init(uint32_t now_ms) {
  srand(esp_random());  // a different sequence of moods every boot
  app.settings = settings_load();
  alarms_load();
  talking_init();
  speaker_set_volume(app.settings.volume);
  speaker_set_quiet(app.settings.quiet);
  if (lvgl_port_lock(0)) {
    view_create();
    view_apply_theme();
    mood_player_init(&app.mood, now_ms);
    settings_apply_mood(now_ms);
    mood_player_tick(&app.mood, now_ms);
    view_draw(now_ms);
    lvgl_port_unlock();
  }
}

void app_frame(bool touched, int x, int y, bool shaken, uint32_t now_ms) {
  const button_events_t buttons = buttons_poll(touched, now_ms);
  if (buttons.power) power_pressed(now_ms);
  if (buttons.volume && !alarm_is_ringing()) change_volume(buttons.volume, now_ms);

  if (touched) mood_player_stay_awake(&app.mood, now_ms);
  alarm_tick(now_ms);
  timer_tick(now_ms);
  voice_tick(now_ms);
  talking_tick(now_ms);
  playing_tick(now_ms);
  double_six_tick(now_ms);
  battery_tick(now_ms);

  const view_t view = view_current();
  app.gesture.holds = view == VIEW_RINGING || view == VIEW_STOPWATCH;
  gesture_type_t g = gesture_poll(&app.gesture, touched, x, y, now_ms);
  if (view == VIEW_RINGING) {
    if (g == GESTURE_TAP || g == GESTURE_HOLD) alarm_answer(g == GESTURE_HOLD, now_ms);
  } else if (view == VIEW_ALERT) {
    if (g == GESTURE_TAP || g >= GESTURE_SWIPE_UP || shaken) alert_answer(now_ms);
  } else if (talking() && talking_touch(g, now_ms)) {
    // Enough of that, or an answer.
  } else if (view == VIEW_BATTERY) {
    if (g == GESTURE_TAP || g >= GESTURE_SWIPE_UP) battery_seen(now_ms);
  } else if (view == VIEW_SORRY) {
    if (g == GESTURE_TAP || g >= GESTURE_SWIPE_UP) talking_sorry_seen(now_ms);
  } else if (settings_are_open()) {
    settings_touch(touched, x, g, now_ms);
  } else if (app.alarm_page != ALARM_PAGE_NONE) {
    alarms_touch(touched, g, now_ms);
  } else if (g == GESTURE_SWIPE_LEFT || g == GESTURE_SWIPE_RIGHT) {
    talking_stop("swipe", now_ms);
    const int step = g == GESTURE_SWIPE_LEFT ? 1 : -1;
    int page = (int)app.page + step;
    if (page == PAGE_MUSIC && playing() == PLAYING_NONE) page += step;
    if (page >= 0 && page < PAGE_COUNT) view_go_to((page_t)page, now_ms);
  } else if (view == VIEW_TIMER) {
    timer_gesture(g, now_ms);
  } else if (view == VIEW_DICE) {
    dice_gesture(g, shaken, now_ms);
  } else if (view == VIEW_STOPWATCH) {
    stopwatch_gesture(g);
  } else if (view == VIEW_MUSIC) {
    if (g == GESTURE_TAP) playing_tap(now_ms);
    if (shaken) react_to_shake(now_ms);
  } else if (view == VIEW_CLOCK && g == GESTURE_SWIPE_UP) {
    app.alarm_top = 0;
    alarms_open(ALARM_PAGE_LIST, now_ms);
  } else if (view == VIEW_CLOCK && !clock_is_set() && g == GESTURE_TAP) {
    settings_open(SET_TIME, now_ms);
  } else {
    if (g == GESTURE_PRESS) mood_player_press(&app.mood, now_ms);
    if (g == GESTURE_PRESS_CANCEL) mood_player_press_cancel(&app.mood);
    if (g == GESTURE_TAP) {
      app.alarm.missed = false;  // seen
      if (view == VIEW_FACE && playing() == PLAYING_ON) playing_pause(now_ms);
      react_to_pat(now_ms);
    }
    if (shaken) react_to_shake(now_ms);
  }
  // Left alone long enough to fall asleep: do it on the face.
  if (app.page != PAGE_FACE && mood_player_left_alone(&app.mood, now_ms)) view_go_to(PAGE_FACE, now_ms);

  if (s_volume_shown && now_ms - s_volume_shown_ms >= VOLUME_SHOW_MS && lvgl_port_lock(0)) {
    ui_volume_hide();
    s_volume_shown = false;
    lvgl_port_unlock();
  }
  if (clock_is_set()) {
    static uint32_t looked_ms;
    if (now_ms - looked_ms >= 1000) {
      looked_ms = now_ms;
      const int hour = clock_now().tm_hour;
      mood_player_late(&app.mood, hour >= 22 || hour < 6);
    }
  }
#if LUCA_SELFTEST < 10
  settings_tick(&app.settings, now_ms);
#endif
  night_tick(now_ms);
#ifdef LUCA_SELFTEST
  selftest_tick(now_ms);
#endif

  mood_player_tick(&app.mood, now_ms);
  if (lvgl_port_lock(0)) {
    view_draw(now_ms);
    lvgl_port_unlock();
  }
}
