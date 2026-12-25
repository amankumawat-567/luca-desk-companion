#include "board/speaker.h"

#include <math.h>
#include <stdlib.h>
#include "board/audio_bus.h"
#include "board/i2c_bus.h"
#include "board/pins.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/idf_additions.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "sound/beat.h"
#include "sound/mixer.h"

static const char *TAG = "luca-speaker";

typedef struct {
  const luca_sound_t *sound;  // NULL: silence
  float loudness;             // 0: whatever the volume says
} request_t;

static i2c_master_dev_handle_t s_dev;
static QueueHandle_t s_sound_q;
static volatile bool s_sound_playing;
static volatile int s_volume;
static TaskHandle_t s_task;

#define MUSIC_BYTES (48000 * 4 * 3)  // 3s: a station sends as fast as it plays, and not evenly
#define MUSIC_FIRST (48000 * 4)      // in hand before it starts, unless that takes too long
#define MUSIC_WAIT_MS 2500
static StreamBufferHandle_t s_music;
static volatile bool s_music_on, s_music_ending, s_music_dry, s_music_fed, s_hush, s_hold, s_flowing;
static volatile bool s_music_old;  // the last song's end is still in the buffer
static volatile uint32_t s_music_pieces;  // of 4ms, that came out
static beat_t s_beat;
static volatile uint32_t s_gaps;
static volatile TickType_t s_music_since;

#define VOICE_BYTES (24000 * 2 * 30)        // it comes faster than it is spoken
#define VOICE_MS(ms) (24000 * 2 * (ms) / 1000)
#define VOICE_FIRST_MS 200  // in hand before it starts...
#define VOICE_AGAIN_MS 400  // ...and after it ran dry: one pause is better than many
static StreamBufferHandle_t s_voice;
static volatile bool s_voice_playing, s_voice_stop;
static volatile float s_voice_level;

void speaker_set_volume(int volume) { s_volume = volume; }
bool speaker_deafens(void) { return s_volume > 5; }
static volatile bool s_quiet;
void speaker_set_quiet(bool quiet) { s_quiet = quiet; }
bool speaker_playing(void) { return s_sound_playing; }

static bool es8311_init(void) {
  static const uint8_t r[][2] = {
      {0x00, 0x1f}, {0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3f}, {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10},
      {0x05, 0x00}, {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xff}, {0x09, 0x0c}, {0x0a, 0x0c}, {0x0d, 0x01},
      {0x0e, 0x02}, {0x12, 0x00}, {0x13, 0x10}, {0x1c, 0x6a}, {0x31, 0x00}, {0x32, 0xbf}, {0x37, 0x08}};
  bool ok = true;
  for (size_t i = 0; i < sizeof(r) / sizeof(r[0]); ++i) {
    if (!i2c_write_reg(s_dev, r[i][0], r[i][1])) {
      ESP_LOGW(TAG, "ES8311 did not take register %02x", r[i][0]);
      ok = false;
    }
    if (i == 0) vTaskDelay(pdMS_TO_TICKS(20));
  }
  return ok;
}

static bool audio_init(void) {
  s_dev = i2c_add(ES8311_ADDR);
  gpio_config_t pa = {.pin_bit_mask = (1ULL << PIN_PA_CTRL), .mode = GPIO_MODE_OUTPUT};
  gpio_config(&pa);
  gpio_set_level(PIN_PA_CTRL, 1);  // amp ON; idle TX is silenced via auto_clear (no buzz)

  if (!audio_bus_init()) return false;
  // Now and then the chip misses a message right after a restart.
  bool dac = es8311_init();
  for (int again = 0; !dac && again < 4; again++) {
    vTaskDelay(pdMS_TO_TICKS(20));
    dac = es8311_init();
  }
  ESP_LOGI(TAG, "ES8311 %s", dac ? "ok" : "FAIL");
  return dac;
}

void sound_play(const luca_sound_t *snd) {
  if (s_volume > 0 && !s_quiet) sound_play_at(snd, 0);
}

void sound_play_at(const luca_sound_t *snd, float loudness) {
  if (!s_task) return;
  const request_t r = {snd, loudness};
  xQueueOverwrite(s_sound_q, &r);
  xTaskNotifyGive(s_task);
}

void sound_stop(void) { sound_play_at(NULL, 0); }

bool speaker_music_write(const int16_t *pairs, size_t bytes) {
  // Counted in bytes: when it is nearly full, the buffer may take half a
  // sample. Going on from the wrong half turns the music into static.
  const uint8_t *from = (const uint8_t *)pairs;
  while (bytes > 0) {
    if (!s_music_on) return false;
    if (s_music_old) {  // or this would go with it
      xTaskNotifyGive(s_task);
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    s_music_fed = true;
    const size_t sent = xStreamBufferSend(s_music, from, bytes, pdMS_TO_TICKS(100));
    from += sent;
    bytes -= sent;
    xTaskNotifyGive(s_task);
  }
  return true;
}

bool speaker_voice_write(const int16_t *samples, size_t count) {
  if (!s_task) return false;
  const size_t bytes = count * sizeof(*samples);
  if (xStreamBufferSpacesAvailable(s_voice) < bytes) return false;
  s_voice_playing = true;
  xStreamBufferSend(s_voice, samples, bytes, 0);
  xTaskNotifyGive(s_task);
  return true;
}

void speaker_voice_stop(void) {
  if (!s_task || !s_voice_playing) return;
  s_voice_stop = true;
  xTaskNotifyGive(s_task);
}

bool speaker_voice_playing(void) { return s_voice_playing; }
float speaker_voice_level(void) { return s_voice_level; }

bool speaker_music(bool on) {
  if (!s_task) return false;
  s_music_ending = s_music_dry = s_music_fed = false;
  s_music_since = xTaskGetTickCount();
  if (on) s_beat.hops = s_music_pieces = 0;
  if (on) s_music_old = true;
  s_music_on = on;
  xTaskNotifyGive(s_task);
  return true;
}

void speaker_music_end(void) { s_music_ending = true; }
void speaker_music_hush(bool on) { s_hush = on; }
void speaker_music_hold(bool on) { s_hold = on; }
bool speaker_music_held(void) { return s_hold; }
uint32_t speaker_music_ms(void) { return s_music_pieces * (MIX_FRAMES * 1000 / 48000); }
bool speaker_music_flowing(void) { return s_flowing; }
bool speaker_music_beat(float *beat_ms, float *ago_ms) { return beat_find(&s_beat, beat_ms, ago_ms); }
uint32_t speaker_music_gaps(void) { return s_gaps; }

// The next 4ms of Luca's own sounds. False when there are none.
static bool next_sound(float out[MIX_SOUND], float *loudness) {
  static request_t now;
  static synth_t synth;
  request_t newer = {0};
  bool cut = xQueueReceive(s_sound_q, &newer, 0) == pdTRUE;
  if (!now.sound) {
    if (!newer.sound) return false;
    now = newer;
    synth_start(&synth, now.sound);
    cut = false;
  }
  *loudness = now.loudness;
  bool more = true;
  for (int i = 0; i < MIX_SOUND; i++) {
    float v = 0;
    more = more && synth_next(&synth, &v);
    // What cuts this one short waits for one last piece, so it doesn't click.
    out[i] = cut ? v * (1.0f - (float)i / MIX_SOUND) : v;
  }
  if (cut) {
    now = newer;
    if (now.sound) synth_start(&synth, now.sound);
  } else if (!more) {
    now.sound = NULL;
  }
  return true;
}

// The next 4ms of Luca's voice. False when there is none.
static bool next_voice(int16_t out[MIX_VOICE]) {
  static bool flowing;
  static TickType_t sounded, waiting_since;
  static bool waiting;
  static int first_ms = VOICE_FIRST_MS;
  const TickType_t now = xTaskGetTickCount();
  const size_t want = MIX_VOICE * sizeof(int16_t);
  size_t have = xStreamBufferBytesAvailable(s_voice);
  const bool stop = s_voice_stop;
  if (have) s_voice_playing = true;
  if (have && !flowing && !waiting) waiting_since = now;
  waiting = have && !flowing;
  // A few words may be less than it likes to have in hand.
  const bool start = have >= VOICE_MS(first_ms) || (waiting && now - waiting_since > pdMS_TO_TICKS(first_ms + 100));
  if (stop && !flowing) have = 0;
  if (!have || (!flowing && !start)) {
    if (flowing) first_ms = VOICE_AGAIN_MS;
    if (stop || now - sounded > pdMS_TO_TICKS(3000)) first_ms = VOICE_FIRST_MS;  // the next answer
    if (stop) {
      while (xStreamBufferReceive(s_voice, out, want, 0)) {}
      s_voice_stop = false;
      sounded = now - pdMS_TO_TICKS(1000);
    }
    if (!have && !flowing && now - sounded > pdMS_TO_TICKS(60)) s_voice_playing = false;  // that came out too
    flowing = false;
    s_voice_level = 0;
    return false;
  }
  const size_t got = xStreamBufferReceive(s_voice, out, want, 0) / sizeof(int16_t);
  float sum = 0;
  for (int i = 0; i < MIX_VOICE; i++) {
    if ((size_t)i >= got) out[i] = 0;
    if (stop) out[i] = (int16_t)(out[i] * (1.0f - (float)i / MIX_VOICE));  // no click
    sum += (float)out[i] * out[i];
  }
  const float loud = sqrtf(sum / MIX_VOICE) / 32768.0f;
  s_voice_level += (loud - s_voice_level) * (loud > s_voice_level ? 0.3f : 0.06f);
  flowing = !stop;
  sounded = now;
  return true;
}

// The next 4ms of music. False when there is none.
static bool next_music(int16_t out[MIX_FRAMES * 2], bool *held) {
  static bool flowing;
  static TickType_t dry_at, filling_since;
  static bool filling;
  const size_t want = MIX_FRAMES * 2 * sizeof(int16_t);
  if (!s_music_on) {
    if (flowing || filling) xStreamBufferReset(s_music);
    return flowing = filling = false;
  }
  // Not only above: a writer that waits for room keeps the buffer from being
  // emptied. By now the last song's is gone, and the next one's waits for this.
  if (s_music_old) {
    flowing = filling = false;
    if (xStreamBufferReset(s_music) != pdPASS) return false;
    s_music_old = false;
  }
  // Starts once there is a little in hand, then plays until it runs dry.
  const size_t have = xStreamBufferBytesAvailable(s_music);
  if (have && !flowing && !filling) filling_since = xTaskGetTickCount();
  filling = have && !flowing;
  const bool waited = filling && xTaskGetTickCount() - filling_since > pdMS_TO_TICKS(MUSIC_WAIT_MS);
  if (have < (flowing || waited || s_music_ending ? want : MUSIC_FIRST)) {
    if (s_music_ending) s_music_on = false;
    else if (flowing) {
      // A gap, unless that was the end, or the last song's end while the next one opens.
      s_music_dry = s_music_fed;
      dry_at = xTaskGetTickCount();
    }
    return flowing = false;
  }
  if (s_music_dry && !s_music_ending) {
    s_gaps++;
    ESP_LOGW(TAG, "music stopped for %lums, %lums into the song", (unsigned long)pdTICKS_TO_MS(xTaskGetTickCount() - dry_at),
             (unsigned long)pdTICKS_TO_MS(dry_at - s_music_since));
  }
  if (s_hold) {
    *held = true;
    return false;
  }
  s_music_dry = filling = false;
  flowing = true;
  return xStreamBufferReceive(s_music, out, want, 0) == want;
}

static void speaker_task(void *arg) {
  (void)arg;
  static mixer_t mixer;
  static float sound[MIX_SOUND];
  static int16_t voice[MIX_VOICE], music[MIX_FRAMES * 2], out[MIX_FRAMES * 2];
  static int32_t wide[MIX_FRAMES * 2];  // as the bus wants it
  mixer_init(&mixer);
  TickType_t sounded = 0;
  while (1) {
    // A volume step's loudness is its square, which sounds more even than linear.
    const float gain = (float)(s_volume * s_volume) / (VOLUME_MAX * VOLUME_MAX);
    mix_input_t in = {.gain = gain, .sound_gain = gain, .hush = s_hush};
    float loudness = 0;
    if (next_sound(sound, &loudness)) in.sound = sound;
    if (loudness > 0) in.sound_gain = loudness;
    if (next_voice(voice)) in.voice = voice;
    bool held = false;
    const bool has_music = next_music(music, &held);
    s_flowing = has_music || held;
    if (has_music) {
      s_music_pieces++;
      in.music = music;
      beat_hear(&s_beat, music, MIX_FRAMES);
    }
    if (in.sound) {
      s_sound_playing = true;
      sounded = xTaskGetTickCount();
    } else if (s_sound_playing && xTaskGetTickCount() - sounded > pdMS_TO_TICKS(60)) {
      s_sound_playing = false;  // what was buffered has come out too
    }
    if (!in.sound && !in.voice && !in.music && mixer_empty(&mixer)) {
      ulTaskNotifyTake(pdTRUE, s_sound_playing || s_voice_playing || s_music_on ? pdMS_TO_TICKS(5) : portMAX_DELAY);
      continue;
    }
    mixer_run(&mixer, &in, out);
    for (int i = 0; i < MIX_FRAMES * 2; i++) wide[i] = (int32_t)((uint32_t)(uint16_t)out[i] << 16);
    size_t w = 0;
    i2s_channel_write(audio_bus_speaker(), wide, sizeof(wide), &w, portMAX_DELAY);
  }
}

void sound_play_pat(void) {
  static const luca_sound_t *const PATS[] = {&SND_PAT_A, &SND_PAT_B, &SND_PAT_C};
  static int last = 0;
  last = (last + 1 + rand() % 2) % 3;
  sound_play(PATS[last]);
}

bool speaker_init(void) {
  if (!audio_init()) return false;
  // One byte of a buffer made this way is never used.
  s_music = xStreamBufferCreateWithCaps(MUSIC_BYTES + 1, 1, MALLOC_CAP_SPIRAM);
  s_voice = xStreamBufferCreateWithCaps(VOICE_BYTES, 1, MALLOC_CAP_SPIRAM);
  s_sound_q = xQueueCreate(1, sizeof(request_t));
  // Above everything of Luca's: when this is late, you hear it.
  return s_music && s_voice && s_sound_q && xTaskCreate(speaker_task, "speaker", 5120, NULL, 6, &s_task) == pdPASS;
}
