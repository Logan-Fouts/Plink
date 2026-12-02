#include "midi/ghost.h"

#include "config.h"

#include <stddef.h>

_Static_assert(GHOST_MEMORY <= 255, "ghost_get_memory() returns a uint8_t");
_Static_assert(KEY_COUNT <= 32, "held keys are kept in a 32-bit mask");

#define STEPS_PER_BEAT 4  // the grid is 16th notes
#define BAR_STEPS      (STEPS_PER_BEAT * GHOST_BEATS_PER_BAR)
#define MAX_PLAN       (BAR_STEPS * GHOST_MAX_BARS)
#define MAX_GAPS       64  // gaps used for the tempo estimate
#define MIN_GAP_US     60000u
#define MAX_GAP_US     2000000u
#define DEFAULT_BEAT   500000u  // 120 BPM until it has heard you

typedef struct {
  uint8_t  key;
  uint8_t  note;
  uint8_t  velocity;
  bool     phrase_start;  // first note of a phrase (its gap means nothing)
  uint32_t gap_us;        // time since the note before it
} memory_t;

typedef struct {
  uint16_t pos, len;  // in grid steps from the start of the answer
  uint8_t  key, note, velocity;
} plan_note_t;

// Ring buffer of the notes you played, oldest first from `oldest`.
static memory_t mem[GHOST_MEMORY];
static int16_t  mem_count = 0;
static uint16_t oldest    = 0;

static ghost_output_fn output = NULL;
static int16_t         level  = 0;
static uint32_t        rng    = 1;

// Your phrase (the "call")
static uint32_t held_mask       = 0;
static int16_t  phrase_notes    = 0;
static uint32_t phrase_start_us = 0;
static uint32_t last_on_us      = 0;
static uint32_t last_up_us      = 0;
static uint32_t beat_us         = DEFAULT_BEAT;

// The answer
static plan_note_t plan[MAX_PLAN];
static uint16_t    plan_n    = 0;
static uint16_t    plan_idx  = 0;
static uint32_t    start_us  = 0;
static uint32_t    step_us   = 0;
static bool        playing   = false;
static bool        sounding  = false;
static uint8_t     sound_key = 0, sound_note = 0;
static uint32_t    off_us = 0;

// ---- Helpers ----

static uint32_t rand32(void) {  // xorshift32
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return rng;
}

static uint32_t rand_below(uint32_t n) {
  return n ? rand32() % n : 0;
}

// Memory slot i, 0 = oldest.
static const memory_t *at(int16_t i) {
  return &mem[(oldest + (uint16_t)i) % GHOST_MEMORY];
}

static int16_t first_of_phrase(void) {
  int16_t first = (int16_t)(mem_count - phrase_notes);
  return first < 0 ? 0 : first;
}

static void silence(void) {
  if (sounding) output(sound_key, sound_note, 0);
  sounding = false;
}

static void stop(void) {
  silence();
  playing = false;
}

// ---- Tempo ----

// Beat lengths are folded into one tempo octave, so playing in 8ths or 16ths
// gives the same beat as playing in quarters.
static uint32_t fold_beat(uint32_t b) {
  const uint32_t lo = GHOST_BEAT_MIN_MS * 1000u;
  if (b == 0) return DEFAULT_BEAT;
  while (b < lo) b *= 2;
  while (b >= 2 * lo) b /= 2;
  return b;
}

// The beat of the current phrase: start from the median gap between notes,
// then refine it by counting every gap as a whole number of 8th notes and
// averaging, which irons out your timing wobbles.
static uint32_t estimate_beat(void) {
  uint32_t gaps[MAX_GAPS];
  int      n     = 0;
  int16_t  first = first_of_phrase();
  if (mem_count - first > MAX_GAPS) first = (int16_t)(mem_count - MAX_GAPS);
  for (int16_t i = (int16_t)(first + 1); i < mem_count; i++) {
    uint32_t g = at(i)->gap_us;
    if (g >= MIN_GAP_US && g <= MAX_GAP_US) gaps[n++] = g;
  }
  if (n == 0) return beat_us;

  for (int i = 1; i < n; i++) {  // insertion sort, n is small
    uint32_t g = gaps[i];
    int      j = i;
    for (; j > 0 && gaps[j - 1] > g; j--) gaps[j] = gaps[j - 1];
    gaps[j] = g;
  }
  uint32_t beat = fold_beat(gaps[n / 2]);

  uint32_t eighth = beat / 2;
  uint64_t sum_us = 0;
  uint32_t sum_k  = 0;
  for (int i = 0; i < n; i++) {
    uint32_t k = (gaps[i] + eighth / 2) / eighth;
    if (k == 0) k = 1;
    if (k > 8) continue;  // a long pause says little about the tempo
    sum_us += gaps[i];
    sum_k += k;
  }
  if (sum_k) beat = fold_beat((uint32_t)((2 * sum_us) / sum_k));
  return beat;
}

// Bars from the start of your phrase to where the answer comes in: the first
// bar line after GHOST_REST_BEATS of rest since your last note, once every key
// is up. (A rest of just one beat would be every bar line when you play steady
// quarter notes.)
static uint32_t wait_bars(void) {
  uint32_t bar   = beat_us * GHOST_BEATS_PER_BAR;
  uint32_t ready = last_on_us + GHOST_REST_BEATS * beat_us - phrase_start_us;
  if ((int32_t)(last_up_us - phrase_start_us) > (int32_t)ready) {
    ready = last_up_us - phrase_start_us;
  }
  uint32_t bars = (ready + bar - 1) / bar;
  return bars ? bars : 1;
}

// Bars your phrase has notes in: the length of the answer.
static uint32_t played_bars(void) {
  return (last_on_us - phrase_start_us) / (beat_us * GHOST_BEATS_PER_BAR) + 1;
}

// ---- Pitch: a Markov chain over the notes you played ----

// A random remembered note within `range` semitones of `note` (any, if none).
static int16_t pick_near(int note, int range) {
  int16_t  choice = -1;
  uint32_t seen   = 0;
  for (int16_t i = 0; i < mem_count; i++) {
    int d = at(i)->note - note;
    if (d == 0 || d > range || d < -range) continue;
    if (rand_below(++seen) == 0) choice = i;
  }
  return choice >= 0 ? choice : (int16_t)rand_below((uint32_t)mem_count);
}

// The slot to play after `last` (and `prev`, for the order-2 match): what you
// played next, somewhere in memory, after the same note (levels 1 and 3: the
// same two notes, which also stops it bouncing between two pitches). Never follows a phrase into
// the next one. At levels above 3, sometimes leaps to a nearby note you have played instead.
static int16_t pick_next(int16_t prev, int16_t last) {
  uint32_t leap = level > 3 ? (uint32_t)(level - 3) * GHOST_LEAP_PERCENT : 0;
  int      cur  = at(last)->note;

  if (rand_below(100) >= leap) {
    int p = prev >= 0 ? at(prev)->note : -1;
    for (int order = (level == 1 || level == 3) ? 2 : 1; order >= 1; order--) {
      if (order == 2 && p < 0) continue;
      int16_t  choice = -1;
      uint32_t seen   = 0;  // reservoir sampling: uniform, no candidate list
      for (int16_t i = 0; i + 1 < mem_count; i++) {
        if (at(i)->note != cur || at((int16_t)(i + 1))->phrase_start) continue;
        if (order == 2 && (i == 0 || at(i)->phrase_start || at((int16_t)(i - 1))->note != p)) {
          continue;
        }
        if (rand_below(++seen) == 0) choice = (int16_t)(i + 1);
      }
      if (choice >= 0) return choice;
    }
  }
  return pick_near(cur, GHOST_LEAP_MAX);
}

// The home note: the pitch class you lean on most, counting phrase endings
// (and, less, beginnings) extra, since that is where melodies settle.
static int home_pitch_class(void) {
  uint16_t weight[12] = {0};
  for (int16_t i = 0; i < mem_count; i++) {
    const memory_t *m = at(i);
    uint16_t        w = 1;
    if (m->phrase_start) w += 2;
    if (i + 1 == mem_count || at((int16_t)(i + 1))->phrase_start) w += 3;
    weight[m->note % 12] += w;
  }
  int best = 0;
  for (int pc = 1; pc < 12; pc++) {
    if (weight[pc] > weight[best]) best = pc;
  }
  return best;
}

// The remembered home note closest to `near`.
static int16_t pick_home(int near) {
  int     pc     = home_pitch_class();
  int16_t choice = (int16_t)(mem_count - 1);
  int     best   = 1000;
  for (int16_t i = 0; i < mem_count; i++) {
    int d = at(i)->note - near;
    if (d < 0) d = -d;
    if (at(i)->note % 12 == pc && d < best) {
      best   = d;
      choice = i;
    }
  }
  return choice;
}

// ---- Building the answer ----

static uint16_t to_steps(uint32_t us) {
  return (uint16_t)((us + step_us / 2) / step_us);
}

static void add(uint16_t pos, int16_t slot, uint8_t velocity) {
  const memory_t *m = at(slot);
  plan[plan_n++]    = (plan_note_t){pos, 0, m->key, m->note, velocity};
}

// Levels 1-2: your phrase's rhythm (and dynamics), new notes.
static void plan_your_rhythm(uint16_t total) {
  int16_t  first = first_of_phrase();
  int16_t  prev = (int16_t)(mem_count - 2), last = (int16_t)(mem_count - 1);
  uint32_t t        = 0;
  int      last_pos = -1;
  for (int16_t i = first; i < mem_count && plan_n < MAX_PLAN; i++) {
    if (i > first) t += at(i)->gap_us;
    uint16_t pos = to_steps(t);
    if (pos >= total) break;
    if ((int)pos <= last_pos) continue;  // a chord: one note per step
    last_pos     = pos;
    int16_t slot = pick_next(prev, last);
    add(pos, slot, at(i)->velocity);
    prev = last;
    last = slot;
  }
}

// Levels 3+: rhythm and notes both from the chain, so the spacing is what
// you played between those very notes (on the grid).
static void plan_own_rhythm(uint16_t total) {
  int16_t  prev = (int16_t)(mem_count - 2), last = (int16_t)(mem_count - 1);
  uint16_t pos = 0;
  uint16_t gap = STEPS_PER_BEAT / 2;  // an 8th, until it has one of yours
  while (plan_n < MAX_PLAN) {
    int16_t slot = pick_next(prev, last);
    if (plan_n) {
      // A phrase's first note has no gap before it: keep the last spacing.
      if (!at(slot)->phrase_start) {
        uint16_t s = to_steps(at(slot)->gap_us);
        gap        = s < 1 ? 1 : (s > 2 * STEPS_PER_BEAT ? 2 * STEPS_PER_BEAT : s);
      }
      pos = (uint16_t)(pos + gap);
    }
    if (pos >= total) break;
    add(pos, slot, at(slot)->velocity);
    prev = last;
    last = slot;
  }
}

// End like a melody does: the last note on a beat, on the home note, held to
// the end of the answer.
static void plan_cadence(uint16_t total) {
  if (plan_n == 0) return;
  uint16_t p =
      (uint16_t)(((plan[plan_n - 1].pos + STEPS_PER_BEAT / 2) / STEPS_PER_BEAT) * STEPS_PER_BEAT);
  if (p >= total) p = (uint16_t)(p - STEPS_PER_BEAT);
  while (plan_n > 1 && plan[plan_n - 2].pos >= p) plan_n--;

  plan_note_t *f    = &plan[plan_n - 1];
  int          near = plan_n > 1 ? plan[plan_n - 2].note : at((int16_t)(mem_count - 1))->note;
  int16_t      home = pick_home(near);
  f->pos            = p;
  f->key            = at(home)->key;
  f->note           = at(home)->note;
  // Already on the home note just before? Arrive there once, not twice.
  while (plan_n > 1 && plan[plan_n - 2].note == f->note) {
    plan[plan_n - 2].pos = f->pos;
    plan_n--;
    f = &plan[plan_n - 1];
  }

  for (uint16_t j = 0; j < plan_n; j++) {
    uint16_t end = j + 1 < plan_n ? plan[j + 1].pos : total;
    plan[j].len  = (uint16_t)(end - plan[j].pos);
  }
}

static void start_answer(uint32_t at_us, uint32_t bars) {
  if (bars > GHOST_MAX_BARS) bars = GHOST_MAX_BARS;
  uint16_t total = (uint16_t)(bars * BAR_STEPS);
  step_us        = beat_us / STEPS_PER_BEAT;
  plan_n         = 0;
  if (level <= 2) {
    plan_your_rhythm(total);
  } else {
    plan_own_rhythm(total);
  }
  plan_cadence(total);

  plan_idx     = 0;
  start_us     = at_us;
  playing      = plan_n > 0;
  phrase_notes = 0;  // answered: your next note starts a new call
}

// ---- Public ----

void ghost_init(ghost_output_fn out, uint32_t seed) {
  output    = out;
  rng       = seed ? seed : 0x9E3779B9u;
  level     = 0;
  held_mask = 0;
  sounding  = false;  // a fresh start: nothing to turn off
  ghost_forget();
}

void ghost_forget(void) {
  if (output) stop();
  mem_count    = 0;
  oldest       = 0;
  phrase_notes = 0;
  beat_us      = DEFAULT_BEAT;
}

void ghost_key_down(uint8_t key, uint8_t note, uint8_t velocity, uint32_t now_us) {
  if (playing) {
    stop();
    phrase_notes = 0;  // you took over: this is a new call
  }
  if (key < 32) held_mask |= 1u << key;

  bool     start = phrase_notes == 0;
  memory_t m     = {key, note, velocity, start, start ? 0 : now_us - last_on_us};
  if (mem_count < GHOST_MEMORY) {
    mem[(oldest + (uint16_t)mem_count++) % GHOST_MEMORY] = m;
  } else {
    mem[oldest] = m;  // overwrite the oldest note
    oldest      = (uint16_t)((oldest + 1) % GHOST_MEMORY);
  }

  if (start) phrase_start_us = now_us;
  if (phrase_notes < GHOST_MEMORY) phrase_notes++;
  last_on_us = now_us;
  last_up_us = now_us;
  beat_us    = estimate_beat();

  rng ^= now_us;  // your timing keeps the dice fresh
  if (!rng) rng = 1;
}

void ghost_key_up(uint8_t key, uint32_t now_us) {
  if (key < 32) held_mask &= ~(1u << key);
  last_up_us = now_us;
}

void ghost_update(uint32_t now_us) {
  if (!playing) {
    if (held_mask || phrase_notes == 0) return;
    uint32_t at_us = phrase_start_us + wait_bars() * beat_us * GHOST_BEATS_PER_BAR;
    if ((int32_t)(now_us - at_us) < 0) return;
    if (level > 0 && phrase_notes >= GHOST_MIN_CALL && mem_count >= GHOST_MIN_MEMORY) {
      start_answer(at_us, played_bars());
    }
    phrase_notes = 0;  // answered, or too short / off: the next note starts afresh
    if (!playing) return;
  }

  if (sounding && (int32_t)(now_us - off_us) >= 0) silence();

  if (plan_idx < plan_n) {
    const plan_note_t *p = &plan[plan_idx];
    uint32_t           t = start_us + p->pos * step_us;
    if ((int32_t)(now_us - t) >= 0) {
      silence();
      output(p->key, p->note, p->velocity);
      sounding   = true;
      sound_key  = p->key;
      sound_note = p->note;
      off_us     = t + (p->len * step_us * GHOST_GATE_PERCENT) / 100u;
      plan_idx++;
    }
  } else if (!sounding) {
    playing = false;  // your turn again
  }
}

void ghost_set_level(int16_t l) {
  if (l < 0) l = 0;
  if (l > GHOST_LEVELS) l = GHOST_LEVELS;
  level = l;
  if (level == 0 && playing) stop();
}

int16_t ghost_get_level(void) {
  return level;
}

bool ghost_is_playing(void) {
  return playing;
}

uint8_t ghost_get_memory(void) {
  return (uint8_t)mem_count;
}

uint32_t ghost_get_beat_us(void) {
  return beat_us;
}
