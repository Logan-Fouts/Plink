#pragma once

#include <stdint.h>

// One NeoPixel (WS2812) per key; LED index = key index (see KEY_MAP).
// The leds_set_* functions only change a buffer; nothing is sent until
// leds_update() (or leds_flush()).
//
// Each LED shows, in order of priority: the overlay while one is shown (level
// meter or menu), else the key's own colour, else its background glow.

void leds_init(void);

// LED index at physical position pos (0 = leftmost). The chain zigzags
// between white and black keys, so index and position differ.
uint8_t leds_index_at(uint8_t pos);

// Set one LED's colour (0-255 per channel; global brightness is applied).
void leds_set_color(uint8_t index, uint8_t r, uint8_t g, uint8_t b);

// Light a pressed key for a MIDI velocity (1-127): brighter when harder, and
// (with LED_VELOCITY_COLOR) shifting from blue to red.
void leds_set_velocity(uint8_t index, uint8_t velocity);

void leds_off(uint8_t index);
void leds_clear(void);

// Global brightness (0-255), applied when the frame is sent, so it also
// rescales LEDs that are already lit.
void leds_set_brightness(uint8_t level);

// Faint colour for a key whose LED is off (e.g. to show the knob mode). The
// key's own colour wins whenever it is lit.
void leds_set_background(uint8_t index, uint8_t r, uint8_t g, uint8_t b);

// A custom overlay: set each LED with leds_set_overlay(), then show it over
// everything for duration_ms with leds_show_overlay(). Keys keep updating
// underneath and reappear when it times out.
void leds_set_overlay(uint8_t index, uint8_t r, uint8_t g, uint8_t b);
void leds_show_overlay(uint32_t duration_ms);

// Overlay a left-to-right level meter (level 0-255; the last lit LED fades in
// for a smooth fill) for duration_ms.
void leds_show_bar(uint8_t level, uint8_t r, uint8_t g, uint8_t b, uint32_t duration_ms);

// Send the buffer to the LEDs, but only if something changed and the
// previous frame has finished. Safe to call every loop pass.
void leds_update(void);

// Drop any overlay and send the buffer now, waiting for the previous frame
// and for this one to latch. Blocks for about a millisecond.
void leds_flush(void);

// Fill the buffer with the left-to-right rainbow, rotated by hue_offset and
// scaled by level (0-255). Non-blocking: call leds_update() to send it.
void leds_rainbow_frame(uint8_t hue_offset, uint8_t level);

// Play the power-up animation and leave all LEDs off. Blocks for about
// 2.5 seconds, so call it before the main loop starts. While it waits between
// frames it calls while_waiting (if not NULL) over and over with the ms since
// the animation started, e.g. to keep USB running and play the boot jingle.
void leds_startup_animation(void (*while_waiting)(uint32_t elapsed_ms));
