#include "esp_attr.h"
#include "app/app.h"

#include <math.h>
#include "board/buttons.h"
#include "board/display.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "face/anim_timeline.h"
#include "face/dice.h"
#include "face/ears.h"
#include "face/eye_model.h"
#include "face/props.h"
#include "face/zzz.h"
#include "time/clock.h"
#include "link/link.h"
#include "time/wifi_time.h"
#include "ui/theme.h"
#include "voice/voice.h"

static const char *TAG = "luca-view";

// Where the face sits. Keep everything at least 24px from the edges: this LCD
// shows noise there when rotated.
#define FACE_CX (SCREEN_W / 2)
#define FACE_CY (SCREEN_H / 2)
#define MUSIC_CY 78  // on that page
#define LOW_CY 97    // and with words under the face
#define EYE_SOCKET_U 52  // each eye's distance from the middle: 26 eye units

static eye_t s_eye_l, s_eye_r;

// The timer page's empty eyes, behind the ones that drain. Their buffers
// double as the ears', which only need them on the face page.
#define GHOST_W 104
#define GHOST_H 104
static eye_t s_ghost_l, s_ghost_r;
static EXT_RAM_BSS_ATTR uint8_t s_ghost_buf_l[GHOST_W * GHOST_H] __attribute__((aligned(4)));
static EXT_RAM_BSS_ATTR uint8_t s_ghost_buf_r[GHOST_W * GHOST_H] __attribute__((aligned(4)));

_Static_assert(sizeof(s_ghost_buf_l) >= EAR_BYTES, "an ear has to fit");

// A8 alpha masks the eyes are rasterised into (~21 KB each).
static uint8_t s_eye_buf_l[EYE_CANVAS_W * EYE_CANVAS_H] __attribute__((aligned(4)));
static uint8_t s_eye_buf_r[EYE_CANVAS_W * EYE_CANVAS_H] __attribute__((aligned(4)));

view_t view_current(void) {
  if (alarm_is_ringing()) return VIEW_RINGING;
  if (app.alert) return VIEW_ALERT;
  if (app.set_page == SET_THEME) return VIEW_THEME;
  if (app.set_page != SET_NONE) return VIEW_SETTINGS;
  if (talking_is_asking()) return VIEW_QUESTION;
  if (battery_is_asking()) return VIEW_BATTERY;
  if (talking_sorry()) return VIEW_SORRY;
  if (app.alarm_page != ALARM_PAGE_NONE) return app.alarm_page == ALARM_PAGE_LIST ? VIEW_ALARMS : VIEW_ALARM_EDIT;
  if (app.page == PAGE_STOPWATCH) return VIEW_STOPWATCH;
  if (app.page == PAGE_DICE) return VIEW_DICE;
  if (app.page == PAGE_CLOCK) return VIEW_CLOCK;
  if (app.page == PAGE_MUSIC) return VIEW_MUSIC;
  return app.page == PAGE_TIMER ? VIEW_TIMER : VIEW_FACE;
}

// The whole face is two eyes on a dark ground: no head, nose or mouth.
void view_create(void) {
  lv_obj_t *scr = lv_screen_active();
  lv_obj_set_style_bg_color(scr, lv_color_hex(COLOR_BG), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

  const int lx = FACE_CX - EYE_SOCKET_U, rx = FACE_CX + EYE_SOCKET_U, y = FACE_CY;
  eye_create(&s_ghost_l, scr, lx, y, +1.0f, s_ghost_buf_l, GHOST_W, GHOST_H);
  eye_create(&s_ghost_r, scr, rx, y, -1.0f, s_ghost_buf_r, GHOST_W, GHOST_H);
  eye_set_color(&s_ghost_l, COLOR_TRACK);
  eye_set_color(&s_ghost_r, COLOR_TRACK);
  eye_show(&s_ghost_l, false);
  eye_show(&s_ghost_r, false);
  ears_create(scr, s_ghost_buf_l, s_ghost_buf_r);
  eye_create(&s_eye_l, scr, lx, y, +1.0f, s_eye_buf_l, EYE_CANVAS_W, EYE_CANVAS_H);
  eye_create(&s_eye_r, scr, rx, y, -1.0f, s_eye_buf_r, EYE_CANVAS_W, EYE_CANVAS_H);
  props_create(scr);
  zzz_create(scr, FACE_CX, FACE_CY);
  ui_create(scr);
}

void view_apply_theme(void) {
  const theme_t *t = &THEMES[app.settings.theme];
  mood_player_set_shape(t->w, t->h, t->n);
  eye_set_color(&s_eye_l, t->eye);
  eye_set_color(&s_eye_r, t->eye);
  zzz_set_color(t->eye);
  props_set_theme(t->eye, t->ear_inside, COLOR_BG);
  ears_set_theme(t->ears, COLOR_BG, t->eye, t->ear_inside);
  ui_set_theme(app.settings.theme);
}

static float timer_left(uint32_t now_ms) {  // 0..1
  return app.timer.total_ms ? (float)focus_timer_left_ms(&app.timer, now_ms) / app.timer.total_ms : 0.0f;
}

static int s_face_cy = FACE_CY;  // lower while the ears are out

#define EARS_MOVE_MS 260
#define CORNER_X 250
#define CORNER_Y 48

// Ears are out whenever Luca can hear its name: big ones on the face, a tiny
// pair in the corner of the other pages.
static void draw_ears(view_t view, const face_params_t *f, uint32_t now_ms) {
  static float out;  // 0 tucked away, 1 out
  static uint32_t was_ms;
  const float step = (float)(now_ms - was_ms) / EARS_MOVE_MS;
  was_ms = now_ms;
  out = voice_state() == VOICE_LISTENING || app.mood.talk ? fminf(out + step, 1) : fmaxf(out - step, 0);
  const float eased = anim_ease01(out);

  const theme_t *t = &THEMES[app.settings.theme];
  const int cy = FACE_CY + (int)(t->ear_room * eased + 0.5f);
  if (view == VIEW_FACE && cy != s_face_cy) {
    eye_place(&s_eye_l, FACE_CX - EYE_SOCKET_U, cy, EYE_SCALE);
    eye_place(&s_eye_r, FACE_CX + EYE_SOCKET_U, cy, EYE_SCALE);
  }
  s_face_cy = cy;

  const int32_t heard_ms = app.heard_ms ? (int32_t)(now_ms - app.heard_ms) : -1;
  const bool corner = view == VIEW_CLOCK || view == VIEW_TIMER || view == VIEW_DICE || view == VIEW_STOPWATCH || view == VIEW_MUSIC;
  if (eased < 0.03f || (view != VIEW_FACE && !corner)) {
    ears_show(NULL, false);
    return;
  }
  const ears_pose_t e = corner ? ears_in_corner(t->ears, CORNER_X, CORNER_Y, eased, heard_ms, now_ms)
                               : ears_on_face(t->ears, FACE_CX, (float)cy, EYE_SOCKET_U, t->h * EYE_SCALE, f, eased,
                                              heard_ms, now_ms);
  ears_show(&e, corner);
}

void view_draw(uint32_t now_ms) {
  const view_t view = view_current();
  face_params_t f = app.mood.current;
  if (view == VIEW_THEME) f = mood_player_idle(&app.mood, now_ms);
  // A finished focus is first of all good news.
  if (view == VIEW_ALERT && !(app.alert == TIMER_FOCUS && mood_player_is_reacting(&app.mood, now_ms))) f = alert_pose((now_ms - app.alert_t0_ms) % ALERT_CYCLE_MS);
  if (view == VIEW_RINGING) f = alert_pose(now_ms % ALERT_CYCLE_MS);
  const bool worried = view == VIEW_SORRY && app.mood.reaction == MOOD_WORRIED && mood_player_is_reacting(&app.mood, now_ms);
  if (view == VIEW_SORRY && !worried) {
    f = mood_still(MOOD_IDLE);
    f.l.h *= 0.16f;
    f.r.h *= 0.16f;
  }
  if (view == VIEW_TIMER) {
    float fill = 1.0f - timer_left(now_ms);  // a break fills them back up
    if (app.timer.phase == TIMER_FOCUS || app.timer.phase == TIMER_PLAIN) fill = timer_left(now_ms);
    if (app.timer.phase == TIMER_READY) fill = app.edit_break ? 0.0f : 1.0f;
    face_params_t empty = timer_pose(now_ms, 1.0f);
    eye_set_params(&s_ghost_l, &empty.l);
    eye_set_params(&s_ghost_r, &empty.r);
    f = timer_pose(now_ms, fill);

    const bool is_break = app.timer.phase == TIMER_READY ? app.edit_break : app.timer.phase == TIMER_BREAK;
    if (app.timer.phase == TIMER_READY) {
      ui_timer_show(TIMER_UI_READY, is_break, is_break ? app.settings.break_min : app.settings.focus_min);
    } else {
      int secs = (focus_timer_left_ms(&app.timer, now_ms) + 999) / 1000;
      ui_timer_show(app.timer.paused ? TIMER_UI_PAUSED : TIMER_UI_RUNNING, is_break, secs);
    }
  }
  if (view == VIEW_CLOCK || app.set_page == SET_TIME || app.set_page == SET_DATE) {
    struct tm t = clock_now();
    if (view == VIEW_CLOCK) ui_clock_show(&t, clock_is_set(), alarm_any_on(&app.alarms));
    else ui_time_set(&t);
  }
  if (app.set_page == SET_WIFI) {
    wifi_time_status_t w = wifi_time_status();
    ui_wifi_set(&w);
  }
  if (app.set_page == SET_VOICE) {
    const voice_state_t v = voice_state();
    voice_ui_t show = app.settings.listen == LISTEN_TALK ? VOICE_UI_TALK : (app.settings.listen ? VOICE_UI_NAME : VOICE_UI_OFF);
    if (show == VOICE_UI_TALK && link_state() == LINK_NOT_SET) show = VOICE_UI_NO_HELPER;
    if (show == VOICE_UI_TALK && link_state() == LINK_WRONG_TOKEN) show = VOICE_UI_WRONG_TOKEN;
    if (app.settings.listen && v == VOICE_OFF) show = VOICE_UI_STARTING;
    if (app.settings.listen && v == VOICE_LISTENING && app.heard_ms && now_ms - app.heard_ms < 2000) show = VOICE_UI_HEARD;
    if (v == VOICE_FAILED) show = VOICE_UI_FAILED;
    ui_voice_set(app.settings.listen, show);
  }
  const uint32_t color = THEMES[app.settings.theme].eye;
  ui_alarm_list(view == VIEW_ALARMS ? &app.alarms : NULL, app.alarm_top, color);
  ui_alarm_edit(view == VIEW_ALARM_EDIT ? &app.alarms.at[app.alarm_edit] : NULL, color);
  const bool missed = view == VIEW_FACE && app.alarm.missed;
  ui_alarm_note(view == VIEW_RINGING ? ALARM_NOTE_RINGING : (missed ? ALARM_NOTE_MISSED : ALARM_NOTE_NONE), &app.alarm.what);
  ui_stopwatch(view == VIEW_STOPWATCH ? app_stopwatch_ms() : -1, app.stopwatch.running);
  if (view == VIEW_BATTERY) ui_sorry("Plug me in", "My battery is almost empty");
  else ui_sorry(view == VIEW_SORRY ? talking_sorry() : NULL, "Alarms still work");
  static const char *const HINTS[] = {[PLAYING_NONE] = "", [PLAYING_OPENING] = "Opening", [PLAYING_ON] = "Tap to pause",
                                      [PLAYING_PAUSED] = "Paused. Tap to play", [PLAYING_LOST] = "One moment"};
  ui_music(view == VIEW_MUSIC ? playing_title() : NULL, HINTS[playing()]);
  if (app.set_page == SET_QUIET) ui_quiet_set(app.settings.quiet);
  draw_ears(view, &f, now_ms);
  ui_dice_corner(view != VIEW_DICE ? 0 : (app.coin ? 2 : 1));
  const bool cool = view == VIEW_DICE && app.mood.reaction == MOOD_COOL && mood_player_is_reacting(&app.mood, now_ms);
  if (view == VIEW_DICE && app.coin) {
    const uint32_t age = now_ms - app.coin_t0_ms;
    const die_t c = coin_pose(now_ms, age, app.coin_side);
    eye_set_die(&s_eye_l, &c);
    ui_coin_show(!app.coin_side ? DICE_UI_WAITING : (age < DICE_ROLL_MS ? DICE_UI_ROLLING : DICE_UI_LANDED),
                 app.coin_side == COIN_HEADS);
  } else if (view == VIEW_DICE && !cool) {
    const uint32_t age = now_ms - app.dice_t0_ms;
    die_t a = dice_pose(0, now_ms, age, app.dice[0]), b = dice_pose(1, now_ms, age, app.dice[1]);
    eye_set_die(&s_eye_l, &a);
    eye_set_die(&s_eye_r, &b);
    ui_dice_show(!app.dice[0] ? DICE_UI_WAITING : (age < DICE_ROLL_MS ? DICE_UI_ROLLING : DICE_UI_LANDED),
                 app.dice[0] + app.dice[1]);
  } else if (view != VIEW_SETTINGS && view != VIEW_ALARMS && view != VIEW_ALARM_EDIT) {
    eye_set_params(&s_eye_l, &f.l);
    eye_set_params(&s_eye_r, &f.r);
  }
  zzz_update(now_ms, view == VIEW_FACE ? f.zzz : 0.0f);
  if (view == VIEW_FACE) props_update(&app.mood.current, FACE_CX, s_face_cy);
  else if (cool || worried) props_update(&app.mood.current, FACE_CX, LOW_CY);
  else props_update(view == VIEW_MUSIC ? &app.mood.current : NULL, FACE_CX, MUSIC_CY);
  ui_steps(view == VIEW_FACE ? talking_job_steps() : 0, talking_job_done(), color);
  ui_face_bar(view == VIEW_FACE && !missed && app.timer.phase != TIMER_READY ? timer_left(now_ms) : -1.0f);
}

void view_show(uint32_t now_ms) {
  static const struct { int u, cy; float scale; bool eyes; } PLACE[] = {
      [VIEW_DICE] = {54, 98, EYE_SCALE, true},
      [VIEW_FACE] = {EYE_SOCKET_U, FACE_CY, EYE_SCALE, true},
      [VIEW_CLOCK] = {22, 54, 0.85f, true},
      [VIEW_TIMER] = {EYE_SOCKET_U, 94, EYE_SCALE, true},
      [VIEW_SETTINGS] = {EYE_SOCKET_U, FACE_CY, EYE_SCALE, false},
      [VIEW_THEME] = {47, 98, EYE_SCALE * 0.9f, true},
      [VIEW_ALERT] = {54, 98, EYE_SCALE, true},
      [VIEW_STOPWATCH] = {22, 54, 0.85f, true},
      [VIEW_ALARMS] = {EYE_SOCKET_U, FACE_CY, EYE_SCALE, false},
      [VIEW_ALARM_EDIT] = {EYE_SOCKET_U, FACE_CY, EYE_SCALE, false},
      [VIEW_RINGING] = {54, 84, EYE_SCALE, true},
      [VIEW_QUESTION] = {28, 62, EYE_SCALE * 0.5f, true},
      [VIEW_SORRY] = {EYE_SOCKET_U, 96, EYE_SCALE, true},
      [VIEW_BATTERY] = {EYE_SOCKET_U, 96, EYE_SCALE, true},
      [VIEW_MUSIC] = {54, MUSIC_CY, EYE_SCALE, true},
  };
  const view_t view = view_current();
  gesture_consume(&app.gesture);  // a finger already down belongs to the screen it landed on
  if (!lvgl_port_lock(0)) return;
  view_draw(now_ms);
  const bool coin = view == VIEW_DICE && app.coin;
  const int u = PLACE[view].u, cy = view == VIEW_FACE ? s_face_cy : PLACE[view].cy;
  eye_place(&s_eye_l, coin ? FACE_CX : FACE_CX - u, cy, PLACE[view].scale);
  eye_place(&s_eye_r, FACE_CX + u, cy, PLACE[view].scale);
  const bool eyes = PLACE[view].eyes && !(view == VIEW_QUESTION && ui_question_is_long());
  eye_show(&s_eye_l, eyes);
  eye_show(&s_eye_r, eyes && !coin);
  ui_question_show(view == VIEW_QUESTION, THEMES[app.settings.theme].eye);
  if (view == VIEW_TIMER) {
    eye_place(&s_ghost_l, FACE_CX - u, cy, PLACE[view].scale);
    eye_place(&s_ghost_r, FACE_CX + u, cy, PLACE[view].scale);
  } else {
    ui_timer_show(TIMER_UI_NONE, false, 0);
  }
  eye_show(&s_ghost_l, view == VIEW_TIMER);
  eye_show(&s_ghost_r, view == VIEW_TIMER);
  if (view != VIEW_CLOCK) ui_clock_show(NULL, false, false);
  if (view != VIEW_DICE || coin) ui_dice_show(DICE_UI_NONE, 0);
  if (!coin) ui_coin_show(DICE_UI_NONE, false);
  static const char *const OVER[] = {[TIMER_FOCUS] = "Time for a break", [TIMER_BREAK] = "Break is over", [TIMER_PLAIN] = "Time is up"};
  ui_message_show(view == VIEW_ALERT ? OVER[app.alert] : NULL);
  ui_settings_show(app.alert || alarm_is_ringing() ? SET_NONE : app.set_page, &app.settings, board_on_computer());
  lvgl_port_unlock();
}

void view_go_to(page_t page, uint32_t now_ms) {
  app.page = page;
  ESP_LOGI(TAG, "page %d", page);
  view_show(now_ms);
}
