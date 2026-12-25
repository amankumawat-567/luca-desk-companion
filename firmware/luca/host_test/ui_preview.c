// Draws every settings page on a computer with the real UI code and LVGL, as
// PPM files. Needs LVGL built for the host with
// LV_CONF_SKIP, LV_COLOR_DEPTH=16 and the fonts sdkconfig.defaults turns on, and -DWAKE_WORD_PHRASE='"Hey Luca"'.
#include <stdio.h>
#include <string.h>
#include "face/ears.h"
#include "face/eye_model.h"
#include "face/mood_player.h"
#include "ui/theme.h"
#include "ui/ui.h"
#include "face/more_faces.h"
#include "face/props.h"
#include "face/zzz.h"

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
  props_create(scr);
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
  ui_clock_show(&t, true, false); save(dir, "v_clock");
  ui_clock_show(&t, false, false); save(dir, "v_unset");
  ui_clock_show(NULL, false, false);
  ui_clock_show(&t, false, true); save(dir, "z_alarms_off");
  ui_clock_show(NULL, false, false);
  static const int64_t W[] = {0, 83456, 754300, 3599900, 3600000 * 11LL + 1234567};
  for (int i = 0; i < 5; i++) { ui_stopwatch(W[i], i == 1); char n[16]; snprintf(n, sizeof n, "z_watch%d", i); save(dir, n); }
  ui_stopwatch(-1, false);
  alarm_list_t al = {.count = 2, .at = {{1, 6, 30, 0x3e, "Wake up"}, {0, 18, 0, 0x2a, "Gym"}, {1, 22, 45, 0, "Medicine"}, {1, 7, 5, 0x7f, "Work"}, {0, 9, 0, 0x55, "Sleep"}}};
  eye_place(&l, 94, 84, 2); eye_place(&r, 202, 84, 2);
  ui_alarm_note(ALARM_NOTE_RINGING, &al.at[0]); save(dir, "z_ringing");
  eye_place(&l, 96, 120, 2); eye_place(&r, 200, 120, 2);
  ui_alarm_note(ALARM_NOTE_MISSED, &al.at[0]); save(dir, "z_missed");
  ui_alarm_note(ALARM_NOTE_NONE, NULL);
  eye_show(&l, false); eye_show(&r, false);
  alarm_list_t none = {0};
  ui_alarm_list(&none, 0, THEMES[0].eye); save(dir, "z_list0");
  ui_alarm_list(&al, 0, THEMES[0].eye); save(dir, "z_list2");
  al.count = 5; ui_alarm_list(&al, 2, THEMES[0].eye); save(dir, "z_list5");
  ui_alarm_list(NULL, 0, 0);
  ui_alarm_edit(&al.at[0], THEMES[0].eye); save(dir, "z_edit"); ui_alarm_edit(NULL, 0);
  eye_show(&l, true); eye_show(&r, true);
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
  w.state = WIFI_TIME_OK; strcpy(w.town, "Pune, India"); ui_wifi_set(&w); save(dir, "w_ok");
  w.state = WIFI_TIME_FAILED; w.problem = "Wrong password?"; strcpy(w.ssid, "A very long network name 5GHz"); ui_wifi_set(&w); save(dir, "w_fail");
  static const struct { const char *name; int listen; voice_ui_t state; } V[] = {
      {"y_off", LISTEN_OFF, VOICE_UI_OFF}, {"y_name", LISTEN_NAME, VOICE_UI_NAME}, {"y_talk", LISTEN_TALK, VOICE_UI_TALK},
      {"y_nohelper", LISTEN_TALK, VOICE_UI_NO_HELPER}};
  for (int i = 0; i < 4; i++) {
    ui_settings_show(SET_VOICE, &s, true); ui_voice_set(V[i].listen, V[i].state); save(dir, V[i].name);
  }
  ui_settings_show(SET_NONE, &s, true);
  static uint8_t el[EAR_BYTES] __attribute__((aligned(4))), er[EAR_BYTES] __attribute__((aligned(4)));
  ears_create(scr, el, er);
  eye_show(&l, true); eye_show(&r, true);
  // Each theme: listening, name heard (springing up, then happy), asleep, tucking away.
  static const char *const E[] = {"listen", "perk", "happy", "asleep", "tuck"};
  for (int i = 0; i < THEME_COUNT; i++) {
    const theme_t *th = &THEMES[i];
    mood_player_set_shape(th->w, th->h, th->n);
    eye_set_color(&l, th->eye); eye_set_color(&r, th->eye); zzz_set_color(th->eye);
    ears_set_theme(th->ears, COLOR_BG, th->eye, th->ear_inside);
    for (int k = 0; k < 5; k++) {
      static mood_player_t mp;
      mood_player_init(&mp, 0);
      const int32_t heard = k == 1 ? 160 : (k == 2 ? 1000 : -1);
      f = mood_player_tick(&mp, 1000);
      if (heard >= 0) mood_player_name(&mp, 1000);
      for (int u = 0; u <= heard; u += 20) f = mood_player_tick(&mp, 1000 + u);
      if (k == 3) { f = mood_still(MOOD_ASLEEP); f.zzz = 1; }
      const float out = k == 4 ? 0.5f : 1;
      const int cy = 120 + (int)(th->ear_room * out);
      eye_place(&l, 96, cy, 2); eye_place(&r, 200, cy, 2);
      eye_set_params(&l, &f.l); eye_set_params(&r, &f.r);
      ears_pose_t e = ears_on_face(th->ears, 148, cy, 52, th->h * 2, &f, out, heard, 1000);
      ears_show(&e, false); zzz_update(2500, f.zzz);
      char name[24]; snprintf(name, sizeof name, "z_%d_%s", i, E[k]); save(dir, name);
    }
    zzz_update(0, 0);
    eye_place(&l, 126, 54, 0.85f); eye_place(&r, 170, 54, 0.85f);
    ui_clock_show(&t, true, false);
    ears_pose_t e = ears_in_corner(th->ears, 250, 48, 1, -1, 1000);
    ears_show(&e, true);
    char name[24]; snprintf(name, sizeof name, "z_%d_clock", i); save(dir, name);
    ui_clock_show(NULL, false, false);
  }
  // The new faces, a few moments of each.
  zzz_update(0, 0);
  static const char *const N[] = {"annoyed", "curious", "excited", "love", "vibing", "listening", "thinking", "speaking"};
  for (int k = 0; k < 8; k++) for (int i = 0; i < THEME_COUNT; i++) {
    const theme_t *th = &THEMES[i];
    mood_player_set_shape(th->w, th->h, th->n);
    eye_set_color(&l, th->eye); eye_set_color(&r, th->eye);
    ears_set_theme(th->ears, COLOR_BG, th->eye, th->ear_inside);
    static mood_player_t mp;
    mood_player_init(&mp, 0);
    if (k == 0) mood_player_choose(&mp, MOOD_ANNOYED, 0);
    else if (k < 4) mood_player_react(&mp, (mood_t)(MOOD_CURIOUS + k - 1), 9000, 0);
    else if (k == 4) { mood_player_music(&mp, true, 0); mp.reaction = MOOD_IDLE; }
    else mood_player_talk(&mp, (mood_t)(MOOD_LISTENING + k - 5), 0);
    mood_player_voice(&mp, 0.9f);
    static const int AT[8] = {1400, 1000, 420, 1700, 740, 500, 800, 900};
    for (int u = 0; u <= AT[k]; u += 20) f = mood_player_tick(&mp, u);
    const int cy = 120 + th->ear_room;
    eye_place(&l, 96, cy, 2); eye_place(&r, 200, cy, 2);
    eye_set_params(&l, &f.l); eye_set_params(&r, &f.r);
    ears_pose_t e = ears_on_face(th->ears, 148, cy, 52, th->h * 2, &f, 1, -1, 1000);
    ears_show(&e, false);
    char name[32]; snprintf(name, sizeof name, "n_%d_%s", i, N[k]); save(dir, name);
  }
  // The music and everyday faces, with what is around them.
  ears_show(NULL, false);
  static const char *const M[] = {"pop", "dance", "hiphop", "rock", "lofi", "romantic", "sadsong", "focus", "surprised", "laughing",
                                  "crying", "confused", "proud", "shy", "wink", "cool", "worried", "starstruck", "bored"};
  eye_place(&l, 96, 120, 2); eye_place(&r, 200, 120, 2);
  for (int k = 0; k < 19; k++) for (int i = 0; i < THEME_COUNT; i++) {
    const theme_t *th = &THEMES[i];
    eye_params_t rest = eye_params_neutral();
    rest.w = th->w; rest.h = th->h; rest.n = th->n;
    eye_set_color(&l, th->eye); eye_set_color(&r, th->eye);
    props_set_theme(th->eye, th->ear_inside, COLOR_BG);
    for (int moment = 0; moment < 2; moment++) {
      static const int AT[2] = {700, 1500};
      const face_params_t m = more_faces_eval((mood_t)(MOOD_POP + k), rest, AT[moment], moment ? 1.5f : 0.1f);
      eye_set_params(&l, &m.l); eye_set_params(&r, &m.r);
      props_update(&m, 148, 120);
      char name[32]; snprintf(name, sizeof name, "f_%02d_%s_%d_%d", k, M[k], i, moment); save(dir, name);
    }
  }
  props_update(NULL, 0, 0);
  eye_show(&r, false); eye_set_color(&l, THEMES[0].eye); eye_place(&l, 148, 98, 2);
  for (int i = 0; i < 4; i++) {
    die_t c = coin_pose(500, i == 3 ? 130 : 2000, i == 0 ? 0 : i);
    if (i == 3) c = coin_pose(500, 60, 1);
    eye_set_die(&l, &c);
    ui_dice_corner(2); ui_coin_show(i == 0 ? DICE_UI_WAITING : (i == 3 ? DICE_UI_ROLLING : DICE_UI_LANDED), i == 1);
    char name[16]; snprintf(name, sizeof name, "n_coin%d", i); save(dir, name);
  }
  ui_coin_show(DICE_UI_NONE, false); ui_dice_corner(1); eye_show(&r, true); eye_place(&l, 94, 98, 2); eye_place(&r, 202, 98, 2);
  die_t a = dice_pose(0, 90, 2000, 3), b = dice_pose(1, 90, 2000, 5);
  eye_set_die(&l, &a); eye_set_die(&r, &b); ui_dice_show(DICE_UI_LANDED, 8); save(dir, "n_dice");
  ui_dice_show(DICE_UI_NONE, 0); ui_dice_corner(0); eye_show(&l, false); eye_show(&r, false);
  ui_settings_show(SET_QUIET, &s, true); ui_quiet_set(true); save(dir, "n_quiet");
  ui_settings_show(SET_NONE, &s, true);
  static const char *const Q[] = {"Send to Priya?", "Send to Priya: running ten minutes late, start without me",
      "Send to Priya: I am running late because the train stopped again, so please start without me, order me a coffee "
      "and a sandwich, keep the seat next to the window if you can, and tell Sam that the slides are in the shared folder"};
  for (int i = 0; i < 3; i++) {
    ui_question_set(Q[i]); ui_question_show(true, THEMES[0].eye);
    eye_show(&l, !ui_question_is_long()); eye_show(&r, !ui_question_is_long());
    eye_place(&l, 120, 62, 1); eye_place(&r, 176, 62, 1);
    face_params_t f = face_params_neutral(); eye_set_params(&l, &f.l); eye_set_params(&r, &f.r);
    char name[16]; snprintf(name, sizeof name, "q_%d", i); save(dir, name);
  }
  ui_question_show(false, 0);
  face_params_t shut = face_params_neutral(); shut.l.h *= 0.16f; shut.r.h *= 0.16f;
  eye_show(&l, true); eye_show(&r, true); eye_place(&l, 96, 96, 2); eye_place(&r, 200, 96, 2);
  eye_set_params(&l, &shut.l); eye_set_params(&r, &shut.r);
  mood_player_t mp;
  mood_player_init(&mp, 0);
  mood_player_music(&mp, true, 0);
  face_params_t vibe = {0};
  for (uint32_t ms = 0; ms < 6200; ms += 25) vibe = mood_player_tick(&mp, ms);
  eye_place(&l, 94, 78, EYE_SCALE); eye_place(&r, 202, 78, EYE_SCALE);
  eye_set_params(&l, &vibe.l); eye_set_params(&r, &vibe.r);
  eye_show(&l, true); eye_show(&r, true);
  ui_music("Radio Mirchi", "Tap to pause"); save(dir, "m_short");
  ui_music("Radio Hungama Bollywood Dil Se", "Paused. Tap to play"); save(dir, "m_two");
  ui_music("BBC World Service from London every hour", "Opening"); save(dir, "m_long");
  ui_music(NULL, NULL);
  ui_sorry("Try me in a minute", "Alarms still work"); save(dir, "s_minute");
  ui_sorry("I've run out of talk for now", "Alarms still work"); save(dir, "s_limit");
  ui_sorry("Plug me in", "My battery is almost empty"); save(dir, "s_battery");
  ui_sorry(NULL, NULL);
  return 0;
}
