#include "app/settings.h"

#include <stddef.h>
#include <string.h>
#include "esp_log.h"
#include "face/mood_scheduler.h"
#include "nvs.h"
#include "ui/theme.h"

static const char *TAG = "luca-settings";
static settings_t s_saved, s_last;
static uint32_t s_changed_ms;

static const struct {
  const char *key;
  size_t offset;
  uint8_t min, max, fallback;
} FIELDS[] = {
    {"brightness", offsetof(settings_t, brightness), 0, BRIGHTNESS_MAX, 80},
    {"volume", offsetof(settings_t, volume), 0, VOLUME_MAX, 7},
    {"theme", offsetof(settings_t, theme), 0, THEME_COUNT - 1, 0},
    {"mood", offsetof(settings_t, mood), 0, 1 + MOOD_LAST_TO_CHOOSE, 0},
    {"focus", offsetof(settings_t, focus_min), FOCUS_STEP_MIN, FOCUS_MAX_MIN, 25},
    {"break", offsetof(settings_t, break_min), 1, BREAK_MAX_MIN, 5},
    {"listen", offsetof(settings_t, listen), 0, LISTEN_TALK, LISTEN_OFF},
    {"quiet", offsetof(settings_t, quiet), 0, 1, 0},
};
#define FIELD_COUNT (sizeof(FIELDS) / sizeof(FIELDS[0]))

static void log_settings(const char *what, const settings_t *s) {
  ESP_LOGI(TAG, "%s brightness=%d volume=%d theme=%d mood=%d focus=%d break=%d listen=%d quiet=%d", what, s->brightness, s->volume, s->theme,
           s->mood, s->focus_min, s->break_min, s->listen, s->quiet);
}

settings_t settings_load(void) {
  settings_t s;
  nvs_handle_t h;
  bool open = nvs_open("luca", NVS_READONLY, &h) == ESP_OK;
  for (size_t i = 0; i < FIELD_COUNT; i++) {
    uint8_t v;
    bool ok = open && nvs_get_u8(h, FIELDS[i].key, &v) == ESP_OK && v >= FIELDS[i].min && v <= FIELDS[i].max;
    ((uint8_t *)&s)[FIELDS[i].offset] = ok ? v : FIELDS[i].fallback;
  }
  if (open) nvs_close(h);
  s_saved = s_last = s;
  log_settings("loaded", &s);
  return s;
}

void settings_tick(const settings_t *s, uint32_t now_ms) {
  if (memcmp(s, &s_last, sizeof(*s)) != 0) {
    s_last = *s;
    s_changed_ms = now_ms;
  }
  if (memcmp(s, &s_saved, sizeof(*s)) == 0 || now_ms - s_changed_ms < 1000) return;

  s_changed_ms = now_ms;  // on failure, try again in a second
  nvs_handle_t h;
  esp_err_t err = nvs_open("luca", NVS_READWRITE, &h);
  if (err == ESP_OK) {
    for (size_t i = 0; i < FIELD_COUNT && err == ESP_OK; i++) {
      err = nvs_set_u8(h, FIELDS[i].key, ((const uint8_t *)s)[FIELDS[i].offset]);
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
  }
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "save failed: %s", esp_err_to_name(err));
    return;
  }
  s_saved = *s;
  log_settings("saved", s);
}
