#include "app/app.h"

#include "board/buttons.h"
#include "board/display.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "face/dice.h"
#include "face/eye_model.h"
#include "face/zzz.h"
#include "time/clock.h"
#include "time/wifi_time.h"
#include "ui/theme.h"

static const char *TAG = "luca-view";

// Where the face sits. Keep everything at least 24px from the edges: this LCD
// shows noise there when rotated.
#define FACE_CX (SCREEN_W / 2)
#define FACE_CY (SCREEN_H / 2)
#define EYE_SOCKET_U 52  // each eye's distance from the middle: 26 eye units

static eye_t s_eye_l, s_eye_r;

// The timer page's empty eyes, behind the ones that drain.
#define GHOST_W 104
#define GHOST_H 104
static eye_t s_ghost_l, s_ghost_r;
static uint8_t s_ghost_buf_l[GHOST_W * GHOST_H] __attribute__((aligned(4)));
static uint8_t s_ghost_buf_r[GHOST_W * GHOST_H] __attribute__((aligned(4)));

// A8 alpha masks the eyes are rasterised into (~21 KB each).
static uint8_t s_eye_buf_l[EYE_CANVAS_W * EYE_CANVAS_H] __attribute__((aligned(4)));
static uint8_t s_eye_buf_r[EYE_CANVAS_W * EYE_CANVAS_H] __attribute__((aligned(4)));

view_t view_current(void) {
  if (app.alert) return VIEW_ALERT;
  if (app.set_page == SET_THEME) return VIEW_THEME;
  if (app.set_page != SET_NONE) return VIEW_SETTINGS;
  if (app.page == PAGE_DICE) return VIEW_DICE;
  if (app.page == PAGE_CLOCK) return VIEW_CLOCK;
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
  eye_create(&s_eye_l, scr, lx, y, +1.0f, s_eye_buf_l, EYE_CANVAS_W, EYE_CANVAS_H);
  eye_create(&s_eye_r, scr, rx, y, -1.0f, s_eye_buf_r, EYE_CANVAS_W, EYE_CANVAS_H);
  zzz_create(scr, FACE_CX, FACE_CY);
  ui_create(scr);
}

void view_apply_theme(void) {
  const theme_t *t = &THEMES[app.settings.theme];
  mood_player_set_shape(t->w, t->h, t->n);
  eye_set_color(&s_eye_l, t->eye);
  eye_set_color(&s_eye_r, t->eye);
  zzz_set_color(t->eye);
  ui_set_theme(app.settings.theme);
}

static float timer_left(uint32_t now_ms) {  // 0..1
  return app.timer.total_ms ? (float)focus_timer_left_ms(&app.timer, now_ms) / app.timer.total_ms : 0.0f;
}

void view_draw(uint32_t now_ms) {
  const view_t view = view_current();
  face_params_t f = app.mood.current;
  if (view == VIEW_THEME) f = mood_player_idle(&app.mood, now_ms);
  if (view == VIEW_ALERT) f = alert_pose((now_ms - app.alert_t0_ms) % ALERT_CYCLE_MS);
  if (view == VIEW_TIMER) {
    float fill = 1.0f - timer_left(now_ms);  // a break fills them back up
    if (app.timer.phase == TIMER_FOCUS) fill = timer_left(now_ms);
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
    if (view == VIEW_CLOCK) ui_clock_show(&t, clock_is_set());
    else ui_time_set(&t);
  }
  if (app.set_page == SET_WIFI) {
    wifi_time_status_t w = wifi_time_status();
    ui_wifi_set(&w);
  }
  if (view == VIEW_DICE) {
    const uint32_t age = now_ms - app.dice_t0_ms;
    die_t a = dice_pose(0, now_ms, age, app.dice[0]), b = dice_pose(1, now_ms, age, app.dice[1]);
    eye_set_die(&s_eye_l, &a);
    eye_set_die(&s_eye_r, &b);
    ui_dice_show(!app.dice[0] ? DICE_UI_WAITING : (age < DICE_ROLL_MS ? DICE_UI_ROLLING : DICE_UI_LANDED),
                 app.dice[0] + app.dice[1]);
  } else if (view != VIEW_SETTINGS) {
    eye_set_params(&s_eye_l, &f.l);
    eye_set_params(&s_eye_r, &f.r);
  }
  zzz_update(now_ms, view == VIEW_FACE ? f.zzz : 0.0f);
  ui_face_bar(view == VIEW_FACE && app.timer.phase != TIMER_READY ? timer_left(now_ms) : -1.0f);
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
  };
  const view_t view = view_current();
  gesture_consume(&app.gesture);  // a finger already down belongs to the screen it landed on
  if (!lvgl_port_lock(0)) return;
  const int u = PLACE[view].u, cy = PLACE[view].cy;
  view_draw(now_ms);
  eye_place(&s_eye_l, FACE_CX - u, cy, PLACE[view].scale);
  eye_place(&s_eye_r, FACE_CX + u, cy, PLACE[view].scale);
  eye_show(&s_eye_l, PLACE[view].eyes);
  eye_show(&s_eye_r, PLACE[view].eyes);
  if (view == VIEW_TIMER) {
    eye_place(&s_ghost_l, FACE_CX - u, cy, PLACE[view].scale);
    eye_place(&s_ghost_r, FACE_CX + u, cy, PLACE[view].scale);
  } else {
    ui_timer_show(TIMER_UI_NONE, false, 0);
  }
  eye_show(&s_ghost_l, view == VIEW_TIMER);
  eye_show(&s_ghost_r, view == VIEW_TIMER);
  if (view != VIEW_CLOCK) ui_clock_show(NULL, false);
  if (view != VIEW_DICE) ui_dice_show(DICE_UI_NONE, 0);
  ui_message_show(!app.alert ? NULL : (app.alert == TIMER_FOCUS ? "Time for a break" : "Break is over"));
  ui_settings_show(app.alert ? SET_NONE : app.set_page, &app.settings, board_charging());
  lvgl_port_unlock();
}

void view_go_to(page_t page, uint32_t now_ms) {
  app.page = page;
  ESP_LOGI(TAG, "page %d", page);
  view_show(now_ms);
}
