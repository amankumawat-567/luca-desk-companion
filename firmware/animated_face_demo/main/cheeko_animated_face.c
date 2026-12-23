// Cheeko Gotchi — animated face demo (ESP-IDF + LVGL).
//
// This is examples/animated_face/src/app.cc ported onto real hardware. The
// SDK app runtime (firmware/cheekoai_base) doesn't drive the display yet, so
// this talks to the board directly, reusing the exact bring-up proven by
// firmware/hardware_test (JD9853 panel via esp_lcd + LVGL, CST810 touch over
// I2C, ES8311 speaker over I2S). The DrawFace()/OnTick()/OnTouch() behavior
// mirrors the SDK example 1:1 — same shapes, same timings, same colors.
//
// Target board: Cheeko Gotchi v1.2 (ESP32-S3).

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/spi_master.h"
#include "esp_lcd_jd9853.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "nvs_flash.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const char *TAG = "cheeko-animated-face";

// ---------------------------------------------------------------------------
// Pin map — Cheeko Gotchi v1.2 (same board as firmware/hardware_test)
// ---------------------------------------------------------------------------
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

#define CST810_ADDR 0x15
#define ES8311_ADDR 0x18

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

// Face palette — matches sdk/include/cheeko.h's Color constants / app.cc literals.
#define COLOR_BG 0x101820
#define COLOR_AMBER 0xffd166
#define COLOR_WHITE 0xffffff
#define COLOR_BLACK 0x000000
#define COLOR_CHIN 0xfff4cf
#define COLOR_INK 0xf5f8fb

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

// ---------------------------------------------------------------------------
// JD9853 2.01" 240x296 panel init sequence (identical to firmware/hardware_test).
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
// State
// ---------------------------------------------------------------------------
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_dev_cst810, s_dev_es8311;
static i2s_chan_handle_t s_tx_chan;
static bool s_audio_ready;
static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;

// LVGL objects for the two drawable face states (created once, toggled by flag).
static lv_obj_t *eye_l_pupil, *eye_l_hi, *eye_r_pupil, *eye_r_hi;  // open eyes
static lv_obj_t *eye_l_line, *eye_r_line;                          // blink eyes
static lv_obj_t *mouth_circle, *mouth_fill;                        // open mouth
static lv_obj_t *mouth_line_l, *mouth_line_r;                      // closed mouth (smile)
static lv_obj_t *status_label;

static bool s_talking = false;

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
}
static bool touch_read(int *x, int *y) {
  uint8_t d[5] = {0};
  if (!i2c_read_regs(s_dev_cst810, 0x02, d, sizeof(d))) return false;
  if ((d[0] & 0x0f) == 0) return false;
  *x = ((d[1] & 0x0f) << 8) | d[2];
  *y = ((d[3] & 0x0f) << 8) | d[4];
  return true;
}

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
static void play_tone(float freq, int ms, int amp) {
  if (!s_audio_ready) return;
  int16_t buf[64 * 2];
  size_t w = 0;
  int total = (AUDIO_SAMPLE_RATE * ms) / 1000;
  for (int f = 0; f < total; f += 64) {
    int n = imin(64, total - f);
    for (int i = 0; i < n; ++i) {
      float t = (float)(f + i) / AUDIO_SAMPLE_RATE;
      float env = 1.0f - ((float)(f + i) / imax(1, total));
      int16_t v = (int16_t)(sinf(2.0f * (float)M_PI * freq * t) * env * amp);
      buf[i * 2] = v; buf[i * 2 + 1] = v;
    }
    i2s_channel_write(s_tx_chan, buf, n * 2 * sizeof(int16_t), &w, portMAX_DELAY);
  }
}

// ---------------------------------------------------------------------------
// Display (esp_lcd + JD9853, DMA) — identical bring-up to firmware/hardware_test.
// ---------------------------------------------------------------------------
static void display_init(void) {
  gpio_config_t bl = {.pin_bit_mask = (1ULL << PIN_LCD_BL), .mode = GPIO_MODE_OUTPUT};
  gpio_config(&bl);
  gpio_set_level(PIN_LCD_BL, 0);  // keep backlight off until first frame is drawn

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
      .rgb_endian = LCD_RGB_ENDIAN_BGR,
      .bits_per_pixel = 16,
      .vendor_config = &vendor};
  ESP_ERROR_CHECK(esp_lcd_new_panel_jd9853(s_io, &panel_cfg, &s_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));
}

// ---------------------------------------------------------------------------
// Face drawing helpers — direct LVGL translation of examples/animated_face's
// Display primitives (FillCircle / Line / FillRect / CenterText).
// ---------------------------------------------------------------------------
static lv_obj_t *mk_circle(lv_obj_t *parent, int cx, int cy, int r, uint32_t rgb) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(o, r * 2, r * 2);
  lv_obj_set_pos(o, cx - r, cy - r);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(rgb), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  return o;
}
static lv_obj_t *mk_rect(lv_obj_t *parent, int x, int y, int w, int h, uint32_t rgb) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(o, w, h);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_style_bg_color(o, lv_color_hex(rgb), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  return o;
}
static lv_obj_t *mk_line(lv_obj_t *parent, int x1, int y1, int x2, int y2, uint32_t rgb) {
  static lv_point_precise_t pts[4][2];
  static int next = 0;
  lv_point_precise_t *p = pts[next++ % 4];
  p[0].x = x1; p[0].y = y1;
  p[1].x = x2; p[1].y = y2;
  lv_obj_t *o = lv_line_create(parent);
  lv_obj_remove_style_all(o);
  lv_line_set_points(o, p, 2);
  lv_obj_set_style_line_width(o, 4, 0);
  lv_obj_set_style_line_color(o, lv_color_hex(rgb), 0);
  lv_obj_set_style_line_rounded(o, true, 0);
  return o;
}

// Builds the static (never-changing) part of the face and the two toggleable
// variants for eyes/mouth. Mirrors AnimatedFaceApp::DrawFace() in paint order.
//
// Coordinates below are examples/animated_face's original portrait layout
// (designed for a 240x296 canvas), rotated 90° left (CCW) into this 296x240
// landscape canvas via (x,y) -> (y, 239-x), and then rotated an additional
// 180°, (x,y) -> (296-x, 240-y), to compensate for LV_DISPLAY_ROTATION_270
// landing the whole picture flipped on this panel (empirically: the first
// on-device flash came out face-right/text-upside-down-on-the-left instead
// of face-left/text-right, i.e. exactly a 180° flip of this layout).
static void face_create(void) {
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(COLOR_BG), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  mk_circle(scr, 176, 121, 78, COLOR_AMBER);   // head            (was 120,120)
  mk_circle(scr, 186, 87, 38, COLOR_WHITE);    // left ear        (was 86,110)
  mk_circle(scr, 186, 155, 38, COLOR_WHITE);   // right ear       (was 154,110)
  mk_circle(scr, 132, 121, 46, COLOR_CHIN);    // lower face/chin (was 120,164)

  // Open eyes: black pupil + white highlight.
  eye_l_pupil = mk_circle(scr, 188, 87, 10, COLOR_BLACK);   // was 86,108
  eye_r_pupil = mk_circle(scr, 188, 155, 10, COLOR_BLACK);  // was 154,108
  eye_l_hi = mk_circle(scr, 192, 91, 3, COLOR_WHITE);       // was 90,104
  eye_r_hi = mk_circle(scr, 192, 159, 3, COLOR_WHITE);      // was 158,104
  // Blink eyes: closed lines, hidden until a blink frame.
  eye_l_line = mk_line(scr, 188, 75, 188, 99, COLOR_BLACK);    // was (74,108)-(98,108)
  eye_r_line = mk_line(scr, 188, 143, 188, 167, COLOR_BLACK);  // was (142,108)-(166,108)
  lv_obj_add_flag(eye_l_line, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(eye_r_line, LV_OBJ_FLAG_HIDDEN);

  mk_circle(scr, 150, 121, 7, COLOR_BLACK);  // nose  (was 120,146)

  // Closed mouth: smile made of two lines.
  mouth_line_l = mk_line(scr, 122, 107, 112, 121, COLOR_BLACK);  // was (106,174)-(120,184)
  mouth_line_r = mk_line(scr, 112, 121, 122, 135, COLOR_BLACK);  // was (120,184)-(134,174)
  // Open mouth: black oval + lighter inner fill. Hidden until talking.
  mouth_circle = mk_circle(scr, 120, 121, 14, COLOR_BLACK);  // was 120,176
  mouth_fill = mk_rect(scr, 120, 109, 10, 24, COLOR_CHIN);   // was rect(108,166,24,10)
  lv_obj_add_flag(mouth_circle, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(mouth_fill, LV_OBJ_FLAG_HIDDEN);

  // Status caption: placed beside the face in the open space the rotation
  // leaves on the left (was the right; see the 180°-compensation note above).
  status_label = lv_label_create(scr);
  lv_obj_set_style_text_color(status_label, lv_color_hex(COLOR_INK), 0);
  lv_label_set_text(status_label, "tap to talk");
  lv_obj_set_pos(status_label, 0, 112);
  lv_obj_set_width(status_label, 84);
  lv_obj_set_style_text_align(status_label, LV_TEXT_ALIGN_CENTER, 0);
}

// Applies one animation frame. Only touches LVGL state that actually changed,
// so this is cheap to call every loop iteration.
static void face_update(bool blink, bool mouth_open) {
  static bool prev_blink = false, prev_mouth_open = false, first = true;
  if (!first && blink == prev_blink && mouth_open == prev_mouth_open) return;
  first = false;
  prev_blink = blink;
  prev_mouth_open = mouth_open;

  if (blink) {
    lv_obj_clear_flag(eye_l_line, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(eye_r_line, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(eye_l_pupil, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(eye_r_pupil, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(eye_l_hi, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(eye_r_hi, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(eye_l_line, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(eye_r_line, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(eye_l_pupil, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(eye_r_pupil, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(eye_l_hi, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(eye_r_hi, LV_OBJ_FLAG_HIDDEN);
  }

  if (mouth_open) {
    lv_obj_clear_flag(mouth_circle, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(mouth_fill, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(mouth_line_l, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(mouth_line_r, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(mouth_circle, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(mouth_fill, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(mouth_line_l, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(mouth_line_r, LV_OBJ_FLAG_HIDDEN);
  }
}

static void status_set_talking(bool talking) {
  lv_label_set_text(status_label, talking ? "talking..." : "tap to talk");
}

// ---------------------------------------------------------------------------
// Main — bring up the board, then run the same tick/touch loop as
// AnimatedFaceApp::OnTick()/OnTouch() in examples/animated_face/src/app.cc.
// ---------------------------------------------------------------------------
void app_main(void) {
  ESP_LOGI(TAG, "Cheeko Gotchi animated face demo / JD9853 240x296");

  esp_err_t nerr = nvs_flash_init();
  if (nerr == ESP_ERR_NVS_NO_FREE_PAGES || nerr == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase();
    nvs_flash_init();
  }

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
      .double_buffer = false,
      .hres = LCD_PANEL_H_RES,
      .vres = LCD_PANEL_V_RES,
      .monochrome = false,
      .rotation = {.swap_xy = false, .mirror_x = false, .mirror_y = false},
      .color_format = LV_COLOR_FORMAT_RGB565,
      .flags = {.buff_dma = 1, .swap_bytes = 1, .sw_rotate = 1},
  };
  lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
  gpio_set_level(PIN_LCD_BL, 1);  // backlight on

  if (lvgl_port_lock(0)) {
    // 90° left (CCW): LVGL then reports LCD_H_RES x LCD_V_RES (296x240),
    // matching the landscape coordinates face_create() lays out in.
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_270);
    face_create();
    face_update(/*blink=*/false, /*mouth_open=*/false);
    lvgl_port_unlock();
  }

  s_audio_ready = audio_init();
  ESP_LOGI(TAG, "audio=%d", s_audio_ready);

  bool was_touch = false;
  while (1) {
    uint32_t uptime_ms = (uint32_t)(esp_timer_get_time() / 1000);

    int rx, ry;
    bool touched = touch_read(&rx, &ry);
    if (touched && !was_touch) {
      s_talking = !s_talking;
      play_tone(s_talking ? 880.0f : 440.0f, 70, 7000);
      if (lvgl_port_lock(0)) {
        status_set_talking(s_talking);
        lvgl_port_unlock();
      }
    }
    was_touch = touched;

    bool blink = (uptime_ms % 3600) > 3440;
    bool mouth_open = s_talking && (((uptime_ms / 180) % 2) == 0);
    if (lvgl_port_lock(0)) {
      face_update(blink, mouth_open);
      lvgl_port_unlock();
    }

    vTaskDelay(pdMS_TO_TICKS(30));
  }
}
