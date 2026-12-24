// The LIS2DH12 accelerometer, and spotting a shake with it.
#pragma once

#include <stdbool.h>
#include <stdint.h>

bool motion_init(void);

// Call once a frame. True when a shake has just been recognised.
bool motion_poll_shake(uint32_t now_ms);

// The strongest movement since the last call, in mg, for tuning.
float motion_take_peak(void);
