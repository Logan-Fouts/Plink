#include "input/controls.h"

#include "input/push_button.h"
#include "input/button.h"
#include "input/keys.h"
#include "midi/midi_out.h"
#include "midi/player.h"
#include "midi/looper.h"
#include "midi/ghost.h"
#include "leds/leds.h"
#include "debug/debug.h"
#include "usb/bootloader.h"
#include "hal/input_hw.h"
#include "hal/utils_hw.h"
#include "config.h"

#include <inttypes.h>
#include <stdbool.h>

static pushbutton_t down_button;
static pushbutton_t up_button;
static pushbutton_t knob_button;

// ---- Knob modes ----
// Turning the encoder changes the current mode's value; the keys' LEDs turn
// into a level meter in the mode's colour while you do. A short click moves to
// the next mode, a long press resets the current one to its default.

static void apply_cc(int16_t v) {
  midi_send_cc(ENCODER_CC, (uint8_t)v);
}
static void apply_velocity_curve(int16_t v) {
  button_set_velocity_curve((int8_t)v);
}
static void apply_bend(int16_t v) {
  midi_send_pitch_bend((int16_t)(((int32_t)v * 8191) / ENCODER_BEND_RANGE));
}
static void apply_brightness(int16_t v) {
  leds_set_brightness((uint8_t)v);
}
static int16_t get_loop_layers(void) {
  return looper_get_active_layers();
}

typedef struct {
  const char *name;
  int16_t     min, max, def;
  int16_t     step;     // per detent (x ENCODER_ACCEL when turned quickly)
  uint8_t     r, g, b;  // the mode's colour on the LEDs
  bool        springs;  // glides back to def when left alone (pitch bend)
  void (*apply)(int16_t value);
  // Optional (NULL = not used):
  int16_t (*get)(void);  // the real value, if something else can change it
  void (*reset)(void);   // long press does this instead of going back to def
  int16_t value;         // current value, starts at def
} knob_mode_t;

// In the order a click steps through them (and the click menu shows them).
enum {
  MODE_CC,
  MODE_VELOCITY_CURVE,
  MODE_CHORD,
  MODE_ARP,
  MODE_PITCH_BEND,
  MODE_BRIGHTNESS,
  MODE_LOOPER,
  MODE_GHOST,
  MODE_COUNT
};

// clang-format off
static knob_mode_t modes[MODE_COUNT] = {
    [MODE_CC] = {
        .name = "CC", .min = 0, .max = 127, .def = 0, .step = 2,
        .r = 0, .g = 160, .b = 255, .apply = apply_cc},
    [MODE_VELOCITY_CURVE] = {
        .name = "velocity curve", .min = VELOCITY_CURVE_MIN, .max = VELOCITY_CURVE_MAX, .def = 0, .step = 1,
        .r = 255, .g = 90, .b = 0, .apply = apply_velocity_curve},
    [MODE_CHORD] = {
        .name = "chord", .min = 0, .max = PLAYER_CHORDS - 1, .def = 0, .step = 1,
        .r = 255, .g = 0, .b = 200, .apply = player_set_chord},
    [MODE_ARP] = {
        .name = "arpeggiator", .min = 0, .max = PLAYER_ARP_RATES, .def = 0, .step = 1,
        .r = 0, .g = 255, .b = 60, .apply = player_set_arp_rate},
    [MODE_PITCH_BEND] = {
        .name = "pitch bend", .min = -ENCODER_BEND_RANGE, .max = ENCODER_BEND_RANGE, .def = 0, .step = 1,
        .r = 255, .g = 200, .b = 0, .springs = true, .apply = apply_bend},
    [MODE_BRIGHTNESS] = {
        .name = "LED brightness", .min = 4, .max = 255, .def = LED_BRIGHTNESS, .step = 8,
        .r = 255, .g = 255, .b = 255, .apply = apply_brightness},
    [MODE_LOOPER] = {
        .name = "looper layers", .min = 0, .max = LOOPER_MAX_LAYERS, .def = 0, .step = 1,
        .r = 255, .g = 0, .b = 0, .apply = looper_set_active_layers,
        .get = get_loop_layers, .reset = looper_clear},
    [MODE_GHOST] = {
        .name = "ghost", .min = 0, .max = GHOST_LEVELS, .def = 0, .step = 1,
        .r = GHOST_LED_R, .g = GHOST_LED_G, .b = GHOST_LED_B, .apply = ghost_set_level,
        .get = ghost_get_level, .reset = ghost_forget},
};
// clang-format on

static int      mode            = MODE_CC;
static uint32_t last_detent_us  = 0;
static uint32_t knob_down_us    = 0;
static uint32_t last_glide_us   = 0;
static bool     long_press_done = false;

// ---- Looper colours ----
// In looper mode the glow and the meter use the looper's state colour.

static void looper_colour(looper_state_t s, uint8_t *r, uint8_t *g, uint8_t *b) {
  static const uint8_t COLOURS[][3] = {
      [LOOPER_EMPTY]       = {255, 0, 0},    // red (the mode's colour)
      [LOOPER_ARMED]       = {255, 0, 0},    // red, blinking
      [LOOPER_RECORDING]   = {255, 0, 0},    // red, brighter
      [LOOPER_PLAYING]     = {0, 255, 40},   // green + playhead
      [LOOPER_OVERDUBBING] = {255, 110, 0},  // orange + playhead
      [LOOPER_STOPPED]     = {0, 40, 255},   // blue
  };
  *r = COLOURS[s][0];
  *g = COLOURS[s][1];
  *b = COLOURS[s][2];
}

static inline uint8_t dim(uint8_t c, uint8_t level) {
  return (uint8_t)((c * level) / 255u);
}

// Faint glow on every unlit key, always on, so the mode is visible at a glance:
// the mode's colour, or in looper mode the looper's state colour with a
// playhead running across the keys while the loop plays.
static void update_glow(uint32_t now_us) {
  uint8_t r = modes[mode].r, g = modes[mode].g, b = modes[mode].b;
  uint8_t level    = KNOB_GLOW_LEVEL;
  int     playhead = -1;  // physical position, -1 = none

  if (mode == MODE_LOOPER) {
    looper_state_t s = looper_get_state();
    looper_colour(s, &r, &g, &b);
    if (s == LOOPER_ARMED && ((now_us / 250000u) & 1u)) level = 0;  // blink
    if (s == LOOPER_RECORDING)
      level = (uint8_t)(KNOB_GLOW_LEVEL * 3 > 255 ? 255 : KNOB_GLOW_LEVEL * 3);
    if ((s == LOOPER_PLAYING || s == LOOPER_OVERDUBBING) && looper_get_length_us()) {
      playhead = (int)(((uint64_t)looper_get_position_us() * LED_COUNT) / looper_get_length_us());
    }
  }

  // The ghost glows brighter while it is answering.
  if (mode == MODE_GHOST && ghost_is_playing())
    level = (uint8_t)(KNOB_GLOW_LEVEL * 3 > 255 ? 255 : KNOB_GLOW_LEVEL * 3);

  for (int pos = 0; pos < LED_COUNT; pos++) {
    uint8_t l = pos == playhead ? LOOPER_PLAYHEAD_LEVEL : level;
    leds_set_background(leds_index_at(pos), dim(r, l), dim(g, l), dim(b, l));
  }
}

// After a click: every mode gets its own group of LEDs, left to right in the
// order you click through them. The current one is bright, the others dim.
static void show_menu(void) {
  const int width = LED_COUNT / MODE_COUNT;
  for (int pos = 0; pos < LED_COUNT; pos++) {
    int i = pos / width;
    if (i >= MODE_COUNT) {
      leds_set_overlay(leds_index_at(pos), 0, 0, 0);
      continue;
    }
    uint8_t l = i == mode ? 255 : KNOB_MENU_DIM_LEVEL;
    leds_set_overlay(leds_index_at(pos), dim(modes[i].r, l), dim(modes[i].g, l),
                     dim(modes[i].b, l));
  }
  leds_show_overlay(ENCODER_DISPLAY_MS);
}

static void show_mode(const knob_mode_t *m) {
  uint8_t level = (uint8_t)(((int32_t)(m->value - m->min) * 255) / (m->max - m->min));
  uint8_t r = m->r, g = m->g, b = m->b;
  if (m == &modes[MODE_LOOPER]) {
    looper_state_t s = looper_get_state();
    looper_colour(s, &r, &g, &b);
    if (s == LOOPER_ARMED || s == LOOPER_RECORDING) level = 255;  // no layers yet
  }
  leds_show_bar(level, r, g, b, ENCODER_DISPLAY_MS);
}

static void set_value(knob_mode_t *m, int32_t v) {
  if (v < m->min) v = m->min;
  if (v > m->max) v = m->max;
  if (v != m->value) {
    m->apply((int16_t)v);
    m->value = m->get ? m->get() : (int16_t)v;
    debug_printf("%s %d\r\n", m->name, (int)m->value);
  }
  show_mode(m);
}

static void knob_update(uint32_t now_us) {
  knob_mode_t *m = &modes[mode];
  if (m->get) m->value = m->get();

  int32_t d = input_hw_encoder_take_detents();
  if (d != 0) {
    // Turning quickly takes bigger steps (only where the range is large).
    int32_t step = m->step;
    if ((now_us - last_detent_us) < ENCODER_FAST_US && (m->max - m->min) > 32) {
      step *= ENCODER_ACCEL;
    }
    last_detent_us = now_us;
    set_value(m, m->value + d * step);
  }

  // Spring-loaded modes glide back to their default once you let go.
  if (m->springs && m->value != m->def &&
      (now_us - last_detent_us) >= ENCODER_BEND_RETURN_MS * 1000u &&
      (now_us - last_glide_us) >= ENCODER_BEND_GLIDE_MS * 1000u) {
    last_glide_us = now_us;
    set_value(m, m->value + (m->value > m->def ? -1 : 1));
  }

  pushbutton_event_t e =
      pushbutton_update(&knob_button, input_hw_button_down(ENCODER_SW_PIN), now_us);
  if (e == PUSHBUTTON_EVENT_PRESSED) {
    knob_down_us    = now_us;
    long_press_done = false;
  } else if (pushbutton_is_pressed(&knob_button) && !long_press_done &&
             (now_us - knob_down_us) >= ENCODER_LONG_PRESS_US) {
    long_press_done = true;
    debug_printf("%s reset\r\n", m->name);
    if (mode == MODE_GHOST) debug_printf("ghost forgot %d notes\r\n", (int)ghost_get_memory());
    if (m->reset) {
      m->reset();
      m->value = m->get ? m->get() : m->def;
      show_mode(m);
    } else {
      set_value(m, m->def);
    }
  } else if (e == PUSHBUTTON_EVENT_RELEASED && !long_press_done) {
    if (m->springs) set_value(m, m->def);  // don't leave a bend hanging
    mode = (mode + 1) % MODE_COUNT;
    debug_printf("knob mode: %s\r\n", modes[mode].name);
    if (modes[mode].get) modes[mode].value = modes[mode].get();
    show_menu();
  }
}

// ---- Looper transport ----
// In looper mode the transpose buttons become record (down) and play/stop (up).

static void looper_button(bool record, uint32_t now_us) {
  if (record) {
    looper_record_pressed(now_us);
  } else {
    looper_play_pressed(now_us);
  }
  looper_state_t s = looper_get_state();
  debug_printf("looper: %s, %d/%d layers, %" PRIu32 " ms\r\n", looper_state_name(s),
               (int)looper_get_active_layers(), (int)looper_get_layers(),
               looper_get_length_us() / 1000u);
  modes[MODE_LOOPER].value = looper_get_active_layers();
  show_mode(&modes[MODE_LOOPER]);
}

// ---- Transpose buttons ----

void controls_init(void) {
  input_hw_init_button(TRANSPOSE_DOWN_PIN);
  input_hw_init_button(TRANSPOSE_UP_PIN);
  input_hw_init_button(ENCODER_SW_PIN);
  input_hw_encoder_init();
  pushbutton_init(&down_button);
  pushbutton_init(&up_button);
  pushbutton_init(&knob_button);
  for (int i = 0; i < MODE_COUNT; i++) modes[i].value = modes[i].def;
  looper_init(player_loop_note);
  ghost_init(player_ghost_note, utils_hw_time_us());
  update_glow(utils_hw_time_us());
}

// One button was pressed. If the other is already held, reset to 0;
// otherwise shift by one semitone.
static void on_press(int8_t delta, const pushbutton_t *other) {
  if (pushbutton_is_pressed(other)) {
    keys_set_transpose(0);
  } else {
    keys_shift_transpose(delta);
  }
}

void controls_update(uint32_t now_us) {
  pushbutton_event_t down =
      pushbutton_update(&down_button, input_hw_button_down(TRANSPOSE_DOWN_PIN), now_us);
  pushbutton_event_t up =
      pushbutton_update(&up_button, input_hw_button_down(TRANSPOSE_UP_PIN), now_us);

  // Encoder button + both transpose buttons: reboot into the USB bootloader.
  if (pushbutton_is_pressed(&knob_button) && pushbutton_is_pressed(&down_button) &&
      pushbutton_is_pressed(&up_button)) {
    debug_printf("rebooting into BOOTSEL\r\n");
    bootloader_enter();
  }

  if (mode == MODE_LOOPER) {
    if (down == PUSHBUTTON_EVENT_PRESSED) looper_button(true, now_us);
    if (up == PUSHBUTTON_EVENT_PRESSED) looper_button(false, now_us);
  } else {
    if (down == PUSHBUTTON_EVENT_PRESSED) on_press(-1, &up_button);
    if (up == PUSHBUTTON_EVENT_PRESSED) on_press(+1, &down_button);
  }

  knob_update(now_us);
  update_glow(now_us);

  static bool ghost_was_playing = false;
  bool        ghost_playing     = ghost_is_playing();
  if (ghost_playing && !ghost_was_playing) {
    debug_printf("ghost: answering at %d BPM\r\n", (int)(60000000u / ghost_get_beat_us()));
  }
  ghost_was_playing = ghost_playing;
}
