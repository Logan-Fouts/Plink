// USB descriptors for the composite device: USB serial (CDC) + MIDI.
// TinyUSB calls the tud_descriptor_*_cb functions during enumeration.

#include <string.h>
#include "tusb.h"

// TinyUSB's example vendor ID: fine for development, not for a product.
#define USB_VID 0xCafe
#define USB_PID 0x4011  // changed from the MIDI-only version so Windows re-detects the device

static const tusb_desc_device_t desc_device = {.bLength            = sizeof(tusb_desc_device_t),
                                               .bDescriptorType    = TUSB_DESC_DEVICE,
                                               .bcdUSB             = 0x0200,
                                               .bDeviceClass       = TUSB_CLASS_MISC,
                                               .bDeviceSubClass    = MISC_SUBCLASS_COMMON,
                                               .bDeviceProtocol    = MISC_PROTOCOL_IAD,
                                               .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
                                               .idVendor           = USB_VID,
                                               .idProduct          = USB_PID,
                                               .bcdDevice          = 0x0100,
                                               .iManufacturer      = 0x01,
                                               .iProduct           = 0x02,
                                               .iSerialNumber      = 0x03,
                                               .bNumConfigurations = 0x01};

uint8_t const *tud_descriptor_device_cb(void) {
  return (uint8_t const *)&desc_device;
}

enum { ITF_NUM_CDC = 0, ITF_NUM_CDC_DATA, ITF_NUM_MIDI, ITF_NUM_MIDI_STREAMING, ITF_NUM_TOTAL };

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN + TUD_MIDI_DESC_LEN)

#define EPNUM_CDC_NOTIF 0x82
#define EPNUM_CDC_OUT   0x03
#define EPNUM_CDC_IN    0x83
#define EPNUM_MIDI_OUT  0x01
#define EPNUM_MIDI_IN   0x81

static const uint8_t desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),
    TUD_CDC_DESCRIPTOR(ITF_NUM_CDC, 4, EPNUM_CDC_NOTIF, 8, EPNUM_CDC_OUT, EPNUM_CDC_IN, 64),
    TUD_MIDI_DESCRIPTOR(ITF_NUM_MIDI, 0, EPNUM_MIDI_OUT, EPNUM_MIDI_IN, 64)};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
  (void)index;
  return desc_configuration;
}

static const char *const string_desc_arr[] = {
    (const char[]){0x09, 0x04},  // 0: English (US)
    "DIY",                       // 1: manufacturer
    "Pico MIDI Keyboard",        // 2: product (name shown in your DAW)
    "000001",                    // 3: serial
    "Pico Serial",               // 4: serial port interface
};

#define STRING_DESC_MAX_CHARS 31  // UTF-16 characters after the header word

static uint16_t desc_str[1 + STRING_DESC_MAX_CHARS];

// Returns the string as a UTF-16 string descriptor (ASCII only), truncated to
// STRING_DESC_MAX_CHARS. The buffer is reused, which TinyUSB allows.
uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
  (void)langid;
  size_t chr_count;

  if (index == 0) {
    memcpy(&desc_str[1], string_desc_arr[0], 2);
    chr_count = 1;
  } else {
    if (index >= sizeof(string_desc_arr) / sizeof(string_desc_arr[0])) return NULL;
    const char *str = string_desc_arr[index];
    chr_count       = strlen(str);
    if (chr_count > STRING_DESC_MAX_CHARS) chr_count = STRING_DESC_MAX_CHARS;
    for (size_t i = 0; i < chr_count; i++) desc_str[1 + i] = (uint8_t)str[i];
  }

  desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
  return desc_str;
}
