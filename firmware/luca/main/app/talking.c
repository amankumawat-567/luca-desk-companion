// A conversation with the helper, as Luca lives it: when to be connected,
// which face goes with what it hears and says, and what to do when it fails.
#include "app/app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board/buttons.h"
#include "board/speaker.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_random.h"
#include "link/link.h"
#include "link/wifi.h"
#include "time/clock.h"
#include "time/wifi_time.h"
#include "ui/theme.h"
#include "voice/conversation.h"
#include "voice/talk.h"
#include "voice/voice.h"

static const char *TAG = "luca-talking";

#define LINGER_MS 60000        // stays connected this long after a chat, on battery
#define SORRY_MS 5000
#define SILENT_MS (10 * 60000)  // after the voice limit is reached
#define LOOK_UP_MS 700          // at whoever said its name, before listening
#define STATE_EVERY_MS 1000
#define MESSAGES_AT_ONCE 6

typedef struct {
  bool charging, quiet;
  uint8_t brightness, volume, theme;
  page_t page;
  mood_t mood;
  focus_timer_t timer;
  alarm_list_t alarms;
  playing_t playing;
  char title[64];
} seen_t;  // what a state message is about, to spot a change

static struct {
  conversation_t conv;
  char session[16];
  bool was_asleep;         // when its name was said
  uint32_t link_count;     // of the connection that was greeted
  bool welcome;            // the helper answered
  bool thinking;
  uint32_t thinking_until_ms;
  uint32_t used_ms;        // when it last talked
  bool used;
  uint32_t silent_ms;      // when the voice limit was reached
  bool silent;

  char confirm[72];        // the question's id; empty: none
  uint32_t confirm_until_ms;

  char job[24];  // the one its dots are for
  int job_steps, job_done;

  const char *sorry;
  uint32_t sorry_ms;

  seen_t seen;
  uint32_t state_ms;
  uint32_t answered_at_ms;  // for the log
} s;

bool talking(void) { return s.conv.phase != CONV_OFF; }
bool talking_is_asking(void) { return s.confirm[0] != 0; }
const char *talking_sorry(void) { return s.sorry; }
int talking_job_steps(void) { return talking() && s.job[0] ? s.job_steps : 0; }
int talking_job_done(void) { return s.job_done; }

// ---------------------------------------------------------------------------
// What it tells the helper
// ---------------------------------------------------------------------------
static void send(cJSON *m) {
  char *text = cJSON_PrintUnformatted(m);
  if (text) link_send_text(text);
  cJSON_free(text);
  cJSON_Delete(m);
}

void talking_tell(cJSON *m) { send(m); }

static cJSON *message(const char *type) {
  cJSON *m = cJSON_CreateObject();
  cJSON_AddStringToObject(m, "type", type);
  return m;
}

static const char *mood_name(mood_t mood) {
  static const char *const NAMES[MOOD_COUNT] = {
      [MOOD_IDLE] = "content", [MOOD_DROWSY] = "sleepy", [MOOD_HAPPY] = "happy", [MOOD_SAD] = "sad",
      [MOOD_ASLEEP] = "asleep", [MOOD_ANNOYED] = "annoyed", [MOOD_CURIOUS] = "curious", [MOOD_EXCITED] = "excited",
      [MOOD_LOVE] = "love", [MOOD_VIBING] = "happy", [MOOD_BORED] = "bored"};
  return NAMES[mood] ? NAMES[mood] : "content";
}

static cJSON *state(mood_t mood, uint32_t now_ms) {
  static const char *const PAGES[] = {[PAGE_DICE] = "dice", [PAGE_FACE] = "face", [PAGE_MUSIC] = "music", [PAGE_CLOCK] = "clock", [PAGE_TIMER] = "timer", [PAGE_STOPWATCH] = "stopwatch"};
  static const char *const DAYS[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
  cJSON *o = cJSON_CreateObject();
  char text[40];
  if (clock_is_set()) {
    const struct tm t = clock_now();
    const size_t n = strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S%z", &t);
    if (n > 2) snprintf(text + n - 2, sizeof(text) - n + 2, ":%02d", abs(atoi(text + n - 2)));  // +0530 to +05:30
    cJSON_AddStringToObject(o, "time", text);
  }
  const wifi_time_status_t wifi = wifi_time_status();
  if (wifi.town[0]) cJSON_AddStringToObject(o, "town", wifi.town);
  if (board_on_computer()) cJSON_AddTrueToObject(o, "charging");  // it can't tell a plain charger from none
  cJSON_AddStringToObject(o, "page", PAGES[app.page]);
  cJSON_AddStringToObject(o, "mood", mood_name(mood));
  cJSON_AddNumberToObject(o, "volume", app.settings.volume * 100 / VOLUME_MAX);
  cJSON_AddNumberToObject(o, "brightness", app.settings.brightness * 100 / BRIGHTNESS_MAX);
  cJSON_AddStringToObject(o, "theme", THEMES[app.settings.theme].name);
  cJSON_AddBoolToObject(o, "quiet", app.settings.quiet);
  if (playing() != PLAYING_NONE) {
    cJSON *music = cJSON_AddObjectToObject(o, "music");
    cJSON_AddStringToObject(music, "title", playing_title());
    cJSON_AddBoolToObject(music, "playing", playing() != PLAYING_PAUSED);
  }
  cJSON *timers = cJSON_AddArrayToObject(o, "timers");
  if (app.timer.phase != TIMER_READY) {
    cJSON *t = cJSON_CreateObject();
    cJSON_AddStringToObject(t, "label", app.timer.phase == TIMER_FOCUS ? "focus" : (app.timer.phase == TIMER_BREAK ? "break" : app.timer_label));
    cJSON_AddNumberToObject(t, "seconds_left", focus_timer_left_ms(&app.timer, now_ms) / 1000);
    cJSON_AddBoolToObject(t, "paused", app.timer.paused);
    cJSON_AddItemToArray(timers, t);
  }
  cJSON *alarms = cJSON_AddArrayToObject(o, "alarms");
  for (int i = 0; i < app.alarms.count; i++) {
    const alarm_t *a = &app.alarms.at[i];
    cJSON *one = cJSON_CreateObject();
    cJSON_AddNumberToObject(one, "id", i + 1);
    snprintf(text, sizeof(text), "%02d:%02d", a->hour, a->minute);
    cJSON_AddStringToObject(one, "time", text);
    cJSON *days = cJSON_AddArrayToObject(one, "days");
    for (int d = 0; d < 7; d++) {
      if (a->days >> d & 1) cJSON_AddItemToArray(days, cJSON_CreateString(DAYS[d]));
    }
    cJSON_AddStringToObject(one, "label", a->label);
    cJSON_AddBoolToObject(one, "on", a->on);
    cJSON_AddItemToArray(alarms, one);
  }
  return o;
}

static void send_interrupt(void) {
  cJSON *m = message("interrupt");
  cJSON_AddStringToObject(m, "session", s.session);
  cJSON_AddNumberToObject(m, "turn", talk_turn());
  send(m);
}

static seen_t look(void) {
  seen_t v;
  memset(&v, 0, sizeof(v));
  v.charging = board_on_computer();
  v.quiet = app.settings.quiet;
  v.brightness = app.settings.brightness;
  v.volume = app.settings.volume;
  v.theme = app.settings.theme;
  v.page = app.page;
  v.mood = app.mood.playing;
  v.timer = app.timer;
  v.alarms = app.alarms;
  v.playing = playing();
  strncpy(v.title, playing_title(), sizeof(v.title) - 1);  // and zeros after it
  return v;
}

static void state_was_sent(uint32_t now_ms) {
  s.seen = look();
  s.state_ms = now_ms;
}

static void send_hello(uint32_t now_ms) {
  cJSON *m = message("hello");
  cJSON_AddNumberToObject(m, "protocol", 1);
  char firmware[64];
  snprintf(firmware, sizeof(firmware), "luca %.32s", esp_app_get_description()->version);
  cJSON_AddStringToObject(m, "firmware", firmware);
  cJSON_AddItemToArray(cJSON_AddArrayToObject(m, "sound"), cJSON_CreateString("pcm"));
  cJSON_AddItemToObject(m, "state", state(app.mood.playing, now_ms));
  send(m);
  state_was_sent(now_ms);
}

static void send_start(uint32_t now_ms) {
  snprintf(s.session, sizeof(s.session), "s%08lx", (unsigned long)esp_random());
  cJSON *m = message("session.start");
  cJSON_AddStringToObject(m, "session", s.session);
  cJSON_AddItemToObject(m, "state", state(s.was_asleep ? MOOD_ASLEEP : app.mood.playing, now_ms));
  send(m);
  state_was_sent(now_ms);
}

static void send_state_if_changed(uint32_t now_ms) {
  if (!s.welcome || now_ms - s.state_ms < STATE_EVERY_MS) return;
  const seen_t now = look();
  if (!memcmp(&now, &s.seen, sizeof(now))) return;
  cJSON *m = message("state");
  cJSON_AddItemToObject(m, "state", state(app.mood.playing, now_ms));
  send(m);
  state_was_sent(now_ms);
}

// ---------------------------------------------------------------------------
// Start and end
// ---------------------------------------------------------------------------
static void take_question_away(uint32_t now_ms) {
  if (!s.confirm[0]) return;
  s.confirm[0] = 0;
  view_show(now_ms);
}

static void over(uint32_t now_ms) {  // from here on it is only a face again
  conversation_end(&s.conv);
  talk_end();
  voice_tools_forget();
  s.thinking = false;
  s.used = true;
  s.used_ms = now_ms;
  mood_player_talk(&app.mood, MOOD_IDLE, now_ms);
  take_question_away(now_ms);
}

void talking_stop(const char *reason, uint32_t now_ms) {
  if (!talking()) return;
  if (s.conv.phase != CONV_REACHING) {
    cJSON *m = message("session.end");
    cJSON_AddStringToObject(m, "session", s.session);
    cJSON_AddStringToObject(m, "reason", reason);
    send(m);
  }
  ESP_LOGI(TAG, "ended: %s", reason);
  over(now_ms);
}

static void sorry(const char *text, uint32_t now_ms) {
  s.sorry = text;
  s.sorry_ms = now_ms;
  view_show(now_ms);
}

void talking_sorry_seen(uint32_t now_ms) {
  s.sorry = NULL;
  view_show(now_ms);
}

static void failed(conv_do_t why, uint32_t now_ms) {
  over(now_ms);
  if (why == CONV_NO_WIFI) {
    ESP_LOGW(TAG, "no Wi-Fi");
    mood_player_react(&app.mood, MOOD_DROWSY, 3500, now_ms);
    sound_play(&SND_NO_WIFI);
  } else if (why == CONV_NO_HELPER) {
    ESP_LOGW(TAG, "no helper");
    mood_player_show(&app.mood, MOOD_WORRIED, now_ms);
    sorry(link_state() == LINK_WRONG_TOKEN ? "My token is wrong" : "Try me in a minute", now_ms);
  }
}

bool talking_name(bool was_asleep, uint32_t now_ms) {
  if (app.settings.listen != LISTEN_TALK) return false;
  if (talking()) return true;
  if (s.silent && now_ms - s.silent_ms < SILENT_MS) {
    talk_end();
    return false;  // it said so once; until then it is a silent companion
  }
  s.silent = false;
  if (link_state() == LINK_NOT_SET || wifi_time_status().state == WIFI_TIME_OFF) {
    talk_end();
    return false;
  }
  s.sorry = NULL;
  if (settings_are_open()) app.set_page = SET_NONE;
  if (app.alarm_page != ALARM_PAGE_NONE) alarms_open(ALARM_PAGE_NONE, now_ms);
  if (app.page == PAGE_DICE) app.page = PAGE_FACE;  // the dice have its eyes
  view_show(now_ms);
  s.was_asleep = was_asleep;
  s.thinking = false;
  s.answered_at_ms = 0;
  conversation_start(&s.conv, now_ms);
  link_hurry();
  return true;
}

// ---------------------------------------------------------------------------
// What the helper says
// ---------------------------------------------------------------------------
static const char *text_in(const cJSON *m, const char *key) {
  const char *v = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(m, key));
  return v ? v : "";
}

static float number_in(const cJSON *m, const char *key) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(m, key);
  return cJSON_IsNumber(v) ? (float)v->valuedouble : 0;
}

static float within(float v, float min, float max) { return v < min ? min : (v > max ? max : v); }

static void show_face(const cJSON *m, uint32_t now_ms) {
  static const struct { const char *name; mood_t mood; } FACES[] = {
      {"listening", MOOD_LISTENING}, {"curious", MOOD_CURIOUS}, {"excited", MOOD_EXCITED}, {"love", MOOD_LOVE},
      {"happy", MOOD_HAPPY}, {"gentle", MOOD_LISTENING}, {"sleepy", MOOD_DROWSY},
      {"surprised", MOOD_SURPRISED}, {"laughing", MOOD_LAUGHING}, {"crying", MOOD_CRYING}, {"confused", MOOD_CONFUSED},
      {"proud", MOOD_PROUD}, {"shy", MOOD_SHY}, {"wink", MOOD_WINK}, {"cool", MOOD_COOL}, {"worried", MOOD_WORRIED},
      {"starstruck", MOOD_STARSTRUCK}};
  const char *name = text_in(m, "name");
  const uint32_t ms = (uint32_t)(within(number_in(m, "seconds"), 0.5f, 60) * 1000);
  if (!strcmp(name, "thinking")) {
    s.thinking = true;
    s.thinking_until_ms = now_ms + ms;
    return;
  }
  for (size_t i = 0; i < sizeof(FACES) / sizeof(FACES[0]); i++) {
    if (!strcmp(name, FACES[i].name)) mood_player_react(&app.mood, FACES[i].mood, ms, now_ms);
  }
}

static void run_tool(const cJSON *m, uint32_t now_ms) {
  static char text[400];
  const bool ok = voice_tool(text_in(m, "name"), cJSON_GetObjectItemCaseSensitive(m, "args"), text, sizeof(text), now_ms);
  cJSON *r = message("tool.result");
  cJSON_AddStringToObject(r, "call", text_in(m, "call"));
  cJSON_AddBoolToObject(r, "ok", ok);
  cJSON_AddStringToObject(r, "text", text);
  send(r);
}

static void ask(const cJSON *m, uint32_t now_ms) {
  const char *id = text_in(m, "confirm");
  if (!id[0] || strlen(id) >= sizeof(s.confirm)) return;
  strcpy(s.confirm, id);
  s.confirm_until_ms = now_ms + (uint32_t)(within(number_in(m, "seconds"), 1, 60) * 1000);
  ui_question_set(text_in(m, "text"));
  view_show(now_ms);
}

static void problem(const cJSON *m, uint32_t now_ms) {
  const char *code = text_in(m, "code");
  ESP_LOGW(TAG, "helper: %.32s", code);
  if (!talking()) return;
  if (!strcmp(code, "limit_reached")) {
    over(now_ms);
    s.silent = true;
    s.silent_ms = now_ms;
    sorry("I've run out of talk for now", now_ms);
  } else if (!strcmp(code, "starting")) {
    failed(CONV_NO_HELPER, now_ms);
  }
}

// It may start or change at any time, also long after the chat.
static void music(const cJSON *m, uint32_t now_ms) {
  if (!strcmp(text_in(m, "type"), "music.play")) {
    const cJSON *track = cJSON_GetObjectItemCaseSensitive(m, "track");
    if (!playing_start(text_in(track, "track_id"), text_in(track, "title"), text_in(m, "url"), text_in(track, "style"), !strcmp(text_in(track, "source"), "youtube"), now_ms)) ESP_LOGW(TAG, "no use for that link");
    return;
  }
  const char *action = text_in(m, "action");
  if (!strcmp(action, "pause")) playing_pause(now_ms);
  else if (!strcmp(action, "resume")) playing_resume(now_ms);
  else if (!strcmp(action, "stop")) playing_stop(now_ms);
}

// The dots of a job at work. One that is over leaves them to the next.
static void job(const cJSON *m) {
  const char *id = text_in(m, "job"), *status = text_in(m, "status");
  const bool works = !strcmp(status, "running") || !strcmp(status, "waiting_for_you");
  if (works) {
    snprintf(s.job, sizeof(s.job), "%s", id);
    s.job_steps = (int)number_in(m, "of");
    s.job_done = (int)number_in(m, "done");
  } else if (!strcmp(s.job, id)) {
    s.job[0] = 0;
  }
}

// Something to tell: a soft sound and a face. It waits to be asked.
static void chime(const cJSON *m, uint32_t now_ms) {
  if (talking() || alarm_is_ringing() || app.alert) return;
  const char *reason = text_in(m, "reason");
  if (!strcmp(reason, "failed")) mood_player_show(&app.mood, MOOD_WORRIED, now_ms);
  else if (!strcmp(reason, "question")) mood_player_react(&app.mood, MOOD_CURIOUS, 3000, now_ms);
  else mood_player_show(&app.mood, MOOD_PROUD, now_ms);
  sound_play(&SND_CHIME);
  ESP_LOGI(TAG, "chime");
}

static void read_message(const char *text, uint32_t now_ms) {
  cJSON *m = cJSON_Parse(text);
  const char *type = text_in(m, "type");
  if (!strcmp(type, "welcome")) {
    s.welcome = true;
    ESP_LOGI(TAG, "connected");
  } else if (!strcmp(type, "error")) {
    problem(m, now_ms);
  } else if (!strcmp(type, "music.play") || !strcmp(type, "music.control")) {
    if (s.welcome) music(m, now_ms);
  } else if (!strcmp(type, "job")) {
    job(m);
  } else if (!strcmp(type, "chime")) {
    chime(m, now_ms);
  } else if (!talking()) {
    // Late words from a chat that is over.
  } else if (!strcmp(type, "face")) {
    show_face(m, now_ms);
  } else if (!strcmp(type, "mood.nudge")) {
    mood_model_nudge(&app.mood.feels, number_in(m, "by"));
  } else if (!strcmp(type, "confirm.ask")) {
    ask(m, now_ms);
  } else if (!strcmp(type, "confirm.close")) {
    if (!strcmp(text_in(m, "confirm"), s.confirm)) take_question_away(now_ms);
  } else if (strcmp(text_in(m, "session"), s.session)) {
    // Not this chat.
  } else if (!strcmp(type, "session.ready")) {
    conversation_ready(&s.conv);
    talk_ready();
    ESP_LOGI(TAG, "ready after %lums", (unsigned long)(now_ms - s.conv.t0_ms));
  } else if (!strcmp(type, "session.close")) {
    ESP_LOGI(TAG, "closed: %.16s", text_in(m, "reason"));
    over(now_ms);
  } else if (!strcmp(type, "voice.start")) {
    talk_turn_started((int)number_in(m, "turn"));
  } else if (!strcmp(type, "voice.end")) {
    talk_turn_ended((int)number_in(m, "turn"));
  } else if (!strcmp(type, "voice.stop")) {
    talk_stop_voice((int)number_in(m, "turn"));
  } else if (!strcmp(type, "tool.call")) {
    run_tool(m, now_ms);
  }
  cJSON_Delete(m);
}

// ---------------------------------------------------------------------------
// Touches while it talks. True if that was all the touch was for.
// ---------------------------------------------------------------------------
bool talking_touch(gesture_type_t g, uint32_t now_ms) {
  if (s.confirm[0] && view_current() == VIEW_QUESTION) {
    const int answer = g == GESTURE_TAP ? ui_question_at(app.gesture.press_x, app.gesture.press_y) : -1;
    if (answer >= 0) {
      cJSON *m = message("confirm.answer");
      cJSON_AddStringToObject(m, "confirm", s.confirm);
      cJSON_AddBoolToObject(m, "yes", answer == 1);
      send(m);
      sound_play(&SND_TAP);
      take_question_away(now_ms);
    }
    return g < GESTURE_SWIPE_UP;  // a swipe ends the chat, as ever
  }
  if (g == GESTURE_TAP && talk_speaking()) {
    send_interrupt();
    talk_stop_voice(0);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Every frame
// ---------------------------------------------------------------------------
#if LUCA_SELFTEST == 12
bool selftest_on_battery;
#define board_on_computer() (!selftest_on_battery)
#endif

static void connect(uint32_t now_ms) {
  const wifi_time_state_t w = wifi_time_status().state;
  const bool able = app.settings.listen == LISTEN_TALK && link_state() != LINK_NOT_SET && w != WIFI_TIME_SETUP && app.set_page != SET_WIFI;
  const bool want = able && (talking() || playing_needs_wifi() || board_on_computer() || (s.used && now_ms - s.used_ms < LINGER_MS));
  if (!want && s.used && now_ms - s.used_ms >= LINGER_MS) s.used = false;  // before the clock comes round again
  wifi_time_stay_on(want);
  link_want(want);
  wifi_quick(talking() || playing_needs_wifi());
  if (link_state() != LINK_OPEN || link_count() != s.link_count) s.welcome = false;
  if (link_state() == LINK_OPEN && link_count() != s.link_count) {
    s.link_count = link_count();
    send_hello(now_ms);
  }
}

static void faces(uint32_t now_ms) {
  mood_t face = MOOD_LISTENING;
  if (talk_speaking()) {
    face = MOOD_SPEAKING;
    s.thinking = false;
    mood_player_voice(&app.mood, talk_loudness());
    if (!s.answered_at_ms) ESP_LOGI(TAG, "speaking %lums after its name", (unsigned long)(now_ms - s.conv.t0_ms));
    s.answered_at_ms = now_ms;
  } else if (now_ms - s.conv.t0_ms < LOOK_UP_MS) {
    face = MOOD_IDLE;
  } else if (s.thinking && (int32_t)(s.thinking_until_ms - now_ms) > 0) {
    face = MOOD_THINKING;
  } else if (conversation_is_slow(&s.conv, now_ms)) {
    face = MOOD_THINKING;
  }
  // A smile is shown whole, even while it speaks.
  if (face != MOOD_IDLE && mood_player_is_reacting(&app.mood, now_ms)) face = MOOD_IDLE;
  mood_player_talk(&app.mood, face, now_ms);
}

void talking_init(void) {
  if (!talk_init()) ESP_LOGE(TAG, "no memory");
  link_init(talk_sound);
}

void talking_tick(uint32_t now_ms) {
  talk_allow(app.settings.listen == LISTEN_TALK && link_state() != LINK_NOT_SET);
  if (talking() && app.settings.listen != LISTEN_TALK) talking_stop("off", now_ms);
  if (talking() && (alarm_is_ringing() || app.alert)) talking_stop("alarm", now_ms);
  connect(now_ms);
  speaker_music_hush(talking());  // or it would hear the singer, not you
  speaker_music_hold(talking() && playing_is_song());  // a station goes on without you

  char *text;
  for (int i = 0; i < MESSAGES_AT_ONCE && (text = link_take()); i++) {
    read_message(text, now_ms);
    free(text);
  }

  const conv_do_t next = conversation_poll(&s.conv, wifi_joined(), s.welcome, now_ms);
  if (next == CONV_SAY_START) send_start(now_ms);
  else if (next != CONV_NOTHING) failed(next, now_ms);
  if (talk_take_cut_in() && talking()) send_interrupt();
  talk_pump();

  if (talking()) {
    faces(now_ms);
    mood_player_stay_awake(&app.mood, now_ms);
  }
  send_state_if_changed(now_ms);
  if (s.confirm[0] && (int32_t)(now_ms - s.confirm_until_ms) >= 0) take_question_away(now_ms);  // the helper takes it as a no
  if (s.sorry && now_ms - s.sorry_ms >= SORRY_MS) talking_sorry_seen(now_ms);
}
