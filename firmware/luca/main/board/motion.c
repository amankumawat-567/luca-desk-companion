#include "board/motion.h"

#include "board/i2c_bus.h"
#include "board/pins.h"
#include "board/speaker.h"
#include "esp_log.h"
#include "input/shake_detector.h"

static const char *TAG = "luca-motion";

static i2c_master_dev_handle_t s_dev;
static bool s_ready;
static shake_detector_t s_shake;

// Sampled at 100Hz into the chip's own FIFO and drained once a frame, so no
// swing is missed between frames.
bool motion_init(void) {
  s_dev = i2c_add(LIS2DH12_ADDR);
  uint8_t who = 0;
  if (!i2c_read_regs(s_dev, 0x0f, &who, 1) || who != LIS2DH12_WHO_AM_I) {
    ESP_LOGW(TAG, "LIS2DH12 not found (WHO_AM_I=0x%02X)", who);
    return false;
  }
  bool ok = i2c_write_reg(s_dev, 0x20, 0x57);  // 100Hz, X/Y/Z on
  ok &= i2c_write_reg(s_dev, 0x23, 0x98);      // +-4g (a shake clips at 2g), high resolution
  ok &= i2c_write_reg(s_dev, 0x24, 0x40);      // FIFO on
  ok &= i2c_write_reg(s_dev, 0x2e, 0x80);      // stream mode: keep the newest 32
  s_ready = ok;
  return ok;
}

// Feeds every sample since the last call to the detector.
bool motion_poll_shake(uint32_t now_ms) {
  if (!s_ready) return false;
  uint8_t src = 0, raw[32 * 6];
  if (!i2c_read_regs(s_dev, 0x2f, &src, 1)) return false;
  int n = (src & 0x40) ? 32 : (src & 0x1f);
  if (n == 0 || !i2c_read_regs(s_dev, 0x28 | 0x80, raw, (size_t)n * 6)) return false;

  bool shaken = false;
  for (int i = 0; i < n; i++) {
    const uint8_t *b = &raw[i * 6];
    // 12-bit left-justified, 2mg per count at +-4g.
    float x = 2.0f * ((int16_t)((b[1] << 8) | b[0]) >> 4);
    float y = 2.0f * ((int16_t)((b[3] << 8) | b[2]) >> 4);
    float z = 2.0f * ((int16_t)((b[5] << 8) | b[4]) >> 4);
    // The speaker shakes the board too: without this the dizzy sound could
    // set off another shake, and so on.
    if (speaker_playing()) s_shake.swings = 0;
    else shaken |= shake_detector_feed(&s_shake, x, y, z, now_ms - (uint32_t)(n - 1 - i) * 10);
  }
  return shaken;
}

float motion_take_peak(void) {
  float peak = s_shake.peak_mg;
  s_shake.peak_mg = 0;
  return peak;
}
