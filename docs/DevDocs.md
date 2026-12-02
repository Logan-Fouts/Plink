# Plink Developer Guide

How the Plink firmware is put together, how a key press becomes a MIDI note, and how to change, extend and test it. For building and flashing, see the [README](../README.md).

## Contents

1. [Architecture](#architecture)
2. [Startup and the main loop](#startup-and-the-main-loop)
3. [Modules](#modules)
4. [From key press to MIDI note](#from-key-press-to-midi-note)
5. [Front-panel controls](#front-panel-controls)
6. [Player: chords and arpeggiator](#player-chords-and-arpeggiator)
7. [Looper](#looper)
8. [LEDs](#leds)
9. [USB](#usb)
10. [Hardware abstraction layer](#hardware-abstraction-layer)
11. [Conventions](#conventions)
12. [Testing](#testing)
13. [Code style, linting and CI](#code-style-linting-and-ci)
14. [Debugging and bring-up](#debugging-and-bring-up)
15. [Common tasks](#common-tasks)
16. [Known limitations](#known-limitations)

---

## Architecture

The firmware is C11 on the Pico SDK and TinyUSB. It is layered so that most of the logic compiles and runs on a desktop machine for unit tests:

```
┌───────────────────────────────────────────────────────────────────┐
│ main.c        startup, main loop, board-test mode                 │  platform glue
│ usb/          TinyUSB config, descriptors, bootloader entry       │
│ debug/board_test.c                                                │
├───────────────────────────────────────────────────────────────────┤
│ input/  keys · controls                                           │  application
│ midi/   player · midi_out · jingle                                │
│ leds/   leds                                                      │
│ debug/  debug                                                     │
├───────────────────────────────────────────────────────────────────┤
│ input/  button · push_button · encoder · mux                      │  pure logic
│ midi/   looper                                                    │  (unit tested)
├───────────────────────────────────────────────────────────────────┤
│ hal/          *_hw.h interfaces                                   │  HAL
│ hal/rp2040/   Pico SDK implementations                            │
│ test/fakes/   host-side fakes for unit tests                      │
└───────────────────────────────────────────────────────────────────┘
```

- **Pure logic** modules take readings and timestamps as arguments and touch no hardware. `mux` reaches the hardware only through the HAL.
- **Application** modules wire the logic together. They reach the hardware only through `hal/*_hw.h`, never through Pico SDK headers.
- **Platform glue** (`main.c`, `usb/`, the board self-test) talks to the Pico SDK and TinyUSB directly. It is small and not unit tested.
- **Configuration** lives in [`src/config.h`](../src/config.h): every pin, threshold, timing and feature switch. No other file hard-codes them.

The folder is `src/hal/` and not `src/hardware/` on purpose: the Pico SDK's headers live under `hardware/` (`hardware/pio.h`, `hardware/adc.h`), and a project folder with the same name would shadow them.

## Startup and the main loop

Everything runs on **core 0**. Core 1 is started and parked, ready for future work (see [Known limitations](#known-limitations)).

```
main
 ├─ stdio_init_all, tusb_init
 └─ run_keyboard                         (run_board_test if BOARD_TEST_MODE)
     ├─ controls_init      buttons, encoder IRQ, looper, knob glow
     ├─ keys_init          mux + LEDs, calibrate every key at rest
     ├─ wait_for_usb_mount up to JINGLE_MOUNT_WAIT_MS
     ├─ leds_startup_animation(startup_tick)   ~2.5 s; tud_task + jingle between frames
     ├─ jingle_stop
     ├─ start_core1        FIFO handshake, core 1 then sleeps
     └─ loop forever:
         tud_task()               USB housekeeping
         keys_print_calibration() when a serial terminal has just opened
         drain_usb_input()        incoming MIDI/serial is read and discarded
         looper_update(now)       first, so overdubs land at this loop position
         controls_update(now)     buttons, knob, looper transport
         keys_update(now)         scan keys → player → MIDI, LEDs
         player_update(now)       arpeggiator clock
         leds_update()            send the LED frame if it changed
```

The loop never blocks for long. A key scan is 16 × `mux_read` (about 20 µs each), and `leds_update` sends a frame only when something has changed and the previous frame has finished. The rotary encoder is decoded in a GPIO interrupt, so turns are not lost while the loop is busy.

## Modules

| Module | Files | Responsibility |
| --- | --- | --- |
| **keys** | `input/keys.{c,h}` | Owns the 16 keys. Calibrates them at boot, scans them every pass, applies transpose, and hands presses and releases to the player and LEDs. |
| **button** | `input/button.{c,h}` | Hall-effect key state machine: raw ADC reading → travel position → press/release events with velocity. Learns each key's full-press value. Pure logic. |
| **mux** | `input/mux.{c,h}` | Selects a CD74HC4067 channel and returns an averaged 12-bit reading. |
| **push_button** | `input/push_button.{c,h}` | Debouncing for ordinary push buttons. Pure logic. |
| **encoder** | `input/encoder.{c,h}` | Quadrature decoder for the rotary encoder. Pure logic, called from the GPIO interrupt in `hal/rp2040/input_hw_rp2040.c`. |
| **controls** | `input/controls.{c,h}` | Front panel: transpose buttons, the multi-mode knob, looper transport, and the bootloader button combo. Drives the knob's LED feedback. |
| **player** | `midi/player.{c,h}` | Between the keys and MIDI out: chord mode, the arpeggiator, per-note reference counts, and feeding live notes to the looper. |
| **looper** | `midi/looper.{c,h}` | Records the notes the player sends and loops them, with overdub layers and undo/redo. Pure logic: plays back through a callback. |
| **ghost** | `midi/ghost.{c,h}` | Experimental call-and-response improviser: learns your key presses and answers your phrases with a Markov chain over them. Pure logic: plays through a callback. |
| **midi_out** | `midi/midi_out.{c,h}` | Note on/off, CC and pitch bend on `MIDI_CHANNEL` over USB MIDI. Drops messages until the host has enumerated the device. |
| **jingle** | `midi/jingle.{c,h}` | The short tune played over the startup animation. |
| **leds** | `leds/leds.{c,h}`, `leds/ws2812.pio` | Buffered NeoPixel driver with key colours, background glow and timed overlays. |
| **debug** | `debug/debug.{c,h}` | `debug_printf()` over USB serial. |
| **board_test** | `debug/board_test.{c,h}` | Board bring-up self-test (`BOARD_TEST_MODE`). |
| **usb** | `usb/tusb_config.h`, `usb/usb_descriptors.c`, `usb/bootloader.{c,h}` | TinyUSB configuration and descriptors for the composite serial + MIDI device, and rebooting into the USB bootloader. |
| **hal** | `hal/*_hw.h`, `hal/rp2040/*.c` | See [Hardware abstraction layer](#hardware-abstraction-layer). |

## From key press to MIDI note

### 1. Reading the sensor (`mux_read`)

1. Drive the select lines S0–S3 with the channel number.
2. Wait `MUX_SETTLE_US` (10 µs).
3. **Discard one ADC conversion.** The ADC's sample-and-hold capacitor still holds charge from the previous channel. Without this, a pressed key bleeds into the next channel and its neighbours seem to "press" too.
4. Average `MUX_SAMPLES` (4) conversions.

`KEY_MAP` in `config.h` maps each key to its mux channel and base note. The PCB's `CHn` net labels are **not** the mux input numbers, which is why the first column is not simply 0–15.

### 2. Calibration (`keys_init` → `calibrate_key`)

At boot each key is read `HALL_CALIBRATION_READS` (32) times and averaged into its resting value, `rest_raw`. Keep your hands off the keys while it powers up.

If the average is below `HALL_DISCONNECTED_RAW`, the channel has no sensor (SIG is pulled down, so an empty channel reads near 0). That key is skipped until the next reset. `keys_print_calibration()` lists every key's resting value and whether it was found, and runs whenever a serial terminal is opened.

`pressed_raw`, the full-press reading, starts at `rest_raw + HALL_DEFAULT_SPAN` and is pushed further whenever a key travels past it, so the real range is learned while you play. It only moves as far as the last **two** readings both reached. A real press holds for many scans, but a one-scan glitch, such as a bad solder joint dropping the reading toward 0, would otherwise stretch the span permanently, and that key's real full press would never reach `HALL_THRESHOLD_HIGH` again until the next reset. The sign of `HALL_DEFAULT_SPAN` gives the direction: negative because the reading falls as a key is pressed on this board. Keep it a little under the measured span: if it is far too small, the velocity thresholds sit too close together until each key's first full press.

### 3. Position

```
position = clamp( (raw − rest_raw) × 1000 / (pressed_raw − rest_raw), 0, 1000 )
```

Position is per mille of full travel and works whichever way the sensor output moves. The span is never zero: it starts at `HALL_DEFAULT_SPAN`, which a static assert keeps non-zero, and it only grows.

### 4. State machine (`button_update`)

```
              pos ≥ LOW (start timer)          pos ≥ HIGH
   ┌──────┐ ───────────────────────▶ ┌────────────┐ ──────────▶ ┌──────┐
   │ IDLE │                          │ TRAVELLING │  PRESSED    │ DOWN │
   └──────┘ ◀─────────────────────── └────────────┘  (velocity) └──────┘
      ▲      pos < RELEASE (cancelled, no note)                    │
      └────────────────────────────────────────────────────────────┘
                         pos < RELEASE → RELEASED
```

| Threshold | Default | Meaning |
| --- | --- | --- |
| `HALL_THRESHOLD_LOW` | 200 | Timing starts |
| `HALL_THRESHOLD_HIGH` | 700 | Note fires |
| `HALL_THRESHOLD_RELEASE` | 150 | Key released. It sits below LOW, which gives hysteresis. |

A key that jumps from rest past HIGH within one scan goes through both transitions in one call and plays at velocity 127. Static asserts in `button.c` enforce `RELEASE < LOW < HIGH`.

### 5. Velocity (`travel_to_velocity`)

The time between crossing LOW and HIGH maps to velocity on a **log curve**: key speed is 1/time, and equal ratios of time feel like equal steps in loudness. A linear map squeezes every normal-to-hard press into the top few velocities.

```
t        = ln(SLOW / dt) / ln(SLOW / FAST)       0..1
velocity = 1 + 126 × t^gamma                     rounded
```

| Travel time | Velocity |
| --- | --- |
| ≤ `VELOCITY_FAST_US` (2 ms) | 127 |
| 3 ms / 5 ms / 10 ms / 22 ms | ~113 / ~96 / ~72 / ~45 |
| ≥ `VELOCITY_SLOW_US` (80 ms) | 1 |

`gamma` is set by the knob's velocity-curve mode (`button_set_velocity_curve`). Curve 0 is the plain log curve, +4 gives `t^0.5` (loud notes easier to reach) and −4 gives `t^2` (harder).

### 6. To the player

`keys_update` adds the transpose to the key's base note and calls `player_key_down(key, note, velocity, now)`, or `player_key_up(key)` on release. It also lights the key's LED for the velocity. The player records which notes each key started, so the release turns off the right notes even if the transpose or chord changed while the key was held.

## Front-panel controls

`controls.c` reads two transpose buttons and a rotary encoder with a push switch. All three buttons are active-low with internal pull-ups and are debounced by `push_button` (`PUSHBUTTON_DEBOUNCE_US`).

**Transpose buttons.** Down/up shift by one semitone within `TRANSPOSE_MIN..TRANSPOSE_MAX`. Pressing one while the other is held resets to 0. In looper mode they become looper controls instead.

**Knob.** The knob has a list of *modes* (`modes[]` in `controls.c`), each with a range, a default, a step size, a colour and an `apply` function:

| Mode | Colour | Range | Effect |
| --- | --- | --- | --- |
| CC | cyan | 0–127 | `midi_send_cc(ENCODER_CC, v)` (default CC 1, mod wheel) |
| velocity curve | orange | −4–+4 | `button_set_velocity_curve` |
| chord | magenta | 0–7 | `player_set_chord` (single, octave, power, major, minor, sus4, maj7, min7) |
| arpeggiator | green | 0–12 | `player_set_arp_rate` (0 = off) |
| pitch bend | yellow | ±`ENCODER_BEND_RANGE` | pitch bend; springs back to centre when left alone |
| LED brightness | white | 4–255 | `leds_set_brightness` |
| looper layers | red | 0–layers | undo/redo overdub layers; long press clears the loop |

- **Turn:** change the value. Turning faster than `ENCODER_FAST_US` per detent multiplies the step by `ENCODER_ACCEL`, but only for modes with a range wider than 32. The LEDs show a level meter in the mode's colour for `ENCODER_DISPLAY_MS`.
- **Click:** next mode. The LEDs show a menu: one group of keys per mode, the current one bright.
- **Long press** (`ENCODER_LONG_PRESS_US`): reset the mode to its default, or call its `reset` function if it has one (the looper clears the loop).
- Unlit keys always glow faintly in the current mode's colour (`KNOB_GLOW_LEVEL`). In looper mode the glow shows the looper's state instead, with a playhead while the loop plays.

Optional mode fields: `springs` (glide back to `def`, used by pitch bend), `get` (read the live value when something else can change it, used by the looper) and `reset`.

**Bootloader combo.** Holding the knob button while both transpose buttons are pressed reboots into the USB bootloader (`bootloader_enter`).

## Player: chords and arpeggiator

`midi/player.c` sits between the keys and MIDI out.

- **Chords.** `player_key_down` expands a key into up to 4 notes using the current chord's intervals. Notes outside 0–127 are dropped. The chord applies from the next key press.
- **Reference counts.** `note_refs[128]` counts how many sources hold each note. A note-on always goes out (retriggering), but a note-off goes out only when the count drops to zero. Two keys sharing a note, or the loop and a live key, therefore never cut each other off.
- **Arpeggiator.** When the rate is non-zero, key presses only register as held. On each step `player_update` plays the next note above the last one among all held notes, wrapping to the lowest. The step length is `ARP_SLOWEST_MS` at rate 1, 20 % shorter for each rate above that, and the note sounds for `ARP_GATE_PERCENT` of the step. The key that is playing flashes at full brightness. Turning the arpeggiator on or off silences everything, then picks up the keys still held.
- **Looper hooks.** Every live note-on/off is passed to `looper_record_note`. The looper plays back through `player_loop_note`, which shares the reference counts and LEDs but is not recorded again.
- **Ghost hooks.** `player_key_down`/`player_key_up` tell the ghost about every key (the key's own note, before the chord). The ghost plays through `player_ghost_note`, which shares the reference counts and *is* recorded by the looper, so an overdub can capture an answer. Its notes light their key in `GHOST_LED_*`.

## Looper

`midi/looper.c` is hardware-free: it receives notes through `looper_record_note()` and plays back through the callback given to `looper_init()`. `test/midi/test_looper.c` covers its behaviour.

| State | Record (SHIFT_DOWN) | Play (SHIFT_UP) |
| --- | --- | --- |
| EMPTY | → ARMED | nothing |
| ARMED | → EMPTY | → EMPTY |
| *(armed, first note-on)* | → RECORDING | |
| RECORDING | close the loop → PLAYING | close the loop → STOPPED |
| PLAYING | → OVERDUBBING (new layer) | silence → STOPPED |
| OVERDUBBING | close the layer → PLAYING | close the layer, silence → STOPPED |
| STOPPED | play from the top → OVERDUBBING | play from the top → PLAYING |

A long press of the knob in looper mode (`looper_clear()`) returns to EMPTY from any state. Starting an overdub at the layer limit just plays.

- The **first recording** sets the loop length. It starts on the first note after arming, and ends when record (start playing) or play (stay stopped) is pressed. A recording shorter than `LOOPER_MIN_LENGTH_MS` is discarded. Notes still held when it closes end at the loop's last microsecond.
- **Events** (`loop_event_t`, 8 bytes) live in one array of `LOOPER_MAX_EVENTS`, sorted by time, each tagged with its layer. Overdubbed events are inserted at the playback cursor and counted as already played on the pass they were recorded in.
- **Layers.** Each overdub pass is a layer, up to `LOOPER_MAX_LAYERS`. `looper_set_active_layers(n)` plays only layers below `n` (undo/redo). Starting a new overdub after an undo throws the undone layers away. An overdub that recorded nothing leaves no layer.
- **No hanging notes.** Space is reserved for the note-off of every open note-on, so a full buffer can never leave one hanging. Note-offs whose note-on came before recording started are ignored. Stopping, clearing, or changing the active layers silences every note the loop has on.
- `looper_update(now)` must run once per pass **before** anything that records, with the same `now`, because overdubs are placed at the position it computed.

## Ghost (experimental)

`midi/ghost.c` is hardware-free, like the looper. `test/midi/test_ghost.c` covers its behaviour.

- **Memory.** A ring buffer of the last `GHOST_MEMORY` key presses: key, note, velocity, the gap since the previous press, and whether it started a phrase. It learns at every level, including 0 (off). Your first note after an answer (or after interrupting one, or after a rest that ended a phrase) starts a new phrase.
- **Tempo.** On every key press it re-estimates the beat from the current phrase: the median gap, folded into `GHOST_BEAT_MIN_MS..2×` (so 8ths and quarters give the same beat), then refined by counting each gap as a whole number of 8ths and averaging. The phrase's first note is taken as beat 1.
- **When it answers.** At the first bar line at least `GHOST_REST_BEATS` after your last note, once every key is up, if the level is above 0, the phrase has at least `GHOST_MIN_CALL` notes and it has heard `GHOST_MIN_MEMORY`. Otherwise the phrase is dropped at that bar line. The answer lasts as many bars as your phrase has notes in (up to `GHOST_MAX_BARS`). A key press stops it at once and silences its note.
- **Planning.** The whole answer is planned on a 16th-note grid when it starts, then played by a small scheduler. Notes don't overlap, and each sounds for `GHOST_GATE_PERCENT` of its length.
  - *Pitch:* a Markov chain over remembered notes, starting from your last two. It picks, at random (reservoir sampling), what you played after the same note (levels 1 and 3: the same two notes) somewhere in memory, never following a phrase into the next one. At levels 4–5 it leaps instead with a `GHOST_LEAP_PERCENT × (level − 3)` chance, to a remembered note within `GHOST_LEAP_MAX` semitones.
  - *Rhythm:* levels 1–2 use your phrase's quantized onsets and velocities. Levels 3–5 take each note's gap from memory (on the grid, 1 to 8 sixteenths).
  - *Cadence:* the last note moves to the nearest beat and becomes the home note closest to the note before it. The home note is the pitch class with the most weight: every note counts 1, phrase starts 2 more, phrase endings 3 more. It rings to the end of the answer.
- **Knob.** The ghost mode's value is the level. A long press calls `ghost_forget()`, keeping the level. The glow brightens while an answer plays, and the serial port prints the tempo it heard.
- `ghost_update(now)` runs every main loop pass, after `player_update`.

## LEDs

One WS2812 per key; LED index = key index. The LED chain zigzags between white and black keys, so `leds_index_at(pos)` turns a physical left-to-right position into an index, using `LED_LEFT_TO_RIGHT`.

Each LED shows the first of these that applies:

1. **Overlay**, while one is shown: the knob's level meter (`leds_show_bar`) or click menu (`leds_set_overlay` + `leds_show_overlay`). It times out on its own.
2. **Key colour** (`leds_set_color`, `leds_set_velocity`, `leds_off`).
3. **Background** glow when the key colour is black (`leds_set_background`), used for the knob-mode glow.

All three buffers hold unscaled colours. The global brightness is applied when a frame is sent, so changing it rescales LEDs that are already lit. `leds_set_*` only marks the buffer dirty. `leds_update()` sends a frame when the buffer is dirty **and** the previous frame plus its latch time (about 30 µs per LED + 300 µs) has passed, so it is safe to call every pass.

`leds_set_velocity` maps velocity to brightness on a squared curve with a floor (`LED_VELOCITY_MIN_LEVEL`). With `LED_VELOCITY_COLOR` it also maps velocity to hue, from blue (soft) to red (hard).

The PIO program in `leds/ws2812.pio` comes from the pico-examples WS2812 driver. CMake turns it into `ws2812.pio.h` at build time.

## USB

The device is a composite **CDC (serial) + MIDI** device (`usb/usb_descriptors.c`):

| Field | Value |
| --- | --- |
| VID / PID | `0xCAFE` / `0x4011` (TinyUSB's example vendor ID) |
| Manufacturer / product | `DIY` / `Pico MIDI Keyboard`, the name DAWs show |
| Interfaces | CDC (`Pico Serial`) + MIDI streaming |

The PID was changed from the earlier MIDI-only firmware so that Windows re-detects the device. Change the PID again whenever the interface layout changes.

**Rebooting into the bootloader** without the BOOTSEL button (`usb/bootloader.c`):

- Hold the knob button and press both transpose buttons.
- Or open the serial port at 1200 baud (the "1200 baud touch"): `stty -F /dev/ttyACM0 1200` on Linux, `mode COM7 BAUD=1200` on Windows.

Both turn the LEDs off first. In BOOTSEL mode nothing drives the LED data line, and lit LEDs can draw enough current to brown the board out.

## Hardware abstraction layer

| Header | Functions | RP2040 implementation | Fake |
| --- | --- | --- | --- |
| `hal/mux_hw.h` | `mux_hw_init`, `mux_hw_set_select_pin`, `mux_hw_read_adc` | `mux_hw_rp2040.c` | `test/fakes/mux_hw_fake.c` |
| `hal/utils_hw.h` | `utils_hw_time_us`, `utils_hw_sleep_us`, `utils_hw_usb_mounted`, `utils_hw_serial_connected`, `utils_hw_serial_write`, `utils_hw_midi_write` | `utils_hw_rp2040.c` | `test/fakes/utils_hw_fake.c` (sleep only) |
| `hal/leds_hw.h` | `leds_hw_init`, `leds_hw_put_pixel`, `leds_hw_reclaim_pin` | `leds_hw_rp2040.c` | none |
| `hal/input_hw.h` | `input_hw_init_button`, `input_hw_button_down`, `input_hw_encoder_init`, `input_hw_encoder_take_detents` | `input_hw_rp2040.c` | none |

Each header documents its contract. Rules:

- Code under `input/`, `midi/`, `leds/` and `debug/debug.c` includes `hal/*_hw.h`, never Pico SDK or TinyUSB headers.
- A new hardware dependency gets a function in the right `hal/*_hw.h` (or a new header), an implementation in `hal/rp2040/`, and a fake in `test/fakes/` if tested code uses it.
- Keep HAL functions thin. Put decisions in a pure-logic module that the HAL implementation calls. For example, the encoder interrupt only reads the pins and calls `encoder_update()`.

## Conventions

- **Time** is `uint32_t` microseconds from `utils_hw_time_us()` (or `time_us_32()` in platform code). It wraps every ~71 minutes, so compare timestamps by unsigned subtraction: `(now - then) >= period`. To check whether a deadline has passed, use `(int32_t)(now - deadline) >= 0`. Never compare raw timestamps with `<` or `>`. The tests cover wrap-around.
- **Update functions take `now_us`.** Modules read the clock once per pass in `main.c` and pass it down, which keeps them deterministic and testable.
- **Init/update pairs.** Each module has `x_init()` (once) and, if it needs time, `x_update(now_us)` (every pass). Nothing blocks in an update.
- **Config values** are macros in `config.h`. On/off switches are `true`/`false` and tested with `#if`. `config.h` includes `<stdbool.h>` itself, because an undefined `true` silently counts as 0 in `#if`, and the build uses `-Wundef` to catch that class of mistake.
- **Naming.** Functions are `module_verb_noun`, types are `name_t`, macros are `UPPER_CASE`, and file-scope state is `static`. A public header declares only what other modules use.
- **Comments** say why, not what. Each public function is documented in its header.
- **Core 1** must not call TinyUSB or `debug_printf`. TinyUSB is not thread safe.

## Testing

Tests use [Unity](https://github.com/ThrowTheSwitch/Unity) (git submodule in `lib/Unity`; run `git submodule update --init` if the folder is empty). They build with the host compiler, with `-Wall -Wextra -Wundef -Werror`.

```bash
cmake -S test -B build/test
cmake --build build/test
ctest --test-dir build/test --output-on-failure
```

| Test | Covers | Fakes |
| --- | --- | --- |
| `test_button` | Position, learning the full press, state machine, hysteresis, velocity, timer wrap | none |
| `test_encoder` | Quadrature decoding, detents, bounce rejection | none |
| `test_pushbutton` | Debouncing, timer wrap | none |
| `test_mux` | Channel selection, settling, discarding the first conversion, averaging, range checks | `mux_hw_fake`, `utils_hw_fake` |
| `test_looper` | Recording, playback timing, overdubs, undo/redo, layer limit, stop/clear, no hanging notes | none (captures the output callback) |

Fakes record what the code under test did (`mux_fake_pin_level()`, `mux_fake_adc_reads()`, `utils_fake_last_sleep_us()`) and let a test inject inputs (`mux_fake_set_adc_value()`, `mux_fake_set_adc_sequence()`). Call the `*_fake_reset()` functions from `setUp()`.

`keys`, `controls`, `player` and `leds` have no tests yet. They call each other and the HAL directly, so testing them needs more fakes (see [Known limitations](#known-limitations)).

### Adding a test

1. Create `test/<area>/test_<module>.c` with `setUp`, `tearDown`, your `test_*` functions, and a `main` that calls `UNITY_BEGIN()`, `RUN_TEST(...)` and `UNITY_END()`.
2. Register it in `test/CMakeLists.txt`:

   ```cmake
   plink_add_test(test_<module> <area>/test_<module>.c ${SRC}/<area>/<module>.c
                  fakes/...)   # fakes, if the module uses the HAL
   ```

Tests must be deterministic: no `rand()`, no wall-clock time. Pass timestamps in explicitly.

## Code style, linting and CI

| Tool | Config | Run | What it does |
| --- | --- | --- | --- |
| clang-format | `.clang-format` | `scripts/format.sh` (`--check` to only verify) | Formats all C in `src/` and `test/` |
| clang-tidy | `.clang-tidy` | `scripts/lint.sh` (`--fix` to apply fixes) | Bug-finding static analysis (bugprone, cert, clang-analyzer, misc, performance, readability) |
| GCC warnings | `CMakeLists.txt`, `test/CMakeLists.txt` | every build | `-Wall -Wextra -Wundef` on project sources (errors in the tests) |
| EditorConfig | `.editorconfig` | your editor | Line endings, indentation, trailing whitespace |

**Setup.** Run `python3 -m venv .venv && .venv/bin/pip install -r requirements-dev.txt`. The scripts and the hook use `.venv/bin/` when it exists, and otherwise fall back to `clang-format` and `clang-tidy` on your `PATH`. Use the pinned versions, because different clang-format versions format slightly differently.

**Style summary.** 2-space indent, 100-column limit, `type *ptr`, attached braces, and aligned macros, struct fields and trailing comments. Include order is never changed automatically, because the Pico SDK and TinyUSB headers can be order-sensitive. To protect a hand-aligned table (like `KEY_MAP` or the knob `modes[]`), wrap it in `// clang-format off` / `// clang-format on`.

**Auto-format on commit.** `scripts/install-hooks.sh` sets `core.hooksPath` to `scripts/hooks`. The pre-commit hook then formats staged C files and re-stages them. If a file is only partly staged (`git add -p`), the hook leaves it alone and blocks the commit until you format it yourself.

**Linting.** clang-tidy reads `build/compile_commands.json`, which `cmake -S . -B build` generates. The script points clang-tidy at the ARM target and the GCC toolchain's system headers, and reports only on files in this repo's `src/`. Every finding is an error. Fix the code rather than suppressing a finding. If a finding really is a false positive, put `// NOLINT(check-name)` on the line with a comment explaining why.

**CI.** `.github/workflows/ci.yml` runs on every push to `master` and every pull request, with three jobs: **format check**, **unit tests**, and **firmware build + clang-tidy** (Pico SDK 2.3.1, cached). Each run uploads `plink.uf2` and `plink.elf` as build artifacts. Pushing a tag like `v1.0.0` also publishes a GitHub Release with the firmware attached, once all jobs pass.

## Debugging and bring-up

**Serial output.** Open the USB serial port with any terminal. With `DEBUG` on you get key presses (note, velocity, travel time), knob changes, looper state and the calibration table. `DEBUG_STREAM_KEY` also streams one key's raw reading and position every 20 ms. Set it to −1 to stop the stream.

**Board self-test.** Set `BOARD_TEST_MODE` to `true` to replace normal operation with a bring-up test (`debug/board_test.c`):

- Every 5 s: checks the mux select lines and the LED data pin for shorts to GND and to 3V3 using only the weak internal pulls. It then checks them for shorts to each other by driving one pin low at a time, which it skips if any pin is shorted to 3V3.
- Every 0.5 s: prints the raw reading of all 16 keys. `*` marks a key that moved, and `x` a channel with no sensor. Pressing one key should move exactly one channel.
- The LEDs spin a rainbow, and keys that move turn white. This shows the LED chain works even without a terminal.

## Common tasks

**Change the notes.** Edit `KEY_MAP` in `config.h` (`{ mux_channel, midi_note }`). Leave the mux channels alone unless the PCB changes.

**Tune key feel.** Set `DEBUG_STREAM_KEY` to the key you're tuning and watch `raw` and `pos`. Presses print `travel` in µs. Adjust `HALL_THRESHOLD_*`, then `VELOCITY_FAST_US` (lower it if hard hits reach 127 too easily) and `VELOCITY_SLOW_US` (raise it if gentle presses all come out at 1).

**Add a knob mode.** Add an entry to the enum and to `modes[]` in `controls.c`, with a range, default, step, colour and `apply` function. Click order and the click menu follow the enum. The menu gives each mode `LED_COUNT / MODE_COUNT` keys, so more than 16 modes won't fit.

**Add a chord.** Add it to `CHORDS[]` in `player.c` (up to `MAX_CHORD_NOTES` intervals) and bump `PLAYER_CHORDS` in `player.h`. A static assert checks that the two match.

**Add a push button.** Pick a free GPIO in `config.h`. In `controls.c`, add a `pushbutton_t`, call `input_hw_init_button(pin)` in `controls_init`, and in `controls_update` feed `input_hw_button_down(pin)` to `pushbutton_update`.

**Add a source file.** Add it to `PLINK_SOURCES` in the root `CMakeLists.txt`. If it has tests, add a `plink_add_test` line in `test/CMakeLists.txt`.

**Add hardware access.** See the rules under [Hardware abstraction layer](#hardware-abstraction-layer).

## Known limitations

- **Core 1 is idle.** It is started and parked, reserved for future work such as generative patterns. Anything it reports must go to core 0 through the multicore FIFO or a `queue_t`.
- **Incoming MIDI is discarded.** `drain_usb_input()` reads and drops it, so the host never sees full buffers.
- **The USB VID/PID are TinyUSB's example IDs.** Fine for development; replace them before any public release.
- **`keys`, `controls`, `player` and `leds` are not unit tested.** They call each other directly. Testing them needs fakes for `leds_hw`, `input_hw` and the rest of `utils_hw`, plus link-time stand-ins for the modules they call.
- **The player reads the clock itself.** `player_key_up` and `player_set_arp_rate` have no `now_us` argument, so the player calls `utils_hw_time_us()` when it hands notes to the looper. That is the main obstacle to testing it.
