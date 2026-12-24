// The CST810 touch panel.
#pragma once

#include <stdbool.h>

void touch_init(void);

// The finger's position in screen coordinates (296x240, as viewed). False if
// nothing is touching.
bool touch_read(int *x, int *y);
