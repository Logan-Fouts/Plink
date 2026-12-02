#include "usb/bootloader.h"

#include "pico/bootrom.h"
#include "tusb.h"
#include "leds/leds.h"

void bootloader_enter(void) {
  leds_clear();
  leds_flush();
  reset_usb_boot(0, 0);  // does not return
}

// TinyUSB calls this when the host changes the serial port settings.
void tud_cdc_line_coding_cb(uint8_t itf, cdc_line_coding_t const *line_coding) {
  (void)itf;
  if (line_coding->bit_rate == 1200) bootloader_enter();
}
