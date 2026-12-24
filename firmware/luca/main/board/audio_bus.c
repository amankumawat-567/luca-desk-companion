#include "board/audio_bus.h"

#include "board/pins.h"

static i2s_chan_handle_t s_tx, s_rx;

i2s_chan_handle_t audio_bus_speaker(void) { return s_tx; }
i2s_chan_handle_t audio_bus_microphone(void) { return s_rx; }

bool audio_bus_init(void) {
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  chan_cfg.auto_clear = true;
  // 30ms of buffer, not the default 90: a sound has to start within 100ms of
  // its trigger even when it cuts off another.
  chan_cfg.dma_desc_num = 6;
  chan_cfg.dma_frame_num = 80;
  if (i2s_new_channel(&chan_cfg, &s_tx, &s_rx) != ESP_OK) return false;
  i2s_std_config_t std = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg = {.mclk = PIN_I2S_MCLK, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_LRCK,
                   .dout = PIN_I2S_DOUT, .din = PIN_I2S_DIN, .invert_flags = {0}}};
  return i2s_channel_init_std_mode(s_tx, &std) == ESP_OK && i2s_channel_init_std_mode(s_rx, &std) == ESP_OK &&
         i2s_channel_enable(s_tx) == ESP_OK;
}
