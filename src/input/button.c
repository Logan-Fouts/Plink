#include "input/button.h"

#include "config.h"

#include <math.h>

// The span (pressed_raw - rest_raw) starts at HALL_DEFAULT_SPAN and only ever
// grows away from rest, so a non-zero default keeps it non-zero.
_Static_assert(HALL_DEFAULT_SPAN != 0, "HALL_DEFAULT_SPAN must not be 0");
_Static_assert(HALL_THRESHOLD_RELEASE < HALL_THRESHOLD_LOW &&
                   HALL_THRESHOLD_LOW < HALL_THRESHOLD_HIGH,
               "need RELEASE < LOW < HIGH for hysteresis");
_Static_assert(VELOCITY_FAST_US < VELOCITY_SLOW_US, "VELOCITY_FAST_US must be below SLOW_US");

static float velocity_gamma = 1.0f;  // exponent applied to the 0..1 curve

void button_init(button_t *b, uint16_t rest_raw) {
  b->state       = BUTTON_STATE_IDLE;
  b->rest_raw    = rest_raw;
  b->pressed_raw = (int32_t)rest_raw + HALL_DEFAULT_SPAN;
  b->prev_raw    = rest_raw;
  b->start_us    = 0;
  b->position    = 0;
}

void button_set_velocity_curve(int8_t curve) {
  if (curve < VELOCITY_CURVE_MIN) curve = VELOCITY_CURVE_MIN;
  if (curve > VELOCITY_CURVE_MAX) curve = VELOCITY_CURVE_MAX;
  // Each step bends the curve a bit: +4 -> t^0.5 (louder), -4 -> t^2 (softer).
  velocity_gamma = exp2f(-(float)curve / 4.0f);
}

// Map the travel time between the two thresholds to a MIDI velocity on a log
// curve. A linear map squeezes every normal-to-hard press (under ~10 ms) into
// the top 15 velocities; log spreads them out the way loudness is perceived.
static uint8_t travel_to_velocity(uint32_t dt_us) {
  if (dt_us <= VELOCITY_FAST_US) return 127;
  if (dt_us >= VELOCITY_SLOW_US) return 1;
  float t = logf((float)VELOCITY_SLOW_US / (float)dt_us) /
            logf((float)VELOCITY_SLOW_US / (float)VELOCITY_FAST_US);  // 0..1
  if (velocity_gamma != 1.0f) t = powf(t, velocity_gamma);
  return (uint8_t)(1.5f + 126.0f * t);
}

// Convert a raw reading to a position 0..1000 using the calibration.
// Works whichever direction the sensor reading moves.
static int32_t compute_position(button_t *b, int32_t raw) {
  int32_t span = b->pressed_raw - b->rest_raw;

  // A button set up by button_init() never has a zero span (see the static
  // assert above). One that was not has no usable calibration: give it the
  // default span rather than divide by zero.
  if (span == 0) {
    b->pressed_raw = b->rest_raw + HALL_DEFAULT_SPAN;
    span           = HALL_DEFAULT_SPAN;
  }

  // If the key went further than we expected, learn the new full-press value,
  // but only as far as the last two readings both went. A real press holds
  // for many updates; a one-update glitch (a bad joint dropping the reading
  // toward 0) would otherwise stretch the span for good, and the key's real
  // full press could never reach HALL_THRESHOLD_HIGH again.
  int32_t held = span > 0 ? (raw < b->prev_raw ? raw : b->prev_raw)   // lesser of the two
                          : (raw > b->prev_raw ? raw : b->prev_raw);  // greater of the two
  b->prev_raw  = raw;
  if ((span > 0 && held > b->pressed_raw) || (span < 0 && held < b->pressed_raw)) {
    b->pressed_raw = held;
    span           = b->pressed_raw - b->rest_raw;
  }

  int32_t pos = ((raw - b->rest_raw) * 1000) / span;
  if (pos < 0) pos = 0;
  if (pos > 1000) pos = 1000;
  return pos;
}

button_event_t button_update(button_t *b, uint16_t raw, uint32_t now_us) {
  button_event_t ev = {BUTTON_EVENT_NONE, 0, 0};

  int32_t pos = compute_position(b, raw);
  b->position = pos;

  // IDLE -> TRAVELLING: the key has started moving, start the clock.
  if (b->state == BUTTON_STATE_IDLE && pos >= HALL_THRESHOLD_LOW) {
    b->state    = BUTTON_STATE_TRAVELLING;
    b->start_us = now_us;
  }

  if (b->state == BUTTON_STATE_TRAVELLING) {
    if (pos >= HALL_THRESHOLD_HIGH) {
      // TRAVELLING -> DOWN: second threshold reached, work out velocity.
      uint32_t dt  = now_us - b->start_us;  // safe across timer wrap-around
      ev.type      = BUTTON_EVENT_PRESSED;
      ev.velocity  = travel_to_velocity(dt);
      ev.travel_us = dt;
      b->state     = BUTTON_STATE_DOWN;
    } else if (pos < HALL_THRESHOLD_RELEASE) {
      // Key went back up before reaching threshold: cancel, no note.
      b->state = BUTTON_STATE_IDLE;
    }
  } else if (b->state == BUTTON_STATE_DOWN) {
    if (pos < HALL_THRESHOLD_RELEASE) {
      // DOWN -> IDLE: key released.
      ev.type  = BUTTON_EVENT_RELEASED;
      b->state = BUTTON_STATE_IDLE;
    }
  }

  return ev;
}
