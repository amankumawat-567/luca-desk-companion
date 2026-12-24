#include "board/speaker.h"

#include <stdlib.h>
#include "board/i2c_bus.h"
#include "board/pins.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "luca-speaker";

static i2c_master_dev_handle_t s_dev;
static i2s_chan_handle_t s_tx_chan;
static QueueHandle_t s_sound_q;
static volatile bool s_sound_playing;
static volatile int s_volume;

void speaker_set_volume(int volume) { s_volume = volume; }
bool speaker_playing(void) { return s_sound_playing; }

static bool es8311_init(void) {
  static const uint8_t r[][2] = {
      {0x00, 0x1f}, {0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3f}, {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10},
      {0x05, 0x00}, {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xff}, {0x09, 0x0c}, {0x0a, 0x0c}, {0x0d, 0x01},
      {0x0e, 0x02}, {0x12, 0x00}, {0x13, 0x10}, {0x1c, 0x6a}, {0x31, 0x00}, {0x32, 0xbf}, {0x37, 0x08}};
  bool ok = true;
  for (size_t i = 0; i < sizeof(r) / sizeof(r[0]); ++i) {
    ok &= i2c_write_reg(s_dev, r[i][0], r[i][1]);
    if (i == 0) vTaskDelay(pdMS_TO_TICKS(20));
  }
  return ok;
}

static bool audio_init(void) {
  s_dev = i2c_add(ES8311_ADDR);
  gpio_config_t pa = {.pin_bit_mask = (1ULL << PIN_PA_CTRL), .mode = GPIO_MODE_OUTPUT};
  gpio_config(&pa);
  gpio_set_level(PIN_PA_CTRL, 1);  // amp ON; idle TX is silenced via auto_clear (no buzz)

  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  chan_cfg.auto_clear = true;
  // 30ms of buffer, not the default 90: a sound has to start within 100ms of
  // its trigger even when it cuts off another.
  chan_cfg.dma_desc_num = 6;
  chan_cfg.dma_frame_num = 80;
  if (i2s_new_channel(&chan_cfg, &s_tx_chan, NULL) != ESP_OK) return false;
  i2s_std_config_t std = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SYNTH_RATE),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg = {.mclk = PIN_I2S_MCLK, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_LRCK,
                   .dout = PIN_I2S_DOUT, .din = PIN_I2S_DIN, .invert_flags = {0}}};
  if (i2s_channel_init_std_mode(s_tx_chan, &std) != ESP_OK) return false;
  if (i2s_channel_enable(s_tx_chan) != ESP_OK) return false;
  bool dac = es8311_init();
  ESP_LOGI(TAG, "ES8311 %s", dac ? "ok" : "FAIL");
  return dac;
}

void sound_play(const luca_sound_t *snd) {
  if (s_sound_q && s_volume > 0) xQueueOverwrite(s_sound_q, &snd);
}

#define SOUND_CHUNK 64  // 4ms

static void sound_task(void *arg) {
  (void)arg;
  const luca_sound_t *snd = NULL;
  while (1) {
    if (!snd) xQueueReceive(s_sound_q, &snd, portMAX_DELAY);
    s_sound_playing = true;
    synth_t synth;
    synth_start(&synth, snd);
    snd = NULL;
    // A volume step's loudness is its square, which sounds more even than linear.
    float gain = 32000.0f * s_volume * s_volume / (VOLUME_MAX * VOLUME_MAX);

    bool more = true;
    while (more) {
      // A newer sound fades this one out over one last chunk, so it doesn't click.
      bool cut = xQueueReceive(s_sound_q, &snd, 0) == pdTRUE;
      int16_t buf[SOUND_CHUNK * 2];
      for (int i = 0; i < SOUND_CHUNK; ++i) {
        float v = 0.0f;
        more = more && synth_next(&synth, &v);
        if (cut) v *= 1.0f - (float)i / SOUND_CHUNK;
        buf[i * 2] = buf[i * 2 + 1] = (int16_t)(v * gain);
      }
      size_t w = 0;
      i2s_channel_write(s_tx_chan, buf, sizeof(buf), &w, portMAX_DELAY);
      if (cut) break;
    }
    if (!snd) {
      vTaskDelay(pdMS_TO_TICKS(60));  // what's buffered still has to come out
      s_sound_playing = false;
    }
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
  s_sound_q = xQueueCreate(1, sizeof(const luca_sound_t *));
  return s_sound_q && xTaskCreate(sound_task, "sound", 4096, NULL, 5, NULL) == pdPASS;
}
