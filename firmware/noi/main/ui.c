#include "ui.h"

#include <string.h>
#include "eye_draw.h"
#include "mood_player.h"
#include "theme.h"

// Brightness
#define SLIDER_X 38
#define SLIDER_Y 100
#define SLIDER_W 220
#define SLIDER_H 56

// Mood: Auto and five faces, three to a row.
#define TILE_X 24
#define TILE_Y 28
#define TILE_W 72
#define TILE_H 88
#define TILE_STEP_X 80
#define TILE_STEP_Y 96
#define TILE_COUNT 6
#define MINI_W 64
#define MINI_H 56
#define MINI_SCALE 0.62f

// Volume: a row of steps in the bottom strip.
#define STEP_W 14
#define STEP_GAP 5
#define STEP_H 12

// Tile order; the values are settings_t moods.
static const uint8_t TILE_MOOD[TILE_COUNT] = {0,
                                              1 + MOOD_IDLE,
                                              1 + MOOD_HAPPY,
                                              1 + MOOD_SAD,
                                              1 + MOOD_DROWSY,
                                              1 + MOOD_ASLEEP};

static lv_obj_t *s_page[SET_COUNT];
static lv_obj_t *s_dots, *s_dot[SET_COUNT];
static lv_obj_t *s_slider, *s_percent, *s_power_icon, *s_power;
static lv_obj_t *s_tile[TILE_COUNT], *s_mini[TILE_COUNT], *s_auto;
static uint8_t s_mini_buf[TILE_COUNT][MINI_W * MINI_H] __attribute__((aligned(4)));
static lv_obj_t *s_theme_name, *s_theme_dot[THEME_COUNT];
static lv_obj_t *s_volume, *s_steps[VOLUME_MAX];

static lv_obj_t *plain(lv_obj_t *parent, int x, int y, int w, int h) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  return o;
}

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, int radius) {
  lv_obj_t *o = plain(parent, x, y, w, h);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  return o;
}

static void paint(lv_obj_t *o, uint32_t rgb) { lv_obj_set_style_bg_color(o, lv_color_hex(rgb), 0); }

static void show(lv_obj_t *o, bool on) {
  if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

// 24px text on a baseline, `x` being its left, middle or right by `align`.
static lv_obj_t *text(lv_obj_t *parent, int x, int baseline, lv_text_align_t align, const char *str) {
  const lv_font_t *font = &lv_font_montserrat_24;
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

static void create_brightness(lv_obj_t *page) {
  text(page, SLIDER_X, 80, LV_TEXT_ALIGN_LEFT, "Brightness");
  s_percent = text(page, SLIDER_X + SLIDER_W, 80, LV_TEXT_ALIGN_RIGHT, "");
  lv_obj_set_x(s_percent, SLIDER_X + SLIDER_W - 72);  // tight, since a drag redraws it every frame
  lv_obj_set_width(s_percent, 72);
  s_slider = lv_bar_create(page);
  lv_obj_remove_style_all(s_slider);
  lv_obj_set_pos(s_slider, SLIDER_X, SLIDER_Y);
  lv_obj_set_size(s_slider, SLIDER_W, SLIDER_H);
  lv_bar_set_range(s_slider, 0, BRIGHTNESS_MAX);
  lv_obj_set_style_radius(s_slider, 16, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s_slider, lv_color_hex(COLOR_TRACK), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s_slider, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(s_slider, 16, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(s_slider, LV_OPA_COVER, LV_PART_INDICATOR);
  s_power_icon = text(page, SLIDER_X, 198, LV_TEXT_ALIGN_LEFT, "");
  s_power = text(page, 74, 198, LV_TEXT_ALIGN_LEFT, "");
}

static void create_moods(lv_obj_t *page) {
  for (int i = 0; i < TILE_COUNT; i++) {
    int x = TILE_X + TILE_STEP_X * (i % 3), y = TILE_Y + TILE_STEP_Y * (i / 3);
    s_tile[i] = box(page, x, y, TILE_W, TILE_H, 16);
    if (TILE_MOOD[i] == 0) continue;
    lv_obj_t *c = s_mini[i] = lv_canvas_create(page);
    lv_obj_remove_style_all(c);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_canvas_set_buffer(c, s_mini_buf[i], MINI_W, MINI_H, LV_COLOR_FORMAT_A8);
    lv_obj_set_pos(c, x + (TILE_W - MINI_W) / 2, y + (TILE_H - MINI_H) / 2);
    lv_obj_set_style_image_recolor_opa(c, LV_OPA_COVER, 0);
  }
  s_auto = text(page, TILE_X + TILE_W / 2, TILE_Y + 53, LV_TEXT_ALIGN_CENTER, "Auto");
}

static void create_themes(lv_obj_t *page) {
  s_theme_name = text(page, 148, 192, LV_TEXT_ALIGN_CENTER, "");
  for (int i = 0; i < THEME_COUNT; i++) s_theme_dot[i] = box(page, 129 + 16 * i, 208, 7, 7, 4);
}

void ui_create(lv_obj_t *screen) {
  for (int i = 0; i < SET_COUNT; i++) {
    s_page[i] = plain(screen, 0, 0, 296, 240);
    show(s_page[i], false);
  }
  create_brightness(s_page[SET_BRIGHTNESS]);
  create_moods(s_page[SET_MOOD]);
  create_themes(s_page[SET_THEME]);

  s_dots = plain(screen, 266, 120 - 8 * SET_COUNT, 8, 16 * SET_COUNT);
  for (int i = 0; i < SET_COUNT; i++) s_dot[i] = box(s_dots, 0, 4 + 16 * i, 7, 7, 4);
  show(s_dots, false);

  // The strip hides whatever is under it while the level shows.
  s_volume = box(screen, 0, 172, 296, 68, 0);
  paint(s_volume, COLOR_BG);
  int w = VOLUME_MAX * STEP_W + (VOLUME_MAX - 1) * STEP_GAP;
  for (int i = 0; i < VOLUME_MAX; i++) {
    s_steps[i] = box(s_volume, (296 - w) / 2 + i * (STEP_W + STEP_GAP), 28, STEP_W, STEP_H, 4);
  }
  show(s_volume, false);
}

void ui_brightness_set(int brightness) {
  lv_bar_set_value(s_slider, brightness, LV_ANIM_OFF);
  lv_label_set_text_fmt(s_percent, "%d%%", brightness);
}

static void fill_brightness(const settings_t *s, bool charging) {
  lv_obj_set_style_bg_color(s_slider, lv_color_hex(THEMES[s->theme].eye), LV_PART_INDICATOR);
  ui_brightness_set(s->brightness);
  lv_label_set_text(s_power_icon, charging ? LV_SYMBOL_CHARGE : LV_SYMBOL_BATTERY_EMPTY);
  lv_label_set_text(s_power, charging ? "Charging" : "On battery");
  lv_obj_set_style_text_color(s_power_icon, lv_color_hex(charging ? THEMES[s->theme].eye : COLOR_TEXT_QUIET), 0);
  lv_obj_set_style_text_color(s_power, lv_color_hex(charging ? COLOR_TEXT : COLOR_TEXT_QUIET), 0);
}

static void fill_moods(const settings_t *s) {
  for (int i = 0; i < TILE_COUNT; i++) {
    bool on = TILE_MOOD[i] == s->mood;
    paint(s_tile[i], on ? THEMES[s->theme].eye : COLOR_TRACK);
    if (TILE_MOOD[i] == 0) {
      lv_obj_set_style_text_color(s_auto, lv_color_hex(on ? COLOR_BG : COLOR_TEXT), 0);
      continue;
    }
    mood_t mood = (mood_t)(TILE_MOOD[i] - 1);
    face_params_t f = mood_still(mood);
    float lift = mood == MOOD_ASLEEP ? 6 : (mood == MOOD_SAD ? 3 : 0);  // centres the ones that sit low
    mask_t m = {.buf = s_mini_buf[i], .w = MINI_W, .h = MINI_H, .stride = MINI_W};
    memset(m.buf, 0, MINI_W * MINI_H);
    eye_draw(&m, &f.l, +1, MINI_W / 2 - 25 * MINI_SCALE, MINI_H / 2 - lift, MINI_SCALE);
    eye_draw(&m, &f.r, -1, MINI_W / 2 + 25 * MINI_SCALE, MINI_H / 2 - lift, MINI_SCALE);
    lv_obj_set_style_image_recolor(s_mini[i], lv_color_hex(on ? COLOR_BG : THEMES[s->theme].eye), 0);
    lv_obj_invalidate(s_mini[i]);
  }
}

static void fill_themes(const settings_t *s) {
  lv_label_set_text(s_theme_name, THEMES[s->theme].name);
  for (int i = 0; i < THEME_COUNT; i++) paint(s_theme_dot[i], i == s->theme ? THEMES[i].eye : COLOR_DOT);
}

void ui_settings_show(set_page_t page, const settings_t *s, bool charging) {
  if (page == SET_BRIGHTNESS) fill_brightness(s, charging);
  if (page == SET_MOOD) fill_moods(s);
  if (page == SET_THEME) fill_themes(s);
  for (int i = 0; i < SET_COUNT; i++) {
    show(s_page[i], i == (int)page);
    paint(s_dot[i], i == (int)page ? THEMES[s->theme].eye : COLOR_DOT);
  }
  show(s_dots, page != SET_NONE);
}

bool ui_on_slider(int y) { return y > SLIDER_Y - 12 && y < SLIDER_Y + SLIDER_H + 12; }

int ui_brightness_at(int x) {
  int v = ((x - SLIDER_X) * BRIGHTNESS_MAX + SLIDER_W / 2) / SLIDER_W;
  return v < 0 ? 0 : (v > BRIGHTNESS_MAX ? BRIGHTNESS_MAX : v);
}

int ui_mood_at(int x, int y) {
  if (x < TILE_X || y < TILE_Y) return -1;
  int c = (x - TILE_X) / TILE_STEP_X, r = (y - TILE_Y) / TILE_STEP_Y;
  return c < 3 && r < 2 ? TILE_MOOD[r * 3 + c] : -1;
}

void ui_volume_show(int volume, const settings_t *s) {
  for (int i = 0; i < VOLUME_MAX; i++) paint(s_steps[i], i < volume ? THEMES[s->theme].eye : COLOR_TRACK);
  show(s_volume, true);
}

void ui_volume_hide(void) { show(s_volume, false); }
