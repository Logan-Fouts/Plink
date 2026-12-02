#include "input/keys.h"

#include "input/button.h"
#include "input/mux.h"
#include "midi/player.h"
#include "debug/debug.h"
#include "leds/leds.h"
#include "config.h"

#include <stdbool.h>

// A key = which mux channel it is on + which note it plays + its Hall state.
typedef struct {
  uint8_t  mux_channel;
  uint8_t  note;       // base note from KEY_MAP
  bool     connected;  // false if no sensor was found on this channel
  button_t button;
} keyswitch_t;

static const uint8_t KEY_MAP_TABLE[KEY_COUNT][2] = KEY_MAP;  // {mux channel, note}

static keyswitch_t keys[KEY_COUNT];
static int8_t      transpose = 0;

// Measure a key's resting value (average of several readings), work out
// whether a sensor is connected, and reset its learned full-press value.
// The key must be at rest while this runs.
static void calibrate_key(keyswitch_t *k) {
  uint32_t sum = 0;
  for (int n = 0; n < HALL_CALIBRATION_READS; n++) {
    sum += mux_read(k->mux_channel);
  }
  uint16_t rest = (uint16_t)(sum / HALL_CALIBRATION_READS);
  k->connected  = rest >= HALL_DISCONNECTED_RAW;
  button_init(&k->button, rest);
}

void keys_init(void) {
  mux_init();
  leds_init();

  for (int i = 0; i < KEY_COUNT; i++) {
    keys[i].mux_channel = KEY_MAP_TABLE[i][0];
    keys[i].note        = KEY_MAP_TABLE[i][1];
    calibrate_key(&keys[i]);
  }
}

void keys_print_calibration(void) {
  for (int i = 0; i < KEY_COUNT; i++) {
    const keyswitch_t *k = &keys[i];
    debug_printf("key %2d mux %2d note %3d rest %4d %s\r\n", i, k->mux_channel, k->note,
                 (int)k->button.rest_raw, k->connected ? "ok" : "NOT CONNECTED");
  }
}

void keys_set_transpose(int8_t semitones) {
  if (semitones < TRANSPOSE_MIN) semitones = TRANSPOSE_MIN;
  if (semitones > TRANSPOSE_MAX) semitones = TRANSPOSE_MAX;
  if (semitones != transpose) {
    transpose = semitones;
    debug_printf("transpose %+d\r\n", (int)transpose);
  }
}

void keys_shift_transpose(int8_t semitones) {
  keys_set_transpose((int8_t)(transpose + semitones));
}

void keys_update(uint32_t now_us) {
#if DEBUG_STREAM_KEY >= 0
  static uint32_t last_stream_us = 0;
#endif

  for (int i = 0; i < KEY_COUNT; i++) {
    keyswitch_t *k = &keys[i];
    if (!k->connected) continue;  // nothing wired to this channel

    uint16_t       raw = mux_read(k->mux_channel);
    button_event_t e   = button_update(&k->button, raw, now_us);

    if (e.type == BUTTON_EVENT_PRESSED) {
      // The player remembers which notes it sent, so the release matches even
      // if the transpose or chord changes while the key is held.
      int n = k->note + transpose;
      leds_set_velocity(i, e.velocity);
      player_key_down((uint8_t)i, (int16_t)n, e.velocity, now_us);
      debug_printf("key %d note %d pressed, velocity %d (travel %u us)\r\n", i, n, e.velocity,
                   (unsigned)e.travel_us);
    } else if (e.type == BUTTON_EVENT_RELEASED) {
      player_key_up((uint8_t)i);
      leds_off(i);
      debug_printf("key %d released\r\n", i);
    }

#if DEBUG_STREAM_KEY >= 0
    if (i == DEBUG_STREAM_KEY && (now_us - last_stream_us) >= 20000) {
      last_stream_us = now_us;
      debug_printf("raw %u pos %d\r\n", (unsigned)raw, (int)button_position(&k->button));
    }
#endif
  }
}
