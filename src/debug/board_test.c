// Board self-test. Diagnostic only: talks to the RP2040 GPIO and TinyUSB
// directly instead of going through the hardware layer.

#include "debug/board_test.h"
#include "debug/debug.h"
#include "input/mux.h"
#include "leds/leds.h"
#include "hal/leds_hw.h"
#include "config.h"

#include <stdbool.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "tusb.h"

#define PIN_TEST_PERIOD_US 5000000u
#define RAW_PERIOD_US      500000u
#define ANIM_FRAME_US      20000u  // 50 fps
#define ANIM_SPIN_FRAMES   150     // frames per full rainbow turn (~3 s)
#define ANIM_LEVEL         80      // keep current low while bringing up a board

static const uint8_t select_pins[MUX_SELECT_PIN_COUNT] = MUX_SELECT_PINS;
static const uint8_t key_map[KEY_COUNT][2]             = KEY_MAP;

// Pins checked for shorts. LED DIN goes into a high-impedance LED input, so
// it is safe to test the same way.
#define TEST_PIN_COUNT (MUX_SELECT_PIN_COUNT + 1)
static const char *const pin_names[TEST_PIN_COUNT] = {"S0", "S1", "S2", "S3", "LED DIN"};

static uint8_t test_pin(int i) {
  return i < MUX_SELECT_PIN_COUNT ? select_pins[i] : LED_PIN;
}
static uint16_t baseline[KEY_COUNT];
static uint32_t last_pin_test_us;
static uint32_t last_raw_us;
static uint32_t last_anim_us;
static uint32_t anim_frame;
static bool     terminal_was_open;

static void float_pin(uint8_t pin, bool pull_up) {
  gpio_init(pin);
  gpio_set_dir(pin, GPIO_IN);
  gpio_set_pulls(pin, pull_up, !pull_up);
}

// Read a pin with only a weak pull on it. Nothing is driven, so a short can't
// be damaged by this.
static bool read_pulled(uint8_t pin, bool pull_up) {
  float_pin(pin, pull_up);
  busy_wait_us_32(100);
  return gpio_get(pin);
}

static void run_pin_test(void) {
  bool to_gnd[TEST_PIN_COUNT], to_3v3[TEST_PIN_COUNT];
  bool any_fault = false, any_3v3 = false;

  debug_printf("\r\n---- pin test ----\r\n");

  for (int i = 0; i < TEST_PIN_COUNT; i++) {
    uint8_t p = test_pin(i);
    to_gnd[i] = !read_pulled(p, true);  // pulled up but reads low
    to_3v3[i] = read_pulled(p, false);  // pulled down but reads high
    float_pin(p, false);
    any_3v3 |= to_3v3[i];
  }

  for (int i = 0; i < TEST_PIN_COUNT; i++) {
    const char *state = to_gnd[i] ? "SHORT TO GND" : to_3v3[i] ? "SHORT TO 3V3" : "ok";
    debug_printf("%-7s GP%-2d %s\r\n", pin_names[i], test_pin(i), state);
    any_fault |= to_gnd[i] || to_3v3[i];
  }

  // Pin-to-pin: drive one pin low and see if a pulled-up neighbour follows.
  // Skipped if anything is shorted to 3V3, since driving low into that would
  // fight the supply.
  if (any_3v3) {
    debug_printf("pin-to-pin test skipped (fix the 3V3 short first)\r\n");
  } else {
    for (int a = 0; a < TEST_PIN_COUNT; a++) {
      if (to_gnd[a]) continue;
      for (int b = 0; b < TEST_PIN_COUNT; b++) {
        if (a == b) continue;
        uint8_t pb = test_pin(b);
        gpio_init(pb);
        gpio_set_dir(pb, GPIO_OUT);
        gpio_put(pb, 0);
        bool follows = !read_pulled(test_pin(a), true);
        float_pin(pb, false);
        float_pin(test_pin(a), false);
        if (follows && a < b) {
          debug_printf("%s and %s are SHORTED TOGETHER\r\n", pin_names[a], pin_names[b]);
          any_fault = true;
        }
      }
    }
  }

  debug_printf(any_fault ? "---- FAULTS FOUND ----\r\n" : "---- all pins ok ----\r\n");

  // Give the pins back to the mux and the LED PIO, and resend the LED frame
  // in case the pin test glitched the chain.
  mux_init();
  leds_hw_reclaim_pin();
  leds_clear();
}

static void take_baseline(void) {
  for (int i = 0; i < KEY_COUNT; i++) baseline[i] = mux_read(key_map[i][0]);
}

static void print_raw(void) {
  // Two lines of 8 keys so each fits in the debug buffer.
  // "*" = moved from its resting value (pressed), "x" = no sensor (reads ~0).
  for (int half = 0; half < 2; half++) {
    char line[DEBUG_BUFFER_SIZE];
    int  n = snprintf(line, sizeof line, "k%-2d:", half * 8);
    for (int i = half * 8; i < half * 8 + 8; i++) {
      uint16_t raw   = mux_read(key_map[i][0]);
      int      delta = (int)baseline[i] - (int)raw;
      if (delta < 0) delta = -delta;
      char mark = raw < HALL_DISCONNECTED_RAW ? 'x' : delta > BOARD_TEST_PRESS_DELTA ? '*' : ' ';
      n += snprintf(line + n, sizeof line - n, " %4u%c", (unsigned)raw, mark);
    }
    debug_printf("%s\r\n", line);
  }
  debug_printf("\r\n");
}

// Constant rainbow spin so the LED chain can be checked without a terminal.
// A pressed key shows white on top of it.
static void animate(void) {
  leds_rainbow_frame((uint8_t)((anim_frame * 256u) / ANIM_SPIN_FRAMES), ANIM_LEVEL);
  anim_frame = (anim_frame + 1) % ANIM_SPIN_FRAMES;

  for (int i = 0; i < KEY_COUNT; i++) {
    uint16_t raw   = mux_read(key_map[i][0]);
    int      delta = (int)baseline[i] - (int)raw;
    if (delta < 0) delta = -delta;
    if (raw >= HALL_DISCONNECTED_RAW && delta > BOARD_TEST_PRESS_DELTA) {
      leds_set_color(i, 255, 255, 255);
    }
  }
}

void board_test_init(void) {
  mux_init();
  leds_init();
  take_baseline();
  last_pin_test_us = time_us_32() - PIN_TEST_PERIOD_US;  // run straight away
  last_raw_us      = time_us_32();
  last_anim_us     = time_us_32();
}

void board_test_update(uint32_t now_us) {
  // Re-run everything when a terminal opens so nothing is missed
  bool terminal_open = tud_cdc_connected();
  if (terminal_open && !terminal_was_open) {
    debug_printf("\r\nBOARD TEST MODE (set BOARD_TEST_MODE false in config.h for normal use)\r\n");
    debug_printf(
        "Keep keys released during the pin test. Raw values: '*' = pressed, 'x' = no sensor\r\n");
    last_pin_test_us = now_us - PIN_TEST_PERIOD_US;
    take_baseline();  // resting values, so keep keys released when connecting
  }
  terminal_was_open = terminal_open;

  if (terminal_open) {
    if ((now_us - last_pin_test_us) >= PIN_TEST_PERIOD_US) {
      last_pin_test_us = now_us;
      run_pin_test();
    }

    if ((now_us - last_raw_us) >= RAW_PERIOD_US) {
      last_raw_us = now_us;
      print_raw();
    }
  }

  if ((now_us - last_anim_us) >= ANIM_FRAME_US) {
    last_anim_us = now_us;
    animate();
  }

  leds_update();
}
