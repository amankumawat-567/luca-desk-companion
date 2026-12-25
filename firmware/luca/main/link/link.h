// Luca — the socket to its helper (docs/helper-api.md). Keeps it open while it
// is wanted, and carries messages both ways without reading them. Nothing
// here blocks: a task of its own does the work.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "link/address.h"

#define LINK_TOKEN_MAX 96

typedef enum {
  LINK_NOT_SET,  // nobody has given it a helper
  LINK_OFF,
  LINK_REACHING,
  LINK_OPEN,
  LINK_WRONG_TOKEN,  // and still trying, now and then
} link_state_t;

// A build can bring the helper's address and token along (see CMakeLists.txt);
// they stay saved when a later one does not. `on_sound` is called from another task, with whole binary frames.
void link_init(void (*on_sound)(const uint8_t *frame, size_t size));  // NVS must be initialised
void link_save(const char *address, const char *token);               // and uses them from now on

void link_want(bool on);  // needs Wi-Fi too; it waits for that
void link_hurry(void);    // try now, not when the next try is due
link_state_t link_state(void);
bool link_idle(void);       // it has no connection, not even half of one
uint32_t link_count(void);  // how many times it has opened

// Copies what it is given. False if it isn't open, or too much is waiting.
bool link_send_text(const char *json);
bool link_send_frame(const uint8_t header[4], const void *sound, size_t size);
int link_room(void);  // how many more it would take

char *link_take(void);  // the next message, for you to free(); NULL if there is none
