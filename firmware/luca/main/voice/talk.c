#include "voice/talk.h"

#include <math.h>
#include <string.h>
#include "board/microphone.h"
#include "board/speaker.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "link/link.h"
#include "voice/echo.h"
#include "voice/talk_over.h"

static const char *TAG = "luca-talk";

#define HZ 16000
#define KEEP_BYTES (HZ * 2 * 8)          // 8s while the helper is being reached
#define FRAME_BYTES (HZ * 2 * 40 / 1000)  // what is sent at once
#define BEFORE (HZ * 3 / 10)              // 300ms: the end of its name
#define ECHO_MS 250                       // Luca's own voice, after it stops; without the canceller
#define KEPT_FRAMES 16                    // 0.5s: what you said before Luca noticed
#define LOUDER 4                          // the microphones are turned down by this much
#define HELD_UP_MS 700   // a gap this short in the middle of a turn is only the network
#define FRAMES_AT_ONCE 8

static StreamBufferHandle_t s_mic;
static volatile bool s_allowed, s_recording, s_ready, s_listening, s_cut_in;
static volatile int s_newest, s_stopped, s_ended;
static volatile TickType_t s_voice_at;  // when it last played

bool talk_init(void) {
  s_mic = xStreamBufferCreateWithCaps(KEEP_BYTES, 1, MALLOC_CAP_SPIRAM);
  return s_mic != NULL;
}

void talk_allow(bool on) { s_allowed = on; }

void talk_louder(const int16_t *samples, int16_t *out, size_t count) {
  for (size_t i = 0; i < count; i++) {
    const int v = samples[i] * LOUDER;
    out[i] = (int16_t)(v > INT16_MAX ? INT16_MAX : (v < INT16_MIN ? INT16_MIN : v));
  }
}

// One frame without Luca's own voice in it. While it speaks nothing is sent,
// unless you talk over it: then it stops, and what you said goes first.
static void hear_you(const int16_t *left, const int16_t *own) {
  EXT_RAM_BSS_ATTR static int16_t kept[KEPT_FRAMES][ECHO_FRAME];
  static talk_over_t over;
  static int count;
  static bool holding, through;
  static bool begun;
  if (!begun) talk_over_init(&over);
  begun = true;

  const bool speaking = s_ready && talk_speaking();
  if (!speaking) through = false;
  const bool hold = speaking && !through;
  if (hold && !holding) {
    talk_over_again(&over);
    count = 0;
  }
  const bool deaf = speaker_deafens();
  const bool you = talk_over_hear(&over, left, own, ECHO_FRAME) && !deaf;
  int16_t *now = kept[count++ % KEPT_FRAMES];
  talk_louder(left, now, ECHO_FRAME);
  if (hold && !you) {
    holding = true;
    return;
  }
  // Also when it had just finished by itself, and you had already begun.
  if (hold || (holding && !deaf && talk_over_maybe(&over))) {
    if (hold) {
      ESP_LOGI(TAG, "you talk over it");
      through = s_cut_in = true;  // first, so that none of this is sent before the helper knows
      talk_stop_voice(0);
    }
    for (int i = count > KEPT_FRAMES ? count - KEPT_FRAMES : 0; i < count; i++) {
      xStreamBufferSend(s_mic, kept[i % KEPT_FRAMES], sizeof(kept[0]), 0);
    }
  } else {
    xStreamBufferSend(s_mic, now, sizeof(kept[0]), 0);
  }
  holding = false;
}

void talk_hear(const int16_t *samples, const int16_t *own, size_t count, bool name) {
  EXT_RAM_BSS_ATTR static int16_t before[BEFORE];
  static size_t at;
  static TickType_t spoke_at;
  if (!s_mic || count > ECHO_FRAME) return;
  const bool playing = speaker_playing() || talk_speaking();
  const TickType_t now = xTaskGetTickCount();
  if (playing) spoke_at = now;
  EXT_RAM_BSS_ATTR static int16_t louder[ECHO_FRAME];
  talk_louder(samples, louder, count);
  for (size_t i = 0; i < count; i++) {
    before[at] = louder[i];
    at = (at + 1) % BEFORE;
  }
  if (name && s_allowed && !s_recording) {
    s_recording = true;  // first, or the main loop throws this away
    xStreamBufferSend(s_mic, before + at, (BEFORE - at) * sizeof(*before), 0);
    xStreamBufferSend(s_mic, before, at * sizeof(*before), 0);
    return;
  }
  if (!s_recording) return;
  if (echo_ready()) {
    hear_you(samples, own);
  } else if (!s_ready || (!playing && now - spoke_at >= pdMS_TO_TICKS(ECHO_MS))) {  // or it would hear itself
    xStreamBufferSend(s_mic, louder, count * sizeof(*louder), 0);
  }
}

bool talk_take_cut_in(void) {
  const bool was = s_cut_in;
  s_cut_in = false;
  return was;
}

void talk_ready(void) {
  s_newest = s_stopped = s_ended = 0;
  s_cut_in = false;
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
  for (int i = 0; i < FRAMES_AT_ONCE && !s_cut_in && xStreamBufferBytesAvailable(s_mic) >= FRAME_BYTES && link_room() > 8; i++) {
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
