#include "fakes/utils_hw_fake.h"

#include "hal/utils_hw.h"

static uint32_t last_sleep_us;

void utils_fake_reset(void) {
  last_sleep_us = 0;
}

uint32_t utils_fake_last_sleep_us(void) {
  return last_sleep_us;
}

// ---- hal/utils_hw.h ----

void utils_hw_sleep_us(uint32_t us) {
  last_sleep_us = us;
}
