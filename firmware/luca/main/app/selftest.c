// Runs reactions and pages from a script, to measure the frame rate in each
// and check saving without anyone touching the device. LUCA_SELFTEST picks
// where to start: 1 reactions and settings, 2 timer, 3 clock, 4 Wi-Fi, 5 dice,
// 6 listening.
#ifdef LUCA_SELFTEST

#include "app/app.h"

#include "board/display.h"
#include "esp_log.h"
#include "face/dice.h"
#include "time/clock.h"
#include "time/wifi_time.h"

static const char *TAG = "luca-selftest";

void selftest_tick(uint32_t now_ms) {
  static uint32_t roll_frames;
  if (view_current() == VIEW_DICE && now_ms - app.dice_t0_ms < DICE_ROLL_MS) {
    if (!roll_frames) roll_frames = display_frames_drawn();
  } else if (roll_frames) {
    ESP_LOGI(TAG, "roll fps=%.1f", (display_frames_drawn() - roll_frames) * 1000.0f / (now_ms - app.dice_t0_ms));
    roll_frames = 0;
  }

  static uint32_t st_next = 4000, st_n = LUCA_SELFTEST == 2 ? 11 : (LUCA_SELFTEST > 2 ? LUCA_SELFTEST * 10 - 10 : 0);
  static uint8_t st_listen;
  static int st_brightness = -1;  // put back afterwards
  if (st_brightness < 0) st_brightness = app.settings.brightness;
  if (now_ms >= st_next) {
    st_next += 4000;
    switch (st_n++) {
      case 0: react_to_pat(now_ms); break;
      case 1: react_to_shake(now_ms); break;
      case 2: change_volume(-1, now_ms); break;
      case 3: settings_open(SET_BRIGHTNESS, now_ms); break;
      case 5:
        settings_open(SET_THEME, now_ms);
        break;
      case 6:
        set_brightness(st_brightness, now_ms);
        change_volume(+1, now_ms);
        settings_open(SET_MOOD, now_ms);  // left alone from here: closes itself after 15s
        break;
      case 11:  // a 6s focus, seen on its page and then on the face
        view_go_to(PAGE_TIMER, now_ms);
        timer_start(TIMER_FOCUS, now_ms);
        app.timer.end_ms = now_ms + (app.timer.total_ms = 6000);
        break;
      case 12: view_go_to(PAGE_FACE, now_ms); break;
      case 14: alert_answer(now_ms); break;
      case 15: focus_timer_reset(&app.timer); break;
      case 20: view_go_to(PAGE_CLOCK, now_ms); break;
      case 21: settings_open(SET_TIME, now_ms); clock_adjust(CLOCK_MINUTE, 1); break;
      case 22: settings_open(SET_DATE, now_ms); clock_adjust(CLOCK_MONTH, -1); break;
      case 23: settings_open(SET_NONE, now_ms); react_to_pat(now_ms); break;
      case 24: react_to_shake(now_ms); break;
      case 40: view_go_to(PAGE_DICE, now_ms); break;
      case 41: case 42: case 43: roll_dice(now_ms); break;
      case 44: view_go_to(PAGE_FACE, now_ms); break;
      case 30: settings_open(SET_WIFI, now_ms); wifi_time_start_setup(); break;
      case 36: settings_open(SET_NONE, now_ms); break;
      case 50: st_listen = app.settings.listen; settings_open(SET_VOICE, now_ms); break;
      case 51: app.settings.listen = 1; break;
      case 53: settings_open(SET_NONE, now_ms); break;
      case 54: react_to_name(now_ms); break;
      case 55: react_to_pat(now_ms); break;
      case 57: settings_open(SET_WIFI, now_ms); break;
      case 58: wifi_time_start_setup(); break;
      case 60: settings_open(SET_NONE, now_ms); break;
      case 63: app.settings.listen = st_listen; break;
      default: break;
    }
  }
  if (st_n == 5 && app.set_page == SET_BRIGHTNESS) set_brightness((int)(now_ms / 20 % 100), now_ms);
}

#endif
