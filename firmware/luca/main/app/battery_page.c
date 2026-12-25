// The battery is about to give out: a sleepy face that asks for the cable.
#include "app/app.h"

#include "board/battery.h"
#include "board/buttons.h"
#include "board/low_battery.h"
#include "board/speaker.h"
#include "esp_log.h"

static const char *TAG = "luca-battery";

#define SLEEPY_MS 600000

static low_battery_t s_battery;
static bool s_seen;

// A chat goes first; it is over soon enough.
bool battery_is_asking(void) { return s_battery.low && !s_seen && !talking(); }

void battery_seen(uint32_t now_ms) {
  s_seen = true;
  view_show(now_ms);
}

void battery_tick(uint32_t now_ms) {
  static uint32_t looked_ms;
  static bool asking;
  if (now_ms - looked_ms >= BATTERY_LOOK_MS) {
    looked_ms = now_ms;
    const int mv = board_supply_mv();
    if (low_battery_look(&s_battery, mv, board_on_computer())) {
      ESP_LOGW(TAG, "low=%d at %d mV", s_battery.low, mv);
      s_seen = false;
      if (!s_battery.low && app.mood.reaction == MOOD_DROWSY) mood_player_react(&app.mood, MOOD_IDLE, 0, now_ms);
    }
    // Sleepy until it is plugged in, whatever else came by.
    if (s_battery.low && !mood_player_is_reacting(&app.mood, now_ms)) mood_player_react(&app.mood, MOOD_DROWSY, SLEEPY_MS, now_ms);
  }
  if (battery_is_asking() == asking) return;
  asking = !asking;
  if (asking && !app.night) sound_play(&SND_NO_WIFI);
  view_show(now_ms);
}
