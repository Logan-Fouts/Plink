#pragma once

// WS2812 data line, driven by a PIO state machine (src/leds/ws2812.pio).
// The pin and bit rate are set in config.h (LED_PIN, LED_BITRATE_HZ).

#include <stdint.h>

// Load the PIO program and claim a state machine for LED_PIN.
void leds_hw_init(void);

// Queue one pixel (0x00GGRRBB, WS2812 wire order). Blocks while the PIO FIFO
// is full, about 30 us per pixel once it is.
void leds_hw_put_pixel(uint32_t grb);

// Hand LED_PIN back to the PIO after something else has used it as a GPIO
// (the board self-test's short check does).
void leds_hw_reclaim_pin(void);
