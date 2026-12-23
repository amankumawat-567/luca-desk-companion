// Draws every settings page on a computer with the real UI code and LVGL, as
// PPM files, to compare with the PRD. Needs LVGL built for the host with
// LV_CONF_SKIP, LV_COLOR_DEPTH=16 and the fonts sdkconfig.defaults turns on.
#include <stdio.h>
#include <string.h>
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
  static uint8_t gl[104 * 104] __attribute__((aligned(4))), gr[104 * 104] __attribute__((aligned(4)));
  eye_t l, r, g1, g2;
  eye_create(&g1, scr, 96, 94, +1, gl, 104, 104);
  eye_create(&g2, scr, 200, 94, -1, gr, 104, 104);
  eye_set_color(&g1, COLOR_TRACK); eye_set_color(&g2, COLOR_TRACK);
  eye_show(&g1, false); eye_show(&g2, false);
  eye_create(&l, scr, 96, 120, +1, bl, EYE_CANVAS_W, EYE_CANVAS_H);
  eye_create(&r, scr, 200, 120, -1, br, EYE_CANVAS_W, EYE_CANVAS_H);
  zzz_create(scr, 148, 120);
  ui_create(scr);

  ui_set_theme(0);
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
  ui_settings_show(SET_BRIGHTNESS, &s, true); ui_volume_show(4); save(dir, "volume");
  ui_volume_hide();
  ui_settings_show(SET_NONE, &s, true);
  mood_player_set_shape(THEMES[0].w, THEMES[0].h, THEMES[0].n);
  eye_set_color(&l, THEMES[0].eye); eye_set_color(&r, THEMES[0].eye);
  struct { const char *name; timer_ui_t mode; bool brk; int value; float fill; } T[] = {
      {"t_ready", TIMER_UI_READY, false, 25, 1}, {"t_ready_break", TIMER_UI_READY, true, 5, 0},
      {"t_run", TIMER_UI_RUNNING, false, 862, 0.575f}, {"t_paused", TIMER_UI_PAUSED, false, 862, 0.575f},
      {"t_break", TIMER_UI_RUNNING, true, 118, 0.6f}, {"t_long", TIMER_UI_RUNNING, false, 5400, 1}};
  eye_show(&l, true); eye_show(&r, true); eye_show(&g1, true); eye_show(&g2, true);
  eye_place(&l, 96, 94, 2); eye_place(&r, 200, 94, 2);
  for (int i = 0; i < 6; i++) {
    face_params_t f = timer_pose(0, 1); eye_set_params(&g1, &f.l); eye_set_params(&g2, &f.r);
    f = timer_pose(0, T[i].fill); eye_set_params(&l, &f.l); eye_set_params(&r, &f.r);
    ui_timer_show(T[i].mode, T[i].brk, T[i].value);
    save(dir, T[i].name);
  }
  ui_timer_show(TIMER_UI_NONE, false, 0); eye_show(&g1, false); eye_show(&g2, false);
  face_params_t f = alert_pose(300);
  eye_place(&l, 94, 98, 2); eye_place(&r, 202, 98, 2); eye_set_params(&l, &f.l); eye_set_params(&r, &f.r);
  ui_message_show("Time for a break"); save(dir, "u_alert");
  ui_message_show(NULL); f = mood_still(MOOD_IDLE);
  eye_place(&l, 96, 120, 2); eye_place(&r, 200, 120, 2); eye_set_params(&l, &f.l); eye_set_params(&r, &f.r);
  ui_face_bar(0.6f); save(dir, "u_facebar");
  ui_face_bar(-1);
  eye_place(&l, 126, 54, 0.85f); eye_place(&r, 170, 54, 0.85f);
  struct tm t = {.tm_year = 126, .tm_mon = 11, .tm_mday = 24, .tm_hour = 10, .tm_min = 24, .tm_wday = 4, .tm_yday = 357};
  ui_clock_show(&t, true); save(dir, "v_clock");
  ui_clock_show(&t, false); save(dir, "v_unset");
  ui_clock_show(NULL, false);
  eye_place(&l, 94, 98, 2); eye_place(&r, 202, 98, 2);
  for (int i = 0; i < 5; i++) {
    static const int R[5][3] = {{0, 0, 0}, {4, 5, 300}, {4, 5, 2000}, {1, 2, 2000}, {3, 6, 2000}};
    die_t a = dice_pose(0, 90, R[i][2], R[i][0]), b = dice_pose(1, 90, R[i][2], R[i][1]);
    eye_set_die(&l, &a); eye_set_die(&r, &b);
    ui_dice_show(!R[i][0] ? DICE_UI_WAITING : (i == 1 ? DICE_UI_ROLLING : DICE_UI_LANDED), R[i][0] + R[i][1]);
    char name[16]; snprintf(name, sizeof name, "x_dice%d", i); save(dir, name);
  }
  ui_dice_show(DICE_UI_NONE, 0);
  eye_show(&l, false); eye_show(&r, false);
  ui_time_set(&t);
  ui_settings_show(SET_TIME, &s, true); save(dir, "v_time");
  ui_settings_show(SET_DATE, &s, true); save(dir, "v_date");
  wifi_time_status_t w = {.state = WIFI_TIME_OFF};
  ui_settings_show(SET_WIFI, &s, true); ui_wifi_set(&w); save(dir, "w_off");
  w.state = WIFI_TIME_SETUP; strcpy(w.setup_password, "48217730"); ui_wifi_set(&w); save(dir, "w_setup");
  w.state = WIFI_TIME_JOINING; strcpy(w.ssid, "Home network"); ui_wifi_set(&w); save(dir, "w_join");
  w.state = WIFI_TIME_OK; ui_wifi_set(&w); save(dir, "w_ok");
  w.state = WIFI_TIME_FAILED; w.problem = "Wrong password?"; strcpy(w.ssid, "A very long network name 5GHz"); ui_wifi_set(&w); save(dir, "w_fail");
  return 0;
}
