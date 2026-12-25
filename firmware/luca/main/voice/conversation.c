#include "voice/conversation.h"

#define SLOW_MS 2000

void conversation_start(conversation_t *c, uint32_t now_ms) {
  *c = (conversation_t){.phase = CONV_REACHING, .t0_ms = now_ms, .wifi_ms = now_ms};
}

void conversation_ready(conversation_t *c) {
  if (c->phase == CONV_ASKED) c->phase = CONV_OPEN;
}

void conversation_end(conversation_t *c) { c->phase = CONV_OFF; }

static conv_do_t stop(conversation_t *c, conv_do_t why) {
  conversation_end(c);
  return why;
}

conv_do_t conversation_poll(conversation_t *c, bool wifi, bool helper, uint32_t now_ms) {
  if (c->phase == CONV_OFF) return CONV_NOTHING;
  if (wifi && !c->wifi) c->wifi_ms = now_ms;
  c->wifi = wifi;
  if (c->phase == CONV_REACHING) {
    if (helper) {
      c->phase = CONV_ASKED;
      c->asked_ms = now_ms;
      return CONV_SAY_START;
    }
    if (!wifi) return now_ms - c->t0_ms >= CONV_WIFI_MS ? stop(c, CONV_NO_WIFI) : CONV_NOTHING;
    return now_ms - c->wifi_ms >= CONV_HELPER_MS ? stop(c, CONV_NO_HELPER) : CONV_NOTHING;
  }
  if (!helper) return stop(c, wifi ? CONV_NO_HELPER : CONV_NO_WIFI);
  if (c->phase == CONV_ASKED && now_ms - c->asked_ms >= CONV_READY_MS) return stop(c, CONV_NO_HELPER);
  if (now_ms - c->t0_ms >= CONV_LONGEST_MS) return stop(c, CONV_TOO_LONG);
  return CONV_NOTHING;
}

bool conversation_is_slow(const conversation_t *c, uint32_t now_ms) {
  return (c->phase == CONV_REACHING || c->phase == CONV_ASKED) && now_ms - c->t0_ms >= SLOW_MS;
}
