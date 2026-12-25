// Luca — sets the clock over Wi-Fi. The radio is only on while it checks the
// time (at start-up and once a day), while somebody is setting it up, or while
// the helper needs it.
//
// Setup needs no app: Luca makes its own network, protected by a one-time
// password, and serves setup.html on it. All the work happens in a task of
// its own; none of these calls block.
#pragma once

#include <stdbool.h>
#include <time.h>

#define TOWN_MAX 65

typedef enum {
  WIFI_TIME_OFF,      // never set up
  WIFI_TIME_SETUP,    // waiting for a phone; setup_password is valid
  WIFI_TIME_JOINING,  // checking the time
  WIFI_TIME_OK,       // checked_at is valid
  WIFI_TIME_FAILED,   // see problem
} wifi_time_state_t;

typedef struct {
  wifi_time_state_t state;
  char ssid[33];
  char setup_password[9];
  const char *problem;
  char town[TOWN_MAX];  // where you live, for the weather; empty if you didn't say
  time_t checked_at;
} wifi_time_status_t;

#define WIFI_SETUP_SSID "Luca setup"

// Also restores the saved time zone. NVS must be initialised.
void wifi_time_init(void);

void wifi_time_start_setup(void);
void wifi_time_stop_setup(void);  // does nothing unless waiting for a phone

// Joins, and joins again whenever the network is lost. See wifi_joined().
void wifi_time_stay_on(bool on);

wifi_time_status_t wifi_time_status(void);
