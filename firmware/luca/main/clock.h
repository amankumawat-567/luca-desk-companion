// Luca — the time of day (S1), kept in the system clock. The board has no
// battery-backed clock, so it's unknown after a full power loss until
// somebody sets it.
#pragma once

#include <stdbool.h>
#include <time.h>

bool clock_is_set(void);

// Local time; where the pages for setting it start from, if it isn't set.
struct tm clock_now(void);

typedef enum { CLOCK_HOUR, CLOCK_MINUTE, CLOCK_DAY, CLOCK_MONTH, CLOCK_YEAR } clock_field_t;

// Steps one field up or down and sets the clock to the result. Each wraps
// within itself: minutes don't push the hour on, nor hours the date.
void clock_adjust(clock_field_t field, int step);

// The arithmetic behind clock_adjust().
struct tm clock_step(struct tm t, clock_field_t field, int step);
