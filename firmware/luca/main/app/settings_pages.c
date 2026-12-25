#include "app/app.h"

#include "board/buttons.h"
#include "board/display.h"
#include "board/speaker.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "time/clock.h"
#include "time/wifi_time.h"
#include "ui/theme.h"

static const char *TAG = "luca-settings";

#define SETTINGS_IDLE_MS 15000

void settings_open(set_page_t page, uint32_t now_ms) {
  if (app.set_page == SET_WIFI && page != SET_WIFI) wifi_time_stop_setup();
  app.set_page = page;
  app.settings_used_ms = now_ms;
  ESP_LOGI(TAG, "settings page %d", page);
  view_show(now_ms);
}

static void settings_refresh(void) {
  if (lvgl_port_lock(0)) {
    view_apply_theme();
    ui_settings_show(app.set_page, &app.settings, board_on_computer());
    lvgl_port_unlock();
  }
}

void settings_apply_mood(uint32_t now_ms) {
  if (app.settings.mood == 0) mood_player_auto(&app.mood, now_ms);
  else mood_player_choose(&app.mood, (mood_t)(app.settings.mood - 1), now_ms);
}

void set_brightness(int brightness, uint32_t now_ms) {
  app.settings_used_ms = now_ms;
  if (brightness == app.settings.brightness) return;
  app.settings.brightness = (uint8_t)brightness;
  backlight_set(brightness, 0);
  if (lvgl_port_lock(0)) {
    ui_brightness_set(brightness);
    lvgl_port_unlock();
  }
}

#define REPEAT_AFTER_MS 450  // of holding an arrow
#define REPEAT_EVERY_MS 120

// One frame of an open settings page.
void settings_touch(bool touched, int x, gesture_type_t g, uint32_t now_ms) {
  static uint32_t repeat_ms;  // when a held arrow steps again; 0 if none is held
  static bool dragging, was_plugged;
  if (touched) app.settings_used_ms = now_ms;

  // Only a touch that lands on the slider moves it, so swipes still work.
  if (app.set_page == SET_BRIGHTNESS && touched && app.gesture.press_ms == now_ms && ui_on_slider(app.gesture.press_y)) {
    dragging = true;
    gesture_consume(&app.gesture);
    g = GESTURE_NONE;
  }
  if (dragging && touched && app.set_page == SET_BRIGHTNESS) {
    set_brightness(ui_brightness_at(x), now_ms);
  } else if (dragging) {
    dragging = false;
    sound_play(&SND_TAP);
  }

  if (g == GESTURE_SWIPE_UP && app.set_page < SET_COUNT - 1) {
    settings_open(app.set_page + 1, now_ms);
  } else if (g == GESTURE_SWIPE_DOWN && app.set_page > 0) {
    settings_open(app.set_page - 1, now_ms);
  } else if (app.set_page == SET_THEME && (g == GESTURE_SWIPE_LEFT || g == GESTURE_SWIPE_RIGHT)) {
    app.settings.theme = (app.settings.theme + (g == GESTURE_SWIPE_LEFT ? 1 : THEME_COUNT - 1)) % THEME_COUNT;
    settings_refresh();
    sound_play(&SND_TAP);
  } else if (app.set_page == SET_MOOD && g == GESTURE_TAP) {
    int mood = ui_mood_at(app.gesture.press_x, app.gesture.press_y);
    if (mood >= 0) {
      app.settings.mood = (uint8_t)mood;
      settings_apply_mood(now_ms);
      settings_refresh();
      sound_play(&SND_TAP);
    }
  }

  if (app.set_page == SET_TIME || app.set_page == SET_DATE) {
    if (!touched) repeat_ms = 0;
    bool step = g == GESTURE_TAP;
    if (step && touched) repeat_ms = now_ms + REPEAT_AFTER_MS;
    if (repeat_ms && now_ms >= repeat_ms) {
      step = true;
      repeat_ms = now_ms + REPEAT_EVERY_MS;
    }
    if (step) {
      clock_adjust(ui_time_field_at(app.set_page, app.gesture.press_x), app.gesture.press_y < 120 ? 1 : -1);
      sound_play(&SND_TAP);
    }
  }

  if (app.set_page == SET_VOICE && g == GESTURE_TAP) {
    const int choice = ui_voice_at(app.gesture.press_x, app.gesture.press_y);
    if (choice >= 0) {
      app.settings.listen = (uint8_t)choice;
      sound_play(&SND_TAP);
    }
  }

  if (app.set_page == SET_QUIET && g == GESTURE_TAP) {
    app.settings.quiet = !app.settings.quiet;
    speaker_set_quiet(app.settings.quiet);
    sound_play(&SND_TAP);
  }

  if (app.set_page == SET_WIFI) {
    wifi_time_state_t w = wifi_time_status().state;
    if (w == WIFI_TIME_SETUP || w == WIFI_TIME_JOINING) {
      app.settings_used_ms = now_ms;  // busy with a phone: stay open
      mood_player_stay_awake(&app.mood, now_ms);
    } else if (g == GESTURE_TAP) {
      wifi_time_start_setup();
      sound_play(&SND_TAP);
    }
  }

  if (board_on_computer() != was_plugged) {
    was_plugged = !was_plugged;
    settings_refresh();
  }
  if (!touched && now_ms - app.settings_used_ms >= SETTINGS_IDLE_MS) settings_open(SET_NONE, now_ms);
}
