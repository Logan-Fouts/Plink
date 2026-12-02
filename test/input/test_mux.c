#include "unity.h"
#include "input/mux.h"
#include "config.h"
#include "fakes/mux_hw_fake.h"
#include "fakes/utils_hw_fake.h"

void setUp(void) {
  mux_fake_reset();
  utils_fake_reset();
}

void tearDown(void) {}

void test_read_returns_adc_value_when_all_samples_equal(void) {
  mux_fake_set_adc_value(1234);
  TEST_ASSERT_EQUAL_UINT16(1234, mux_read(0));
}

void test_read_discards_first_conversion_and_averages_the_rest(void) {
  // The first conversion still holds the previous channel's charge.
  const uint16_t samples[1 + MUX_SAMPLES] = {4000, 100, 200, 300, 400};
  mux_fake_set_adc_sequence(samples, 1 + MUX_SAMPLES);
  TEST_ASSERT_EQUAL_UINT16((100 + 200 + 300 + 400) / MUX_SAMPLES, mux_read(0));
  TEST_ASSERT_EQUAL_INT(1 + MUX_SAMPLES, mux_fake_adc_reads());
}

void test_read_channel_5_sets_pins_1_0_1_0(void) {
  mux_read(5);  // 0b0101, S0 is the LSB
  TEST_ASSERT_EQUAL(1, mux_fake_pin_level(0));
  TEST_ASSERT_EQUAL(0, mux_fake_pin_level(1));
  TEST_ASSERT_EQUAL(1, mux_fake_pin_level(2));
  TEST_ASSERT_EQUAL(0, mux_fake_pin_level(3));
}

void test_read_channel_15_sets_all_pins(void) {
  mux_read(15);  // 0b1111
  for (int i = 0; i < MUX_SELECT_PIN_COUNT; i++) TEST_ASSERT_EQUAL(1, mux_fake_pin_level(i));
}

void test_out_of_range_channels_read_nothing(void) {
  mux_fake_set_adc_value(1234);
  TEST_ASSERT_EQUAL_UINT16(0, mux_read(-2));
  TEST_ASSERT_EQUAL_UINT16(0, mux_read(MUX_CHANNEL_COUNT));
  for (int i = 0; i < MUX_SELECT_PIN_COUNT; i++) TEST_ASSERT_EQUAL(-1, mux_fake_pin_level(i));
  TEST_ASSERT_EQUAL_INT(0, mux_fake_adc_reads());
}

void test_read_waits_settle_time(void) {
  mux_read(0);
  TEST_ASSERT_EQUAL_UINT32(MUX_SETTLE_US, utils_fake_last_sleep_us());
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_read_returns_adc_value_when_all_samples_equal);
  RUN_TEST(test_read_discards_first_conversion_and_averages_the_rest);
  RUN_TEST(test_read_channel_5_sets_pins_1_0_1_0);
  RUN_TEST(test_read_channel_15_sets_all_pins);
  RUN_TEST(test_out_of_range_channels_read_nothing);
  RUN_TEST(test_read_waits_settle_time);
  return UNITY_END();
}
