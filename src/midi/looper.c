#include "midi/looper.h"

#include "config.h"

#include <stddef.h>
#include <string.h>

typedef struct {
  uint32_t t_us;  // position in the loop
  uint8_t  key;
  uint8_t  note;
  uint8_t  velocity;  // 0 = note off
  uint8_t  layer;
} loop_event_t;

// Events are kept sorted by time. Overdubbed notes are inserted at the
// playback cursor, so they are counted as already played this time round.
static loop_event_t events[LOOPER_MAX_EVENTS];
static uint16_t     event_count = 0;
static uint16_t     cursor      = 0;  // next event to play

static looper_output_fn output = NULL;
static looper_state_t   state  = LOOPER_EMPTY;

static uint32_t length_us = 0;
static uint32_t start_us  = 0;  // when the current pass began (or the first recording)
static uint32_t pos_us    = 0;  // loop position at the last update
static uint32_t cycles    = 0;

static uint8_t  layers    = 0;  // layers recorded
static uint8_t  active    = 0;  // layers that play
static uint8_t  rec_layer = 0;
static uint16_t rec_added = 0;  // events added to rec_layer

// Notes recorded on but not yet off in the layer being recorded, so they can
// be closed when recording stops. Offs with no matching on are not recorded.
static uint8_t  rec_open[128];
static uint16_t rec_open_total = 0;

// Notes the loop itself has on, so loop offs never cut off a live note.
static uint8_t sounding[128];
static uint8_t sounding_key[128];

// ---- Playback ----

static void play_event(const loop_event_t *e) {
  if (e->layer >= active) return;
  if (e->velocity) {
    if (sounding[e->note] < 255) sounding[e->note]++;
    sounding_key[e->note] = e->key;
    output(e->key, e->note, e->velocity);
  } else if (sounding[e->note]) {
    sounding[e->note]--;
    output(sounding_key[e->note], e->note, 0);
  }
}

static void silence(void) {
  for (int n = 0; n < 128; n++) {
    while (sounding[n]) {
      sounding[n]--;
      output(sounding_key[n], (uint8_t)n, 0);
    }
  }
}

// First event after position t.
static uint16_t index_after(uint32_t t) {
  uint16_t i = 0;
  while (i < event_count && events[i].t_us <= t) i++;
  return i;
}

static void restart(uint32_t now_us) {
  start_us = now_us;
  pos_us   = 0;
  cursor   = 0;
}

void looper_update(uint32_t now_us) {
  if (state != LOOPER_PLAYING && state != LOOPER_OVERDUBBING) return;

  uint32_t pos = now_us - start_us;
  while (pos >= length_us) {  // came round: finish this pass, start the next
    while (cursor < event_count) play_event(&events[cursor++]);
    cursor = 0;
    start_us += length_us;
    pos -= length_us;
    cycles++;
  }
  while (cursor < event_count && events[cursor].t_us <= pos) play_event(&events[cursor++]);
  pos_us = pos;
}

// ---- Recording ----

static void insert_event(uint16_t at, uint32_t t, uint8_t key, uint8_t note, uint8_t velocity) {
  memmove(&events[at + 1], &events[at], (size_t)(event_count - at) * sizeof(events[0]));
  events[at] = (loop_event_t){t, key, note, velocity, rec_layer};
  event_count++;
  rec_added++;
}

// Where a note played now goes: appended while recording the first layer,
// at the playback cursor while overdubbing.
static void add_event(uint8_t key, uint8_t note, uint8_t velocity, uint32_t now_us) {
  if (state == LOOPER_RECORDING) {
    uint32_t t = now_us - start_us;
    if (event_count && t < events[event_count - 1].t_us) t = events[event_count - 1].t_us;
    insert_event(event_count, t, key, note, velocity);
  } else {
    insert_event(cursor, pos_us, key, note, velocity);
    cursor++;  // already "played" this pass
  }
}

void looper_record_note(uint8_t key, uint8_t note, uint8_t velocity, uint32_t now_us) {
  if (note > 127) return;
  if (state == LOOPER_ARMED && velocity) {
    state     = LOOPER_RECORDING;  // the first note starts the loop
    start_us  = now_us;
    rec_layer = 0;
    rec_added = 0;
  }
  if (state != LOOPER_RECORDING && state != LOOPER_OVERDUBBING) return;

  if (velocity) {
    // Keep room for the offs of every open note, so none can be left hanging.
    if (event_count + rec_open_total + 1u >= LOOPER_MAX_EVENTS) return;
    if (rec_open[note] == 255) return;
    rec_open[note]++;
    rec_open_total++;
  } else {
    if (!rec_open[note]) return;  // was already held when recording started
    rec_open[note]--;
    rec_open_total--;
  }
  add_event(key, note, velocity, now_us);
}

// Add note offs for anything still held (in the layer being recorded). Offs
// light no LED of their own, so the key does not matter.
static void close_open_notes(uint32_t now_us) {
  for (int n = 0; n < 128; n++) {
    while (rec_open[n]) {
      rec_open[n]--;
      add_event(0, (uint8_t)n, 0, now_us);
    }
  }
  rec_open_total = 0;
}

// Finish the first recording; returns false if it was too short to keep.
static bool close_first_layer(uint32_t now_us) {
  uint32_t length = now_us - start_us;
  if (length < LOOPER_MIN_LENGTH_MS * 1000u) {
    looper_clear();
    return false;
  }
  // Notes still held end with the loop.
  close_open_notes(start_us + length - 1u);
  length_us = length;
  layers    = 1;
  active    = 1;
  return true;
}

static void end_overdub(void) {
  close_open_notes(0);  // at the cursor
  if (rec_added == 0) {
    layers--;           // nothing played: don't keep an empty layer
    active = layers;
  }
  state = LOOPER_PLAYING;
}

// Forget the layers that were undone (a new overdub replaces them).
static void drop_inactive_layers(void) {
  uint16_t kept = 0;
  for (uint16_t i = 0; i < event_count; i++) {
    if (events[i].layer < active) events[kept++] = events[i];
  }
  event_count = kept;
  layers      = active;
  cursor      = index_after(pos_us);
}

static bool start_overdub(void) {
  if (active < layers) drop_inactive_layers();
  if (layers >= LOOPER_MAX_LAYERS) return false;
  rec_layer = layers;
  rec_added = 0;
  layers++;
  active = layers;
  state  = LOOPER_OVERDUBBING;
  return true;
}

// ---- Transport ----

void looper_record_pressed(uint32_t now_us) {
  switch (state) {
  case LOOPER_EMPTY: state = LOOPER_ARMED; break;
  case LOOPER_ARMED: state = LOOPER_EMPTY; break;
  case LOOPER_RECORDING:
    if (close_first_layer(now_us)) {
      state = LOOPER_PLAYING;
      restart(now_us);
    }
    break;
  case LOOPER_PLAYING: start_overdub(); break;
  case LOOPER_OVERDUBBING: end_overdub(); break;
  case LOOPER_STOPPED:
    state = LOOPER_PLAYING;
    restart(now_us);
    start_overdub();        // stays plain playing if the layer limit is reached
    looper_update(now_us);  // play anything at the very start
    break;
  }
}

void looper_play_pressed(uint32_t now_us) {
  switch (state) {
  case LOOPER_EMPTY: break;
  case LOOPER_ARMED: state = LOOPER_EMPTY; break;
  case LOOPER_RECORDING:
    if (close_first_layer(now_us)) state = LOOPER_STOPPED;
    break;
  case LOOPER_OVERDUBBING:
    end_overdub();
    // fall through
  case LOOPER_PLAYING:
    silence();
    state = LOOPER_STOPPED;
    break;
  case LOOPER_STOPPED:
    state = LOOPER_PLAYING;
    restart(now_us);
    looper_update(now_us);
    break;
  }
}

void looper_clear(void) {
  if (output) silence();
  memset(rec_open, 0, sizeof(rec_open));
  memset(sounding, 0, sizeof(sounding));
  rec_open_total = 0;
  event_count    = 0;
  cursor         = 0;
  length_us      = 0;
  pos_us         = 0;
  layers         = 0;
  active         = 0;
  state          = LOOPER_EMPTY;
}

void looper_init(looper_output_fn out) {
  output = NULL;  // start from nothing without sending any note offs
  looper_clear();
  output = out;
  cycles = 0;
}

// ---- Layers / info ----

void looper_set_active_layers(int16_t active_layers) {
  if (state == LOOPER_RECORDING || state == LOOPER_OVERDUBBING) return;
  if (active_layers < 0) active_layers = 0;
  if (active_layers > layers) active_layers = layers;
  if (active_layers == active) return;
  silence();  // notes from layers going away must not hang
  active = (uint8_t)active_layers;
}

looper_state_t looper_get_state(void) {
  return state;
}

const char *looper_state_name(looper_state_t s) {
  switch (s) {
  case LOOPER_EMPTY: return "empty";
  case LOOPER_ARMED: return "armed";
  case LOOPER_RECORDING: return "recording";
  case LOOPER_PLAYING: return "playing";
  case LOOPER_OVERDUBBING: return "overdubbing";
  case LOOPER_STOPPED: return "stopped";
  }
  return "?";
}

uint8_t looper_get_layers(void) {
  return layers;
}
uint8_t looper_get_active_layers(void) {
  return active;
}
uint32_t looper_get_length_us(void) {
  return length_us;
}
uint32_t looper_get_position_us(void) {
  return pos_us;
}
uint32_t looper_get_cycles(void) {
  return cycles;
}
