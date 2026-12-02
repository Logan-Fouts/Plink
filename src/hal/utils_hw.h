#pragma once

// Timing and USB services. Implemented for the RP2040 in
// hal/rp2040/utils_hw_rp2040.c and faked for host tests in test/fakes/.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Microseconds since boot. Wraps every ~71 minutes, so compare timestamps by
// unsigned subtraction ((now - then) >= period), never with < or >.
uint32_t utils_hw_time_us(void);

// Busy-wait for us microseconds.
void utils_hw_sleep_us(uint32_t us);

// True once the USB host has enumerated the device.
bool utils_hw_usb_mounted(void);

// True while a terminal has the USB serial port open (CDC DTR set).
bool utils_hw_serial_connected(void);

// Write a NUL-terminated string to the USB serial port and flush it. If the
// TX buffer is full, keeps USB running until there is room, for at most
// 50 ms; whatever still does not fit after that (host not reading) is dropped.
void utils_hw_serial_write(const char *str);

// Write raw MIDI bytes (status + data) to the USB MIDI stream, cable 0.
void utils_hw_midi_write(const uint8_t *bytes, size_t len);
