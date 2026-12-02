#include "input/encoder.h"

#include "config.h"

// Index = (previous AB << 2) | current AB. A valid single step gives +1/-1;
// no change or a skipped state gives 0.
static const int8_t QUAD_TABLE[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

void encoder_init(encoder_t *e, uint8_t ab) {
  e->prev_ab = ab & 3u;
  e->steps   = 0;
}

int8_t encoder_update(encoder_t *e, uint8_t ab) {
  ab &= 3u;
  e->steps   = (int8_t)(e->steps + QUAD_TABLE[(e->prev_ab << 2) | ab]);
  e->prev_ab = ab;

  int8_t detent = 0;
  if (e->steps >= ENCODER_STEPS_PER_DETENT) {
    e->steps = (int8_t)(e->steps - ENCODER_STEPS_PER_DETENT);
    detent   = 1;
  } else if (e->steps <= -ENCODER_STEPS_PER_DETENT) {
    e->steps = (int8_t)(e->steps + ENCODER_STEPS_PER_DETENT);
    detent   = -1;
  }
  return ENCODER_REVERSE ? (int8_t)-detent : detent;
}
