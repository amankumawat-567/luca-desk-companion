#include "board/microphone.h"

#include "board/audio_bus.h"
#include "board/i2c_bus.h"
#include "board/pins.h"
#include "esp_log.h"
#include "sound/resample.h"

static const char *TAG = "luca-mic";
static i2c_master_dev_handle_t s_dev;
static resample_down_t s_down;

static bool write_all(const uint8_t (*r)[2], size_t n) {
  if (!s_dev) s_dev = i2c_add(ES7210_ADDR);
  bool ok = s_dev != NULL;
  for (size_t i = 0; i < n && ok; i++) ok = i2c_write_reg(s_dev, r[i][0], r[i][1]);
  return ok;
}

static void power_down(void) {
  static const uint8_t OFF[][2] = {{0x47, 0xff}, {0x48, 0xff}, {0x49, 0xff}, {0x4a, 0xff}, {0x4b, 0xff},
                                   {0x4c, 0xff}, {0x40, 0xc0}, {0x01, 0x7f}, {0x06, 0x07}};
  if (!write_all(OFF, sizeof(OFF) / sizeof(OFF[0]))) ESP_LOGW(TAG, "ES7210 power down failed");
}

bool microphone_start(void) {
  // Microphones 1 and 2 as left and right of a plain I2S stream. 0x08 has to
  // be 0x10 here: with 0x00, as in Espressif's driver and hardware_test, this
  // board's chip sends 2 frames of sound and then 14 of silence (measured).
  static const uint8_t ON[][2] = {
      {0x00, 0xff}, {0x00, 0x41}, {0x01, 0x3f}, {0x09, 0x30}, {0x0a, 0x30}, {0x23, 0x2a}, {0x22, 0x0a},
      {0x20, 0x0a}, {0x21, 0x2a}, {0x08, 0x10}, {0x40, 0x43}, {0x41, 0x70}, {0x42, 0x70}, {0x07, 0x20},
      {0x02, 0xc1}, {0x11, 0x60}, {0x12, 0x00}, {0x01, 0x34}, {0x06, 0x00}, {0x47, 0x08}, {0x48, 0x08},
      {0x4b, 0x00}, {0x4c, 0xff}, {0x43, 0x1a}, {0x44, 0x1a}, {0x40, 0x43}, {0x00, 0x71}, {0x00, 0x41}};
  if (!audio_bus_microphone()) return false;
  resample_down_init(&s_down);
  if (write_all(ON, sizeof(ON) / sizeof(ON[0])) && i2s_channel_enable(audio_bus_microphone()) == ESP_OK) return true;
  ESP_LOGW(TAG, "ES7210 start failed");
  power_down();
  return false;
}

void microphone_stop(void) {
  i2s_channel_disable(audio_bus_microphone());
  power_down();
}

bool microphone_read(int16_t *samples, size_t count) {
  static int16_t both[MIC_CHUNK * 3 * 2];  // at the bus's rate; one task reads at a time
  if (count > MIC_CHUNK) return false;
  size_t got = 0;
  const size_t want = count * 3 * sizeof(both[0]) * 2;
  if (i2s_channel_read(audio_bus_microphone(), both, want, &got, 200) != ESP_OK || got != want) return false;
  for (size_t i = 0; i < count * 3; i++) both[i] = (int16_t)((both[i * 2] + both[i * 2 + 1]) / 2);
  resample_down(&s_down, both, samples, count);
  return true;
}
