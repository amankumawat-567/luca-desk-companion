// Luca — where a conversation with the helper stands, and when to give up on
// it. Pure logic; app/talking.c does what it says.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define CONV_WIFI_MS 8000    // to join Wi-Fi: as long as sound is kept
#define CONV_HELPER_MS 5000  // to reach the helper once there is Wi-Fi
#define CONV_READY_MS 5500   // for the helper to be ready; it gives itself 5s
#define CONV_LONGEST_MS (15 * 60000 + 20000)  // the helper ends it at 15 minutes

typedef enum {
  CONV_OFF = 0,
  CONV_REACHING,  // heard its name; no helper yet
  CONV_ASKED,     // session.start is sent
  CONV_OPEN,
} conv_phase_t;

typedef enum {
  CONV_NOTHING = 0,
  CONV_SAY_START,  // send session.start
  // These end it:
  CONV_NO_WIFI,
  CONV_NO_HELPER,
  CONV_TOO_LONG,
} conv_do_t;

typedef struct {
  conv_phase_t phase;
  uint32_t t0_ms, wifi_ms, asked_ms;
  bool wifi;
} conversation_t;

void conversation_start(conversation_t *c, uint32_t now_ms);  // it heard its name
void conversation_ready(conversation_t *c);                   // session.ready came
void conversation_end(conversation_t *c);

// Call every frame.
conv_do_t conversation_poll(conversation_t *c, bool wifi, bool helper, uint32_t now_ms);

// Taking long enough that Luca should look as if it's trying.
bool conversation_is_slow(const conversation_t *c, uint32_t now_ms);
