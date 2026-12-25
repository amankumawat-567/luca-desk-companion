#include "voice/echo.h"

#include <stdlib.h>
#include <string.h>
#include "esp_aec.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "luca-echo";

#define TAPS 4     // as Espressif advises
#define SILENT 30  // the speaker's signal when nothing plays stays below 5
#define RINGS 10   // frames, 320ms: how long the room goes on after it

static aec_handle_t *s_aec;
static int16_t *s_in, *s_own, *s_left, *s_last;  // a frame each
static int s_rings;
static size_t s_have;
static bool s_old;  // the canceller is a frame late: its next one is from before

static int16_t *frame(void) { return heap_caps_aligned_calloc(16, ECHO_FRAME, sizeof(int16_t), MALLOC_CAP_SPIRAM); }

bool echo_start(void) {
  s_have = 0;
  s_in = frame();
  s_own = frame();
  s_left = frame();
  s_last = frame();
  s_rings = 0;
  if (s_in && s_own && s_left && s_last) s_aec = aec_create(16000, TAPS, 1, AEC_MODE_SR_HIGH_PERF);
  if (s_aec && aec_get_chunksize(s_aec) == ECHO_FRAME) return true;
  ESP_LOGE(TAG, "could not start: a tap still stops it");
  echo_stop();
  return false;
}

void echo_stop(void) {
  if (s_aec) aec_destroy(s_aec);
  s_aec = NULL;
  heap_caps_free(s_in);
  heap_caps_free(s_own);
  heap_caps_free(s_left);
  heap_caps_free(s_last);
  s_in = s_own = s_left = s_last = NULL;
}

bool echo_ready(void) { return s_aec != NULL; }

void echo_again(void) {
  s_have = 0;
  s_old = true;
}

// The canceller learns all the time, so it only runs while there is something
// of Luca's to learn from: from your voice alone it unlearns the room, and then
// takes seconds of Luca's to find it again.
static void take_out(void) {
  int peak = 0;
  for (int i = 0; i < ECHO_FRAME; i++) peak = abs(s_own[i]) > peak ? abs(s_own[i]) : peak;
  if (peak > SILENT) s_rings = RINGS;
  if (s_rings > 0) {
    s_rings--;
    aec_process(s_aec, s_in, s_own, s_left);
  } else {
    memcpy(s_left, s_last, ECHO_FRAME * sizeof(*s_left));  // as late as the canceller is
  }
  memcpy(s_last, s_in, ECHO_FRAME * sizeof(*s_last));
}

bool echo_take_out(const int16_t *samples, const int16_t *own, size_t count, const int16_t **left, const int16_t **was) {
  if (!s_aec) return false;
  bool full = false;
  while (count > 0) {
    const size_t n = count < ECHO_FRAME - s_have ? count : ECHO_FRAME - s_have;
    memcpy(s_in + s_have, samples, n * sizeof(*samples));
    memcpy(s_own + s_have, own, n * sizeof(*own));
    s_have += n;
    samples += n;
    own += n;
    count -= n;
    if (s_have < ECHO_FRAME) break;
    s_have = 0;
    take_out();
    *left = s_left;
    *was = s_own;
    full = !s_old;
    s_old = false;
  }
  return full;
}
