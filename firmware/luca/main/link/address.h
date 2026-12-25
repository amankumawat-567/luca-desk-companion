// Luca — the helper's address, from what somebody typed on a phone. Pure logic.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define ADDRESS_MAX 128

// "luca.onrender.com" becomes "wss://luca.onrender.com/v1/device". Without
// encryption (ws://) only for a number on your own network, such as
// "192.168.1.20:8010". False if it isn't an address, or isn't safe.
bool address_to_uri(const char *typed, char *uri, size_t size);
