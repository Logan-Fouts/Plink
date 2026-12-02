# Plink

<p align="center">
  <img src="docs/Plink%20Banner.png" alt="Renders of the Plink keyboard: top-down view of the PCB and top plate with green Hall-effect switches and glowing blue NeoPixels, a three-quarter view, and a close-up of the switches" width="100%">
</p>

<p align="center">
  <img src="docs/plink_turntable.gif" alt="Turntable render of the Plink keyboard rotating 360 degrees" width="70%">
</p>

**A low-cost, velocity-sensitive USB MIDI keyboard built on the Raspberry Pi Pico, using Hall-effect key switches.**

Plink reads 16 magnetic (Hall-effect) key switches through an analog multiplexer, works out how fast each key was pressed, and sends MIDI notes with velocity over USB. Each key has its own NeoPixel LED. Two front-panel buttons transpose the keyboard, and a rotary encoder works as a multi-mode knob.

> **Status:** early prototype (v1.0 hardware in progress). The firmware works on a breadboard build; the PCB and enclosure are still in progress.

---

## Features

- **Velocity-sensitive keys.** Velocity comes from how long a key takes to travel between two points in its stroke, read by an analog Hall sensor.
- **Plug-and-play USB MIDI.** The keyboard shows up as a USB composite device (MIDI + serial). It needs no drivers on Windows, macOS or Linux.
- **Automatic calibration.** Each key's resting value is measured at power-up, and its full-press value is learned as you play.
- **Per-key RGB feedback.** One WS2812 (NeoPixel) LED per key, driven by the RP2040's PIO.
- **Transpose.** ±24 semitones from two push buttons. Press both at once to reset.
- **Multi-mode knob.** Click the encoder to step through modes, turn it to change the value: MIDI CC (mod wheel), velocity curve, chords (every key plays octave, power, major, minor, sus4, maj7 or min7), arpeggiator, spring-back pitch bend, LED brightness, looper layers, and the experimental ghost improviser. The key LEDs show the mode's colour and a level meter while you turn.
- **Looper.** Record a loop from the keys, overdub layers on top, and undo or redo them with the knob. Select the looper knob mode (red); the transpose buttons then act as record and play/stop. See the Looper section of [`src/config.h`](src/config.h).
- **Ghost (experimental).** A call-and-response improviser. Turn up the ghost knob mode (violet), play a phrase and rest for two beats. It works out your tempo, comes in on the next bar line, and answers for as many bars as you played. The notes come from a Markov chain over your own playing, so they stay in your key, and the answer ends on your home note on a beat. Its keys light violet. Touch a key to take over again. Low levels reuse your rhythm, higher ones vary it more. See the Ghost section of [`src/config.h`](src/config.h).
- **Unit-tested input logic.** The input logic sits behind a small hardware abstraction layer, so it builds and runs its tests on a desktop machine.

## Hardware

### Bill of materials (v1.0)

| Part | Qty | Notes |
| --- | --- | --- |
| [Raspberry Pi Pico](https://www.raspberrypi.com/products/raspberry-pi-pico/) (RP2040) | 1 | Microcontroller + USB |
| [CD74HC4067](https://www.digikey.com/en/products/detail/texas-instruments/CD74HC4067SM96/390310) 16-channel analog mux | 1 | Feeds all key sensors into a single ADC pin |
| [Hall-effect linear switches](https://www.maxgaming.se/sv/switchar/moyu-studio-yurui-he-linear-switch) | 16 | Magnetic key switches |
| [SS49E linear Hall sensors](https://www.electrokit.com/en/ss49eua-to-92-hall-effektsensor-2mv/g) | 16 | One under each switch |
| [WS2812 NeoPixels](https://www.digikey.com/en/products/detail/adafruit-industries-llc/1655/5154679) | 16 | One per key |
| Momentary push buttons | 2 | Transpose down / up |
| EC11 rotary encoder with push switch | 1 | Multi-mode knob |

### Pinout

All pin assignments live in [`src/config.h`](src/config.h).

### Design files

- [`hardware/plink_kicad/`](hardware/plink_kicad): KiCad schematic, PCB and custom symbol/footprint libraries
- [`hardware/plink_freecad/`](hardware/plink_freecad): FreeCAD models of the case and components (switch, sensor, LEDs)

## Getting started

### Prerequisites

- [Pico SDK](https://github.com/raspberrypi/pico-sdk) (2.x) with the `PICO_SDK_PATH` environment variable set
- `arm-none-eabi-gcc` toolchain
- CMake ≥ 3.13 (≥ 3.20 for tests)
- A host C compiler (gcc/clang) for running the unit tests

### Clone

```bash
git clone --recurse-submodules https://github.com/Logan-Fouts/Plink.git
cd Plink
```

If you already cloned without `--recurse-submodules`, run `git submodule update --init` to fetch the Unity test framework.

### Build the firmware

```bash
cmake -S . -B build
cmake --build build
```

This produces `build/plink.uf2`.

> **`unrecognized command-line option '-mthumb'`?** CMake is using your desktop `gcc` instead of `arm-none-eabi-gcc`, usually because of a stale cache or an editor kit (for example VS Code CMake Tools set to "GCC x86_64"). Delete the cache and configure again: `rm -rf build/CMakeCache.txt build/CMakeFiles && cmake -S . -B build`.

### Flash

1. Hold **BOOTSEL** on the Pico and plug it into USB. It mounts as a drive named `RPI-RP2`.
2. Copy `build/plink.uf2` onto that drive. The Pico reboots into the firmware.

Or, with [picotool](https://github.com/raspberrypi/picotool):

```bash
picotool load -x build/plink.uf2 -f
```

Once Plink firmware is running you don't need the BOOTSEL button to update it. Hold the knob button and press both transpose buttons, or open the serial port at 1200 baud (`stty -F /dev/ttyACM0 1200` on Linux, `mode COM7 BAUD=1200` on Windows). Either one reboots the board into the `RPI-RP2` drive.

### Play

Keep your hands off the keys while the keyboard powers up, because each key's resting value is calibrated at boot. After that, open any DAW or MIDI monitor and select the MIDI device named **Pico MIDI Keyboard**.

## Configuration

All tunable settings are compile-time constants in [`src/config.h`](src/config.h):

| Setting | Default | What it does |
| --- | --- | --- |
| `KEY_MAP` | notes 60–75 (C4–D#5) | Mux channel and base MIDI note for each key |
| `HALL_THRESHOLD_LOW` / `HIGH` | 200 / 700 | Travel points (‰) where velocity timing starts and the note fires |
| `HALL_THRESHOLD_RELEASE` | 150 | Travel below which a key counts as released |
| `VELOCITY_FAST_US` / `SLOW_US` | 2 ms / 80 ms | Travel times that map to velocity 127 / 1 (log curve in between) |
| `MIDI_CHANNEL` | 0 | MIDI channel (0 = channel 1) |
| `ENCODER_CC` | 1 | CC number the knob's CC mode sends (1 = mod wheel) |
| `LED_BRIGHTNESS` | 255 | Global LED brightness at power-up (0–255); the knob can change it |
| `LED_VELOCITY_COLOR` | on | Pressed keys shift from blue (soft) to red (hard) |
| `TRANSPOSE_MIN` / `MAX` | −24 / +24 | Transpose range in semitones |
| `LED_STARTUP_ANIMATION` / `JINGLE_ENABLED` | on / on | Power-up rainbow and MIDI jingle |
| `DEBUG` / `DEBUG_STREAM_KEY` | on / key 0 | Serial debug output and live sensor stream (−1 = off) |
| `BOARD_TEST_MODE` | off | Board bring-up self-test instead of normal operation |

## Debugging

The keyboard also exposes a USB serial port. Open it with any terminal (`screen`, `minicom`, PuTTY, the VS Code Serial Monitor) to see the calibration table, key events, velocities and knob changes. With `DEBUG_STREAM_KEY` set, one key's raw ADC value and position are printed every 20 ms, which helps when tuning thresholds.

For a newly assembled board, set `BOARD_TEST_MODE` to `true`. The firmware then checks the mux and LED pins for shorts, prints every key's raw reading, and spins a rainbow on the LEDs. See the [Developer Guide](docs/DevDocs.md#debugging-and-bring-up).

## Running the tests

The hardware-independent logic (mux reading, key state machine, encoder decoding, push-button debouncing, the looper and the ghost) is tested on the host with [Unity](https://github.com/ThrowTheSwitch/Unity):

```bash
cmake -S test -B build/test
cmake --build build/test
ctest --test-dir build/test --output-on-failure
```

## Code style

Code is formatted with **clang-format** and checked with **clang-tidy**. The tool versions are pinned in `requirements-dev.txt`.

```bash
python3 -m venv .venv && .venv/bin/pip install -r requirements-dev.txt   # one-time
scripts/install-hooks.sh     # one-time: auto-format staged files on every commit

scripts/format.sh            # format everything
scripts/lint.sh              # static analysis (needs a configured firmware build in build/)
```

CI checks formatting, runs the unit tests, builds the firmware and runs clang-tidy on every push and pull request. Tagging a version (`git tag v1.0.0 && git push --tags`) publishes a release with the `.uf2` attached.

## Project layout

```
Plink/
├── src/
│   ├── main.c            # Startup and main loop
│   ├── config.h          # Pins, thresholds and other tunables
│   ├── input/            # Keys, Hall-sensor state machine, mux, buttons, encoder, knob
│   ├── midi/             # Chords + arpeggiator, looper, MIDI output, boot jingle
│   ├── leds/             # NeoPixel buffer + WS2812 PIO program
│   ├── usb/              # TinyUSB config, descriptors, bootloader entry
│   ├── debug/            # Serial debug printing, board self-test
│   └── hal/              # Hardware abstraction layer (RP2040 implementation)
├── test/                 # Host-side unit tests and hardware fakes
├── scripts/              # format.sh, lint.sh, git hooks
├── hardware/             # KiCad PCB + FreeCAD mechanical models
├── docs/                 # Developer documentation
└── lib/Unity/            # Unit-test framework (git submodule)
```

## Roadmap

- [x] Velocity-sensitive Hall-effect keys over USB MIDI
- [x] Per-key NeoPixel feedback
- [x] Transpose buttons
- [x] Rotary encoder: CC, velocity curve, chords, arpeggiator, pitch bend, looper
- [ ] Custom PCB (in progress)
- [ ] Enclosure
- [ ] More knobs / potentiometers sending MIDI CC
- [ ] MIDI input handling
- [ ] Generative, parameterised note patterns (second core)

## Documentation

For architecture, module internals, conventions and how to extend and test the firmware, see the **[Developer Guide](docs/DevDocs.md)**.

## License

No license has been chosen yet. Until one is added, all rights are reserved.
