// Luca — the radio: joining your network, and staying on it. One task, in
// time/wifi_time.c, decides when; nothing else may call the blocking ones.
#pragma once

#include <stdbool.h>
#include "esp_err.h"

void wifi_init(void);  // once, before anything else here

esp_err_t wifi_on(void);
void wifi_leave(void);  // tells everybody it is about to go: wifi_joined() is false from here on
void wifi_off(void);    // only once nobody has a connection open, or freeing what they received crashes
bool wifi_is_on(void);

// Blocks until joined, for up to 20s. Returns NULL, or what went wrong in a
// few words for the screen.
const char *wifi_join(const char *ssid, const char *password);

bool wifi_joined(void);     // right now, with an address of its own
void wifi_quick(bool on);   // answers sooner, for more power

// Called, from the system's task, when the network is lost.
void wifi_on_lost(void (*call)(void));
