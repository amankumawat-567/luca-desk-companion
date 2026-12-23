// Draws every settings page on a computer with the real UI code and LVGL, as
// PPM files, to compare with the PRD. Needs LVGL built for the host with
// LV_CONF_SKIP, LV_COLOR_DEPTH=16 and the fonts sdkconfig.defaults turns on.
#include <stdio.h>
#include "eye_model.h"
#include "mood_player.h"
#include "theme.h"
#include "ui.h"
#include "zzz.h"

static uint16_t fb[240][296];
static uint8_t draw_buf[296 * 240 * 2] __attribute__((aligned(4)));
static uint8_t bl[EYE_CANVAS_W * EYE_CANVAS_H] __attribute__((aligned(4))), br[sizeof bl] __attribute__((aligned(4)));
static uint32_t tick(void) { static uint32_t t; return t += 40; }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  uint16_t *p = (uint16_t *)px;
  for (int y = a->y1; y <= a->y2; y++) for (int x = a->x1; x <= a->x2; x++) fb[y][x] = *p++;
  lv_display_flush_ready(d);
}
static void save(const char *dir, const char *name) {
  lv_refr_now(NULL);
  char path[512];
  snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
  FILE *f = fopen(path, "wb");
  fprintf(f, "P6 296 240 255\n");
  for (int y = 0; y < 240; y++) for (int x = 0; x < 296; x++) {
    uint16_t c = fb[y][x];
    fputc((c >> 11) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f);
  }
  fclose(f);
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : ".";
  lv_init();
  lv_tick_set_cb(tick);
  lv_display_t *d = lv_display_create(296, 240);
  lv_display_set_flush_cb(d, flush);
  lv_display_set_buffers(d, draw_buf, NULL, sizeof draw_buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(COLOR_BG), 0);
  eye_t l, r;
  eye_create(&l, scr, 96, 120, +1, bl);
  eye_create(&r, scr, 200, 120, -1, br);
  zzz_create(scr, 148, 120);
  ui_create(scr);

  settings_t s = {.brightness = 80, .volume = 7};
  for (int t = 0; t < THEME_COUNT; t++) {
    char name[32];
    s.theme = t;
    mood_player_set_shape(THEMES[t].w, THEMES[t].h, THEMES[t].n);
    eye_set_color(&l, THEMES[t].eye); eye_set_color(&r, THEMES[t].eye);
    face_params_t f = mood_still(MOOD_IDLE);
    eye_set_params(&l, &f.l); eye_set_params(&r, &f.r);
    eye_place(&l, 101, 98, 1.8f); eye_place(&r, 195, 98, 1.8f);
    eye_show(&l, true); eye_show(&r, true);
    ui_settings_show(SET_THEME, &s, true);
    snprintf(name, sizeof name, "theme%d", t);
    save(dir, name);
    eye_show(&l, false); eye_show(&r, false);
    ui_settings_show(SET_MOOD, &s, true);
    snprintf(name, sizeof name, "mood%d", t);
    save(dir, name);
  }
  s.theme = 0;
  ui_settings_show(SET_BRIGHTNESS, &s, true); save(dir, "bright_usb");
  ui_settings_show(SET_BRIGHTNESS, &s, false); save(dir, "bright_bat");
  s.mood = 1 + MOOD_SAD;
  ui_settings_show(SET_MOOD, &s, true); save(dir, "mood_sad");
  s.brightness = 0;
  ui_settings_show(SET_BRIGHTNESS, &s, true); ui_volume_show(4, &s); save(dir, "volume");
  return 0;
}
