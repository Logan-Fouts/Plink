#include "leds/leds.h"

#include "hal/leds_hw.h"
#include "hal/utils_hw.h"
#include "config.h"

#include <stdbool.h>

// Each LED takes ~30 us to send (24 bits at 800 kHz); after a frame the line
// must stay low for ~300 us so the LEDs latch the new colours.
#define FRAME_TIME_US (LED_COUNT * 30u + 300u)

// Dim glow on the unfilled part of the level meter, so its full range shows.
#define BAR_BACKGROUND_LEVEL 12

typedef struct {
  uint8_t r, g, b;
} rgb_t;

static const uint8_t LEFT_TO_RIGHT[LED_COUNT] = LED_LEFT_TO_RIGHT;

// Three layers, all stored unscaled; brightness is applied when a frame is
// sent. For each LED the overlay wins while it is shown, then the key colour,
// then (if the key is off) the background.
static rgb_t    pixels[LED_COUNT];
static rgb_t    overlay[LED_COUNT];
static rgb_t    background[LED_COUNT];
static bool     overlay_active   = false;
static uint32_t overlay_until_us = 0;
static uint8_t  brightness       = LED_BRIGHTNESS;
static bool     dirty            = false;
static uint32_t last_send_us     = 0;

// ---- Colour helpers ----

static inline uint32_t pack_grb(uint8_t r, uint8_t g, uint8_t b) {
  return ((uint32_t)g << 16) | ((uint32_t)r << 8) | (uint32_t)b;
}

// Scale a 0-255 channel by level/255.
static inline uint8_t scale(uint8_t c, uint8_t level) {
  return (uint8_t)((c * level) / 255u);
}

// Colour wheel: 0-255 goes red -> green -> blue -> red.
static void hue_to_rgb(uint8_t hue, uint8_t *r, uint8_t *g, uint8_t *b) {
  uint8_t seg = hue / 86;
  uint8_t x   = (uint8_t)((hue % 86) * 3);
  switch (seg) {
  case 0:
    *r = 255 - x;
    *g = x;
    *b = 0;
    break;
  case 1:
    *r = 0;
    *g = 255 - x;
    *b = x;
    break;
  default:
    *r = x;
    *g = 0;
    *b = 255 - x;
    break;
  }
}

// Rainbow colour for physical position pos, rotated by hue_offset.
static void rainbow_at(uint8_t pos, uint8_t hue_offset, uint8_t *r, uint8_t *g, uint8_t *b) {
  hue_to_rgb((uint8_t)((pos * 256u) / LED_COUNT + hue_offset), r, g, b);
}

// ---- Buffer ----

void leds_init(void) {
  leds_hw_init();
  last_send_us = utils_hw_time_us() - FRAME_TIME_US;
  leds_clear();
  leds_update();
}

uint8_t leds_index_at(uint8_t pos) {
  return pos < LED_COUNT ? LEFT_TO_RIGHT[pos] : 0;
}

void leds_set_color(uint8_t index, uint8_t r, uint8_t g, uint8_t b) {
  if (index >= LED_COUNT) return;
  rgb_t *p = &pixels[index];
  if (p->r != r || p->g != g || p->b != b) {
    *p    = (rgb_t){r, g, b};
    dirty = true;
  }
}

void leds_set_velocity(uint8_t index, uint8_t velocity) {
  if (velocity < 1) velocity = 1;
  if (velocity > 127) velocity = 127;
  uint32_t v = velocity - 1u;  // 0..126

  // Squared curve: LEDs look much brighter than their duty cycle at low levels.
  uint8_t level =
      (uint8_t)(LED_VELOCITY_MIN_LEVEL + ((255u - LED_VELOCITY_MIN_LEVEL) * v * v) / (126u * 126u));

  uint8_t r, g, b;
#if LED_VELOCITY_COLOR
  int32_t hue = LED_VELOCITY_HUE_SOFT +
                ((int32_t)(LED_VELOCITY_HUE_HARD - LED_VELOCITY_HUE_SOFT) * (int32_t)v) / 126;
  hue_to_rgb((uint8_t)hue, &r, &g, &b);
#else
  r = LED_PRESSED_R;
  g = LED_PRESSED_G;
  b = LED_PRESSED_B;
#endif
  leds_set_color(index, scale(r, level), scale(g, level), scale(b, level));
}

void leds_off(uint8_t index) {
  leds_set_color(index, 0, 0, 0);
}

void leds_clear(void) {
  for (uint8_t i = 0; i < LED_COUNT; i++) leds_off(i);
  dirty = true;
}

void leds_set_brightness(uint8_t level) {
  if (level != brightness) {
    brightness = level;
    dirty      = true;
  }
}

void leds_set_background(uint8_t index, uint8_t r, uint8_t g, uint8_t b) {
  if (index >= LED_COUNT) return;
  rgb_t *p = &background[index];
  if (p->r != r || p->g != g || p->b != b) {
    *p    = (rgb_t){r, g, b};
    dirty = true;
  }
}

// ---- Overlay ----

void leds_set_overlay(uint8_t index, uint8_t r, uint8_t g, uint8_t b) {
  if (index >= LED_COUNT) return;
  overlay[index] = (rgb_t){r, g, b};
  if (overlay_active) dirty = true;
}

void leds_show_overlay(uint32_t duration_ms) {
  overlay_active   = true;
  overlay_until_us = utils_hw_time_us() + duration_ms * 1000u;
  dirty            = true;
}

void leds_show_bar(uint8_t level, uint8_t r, uint8_t g, uint8_t b, uint32_t duration_ms) {
  uint32_t fill = (uint32_t)level * LED_COUNT;  // in 1/255ths of an LED
  for (uint8_t pos = 0; pos < LED_COUNT; pos++) {
    uint32_t start = (uint32_t)pos * 255u;
    uint32_t part  = fill <= start ? 0 : (fill - start >= 255u ? 255u : fill - start);
    uint8_t  lvl = (uint8_t)(BAR_BACKGROUND_LEVEL + (part * (255u - BAR_BACKGROUND_LEVEL)) / 255u);
    leds_set_overlay(LEFT_TO_RIGHT[pos], scale(r, lvl), scale(g, lvl), scale(b, lvl));
  }
  leds_show_overlay(duration_ms);
}

// ---- Sending ----

void leds_update(void) {
  uint32_t now = utils_hw_time_us();

  // Overlay timed out: fall back to the key colours.
  if (overlay_active && (int32_t)(now - overlay_until_us) >= 0) {
    overlay_active = false;
    dirty          = true;
  }

  if (!dirty) return;
  if ((now - last_send_us) < FRAME_TIME_US) return;  // previous frame still going

  last_send_us = now;
  dirty        = false;

  for (uint8_t i = 0; i < LED_COUNT; i++) {
    const rgb_t *p = overlay_active ? &overlay[i] : &pixels[i];
    if (!overlay_active && !p->r && !p->g && !p->b) p = &background[i];
    leds_hw_put_pixel(
        pack_grb(scale(p->r, brightness), scale(p->g, brightness), scale(p->b, brightness)));
  }
}

// Push the buffer out now (waits for the previous frame to finish).
static void show(void) {
  while (dirty) leds_update();
}

void leds_flush(void) {
  overlay_active = false;  // make sure the keys' own colours go out
  dirty          = true;
  show();
  // Let the last frame latch before anything else happens.
  uint32_t start = utils_hw_time_us();
  while ((utils_hw_time_us() - start) < FRAME_TIME_US) {}
}

// ---- Animations ----

void leds_rainbow_frame(uint8_t hue_offset, uint8_t level) {
  for (uint8_t pos = 0; pos < LED_COUNT; pos++) {
    uint8_t r, g, b;
    rainbow_at(pos, hue_offset, &r, &g, &b);
    leds_set_color(LEFT_TO_RIGHT[pos], scale(r, level), scale(g, level), scale(b, level));
  }
}

#if LED_STARTUP_ANIMATION
// Wait ms milliseconds, calling the animation's callback the whole time.
static void anim_wait_ms(uint32_t ms, void (*callback)(uint32_t), uint32_t anim_start_us) {
  uint32_t start = utils_hw_time_us();
  do {
    if (callback) callback((utils_hw_time_us() - anim_start_us) / 1000u);
  } while ((utils_hw_time_us() - start) < ms * 1000u);
}
#endif

void leds_startup_animation(void (*while_waiting)(uint32_t elapsed_ms)) {
#if LED_STARTUP_ANIMATION
  const uint32_t t0 = utils_hw_time_us();

  // 1. Sweep: the rainbow fills in left to right, one LED at a time.
  for (uint8_t pos = 0; pos < LED_COUNT; pos++) {
    uint8_t r, g, b;
    rainbow_at(pos, 0, &r, &g, &b);
    leds_set_color(LEFT_TO_RIGHT[pos], r, g, b);
    show();
    anim_wait_ms(LED_STARTUP_STEP_MS, while_waiting, t0);
  }

  // 2. Spin: the rainbow rotates across the keys (one full turn).
  const uint32_t spin_frames = LED_STARTUP_SPIN_MS / LED_STARTUP_FRAME_MS;
  for (uint32_t f = 0; f < spin_frames; f++) {
    leds_rainbow_frame((uint8_t)((f * 256u) / spin_frames), 255);
    show();
    anim_wait_ms(LED_STARTUP_FRAME_MS, while_waiting, t0);
  }

  // 3. Fade out while still spinning, with an eased (squared) curve so it
  //    doesn't look like it drops off a cliff at the end.
  const uint32_t fade_frames = LED_STARTUP_FADE_MS / LED_STARTUP_FRAME_MS;
  for (uint32_t f = 0; f < fade_frames; f++) {
    uint32_t remaining = fade_frames - f;  // fade_frames .. 1
    uint8_t  level     = (uint8_t)((remaining * remaining * 255u) / (fade_frames * fade_frames));
    uint8_t  offset    = (uint8_t)(((f + spin_frames) * 256u) / spin_frames);
    leds_rainbow_frame(offset, level);
    show();
    anim_wait_ms(LED_STARTUP_FRAME_MS, while_waiting, t0);
  }
#else
  (void)while_waiting;
#endif
  leds_clear();
  show();
}
