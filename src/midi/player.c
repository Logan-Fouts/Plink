#include "midi/player.h"

#include "midi/midi_out.h"
#include "midi/looper.h"
#include "midi/ghost.h"
#include "leds/leds.h"
#include "debug/debug.h"
#include "hal/utils_hw.h"
#include "config.h"

#include <inttypes.h>

#define MAX_CHORD_NOTES 4
#define NO_NOTE         (-1)

typedef struct {
  const char *name;
  uint8_t     count;
  int8_t      intervals[MAX_CHORD_NOTES];  // semitones above the key's note
} chord_t;

// clang-format off
static const chord_t CHORDS[] = {
    {"single", 1, {0}},
    {"octave", 2, {0, 12}},
    {"power",  3, {0, 7, 12}},
    {"major",  3, {0, 4, 7}},
    {"minor",  3, {0, 3, 7}},
    {"sus4",   3, {0, 5, 7}},
    {"maj7",   4, {0, 4, 7, 11}},
    {"min7",   4, {0, 3, 7, 10}},
};
// clang-format on
#define CHORD_COUNT ((int16_t)(sizeof(CHORDS) / sizeof(CHORDS[0])))
_Static_assert(CHORD_COUNT == PLAYER_CHORDS, "update PLAYER_CHORDS in player.h");

typedef struct {
  bool    held;
  uint8_t velocity;
  uint8_t count;
  uint8_t notes[MAX_CHORD_NOTES];
} held_key_t;

static held_key_t held[KEY_COUNT];
static uint8_t    note_refs[128];  // how many sources are holding each note
static int16_t    chord = 0;

// Arpeggiator state
static uint32_t arp_interval_us = 0;  // 0 = off
static uint32_t arp_next_us     = 0;
static uint32_t arp_off_us      = 0;
static int16_t  arp_note        = NO_NOTE;  // note currently sounding
static int16_t  arp_last        = NO_NOTE;  // last pitch played, to step upwards
static uint8_t  arp_key         = 0;        // key the sounding note came from
static bool     arp_running     = false;

// ---- Note bookkeeping ----

static void send_on(uint8_t n, uint8_t velocity) {
  if (note_refs[n] < 255) note_refs[n]++;
  midi_send_note_on(n, velocity);  // retrigger even if already sounding
}

static void send_off(uint8_t n) {
  if (note_refs[n] == 0) return;
  if (--note_refs[n] == 0) midi_send_note_off(n);
}

// Live notes (keys and arpeggiator) also go to the looper to be recorded.
static void note_on(uint8_t key, uint8_t n, uint8_t velocity) {
  send_on(n, velocity);
  looper_record_note(key, n, velocity, utils_hw_time_us());
}

static void note_off(uint8_t key, uint8_t n) {
  send_off(n);
  looper_record_note(key, n, 0, utils_hw_time_us());
}

static void all_notes_off(void) {
  if (arp_note != NO_NOTE && held[arp_key].held) {
    leds_set_velocity(arp_key, held[arp_key].velocity);  // undo the step flash
  }
  for (int n = 0; n < 128; n++) {
    if (note_refs[n]) midi_send_note_off((uint8_t)n);
    // Close the note in a recording too (the loop's own notes are cut here as
    // well; the looper ignores offs for notes it never recorded on).
    for (; note_refs[n]; note_refs[n]--) looper_record_note(0, (uint8_t)n, 0, utils_hw_time_us());
  }
  arp_note    = NO_NOTE;
  arp_running = false;
}

static bool any_key_held(void) {
  for (int k = 0; k < KEY_COUNT; k++) {
    if (held[k].held) return true;
  }
  return false;
}

// ---- Keys ----

void player_key_down(uint8_t key, int16_t note, uint8_t velocity, uint32_t now_us) {
  if (key >= KEY_COUNT) return;
  held_key_t    *h = &held[key];
  const chord_t *c = &CHORDS[chord];

  // First, so a ghost answer is silenced before your notes start.
  if (note >= 0 && note <= 127) ghost_key_down(key, (uint8_t)note, velocity, now_us);

  h->held     = true;
  h->velocity = velocity;
  h->count    = 0;
  for (int i = 0; i < c->count; i++) {
    int n = note + c->intervals[i];
    if (n >= 0 && n <= 127) h->notes[h->count++] = (uint8_t)n;
  }

  if (arp_interval_us) {
    if (!arp_running) {  // first key: start the pattern right now
      arp_running = true;
      arp_next_us = now_us;
      arp_last    = NO_NOTE;
    }
  } else {
    for (int i = 0; i < h->count; i++) note_on(key, h->notes[i], velocity);
  }
}

void player_key_up(uint8_t key) {
  if (key >= KEY_COUNT) return;
  held_key_t *h = &held[key];
  if (!h->held) return;
  h->held = false;
  ghost_key_up(key, utils_hw_time_us());

  if (arp_interval_us) {
    if (!any_key_held()) {
      if (arp_note != NO_NOTE) note_off(arp_key, (uint8_t)arp_note);
      arp_note    = NO_NOTE;
      arp_running = false;
    }
  } else {
    for (int i = 0; i < h->count; i++) note_off(key, h->notes[i]);
  }
}

// ---- Arpeggiator ----

// Pick the next note above the last one played among all held notes,
// wrapping round to the lowest. Recomputed every step, so adding or
// releasing keys mid-pattern just works.
static bool arp_pick(int16_t *note, uint8_t *key) {
  int16_t next = 128, lowest = 128;
  uint8_t next_key = 0, lowest_key = 0;
  for (uint8_t k = 0; k < KEY_COUNT; k++) {
    if (!held[k].held) continue;
    for (int i = 0; i < held[k].count; i++) {
      int16_t n = held[k].notes[i];
      if (n < lowest) {
        lowest     = n;
        lowest_key = k;
      }
      if (n > arp_last && n < next) {
        next     = n;
        next_key = k;
      }
    }
  }
  if (lowest == 128) return false;
  if (next == 128) {
    next     = lowest;
    next_key = lowest_key;
  }
  *note = next;
  *key  = next_key;
  return true;
}

void player_update(uint32_t now_us) {
  if (!arp_interval_us) return;

  // End the current step's note (gate = ARP_GATE_PERCENT of a step).
  if (arp_note != NO_NOTE && (int32_t)(now_us - arp_off_us) >= 0) {
    note_off(arp_key, (uint8_t)arp_note);
    arp_note = NO_NOTE;
    if (held[arp_key].held) leds_set_velocity(arp_key, held[arp_key].velocity);
  }

  if (!arp_running || (int32_t)(now_us - arp_next_us) < 0) return;

  int16_t n;
  uint8_t k;
  if (!arp_pick(&n, &k)) return;

  if (arp_note != NO_NOTE) note_off(arp_key, (uint8_t)arp_note);  // gate longer than step
  note_on(k, (uint8_t)n, held[k].velocity);
  arp_note   = n;
  arp_last   = n;
  arp_key    = k;
  arp_off_us = now_us + (arp_interval_us * ARP_GATE_PERCENT) / 100u;
  leds_set_velocity(k, 127);  // flash the key that's playing

  arp_next_us += arp_interval_us;
  if ((int32_t)(now_us - arp_next_us) >= 0) arp_next_us = now_us + arp_interval_us;  // fell behind
}

// ---- Settings ----

void player_set_chord(int16_t c) {
  if (c < 0) c = 0;
  if (c >= CHORD_COUNT) c = CHORD_COUNT - 1;
  chord = c;  // applies to the next key pressed
  debug_printf("chord: %s\r\n", CHORDS[c].name);
}

void player_set_arp_rate(int16_t rate) {
  if (rate < 0) rate = 0;
  if (rate > PLAYER_ARP_RATES) rate = PLAYER_ARP_RATES;

  // Each step up is 20% faster: 1 -> ARP_SLOWEST_MS ... 12 -> ~9% of that.
  uint32_t interval = 0;
  if (rate > 0) {
    interval = ARP_SLOWEST_MS * 1000u;
    for (int i = 1; i < rate; i++) interval = (interval * 4u) / 5u;
  }

  bool was_on     = arp_interval_us != 0;
  arp_interval_us = interval;

  if (was_on != (interval != 0)) {
    // Switching between direct play and arpeggio: silence everything, then
    // let the arpeggiator pick up whatever is still held.
    all_notes_off();
    if (interval && any_key_held()) {
      arp_running = true;
      arp_next_us = utils_hw_time_us();  // first step on the next update
      arp_last    = NO_NOTE;
    }
  }
  if (interval) {
    debug_printf("arp: %" PRIu32 " ms per step\r\n", interval / 1000u);
  } else {
    debug_printf("arp: off\r\n");
  }
}

// ---- Looper playback ----

// A note that didn't come from a key press ended: put the key's LED back to
// its live colour if it is being held, otherwise turn it off.
static void restore_key_led(uint8_t key) {
  if (key >= KEY_COUNT) return;
  if (held[key].held) {
    leds_set_velocity(key, held[key].velocity);
  } else {
    leds_off(key);
  }
}

void player_loop_note(uint8_t key, uint8_t note, uint8_t velocity) {
  if (note > 127) return;
  if (velocity) {
    send_on(note, velocity);
    if (key < KEY_COUNT) leds_set_velocity(key, velocity);
  } else {
    send_off(note);
    restore_key_led(key);
  }
}

// ---- Ghost playback ----

void player_ghost_note(uint8_t key, uint8_t note, uint8_t velocity) {
  if (note > 127) return;
  if (velocity) {
    note_on(key, note, velocity);  // recorded, so an overdub keeps the answer
    if (key < KEY_COUNT) {
      // Ghost violet, brighter for harder notes (but never invisible).
      uint16_t l = 40u + (215u * velocity) / 127u;
      leds_set_color(key, (uint8_t)((GHOST_LED_R * l) / 255u), (uint8_t)((GHOST_LED_G * l) / 255u),
                     (uint8_t)((GHOST_LED_B * l) / 255u));
    }
  } else {
    note_off(key, note);
    restore_key_led(key);
  }
}
