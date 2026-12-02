#pragma once

#include <stdint.h>

// A short MIDI jingle played over the LED startup animation. The note timings
// are lined up with the animation's phases (see LED_STARTUP_* in config.h).
// Notes that come due before the USB host has enumerated the device are
// skipped, so on a slow host the start of the jingle may be cut off.

// Call often while the animation runs, with the ms since it started.
void jingle_update(uint32_t elapsed_ms);

// Turn off any note still sounding. Call once the animation is over.
void jingle_stop(void);
