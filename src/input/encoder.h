#pragma once

#include <stdint.h>

// Quadrature decoder for the rotary encoder. Pure logic: feed it the A/B pin
// levels on every edge and it reports whole detents. The RP2040 layer
// (hal/rp2040/input_hw_rp2040.c) calls it from the GPIO interrupt.
//
// Invalid transitions (both pins changing at once, i.e. contact bounce or a
// missed edge) count as no movement, so bounce cannot add phantom steps.

typedef struct {
  uint8_t prev_ab;  // last A/B levels, (A << 1) | B
  int8_t  steps;    // quarter steps towards the next detent
} encoder_t;

// ab: the current pin levels, (A << 1) | B.
void encoder_init(encoder_t *e, uint8_t ab);

// Returns +1 (clockwise) or -1 when a detent completes, otherwise 0.
// Direction honours ENCODER_REVERSE; ENCODER_STEPS_PER_DETENT steps = 1 detent.
int8_t encoder_update(encoder_t *e, uint8_t ab);
