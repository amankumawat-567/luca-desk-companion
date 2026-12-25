#include "app/app.h"

#include <string.h>
#include "board/speaker.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "time/clock.h"
#include "time/wifi_time.h"

static const char *TAG = "luca-alarm";

#define IDLE_MS 15000
#define SAVED_VERSION 1
#define GROW_MS 40000  // from its quietest to its loudest
#define QUIETEST 0.04f
#define LOUDEST 0.8f

static const char *const LABELS[] = {"Alarm", "Wake up", "Gym", "Work", "Sleep", "Medicine"};
#define LABEL_COUNT (sizeof(LABELS) / sizeof(LABELS[0]))

typedef struct {
  uint8_t version;
  alarm_list_t list;
} saved_t;

static uint32_t s_used_ms, s_ring_t0_ms;

void alarms_save(void) {
  static saved_t s;
  memset(&s, 0, sizeof(s));
  s.version = SAVED_VERSION;
  s.list = app.alarms;
  nvs_handle_t h;
  esp_err_t err = nvs_open("luca", NVS_READWRITE, &h);
  if (err == ESP_OK) {
    err = nvs_set_blob(h, "alarms", &s, sizeof(s));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
  }
  if (err != ESP_OK) ESP_LOGE(TAG, "save failed: %s", esp_err_to_name(err));
}

void alarms_load(void) {
  static saved_t s;
  size_t size = sizeof(s);
  nvs_handle_t h;
  if (nvs_open("luca", NVS_READONLY, &h) != ESP_OK) return;
  const esp_err_t err = nvs_get_blob(h, "alarms", &s, &size);
  nvs_close(h);
  if (err == ESP_OK && size == sizeof(s) && s.version == SAVED_VERSION && alarm_list_valid(&s.list)) {
    app.alarms = s.list;
    ESP_LOGI(TAG, "%d saved", app.alarms.count);
  } else if (err != ESP_ERR_NVS_NOT_FOUND) {
    ESP_LOGW(TAG, "saved alarms could not be read (%s)", esp_err_to_name(err));
  }
}

void alarms_open(alarm_page_t page, uint32_t now_ms) {
  if (app.alarm_page == ALARM_PAGE_EDIT && page != ALARM_PAGE_EDIT) alarms_save();
  app.alarm_page = page;
  s_used_ms = now_ms;
  view_show(now_ms);
}

static void open_edit(int i, uint32_t now_ms) {
  app.alarm_edit = i;
  alarms_open(ALARM_PAGE_EDIT, now_ms);
}

static void list_touch(gesture_type_t g, uint32_t now_ms) {
  const int rows = app.alarms.count + (app.alarms.count < ALARM_MAX);  // and one to add another
  const int last = rows > UI_ALARM_ROWS ? rows - UI_ALARM_ROWS : 0;
  if (g == GESTURE_SWIPE_UP) {
    app.alarm_top = app.alarm_top + 2 < last ? app.alarm_top + 2 : last;
  } else if (g == GESTURE_SWIPE_DOWN) {
    if (!app.alarm_top) {
      alarms_open(ALARM_PAGE_NONE, now_ms);
      return;
    }
    app.alarm_top = app.alarm_top > 2 ? app.alarm_top - 2 : 0;
  } else if (g == GESTURE_SWIPE_RIGHT) {
    alarms_open(ALARM_PAGE_NONE, now_ms);
  } else if (g == GESTURE_TAP) {
    const int row = ui_alarm_row_at(app.gesture.press_y);
    const int i = app.alarm_top + row;
    if (row < 0 || i >= rows) return;
    sound_play(&SND_TAP);
    if (i == app.alarms.count) {
      const struct tm t = clock_now();
      alarm_t a = {.on = 1, .hour = (uint8_t)((t.tm_hour + 1) % 24)};
      strcpy(a.label, LABELS[0]);
      open_edit(alarm_add(&app.alarms, &a), now_ms);
    } else if (ui_alarm_on_switch(app.gesture.press_x)) {
      app.alarms.at[i].on = !app.alarms.at[i].on;
      alarms_save();
    } else {
      open_edit(i, now_ms);
    }
  }
}

#define REPEAT_AFTER_MS 450
#define REPEAT_EVERY_MS 120

static void edit_touch(bool touched, gesture_type_t g, uint32_t now_ms) {
  static uint32_t repeat_ms;  // when a held arrow steps again; 0 if none is held
  alarm_t *a = &app.alarms.at[app.alarm_edit];
  if (g == GESTURE_SWIPE_RIGHT || g == GESTURE_SWIPE_DOWN) {
    repeat_ms = 0;
    alarms_open(ALARM_PAGE_LIST, now_ms);
    return;
  }
  const alarm_part_t part = ui_alarm_part_at(app.gesture.press_x, app.gesture.press_y);
  const bool arrow = part <= ALARM_PART_MINUTE_DOWN;
  if (!touched) repeat_ms = 0;
  bool step = g == GESTURE_TAP;
  if (step && touched && arrow) repeat_ms = now_ms + REPEAT_AFTER_MS;
  if (repeat_ms && now_ms >= repeat_ms) {
    step = true;
    repeat_ms = now_ms + REPEAT_EVERY_MS;
  }
  if (!step || part == ALARM_PART_NONE) return;
  switch (part) {
    case ALARM_PART_HOUR_UP: a->hour = (a->hour + 1) % 24; break;
    case ALARM_PART_HOUR_DOWN: a->hour = (a->hour + 23) % 24; break;
    case ALARM_PART_MINUTE_UP: a->minute = (a->minute + 1) % 60; break;
    case ALARM_PART_MINUTE_DOWN: a->minute = (a->minute + 59) % 60; break;
    case ALARM_PART_LABEL: {
      size_t i = 0;
      while (i < LABEL_COUNT && strcmp(a->label, LABELS[i])) i++;
      strcpy(a->label, LABELS[i + 1 < LABEL_COUNT ? i + 1 : 0]);
      break;
    }
    case ALARM_PART_DELETE:
      alarm_remove(&app.alarms, app.alarm_edit);
      app.alarm_top = 0;
      sound_play(&SND_TAP);
      alarms_open(ALARM_PAGE_LIST, now_ms);
      return;
    default: a->days ^= (uint8_t)(1 << (part - ALARM_PART_DAY)); break;
  }
  a->on = 1;  // you wouldn't change one you don't want
  sound_play(&SND_TAP);
}

void alarms_touch(bool touched, gesture_type_t g, uint32_t now_ms) {
  if (touched) s_used_ms = now_ms;
  if (app.alarm_page == ALARM_PAGE_LIST) list_touch(g, now_ms);
  else edit_touch(touched, g, now_ms);
  if (app.alarm_page != ALARM_PAGE_NONE && !touched && now_ms - s_used_ms >= IDLE_MS) alarms_open(ALARM_PAGE_NONE, now_ms);
}

bool alarm_is_ringing(void) { return app.alarm.phase == ALARM_RINGING; }

static void quiet_again(uint32_t now_ms) {
  sound_stop();
  mood_player_stay_awake(&app.mood, now_ms);
  view_show(now_ms);
}

void alarm_answer(bool stop, uint32_t now_ms) {
  if (stop) {
    alarm_stop(&app.alarm);
    mood_player_pat(&app.mood, now_ms);
    app.page = PAGE_FACE;
  } else {
    alarm_snooze(&app.alarm, time(NULL));
  }
  ESP_LOGI(TAG, "%s", stop ? "stopped" : "snoozed");
  quiet_again(now_ms);
}

void alarm_tick(uint32_t now_ms) {
  static uint32_t cycle;
  static bool setting;
  if (!clock_is_set()) return;
  // Stepping the clock past an alarm by hand is not that alarm's time.
  const bool was_setting = setting;
  setting = app.set_page == SET_TIME || app.set_page == SET_DATE;
  if (setting || was_setting) alarm_clock_set(&app.alarm, time(NULL));

  const alarm_event_t e = alarm_poll(&app.alarm, &app.alarms, time(NULL));
  if (e == ALARM_STARTED) {
    ESP_LOGI(TAG, "%02d:%02d %s rings", app.alarm.what.hour, app.alarm.what.minute, app.alarm.what.label);
    s_ring_t0_ms = now_ms;
    cycle = UINT32_MAX;
    wifi_time_stop_setup();
    app.set_page = SET_NONE;
    app.alarm_page = ALARM_PAGE_NONE;
    alarms_save();
    view_show(now_ms);
  } else if (e == ALARM_MISSED) {
    ESP_LOGI(TAG, "missed");
    app.page = PAGE_FACE;
    quiet_again(now_ms);
  }
  if (!alarm_is_ringing()) return;

  mood_player_stay_awake(&app.mood, now_ms);
  const uint32_t t = now_ms - s_ring_t0_ms;
  if (t / ALARM_CYCLE_MS != cycle) {
    cycle = t / ALARM_CYCLE_MS;
    const float grown = t < GROW_MS ? (float)t / GROW_MS : 1.0f;
    sound_play_at(&SND_ALARM, QUIETEST + (LOUDEST - QUIETEST) * grown * grown);
  }
}

int64_t app_stopwatch_ms(void) { return stopwatch_ms(&app.stopwatch, esp_timer_get_time() / 1000); }

void stopwatch_gesture(gesture_type_t g) {
  if (g == GESTURE_TAP) {
    stopwatch_toggle(&app.stopwatch, esp_timer_get_time() / 1000);
    sound_play(app.stopwatch.running ? &SND_RESUME : &SND_PAUSE);
  } else if (g == GESTURE_HOLD) {
    stopwatch_reset(&app.stopwatch);
    sound_play(&SND_TAP);
  }
}
