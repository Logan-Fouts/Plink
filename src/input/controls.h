#pragma once

#include <stdint.h>

// Front-panel controls: transpose down / up buttons and the rotary encoder
// (a multi-mode knob, see the ENCODER_* settings in config.h).
void controls_init(void);
void controls_update(uint32_t now_us);
