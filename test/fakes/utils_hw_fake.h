#pragma once

// Fake timing HAL (hal/utils_hw.h) for host tests. Only what the tested
// modules use is implemented.

#include <stdint.h>

// Clear all state. Call from setUp().
void utils_fake_reset(void);

// Argument of the last utils_hw_sleep_us() call (0 if none).
uint32_t utils_fake_last_sleep_us(void);
