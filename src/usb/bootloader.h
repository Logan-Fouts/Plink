#pragma once

// Reboot into the RP2040's USB bootloader (the RPI-RP2 drive) without touching
// the BOOTSEL button. Turns the LEDs off first: in BOOTSEL mode nothing drives
// the LED data line, and LEDs left lit can pull enough current to brown the
// board out before the drive appears.
//
// Two ways in:
//   - hold the encoder button and press both transpose buttons together
//   - open the serial port at 1200 baud (the usual "1200 baud touch", e.g.
//     `mode COM7 BAUD=1200` on Windows or `stty -F /dev/ttyACM0 1200` on Linux)
void bootloader_enter(void);
