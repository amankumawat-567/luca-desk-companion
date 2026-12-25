#include "app/app.h"

#include "board/speaker.h"
#include "esp_log.h"
#include "time/clock.h"
#include "time/wifi_time.h"

static const char *TAG = "luca-timer";

#define ALERT_MAX_MS 60000

void timer_start(timer_phase_t phase, uint32_t now_ms) {
  int minutes = phase == TIMER_FOCUS ? app.settings.focus_min : app.settings.break_min;
  app.timer_label[0] = 0;
  focus_timer_start(&app.timer, phase, minutes * 60000, now_ms);
  sound_play(&SND_FOCUS_START);
  ESP_LOGI(TAG, "timer: %s, %d min", phase == TIMER_FOCUS ? "focus" : "break", minutes);
}

void timer_start_plain(int32_t ms, uint32_t now_ms) {
  if (ms <= 0 || ms > TIMER_MAX_MS) return;
  app.timer_label[0] = 0;
  focus_timer_start(&app.timer, TIMER_PLAIN, ms, now_ms);
  sound_play(&SND_FOCUS_START);
  ESP_LOGI(TAG, "timer: plain, %ld s", (long)(ms / 1000));
}

void timer_gesture(gesture_type_t g, uint32_t now_ms) {
  const int x = app.gesture.press_x;
  const bool ready = app.timer.phase == TIMER_READY;
  if (ready && (g == GESTURE_SWIPE_UP || g == GESTURE_SWIPE_DOWN)) {
    app.edit_break = !app.edit_break;
    sound_play(&SND_TAP);
  } else if (g != GESTURE_TAP) {
    return;
  } else if (ready && (x < 80 || x > 216)) {
    int dir = x < 80 ? -1 : 1;
    int step = app.edit_break ? 1 : FOCUS_STEP_MIN, max = app.edit_break ? BREAK_MAX_MIN : FOCUS_MAX_MIN;
    uint8_t *minutes = app.edit_break ? &app.settings.break_min : &app.settings.focus_min;
    int v = *minutes + dir * step;
    if (v >= step && v <= max) *minutes = (uint8_t)v;
    sound_play(&SND_TAP);
  } else if (ready) {
    timer_start(app.edit_break ? TIMER_BREAK : TIMER_FOCUS, now_ms);
  } else if (app.timer.paused && x < 80) {
    focus_timer_reset(&app.timer);
    sound_play(&SND_TAP);
  } else {
    focus_timer_toggle(&app.timer, now_ms);
    sound_play(app.timer.paused ? &SND_PAUSE : &SND_RESUME);
  }
}

void alert_end(page_t page, uint32_t now_ms) {
  app.alert = TIMER_READY;
  app.edit_break = false;
  mood_player_stay_awake(&app.mood, now_ms);
  view_go_to(page, now_ms);
}

// A touch, a swipe or a shake. Focus is followed by its break; a break by
// the face, pleased to see you.
void alert_answer(uint32_t now_ms) {
  if (app.alert == TIMER_FOCUS) {
    timer_start(TIMER_BREAK, now_ms);
    alert_end(PAGE_TIMER, now_ms);
  } else {
    mood_player_pat(&app.mood, now_ms);
    alert_end(PAGE_FACE, now_ms);
    sound_play_pat();
  }
}

static bool is_third_today(void) {
  static int day = -1, count;
  if (!clock_is_set()) return false;
  const int today = clock_now().tm_yday;
  if (today != day) count = 0;
  day = today;
  return ++count == 3;
}

void timer_tick(uint32_t now_ms) {
  static uint32_t cycle;
  timer_phase_t ended = focus_timer_poll(&app.timer, now_ms);
  if (ended) {
    ESP_LOGI(TAG, "timer: %s over", ended == TIMER_FOCUS ? "focus" : (ended == TIMER_BREAK ? "break" : "plain"));
    app.alert = ended;
    if (ended == TIMER_FOCUS) {
      mood_player_goal(&app.mood, now_ms);
      if (is_third_today()) mood_player_show(&app.mood, MOOD_PROUD, now_ms);
    }
    app.alert_t0_ms = now_ms;
    wifi_time_stop_setup();
    app.set_page = SET_NONE;
    app.alarm_page = ALARM_PAGE_NONE;
    cycle = UINT32_MAX;
    view_show(now_ms);
  }
  if (focus_timer_running(&app.timer) || app.page == PAGE_CLOCK ||
      (app.page == PAGE_STOPWATCH && app.stopwatch.running)) {
    mood_player_stay_awake(&app.mood, now_ms);
  }
  if (!app.alert || alarm_is_ringing()) return;

  if (now_ms - app.alert_t0_ms >= ALERT_MAX_MS) {
    alert_end(PAGE_FACE, now_ms);
  } else if ((now_ms - app.alert_t0_ms) / ALERT_CYCLE_MS != cycle) {
    cycle = (now_ms - app.alert_t0_ms) / ALERT_CYCLE_MS;
    sound_play(app.alert == TIMER_BREAK ? &SND_BREAK_OVER : &SND_TIME_IS_UP);
  }
}
