#include "unity.h"
#include "midi/ghost.h"
#include "config.h"

// Captures everything the ghost plays, with the time it played it.
typedef struct {
  uint8_t  key, note, velocity;
  uint32_t t;
} out_t;

static out_t    out[512];
static int      out_count;
static uint32_t now;

static void capture(uint8_t key, uint8_t note, uint8_t velocity) {
  if (out_count < 512) out[out_count++] = (out_t){key, note, velocity, now};
}

#define T0 1000000u  // arbitrary start time
#define MS 1000u

void setUp(void) {
  out_count = 0;
  now       = T0;
  ghost_init(capture, 12345);
}
void tearDown(void) {}

// Run the clock in 1 ms steps until `t`.
static void run_to(uint32_t t) {
  while ((int32_t)(t - now) > 0) {
    now += MS;
    ghost_update(now);
  }
}
static void run(uint32_t ms) {
  run_to(now + ms * MS);
}

// Play a phrase starting now: notes[i] at pos16[i] 16th notes in, at a beat of
// beat_ms, each held for 80 ms. jitter_ms (if not NULL) nudges each note.
static void phrase(const uint8_t *notes, const uint16_t *pos16, int n, uint32_t beat_ms,
                   const int8_t *jitter_ms) {
  uint32_t t0 = now;
  for (int i = 0; i < n; i++) {
    int32_t j = jitter_ms ? jitter_ms[i] : 0;
    run_to(t0 + pos16[i] * beat_ms * MS / 4 + (uint32_t)(j * (int32_t)MS));
    uint8_t key = (uint8_t)(notes[i] % 16);
    ghost_key_down(key, notes[i], (uint8_t)(70 + i), now);
    ghost_update(now);
    run(80);
    ghost_key_up(key, now);
  }
}

static const uint8_t  MELODY[8]   = {60, 62, 64, 60, 67, 64, 62, 60};  // ends home on C
static const uint16_t QUARTERS[8] = {0, 4, 8, 12, 16, 20, 24, 28};

// 8 quarter notes at 120 BPM: two bars. The last note is on beat 4, so the
// two-beat rest ends in bar 3 and the answer is due at the start of bar 4.
static void play_melody(void) {
  phrase(MELODY, QUARTERS, 8, 500, NULL);
}

// The test clock ticks in whole ms, so times land up to 1 ms after the exact
// grid position when the tempo isn't a round number.
static void assert_on_grid(uint32_t dt, uint32_t grid) {
  uint32_t n = dt / grid;
  TEST_ASSERT_UINT32_WITHIN(MS, n * grid, dt);
}

static int note_ons(void) {
  int n = 0;
  for (int i = 0; i < out_count; i++) n += out[i].velocity != 0;
  return n;
}

static const out_t *last_on(void) {
  for (int i = out_count - 1; i >= 0; i--) {
    if (out[i].velocity) return &out[i];
  }
  return NULL;
}

void test_off_by_default(void) {
  play_melody();
  run(10000);
  TEST_ASSERT_EQUAL(0, out_count);
  TEST_ASSERT_EQUAL(8, ghost_get_memory());  // but it was listening
}

void test_finds_the_tempo(void) {
  play_melody();
  TEST_ASSERT_UINT32_WITHIN(2 * MS, 500 * MS, ghost_get_beat_us());
}

void test_tempo_survives_sloppy_timing(void) {
  static const int8_t wobble[8] = {0, 18, -15, 9, -20, 12, -6, 16};
  phrase(MELODY, QUARTERS, 8, 600, wobble);
  TEST_ASSERT_UINT32_WITHIN(15 * MS, 600 * MS, ghost_get_beat_us());
}

void test_tempo_from_mixed_note_lengths(void) {
  // Quarters, 8ths and a half note at 100 BPM (600 ms a beat).
  static const uint16_t rhythm[8] = {0, 4, 6, 8, 12, 14, 16, 24};
  phrase(MELODY, rhythm, 8, 600, NULL);
  TEST_ASSERT_UINT32_WITHIN(5 * MS, 600 * MS, ghost_get_beat_us());
}

void test_slow_tempo_folds_into_range(void) {
  phrase(MELODY, QUARTERS, 8, 1000, NULL);  // 60 BPM -> heard as 120
  TEST_ASSERT_UINT32_WITHIN(5 * MS, 500 * MS, ghost_get_beat_us());
}

void test_steady_playing_is_never_interrupted(void) {
  ghost_set_level(1);
  static const uint8_t notes[16] = {60, 62, 64, 65, 67, 65, 64, 62, 60, 62, 64, 65, 67, 65, 64, 62};
  static const uint16_t pos[16]  = {0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60};
  phrase(notes, pos, 16, 500, NULL);  // four bars of quarter notes
  TEST_ASSERT_EQUAL(0, out_count);
}

void test_comes_in_on_the_next_bar_line(void) {
  ghost_set_level(1);
  play_melody();  // last note at 3.5 s, rested by 4.5 s; bar 4 starts at 6 s
  run_to(T0 + 6000 * MS - MS);
  TEST_ASSERT_EQUAL(0, out_count);
  run(1);
  TEST_ASSERT_TRUE(ghost_is_playing());
  TEST_ASSERT_EQUAL(1, out_count);
  TEST_ASSERT_EQUAL_UINT32(T0 + 6000 * MS, out[0].t);
}

void test_answers_for_as_many_bars_as_you_played(void) {
  ghost_set_level(2);
  play_melody();
  run(20000);
  TEST_ASSERT_FALSE(ghost_is_playing());
  TEST_ASSERT_TRUE(note_ons() >= 2);
  for (int i = 0; i < out_count; i++) {
    TEST_ASSERT_TRUE(out[i].t >= T0 + 6000 * MS);
    TEST_ASSERT_TRUE(out[i].t <= T0 + 10000 * MS);  // two bars
  }
}

void test_ends_on_the_home_note_on_a_beat(void) {
  for (int16_t level = 1; level <= GHOST_LEVELS; level++) {
    setUp();
    ghost_set_level(level);
    play_melody();
    run(20000);
    const out_t *f = last_on();
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL(0, f->note % 12);  // C
    TEST_ASSERT_EQUAL_UINT32(0, (f->t - (T0 + 6000 * MS)) % (500 * MS));
  }
}

void test_low_levels_reuse_your_rhythm(void) {
  static const uint16_t rhythm[10] = {0, 2, 4, 8, 10, 12, 16, 18, 20, 24};
  static const uint8_t  notes[10]  = {60, 62, 64, 65, 67, 65, 64, 62, 64, 60};
  static const int8_t   wobble[10] = {0, 7, -9, 12, -4, 10, -11, 5, 8, -6};
  for (int16_t level = 1; level <= 2; level++) {
    setUp();
    ghost_set_level(level);
    phrase(notes, rhythm, 10, 500, wobble);
    uint32_t step = ghost_get_beat_us() / 4;
    TEST_ASSERT_UINT32_WITHIN(3 * MS, 125 * MS, step);
    run(20000);
    uint32_t start = out[0].t;
    int      ons   = note_ons();
    int      seen  = 0;
    for (int i = 0; i < out_count; i++) {
      if (!out[i].velocity || ++seen == ons) continue;  // the last note is the cadence
      uint32_t steps = (out[i].t - start) / step;
      assert_on_grid(out[i].t - start, step);
      bool in_call = false;
      for (int j = 0; j < 10; j++) in_call |= rhythm[j] == steps;
      TEST_ASSERT_TRUE(in_call);
    }
  }
}

void test_every_note_is_on_the_grid(void) {
  ghost_set_level(GHOST_LEVELS);
  play_melody();
  run(20000);
  TEST_ASSERT_TRUE(note_ons() >= 2);
  for (int i = 0; i < out_count; i++) {
    if (out[i].velocity) TEST_ASSERT_EQUAL_UINT32(0, (out[i].t - out[0].t) % (125 * MS));
  }
}

void test_plays_one_note_at_a_time_and_none_hang(void) {
  for (int16_t level = 1; level <= GHOST_LEVELS; level++) {
    setUp();
    ghost_set_level(level);
    play_melody();
    run(20000);
    TEST_ASSERT_TRUE(out_count >= 2);
    for (int i = 0; i < out_count; i++) {
      TEST_ASSERT_EQUAL(i % 2 == 0, out[i].velocity != 0);  // on, off, on, off...
      if (i % 2) TEST_ASSERT_EQUAL(out[i - 1].note, out[i].note);
    }
  }
}

void test_only_plays_notes_it_heard(void) {
  ghost_set_level(GHOST_LEVELS);
  for (int round = 0; round < 3; round++) {
    play_melody();
    run(10000);
  }
  for (int i = 0; i < out_count; i++) {
    bool heard = false;
    for (int j = 0; j < 8; j++) heard |= out[i].note == MELODY[j];
    TEST_ASSERT_TRUE(heard);
  }
}

void test_answers_each_phrase_once(void) {
  ghost_set_level(1);
  play_melody();
  run(20000);
  int after_first = out_count;
  run(20000);
  TEST_ASSERT_EQUAL(after_first, out_count);
  play_melody();  // a new call gets a new answer
  run(20000);
  TEST_ASSERT_TRUE(out_count > after_first);
}

void test_short_calls_get_no_answer(void) {
  ghost_set_level(1);
  play_melody();
  run(20000);
  int before = out_count;
  phrase(MELODY, QUARTERS, GHOST_MIN_CALL - 1, 500, NULL);
  run(20000);
  TEST_ASSERT_EQUAL(before, out_count);
}

void test_needs_enough_memory(void) {
  ghost_set_level(1);
  phrase(MELODY, QUARTERS, GHOST_MIN_MEMORY - 1, 500, NULL);
  run(20000);
  TEST_ASSERT_EQUAL(0, out_count);
}

void test_waits_while_a_key_is_held(void) {
  ghost_set_level(1);
  play_melody();
  ghost_key_down(0, 60, 90, now);  // held across the bar line
  run(10000);
  TEST_ASSERT_EQUAL(0, out_count);
  ghost_key_up(0, now);  // let go: in on the next bar line after that
  run(5000);
  TEST_ASSERT_TRUE(out_count > 0);
  assert_on_grid(out[0].t - T0, 4 * ghost_get_beat_us());  // a bar line
}

void test_touching_a_key_stops_the_answer(void) {
  ghost_set_level(1);
  play_melody();
  run_to(T0 + 6050 * MS);
  TEST_ASSERT_TRUE(ghost_is_playing());
  ghost_key_down(5, 65, 90, now);
  TEST_ASSERT_FALSE(ghost_is_playing());
  TEST_ASSERT_EQUAL(0, out[out_count - 1].velocity);  // its note was silenced
}

void test_turning_it_off_stops_the_answer(void) {
  ghost_set_level(3);
  play_melody();
  run_to(T0 + 6050 * MS);
  ghost_set_level(0);
  TEST_ASSERT_FALSE(ghost_is_playing());
  TEST_ASSERT_EQUAL(0, out[out_count - 1].velocity);
}

void test_forget_clears_memory(void) {
  ghost_set_level(1);
  play_melody();
  ghost_forget();
  TEST_ASSERT_EQUAL(0, ghost_get_memory());
  run(10000);
  TEST_ASSERT_EQUAL(0, out_count);
}

void test_memory_is_a_ring(void) {
  for (int i = 0; i < GHOST_MEMORY / 8 + 2; i++) play_melody();
  TEST_ASSERT_EQUAL(GHOST_MEMORY, ghost_get_memory());
}

void test_level_is_clamped(void) {
  ghost_set_level(99);
  TEST_ASSERT_EQUAL(GHOST_LEVELS, ghost_get_level());
  ghost_set_level(-3);
  TEST_ASSERT_EQUAL(0, ghost_get_level());
}

int main(void) {
  UNITY_BEGIN();
  RUN_TEST(test_off_by_default);
  RUN_TEST(test_finds_the_tempo);
  RUN_TEST(test_tempo_survives_sloppy_timing);
  RUN_TEST(test_tempo_from_mixed_note_lengths);
  RUN_TEST(test_slow_tempo_folds_into_range);
  RUN_TEST(test_steady_playing_is_never_interrupted);
  RUN_TEST(test_comes_in_on_the_next_bar_line);
  RUN_TEST(test_answers_for_as_many_bars_as_you_played);
  RUN_TEST(test_ends_on_the_home_note_on_a_beat);
  RUN_TEST(test_low_levels_reuse_your_rhythm);
  RUN_TEST(test_every_note_is_on_the_grid);
  RUN_TEST(test_plays_one_note_at_a_time_and_none_hang);
  RUN_TEST(test_only_plays_notes_it_heard);
  RUN_TEST(test_answers_each_phrase_once);
  RUN_TEST(test_short_calls_get_no_answer);
  RUN_TEST(test_needs_enough_memory);
  RUN_TEST(test_waits_while_a_key_is_held);
  RUN_TEST(test_touching_a_key_stops_the_answer);
  RUN_TEST(test_turning_it_off_stops_the_answer);
  RUN_TEST(test_forget_clears_memory);
  RUN_TEST(test_memory_is_a_ring);
  RUN_TEST(test_level_is_clamped);
  return UNITY_END();
}
