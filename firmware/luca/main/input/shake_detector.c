#include "input/shake_detector.h"

#include <math.h>

bool shake_detector_feed(shake_detector_t *d, float x, float y, float z, uint32_t t_ms) {
  if (!d->primed) {
    d->primed = true;
    d->gx = x;
    d->gy = y;
    d->gz = z;
    d->quiet_until_ms = t_ms;
    return false;
  }
  const float k = 0.02f;  // ~0.5s time constant at 100Hz
  d->gx += k * (x - d->gx);
  d->gy += k * (y - d->gy);
  d->gz += k * (z - d->gz);
  float mx = x - d->gx, my = y - d->gy, mz = z - d->gz;
  float mag = sqrtf(mx * mx + my * my + mz * mz);
  if (mag > d->peak_mg) d->peak_mg = mag;

  if (d->swings && t_ms - d->last_swing_ms > SHAKE_MAX_GAP_MS) d->swings = 0;
  if (mag < SHAKE_SWING_MG || (int32_t)(t_ms - d->quiet_until_ms) < 0) return false;

  if (d->swings) {
    bool opposing = mx * d->sx + my * d->sy + mz * d->sz < 0;
    if (!opposing || t_ms - d->last_swing_ms < SHAKE_MIN_GAP_MS) return false;
  }
  d->sx = mx;
  d->sy = my;
  d->sz = mz;
  d->last_swing_ms = t_ms;
  if (++d->swings < SHAKE_SWINGS) return false;

  d->swings = 0;
  d->quiet_until_ms = t_ms + SHAKE_REFRACTORY_MS;
  return true;
}
