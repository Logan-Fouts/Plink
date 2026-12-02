#pragma once

#include <stdint.h>

// Channel voice messages on MIDI_CHANNEL, sent over USB MIDI. Messages are
// dropped while the USB host has not enumerated the device. Data bytes are
// masked to 7 bits.

// Status bytes (high nibble; the low nibble is the channel).
#define MIDI_STATUS_NOTE_OFF       0x80
#define MIDI_STATUS_NOTE_ON        0x90
#define MIDI_STATUS_CONTROL_CHANGE 0xB0
#define MIDI_STATUS_PITCH_BEND     0xE0

void midi_send_note_on(uint8_t note, uint8_t velocity);
void midi_send_note_off(uint8_t note);
void midi_send_cc(uint8_t controller, uint8_t value);
// bend: -8192 (down) .. 0 (centre) .. 8191 (up); clamped.
void midi_send_pitch_bend(int16_t bend);
