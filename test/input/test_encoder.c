#include "unity.h"
#include "input/encoder.h"
#include "config.h"

// One full clockwise quadrature cycle (A leads B), as (A << 1) | B,
// starting from the detent position 0b11.
static const uint8_t CW[4] = {0x1, 0x0, 0x2, 0x3};
// The same cycle counter-clockwise.
static const uint8_t CCW[4] = {0x2, 0x0, 0x1, 0x3};

static encoder_t e;

void setUp(void) {
  encoder_init(&e, 0x3);
}
void tearDown(void) {}

// Feed the steps and return the sum of the detents reported.
static int feed(const uint8_t *ab, int count) {
  int total = 0;
  for (int i = 0; i < count; i++) total += encoder_update(&e, ab[i]);
  return total;
}

static int clockwise(void) {
  return ENCODER_REVERSE ? -1 : 1;
}

void test_full_cycle_clockwise_is_one_detent(void) {
  TEST_ASSERT_EQUAL_INT(clockwise(), feed(CW, 4));
}

void test_full_cycle_counter_clockwise_is_one_detent_back(void) {
  TEST_ASSERT_EQUAL_INT(-clockwise(), feed(CCW, 4));
}

void test_detent_is_reported_on_the_last_step_only(void) {
  TEST_ASSERT_EQUAL_INT(0, feed(CW, 3));
  TEST_ASSERT_EQUAL_INT(clockwise(), encoder_update(&e, CW[3]));
}

void test_bounce_back_and_forth_adds_nothing(void) {
  for (int i = 0; i < 10; i++) {
    encoder_update(&e, 0x1);
    encoder_update(&e, 0x3);
  }
  TEST_ASSERT_EQUAL_INT(clockwise(), feed(CW, 4));  // and the count is still intact
}

void test_skipped_state_is_ignored(void) {
  // 0b11 -> 0b00 changes both pins at once: direction unknown, no step.
  TEST_ASSERT_EQUAL_INT(0, encoder_update(&e, 0x0));
  TEST_ASSERT_EQUAL_INT(0, e.steps);
}

void test_repeated_level_is_no_step(void) {
  TEST_ASSERT_EQUAL_INT(0, encoder_update(&e, 0x3));
  TEST_ASSERT_EQUAL_INT(0, e.steps);
}

void test_several_detents(void) {
  int total = 0;
  for (int i = 0; i < 5; i++) total += feed(CW, 4);
  for (int i = 0; i < 2; i++) total += feed(CCW, 4);
  TEST_ASSERT_EQUAL_INT(3 * clockwise(), total);
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_full_cycle_clockwise_is_one_detent);
  RUN_TEST(test_full_cycle_counter_clockwise_is_one_detent_back);
  RUN_TEST(test_detent_is_reported_on_the_last_step_only);
  RUN_TEST(test_bounce_back_and_forth_adds_nothing);
  RUN_TEST(test_skipped_state_is_ignored);
  RUN_TEST(test_repeated_level_is_no_step);
  RUN_TEST(test_several_detents);
  return UNITY_END();
}
