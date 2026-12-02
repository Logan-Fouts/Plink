#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "tusb.h"

#include "config.h"
#include "debug/board_test.h"
#include "debug/debug.h"
#include "input/controls.h"
#include "input/keys.h"
#include "leds/leds.h"
#include "midi/ghost.h"
#include "midi/jingle.h"
#include "midi/looper.h"
#include "midi/player.h"

// Any value: core 1 pushes it to say it is running, core 0 pushes it back.
#define CORE1_READY_FLAG 123

static void core1_entry(void) {
  multicore_fifo_push_blocking(CORE1_READY_FLAG);
  multicore_fifo_pop_blocking();

  // Nothing runs on core 1 yet. TinyUSB is not thread safe, so core 1 must not
  // call tud_* or debug_printf(); send anything it needs to report to core 0
  // through the multicore FIFO or a queue_t instead.
  while (true) {
    __wfe();
  }
}

static void start_core1(void) {
  multicore_launch_core1(core1_entry);
  multicore_fifo_pop_blocking();
  multicore_fifo_push_blocking(CORE1_READY_FLAG);
}

// Incoming MIDI and serial data is not used. Read it anyway so the host never
// sees full buffers.
static void drain_usb_input(void) {
  uint8_t packet[4];
  while (tud_midi_available()) tud_midi_packet_read(packet);
  while (tud_cdc_available()) tud_cdc_read_char();
}

#if BOARD_TEST_MODE

static void run_board_test(void) {
  board_test_init();
  start_core1();
  while (true) {
    tud_task();
    drain_usb_input();
    board_test_update(time_us_32());
  }
}

#else

// Runs between startup animation frames: keep USB alive and play the jingle.
static void startup_tick(uint32_t elapsed_ms) {
  tud_task();
  jingle_update(elapsed_ms);
}

// Give the USB host a moment to enumerate the device so the jingle isn't
// sent into the void. Returns early once mounted.
static void wait_for_usb_mount(void) {
#if JINGLE_ENABLED
  uint32_t start = time_us_32();
  while (!tud_mounted() && (time_us_32() - start) < JINGLE_MOUNT_WAIT_MS * 1000u) {
    tud_task();
  }
#endif
}

static void run_keyboard(void) {
  controls_init();
  keys_init();  // calibrates with the LEDs off and the keys at rest
  wait_for_usb_mount();
  leds_startup_animation(startup_tick);
  jingle_stop();
  start_core1();

  bool terminal_was_open = false;
  while (true) {
    tud_task();

    // Report calibration whenever a serial terminal is opened, since anything
    // printed at power-up is lost before the terminal connects.
    bool terminal_open = tud_cdc_connected();
    if (terminal_open && !terminal_was_open) keys_print_calibration();
    terminal_was_open = terminal_open;

    drain_usb_input();

    uint32_t now_us = time_us_32();
    looper_update(now_us);  // first: overdubs are placed at this position
    controls_update(now_us);
    keys_update(now_us);
    player_update(now_us);  // arpeggiator clock
    ghost_update(now_us);   // ghost improviser answers
    leds_update();          // send LED changes (if any)
  }
}

#endif

int main(void) {
  stdio_init_all();
  tusb_init();
#if BOARD_TEST_MODE
  run_board_test();
#else
  run_keyboard();
#endif
}
