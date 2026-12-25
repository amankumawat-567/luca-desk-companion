#include "voice/voice.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "board/microphone.h"
#include "board/speaker.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "voice/echo.h"
#include "voice/talk.h"
#include "voice/wake_word.h"

#if LUCA_SELFTEST == 11 || LUCA_SELFTEST == 12
void selftest_say(int16_t *samples, int count);  // app/selftest.c
#endif

static const char *TAG = "luca-voice";

#define CHUNKS_PER_REPORT 1000  // 10s
#define OWN_SOUND_MS 300        // Luca's own sounds, and their echo
#define PIECE 256               // half a frame: there are three or four chunks to a frame
#define RETRY_US 5000000        // after failing to start or to hear

static atomic_bool s_wanted, s_running, s_heard;
static _Atomic voice_state_t s_state;
static _Atomic int64_t s_failed_us;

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

// What the microphones heard, as free of Luca's own sounds as it gets. The
// detector gets a frame in pieces: all at once, after the canceller's work, is
// close to more than the bus can wait for.
static void hear(const int16_t *quiet, const int16_t *own, int count) {
  static int16_t samples[PIECE];
  EXT_RAM_BSS_ATTR static int16_t was[ECHO_FRAME];  // the canceller soon writes over its own
  static const int16_t *now;
  static int left, size;
  static bool name;
  if (count) {
    now = quiet;
    memcpy(was, own, count * sizeof(*was));
    left = size = count;
    name = false;
  }
  if (!left) return;
  const int n = left < PIECE ? left : PIECE;
  talk_louder(now + size - left, samples, n);
  name |= wake_word_hear(samples, n);
  left -= n;
  if (left) return;
  talk_hear(now, was, size, name);
  if (!name) return;
  s_heard = true;
  ESP_LOGI(TAG, "heard \"%s\"", WAKE_WORD_PHRASE);
}

static void listen_task(void *arg) {
  (void)arg;
  const bool detector = wake_word_start();
  const bool mic = detector && microphone_start();
  bool ok = mic;
  if (ok) s_state = VOICE_LISTENING;
  if (ok) echo_start();

  const int16_t *left = NULL, *was = NULL;
  bool fresh = false;  // a frame, not listened to yet
  while (ok && s_wanted) {
    int16_t quiet[MIC_CHUNK], own[MIC_CHUNK];
    ok = microphone_read(quiet, own, MIC_CHUNK);
    if (!ok) break;
#if LUCA_SELFTEST == 11 || LUCA_SELFTEST == 12
    selftest_say(quiet, MIC_CHUNK);
    for (int i = 0; i < MIC_CHUNK; i++) quiet[i] /= 4;
#endif
    const int64_t start_us = esp_timer_get_time();
    if (speaker_playing() || speaker_voice_playing()) wake_word_ignore(OWN_SOUND_MS);
    if (!echo_ready()) hear(quiet, own, MIC_CHUNK);
    else if (echo_take_out(quiet, own, MIC_CHUNK, &left, &was)) fresh = true;
    else if (fresh) hear(left, was, ECHO_FRAME), fresh = false;
    else hear(NULL, NULL, 0);
    int peak = 0;
    for (int i = 0; i < MIC_CHUNK; i++) peak = abs(quiet[i]) > peak ? abs(quiet[i]) : peak;
    report(peak, esp_timer_get_time() - start_us);
  }

  echo_stop();
  if (mic) microphone_stop();
  if (detector) wake_word_stop();
  if (!ok) s_failed_us = esp_timer_get_time();
  s_state = ok ? VOICE_OFF : VOICE_FAILED;
  ESP_LOGI(TAG, "%s", ok ? "stopped" : "failed");
  s_running = false;
  vTaskDelete(NULL);
}

void voice_listen(bool on) {
  s_wanted = on;
  if (!on && !s_running) s_state = VOICE_OFF;  // forget a failure
  if (!on || s_running) return;
  if (s_state == VOICE_FAILED && esp_timer_get_time() - s_failed_us < RETRY_US) return;
  s_heard = false;
  s_running = true;
  // Above the main loop, because only 30ms of sound are kept; below sounds.
  if (xTaskCreatePinnedToCore(listen_task, "voice", 6144, NULL, 4, NULL, 0) != pdPASS) {
    s_running = false;
    s_failed_us = esp_timer_get_time();
    s_state = VOICE_FAILED;
  }
}

voice_state_t voice_state(void) { return s_state; }

bool voice_take_heard(void) { return atomic_exchange(&s_heard, false); }
