#pragma once

#include <stdint.h>

// Set up the mux and LEDs and calibrate every key's resting value.
// Keep all keys released while this runs.
void keys_init(void);

// Print each key's resting reading and whether a sensor was found.
void keys_print_calibration(void);

// Read every key and send MIDI on press/release.
void keys_update(uint32_t now_us);

// Transpose applied to every key from the next press, clamped to
// TRANSPOSE_MIN..TRANSPOSE_MAX semitones. Held notes are released at the
// pitch they started on.
void keys_shift_transpose(int8_t semitones);  // relative change
void keys_set_transpose(int8_t semitones);    // absolute value
