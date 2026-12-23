#include "settings.h"

#include <stdbool.h>
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "noi-settings";
static settings_t s_saved, s_last;
static uint32_t s_changed_ms;

settings_t settings_load(void) {
  settings_t s = {.brightness = 80, .volume = 7};
  nvs_handle_t h;
  if (nvs_open("noi", NVS_READONLY, &h) == ESP_OK) {
    uint8_t v;
    if (nvs_get_u8(h, "brightness", &v) == ESP_OK && v <= BRIGHTNESS_MAX) s.brightness = v;
    if (nvs_get_u8(h, "volume", &v) == ESP_OK && v <= VOLUME_MAX) s.volume = v;
    nvs_close(h);
  }
  s_saved = s_last = s;
  ESP_LOGI(TAG, "loaded brightness=%d volume=%d", s.brightness, s.volume);
  return s;
}

static bool same(const settings_t *a, const settings_t *b) {
  return a->brightness == b->brightness && a->volume == b->volume;
}

void settings_tick(const settings_t *s, uint32_t now_ms) {
  if (!same(s, &s_last)) {
    s_last = *s;
    s_changed_ms = now_ms;
  }
  if (same(s, &s_saved) || now_ms - s_changed_ms < 1000) return;

  s_changed_ms = now_ms;  // on failure, try again in a second
  nvs_handle_t h;
  esp_err_t err = nvs_open("noi", NVS_READWRITE, &h);
  if (err == ESP_OK) {
    err = nvs_set_u8(h, "brightness", s->brightness);
    if (err == ESP_OK) err = nvs_set_u8(h, "volume", s->volume);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
  }
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "save failed: %s", esp_err_to_name(err));
    return;
  }
  s_saved = *s;
  ESP_LOGI(TAG, "saved brightness=%d volume=%d", s->brightness, s->volume);
}
