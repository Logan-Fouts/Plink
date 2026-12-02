#include "debug/debug.h"

#include "hal/utils_hw.h"
#include "config.h"

#include <stdarg.h>
#include <stdio.h>

void debug_printf(const char *fmt, ...) {
  if (!DEBUG || !utils_hw_serial_connected()) return;

  char    buf[DEBUG_BUFFER_SIZE];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);

  utils_hw_serial_write(buf);
}
