#include "board/display.h"

#include "board/pins.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_lcd_jd9853.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lvgl_port.h"

// Panel is native 240(w)x296(h) portrait. It's rotated 90° left (CCW) in
// software (LVGL flags.sw_rotate + lv_display_set_rotation), so the logical
// canvas everything is laid out in — and what LVGL reports as its resolution
// after rotation — is landscape 296(w)x240(h).
#define LCD_PANEL_H_RES 240
#define LCD_PANEL_V_RES 296
#define LCD_SPI_HOST SPI2_HOST

static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;
static volatile uint32_t s_rendered;

uint32_t display_frames_drawn(void) { return s_rendered; }

static void on_render_ready(lv_event_t *e) {
  (void)e;
  s_rendered++;
}

// The panel's init sequence, the same as firmware/hardware_test's.
// Must stay at file scope: the compound literals below only get static
// storage duration here, not if nested inside a function body.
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

// The backlight is dimmed by PWM at 20kHz, above hearing and any visible
// flicker. The slider maps to the square of the light, so equal moves look
// like equal steps, and its bottom end is still readable.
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

void backlight_set(int brightness, float dim) {
  float k = (float)brightness / BRIGHTNESS_MAX;
  float duty = (BL_DUTY_MIN + (1.0f - BL_DUTY_MIN) * k * k) * (1.0f - 0.72f * dim);
  ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (uint32_t)(duty * (1 << BL_DUTY_BITS)));
  ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

void display_init(void) {
  backlight_init();

  spi_bus_config_t bus = JD9853_PANEL_BUS_SPI_CONFIG(PIN_LCD_SCLK, PIN_LCD_MOSI, LCD_PANEL_H_RES * 40 * 2);
  // NOTE: this panel's MADCTL "MV" (row/column swap) bit does not actually
  // transpose the display — only MX/MY (mirror) have a visible effect here.
  // So rotation is done in software (see flags.sw_rotate below +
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

  lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
  port_cfg.task_priority = 4;
  port_cfg.task_stack = 6144;
#if CONFIG_SOC_CPU_CORES_NUM > 1
  port_cfg.task_affinity = 1;
#endif
  ESP_ERROR_CHECK(lvgl_port_init(&port_cfg));

  // Created at the panel's native (portrait) resolution with no HW rotation
  // (this panel's MADCTL MV bit doesn't work, see above); rotation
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

  if (lvgl_port_lock(0)) {
    // LVGL then reports SCREEN_W x SCREEN_H, with x running left to right and
    // y top to bottom as the device is viewed.
    //
    // ROTATION_90, not 270: on this panel 270 lands the picture 180° out
    // (lids close upward, sad's slant lands on the inner corners).
    lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_90);
    // LVGL's default 33ms refresh is slower than our 30ms frames and would
    // drop some; check often and let the main loop set the pace.
    lv_timer_set_period(lv_display_get_refr_timer(disp), 10);
    lv_display_add_event_cb(disp, on_render_ready, LV_EVENT_RENDER_READY, NULL);
    lvgl_port_unlock();
  }
}
