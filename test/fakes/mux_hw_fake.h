#pragma once

// Fake mux HAL (hal/mux_hw.h) for host tests: records the select lines and
// returns ADC readings the test queues up.

#include <stdint.h>

// Clear all state. Call from setUp().
void mux_fake_reset(void);

// Level last driven on select line pin, or -1 if it was never set.
int mux_fake_pin_level(int pin);

// Every ADC read returns v.
void mux_fake_set_adc_value(uint16_t v);

// ADC reads return values[0], values[1], ... in turn, then repeat the last
// one. Up to 16 values.
void mux_fake_set_adc_sequence(const uint16_t *values, int count);

// ADC reads since the last reset.
int mux_fake_adc_reads(void);
