#pragma once

#include <stdint.h>

// Board self-test (BOARD_TEST_MODE in config.h). Replaces normal key/MIDI
// handling. Open a serial terminal to see the output:
//   - every 5 s: checks the mux select lines S0-S3 (GP0-GP3) and LED DIN
//     for shorts to GND, to 3V3 and to each other
//   - every 0.5 s: the raw reading of all 16 keys, so pressing one key shows
//     every channel that moves (two channels moving = aliased/shorted)
// The LEDs run a constant rainbow spin (terminal or not), and keys that move
// past BOARD_TEST_PRESS_DELTA show white on top of it.

void board_test_init(void);
void board_test_update(uint32_t now_us);
