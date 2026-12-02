#pragma once

// Front-panel inputs: push buttons and the rotary encoder. Pins are set in
// config.h. Implemented in hal/rp2040/input_hw_rp2040.c.

#include <stdbool.h>
#include <stdint.h>

// A push button wired from pin to GND: input with the internal pull-up.
void input_hw_init_button(uint8_t pin);

// True while the button on pin is held (the pin reads low). Not debounced:
// feed it through pushbutton_update().
bool input_hw_button_down(uint8_t pin);

// Start decoding the encoder on ENCODER_A_PIN / ENCODER_B_PIN (to GND,
// internal pull-ups) in a GPIO interrupt, so no steps are lost while the main
// loop is busy. The encoder's push switch is a plain button.
void input_hw_encoder_init(void);

// Detents turned since the last call (positive = clockwise).
int32_t input_hw_encoder_take_detents(void);
