// What can be done to Luca by voice. The helper asks; everything it sends is
// checked here, and the answer is a short sentence for the model.
#include "app/app.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "board/display.h"
#include "board/speaker.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "face/dice.h"
#include "time/clock.h"
#include "ui/theme.h"

static const char *TAG = "luca-tools";

typedef struct {
  char *text;
  size_t size;
} answer_t;

static bool say(answer_t *a, bool ok, const char *format, ...) {
  va_list args;
  va_start(args, format);
  vsnprintf(a->text, a->size, format, args);
  va_end(args);
  return ok;
}

// ---------------------------------------------------------------------------
// Undo: how things were before the last change made by voice.
// ---------------------------------------------------------------------------
typedef enum { CHANGED_NOTHING, CHANGED_TIMER, CHANGED_ALARMS, CHANGED_STOPWATCH, CHANGED_SETTINGS } changed_t;
static struct {
  changed_t what;
  focus_timer_t timer;
  char timer_label[TIMER_LABEL];
  alarm_list_t alarms;
  stopwatch_t stopwatch;
  settings_t settings;
} s_before;

static void remember(changed_t what) {
  s_before.what = what;
  s_before.timer = app.timer;
  memcpy(s_before.timer_label, app.timer_label, sizeof(app.timer_label));
  s_before.alarms = app.alarms;
  s_before.stopwatch = app.stopwatch;
  s_before.settings = app.settings;
}

static void use_settings(uint32_t now_ms) {
  speaker_set_volume(app.settings.volume);
  speaker_set_quiet(app.settings.quiet);
  backlight_set(app.settings.brightness, 0);
  if (lvgl_port_lock(0)) {
    view_apply_theme();
    lvgl_port_unlock();
  }
  view_show(now_ms);
}

static void go_to(page_t page, uint32_t now_ms);
static void show_alarms(int which, uint32_t now_ms);

static bool undo(answer_t *a, uint32_t now_ms) {
  const changed_t what = s_before.what;
  s_before.what = CHANGED_NOTHING;
  switch (what) {
    case CHANGED_TIMER:
      app.timer = s_before.timer;
      memcpy(app.timer_label, s_before.timer_label, sizeof(app.timer_label));
      go_to(PAGE_TIMER, now_ms);
      return say(a, true, app.timer.phase ? "The timer is back as it was" : "The timer is off again");
    case CHANGED_ALARMS:
      app.alarms = s_before.alarms;
      alarms_save();
      show_alarms(0, now_ms);
      return say(a, true, "The alarms are back as they were");
    case CHANGED_STOPWATCH:
      app.stopwatch = s_before.stopwatch;
      go_to(PAGE_STOPWATCH, now_ms);
      return say(a, true, "The stopwatch is back as it was");
    case CHANGED_SETTINGS:
      app.settings.brightness = s_before.settings.brightness;
      app.settings.volume = s_before.settings.volume;
      app.settings.theme = s_before.settings.theme;
      app.settings.quiet = s_before.settings.quiet;
      use_settings(now_ms);
      return say(a, true, "The setting is back as it was");
    default: return say(a, false, "There is nothing to undo.");
  }
}

// ---------------------------------------------------------------------------
// Showing what was done: the screen goes where it happened.
// ---------------------------------------------------------------------------
static void go_to(page_t page, uint32_t now_ms) {
  if (app.alarm_page != ALARM_PAGE_NONE) alarms_open(ALARM_PAGE_NONE, now_ms);
  if (app.page != page) view_go_to(page, now_ms);
}

static void show_alarms(int which, uint32_t now_ms) {  // with this one in view
  app.page = PAGE_CLOCK;
  app.alarm_top = which >= UI_ALARM_ROWS ? which - UI_ALARM_ROWS + 1 : 0;
  alarms_open(ALARM_PAGE_LIST, now_ms);
}

// ---------------------------------------------------------------------------
// Inputs
// ---------------------------------------------------------------------------
static bool number(const cJSON *args, const char *key, int min, int max, int *out) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(args, key);
  if (!cJSON_IsNumber(v) || !(v->valuedouble >= min && v->valuedouble <= max)) return false;
  *out = (int)lround(v->valuedouble);
  return true;
}

// Only what the screen has letters for; `fallback` if nothing is left.
static void label(const cJSON *args, const char *fallback, char *out, size_t size) {
  const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(args, "label"));
  size_t n = 0;
  for (; s && *s && n + 1 < size; s++) {
    if (*s >= ' ' && *s <= '~' && (n || *s != ' ')) out[n++] = *s;
  }
  out[n] = 0;
  if (!n) snprintf(out, size, "%s", fallback);
}

static void time_text(int seconds, char *out, size_t size) {
  if (seconds >= 3600) snprintf(out, size, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
  else snprintf(out, size, "%d:%02d", seconds / 60, seconds % 60);
}

// ---------------------------------------------------------------------------
// The tools
// ---------------------------------------------------------------------------
static bool timer_tool(const char *what, const cJSON *args, answer_t *a, uint32_t now_ms) {
  char left[16];
  if (!strcmp(what, "start")) {
    int seconds;
    if (!number(args, "seconds", 5, 86400, &seconds)) return say(a, false, "A timer is 5 seconds to 24 hours.");
    const bool replaced = app.timer.phase != TIMER_READY;
    remember(CHANGED_TIMER);
    timer_start_plain(seconds * 1000, now_ms);
    label(args, "", app.timer_label, sizeof(app.timer_label));
    go_to(PAGE_TIMER, now_ms);
    time_text(seconds, left, sizeof(left));
    return say(a, true, "Timer running, %s%s", left, replaced ? ". It replaced the one that was running" : "");
  }
  if (app.timer.phase == TIMER_READY) return say(a, false, "No timer is running.");
  if (!strcmp(what, "stop")) {
    remember(CHANGED_TIMER);
    focus_timer_reset(&app.timer);
    go_to(PAGE_TIMER, now_ms);
    return say(a, true, "Timer stopped");
  }
  const bool pause = !strcmp(what, "pause");
  if (!pause && strcmp(what, "resume")) return say(a, false, "Luca does not know that tool.");
  if (app.timer.paused != pause) {
    remember(CHANGED_TIMER);
    focus_timer_toggle(&app.timer, now_ms);
  }
  go_to(PAGE_TIMER, now_ms);
  time_text(focus_timer_left_ms(&app.timer, now_ms) / 1000, left, sizeof(left));
  return say(a, true, "Timer %s, %s left", pause ? "paused" : "running", left);
}

static bool focus_start(const cJSON *args, answer_t *a, uint32_t now_ms) {
  int minutes;
  if (!number(args, "minutes", FOCUS_STEP_MIN, FOCUS_MAX_MIN, &minutes)) {
    return say(a, false, "A focus session is %d to %d minutes.", FOCUS_STEP_MIN, FOCUS_MAX_MIN);
  }
  remember(CHANGED_TIMER);
  app.timer_label[0] = 0;
  focus_timer_start(&app.timer, TIMER_FOCUS, minutes * 60000, now_ms);
  sound_play(&SND_FOCUS_START);
  go_to(PAGE_TIMER, now_ms);
  return say(a, true, "Focus session running, %d minutes", minutes);
}

static const char *const DAYS[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};

static bool read_days(const cJSON *list, uint8_t *days) {
  *days = 0;
  if (!list) return true;
  if (!cJSON_IsArray(list)) return false;
  const cJSON *one;
  cJSON_ArrayForEach(one, list) {
    const char *s = cJSON_GetStringValue(one);
    int d = 0;
    while (s && d < 7 && strcmp(s, DAYS[d])) d++;
    if (!s || d == 7) return false;
    *days |= (uint8_t)(1 << d);
  }
  return true;
}

static void alarm_text(const alarm_t *a, char *out, size_t size) {
  size_t n = (size_t)snprintf(out, size, "%02d:%02d %s", a->hour, a->minute, a->label);
  if (!a->days) snprintf(out + n, size - n, ", once");
  for (int k = 1; k <= 7 && a->days; k++) {
    if (a->days >> (k % 7) & 1) n += (size_t)snprintf(out + n, size - n, " %s", DAYS[k % 7]);
  }
}

static bool alarm_set(const cJSON *args, answer_t *a, uint32_t now_ms) {
  alarm_t alarm = {.on = 1};
  const char *when = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(args, "time"));
  int hour, minute, used = 0;
  if (!when || sscanf(when, "%2d:%2d%n", &hour, &minute, &used) != 2 || used != 5 || when[used] || hour < 0 ||
      hour > 23 || minute < 0 || minute > 59) {
    return say(a, false, "The time must be like 07:30.");
  }
  if (!read_days(cJSON_GetObjectItemCaseSensitive(args, "days"), &alarm.days)) return say(a, false, "Those days are not right.");
  if (!clock_is_set()) return say(a, false, "Luca's clock is not set yet, so alarms can't ring.");
  alarm.hour = (uint8_t)hour;
  alarm.minute = (uint8_t)minute;
  label(args, "Alarm", alarm.label, sizeof(alarm.label));

  alarm_list_t next = app.alarms;
  int at = -1;
  for (int i = 0; i < next.count; i++) {  // the same one again, or one that has rung and is done
    const alarm_t *b = &next.at[i];
    if (b->hour == alarm.hour && b->minute == alarm.minute && b->days == alarm.days) at = i;
  }
  for (int i = 0; i < next.count && at < 0 && next.count == ALARM_MAX; i++) {
    if (!next.at[i].on && !next.at[i].days) at = i;
  }
  if (at >= 0) next.at[at] = alarm;
  else if ((at = alarm_add(&next, &alarm)) < 0) return say(a, false, "There is only room for %d alarms. Turn one off or delete it first.", ALARM_MAX);
  remember(CHANGED_ALARMS);
  app.alarms = next;
  alarms_save();
  show_alarms(at, now_ms);
  char text[64];
  alarm_text(&alarm, text, sizeof(text));
  // "Tomorrow" said after midnight may be a day off, so say when it will be.
  const time_t now = time(NULL), rings = alarm_next(&alarm, now);
  struct tm t, today;
  localtime_r(&rings, &t);
  localtime_r(&now, &today);
  const bool same = t.tm_yday == today.tm_yday;
  return say(a, true, "Alarm set: %s. It rings %s%s", text, same ? "later today, " : "next on ", DAYS[t.tm_wday]);
}

static bool alarm_list(answer_t *a, uint32_t now_ms) {
  show_alarms(0, now_ms);
  if (!app.alarms.count) return say(a, true, "There are no alarms.");
  size_t n = 0;
  for (int i = 0; i < app.alarms.count && n < a->size; i++) {
    char text[64];
    alarm_text(&app.alarms.at[i], text, sizeof(text));
    n += (size_t)snprintf(a->text + n, a->size - n, "%s%d: %s (%s)", i ? "; " : "", i + 1, text, app.alarms.at[i].on ? "on" : "off");
  }
  return true;
}

// One that rings once has no more use when it is off, so it goes.
static bool alarm_off(const cJSON *args, answer_t *a, uint32_t now_ms) {
  int i;
  if (!number(args, "alarm", 1, app.alarms.count, &i)) return say(a, false, "There is no such alarm.");
  char text[64];
  const alarm_t was = app.alarms.at[i - 1];
  alarm_text(&was, text, sizeof(text));
  remember(CHANGED_ALARMS);
  if (was.days) app.alarms.at[i - 1].on = 0;
  else alarm_remove(&app.alarms, i - 1);
  alarms_save();
  show_alarms(0, now_ms);
  return say(a, true, "%s: %s", was.days ? "Switched off" : "Deleted", text);
}

static bool stopwatch_tool(const char *what, answer_t *a, uint32_t now_ms) {
  const bool start = !strcmp(what, "start"), pause = !strcmp(what, "pause"), reset = !strcmp(what, "reset");
  if (!start && !pause && !reset && strcmp(what, "check")) return say(a, false, "Luca does not know that tool.");
  if (reset || (start && !app.stopwatch.running) || (pause && app.stopwatch.running)) {
    remember(CHANGED_STOPWATCH);
    if (reset) stopwatch_reset(&app.stopwatch);
    else stopwatch_toggle(&app.stopwatch, esp_timer_get_time() / 1000);
  }
  go_to(PAGE_STOPWATCH, now_ms);
  char text[16];
  time_text((int)(app_stopwatch_ms() / 1000), text, sizeof(text));
  return say(a, true, "Stopwatch %s at %s", app.stopwatch.running ? "running" : "stopped", text);
}

static bool set_tool(const char *name, const cJSON *args, answer_t *a, uint32_t now_ms) {
  const cJSON *value = cJSON_GetObjectItemCaseSensitive(args, "value");
  int v;
  if (!strcmp(name, "theme.set")) {
    const char *want = cJSON_GetStringValue(value);
    for (int i = 0; want && i < THEME_COUNT; i++) {
      if (strcasecmp(want, THEMES[i].name)) continue;
      remember(CHANGED_SETTINGS);
      app.settings.theme = (uint8_t)i;
      use_settings(now_ms);
      return say(a, true, "The theme is %s", THEMES[i].name);
    }
    return say(a, false, "The themes are %s, %s and %s.", THEMES[0].name, THEMES[1].name, THEMES[2].name);
  }
  if (!strcmp(name, "quiet.set")) {
    if (!cJSON_IsBool(value)) return say(a, false, "Quiet mode is on or off.");
    remember(CHANGED_SETTINGS);
    app.settings.quiet = cJSON_IsTrue(value);
    use_settings(now_ms);
    return say(a, true, app.settings.quiet ? "Quiet mode is on: no chirps, but alarms still ring" : "Quiet mode is off");
  }
  if (!number(args, "value", 0, 100, &v)) return say(a, false, "It goes from 0 to 100.");
  remember(CHANGED_SETTINGS);
  if (!strcmp(name, "brightness.set")) {
    app.settings.brightness = (uint8_t)(v * BRIGHTNESS_MAX / 100);
    use_settings(now_ms);
    return say(a, true, "Brightness is %d%%", v);
  }
  app.settings.volume = (uint8_t)((v * VOLUME_MAX + 50) / 100);
  if (v > 0 && !app.settings.volume) app.settings.volume = 1;
  use_settings(now_ms);
  volume_show(now_ms);
  return say(a, true, "Volume is %d%%", app.settings.volume * 100 / VOLUME_MAX);
}

static bool music_tool(const char *what, answer_t *a, uint32_t now_ms) {
  const bool pause = !strcmp(what, "pause"), stop = !strcmp(what, "stop");
  if (!pause && !stop && strcmp(what, "resume")) return say(a, false, "Luca does not know that tool.");
  if (!(pause ? playing_pause(now_ms) : (stop ? playing_stop(now_ms) : playing_resume(now_ms)))) return say(a, false, "There is no music.");
  if (!stop) go_to(PAGE_MUSIC, now_ms);
  return say(a, true, stop ? "The music is off" : (pause ? "The music is paused" : "The music goes on"));
}

static bool chance(bool coin, answer_t *a, uint32_t now_ms) {
  app.coin = coin;
  if (coin) flip_coin(now_ms);
  else roll_dice(now_ms);
  if (app.alarm_page != ALARM_PAGE_NONE) alarms_open(ALARM_PAGE_NONE, now_ms);
  view_go_to(PAGE_DICE, now_ms);
  if (coin) return say(a, true, "It landed on %s", app.coin_side == COIN_HEADS ? "heads" : "tails");
  return say(a, true, "Rolled %d and %d, %d in all", app.dice[0], app.dice[1], app.dice[0] + app.dice[1]);
}

static bool run(const char *name, const cJSON *args, answer_t *a, uint32_t now_ms) {
  if (!strncmp(name, "timer.", 6)) return timer_tool(name + 6, args, a, now_ms);
  if (!strncmp(name, "stopwatch.", 10)) return stopwatch_tool(name + 10, a, now_ms);
  if (!strncmp(name, "music.", 6)) return music_tool(name + 6, a, now_ms);
  if (!strcmp(name, "focus.start")) return focus_start(args, a, now_ms);
  if (!strcmp(name, "alarm.set")) return alarm_set(args, a, now_ms);
  if (!strcmp(name, "alarm.list")) return alarm_list(a, now_ms);
  if (!strcmp(name, "alarm.off")) return alarm_off(args, a, now_ms);
  if (!strcmp(name, "dice.roll")) return chance(false, a, now_ms);
  if (!strcmp(name, "coin.flip")) return chance(true, a, now_ms);
  if (!strcmp(name, "theme.set") || !strcmp(name, "quiet.set") || !strcmp(name, "brightness.set") || !strcmp(name, "volume.set")) {
    return set_tool(name, args, a, now_ms);
  }
  if (!strcmp(name, "undo")) return undo(a, now_ms);
  return say(a, false, "Luca does not know that tool.");
}

bool voice_tool(const char *name, const cJSON *args, char *text, size_t size, uint32_t now_ms) {
  answer_t a = {text, size};
  text[0] = 0;
  const bool ok = run(name, args, &a, now_ms);
  ESP_LOGI(TAG, "%s %s", name, ok ? "ok" : "refused");
  return ok;
}

// The undo is for what was just said, not for something from this morning.
void voice_tools_forget(void) { s_before.what = CHANGED_NOTHING; }
