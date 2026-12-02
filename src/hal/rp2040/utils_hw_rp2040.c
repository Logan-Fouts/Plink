#include "hal/utils_hw.h"

#include "pico/stdlib.h"
#include "tusb.h"

#include <string.h>

// How long a write may wait for the host to make room in the CDC buffer.
#define SERIAL_WRITE_TIMEOUT_US 50000u

uint32_t utils_hw_time_us(void) {
  return time_us_32();
}

void utils_hw_sleep_us(uint32_t us) {
  busy_wait_us_32(us);
}

bool utils_hw_usb_mounted(void) {
  return tud_mounted();
}

bool utils_hw_serial_connected(void) {
  return tud_cdc_connected();
}

void utils_hw_serial_write(const char *str) {
  // tud_cdc_write() takes only what fits in the TX buffer. Keep USB running
  // until the rest fits, so long output (e.g. the calibration table) is not
  // cut off. Safe here because no TinyUSB callback in this firmware prints.
  size_t   len   = strlen(str);
  uint32_t start = time_us_32();
  while (tud_cdc_connected()) {
    uint32_t written = tud_cdc_write(str, (uint32_t)len);
    str += written;
    len -= written;
    tud_cdc_write_flush();
    if (len == 0 || (time_us_32() - start) >= SERIAL_WRITE_TIMEOUT_US) break;
    tud_task();
  }
}

void utils_hw_midi_write(const uint8_t *bytes, size_t len) {
  tud_midi_stream_write(0, bytes, (uint32_t)len);
}
