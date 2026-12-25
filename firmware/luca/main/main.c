// Luca — a desk companion that is nothing but a pair of eyes.
//
// Starts the board, then once a frame hands touches, buttons and shakes to
// the app. Start reading at app/app.h; README.md in this folder says what
// lives where.
#include "app/app.h"
#include "board/buttons.h"
#include "board/display.h"
#include "board/i2c_bus.h"
#include "board/motion.h"
#include "board/speaker.h"
#include "board/touch.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "time/wifi_time.h"

static const char *TAG = "luca";

// 33 frames a second, just under the ~35 a full-screen transfer allows.
#define FRAME_PERIOD_MS 30
#define REPORT_EVERY_MS 2000

static void storage_init(void) {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }
}

// Logs the frame rate and free internal RAM every couple of seconds.
static void report(int64_t start_us, int64_t work_us) {
  static int64_t since_us, busy_us;
  static uint32_t passes, drawn_before;
  if (since_us == 0) since_us = start_us;
  busy_us += work_us;
  passes++;
  const int64_t took_us = start_us - since_us;
  if (took_us < REPORT_EVERY_MS * 1000) return;

  const uint32_t drawn = display_frames_drawn();
  ESP_LOGI(TAG, "fps=%.1f work=%.1fms layer=%d mood=%d page=%d set=%d motion=%.0fmg ram=%u low=%u",
           (drawn - drawn_before) * 1e6f / took_us, busy_us / 1000.0f / passes, app.mood.shown_layer, app.mood.playing,
           app.page, app.set_page, motion_take_peak(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  since_us = start_us;
  busy_us = 0;
  passes = 0;
  drawn_before = drawn;
}

void app_main(void) {
  storage_init();
  buttons_init();
  i2c_init();
  touch_init();
  display_init();

  app_init((uint32_t)(esp_timer_get_time() / 1000));
  vTaskDelay(pdMS_TO_TICKS(60));  // let the first frame reach the panel
  backlight_set(app.settings.brightness, 0);

  const bool speaker = speaker_init(), motion = motion_init();
  ESP_LOGI(TAG, "speaker=%d motion=%d", speaker, motion);
  wifi_time_init();

  // Above the fetching of songs, which keeps this core busy for seconds, and below the voice.
  vTaskPrioritySet(NULL, 3);
  TickType_t frame = xTaskGetTickCount();
  while (1) {
    const int64_t start_us = esp_timer_get_time();
    const uint32_t now_ms = (uint32_t)(start_us / 1000);

    int x = 0, y = 0;
    const bool touched = touch_read(&x, &y);
    const bool shaken = motion_poll_shake(now_ms);  // every frame, so an old shake can't turn up later
    app_frame(touched, x, y, shaken, now_ms);

    // Sleep until the next frame is due. Counting from when this one was due,
    // not from now, keeps small delays from adding up; after a long one, start
    // over instead of rushing to catch up.
    report(start_us, esp_timer_get_time() - start_us);
    if (xTaskGetTickCount() - frame > pdMS_TO_TICKS(2 * FRAME_PERIOD_MS)) frame = xTaskGetTickCount();
    if (!xTaskDelayUntil(&frame, pdMS_TO_TICKS(FRAME_PERIOD_MS))) vTaskDelay(1);
  }
}
