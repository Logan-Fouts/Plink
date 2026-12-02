#include "hal/leds_hw.h"

#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "ws2812.pio.h"  // generated from src/leds/ws2812.pio at build time
#include "config.h"

static PIO led_pio = pio0;
static int led_sm;

void leds_hw_init(void) {
  uint offset = pio_add_program(led_pio, &ws2812_program);
  led_sm      = pio_claim_unused_sm(led_pio, true);
  ws2812_program_init(led_pio, led_sm, offset, LED_PIN, LED_BITRATE_HZ, false);
}

void leds_hw_put_pixel(uint32_t grb) {
  // The state machine shifts out the top 24 bits of each 32-bit word.
  pio_sm_put_blocking(led_pio, led_sm, grb << 8u);
}

void leds_hw_reclaim_pin(void) {
  pio_gpio_init(led_pio, LED_PIN);
}
