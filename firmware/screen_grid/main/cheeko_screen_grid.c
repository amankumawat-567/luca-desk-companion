// Cheeko Gotchi — screen grid / orientation reference (ESP-IDF + LVGL).
//
// Draws a labeled coordinate grid, four color-coded corner badges, and four
// edge labels (TOP/BOTTOM/LEFT/RIGHT) in the JD9853 panel's NATIVE portrait
// orientation — no swap_xy, no mirror, no SW rotation. The point is ground
// truth: see exactly how pixel (0,0) sits on the physical device before
// touching rotation again (examples/animated_face's rotation attempt got
// confusing; this settles the coordinate system first).
//
// Display bring-up is the same proven JD9853 init sequence as
// firmware/hardware_test. No touch/audio/motion here — those come next,
// one at a time.

#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_jd9853.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

static const char *TAG = "cheeko-screen-grid";

// ---------------------------------------------------------------------------
// Pin map — Cheeko Gotchi v1.2 (LCD only; same board as firmware/hardware_test)
// ---------------------------------------------------------------------------
#define PIN_LCD_DC 8
#define PIN_LCD_SCLK 9
#define PIN_LCD_MOSI 10
#define PIN_LCD_BL 13
#define PIN_LCD_CS 14
#define PIN_LCD_RST 17

#define LCD_H_RES 240
#define LCD_V_RES 296
#define LCD_SPI_HOST SPI2_HOST
#define GRID_STEP 40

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

static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;

static void display_init(void) {
  gpio_config_t bl = {.pin_bit_mask = (1ULL << PIN_LCD_BL), .mode = GPIO_MODE_OUTPUT};
  gpio_config(&bl);
  gpio_set_level(PIN_LCD_BL, 0);  // keep backlight off until first frame is drawn

  spi_bus_config_t bus = JD9853_PANEL_BUS_SPI_CONFIG(PIN_LCD_SCLK, PIN_LCD_MOSI, LCD_H_RES * 40 * 2);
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
// Drawing helpers
// ---------------------------------------------------------------------------
// The device stays in its native (current) physical orientation permanently
// — no 90-degree turn planned after all — so text is just plain, normal,
// horizontal and reads left-to-right as-is. No rotation, no letter-stacking.
//
// (cx, cy) is the label's CENTER, not its top-left corner.
static lv_obj_t *mk_label(lv_obj_t *parent, int cx, int cy, uint32_t rgb, const char *txt) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
  lv_label_set_text(l, txt);
  lv_obj_update_layout(l);
  int w = lv_obj_get_width(l);
  int h = lv_obj_get_height(l);
  lv_obj_set_pos(l, cx - w / 2, cy - h / 2);
  return l;
}

#define MAX_LINES 32
static lv_point_precise_t s_line_pts[MAX_LINES][2];
static int s_line_count;

static void mk_line(lv_obj_t *parent, int x1, int y1, int x2, int y2, uint32_t rgb, int width) {
  lv_point_precise_t *p = s_line_pts[s_line_count++];
  p[0].x = x1; p[0].y = y1;
  p[1].x = x2; p[1].y = y2;
  lv_obj_t *o = lv_line_create(parent);
  lv_obj_remove_style_all(o);
  lv_line_set_points(o, p, 2);
  lv_obj_set_style_line_width(o, width, 0);
  lv_obj_set_style_line_color(o, lv_color_hex(rgb), 0);
  return;
}

#define BADGE_W 36
#define BADGE_H 24

static lv_obj_t *mk_badge(lv_obj_t *parent, int x, int y, uint32_t rgb, const char *txt) {
  lv_obj_t *box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(box, BADGE_W, BADGE_H);
  lv_obj_set_pos(box, x, y);
  lv_obj_set_style_bg_color(box, lv_color_hex(rgb), 0);
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);

  mk_label(box, BADGE_W / 2, BADGE_H / 2, 0x101820, txt);
  return box;
}

static void grid_create(void) {
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x0a0e14), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  const uint32_t grid_color = 0x263445;
  const uint32_t tick_color = 0x8fa6c2;
  char buf[8];

  // Vertical grid lines + x-axis tick numbers along the top.
  for (int x = 0; x <= LCD_H_RES; x += GRID_STEP) {
    int xc = x < LCD_H_RES ? x : LCD_H_RES - 1;
    mk_line(scr, xc, 0, xc, LCD_V_RES - 1, grid_color, 1);
    if (x > 0 && x < LCD_H_RES) {
      snprintf(buf, sizeof(buf), "%d", x);
      mk_label(scr, xc, 20, tick_color, buf);  // centered exactly on the gridline
    }
  }
  // Horizontal grid lines + y-axis tick numbers along the left.
  for (int y = 0; y <= LCD_V_RES; y += GRID_STEP) {
    int yc = y < LCD_V_RES ? y : LCD_V_RES - 1;
    mk_line(scr, 0, yc, LCD_H_RES - 1, yc, grid_color, 1);
    if (y > 0 && y < LCD_V_RES) {
      snprintf(buf, sizeof(buf), "%d", y);
      mk_label(scr, 34, yc, tick_color, buf);  // centered exactly on the gridline
    }
  }

  // Bright crosshair through the exact center.
  mk_line(scr, LCD_H_RES / 2, 0, LCD_H_RES / 2, LCD_V_RES - 1, 0x48d5ff, 1);
  mk_line(scr, 0, LCD_V_RES / 2, LCD_H_RES - 1, LCD_V_RES / 2, 0x48d5ff, 1);
  snprintf(buf, sizeof(buf), "%dx%d", LCD_H_RES, LCD_V_RES);
  mk_label(scr, LCD_H_RES / 2, LCD_V_RES / 2 + 12, 0xf5f8fb, buf);

  // Four color-coded corner badges, showing the confirmed final (new) name
  // for each physical corner (native TL is now logical TR, etc.).
  mk_badge(scr, 0, 0, 0xff5555, "TR");                                      // red
  mk_badge(scr, LCD_H_RES - BADGE_W, 0, 0x33dd66, "BR");                    // green
  mk_badge(scr, 0, LCD_V_RES - BADGE_H, 0x48d5ff, "TL");                    // cyan
  mk_badge(scr, LCD_H_RES - BADGE_W, LCD_V_RES - BADGE_H, 0xffd166, "BL");  // amber

  // Four edge-name labels, showing the confirmed final (new) name for each
  // physical edge: native LEFT (buttons) is now TOP, RIGHT is now BOTTOM,
  // TOP is now RIGHT, BOTTOM is now LEFT. Plain horizontal text — the
  // device stays in its native orientation, it isn't physically turned.
  mk_label(scr, LCD_H_RES / 2, 70, 0xffd166, "RIGHT");
  mk_label(scr, LCD_H_RES / 2, LCD_V_RES - 70, 0xffd166, "LEFT");
  mk_label(scr, 32, LCD_V_RES / 2, 0xffd166, "TOP");
  mk_label(scr, LCD_H_RES - 45, LCD_V_RES / 2, 0xffd166, "BOTTOM");
}

void app_main(void) {
  ESP_LOGI(TAG, "Cheeko Gotchi screen grid / JD9853 native 240x296");

  display_init();

  lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
  port_cfg.task_priority = 4;
  port_cfg.task_stack = 6144;
#if CONFIG_SOC_CPU_CORES_NUM > 1
  port_cfg.task_affinity = 1;
#endif
  ESP_ERROR_CHECK(lvgl_port_init(&port_cfg));

  lvgl_port_display_cfg_t disp_cfg = {
      .io_handle = s_io,
      .panel_handle = s_panel,
      .buffer_size = LCD_H_RES * 20,
      .double_buffer = false,
      .hres = LCD_H_RES,
      .vres = LCD_V_RES,
      .monochrome = false,
      .rotation = {.swap_xy = false, .mirror_x = false, .mirror_y = false},
      .color_format = LV_COLOR_FORMAT_RGB565,
      .flags = {.buff_dma = 1, .swap_bytes = 1},
  };
  lvgl_port_add_disp(&disp_cfg);
  gpio_set_level(PIN_LCD_BL, 1);  // backlight on

  if (lvgl_port_lock(0)) {
    grid_create();
    lvgl_port_unlock();
  }

  while (1) {
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
