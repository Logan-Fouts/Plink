#include "midi/jingle.h"

#include "midi/midi_out.h"
#include "hal/utils_hw.h"
#include "config.h"

#include <stdbool.h>

typedef struct {
  uint16_t start_ms;
  uint16_t length_ms;
  uint8_t  note;
  uint8_t  velocity;
} jingle_note_t;

typedef enum { NOTE_PENDING, NOTE_SOUNDING, NOTE_DONE } note_state_t;

// The same note must not overlap itself, or the first note-off would cut the
// second one short.
// clang-format off
static const jingle_note_t melody[] = {
    // Rising C major arpeggio while the rainbow sweeps in (0-720 ms).
    {   0, 110, 60, 80}, { 120, 110, 64, 80}, { 240, 110, 67, 80},
    { 360, 110, 72, 85}, { 480, 110, 76, 90}, { 600, 110, 79, 95},
    // Chord held through the spin, released as the fade starts to finish.
    { 720, 1500, 72, 70}, { 720, 1500, 76, 70}, { 720, 1500, 79, 70}, { 720, 1500, 84, 75},
    // A few sparkles on top while it spins.
    { 960, 200, 88, 60}, {1200, 200, 91, 60}, {1440, 500, 96, 55},
};
// clang-format on

#define MELODY_LENGTH (sizeof(melody) / sizeof(melody[0]))

static note_state_t state[MELODY_LENGTH];

void jingle_update(uint32_t elapsed_ms) {
#if JINGLE_ENABLED
  bool mounted = utils_hw_usb_mounted();
  for (uint32_t i = 0; i < MELODY_LENGTH; i++) {
    const jingle_note_t *n   = &melody[i];
    uint32_t             end = (uint32_t)n->start_ms + n->length_ms;

    if (state[i] == NOTE_PENDING && elapsed_ms >= n->start_ms) {
      if (mounted && elapsed_ms < end) {
        midi_send_note_on(n->note, n->velocity);
        state[i] = NOTE_SOUNDING;
      } else if (elapsed_ms >= end) {
        state[i] = NOTE_DONE;  // missed it (host not ready yet)
      }
    }
    if (state[i] == NOTE_SOUNDING && elapsed_ms >= end) {
      midi_send_note_off(n->note);
      state[i] = NOTE_DONE;
    }
  }
#else
  (void)elapsed_ms;
#endif
}

void jingle_stop(void) {
  for (uint32_t i = 0; i < MELODY_LENGTH; i++) {
    if (state[i] == NOTE_SOUNDING) midi_send_note_off(melody[i].note);
    state[i] = NOTE_DONE;
  }
}
