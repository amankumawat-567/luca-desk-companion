#include <string.h>
#include "ui/theme.h"
#include "ui/ui.h"
#include "ui/ui_parts.h"

#define SMALL (&lv_font_montserrat_14)
#define BIG (&lv_font_montserrat_24)

#define LEFT 24
#define WIDTH 248
#define TILE_Y 156
#define TILE_H 56
#define TILE_W 112
#define NO_X 32
#define YES_X 152

static lv_obj_t *s_question, *s_question_text, *s_yes;
static bool s_long;
#define STEPS 8
static lv_obj_t *s_step[STEPS];
static lv_obj_t *s_sorry, *s_sorry_text, *s_sorry_hint;

static lv_obj_t *tile(int x, const char *says, uint32_t color) {
  lv_obj_t *o = box(s_question, x, TILE_Y, TILE_W, TILE_H, 16);
  lv_obj_t *l = text(o, TILE_W / 2, 37, LV_TEXT_ALIGN_CENTER, says);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  return o;
}

void ui_talk_create(lv_obj_t *screen) {
  s_question = plain(screen, 0, 0, 296, 240);
  s_question_text = text(s_question, 148, 132, LV_TEXT_ALIGN_CENTER, "");
  lv_obj_set_x(s_question_text, LEFT);
  lv_obj_set_width(s_question_text, WIDTH);
  paint(tile(NO_X, "No", COLOR_TEXT), COLOR_TRACK);
  s_yes = tile(YES_X, "Yes", COLOR_BG);
  show(s_question, false);

  s_sorry = plain(screen, 0, 0, 296, 240);
  s_sorry_text = text(s_sorry, 148, 176, LV_TEXT_ALIGN_CENTER, "");
  lv_obj_set_x(s_sorry_text, LEFT);
  lv_obj_set_width(s_sorry_text, WIDTH);
  s_sorry_hint = text_in(SMALL, s_sorry, 148, 206, LV_TEXT_ALIGN_CENTER, "");
  lv_obj_set_style_text_color(s_sorry_hint, lv_color_hex(COLOR_TEXT_QUIET), 0);
  show(s_sorry, false);

  for (int i = 0; i < STEPS; i++) show(s_step[i] = box(screen, 0, 208, 8, 8, 4), false);
}

void ui_steps(int of, int done, uint32_t color) {
  static int was_of, was_done;
  if (of > STEPS) of = STEPS;
  if (of == was_of && done == was_done) return;
  for (int i = 0; i < STEPS; i++) {
    show(s_step[i], i < of);
    if (i >= of) continue;
    lv_obj_set_x(s_step[i], 148 - 9 * of + 5 + 18 * i);
    paint(s_step[i], i < done ? color : COLOR_DOT);
  }
  was_of = of;
  was_done = done;
}

static int height(const char *words, const lv_font_t *font) {
  lv_point_t size;
  lv_text_get_size(&size, words, font, 0, 0, WIDTH, LV_TEXT_FLAG_NONE);
  return size.y;
}

// What will be done has to be seen in full before a yes, so the letters shrink
// before any go missing.
void ui_question_set(const char *words) {
  const bool big = height(words, BIG) <= BIG->line_height;
  const int h = height(words, SMALL), most = TILE_Y - 12 - LEFT;
  s_long = !big && h > 3 * SMALL->line_height;
  lv_obj_set_style_text_font(s_question_text, big ? BIG : SMALL, 0);
  lv_label_set_long_mode(s_question_text, LV_LABEL_LONG_DOT);
  lv_obj_set_height(s_question_text, big ? BIG->line_height : (h < most ? h : most));
  lv_obj_set_y(s_question_text, big ? 111 : (s_long ? LEFT + (h < most ? (most - h) / 2 : 0) : 146 - h));
  lv_label_set_text(s_question_text, words);
}

bool ui_question_is_long(void) { return s_long; }

void ui_question_show(bool on, uint32_t color) {
  show(s_question, on);
  paint(s_yes, color);
}

int ui_question_at(int x, int y) {
  if (y < TILE_Y - 8 || y > TILE_Y + TILE_H + 12) return -1;
  if (x >= YES_X && x <= YES_X + TILE_W + 12) return 1;
  return x >= NO_X - 12 && x < NO_X + TILE_W ? 0 : -1;
}

void ui_sorry(const char *words, const char *hint) {
  static const char *was;
  if (words == was) return;
  was = words;
  show(s_sorry, words != NULL);
  if (!words) return;
  lv_label_set_text(s_sorry_text, words);
  lv_label_set_text(s_sorry_hint, hint);
  const bool two = height(words, BIG) > BIG->line_height;
  lv_obj_set_y(s_sorry_text, two ? 144 : 155);
  show(s_sorry_hint, !two);
}
