#include "hal/input_hw.h"

#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "input/encoder.h"
#include "config.h"

static encoder_t        encoder;
static volatile int32_t detents = 0;  // written in the IRQ, taken by the main loop

void input_hw_init_button(uint8_t pin) {
  gpio_init(pin);
  gpio_set_dir(pin, GPIO_IN);
  gpio_pull_up(pin);
}

bool input_hw_button_down(uint8_t pin) {
  return !gpio_get(pin);
}

static uint8_t read_ab(void) {
  return (uint8_t)((gpio_get(ENCODER_A_PIN) << 1) | gpio_get(ENCODER_B_PIN));
}

static void encoder_irq(uint gpio, uint32_t events) {
  (void)events;
  if (gpio != ENCODER_A_PIN && gpio != ENCODER_B_PIN) return;
  detents += encoder_update(&encoder, read_ab());
}

void input_hw_encoder_init(void) {
  input_hw_init_button(ENCODER_A_PIN);
  input_hw_init_button(ENCODER_B_PIN);
  encoder_init(&encoder, read_ab());

  const uint32_t edges = GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL;
  gpio_set_irq_enabled_with_callback(ENCODER_A_PIN, edges, true, &encoder_irq);
  gpio_set_irq_enabled(ENCODER_B_PIN, edges, true);
}

int32_t input_hw_encoder_take_detents(void) {
  uint32_t irq = save_and_disable_interrupts();
  int32_t  d   = detents;
  detents      = 0;
  restore_interrupts(irq);
  return d;
}
