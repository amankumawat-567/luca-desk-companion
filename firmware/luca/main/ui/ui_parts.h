// Luca — the pieces every screen is drawn from. For the files in ui/ only.
#pragma once

#include <stdbool.h>
#include "lvgl.h"
#include "ui/theme.h"

LV_FONT_DECLARE(luca_digits_82)
LV_FONT_DECLARE(luca_digits_72)

static inline lv_obj_t *plain(lv_obj_t *parent, int x, int y, int w, int h) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  return o;
}

static inline lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, int radius) {
  lv_obj_t *o = plain(parent, x, y, w, h);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  return o;
}

static inline void paint(lv_obj_t *o, uint32_t rgb) { lv_obj_set_style_bg_color(o, lv_color_hex(rgb), 0); }

static inline void show(lv_obj_t *o, bool on) {
  if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

// Text on a baseline, `x` being its left, middle or right by `align`.
static inline lv_obj_t *text_in(const lv_font_t *font, lv_obj_t *parent, int x, int baseline, lv_text_align_t align,
                         const char *str) {
  int left = align == LV_TEXT_ALIGN_LEFT ? x : (align == LV_TEXT_ALIGN_CENTER ? x - 148 : x - 296);
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_color(l, lv_color_hex(COLOR_TEXT), 0);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_align(l, align, 0);
  lv_obj_set_pos(l, left, baseline - (font->line_height - font->base_line));
  lv_obj_set_width(l, 296);
  lv_label_set_text(l, str);
  return l;
}

static inline lv_obj_t *text(lv_obj_t *parent, int x, int baseline, lv_text_align_t align, const char *str) {
  return text_in(&lv_font_montserrat_24, parent, x, baseline, align, str);
}

// A chevron above and below the digits, as something to tap.
static inline void chevrons(lv_obj_t *page, int x, int up_y, int down_y) {
  static const lv_point_precise_t UP[] = {{3, 17}, {17, 3}, {31, 17}}, DOWN[] = {{3, 3}, {17, 17}, {31, 3}};
  for (int i = 0; i < 2; i++) {
    lv_obj_t *l = lv_line_create(page);
    lv_obj_remove_style_all(l);
    lv_line_set_points(l, i ? DOWN : UP, 3);
    lv_obj_set_pos(l, x - 17, i ? down_y : up_y);
    lv_obj_set_style_line_width(l, 5, 0);
    lv_obj_set_style_line_color(l, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_set_style_line_rounded(l, true, 0);
  }
}
