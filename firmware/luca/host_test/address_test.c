#include <assert.h>
#include <string.h>
#include "link/address.h"

static void good(const char *typed, const char *want) {
  char uri[ADDRESS_MAX + 32];
  assert(address_to_uri(typed, uri, sizeof(uri)));
  assert(!strcmp(uri, want));
}

static void bad(const char *typed) {
  char uri[ADDRESS_MAX + 32];
  assert(!address_to_uri(typed, uri, sizeof(uri)));
}

int main(void) {
  good("luca.onrender.com", "wss://luca.onrender.com/v1/device");
  good(" https://luca.onrender.com/ ", "wss://luca.onrender.com/v1/device");
  good("wss://luca.onrender.com/v1/device", "wss://luca.onrender.com/v1/device");
  good("192.168.1.20:8010", "ws://192.168.1.20:8010/v1/device");
  good("ws://10.0.0.2:8010", "ws://10.0.0.2:8010/v1/device");
  good("http://172.31.0.9", "ws://172.31.0.9/v1/device");
  good("wss://192.168.1.2:443", "wss://192.168.1.2:443/v1/device");

  // Without encryption the token could be read on the way.
  bad("ws://luca.onrender.com");
  bad("http://8.8.8.8:8010");
  bad("ws://172.32.0.1");
  bad("ws://10.evil.com");
  bad("ws://192.168.1.2.evil.com");
  bad("ws://192.168.1.2@evil.com");
  bad("ws://192.168.1.999");

  bad("");
  bad("   ");
  bad("https://");
  bad("luca.com/other");
  bad("luca.com:99999");
  bad("luca.com:");
  bad("luca com");
  bad("luca.com\r\nX: y");
  char longest[ADDRESS_MAX + 20];
  memset(longest, 'a', sizeof(longest));
  longest[sizeof(longest) - 1] = 0;
  bad(longest);
  char tiny[10];
  assert(!address_to_uri("luca.onrender.com", tiny, sizeof(tiny)));
  return 0;
}
