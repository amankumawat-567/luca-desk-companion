#include "voice/talk.h"

#include <math.h>
#include <string.h>
#include "board/microphone.h"
#include "board/speaker.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "link/link.h"

static const char *TAG = "luca-talk";

#define HZ 16000
#define KEEP_BYTES (HZ * 2 * 8)          // 8s while the helper is being reached
#define FRAME_BYTES (HZ * 2 * 40 / 1000)  // what is sent at once
#define BEFORE_CHUNKS 30                  // 300ms: the end of its name
#define ECHO_MS 250                       // Luca's own voice, after it stops
#define HELD_UP_MS 700   // a gap this short in the middle of a turn is only the network
#define FRAMES_AT_ONCE 8

static StreamBufferHandle_t s_mic;
static volatile bool s_allowed, s_recording, s_ready, s_listening;
static volatile int s_newest, s_stopped, s_ended;
static volatile TickType_t s_voice_at;  // when it last played

bool talk_init(void) {
  s_mic = xStreamBufferCreateWithCaps(KEEP_BYTES, 1, MALLOC_CAP_SPIRAM);
  return s_mic != NULL;
}

void talk_allow(bool on) { s_allowed = on; }

void talk_hear(const int16_t *samples, size_t count, bool name) {
  static int16_t before[BEFORE_CHUNKS][MIC_CHUNK];
  static int at;
  static TickType_t spoke_at;
  if (!s_mic || count != MIC_CHUNK) return;
  const bool own = speaker_playing() || talk_speaking();
  const TickType_t now = xTaskGetTickCount();
  if (own) spoke_at = now;
  if (name && s_allowed && !s_recording) {
    s_recording = true;  // first, or the main loop throws this away
    for (int i = 0; i < BEFORE_CHUNKS; i++) {
      xStreamBufferSend(s_mic, before[(at + i) % BEFORE_CHUNKS], sizeof(before[0]), 0);
    }
  }
  memcpy(before[at], samples, sizeof(before[0]));
  at = (at + 1) % BEFORE_CHUNKS;
  // Not while Luca speaks: it would hear itself.
  if (!s_recording || (s_ready && (own || now - spoke_at < pdMS_TO_TICKS(ECHO_MS)))) return;
  xStreamBufferSend(s_mic, samples, count * sizeof(*samples), 0);
}

void talk_ready(void) {
  s_newest = s_stopped = s_ended = 0;
  s_listening = s_ready = true;
}

void talk_pump(void) {
  static uint8_t frame[FRAME_BYTES];
  if (!s_mic) return;
  if (!s_recording) {
    while (xStreamBufferReceive(s_mic, frame, sizeof(frame), 0)) {}
    return;
  }
  if (!s_ready) {
    // The newest 8s are worth more than the oldest.
    while (xStreamBufferSpacesAvailable(s_mic) < 2 * FRAME_BYTES) xStreamBufferReceive(s_mic, frame, sizeof(frame), 0);
    return;
  }
  const int turn = s_newest + 1;
  const uint8_t header[4] = {1, 0, (uint8_t)turn, (uint8_t)(turn >> 8)};
  for (int i = 0; i < FRAMES_AT_ONCE && xStreamBufferBytesAvailable(s_mic) >= FRAME_BYTES && link_room() > 8; i++) {
    xStreamBufferReceive(s_mic, frame, sizeof(frame), 0);
    link_send_frame(header, frame, sizeof(frame));
  }
}

void talk_end(void) {
  s_recording = s_ready = s_listening = false;
  speaker_voice_stop();
}

static bool newer(int a, int b) { return (int16_t)(a - b) > 0; }

void talk_sound(const uint8_t *frame, size_t size) {
  if (size <= 4 || size % 2 || frame[0] != 2 || frame[1] != 0) return;
  const int turn = frame[2] | frame[3] << 8;
  if (!s_listening || !newer(turn, s_stopped)) return;
  if (newer(turn, s_newest)) s_newest = turn;
  if (!speaker_voice_write((const int16_t *)(frame + 4), (size - 4) / 2)) ESP_LOGW(TAG, "too much voice at once");
}

void talk_turn_started(int turn) {
  if (newer(turn, s_newest)) s_newest = turn;
}

void talk_turn_ended(int turn) { s_ended = turn; }

bool talk_speaking(void) {
  const TickType_t now = xTaskGetTickCount();
  if (speaker_voice_playing()) {
    s_voice_at = now;
    return true;
  }
  return s_listening && newer(s_newest, s_ended) && newer(s_newest, s_stopped) && s_voice_at &&
         now - s_voice_at < pdMS_TO_TICKS(HELD_UP_MS);
}

void talk_stop_voice(int turn) {
  s_stopped = turn ? turn : s_newest;
  speaker_voice_stop();
}

int talk_turn(void) { return s_newest; }

float talk_loudness(void) { return fminf(1.0f, speaker_voice_level() * 5.0f); }
