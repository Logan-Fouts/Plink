#pragma once

#include <stdbool.h>
#include <stdint.h>

// Ghost: an experimental call-and-response improviser.
//
// It remembers the last GHOST_MEMORY notes you played (key, note, velocity and
// the time since the note before) and splits them into phrases. While you
// play it works out your tempo. When you rest for GHOST_REST_BEATS, it comes
// in on the next bar line and answers for as many bars as you played (up to
// GHOST_MAX_BARS):
//
//   - Pitch: a Markov chain over your own notes. Starting from where you left
//     off, it keeps playing what you played next after the same note somewhere
//     in your playing, so it stays in your key and moves the way you move.
//   - Rhythm: on a 16th-note grid at your tempo. Levels 1-2 reuse your
//     phrase's rhythm and dynamics, 3+ take the spacing from the chain too.
//   - Ending: the last note lands on a beat, on the home note (the pitch class
//     you settle on most), and rings until the answer's last bar ends.
//
// Level 0 = off. 1-2 = your rhythm, 3-5 = its own rhythm (from your playing).
// 1 and 3 match notes on your last two notes (closest to your phrases), 2, 4
// and 5 on one note (looser); 4-5 also leap to nearby notes you have played
// (GHOST_LEAP_PERCENT more often per level above 3).
// Touch a key and it stops: that note starts your next call.
//
// Hardware free: notes go out through the callback given to ghost_init().

// Plays one ghost note: velocity 0 = note off.
typedef void (*ghost_output_fn)(uint8_t key, uint8_t note, uint8_t velocity);

// seed: any value that differs between power-ups (e.g. the time).
void ghost_init(ghost_output_fn output, uint32_t seed);

// You played a note (note = the key's note including transpose) / let a key go.
// Stops an answer that is playing.
void ghost_key_down(uint8_t key, uint8_t note, uint8_t velocity, uint32_t now_us);
void ghost_key_up(uint8_t key, uint32_t now_us);

// Starts answers and plays them. Call every main loop pass.
void ghost_update(uint32_t now_us);

// 0 = off, 1 (faithful) .. GHOST_LEVELS (wild). Keeps learning while off.
void    ghost_set_level(int16_t level);
int16_t ghost_get_level(void);

// Forget everything learned (and stop playing).
void ghost_forget(void);

bool     ghost_is_playing(void);
uint8_t  ghost_get_memory(void);   // notes remembered
uint32_t ghost_get_beat_us(void);  // the tempo it has worked out, per beat
