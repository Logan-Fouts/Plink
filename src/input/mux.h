#pragma once

#include <stdint.h>

// CD74HC4067 16-channel analog mux in front of one ADC pin.

// Set up the ADC pin and the select pins. Call once before mux_read().
void mux_init(void);

// Select channel (0 .. MUX_CHANNEL_COUNT - 1), wait MUX_SETTLE_US, discard
// one conversion, then return the average of MUX_SAMPLES 12-bit conversions.
// Blocks for the duration (~20 us). Returns 0 for an out-of-range channel
// without touching the select pins.
uint16_t mux_read(int channel);
