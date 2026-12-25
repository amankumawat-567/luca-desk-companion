#include "voice/voice.h"

#include <stdatomic.h>
#include <stdlib.h>
#include "board/microphone.h"
#include "board/speaker.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "voice/echo.h"
#include "voice/talk.h"
#include "voice/wake_word.h"

#if LUCA_SELFTEST >= 11
void selftest_say(int16_t *samples, int count);  // app/selftest.c
#endif

static const char *TAG = "luca-voice";

#define CHUNKS_PER_REPORT 1000  // 10s
#define OWN_SOUND_MS 300        // Luca's own sounds, and their echo

static atomic_bool s_wanted, s_running, s_heard;
static _Atomic voice_state_t s_state;

// Logs, every 10s, what it takes to tune: loudness, how sure the detector
// got, and how long the slowest 10ms of sound took to go through.
static void report(int peak, int64_t work_us) {
  static int chunks, loudest;
  static int64_t slowest_us, total_us;
  if (peak > loudest) loudest = peak;
  if (work_us > slowest_us) slowest_us = work_us;
  total_us += work_us;
  if (++chunks < CHUNKS_PER_REPORT) return;
  ESP_LOGI(TAG, "loudest=%d surest=%.2f cpu=%.1f%% slowest=%.1fms stack=%u ram=%u", loudest, wake_word_take_best(),
           total_us / (chunks * 100.0f), slowest_us / 1000.0f, (unsigned)uxTaskGetStackHighWaterMark(NULL),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  chunks = loudest = 0;
  slowest_us = total_us = 0;
}

static void listen_task(void *arg) {
  (void)arg;
  const bool detector = wake_word_start();
  const bool mic = detector && microphone_start();
  bool ok = mic;
  if (ok) s_state = VOICE_LISTENING;
  if (ok) echo_start();

  while (ok && s_wanted) {
    int16_t quiet[MIC_CHUNK], own[MIC_CHUNK], samples[MIC_CHUNK];
    ok = microphone_read(quiet, own, MIC_CHUNK);
    if (!ok) break;
#if LUCA_SELFTEST >= 11
    selftest_say(quiet, MIC_CHUNK);
    for (int i = 0; i < MIC_CHUNK; i++) quiet[i] /= 4;
#endif
    const int64_t start_us = esp_timer_get_time();
    if (speaker_playing() || speaker_voice_playing()) wake_word_ignore(OWN_SOUND_MS);
    talk_louder(quiet, samples, MIC_CHUNK);
    const bool name = wake_word_hear(samples, MIC_CHUNK);
    talk_hear(quiet, own, MIC_CHUNK, name);
    if (name) {
      s_heard = true;
      ESP_LOGI(TAG, "heard \"%s\"", WAKE_WORD_PHRASE);
    }
    int peak = 0;
    for (int i = 0; i < MIC_CHUNK; i++) peak = abs(samples[i]) > peak ? abs(samples[i]) : peak;
    report(peak, esp_timer_get_time() - start_us);
  }

  echo_stop();
  if (mic) microphone_stop();
  if (detector) wake_word_stop();
  s_state = ok ? VOICE_OFF : VOICE_FAILED;
  ESP_LOGI(TAG, "%s", ok ? "stopped" : "failed");
  s_running = false;
  vTaskDelete(NULL);
}

void voice_listen(bool on) {
  s_wanted = on;
  if (!on && !s_running) s_state = VOICE_OFF;  // forget a failure, so it can be tried again
  if (!on || s_running || s_state == VOICE_FAILED) return;
  s_heard = false;
  s_running = true;
  // Above the main loop, because only 30ms of sound are kept; below sounds.
  if (xTaskCreatePinnedToCore(listen_task, "voice", 6144, NULL, 4, NULL, 0) != pdPASS) {
    s_running = false;
    s_state = VOICE_FAILED;
  }
}

voice_state_t voice_state(void) { return s_state; }

bool voice_take_heard(void) { return atomic_exchange(&s_heard, false); }
