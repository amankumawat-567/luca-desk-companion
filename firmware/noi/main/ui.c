#include "ui.h"

#include "eye_model.h"
#include "settings.h"

#define COLOR_TRACK 0x1b2530
#define COLOR_TEXT 0xd8e2ea

// Settings: one chunky slider across the middle of the 296x240 screen.
#define SLIDER_X 38
#define SLIDER_W 220
#define SLIDER_H 56
#define SLIDER_Y 100

// Volume: a row of steps under the eyes, clear of the 24px edge margin.
#define STEP_W 14
#define STEP_GAP 5
#define STEP_H 12
#define STEP_Y 200

static lv_obj_t *s_page, *s_slider, *s_percent;
static lv_obj_t *s_volume, *s_steps[VOLUME_MAX];

static lv_obj_t *plain(lv_obj_t *parent, int x, int y, int w, int h) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  return o;
}

static void show(lv_obj_t *o, bool on) {
  if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *label(lv_obj_t *parent, lv_align_t align, int x, int y, const char *text) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_color(l, lv_color_hex(COLOR_TEXT), 0);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
  lv_label_set_text(l, text);
  lv_obj_align(l, align, x, y);
  return l;
}

void ui_create(lv_obj_t *screen) {
  s_page = plain(screen, 0, 0, 296, 240);
  label(s_page, LV_ALIGN_TOP_LEFT, SLIDER_X, 58, "Brightness");
  s_percent = label(s_page, LV_ALIGN_TOP_RIGHT, -SLIDER_X, 58, "");

  s_slider = lv_bar_create(s_page);
  lv_obj_remove_style_all(s_slider);
  lv_obj_set_pos(s_slider, SLIDER_X, SLIDER_Y);
  lv_obj_set_size(s_slider, SLIDER_W, SLIDER_H);
  lv_bar_set_range(s_slider, 0, BRIGHTNESS_MAX);
  lv_obj_set_style_radius(s_slider, 16, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s_slider, lv_color_hex(COLOR_TRACK), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s_slider, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(s_slider, 16, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s_slider, lv_color_hex(NOI_EYE_COLOR), LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(s_slider, LV_OPA_COVER, LV_PART_INDICATOR);
  show(s_page, false);

  int w = VOLUME_MAX * STEP_W + (VOLUME_MAX - 1) * STEP_GAP;
  s_volume = plain(screen, (296 - w) / 2, STEP_Y, w, STEP_H);
  for (int i = 0; i < VOLUME_MAX; i++) {
    s_steps[i] = plain(s_volume, i * (STEP_W + STEP_GAP), 0, STEP_W, STEP_H);
    lv_obj_set_style_radius(s_steps[i], 4, 0);
    lv_obj_set_style_bg_opa(s_steps[i], LV_OPA_COVER, 0);
  }
  show(s_volume, false);
}

void ui_settings_set_brightness(int brightness) {
  lv_bar_set_value(s_slider, brightness, LV_ANIM_OFF);
  lv_label_set_text_fmt(s_percent, "%d%%", brightness);
}

void ui_settings_show(bool on, int brightness) {
  if (on) ui_settings_set_brightness(brightness);
  show(s_page, on);
}

int ui_brightness_at(int x) {
  int v = ((x - SLIDER_X) * BRIGHTNESS_MAX + SLIDER_W / 2) / SLIDER_W;
  return v < 0 ? 0 : (v > BRIGHTNESS_MAX ? BRIGHTNESS_MAX : v);
}

void ui_volume_show(int volume) {
  for (int i = 0; i < VOLUME_MAX; i++) {
    lv_obj_set_style_bg_color(s_steps[i], lv_color_hex(i < volume ? NOI_EYE_COLOR : COLOR_TRACK), 0);
  }
  show(s_volume, true);
}

void ui_volume_hide(void) { show(s_volume, false); }
