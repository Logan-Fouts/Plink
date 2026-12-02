#pragma once

#include <stdbool.h>
#include <stdint.h>

// Sits between the keys and MIDI out. Turns each key press into one or more
// notes (chord mode) and either plays them straight away or hands them to the
// arpeggiator. Keeps a count per MIDI note, so two keys sharing a note (e.g.
// overlapping chords) don't cut each other off on release.

// A key went down / up. note = base note including transpose (may be out of
// MIDI range; those notes are skipped).
void player_key_down(uint8_t key, int16_t note, uint8_t velocity, uint32_t now_us);
void player_key_up(uint8_t key);

// Run the arpeggiator clock. Call every main loop pass.
void player_update(uint32_t now_us);

// Chord played by every key, 0 .. PLAYER_CHORDS - 1 (single, octave, power,
// major, minor, sus4, maj7, min7). Applies from the next key press.
void player_set_chord(int16_t chord);

#define PLAYER_CHORDS 8

// Arpeggiator speed, 0 = off, 1 (slow) .. PLAYER_ARP_RATES (fast). Turning it
// on or off silences whatever is sounding; held keys are picked up by the
// arpeggiator straight away.
void player_set_arp_rate(int16_t rate);

#define PLAYER_ARP_RATES 12

// Play a note from the looper (velocity 0 = off) and light its key. Shares the
// per-note counts with the keys, so the loop and live playing don't cut each
// other off, but is not recorded again. Pass to looper_init().
void player_loop_note(uint8_t key, uint8_t note, uint8_t velocity);

// Play a note from the ghost improviser (velocity 0 = off) and light its key
// in GHOST_LED_*. Unlike looper notes these are recorded by the looper, so an
// overdub can capture the ghost's answer. Pass to ghost_init().
void player_ghost_note(uint8_t key, uint8_t note, uint8_t velocity);
