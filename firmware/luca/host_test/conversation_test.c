#include <assert.h>
#include "voice/conversation.h"

#define T0 4294965000u  // so the clock wraps on the way

// Polls every 30ms from `from` on, and says when the answer stopped being nothing.
static uint32_t until(conversation_t *c, bool wifi, bool helper, uint32_t from, conv_do_t want) {
  for (uint32_t t = from; t - from < 2000000; t += 30) {
    const conv_do_t d = conversation_poll(c, wifi, helper, t);
    if (d == CONV_NOTHING) continue;
    assert(d == want);
    return t - from;
  }
  assert(!"nothing happened");
  return 0;
}

int main(void) {
  conversation_t c = {0};
  assert(conversation_poll(&c, false, false, T0) == CONV_NOTHING);

  // Plugged in, already connected.
  conversation_start(&c, T0);
  assert(conversation_poll(&c, true, true, T0) == CONV_SAY_START);
  assert(conversation_poll(&c, true, true, T0 + 30) == CONV_NOTHING);
  assert(!conversation_is_slow(&c, T0 + 1000) && conversation_is_slow(&c, T0 + 2500));
  conversation_ready(&c);
  assert(c.phase == CONV_OPEN && !conversation_is_slow(&c, T0 + 9000));
  const uint32_t longest = until(&c, true, true, T0 + 60, CONV_TOO_LONG);
  assert(longest > 15 * 60000 && c.phase == CONV_OFF);

  // No Wi-Fi at all; Wi-Fi after 4s but no helper; a helper that never gets ready.
  conversation_start(&c, T0);
  assert(until(&c, false, false, T0, CONV_NO_WIFI) / 100 == CONV_WIFI_MS / 100);
  conversation_start(&c, T0);
  for (uint32_t t = 0; t < 4000; t += 30) assert(conversation_poll(&c, false, false, T0 + t) == CONV_NOTHING);
  assert(until(&c, true, false, T0 + 4000, CONV_NO_HELPER) / 100 == CONV_HELPER_MS / 100);
  conversation_start(&c, T0);
  assert(conversation_poll(&c, true, true, T0) == CONV_SAY_START);
  until(&c, true, true, T0 + 30, CONV_NO_HELPER);

  // Lost in the middle.
  for (int wifi = 0; wifi < 2; wifi++) {
    conversation_start(&c, T0);
    conversation_poll(&c, true, true, T0);
    conversation_ready(&c);
    assert(conversation_poll(&c, wifi, false, T0 + 30) == (wifi ? CONV_NO_HELPER : CONV_NO_WIFI));
    assert(conversation_poll(&c, wifi, false, T0 + 60) == CONV_NOTHING);  // said once
  }

  // Being ready without having been asked means nothing.
  conversation_ready(&c);
  assert(c.phase == CONV_OFF);
  return 0;
}
