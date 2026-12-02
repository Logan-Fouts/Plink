#include "unity.h"
#include "midi/looper.h"
#include "config.h"

// Captures everything the looper plays.
typedef struct {
  uint8_t key, note, velocity;
} out_t;

static out_t out[256];
static int   out_count;

static void capture(uint8_t key, uint8_t note, uint8_t velocity) {
  if (out_count < 256) out[out_count++] = (out_t){key, note, velocity};
}

#define T0 1000000u  // arbitrary start time
#define MS 1000u

void setUp(void) {
  out_count = 0;
  looper_init(capture);
}
void tearDown(void) {}

// Play a note at `at` for `len` microseconds (live, as the player would).
static void play(uint8_t key, uint8_t note, uint32_t at, uint32_t len) {
  looper_update(at);
  looper_record_note(key, note, 100, at);
  looper_update(at + len);
  looper_record_note(key, note, 0, at + len);
}

// Arm, play one note at +100 ms for 200 ms, close the loop at +1000 ms.
static void record_one_second_loop(void) {
  looper_record_pressed(T0);
  play(3, 60, T0 + 100 * MS, 200 * MS);  // recording starts at T0 + 100 ms
  looper_record_pressed(T0 + 1100 * MS);
}

void test_starts_empty(void) {
  TEST_ASSERT_EQUAL(LOOPER_EMPTY, looper_get_state());
  TEST_ASSERT_EQUAL(0, looper_get_layers());
}

void test_notes_are_ignored_when_not_recording(void) {
  looper_record_note(0, 60, 100, T0);
  TEST_ASSERT_EQUAL(LOOPER_EMPTY, looper_get_state());
}

void test_armed_recording_starts_on_first_note(void) {
  looper_record_pressed(T0);
  TEST_ASSERT_EQUAL(LOOPER_ARMED, looper_get_state());
  looper_record_note(0, 60, 0, T0 + 10 * MS);  // an off doesn't start it
  TEST_ASSERT_EQUAL(LOOPER_ARMED, looper_get_state());
  looper_record_note(0, 60, 100, T0 + 20 * MS);
  TEST_ASSERT_EQUAL(LOOPER_RECORDING, looper_get_state());
}

void test_closing_the_loop_sets_length_and_plays(void) {
  record_one_second_loop();
  TEST_ASSERT_EQUAL(LOOPER_PLAYING, looper_get_state());
  TEST_ASSERT_EQUAL_UINT32(1000 * MS, looper_get_length_us());
  TEST_ASSERT_EQUAL(1, looper_get_layers());
  TEST_ASSERT_EQUAL(0, out_count);  // nothing is echoed while recording
}

void test_loop_plays_back_with_original_timing(void) {
  record_one_second_loop();
  uint32_t start = T0 + 1100 * MS;

  looper_update(start);  // the note was at the very start of the loop
  TEST_ASSERT_EQUAL(1, out_count);
  TEST_ASSERT_EQUAL(3, out[0].key);
  TEST_ASSERT_EQUAL(60, out[0].note);
  TEST_ASSERT_EQUAL(100, out[0].velocity);

  looper_update(start + 199 * MS);
  TEST_ASSERT_EQUAL(1, out_count);
  looper_update(start + 200 * MS);
  TEST_ASSERT_EQUAL(2, out_count);
  TEST_ASSERT_EQUAL(0, out[1].velocity);

  // And again next time round.
  looper_update(start + 1000 * MS);
  TEST_ASSERT_EQUAL(3, out_count);
  TEST_ASSERT_EQUAL(100, out[2].velocity);
  TEST_ASSERT_EQUAL(1, looper_get_cycles());
}

void test_note_held_when_loop_closes_ends_with_the_loop(void) {
  looper_record_pressed(T0);
  looper_record_note(0, 60, 100, T0);
  looper_record_pressed(T0 + 500 * MS);         // still held
  looper_record_note(0, 60, 0, T0 + 600 * MS);  // released after: ignored

  uint32_t start = T0 + 500 * MS;
  looper_update(start);
  TEST_ASSERT_EQUAL(1, out_count);
  looper_update(start + 500 * MS - 1);  // last microsecond of the loop
  TEST_ASSERT_EQUAL(2, out_count);
  TEST_ASSERT_EQUAL(0, out[1].velocity);
}

void test_too_short_recording_is_discarded(void) {
  looper_record_pressed(T0);
  looper_record_note(0, 60, 100, T0);
  looper_record_pressed(T0 + (LOOPER_MIN_LENGTH_MS - 1) * MS);
  TEST_ASSERT_EQUAL(LOOPER_EMPTY, looper_get_state());
}

void test_overdub_adds_a_layer_that_plays_next_pass(void) {
  record_one_second_loop();
  uint32_t start = T0 + 1100 * MS;

  looper_update(start);
  looper_record_pressed(start);  // overdub
  TEST_ASSERT_EQUAL(LOOPER_OVERDUBBING, looper_get_state());
  play(5, 64, start + 500 * MS, 100 * MS);
  looper_update(start + 900 * MS);
  looper_record_pressed(start + 900 * MS);  // back to playing
  TEST_ASSERT_EQUAL(LOOPER_PLAYING, looper_get_state());
  TEST_ASSERT_EQUAL(2, looper_get_layers());

  // The overdub was not echoed on the pass it was recorded in.
  for (int i = 0; i < out_count; i++) TEST_ASSERT_NOT_EQUAL(64, out[i].note);

  out_count = 0;
  looper_update(start + 1500 * MS);  // next pass, up to the overdubbed note
  TEST_ASSERT_EQUAL(3, out_count);   // 60 on, 60 off, 64 on
  TEST_ASSERT_EQUAL(64, out[2].note);
  TEST_ASSERT_EQUAL(5, out[2].key);
}

void test_undo_silences_and_mutes_the_overdub(void) {
  record_one_second_loop();
  uint32_t start = T0 + 1100 * MS;
  looper_update(start);
  looper_record_pressed(start);
  looper_update(start + 500 * MS);
  looper_record_note(5, 64, 100, start + 500 * MS);
  looper_update(start + 600 * MS);
  looper_record_pressed(start + 600 * MS);  // note still held: closed here

  looper_update(start + 1550 * MS);         // overdub note sounding on the next pass
  out_count = 0;
  looper_set_active_layers(1);
  TEST_ASSERT_EQUAL(1, out_count);  // its note was stopped
  TEST_ASSERT_EQUAL(64, out[0].note);
  TEST_ASSERT_EQUAL(0, out[0].velocity);

  out_count = 0;
  looper_update(start + 2600 * MS);  // whole pass: only the first layer
  for (int i = 0; i < out_count; i++) TEST_ASSERT_EQUAL(60, out[i].note);

  looper_set_active_layers(2);  // redo
  TEST_ASSERT_EQUAL(2, looper_get_active_layers());
}

void test_overdub_after_undo_replaces_undone_layer(void) {
  record_one_second_loop();
  uint32_t start = T0 + 1100 * MS;
  looper_update(start);
  looper_record_pressed(start);
  play(5, 64, start + 500 * MS, 100 * MS);
  looper_record_pressed(start + 700 * MS);
  looper_set_active_layers(1);

  looper_record_pressed(start + 800 * MS);
  TEST_ASSERT_EQUAL(2, looper_get_layers());
  play(6, 67, start + 850 * MS, 50 * MS);
  looper_record_pressed(start + 950 * MS);

  out_count = 0;
  looper_update(start + 1999 * MS);
  for (int i = 0; i < out_count; i++) TEST_ASSERT_NOT_EQUAL(64, out[i].note);
}

void test_empty_overdub_keeps_no_layer(void) {
  record_one_second_loop();
  looper_record_pressed(T0 + 1200 * MS);
  looper_record_pressed(T0 + 1300 * MS);
  TEST_ASSERT_EQUAL(1, looper_get_layers());
}

void test_stop_silences_and_play_restarts_from_the_top(void) {
  record_one_second_loop();
  uint32_t start = T0 + 1100 * MS;
  looper_update(start + 100 * MS);  // note sounding
  out_count = 0;
  looper_play_pressed(start + 100 * MS);
  TEST_ASSERT_EQUAL(LOOPER_STOPPED, looper_get_state());
  TEST_ASSERT_EQUAL(1, out_count);
  TEST_ASSERT_EQUAL(0, out[0].velocity);

  out_count = 0;
  looper_update(start + 5000 * MS);  // stopped: nothing plays
  TEST_ASSERT_EQUAL(0, out_count);

  looper_play_pressed(start + 5000 * MS);
  TEST_ASSERT_EQUAL(LOOPER_PLAYING, looper_get_state());
  TEST_ASSERT_EQUAL(1, out_count);  // note at the top plays right away
}

void test_unmatched_off_from_a_held_note_is_not_played(void) {
  record_one_second_loop();
  uint32_t start = T0 + 1100 * MS;
  looper_update(start + 300 * MS);
  looper_record_pressed(start + 300 * MS);
  play(0, 70, start + 300 * MS, 0);  // pretend 70 was held before: off only
  looper_record_note(1, 72, 0, start + 400 * MS);
  looper_record_pressed(start + 500 * MS);
  TEST_ASSERT_EQUAL(2, looper_get_layers());  // the 70 on/off pair counts

  out_count = 0;
  looper_update(start + 1999 * MS);
  for (int i = 0; i < out_count; i++) TEST_ASSERT_NOT_EQUAL(72, out[i].note);
}

void test_clear_silences_everything(void) {
  record_one_second_loop();
  looper_update(T0 + 1100 * MS);
  out_count = 0;
  looper_clear();
  TEST_ASSERT_EQUAL(LOOPER_EMPTY, looper_get_state());
  TEST_ASSERT_EQUAL(1, out_count);
  TEST_ASSERT_EQUAL(0, out[0].velocity);
  TEST_ASSERT_EQUAL_UINT32(0, looper_get_length_us());
}

void test_layer_limit(void) {
  record_one_second_loop();
  uint32_t t = T0 + 1100 * MS;
  for (int i = 1; i < LOOPER_MAX_LAYERS + 2; i++) {
    looper_update(t);
    looper_record_pressed(t);
    play(0, (uint8_t)(40 + i), t + 10 * MS, 10 * MS);
    looper_record_pressed(t + 30 * MS);
    t += 1000 * MS;
  }
  TEST_ASSERT_EQUAL(LOOPER_MAX_LAYERS, looper_get_layers());
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_starts_empty);
  RUN_TEST(test_notes_are_ignored_when_not_recording);
  RUN_TEST(test_armed_recording_starts_on_first_note);
  RUN_TEST(test_closing_the_loop_sets_length_and_plays);
  RUN_TEST(test_loop_plays_back_with_original_timing);
  RUN_TEST(test_note_held_when_loop_closes_ends_with_the_loop);
  RUN_TEST(test_too_short_recording_is_discarded);
  RUN_TEST(test_overdub_adds_a_layer_that_plays_next_pass);
  RUN_TEST(test_undo_silences_and_mutes_the_overdub);
  RUN_TEST(test_overdub_after_undo_replaces_undone_layer);
  RUN_TEST(test_empty_overdub_keeps_no_layer);
  RUN_TEST(test_stop_silences_and_play_restarts_from_the_top);
  RUN_TEST(test_unmatched_off_from_a_held_note_is_not_played);
  RUN_TEST(test_clear_silences_everything);
  RUN_TEST(test_layer_limit);
  return UNITY_END();
}
