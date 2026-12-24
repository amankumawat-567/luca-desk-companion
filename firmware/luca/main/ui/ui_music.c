#include <string.h>
#include "ui/theme.h"
#include "ui/ui.h"
#include "ui/ui_parts.h"

#define SMALL (&lv_font_montserrat_14)
#define BIG (&lv_font_montserrat_24)
#define LEFT 24
#define WIDTH 248

static lv_obj_t *s_music, *s_title, *s_hint;

void ui_music_create(lv_obj_t *screen) {
  s_music = plain(screen, 0, 0, 296, 240);
  s_title = text(s_music, 148, 168, LV_TEXT_ALIGN_CENTER, "");
  lv_obj_set_x(s_title, LEFT);
  lv_obj_set_width(s_title, WIDTH);
  lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT);
  s_hint = text_in(SMALL, s_music, 148, 208, LV_TEXT_ALIGN_CENTER, "");
  lv_obj_set_style_text_color(s_hint, lv_color_hex(COLOR_TEXT_QUIET), 0);
  show(s_music, false);
}

void ui_music(const char *title, const char *hint) {
  static char was[64];
  static const char *was_hint;
  static bool shown;
  if ((title != NULL) != shown) show(s_music, shown = title != NULL);
  if (!title) return;
  if (hint != was_hint) lv_label_set_text(s_hint, was_hint = hint);
  if (!strncmp(title, was, sizeof(was) - 1)) return;
  lv_strlcpy(was, title, sizeof(was));
  lv_point_t size;
  lv_text_get_size(&size, was, BIG, 0, 0, WIDTH, LV_TEXT_FLAG_NONE);
  const bool two = size.y > BIG->line_height;
  lv_obj_set_height(s_title, two ? 2 * BIG->line_height : BIG->line_height);
  lv_obj_set_y(s_title, two ? 134 : 147);
  lv_label_set_text(s_title, was);
}
