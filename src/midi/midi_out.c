#include "midi/midi_out.h"

#include "hal/utils_hw.h"
#include "config.h"

static void send3(uint8_t status, uint8_t d1, uint8_t d2) {
  if (!utils_hw_usb_mounted()) return;
  const uint8_t msg[3] = {(uint8_t)(status | MIDI_CHANNEL), d1, d2};
  utils_hw_midi_write(msg, sizeof(msg));
}

void midi_send_note_on(uint8_t note, uint8_t velocity) {
  send3(MIDI_STATUS_NOTE_ON, note & 0x7F, velocity & 0x7F);
}

void midi_send_note_off(uint8_t note) {
  send3(MIDI_STATUS_NOTE_OFF, note & 0x7F, 0);
}

void midi_send_cc(uint8_t controller, uint8_t value) {
  send3(MIDI_STATUS_CONTROL_CHANGE, controller & 0x7F, value & 0x7F);
}

void midi_send_pitch_bend(int16_t bend) {
  if (bend < -8192) bend = -8192;
  if (bend > 8191) bend = 8191;
  uint16_t v = (uint16_t)(bend + 8192);  // 14-bit, 0x2000 = centre
  send3(MIDI_STATUS_PITCH_BEND, v & 0x7F, (v >> 7) & 0x7F);
}
