#include "link/address.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define PATH "/v1/device"

// Four numbers, in one of the ranges routers hand out at home. A name that
// only starts like one, such as 10.example.com, is not.
static bool is_home_number(const char *host) {
  int part[4], used = 0;
  if (sscanf(host, "%3d.%3d.%3d.%3d%n", &part[0], &part[1], &part[2], &part[3], &used) != 4 || host[used]) return false;
  for (int i = 0; i < 4; i++) {
    if (part[i] < 0 || part[i] > 255) return false;
  }
  return part[0] == 10 || (part[0] == 192 && part[1] == 168) || (part[0] == 172 && part[1] >= 16 && part[1] <= 31);
}

bool address_to_uri(const char *typed, char *uri, size_t size) {
  while (isspace((unsigned char)*typed)) typed++;
  int plain = -1;  // not said
  static const struct { const char *start; int plain; } KINDS[] = {{"wss://", 0}, {"https://", 0}, {"ws://", 1}, {"http://", 1}};
  for (int i = 0; i < 4 && plain < 0; i++) {
    const size_t n = strlen(KINDS[i].start);
    if (strncasecmp(typed, KINDS[i].start, n)) continue;
    plain = KINDS[i].plain;
    typed += n;
  }

  char host[ADDRESS_MAX];
  size_t n = 0;
  for (; isalnum((unsigned char)*typed) || *typed == '.' || *typed == '-'; typed++) {
    if (n + 1 >= sizeof(host)) return false;
    host[n++] = *typed;
  }
  host[n] = 0;
  if (!n || !isalnum((unsigned char)host[0])) return false;

  char port[8] = "";
  if (*typed == ':') {
    char *end;
    if (!isdigit((unsigned char)typed[1])) return false;
    const long p = strtol(typed + 1, &end, 10);
    if (p < 1 || p > 65535) return false;
    snprintf(port, sizeof(port), ":%ld", p);
    typed = end;
  }
  if (!strncmp(typed, PATH, strlen(PATH))) typed += strlen(PATH);
  if (*typed == '/') typed++;
  while (isspace((unsigned char)*typed)) typed++;
  if (*typed) return false;

  const bool home = is_home_number(host);
  if (plain < 0) plain = home;
  if (plain && !home) return false;  // the token would travel in the open
  const int wrote = snprintf(uri, size, "%s%s%s" PATH, plain ? "ws://" : "wss://", host, port);
  return wrote > 0 && (size_t)wrote < size;
}
