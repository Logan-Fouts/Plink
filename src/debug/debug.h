#pragma once

// printf over the USB serial port. Does nothing if DEBUG is false or no
// terminal is open. Output longer than DEBUG_BUFFER_SIZE - 1 is truncated.
// Blocks briefly (at most 50 ms) when the host is slow to read.
// Core 0 only: TinyUSB is not thread safe.
//   debug_printf("key %d pressed\r\n", i);
void debug_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
