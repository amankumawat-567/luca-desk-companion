// Cheeko Gotchi — Luca (ESP-IDF + LVGL).
//
// Forked from firmware/animated_face_demo, which already proved out this
// board's bring-up (JD9853 panel via esp_lcd + LVGL, CST810 touch over I2C,
// ES8311 speaker over I2S). The SDK app runtime (firmware/cheekoai_base)
// doesn't drive the display yet, so this still talks to the board directly.
//
// Phase 0 forked the demo and applied the product requirements doc's "fit
// with the Cheeko Gotchi" gap-table fixes: a relative (u, v) face-local
// coordinate system centred at x=148, no "tap to talk" label/mode, and
// tap-vs-swipe gesture detection.
//
// Phase 1 replaces the forked demo's cartoon face with Luca's own design,
// as specified by the PRD and its animation sheet: Luca IS a pair of
// animated eyes on a dark ground — no head, ears, chin, nose or mouth.
// Each eye is one superellipse whose size, gaze, lid, slant and lower-lid
// curve are animated (eye_model.c); every mood is that same shape under
// different parameters (mood_player.c), picked by a weighted-random
// scheduler (mood_scheduler.c) and blended on change so one animation can
// interrupt another without a jump.
//
// Target board: Cheeko Gotchi v1.2 (ESP32-S3).

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_lcd_jd9853.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "nvs_flash.h"

#include "eye_model.h"
#include "anim_timeline.h"
#include "clock.h"
#include "focus_timer.h"
#include "gesture.h"
#include "mood_player.h"
#include "power_button.h"
#include "settings.h"
#include "shake_detector.h"
#include "sound_synth.h"
#include "theme.h"
#include "ui.h"
#include "wifi_time.h"
#include "zzz.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const char *TAG = "cheeko-luca";

// ---------------------------------------------------------------------------
// Pin map — Cheeko Gotchi v1.2 (same board as firmware/hardware_test)
// ---------------------------------------------------------------------------
#define PIN_POWER_OFF 2  // driving this HIGH cuts the power
// Active high. The board notes put the power key on GPIO3 and the touch
// interrupt here, but on this unit GPIO3 stays at 0V and presses show up on
// GPIO1 (measured). Holding the key cuts power in hardware.
#define PIN_POWER_KEY 1
#define PIN_PA_CTRL 4
#define PIN_I2S_MCLK 5
#define PIN_I2S_DOUT 6
#define PIN_I2S_DIN 7
#define PIN_LCD_DC 8
#define PIN_LCD_SCLK 9
#define PIN_LCD_MOSI 10
#define PIN_I2C_SCL 11
#define PIN_I2C_SDA 12
#define PIN_LCD_BL 13
#define PIN_LCD_CS 14
#define PIN_I2S_BCLK 15
#define PIN_I2S_LRCK 16
#define PIN_LCD_RST 17
#define PIN_CHARGE_DET 37   // low while charging
#define PIN_VOLUME_DOWN 39  // active low
#define PIN_VOLUME_UP 40    // active low

#define CST810_ADDR 0x15
#define ES8311_ADDR 0x18
#define LIS2DH12_ADDR 0x19
#define LIS2DH12_WHO_AM_I 0x33

#define AUDIO_SAMPLE_RATE 16000
// Panel is native 240(w)x296(h) portrait. It's rotated 90° left (CCW) in
// software (LVGL flags.sw_rotate + lv_display_set_rotation), so the logical
// canvas everything is laid out in — and what LVGL reports as its resolution
// after rotation — is landscape 296(w)x240(h).
#define LCD_PANEL_H_RES 240
#define LCD_PANEL_V_RES 296
#define LCD_H_RES 296
#define LCD_V_RES 240
#define LCD_SPI_HOST SPI2_HOST



// ---------------------------------------------------------------------------
// Face-local (u, v) coordinate system.
//
// Every feature is a constant offset from one face origin (FACE_CX, FACE_CY)
// instead of an absolute screen literal. Re-centring the face, or swapping
// in a themed layout later (S6), only ever touches FACE_CX/FACE_CY or the
// offsets below — never the drawing code. face_xy() is the one place
// (u, v) -> (x, y) happens, so the "keep every feature >=24px from every
// edge" limit (this LCD's documented edge noise when rotated) is checked
// once here instead of audited per literal.
//
// The device is viewed in landscape, so the rotated 296x240 canvas is what
// the viewer sees: u runs left-to-right, v runs top-to-bottom. The eyes sit
// side by side at u = +-EYE_SOCKET_U.
// ---------------------------------------------------------------------------
#define FACE_CX 148  // centre of the 296-wide axis
#define FACE_CY 120  // centre of the 240-tall axis

// The sheet's eyes are 26 units either side of centre (see EYE_SCALE).
#define EYE_SOCKET_U 52

// Target frame period. 30ms = 33fps, comfortably above M11's 30fps floor
// and under the ~35fps ceiling a full-screen SPI transfer imposes.
#define FRAME_PERIOD_MS 30

#define EDGE_MARGIN_PX 24

static void face_xy(int u, int v, int *x, int *y) {
  *x = FACE_CX + u;
  *y = FACE_CY + v;
  if (*x < EDGE_MARGIN_PX || *x > LCD_H_RES - EDGE_MARGIN_PX ||
      *y < EDGE_MARGIN_PX || *y > LCD_V_RES - EDGE_MARGIN_PX) {
    ESP_LOGW(TAG, "face feature at (%d,%d) is inside the %dpx edge margin", *x, *y, EDGE_MARGIN_PX);
  }
}

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_dev_cst810, s_dev_es8311, s_dev_accel;
static i2s_chan_handle_t s_tx_chan;
static bool s_accel_ready;
static volatile bool s_sound_playing;
static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;

static eye_t s_eye_l, s_eye_r;
static mood_player_t s_mood;

// The timer page's empty eyes, behind the ones that drain.
#define GHOST_W 104
#define GHOST_H 104
static eye_t s_ghost_l, s_ghost_r;
static uint8_t s_ghost_buf_l[GHOST_W * GHOST_H] __attribute__((aligned(4)));
static uint8_t s_ghost_buf_r[GHOST_W * GHOST_H] __attribute__((aligned(4)));

// A8 alpha masks the eyes are rasterised into (~21 KB each).
static uint8_t s_eye_buf_l[EYE_CANVAS_W * EYE_CANVAS_H] __attribute__((aligned(4)));
static uint8_t s_eye_buf_r[EYE_CANVAS_W * EYE_CANVAS_H] __attribute__((aligned(4)));

// ---------------------------------------------------------------------------
// I2C
// ---------------------------------------------------------------------------
static i2c_master_dev_handle_t i2c_add(uint8_t addr) {
  i2c_device_config_t cfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr, .scl_speed_hz = 400000};
  i2c_master_dev_handle_t dev = NULL;
  ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &cfg, &dev));
  return dev;
}
static bool i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val) {
  uint8_t b[2] = {reg, val};
  return i2c_master_transmit(dev, b, 2, 50) == ESP_OK;
}
static bool i2c_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len) {
  return i2c_master_transmit_receive(dev, &reg, 1, buf, len, 50) == ESP_OK;
}
static void i2c_init(void) {
  i2c_master_bus_config_t cfg = {
      .clk_source = I2C_CLK_SRC_DEFAULT, .i2c_port = I2C_NUM_0,
      .scl_io_num = PIN_I2C_SCL, .sda_io_num = PIN_I2C_SDA,
      .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true};
  ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &s_i2c_bus));
  s_dev_cst810 = i2c_add(CST810_ADDR);
  s_dev_es8311 = i2c_add(ES8311_ADDR);
  s_dev_accel = i2c_add(LIS2DH12_ADDR);
}
// Reads the finger's position in screen coordinates (296x240, as viewed).
//
// The touch panel's axes are swapped and skewed against the display's. This
// is the 3-point calibration firmware/hardware_test measured on this unit
// (raw -> portrait panel), followed by LVGL's 90 degree rotation. Another
// unit may be a few pixels off.
static bool touch_read(int *x, int *y) {
  uint8_t d[5] = {0};
  if (!i2c_read_regs(s_dev_cst810, 0x02, d, sizeof(d))) return false;
  if ((d[0] & 0x0f) == 0) return false;
  float rx = ((d[1] & 0x0f) << 8) | d[2];
  float ry = ((d[3] & 0x0f) << 8) | d[4];
  float panel_x = -0.0199f * rx + 0.9347f * ry + 7.24f;
  float panel_y = -0.9184f * rx - 0.1291f * ry + 287.24f;
  *x = (int)(LCD_H_RES - 1 - panel_y);
  *y = (int)panel_x;
  return true;
}

// ---------------------------------------------------------------------------
// Accelerometer (LIS2DH12) — sampled at 100Hz into the chip's own FIFO and
// drained once a frame, so no swing is missed between 30ms frames.
// ---------------------------------------------------------------------------
static bool accel_init(void) {
  uint8_t who = 0;
  if (!i2c_read_regs(s_dev_accel, 0x0f, &who, 1) || who != LIS2DH12_WHO_AM_I) {
    ESP_LOGW(TAG, "LIS2DH12 not found (WHO_AM_I=0x%02X)", who);
    return false;
  }
  bool ok = i2c_write_reg(s_dev_accel, 0x20, 0x57);  // 100Hz, X/Y/Z on
  ok &= i2c_write_reg(s_dev_accel, 0x23, 0x98);      // +-4g (a shake clips at 2g), high resolution
  ok &= i2c_write_reg(s_dev_accel, 0x24, 0x40);      // FIFO on
  ok &= i2c_write_reg(s_dev_accel, 0x2e, 0x80);      // stream mode: keep the newest 32
  return ok;
}

static shake_detector_t s_shake;

// Feeds every sample since the last call to the detector.
static bool accel_poll_shake(uint32_t now_ms) {
  uint8_t src = 0, raw[32 * 6];
  if (!i2c_read_regs(s_dev_accel, 0x2f, &src, 1)) return false;
  int n = (src & 0x40) ? 32 : (src & 0x1f);
  if (n == 0 || !i2c_read_regs(s_dev_accel, 0x28 | 0x80, raw, (size_t)n * 6)) return false;

  bool shaken = false;
  for (int i = 0; i < n; i++) {
    const uint8_t *b = &raw[i * 6];
    // 12-bit left-justified, 2mg per count at +-4g.
    float x = 2.0f * ((int16_t)((b[1] << 8) | b[0]) >> 4);
    float y = 2.0f * ((int16_t)((b[3] << 8) | b[2]) >> 4);
    float z = 2.0f * ((int16_t)((b[5] << 8) | b[4]) >> 4);
    // The speaker shakes the board too: without this the dizzy sound could
    // set off another shake, and so on.
    if (s_sound_playing) s_shake.swings = 0;
    else shaken |= shake_detector_feed(&s_shake, x, y, z, now_ms - (uint32_t)(n - 1 - i) * 10);
  }
  return shaken;
}

static gesture_t s_gesture;

// ---------------------------------------------------------------------------
// Speaker (ES8311 over I2S) — same tone synth as firmware/hardware_test.
// ---------------------------------------------------------------------------
static bool es8311_init(void) {
  static const uint8_t r[][2] = {
      {0x00, 0x1f}, {0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3f}, {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10},
      {0x05, 0x00}, {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xff}, {0x09, 0x0c}, {0x0a, 0x0c}, {0x0d, 0x01},
      {0x0e, 0x02}, {0x12, 0x00}, {0x13, 0x10}, {0x1c, 0x6a}, {0x31, 0x00}, {0x32, 0xbf}, {0x37, 0x08}};
  bool ok = true;
  for (size_t i = 0; i < sizeof(r) / sizeof(r[0]); ++i) {
    ok &= i2c_write_reg(s_dev_es8311, r[i][0], r[i][1]);
    if (i == 0) vTaskDelay(pdMS_TO_TICKS(20));
  }
  return ok;
}
static bool audio_init(void) {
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
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg = {.mclk = PIN_I2S_MCLK, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_LRCK,
                   .dout = PIN_I2S_DOUT, .din = PIN_I2S_DIN, .invert_flags = {0}}};
  if (i2s_channel_init_std_mode(s_tx_chan, &std) != ESP_OK) return false;
  if (i2s_channel_enable(s_tx_chan) != ESP_OK) return false;
  bool dac = es8311_init();
  ESP_LOGI(TAG, "ES8311 %s", dac ? "ok" : "FAIL");
  return dac;
}

// Sound plays in its own task so it never holds up a frame (M11). Every sound
// answers a touch, a shake, a button or a finished timer, which is what keeps
// Luca silent the rest of the time (M6).
static QueueHandle_t s_sound_q;
static settings_t s_settings;

// Never blocks. Cuts off whatever is playing.
static void sound_play(const luca_sound_t *snd) {
  if (s_sound_q && s_settings.volume > 0) xQueueOverwrite(s_sound_q, &snd);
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
    float gain = 32000.0f * s_settings.volume * s_settings.volume / (VOLUME_MAX * VOLUME_MAX);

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

// One of three pat sounds, never the same twice in a row.
static void sound_play_pat(void) {
  static const luca_sound_t *const PATS[] = {&SND_PAT_A, &SND_PAT_B, &SND_PAT_C};
  static int last = 0;
  last = (last + 1 + rand() % 2) % 3;
  sound_play(PATS[last]);
}

static bool sound_init(void) {
  if (!audio_init()) return false;
  s_sound_q = xQueueCreate(1, sizeof(const luca_sound_t *));
  return s_sound_q && xTaskCreate(sound_task, "sound", 4096, NULL, 5, NULL) == pdPASS;
}

// ---------------------------------------------------------------------------
// JD9853 2.01" 240x296 panel init sequence (identical to firmware/hardware_test).
// Must stay at file scope: the compound literals below only get static
// storage duration here, not if nested inside a function body.
// ---------------------------------------------------------------------------
static const jd9853_lcd_init_cmd_t JD9853_PANEL_INIT[] = {
    {0xDF, (uint8_t[]){0x98, 0x53}, 2, 0},
    {0xDE, (uint8_t[]){0x00}, 1, 0},
    {0xB2, (uint8_t[]){0x25}, 1, 0},
    {0xB7, (uint8_t[]){0x00, 0x29, 0x00, 0x51}, 4, 0},
    {0xBB, (uint8_t[]){0x4F, 0x1A, 0x55, 0x73, 0x63, 0xF0}, 6, 0},
    {0xC0, (uint8_t[]){0x44, 0xA4}, 2, 0},
    {0xC1, (uint8_t[]){0x12}, 1, 0},
    {0xC3, (uint8_t[]){0x7D, 0x07, 0x14, 0x06, 0xC8, 0x71, 0x6C, 0x77}, 8, 0},
    {0xC4, (uint8_t[]){0x00, 0x00, 0x94, 0x79, 0x25, 0x0A, 0x16, 0x79, 0x25, 0x0A, 0x16, 0x82}, 12, 0},
    {0xC8, (uint8_t[]){0x3F, 0x34, 0x2D, 0x26, 0x2B, 0x2B, 0x25, 0x24, 0x23, 0x22, 0x20, 0x17, 0x14, 0x0E, 0x06, 0x00,
                       0x3F, 0x34, 0x2D, 0x26, 0x2B, 0x2B, 0x25, 0x24, 0x23, 0x22, 0x20, 0x17, 0x14, 0x0E, 0x06, 0x00}, 32, 0},
    {0xD0, (uint8_t[]){0x04, 0x06, 0x6B, 0x0F, 0x00}, 5, 0},
    {0xD7, (uint8_t[]){0x00, 0x30}, 2, 0},
    {0xE6, (uint8_t[]){0x10}, 1, 0},
    {0xDE, (uint8_t[]){0x01}, 1, 0},
    {0xB7, (uint8_t[]){0x03, 0x13, 0xEF, 0x35, 0x35}, 5, 0},
    {0xC1, (uint8_t[]){0x14, 0x15, 0xC0}, 3, 0},
    {0xC2, (uint8_t[]){0x06, 0x3A}, 2, 0},
    {0xC4, (uint8_t[]){0x72, 0x12}, 2, 0},
    {0xBE, (uint8_t[]){0x00}, 1, 0},
    {0xDE, (uint8_t[]){0x00}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x3A, (uint8_t[]){0x05}, 1, 0},                    // RGB565
    {0x2A, (uint8_t[]){0x00, 0x00, 0x00, 0xEF}, 4, 0},  // CASET 0..239
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0x27}, 4, 0},  // RASET 0..295
    {0x11, (uint8_t[]){0x00}, 0, 120},                  // sleep out
    {0x29, (uint8_t[]){0x00}, 0, 10},                   // display on
};

// ---------------------------------------------------------------------------
// Display (esp_lcd + JD9853, DMA) — identical bring-up to firmware/hardware_test.
// ---------------------------------------------------------------------------

// The backlight is dimmed by PWM at 20kHz, above hearing and any visible
// flicker. The slider maps to the square of the light, so equal moves look
// like equal steps, and its bottom end is still readable (M7).
#define BL_DUTY_BITS 11
#define BL_DUTY_MIN 0.04f

static void backlight_init(void) {
  ledc_timer_config_t timer = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = BL_DUTY_BITS,
                               .timer_num = LEDC_TIMER_0, .freq_hz = 20000, .clk_cfg = LEDC_AUTO_CLK};
  ESP_ERROR_CHECK(ledc_timer_config(&timer));
  ledc_channel_config_t ch = {.gpio_num = PIN_LCD_BL, .speed_mode = LEDC_LOW_SPEED_MODE,
                              .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0};
  ESP_ERROR_CHECK(ledc_channel_config(&ch));  // off until the first frame is drawn
}
// `dim` (0..1) is how far night has fallen.
static void backlight_set(int brightness, float dim) {
  float k = (float)brightness / BRIGHTNESS_MAX;
  float duty = (BL_DUTY_MIN + (1.0f - BL_DUTY_MIN) * k * k) * (1.0f - 0.72f * dim);
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (uint32_t)(duty * (1 << BL_DUTY_BITS)));
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static void display_init(void) {
  backlight_init();

  spi_bus_config_t bus = JD9853_PANEL_BUS_SPI_CONFIG(PIN_LCD_SCLK, PIN_LCD_MOSI, LCD_PANEL_H_RES * 40 * 2);
  // NOTE: this panel's MADCTL "MV" (row/column swap) bit does not actually
  // transpose the display — only MX/MY (mirror) have a visible effect here.
  // So rotation is done in software (see app_main()'s flags.sw_rotate +
  // lv_display_set_rotation()), not via esp_lcd_panel_swap_xy()/mirror().
  ESP_ERROR_CHECK(spi_bus_initialize(LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO));

  esp_lcd_panel_io_spi_config_t io_cfg = JD9853_PANEL_IO_SPI_CONFIG(PIN_LCD_CS, PIN_LCD_DC, NULL, NULL);
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_HOST, &io_cfg, &s_io));

  jd9853_vendor_config_t vendor = {.init_cmds = JD9853_PANEL_INIT,
                                   .init_cmds_size = sizeof(JD9853_PANEL_INIT) / sizeof(JD9853_PANEL_INIT[0])};
  esp_lcd_panel_dev_config_t panel_cfg = {
      .reset_gpio_num = PIN_LCD_RST,
      // The board notes say BGR, but on this unit that swaps red and blue.
      .rgb_endian = LCD_RGB_ENDIAN_RGB,
      .bits_per_pixel = 16,
      .vendor_config = &vendor};
  ESP_ERROR_CHECK(esp_lcd_new_panel_jd9853(s_io, &panel_cfg, &s_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));
}

// Luca's whole face: a dark ground and two eyes, close together. There is no
// head, ears, chin, nose or mouth — the PRD describes Luca as "a pair of
// animated eyes", and Deskimon (what v1 matches) as "two eyes, a handful of
// moods, three inputs and one settings screen… no mouth, text or
// notifications on its face". The cartoon head this was forked with came
// from the SDK's generic animated-face example, not from Luca.
static void face_create(void) {
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(COLOR_BG), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  int lx, ly, rx, ry;
  face_xy(-EYE_SOCKET_U, 0, &lx, &ly);
  face_xy(EYE_SOCKET_U, 0, &rx, &ry);
  eye_create(&s_ghost_l, scr, lx, ly, +1.0f, s_ghost_buf_l, GHOST_W, GHOST_H);
  eye_create(&s_ghost_r, scr, rx, ry, -1.0f, s_ghost_buf_r, GHOST_W, GHOST_H);
  eye_set_color(&s_ghost_l, COLOR_TRACK);
  eye_set_color(&s_ghost_r, COLOR_TRACK);
  eye_show(&s_ghost_l, false);
  eye_show(&s_ghost_r, false);
  eye_create(&s_eye_l, scr, lx, ly, +1.0f, s_eye_buf_l, EYE_CANVAS_W, EYE_CANVAS_H);
  eye_create(&s_eye_r, scr, rx, ry, -1.0f, s_eye_buf_r, EYE_CANVAS_W, EYE_CANVAS_H);
  zzz_create(scr, FACE_CX, FACE_CY);
  ui_create(scr);
}

// ---------------------------------------------------------------------------
// Main — bring up the board, then each frame: read touch and motion, pass
// them to the mood player as pats and shakes, and draw the pose it returns.
// ---------------------------------------------------------------------------

// Frames LVGL actually drew, as opposed to how often the loop below ran.
static volatile uint32_t s_rendered;
static void on_render_ready(lv_event_t *e) {
  (void)e;
  s_rendered++;
}

static void react_to_pat(uint32_t now_ms) {
  mood_t was = mood_player_pat(&s_mood, now_ms);
  if (was == MOOD_ASLEEP) sound_play(&SND_WAKE);
  else if (was == MOOD_SAD) sound_play(&SND_COMFORT);
  else sound_play_pat();
  ESP_LOGI(TAG, "pat");
}
static void react_to_shake(uint32_t now_ms) {
  mood_player_shake(&s_mood, now_ms);
  sound_play(&SND_DIZZY);
  ESP_LOGI(TAG, "shake");
}


// ---------------------------------------------------------------------------
// What's on screen: the alert over settings over the page (the face, or one
// swiped to beside it)
// ---------------------------------------------------------------------------
typedef enum { PAGE_DICE = 0, PAGE_FACE, PAGE_CLOCK, PAGE_TIMER, PAGE_COUNT } page_t;  // left to right

static page_t s_page = PAGE_FACE;
static int s_dice[2];           // what they landed on; 0: not rolled yet
static uint32_t s_dice_t0_ms;   // when they were last rolled
static focus_timer_t s_timer;
static bool s_edit_break;            // the ready page is setting the break's length
static timer_phase_t s_alert;        // which phase ended; TIMER_READY: no alert
static uint32_t s_alert_t0_ms;
static set_page_t s_set_page = SET_NONE;  // SET_NONE: settings are closed
static uint32_t s_settings_used_ms;       // last touch or button while open

typedef enum { VIEW_DICE, VIEW_FACE, VIEW_CLOCK, VIEW_TIMER, VIEW_SETTINGS, VIEW_THEME, VIEW_ALERT } view_t;

static view_t current_view(void) {
  if (s_alert) return VIEW_ALERT;
  if (s_set_page == SET_THEME) return VIEW_THEME;
  if (s_set_page != SET_NONE) return VIEW_SETTINGS;
  if (s_page == PAGE_DICE) return VIEW_DICE;
  if (s_page == PAGE_CLOCK) return VIEW_CLOCK;
  return s_page == PAGE_TIMER ? VIEW_TIMER : VIEW_FACE;
}

static bool charging(void) { return gpio_get_level(PIN_CHARGE_DET) == 0; }

static float timer_left(uint32_t now_ms) {  // 0..1
  return s_timer.total_ms ? (float)focus_timer_left_ms(&s_timer, now_ms) / s_timer.total_ms : 0.0f;
}

// One frame of whatever is showing. LVGL lock held.
static void draw_view(uint32_t now_ms) {
  const view_t view = current_view();
  face_params_t f = s_mood.current;
  if (view == VIEW_THEME) f = mood_player_idle(&s_mood, now_ms);
  if (view == VIEW_ALERT) f = alert_pose((now_ms - s_alert_t0_ms) % ALERT_CYCLE_MS);
  if (view == VIEW_TIMER) {
    float fill = 1.0f - timer_left(now_ms);  // a break fills them back up
    if (s_timer.phase == TIMER_FOCUS) fill = timer_left(now_ms);
    if (s_timer.phase == TIMER_READY) fill = s_edit_break ? 0.0f : 1.0f;
    face_params_t empty = timer_pose(now_ms, 1.0f);
    eye_set_params(&s_ghost_l, &empty.l);
    eye_set_params(&s_ghost_r, &empty.r);
    f = timer_pose(now_ms, fill);

    const bool is_break = s_timer.phase == TIMER_READY ? s_edit_break : s_timer.phase == TIMER_BREAK;
    if (s_timer.phase == TIMER_READY) {
      ui_timer_show(TIMER_UI_READY, is_break, is_break ? s_settings.break_min : s_settings.focus_min);
    } else {
      int secs = (focus_timer_left_ms(&s_timer, now_ms) + 999) / 1000;
      ui_timer_show(s_timer.paused ? TIMER_UI_PAUSED : TIMER_UI_RUNNING, is_break, secs);
    }
  }
  if (view == VIEW_CLOCK || s_set_page == SET_TIME || s_set_page == SET_DATE) {
    struct tm t = clock_now();
    if (view == VIEW_CLOCK) ui_clock_show(&t, clock_is_set());
    else ui_time_set(&t);
  }
  if (s_set_page == SET_WIFI) {
    wifi_time_status_t w = wifi_time_status();
    ui_wifi_set(&w);
  }
  if (view == VIEW_DICE) {
    const uint32_t age = now_ms - s_dice_t0_ms;
    die_t a = dice_pose(0, now_ms, age, s_dice[0]), b = dice_pose(1, now_ms, age, s_dice[1]);
    eye_set_die(&s_eye_l, &a);
    eye_set_die(&s_eye_r, &b);
    ui_dice_show(!s_dice[0] ? DICE_UI_WAITING : (age < DICE_ROLL_MS ? DICE_UI_ROLLING : DICE_UI_LANDED),
                 s_dice[0] + s_dice[1]);
  } else if (view != VIEW_SETTINGS) {
    eye_set_params(&s_eye_l, &f.l);
    eye_set_params(&s_eye_r, &f.r);
  }
  zzz_update(now_ms, view == VIEW_FACE ? f.zzz : 0.0f);
  ui_face_bar(view == VIEW_FACE && s_timer.phase != TIMER_READY ? timer_left(now_ms) : -1.0f);
}

// Rearranges the screen after the view changes.
static void show_view(uint32_t now_ms) {
  static const struct { int u, cy; float scale; bool eyes; } PLACE[] = {
      [VIEW_DICE] = {54, 98, EYE_SCALE, true},
      [VIEW_FACE] = {EYE_SOCKET_U, FACE_CY, EYE_SCALE, true},
      [VIEW_CLOCK] = {22, 54, 0.85f, true},
      [VIEW_TIMER] = {EYE_SOCKET_U, 94, EYE_SCALE, true},
      [VIEW_SETTINGS] = {EYE_SOCKET_U, FACE_CY, EYE_SCALE, false},
      [VIEW_THEME] = {47, 98, EYE_SCALE * 0.9f, true},
      [VIEW_ALERT] = {54, 98, EYE_SCALE, true},
  };
  const view_t view = current_view();
  gesture_consume(&s_gesture);  // a finger already down belongs to the screen it landed on
  if (!lvgl_port_lock(0)) return;
  const int u = PLACE[view].u, cy = PLACE[view].cy;
  draw_view(now_ms);
  eye_place(&s_eye_l, FACE_CX - u, cy, PLACE[view].scale);
  eye_place(&s_eye_r, FACE_CX + u, cy, PLACE[view].scale);
  eye_show(&s_eye_l, PLACE[view].eyes);
  eye_show(&s_eye_r, PLACE[view].eyes);
  if (view == VIEW_TIMER) {
    eye_place(&s_ghost_l, FACE_CX - u, cy, PLACE[view].scale);
    eye_place(&s_ghost_r, FACE_CX + u, cy, PLACE[view].scale);
  } else {
    ui_timer_show(TIMER_UI_NONE, false, 0);
  }
  eye_show(&s_ghost_l, view == VIEW_TIMER);
  eye_show(&s_ghost_r, view == VIEW_TIMER);
  if (view != VIEW_CLOCK) ui_clock_show(NULL, false);
  if (view != VIEW_DICE) ui_dice_show(DICE_UI_NONE, 0);
  ui_message_show(!s_alert ? NULL : (s_alert == TIMER_FOCUS ? "Time for a break" : "Break is over"));
  ui_settings_show(s_alert ? SET_NONE : s_set_page, &s_settings, charging());
  lvgl_port_unlock();
}

static void go_to_page(page_t page, uint32_t now_ms) {
  s_page = page;
  ESP_LOGI(TAG, "page %d", page);
  show_view(now_ms);
}

// ---------------------------------------------------------------------------
// Settings pages and volume
// ---------------------------------------------------------------------------
#define SETTINGS_IDLE_MS 15000
#define VOLUME_SHOW_MS 1500

static bool s_volume_shown;
static uint32_t s_volume_shown_ms;

static bool settings_are_open(void) { return s_set_page != SET_NONE; }

// LVGL lock held.
static void apply_theme(void) {
  const theme_t *t = &THEMES[s_settings.theme];
  mood_player_set_shape(t->w, t->h, t->n);
  eye_set_color(&s_eye_l, t->eye);
  eye_set_color(&s_eye_r, t->eye);
  zzz_set_color(t->eye);
  ui_set_theme(s_settings.theme);
}

static void apply_mood(uint32_t now_ms) {
  if (s_settings.mood == 0) mood_player_auto(&s_mood, now_ms);
  else mood_player_choose(&s_mood, (mood_t)(s_settings.mood - 1), now_ms);
}

// Shows a settings page, or closes settings with SET_NONE.
static void settings_go(set_page_t page, uint32_t now_ms) {
  if (s_set_page == SET_WIFI && page != SET_WIFI) wifi_time_stop_setup();
  s_set_page = page;
  s_settings_used_ms = now_ms;
  ESP_LOGI(TAG, "settings page %d", page);
  show_view(now_ms);
}

static void settings_refresh(void) {
  if (lvgl_port_lock(0)) {
    apply_theme();
    ui_settings_show(s_set_page, &s_settings, charging());
    lvgl_port_unlock();
  }
}

static void set_brightness(int brightness, uint32_t now_ms) {
  s_settings_used_ms = now_ms;
  if (brightness == s_settings.brightness) return;
  s_settings.brightness = (uint8_t)brightness;
  backlight_set(brightness, 0);
  if (lvgl_port_lock(0)) {
    ui_brightness_set(brightness);
    lvgl_port_unlock();
  }
}

// One frame of an open settings page.
#define REPEAT_AFTER_MS 450  // of holding an arrow
#define REPEAT_EVERY_MS 120

static void settings_touch(bool touched, int x, gesture_type_t g, uint32_t now_ms) {
  static uint32_t repeat_ms;  // when a held arrow steps again; 0 if none is held
  static bool dragging, was_charging;
  if (touched) s_settings_used_ms = now_ms;

  // Only a touch that lands on the slider moves it, so swipes still work.
  if (s_set_page == SET_BRIGHTNESS && touched && s_gesture.press_ms == now_ms && ui_on_slider(s_gesture.press_y)) {
    dragging = true;
    gesture_consume(&s_gesture);
    g = GESTURE_NONE;
  }
  if (dragging && touched && s_set_page == SET_BRIGHTNESS) {
    set_brightness(ui_brightness_at(x), now_ms);
  } else if (dragging) {
    dragging = false;
    sound_play(&SND_TAP);
  }

  if (g == GESTURE_SWIPE_UP && s_set_page < SET_COUNT - 1) {
    settings_go(s_set_page + 1, now_ms);
  } else if (g == GESTURE_SWIPE_DOWN && s_set_page > 0) {
    settings_go(s_set_page - 1, now_ms);
  } else if (s_set_page == SET_THEME && (g == GESTURE_SWIPE_LEFT || g == GESTURE_SWIPE_RIGHT)) {
    s_settings.theme = (s_settings.theme + (g == GESTURE_SWIPE_LEFT ? 1 : THEME_COUNT - 1)) % THEME_COUNT;
    settings_refresh();
    sound_play(&SND_TAP);
  } else if (s_set_page == SET_MOOD && g == GESTURE_TAP) {
    int mood = ui_mood_at(s_gesture.press_x, s_gesture.press_y);
    if (mood >= 0) {
      s_settings.mood = (uint8_t)mood;
      apply_mood(now_ms);
      settings_refresh();
      sound_play(&SND_TAP);
    }
  }

  if (s_set_page == SET_TIME || s_set_page == SET_DATE) {
    if (!touched) repeat_ms = 0;
    bool step = g == GESTURE_TAP;
    if (step && touched) repeat_ms = now_ms + REPEAT_AFTER_MS;
    if (repeat_ms && now_ms >= repeat_ms) {
      step = true;
      repeat_ms = now_ms + REPEAT_EVERY_MS;
    }
    if (step) {
      clock_adjust(ui_time_field_at(s_set_page, s_gesture.press_x), s_gesture.press_y < 120 ? 1 : -1);
      sound_play(&SND_TAP);
    }
  }

  if (s_set_page == SET_WIFI) {
    wifi_time_state_t w = wifi_time_status().state;
    if (w == WIFI_TIME_SETUP || w == WIFI_TIME_JOINING) {
      s_settings_used_ms = now_ms;  // busy with a phone: stay open
      mood_player_stay_awake(&s_mood, now_ms);
    } else if (g == GESTURE_TAP) {
      wifi_time_start_setup();
      sound_play(&SND_TAP);
    }
  }

  if (charging() != was_charging) {
    was_charging = !was_charging;
    settings_refresh();
  }
  if (!touched && now_ms - s_settings_used_ms >= SETTINGS_IDLE_MS) settings_go(SET_NONE, now_ms);
}

static void change_volume(int step, uint32_t now_ms) {
  int v = s_settings.volume + step;
  if (v >= 0 && v <= VOLUME_MAX) s_settings.volume = (uint8_t)v;
  s_volume_shown = true;
  s_volume_shown_ms = now_ms;
  mood_player_stay_awake(&s_mood, now_ms);
  s_settings_used_ms = now_ms;
  if (lvgl_port_lock(0)) {
    ui_volume_show(s_settings.volume);
    lvgl_port_unlock();
  }
  sound_play(&SND_TAP);
  ESP_LOGI(TAG, "volume %d", s_settings.volume);
}

// ---------------------------------------------------------------------------
// Focus timer and alert (S2, S3)
// ---------------------------------------------------------------------------
#define ALERT_MAX_MS 60000

static void timer_start(timer_phase_t phase, uint32_t now_ms) {
  int minutes = phase == TIMER_FOCUS ? s_settings.focus_min : s_settings.break_min;
  focus_timer_start(&s_timer, phase, minutes * 60000, now_ms);
  sound_play(&SND_FOCUS_START);
  ESP_LOGI(TAG, "timer: %s, %d min", phase == TIMER_FOCUS ? "focus" : "break", minutes);
}

static void timer_gesture(gesture_type_t g, uint32_t now_ms) {
  const int x = s_gesture.press_x;
  const bool ready = s_timer.phase == TIMER_READY;
  if (ready && (g == GESTURE_SWIPE_UP || g == GESTURE_SWIPE_DOWN)) {
    s_edit_break = !s_edit_break;
    sound_play(&SND_TAP);
  } else if (g != GESTURE_TAP) {
    return;
  } else if (ready && (x < 80 || x > 216)) {
    int dir = x < 80 ? -1 : 1;
    int step = s_edit_break ? 1 : FOCUS_STEP_MIN, max = s_edit_break ? BREAK_MAX_MIN : FOCUS_MAX_MIN;
    uint8_t *minutes = s_edit_break ? &s_settings.break_min : &s_settings.focus_min;
    int v = *minutes + dir * step;
    if (v >= step && v <= max) *minutes = (uint8_t)v;
    sound_play(&SND_TAP);
  } else if (ready) {
    timer_start(s_edit_break ? TIMER_BREAK : TIMER_FOCUS, now_ms);
  } else if (s_timer.paused && x < 80) {
    focus_timer_reset(&s_timer);
    sound_play(&SND_TAP);
  } else {
    focus_timer_toggle(&s_timer, now_ms);
    sound_play(s_timer.paused ? &SND_PAUSE : &SND_RESUME);
  }
}

static void alert_end(page_t page, uint32_t now_ms) {
  s_alert = TIMER_READY;
  s_edit_break = false;
  mood_player_stay_awake(&s_mood, now_ms);
  go_to_page(page, now_ms);
}

// A touch, a swipe or a shake. Focus is followed by its break; a break by
// the face, pleased to see you.
static void alert_answer(uint32_t now_ms) {
  if (s_alert == TIMER_FOCUS) {
    timer_start(TIMER_BREAK, now_ms);
    alert_end(PAGE_TIMER, now_ms);
  } else {
    mood_player_pat(&s_mood, now_ms);
    alert_end(PAGE_FACE, now_ms);
    sound_play_pat();
  }
}

static void timer_tick(uint32_t now_ms) {
  static uint32_t cycle;
  timer_phase_t ended = focus_timer_poll(&s_timer, now_ms);
  if (ended) {
    ESP_LOGI(TAG, "timer: %s over", ended == TIMER_FOCUS ? "focus" : "break");
    s_alert = ended;
    s_alert_t0_ms = now_ms;
    wifi_time_stop_setup();
    s_set_page = SET_NONE;
    cycle = UINT32_MAX;
    show_view(now_ms);
  }
  if (focus_timer_running(&s_timer) || s_page == PAGE_CLOCK) mood_player_stay_awake(&s_mood, now_ms);
  if (!s_alert) return;

  if (now_ms - s_alert_t0_ms >= ALERT_MAX_MS) {
    alert_end(PAGE_FACE, now_ms);
  } else if ((now_ms - s_alert_t0_ms) / ALERT_CYCLE_MS != cycle) {
    cycle = (now_ms - s_alert_t0_ms) / ALERT_CYCLE_MS;
    sound_play(s_alert == TIMER_FOCUS ? &SND_TIME_IS_UP : &SND_BREAK_OVER);
  }
}

// ---------------------------------------------------------------------------
// Dice and night (S8, S5)
// ---------------------------------------------------------------------------
static void roll_dice(uint32_t now_ms) {
  for (int i = 0; i < 2; i++) s_dice[i] = 1 + (int)(esp_random() % 6);
  s_dice_t0_ms = now_ms;
  mood_player_stay_awake(&s_mood, now_ms);
  sound_play(&SND_DICE);
  ESP_LOGI(TAG, "dice %d %d", s_dice[0], s_dice[1]);
}

static bool s_night;

// Once Luca has fallen asleep from being left alone, the light fades over 3s;
// anything that wakes it brings the light straight back.
static void night_tick(uint32_t now_ms) {
  static uint32_t t0;
  static float was;
  const bool night =
      current_view() == VIEW_FACE && s_mood.playing == MOOD_ASLEEP && mood_player_left_alone(&s_mood, now_ms);
  if (night != s_night) {
    s_night = night;
    t0 = now_ms;
    ESP_LOGI(TAG, "night %d", night);
  }
  const float dim = night ? anim_go((float)(now_ms - t0), 0, 3000) : 0.0f;
  if (dim != was) backlight_set(s_settings.brightness, dim);
  was = dim;
}

static void buttons_init(void) {
  gpio_config_t vol = {.pin_bit_mask = (1ULL << PIN_VOLUME_DOWN) | (1ULL << PIN_VOLUME_UP),
                       .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
  gpio_config(&vol);
  gpio_config_t pwr = {.pin_bit_mask = (1ULL << PIN_POWER_KEY), .mode = GPIO_MODE_INPUT};
  gpio_config(&pwr);
  gpio_config_t chg = {.pin_bit_mask = (1ULL << PIN_CHARGE_DET), .mode = GPIO_MODE_INPUT,
                       .pull_up_en = GPIO_PULLUP_ENABLE};
  gpio_config(&chg);
}

// Polled once a frame, which is also all the debouncing these need.
static void buttons_poll(bool touched, uint32_t now_ms) {
  static power_button_t power;
  static bool was_up = true, was_down = true;  // ignore anything held at boot
  // In case the touch chip does share the pin, a finger on the screen (or
  // just lifted) never counts as the button.
  static uint32_t touched_ms;
  if (touched) touched_ms = now_ms;
  bool near_touch = touched_ms && now_ms - touched_ms < 300;
  if (power_button_poll(&power, gpio_get_level(PIN_POWER_KEY) == 1, now_ms) && !near_touch) {
    const bool was_night = s_night;
    mood_player_stay_awake(&s_mood, now_ms);
    if (was_night) react_to_pat(now_ms);  // just wakes it
    else if (s_alert) alert_end(PAGE_FACE, now_ms);  // enough: no break, no fuss
    else settings_go(settings_are_open() ? SET_NONE : SET_BRIGHTNESS, now_ms);
  }
  bool up = gpio_get_level(PIN_VOLUME_UP) == 0, down = gpio_get_level(PIN_VOLUME_DOWN) == 0;
  if (up && !was_up) change_volume(+1, now_ms);
  if (down && !was_down) change_volume(-1, now_ms);
  was_up = up;
  was_down = down;
}

void app_main(void) {
  ESP_LOGI(TAG, "Cheeko Gotchi Luca / JD9853 240x296");

  esp_err_t nerr = nvs_flash_init();
  if (nerr == ESP_ERR_NVS_NO_FREE_PAGES || nerr == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }

  gpio_config_t off = {.pin_bit_mask = (1ULL << PIN_POWER_OFF), .mode = GPIO_MODE_OUTPUT};
  gpio_config(&off);
  gpio_set_level(PIN_POWER_OFF, 0);  // stay on

  s_settings = settings_load();
  buttons_init();
  i2c_init();
  display_init();

  lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
  port_cfg.task_priority = 4;
  port_cfg.task_stack = 6144;
#if CONFIG_SOC_CPU_CORES_NUM > 1
  port_cfg.task_affinity = 1;
#endif
  ESP_ERROR_CHECK(lvgl_port_init(&port_cfg));

  // Created at the panel's native (portrait) resolution with no HW rotation
  // (this panel's MADCTL MV bit doesn't work — see display_init()); rotation
  // to landscape is applied in software below via lv_display_set_rotation().
  lvgl_port_display_cfg_t disp_cfg = {
      .io_handle = s_io,
      .panel_handle = s_panel,
      .buffer_size = LCD_PANEL_H_RES * 20,
      .double_buffer = true,  // draw the next strip while the last one is sent
      .hres = LCD_PANEL_H_RES,
      .vres = LCD_PANEL_V_RES,
      .monochrome = false,
      .rotation = {.swap_xy = false, .mirror_x = false, .mirror_y = false},
      .color_format = LV_COLOR_FORMAT_RGB565,
      .flags = {.buff_dma = 1, .swap_bytes = 1, .sw_rotate = 1},
  };
  lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);

  uint32_t boot_ms = (uint32_t)(esp_timer_get_time() / 1000);
  srand(esp_random());  // a different sequence of moods every boot

  if (lvgl_port_lock(0)) {
    // LVGL then reports LCD_H_RES x LCD_V_RES (296x240), the landscape
    // canvas face_create() lays out in, with x running left-to-right and y
    // top-to-bottom as the device is actually viewed.
    //
    // ROTATION_90, not 270: on this panel 270 lands the picture 180° out
    // (lids close upward, sad's slant lands on the inner corners). The
    // demo this was forked from hit the same thing and pre-rotated its
    // artwork 180° to compensate; fixing the rotation itself instead keeps
    // LVGL's own axes usable for anything drawn later, text included.
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_90);
    // LVGL's default 33ms refresh is slower than our 30ms frames and would
    // drop some; check often and let the loop below set the pace.
    lv_timer_set_period(lv_display_get_refr_timer(disp), 10);
    lv_display_add_event_cb(disp, on_render_ready, LV_EVENT_RENDER_READY, NULL);
    face_create();
    apply_theme();
    mood_player_init(&s_mood, boot_ms);
    apply_mood(boot_ms);
    mood_player_tick(&s_mood, boot_ms);
    draw_view(boot_ms);
    lvgl_port_unlock();
  }
  vTaskDelay(pdMS_TO_TICKS(60));  // let the first frame reach the panel
  backlight_set(s_settings.brightness, 0);

  bool sound_ready = sound_init();
  s_accel_ready = accel_init();
  wifi_time_init();
  ESP_LOGI(TAG, "sound=%d accel=%d", sound_ready, s_accel_ready);

  int64_t prev_frame_us = esp_timer_get_time();
  int64_t work_acc_us = 0, period_acc_us = 0;
  int frames = 0;
  uint32_t last_report_ms = boot_ms, last_rendered = 0;

  while (1) {
    int64_t frame_start_us = esp_timer_get_time();
    uint32_t uptime_ms = (uint32_t)(frame_start_us / 1000);

    int rx = 0, ry = 0;
    bool touched = touch_read(&rx, &ry);
    buttons_poll(touched, uptime_ms);

    if (touched) mood_player_stay_awake(&s_mood, uptime_ms);
    timer_tick(uptime_ms);

    gesture_type_t g = gesture_poll(&s_gesture, touched, rx, ry, uptime_ms);
    // Always drained, so an old shake can't turn up later.
    const bool shaken = s_accel_ready && accel_poll_shake(uptime_ms);
    const view_t view = current_view();
    if (view == VIEW_ALERT) {
      if (g == GESTURE_TAP || g >= GESTURE_SWIPE_UP || shaken) alert_answer(uptime_ms);
    } else if (settings_are_open()) {
      settings_touch(touched, rx, g, uptime_ms);
    } else if (g == GESTURE_SWIPE_LEFT || g == GESTURE_SWIPE_RIGHT) {
      int page = (int)s_page + (g == GESTURE_SWIPE_LEFT ? 1 : -1);
      if (page >= 0 && page < PAGE_COUNT) go_to_page((page_t)page, uptime_ms);
    } else if (view == VIEW_TIMER) {
      timer_gesture(g, uptime_ms);
    } else if (view == VIEW_DICE) {
      if (shaken) roll_dice(uptime_ms);
    } else if (view == VIEW_CLOCK && !clock_is_set() && g == GESTURE_TAP) {
      settings_go(SET_TIME, uptime_ms);
    } else {
      if (g == GESTURE_PRESS) mood_player_press(&s_mood, uptime_ms);
      if (g == GESTURE_PRESS_CANCEL) mood_player_press_cancel(&s_mood);
      if (g == GESTURE_TAP) react_to_pat(uptime_ms);
      if (shaken) react_to_shake(uptime_ms);
    }
    // Left alone long enough to fall asleep: do it on the face.
    if (s_page != PAGE_FACE && mood_player_left_alone(&s_mood, uptime_ms)) go_to_page(PAGE_FACE, uptime_ms);

    if (s_volume_shown && uptime_ms - s_volume_shown_ms >= VOLUME_SHOW_MS && lvgl_port_lock(0)) {
      ui_volume_hide();
      s_volume_shown = false;
      lvgl_port_unlock();
    }
    settings_tick(&s_settings, uptime_ms);
    night_tick(uptime_ms);

#ifdef LUCA_SELFTEST
    static uint32_t roll_frames;
    if (current_view() == VIEW_DICE && uptime_ms - s_dice_t0_ms < DICE_ROLL_MS) {
      if (!roll_frames) roll_frames = s_rendered;
    } else if (roll_frames) {
      ESP_LOGI(TAG, "roll fps=%.1f", (s_rendered - roll_frames) * 1000.0f / (uptime_ms - s_dice_t0_ms));
      roll_frames = 0;
    }
    // Runs a 65s script of reactions and controls, to measure the frame rate
    // in each and check saving, without anyone touching the device.
    static uint32_t st_next = 4000, st_n = LUCA_SELFTEST == 2 ? 11 : (LUCA_SELFTEST > 2 ? LUCA_SELFTEST * 10 - 10 : 0);  // 2: timer, 3: clock, 4: Wi-Fi, 5: dice
    static int st_brightness = -1;  // put back afterwards
    if (st_brightness < 0) st_brightness = s_settings.brightness;
    if (uptime_ms >= st_next) {
      st_next += 4000;
      switch (st_n++) {
        case 0: react_to_pat(uptime_ms); break;
        case 1: react_to_shake(uptime_ms); break;
        case 2: change_volume(-1, uptime_ms); break;
        case 3: settings_go(SET_BRIGHTNESS, uptime_ms); break;
        case 5:
          settings_go(SET_THEME, uptime_ms);
          break;
        case 6:
          set_brightness(st_brightness, uptime_ms);
          change_volume(+1, uptime_ms);
          settings_go(SET_MOOD, uptime_ms);  // left alone from here: closes itself after 15s
          break;
        case 11:  // a 6s focus, seen on its page and then on the face
          go_to_page(PAGE_TIMER, uptime_ms);
          timer_start(TIMER_FOCUS, uptime_ms);
          s_timer.end_ms = uptime_ms + (s_timer.total_ms = 6000);
          break;
        case 12: go_to_page(PAGE_FACE, uptime_ms); break;
        case 14: alert_answer(uptime_ms); break;
        case 15: focus_timer_reset(&s_timer); break;
        case 20: go_to_page(PAGE_CLOCK, uptime_ms); break;
        case 21: settings_go(SET_TIME, uptime_ms); clock_adjust(CLOCK_MINUTE, 1); break;
        case 22: settings_go(SET_DATE, uptime_ms); clock_adjust(CLOCK_MONTH, -1); break;
        case 23: settings_go(SET_NONE, uptime_ms); react_to_pat(uptime_ms); break;
        case 24: react_to_shake(uptime_ms); break;
        case 40: go_to_page(PAGE_DICE, uptime_ms); break;
        case 41: case 42: case 43: roll_dice(uptime_ms); break;
        case 44: go_to_page(PAGE_FACE, uptime_ms); break;
        case 30: settings_go(SET_WIFI, uptime_ms); wifi_time_start_setup(); break;
        case 36: settings_go(SET_NONE, uptime_ms); break;
        default: break;
      }
    }
    if (st_n == 5 && s_set_page == SET_BRIGHTNESS) set_brightness((int)(uptime_ms / 20 % 100), uptime_ms);
#endif

    mood_player_tick(&s_mood, uptime_ms);
    if (lvgl_port_lock(0)) {
      draw_view(uptime_ms);
      lvgl_port_unlock();
    }

    // Pace to a steady frame period rather than sleeping a fixed amount on
    // top of however long the frame took, so the rate M11 asks for is the
    // rate we actually hold. Reported every 2s to check it on the device.
    int64_t work_us = esp_timer_get_time() - frame_start_us;
    work_acc_us += work_us;
    period_acc_us += frame_start_us - prev_frame_us;
    prev_frame_us = frame_start_us;
    frames++;
    if (uptime_ms - last_report_ms >= 2000 && frames > 0) {
      uint32_t rendered = s_rendered;
      ESP_LOGI(TAG, "fps=%.1f loop=%.1f work=%.1fms layer=%d mood=%d page=%d set=%d motion=%.0fmg",
               (rendered - last_rendered) * 1000000.0f / (float)period_acc_us, frames * 1000000.0f / (float)period_acc_us,
               work_acc_us / 1000.0f / frames, s_mood.shown_layer, s_mood.playing, s_page, s_set_page, s_shake.peak_mg);
      last_rendered = rendered;
      s_shake.peak_mg = 0;
      frames = 0;
      work_acc_us = 0;
      period_acc_us = 0;
      last_report_ms = uptime_ms;
    }

    int32_t delay_ms = FRAME_PERIOD_MS - (int32_t)(work_us / 1000);
    vTaskDelay(pdMS_TO_TICKS(delay_ms > 2 ? delay_ms : 2));
  }
}
