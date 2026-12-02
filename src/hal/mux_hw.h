#pragma once

// CD74HC4067 analog mux: four select lines and the ADC pin its SIG output
// feeds. Pins are set in config.h (MUX_*). Implemented in
// hal/rp2040/mux_hw_rp2040.c and faked in test/fakes/mux_hw_fake.c.

#include <stdint.h>

// Set up the ADC input and drive every select line low (channel 0).
void mux_hw_init(void);

// Drive select line pin_ix (0 = S0 .. MUX_SELECT_PIN_COUNT - 1) to level 0/1.
void mux_hw_set_select_pin(int pin_ix, int level);

// One 12-bit ADC conversion (0-4095) of the mux output.
uint16_t mux_hw_read_adc(void);
