#include "fakes/mux_hw_fake.h"

#include "hal/mux_hw.h"
#include "config.h"

#define MAX_SEQUENCE 16

static int      pin_levels[MUX_SELECT_PIN_COUNT];
static uint16_t sequence[MAX_SEQUENCE];
static int      sequence_len;
static int      reads;

void mux_fake_reset(void) {
  for (int i = 0; i < MUX_SELECT_PIN_COUNT; i++) pin_levels[i] = -1;
  sequence[0]  = 0;
  sequence_len = 1;
  reads        = 0;
}

int mux_fake_pin_level(int pin) {
  return pin_levels[pin];
}

void mux_fake_set_adc_value(uint16_t v) {
  mux_fake_set_adc_sequence(&v, 1);
}

void mux_fake_set_adc_sequence(const uint16_t *values, int count) {
  if (count > MAX_SEQUENCE) count = MAX_SEQUENCE;
  for (int i = 0; i < count; i++) sequence[i] = values[i];
  sequence_len = count;
  reads        = 0;
}

int mux_fake_adc_reads(void) {
  return reads;
}

// ---- hal/mux_hw.h ----

void mux_hw_init(void) {}

void mux_hw_set_select_pin(int pin_ix, int level) {
  pin_levels[pin_ix] = level;
}

uint16_t mux_hw_read_adc(void) {
  int i = reads < sequence_len ? reads : sequence_len - 1;
  reads++;
  return sequence[i];
}
