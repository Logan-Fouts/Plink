#include "input/mux.h"

#include "hal/mux_hw.h"
#include "hal/utils_hw.h"
#include "config.h"

void mux_init(void) {
  mux_hw_init();
}

uint16_t mux_read(int channel) {
  if (channel < 0 || channel >= MUX_CHANNEL_COUNT) return 0;

  for (int i = 0; i < MUX_SELECT_PIN_COUNT; i++) {
    mux_hw_set_select_pin(i, (channel >> i) & 1);
  }

  utils_hw_sleep_us(MUX_SETTLE_US);

  // Throw away the first conversion: the ADC's sample-and-hold capacitor
  // still carries charge from the previous channel, which makes a pressed
  // key bleed into the next channel read (neighbouring keys "press" too).
  (void)mux_hw_read_adc();

  uint32_t sum = 0;
  for (int n = 0; n < MUX_SAMPLES; n++) {
    sum += mux_hw_read_adc();
  }
  return (uint16_t)(sum / MUX_SAMPLES);
}
