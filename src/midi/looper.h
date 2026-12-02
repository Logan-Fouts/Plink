#pragma once

#include <stdbool.h>
#include <stdint.h>

// Note looper. Records the notes the player sends (after chords and the
// arpeggiator, so the loop plays back exactly what you heard) and loops them.
// Each overdub pass is a separate layer, so overdubs can be undone and redone.
//
// The first recording sets the loop length: arm it, and recording starts on the
// first note; close it and the loop starts playing straight away.
//
// Hardware free: playback goes through the output callback given to
// looper_init(), and the caller feeds live notes in with looper_record_note().

typedef enum {
  LOOPER_EMPTY,        // no loop
  LOOPER_ARMED,        // waiting for the first note to start recording
  LOOPER_RECORDING,    // recording the first layer (sets the loop length)
  LOOPER_PLAYING,      // looping
  LOOPER_OVERDUBBING,  // looping and recording a new layer on top
  LOOPER_STOPPED,      // loop kept but not playing
} looper_state_t;

// Plays one loop note: velocity 0 = note off. key is the key the note was
// played from (for its LED).
typedef void (*looper_output_fn)(uint8_t key, uint8_t note, uint8_t velocity);

void looper_init(looper_output_fn output);

// Run the loop clock. Call once per main loop pass, before anything that calls
// looper_record_note(), with the same now_us.
void looper_update(uint32_t now_us);

// A live note was sent (velocity 0 = note off). Recorded if recording.
// Overdubbed notes are placed at the loop position of the last looper_update().
void looper_record_note(uint8_t key, uint8_t note, uint8_t velocity, uint32_t now_us);

// Transport. Record: empty -> armed -> (first note) recording -> playing <->
// overdubbing; from stopped it starts playing and overdubbing. Play: starts or
// stops playback (closing the first recording if one is going).
void looper_record_pressed(uint32_t now_us);
void looper_play_pressed(uint32_t now_us);

// Stop everything and forget the loop.
void looper_clear(void);

looper_state_t looper_get_state(void);
const char    *looper_state_name(looper_state_t state);

// Layers recorded and how many of them play (the rest are "undone" and come
// back with looper_set_active_layers until a new overdub replaces them).
uint8_t looper_get_layers(void);
uint8_t looper_get_active_layers(void);
// Undo / redo: 0 .. looper_get_layers(). Ignored while recording.
void looper_set_active_layers(int16_t active_layers);

// Loop length in microseconds (0 if no loop) and how often it has come round
// (changes on every wrap, e.g. to flash the LEDs on the downbeat).
uint32_t looper_get_length_us(void);
uint32_t looper_get_position_us(void);  // where playback is in the loop
uint32_t looper_get_cycles(void);
