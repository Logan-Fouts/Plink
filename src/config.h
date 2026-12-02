#pragma once

// All pins, thresholds and tunables. Everything here is a compile-time
// constant; change a value and rebuild.

// The on/off settings below are tested with #if, where an undefined `true`
// would silently count as 0, so true/false must be defined first.
#include <stdbool.h>

// ---- Keys ----
// Format: { mux_input_index, midi_note }. Entry n is net CHn = switch SW_HE(n+1),
// and it also lights LED n (LEDn+1 sits under SW_HEn+1 in the chain).
// The CHn net labels are NOT the mux input index (e.g. net CH6 lands on mux
// pin 21 = input 10), so the first column is remapped.
// The board is laid out like a piano starting on C: SW_HE1-9 are the white keys
// (C D E F G A B C D) and SW_HE10-16 the black keys, left to right.
// Verified against the KiCad netlist and PCB footprint positions.
// clang-format off
#define KEY_COUNT           16
#define KEY_MAP             { \
    { 0, 60}, { 1, 62}, { 2, 64}, { 3, 65}, /* CH0-3:   C  D  E  F  */ \
    { 4, 67}, { 5, 69}, {10, 71}, {11, 72}, /* CH4-7:   G  A  B  C  */ \
    {12, 74}, { 6, 61}, { 7, 63}, { 8, 66}, /* CH8-11:  D  C# D# F# */ \
    { 9, 68}, {15, 70}, {14, 73}, {13, 75}  /* CH12-15: G# A# C# D# */ \
}
// clang-format on

// ---- Mux (CD74HC4067) ----
#define MUX_SELECT_PINS      {0, 1, 2, 3}  // S0..S3 -> GP0..GP3
#define MUX_SELECT_PIN_COUNT 4
#define MUX_CHANNEL_COUNT    (1 << MUX_SELECT_PIN_COUNT)
#define MUX_ADC_GPIO         26  // SIG -> GP26 (ADC0)
#define MUX_SETTLE_US        10  // after switching channel; too short = crosstalk
#define MUX_SAMPLES          4   // ADC reads averaged per key

// ---- Hall sensor / key travel ----
// Position is 0..1000 (per mille of travel).
#define HALL_THRESHOLD_LOW     200  // timing starts when travel passes this
#define HALL_THRESHOLD_HIGH    700  // note is sent when travel passes this
#define HALL_THRESHOLD_RELEASE 150  // key counts as released below this

// Expected ADC change from rest to fully pressed (12-bit counts, 0-4095).
// Positive if the reading RISES when pressed, negative if it FALLS.
// Must not be 0. Use a conservative (small) value: the real span is learned automatically
// whenever a key goes further than this.
// Measured on the board: rest ~1774, fully pressed ~1029 (span ~745) -> reading
// FALLS. Kept a little under the measured span so a key can still reach 1000.
// If this is much smaller than the real span, the velocity thresholds sit too
// close together until the first full press and every note comes out loud.
#define HALL_DEFAULT_SPAN      (-700)
#define HALL_CALIBRATION_READS 32  // readings averaged for the resting value
// A key whose resting reading is below this at power-up has no sensor
// connected (SIG is pulled down) and is ignored until the next reset.
#define HALL_DISCONNECTED_RAW  100

// ---- Velocity ----
// Time between LOW and HIGH thresholds -> velocity, on a log curve (key speed
// is 1/time, so equal ratios of time feel like equal steps in loudness).
// With 2 ms / 80 ms: 3 ms -> ~113, 5 ms -> ~96, 10 ms -> ~72, 22 ms -> ~45.
// Watch "travel N us" in the debug output and tune: lower FAST_US if hard hits
// reach 127 too easily, raise SLOW_US if gentle presses all come out at 1.
#define VELOCITY_FAST_US   2000   // this fast or faster = 127
#define VELOCITY_SLOW_US   80000  // this slow or slower = 1
// Range of the velocity curve the encoder can set (see Rotary encoder below).
#define VELOCITY_CURVE_MIN (-4)
#define VELOCITY_CURVE_MAX 4

// ---- MIDI ----
#define MIDI_CHANNEL 0  // 0 = channel 1

// ---- Debug ----
// DEBUG: print key events, knob changes etc. over the USB serial port.
// DEBUG_STREAM_KEY: also stream that key's raw ADC value and position every
// 20 ms (useful for tuning). -1 turns the stream off.
// DEBUG_BUFFER_SIZE: longest debug line, including the terminating NUL.
#define DEBUG             true
#define DEBUG_STREAM_KEY  0
#define DEBUG_BUFFER_SIZE 96

// Board self-test: replaces normal key/MIDI handling with a pin short test and
// a live readout of all 16 keys over serial. See src/debug/board_test.h.
#define BOARD_TEST_MODE        false
#define BOARD_TEST_PRESS_DELTA 150  // raw change that counts as "pressed"

// ---- LEDs (WS2812) ----
#define LED_PIN        13   // LED_DIN -> GP13
#define LED_COUNT      KEY_COUNT
#define LED_BRIGHTNESS 255  // 0-255, global (full white draws ~60 mA per LED)
#define LED_PRESSED_R  0    // colour of a pressed key when LED_VELOCITY_COLOR
#define LED_PRESSED_G  120  // is off (still dimmed by velocity)
#define LED_PRESSED_B  255

// Pressed keys light up brighter the harder they are hit. Brightness follows a
// squared curve so it looks even to the eye; MIN_LEVEL keeps soft notes visible.
#define LED_VELOCITY_MIN_LEVEL 20  // 0-255, brightness at velocity 1
// Colour follows velocity too: soft = blue, through cyan/green/yellow, to
// red at full force. Hues on the 0-255 wheel (0 red, 85 green, 170 blue).
#define LED_VELOCITY_COLOR     true
#define LED_VELOCITY_HUE_SOFT  170
#define LED_VELOCITY_HUE_HARD  0
#define LED_BITRATE_HZ         800000

// LED indices in physical order, left to right across the keyboard
// (white keys are 0-8, black keys 9-15, so they interleave).
// clang-format off
#define LED_LEFT_TO_RIGHT { 0, 9, 1, 10, 2, 3, 11, 4, 12, 5, 13, 6, 7, 14, 8, 15 }
// clang-format on

// Startup animation (~2.5 s): the rainbow fills in left to right, spins
// across the keys, then fades out while still spinning.
#define LED_STARTUP_ANIMATION true
#define LED_STARTUP_STEP_MS   45    // delay between LEDs during the sweep
#define LED_STARTUP_SPIN_MS   1200  // rainbow spinning at full brightness
#define LED_STARTUP_FADE_MS   700   // spinning fade-out
#define LED_STARTUP_FRAME_MS  20

// Boot jingle: a short MIDI tune (src/midi/jingle.c) sent while the startup
// animation runs. Before the animation starts, wait up to JINGLE_MOUNT_WAIT_MS
// for the USB host to enumerate the device so the first notes are not lost
// (no wait if it is already up, or if JINGLE_ENABLED is false).
#define JINGLE_ENABLED       true
#define JINGLE_MOUNT_WAIT_MS 1000

// ---- Transpose buttons (active low, to GND) ----
#define TRANSPOSE_UP_PIN       14     // SHIFT_UP   -> GP14
#define TRANSPOSE_DOWN_PIN     15     // SHIFT_DOWN -> GP15
#define TRANSPOSE_MIN          (-24)  // semitones
#define TRANSPOSE_MAX          24
#define PUSHBUTTON_DEBOUNCE_US 10000  // 10 ms

// ---- Rotary encoder: multi-mode knob ----
// Turn: change the current mode's value; the key LEDs become a level meter in
// the mode's colour for ENCODER_DISPLAY_MS. Click: next mode; the LEDs show a
// menu with a pair of keys per mode, in the order below, the current one lit
// bright. Long press: reset the current mode to its default. Unlit keys always
// glow faintly in the current mode's colour (KNOB_GLOW_LEVEL).
//   cyan   = MIDI CC (ENCODER_CC, default 1 = mod wheel), 0-127
//   orange = velocity curve, VELOCITY_CURVE_MIN (harder to play loud) to
//            VELOCITY_CURVE_MAX (easier to play loud), 0 = as configured above
//   magenta = chord: every key plays single / octave / power / major / minor /
//            sus4 / maj7 / min7 (applies from the next key press)
//   green  = arpeggiator: off, then 12 speeds; hold keys and it steps up
//            through all their notes, flashing the key that is playing
//   yellow = pitch bend, +-ENCODER_BEND_RANGE detents; springs back to centre
//            ENCODER_BEND_RETURN_MS after you stop turning
//   white  = LED brightness
//   red    = looper (see Looper below): turn = undo / redo overdub layers,
//            long press = clear the loop
//   violet = ghost (experimental, see Ghost below): 0 = off, then how freely
//            it improvises; long press = forget what it learned
#define ENCODER_A_PIN            16     // ROT_A  -> GP16
#define ENCODER_B_PIN            17     // ROT_B  -> GP17
#define ENCODER_SW_PIN           18     // ROT_SW -> GP18
#define ENCODER_STEPS_PER_DETENT 4      // quadrature steps per click (EC11: 4)
#define ENCODER_REVERSE          false  // true if clockwise turns the value down
#define ENCODER_CC               1      // 1 = mod wheel, 74 = filter cutoff, ...
#define ENCODER_FAST_US          40000  // clicks closer than this count as fast
#define ENCODER_ACCEL            4      // step multiplier when turning fast
#define ENCODER_LONG_PRESS_US    600000
#define ENCODER_DISPLAY_MS       1500
#define ENCODER_BEND_RANGE       12   // detents from centre to full bend
#define ENCODER_BEND_RETURN_MS   250  // idle time before the bend springs back
#define ENCODER_BEND_GLIDE_MS    15   // one detent back towards centre per this
#define KNOB_GLOW_LEVEL          10   // 0-255, mode glow on unlit keys, 0 = off
#define KNOB_MENU_DIM_LEVEL      30   // 0-255, the other modes in the click menu

// ---- Arpeggiator ----
#define ARP_SLOWEST_MS   500  // step length at speed 1; each speed is 20% faster
#define ARP_GATE_PERCENT 60   // how much of each step the note sounds

// ---- Looper ----
// Select the looper knob mode (red, second to last); the transpose buttons then
// become looper controls (transpose works again in the other modes, and the
// loop keeps playing there):
//   SHIFT_DOWN = record: arm (recording starts on the first note) -> press
//                again to close the loop and play it -> overdub on / off.
//                When stopped: play from the top and overdub straight away.
//   SHIFT_UP   = play / stop (also closes the first recording, stopped).
//   knob turn  = undo / redo overdubs (layers that play; a new overdub
//                replaces any undone ones). Long press = clear the loop.
// In looper mode the glow on the keys shows the state: red = empty, blinking
// red = armed, brighter red = recording, green = playing, orange =
// overdubbing (with a playhead running left to right over the loop), blue =
// stopped.
#define LOOPER_MAX_EVENTS     2048  // note ons + offs in the whole loop (8 bytes each)
#define LOOPER_MAX_LAYERS     8     // first recording + overdubs
#define LOOPER_MIN_LENGTH_MS  100   // shorter first recordings are thrown away
#define LOOPER_PLAYHEAD_LEVEL 120   // 0-255, brightness of the playhead

// ---- Ghost (experimental) ----
// A call-and-response improviser (src/midi/ghost.h). Select the ghost knob mode
// (the last one, violet) and turn it up from 0 (off). Play a phrase and stop:
// it comes in on the next bar line at your tempo and answers for as many bars
// as you played, with notes it learned from you (a Markov chain over what you
// tend to play after each note), ending on a beat on your home note. Touch a
// key to take over again; that note starts your next phrase. Your phrase ends
// when you rest for GHOST_REST_BEATS: it comes in on the bar line after that.
//   1 = your rhythm, sticks closest to your phrases   2 = your rhythm, looser
//   3 = its own rhythm (from your playing), close   4 = looser, some leaps
//   5 = loosest, more leaps to nearby notes
// Long press forgets what it has learned. The ghost keeps answering in the
// other knob modes, and the looper records its notes when overdubbing.
// Its notes light their keys violet, and the glow brightens while it plays.
// The tempo is assumed to start on your phrase's first note (beat 1).
#define GHOST_MEMORY        128  // notes remembered (oldest are forgotten)
#define GHOST_LEVELS        5
#define GHOST_MIN_MEMORY    8    // notes it needs to have heard first
#define GHOST_MIN_CALL      3    // shorter phrases get no answer
#define GHOST_BEATS_PER_BAR 4
#define GHOST_REST_BEATS    2    // rest that ends your phrase (then the next bar)
#define GHOST_MAX_BARS      4    // longest answer
#define GHOST_BEAT_MIN_MS   375  // tempo range: 375-750 ms a beat (80-160 BPM)
#define GHOST_LEAP_PERCENT  15   // chance of a leap, per level above 3
#define GHOST_LEAP_MAX      5    // semitones: leaps stay this close
#define GHOST_GATE_PERCENT  90   // how much of its length each ghost note sounds
#define GHOST_LED_R         140  // colour of the ghost's notes and mode
#define GHOST_LED_G         40
#define GHOST_LED_B         255
