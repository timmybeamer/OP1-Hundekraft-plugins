/* ZENCHORD: an Omnichord-style chord and strum synth for the OP-1.
 * Pick a key (push blue, then turn), with the octave in the middle:
 *   bottom half, F to E  organ: each key plays the chord on its own note: the key's own chord if it belongs, else diminished (but the flat seventh, B flat in C, is major)
 *   a second key        pressed together with a chord key: one up flips major/minor, two up a seventh, three up a
 *                       major seventh, four up sus4. Holding a chord and adding the next key up also flips it
 *   top half, F up       strum plate: the notes of the current chord, climbing
 *   Tap Shift twice to lock the Shift page on; twice more to leave it.
 *   blue: strum sound (push: key; Shift: tone)   green: how long the strings ring (push: first half of the turn vibrato, second half tremolo)
 *   white: rhythm pattern   orange: level (push: balance, chords against strum)
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "../../op1_plugin.h"
#include "../../screens/stroke_font.h"
#include "art.h"
#include "face.h"
#include "notes.h"
#include "rhythm.h"
static volatile int drummer = -1;                   /* the chord voice that keeps the rhythm */

#define CHORD_LO 53                                /* MIDI notes of the chord keys: low F .. E; the rest strum */
#define CHORD_HI 64
enum { R_NEW, R_CHORD, R_FLIP, R_STRUM };
enum { Q_DIM, Q_MAJ, Q_MIN, Q_7, Q_MIN7, Q_DIM7, Q_MAJ7, Q_SUS4 };
/* what a second key does, by how many keys above the chord key it is */
enum { X_NONE, X_FLIP, X_SEVENTH, X_MAJ7, X_SUS4 };
#define TOGETHER 55                                /* blocks: two keys within about 80 ms count as one press */

static volatile uint8_t role[OP1_VOICES], down[OP1_VOICES];
static volatile uint8_t chord_root = 0, chord_type = Q_MAJ;            /* root: pitch class, 0 = C */
static volatile uint8_t vnote[OP1_VOICES], age[OP1_VOICES];           /* each key: its note, blocks held */
static volatile uint8_t degree = 0, extra = 0, key_no = 0;           /* degree: note of the chosen chord; key 0..11 major, 12..23 minor */
/* a string still ringing when its voice is wanted for something else carries on in the second half of these: slot
 * OP1_VOICES + i is the tail that voice i took over, added to whatever the voice plays next */
#define SLOTS (2 * OP1_VOICES)
static uint32_t ph[SLOTS][5], vib_ph[SLOTS];
static uint8_t was_string[OP1_VOICES];
static uint8_t was_chord[OP1_VOICES], kept[OP1_VOICES];    /* a held chord whose voice a string has taken */
static int32_t heard[OP1_VOICES];                  /* the OP-1's own envelope on each voice when it last played */
static int32_t env[SLOTS], attack[SLOTS], lp[OP1_VOICES];
static uint32_t str_inc[SLOTS];
static uint8_t str_no[SLOTS];
static volatile int16_t twang[12];                 /* how hard each string is ringing, for the screen */
static volatile uint8_t calls, seen[OP1_VOICES];

/* semitones above the root, in Q_ order */
static const uint8_t shape[8][4] = { { 0,3,6,255 }, { 0,4,7,255 }, { 0,3,7,255 },
    { 0,4,7,10 }, { 0,3,7,10 }, { 0,3,6,9 }, { 0,4,7,11 }, { 0,5,7,255 } };
static const uint8_t step_of[2][7] = { { 0,2,4,5,7,9,11 }, { 0,2,3,5,7,8,10 } };
static const uint8_t triad[2][7]   = { { Q_MAJ,Q_MIN,Q_MIN,Q_MAJ,Q_MAJ,Q_MIN,Q_DIM },
                                       { Q_MIN,Q_DIM,Q_MAJ,Q_MIN,Q_MIN,Q_MAJ,Q_MAJ } };

static int in_key(int key, int pc)                  /* place of a note in the key's scale, or -1 */
{
    const int rel = (pc + 12 - key % 12) % 12;
    for (int d = 0; d < 7; d++) if (step_of[key >= 12][d] == rel) return d;
    return -1;
}

/* one chord from outside the key: the major on the flat seventh (B flat in C), as pop and rock use it */
static int borrowed(int key, int pc) { return key < 12 && (pc + 12 - key) % 12 == 10; }
static int has_chord(int key, int pc) { return in_key(key, pc) >= 0 || borrowed(key, pc); }

static void chord_of(int key, int pc, int flip_it, int *root, int *type)
{
    const int d = in_key(key, pc);
    int q = d >= 0 ? triad[key >= 12][d] : (borrowed(key, pc) ? Q_MAJ : Q_DIM);
    if (flip_it) q = q == Q_MIN ? Q_MAJ : Q_MIN;
    *root = pc; *type = q;
}

static void set_chord(void)
{
    int root, type;
    chord_of(key_no, degree, extra == X_FLIP, &root, &type);
    if (extra == X_SEVENTH) type = type == Q_MIN ? Q_MIN7 : (type == Q_DIM ? Q_DIM7 : Q_7);
    if (extra == X_MAJ7) type = Q_MAJ7;
    if (extra == X_SUS4) type = Q_SUS4;
    chord_root = (uint8_t)root; chord_type = (uint8_t)type;
}

/* tremolo: one slow wave (about 6 Hz) shared by all voices, so they pulse together */
static uint32_t trem_ph;
static uint16_t trem_done;

static void tremolo(int i, int16_t *out, int32_t depth)
{
    const int16_t *tab = op1_sin_tab();
    if (trem_done & (1 << i)) { trem_ph += 37400000u; trem_done = 0; }        /* this voice again: a new block */
    trem_done |= (uint16_t)(1 << i);
    if (depth <= 0) return;
    const int32_t a = 32767 - ((((op1_sin_q(tab, (int32_t)(trem_ph >> 19)) + 32767) >> 1) * depth) >> 15);
    const int32_t b = 32767 - ((((op1_sin_q(tab, (int32_t)((trem_ph + 37400000u) >> 19)) + 32767) >> 1) * depth) >> 15);
    for (int n = 0; n < OP1_BLOCK; n++)                                       /* glide across the block */
        out[n] = (int16_t)((out[n] * (a + (((b - a) * n) >> 7))) >> 15);
}

static uint32_t note_inc(int midi) { return top_inc[midi % 12] >> (9 - midi / 12); }

static int note_of(uint32_t inc)                    /* the MIDI note nearest to a phase step */
{
    int oct = 0;
    while (inc < top_inc[0] - (top_inc[0] >> 5) && oct < 9) { inc <<= 1; oct++; }
    while (inc > top_inc[11] + (top_inc[11] >> 5) && oct > -1) { inc >>= 1; oct--; }   /* octave keys right up */
    int k = 0;
    while (k < 11 && inc > (top_inc[k] >> 1) + (top_inc[k + 1] >> 1)) k++;
    return 108 + k - 12 * oct;
}

/* the keyboard's octave shift: notes arrive as key + 53 + 12 * octave. The addresses are the core's own
 * (kennel/kn_keys.c: SLOT and OCT) */
#ifndef GC_OCTAVE
#define GC_OCTAVE (((const volatile int *)0x01DFE4E0)[*(volatile int *)0xFF8016D4 & 7])
#endif

/* the note as it would be with no octave shift, so low F is always 53. Something off the keyboard (MIDI, a
 * sequencer in another octave) is folded back onto its 24 keys */
static int key_note(int midi)
{
    const int oct = GC_OCTAVE;
    int k = midi - CHORD_LO - (oct >= -4 && oct <= 4 ? 12 * oct : 0);
    while (k < 0) k += 12;
    while (k > 23) k -= 12;
    return CHORD_LO + k;
}

/* which keys are down, straight from the core's table (one byte per key, 0 = low F), so the chord does not
 * depend on the voice's pitch having caught up with the key */
#ifndef GC_KEY_DOWN
#define GC_KEY_DOWN(k) (((const volatile uint8_t *)0x01AAD488)[k])
#endif

static uint32_t keys_down(void)
{
    uint32_t m = 0;
    for (int k = 0; k < 24; k++) if (GC_KEY_DOWN(k)) m |= 1u << k;
    return m;
}

/* the keys down that no other sounding voice is playing */
static uint32_t unclaimed(int i)
{
    uint32_t m = keys_down();
    for (int j = 0; j < OP1_VOICES; j++)
        if (j != i && down[j] && role[j] != R_NEW && vnote[j] >= CHORD_LO && vnote[j] < CHORD_LO + 24)
            m &= ~(1u << (vnote[j] - CHORD_LO));
    return m;
}

/* the key behind a new voice: the unclaimed one nearest to its pitch, or the pitch alone (MIDI, sequencer) */
static int which_key(int i, int guess)
{
    const uint32_t m = unclaimed(i);
    int best = guess, far = 99;
    for (int k = 0; k < 24; k++) if (m & (1u << k)) {
        const int d = CHORD_LO + k > guess ? CHORD_LO + k - guess : guess - CHORD_LO - k;
        if (d < far) { far = d; best = CHORD_LO + k; }
    }
    return best;
}

/* Shift + turn white: drums against chords, -10 (drums only) .. +10 (chords only). All the preset words are taken, so
 * this is not saved with the sound */
static volatile int8_t drum_bal = 0;
static volatile int16_t shift_hold = -1;            /* the pattern word, kept while Shift + white is in use */
#ifndef GC_SHIFT
#define GC_SHIFT (*(volatile uint8_t *)0x01DD7F78)
#define GC_SLOT ((volatile int *)0xFF8016D4)
#define GC_PATCH_KNOBS(slot, w) (((void (*)(void *, const int16_t *))0x01A00D14)((void *)(0x01DDD7E8 + (slot) * 0x38), (w)))
#endif

static int8_t shift_slot = 0;

static volatile uint8_t locked = 0;                 /* the Shift page held on without Shift */
static int shift_on(void) { return GC_SHIFT || locked; }

/* two quick taps of Shift hold its page on; two more let it go. Called from the screen */
static void shift_lock(void)
{
    static uint8_t was;
    static int down_for, since = 100;
    const int now = GC_SHIFT != 0;
    if (now) {
        if (!was) down_for = 0;
        if (down_for < 100) down_for++;
    } else {
        if (was) {                                              /* let go: was it a tap? */
            if (down_for <= 10) {
                if (since <= 24) { locked ^= 1; since = 100; } else since = 0;
            } else since = 100;
        } else if (since < 100) since++;
    }
    was = (uint8_t)now;
}

/* called from the screen. The core has already moved the pattern word by a step: count it and put it back */
static void shift_white(void)
{
    const int slot = *GC_SLOT & 7;
    int16_t *w = (int16_t *)op1_synth_knobs(slot);
    if (shift_hold >= 0 && slot != shift_slot) shift_hold = -1;       /* another sound picked: leave it be */
    if (!shift_on()) {
        if (shift_hold >= 0) { w[2] = shift_hold; shift_hold = -1; GC_PATCH_KNOBS(slot, w); }
        return;
    }
    if (shift_hold < 0) {
        int at = (w[2] * PATTERNS) >> 15;
        if (at == PATTERNS - 1) at = PATTERNS - 2;                       /* either end of the list: step in one, so a turn either way shows */
        if (at == 0) at = 1;
        const int was = w[2];
        w[2] = (int16_t)(((2 * at + 1) * 32768) / (2 * PATTERNS));
        shift_hold = (int16_t)was;
        shift_slot = (int8_t)slot;
        return;
    }
    int at = (shift_hold * PATTERNS) >> 15;
    if (at == PATTERNS - 1) at = PATTERNS - 2;
    if (at == 0) at = 1;
    const int move = ((w[2] * PATTERNS) >> 15) - at;
    if (!move) return;
    int b = drum_bal + move;
    drum_bal = (int8_t)(b < -10 ? -10 : (b > 10 ? 10 : b));
    w[2] = (int16_t)(((2 * at + 1) * 32768) / (2 * PATTERNS));
    GC_PATCH_KNOBS(slot, w);
}

/* Shift + turn blue: the strum's sound. Green: the bass. Orange: chords off (left) or on. The chord keys still pick the
 * chord and keep the drums going. Each knob may be on either of its pages, so its word is kept and put back. None of
 * these is saved with the sound */
#define SOUNDS 14
static volatile uint8_t chords_off = 0, strum_sound = 0;
static volatile int8_t tone_turn = 5;              /* Shift + turn blue: 0 dull .. 10 bright */
/* blue's word picks the strum's sound */
static int sound_of(int32_t word) { const int v = word > 0 ? (word * SOUNDS) >> 15 : 0; return v < SOUNDS ? v : SOUNDS - 1; }
static volatile int8_t bass_turn = 0;              /* -5 (off) .. +5; 0 = as it comes */
static volatile uint8_t bass_low = 0;              /* Shift + push green: the bass an octave down */
static uint8_t green_page = 0;                     /* green's page as it was before any Shift push */
static volatile int32_t held[8];                   /* word + 1 while Shift is held, 0 = not held */
static int16_t base_of_word[8];
static int8_t held_slot = 0;
static const uint8_t shift_knob[3] = { 0, 1, 3 };
static uint8_t held_at[3] = { 0, 1, 3 };           /* the word each of those knobs is holding */

#define WORD(params, i) (held[i] ? held[i] - 1 : (params)[i])

static void shift_step(int k, int way)
{
    if (k == 0) { const int v = tone_turn + way; if (v >= 0 && v <= 10) tone_turn = (int8_t)v; }
    else if (k == 1) { const int v = bass_turn + way; if (v >= -5 && v <= 5) bass_turn = (int8_t)v; }
    else chords_off = way < 0;
}

/* a push of green with Shift held switches the bass octave, and green stays on the page it was on */
static void shift_push(void)
{
    if (op1_eng_page[1] == green_page) return;
    if (shift_on()) { bass_low ^= 1; op1_eng_page[1] = green_page; }
    else green_page = op1_eng_page[1];
}

static void shift_others(void)
{
    const int slot = *GC_SLOT & 7;
    int16_t *w = (int16_t *)op1_synth_knobs(slot);
    for (int j = 0; j < 3; j++) {
        const int k = shift_knob[j], i = op1_eng_page[k] ? (k == 3 ? 7 : 5 + k) : k;
        const int steps = i == 0 ? SOUNDS : (i == 5 ? 24 : (i == 7 ? 21 : 0));    /* STRUM, KEY and BALANCE turn in steps */
        int h = held_at[j];
        if (held[h] && slot != held_slot) held[h] = 0;
        if (held[h] && (!shift_on() || i != h)) {                     /* let go, or the page flipped: put it back */
            w[h] = (int16_t)(held[h] - 1); held[h] = 0; GC_PATCH_KNOBS(slot, w);
        }
        if (!shift_on()) continue;
        if (!held[i]) {                             /* step in from the ends, so a turn either way shows */
            const int v = w[i];
            int base;
            if (!steps) base = v < 4000 ? 4000 : (v > 28000 ? 28000 : v);
            else {
                int at = v > 0 ? (v * steps) >> 15 : (i == 7 ? 10 : 0);
                at = at < 1 ? 1 : (at > steps - 2 ? steps - 2 : at);
                base = ((2 * at + 1) * 32768) / (2 * steps);
            }
            held_at[j] = (uint8_t)i; held_slot = (int8_t)slot; base_of_word[i] = (int16_t)base;
            held[i] = v + 1;
            w[i] = (int16_t)base;
            continue;
        }
        if (w[i] == base_of_word[i]) continue;
        shift_step(k, w[i] > base_of_word[i] ? 1 : -1);
        w[i] = base_of_word[i];
        GC_PATCH_KNOBS(slot, w);
    }
}

static void shift_leave(void)
{
    const int slot = *GC_SLOT & 7;
    if (!locked) return;
    int other = -1;
    if (shift_hold >= 0 && slot != shift_slot) other = shift_slot;
    for (int j = 0; j < 3; j++) if (held[held_at[j]] && slot != held_slot) other = held_slot;
    if (other < 0) return;
    int16_t *w = (int16_t *)op1_synth_knobs(other);
    if (shift_hold >= 0) { w[2] = shift_hold; shift_hold = -1; }
    for (int j = 0; j < 3; j++) { const int h = held_at[j]; if (held[h]) { w[h] = (int16_t)(held[h] - 1); held[h] = 0; } }
    GC_PATCH_KNOBS(other, w);
    locked = 0;
}

/* push orange: chords against strum, -10 (chords only) .. +10 (strum only); an unset word is even */
static int balance_of(int32_t word) { return word > 0 ? ((word * 21) >> 15) - 10 : 0; }
/* the two levels, Q15. EVEN has the strum at a fifth of the chords. Towards C the strum fades to nothing; towards S it
 * comes up to full over the first five steps, then the chords fade to nothing over the last five */
static int32_t chord_mix(int bal) { return bal <= 5 ? 32767 : (10 - bal) * 6553; }
static int32_t strum_mix(int bal) { return bal <= 0 ? (10 + bal) * 655 : (bal < 5 ? 6550 + bal * 5243 : 32767); }

/* letting a second key go puts the chord back. A short wait first, so that lifting both hands at once does not
 * flick back to the plain chord as it dies away */
#define LIFT 40                                    /* blocks, about 60 ms */
static uint8_t lifted[OP1_VOICES];

static int second_key(int base, int above)          /* is the key this far above the chord's key still down? */
{
    const int note = vnote[base] + above;
    for (int j = 0; j < OP1_VOICES; j++) if (j != base && role[j] == R_FLIP && down[j] && vnote[j] == note) return 1;
    return 0;
}

static void put_back(int i)
{
    const int now = extra;
    if (now == X_NONE || degree != vnote[i] % 12) { lifted[i] = 0; return; }
    const int at = vnote[i] - CHORD_LO + now;
    if (second_key(i, now) || (at >= 0 && at < 24 && GC_KEY_DOWN(at))) { lifted[i] = 0; return; }   /* its voice may
                                                                              * have gone to a string: ask the key too */
    if (++lifted[i] < LIFT) return;
    lifted[i] = 0;
    extra = X_NONE;
    for (int above = X_SUS4; above >= X_FLIP; above--)      /* another second key still held keeps its say */
        if (second_key(i, above)) { extra = (uint8_t)above; break; }
    set_chord();
}

static void gc_note_on(void *self, const int16_t *params)
{
    (void)params;
    const int i = op1_voice_index(self);
    if (role[i] == R_STRUM) was_string[i] = 1;
    if (role[i] == R_CHORD && GC_KEY_DOWN(vnote[i] - CHORD_LO)) was_chord[i] = 1;
    role[i] = R_NEW; down[i] = 1;
}

static void gc_note_off(void *self) { down[op1_voice_index(self)] = 0; }

/* voice i is a second key: it changes the chord of the key below and makes no sound of its own */
static void modify(int i, int lower, int above)
{
    role[i] = R_FLIP;
    degree = (uint8_t)(vnote[lower] % 12); extra = (uint8_t)above;
    set_chord();
}

/* the chord key this one is a second key for, or -1. Pressed together, up to four keys above counts. A chord can
 * also be held and then flipped with the next key up, where that key has no chord of its own */
static int base_of(int midi)
{
    for (int above = X_FLIP; above <= X_SUS4; above++) {
        const int note = midi - above;
        if (note < CHORD_LO || note > CHORD_HI) continue;
        for (int j = 0; j < OP1_VOICES; j++) {
            if (role[j] != R_CHORD || !down[j] || vnote[j] != note) continue;
            if (age[j] < TOGETHER) return j;
            if (above == X_FLIP && midi <= CHORD_HI && has_chord(key_no, note % 12) && !has_chord(key_no, midi % 12))
                return j;
        }
    }
    return -1;
}

/* the strings climb through the notes of the chord that is chosen now */
static uint32_t string_inc(int k)
{
    const int n = shape[chord_type][3] == 255 ? 3 : 4;
    return note_inc(60 + chord_root + shape[chord_type][k % n] + 12 * (k / n));
}

/* first block of a note: work out which button or string it is */
/* against clicks: what each voice last put out (faded away if the voice is restarted or taken over), the chord a voice
 * holds on to while it fades, and levels that move over a few milliseconds instead of jumping */
static int32_t dc[OP1_VOICES], was[OP1_VOICES], stabs[OP1_VOICES], deep_g[OP1_VOICES], fourth[OP1_VOICES];
static uint8_t vroot[OP1_VOICES], vtype[OP1_VOICES];
static int32_t drum_fade;                          /* 0 .. 1024 */

static void start(int i, int midi)
{
    if (was_chord[i] && midi > CHORD_HI) {          /* a string has taken a held chord's voice: the voice plays both */
        const int t = OP1_VOICES + i, k = (midi - (CHORD_HI + 1)) % 12;
        ph[t][0] = ph[t][1] = 0; env[t] = 32767; attack[t] = 0; vib_ph[t] = 0;
        str_no[t] = (uint8_t)k; str_inc[t] = string_inc(k);
        was_chord[i] = was_string[i] = 0;
        kept[i] = 1; role[i] = R_CHORD;
        return;
    }
    was_chord[i] = 0; kept[i] = 0;
    dc[i] = was[i];
    if (was_string[i] && env[i] > 200 && heard[i] > 0) {                /* hand the ringing string on, mid-wave, so nothing changes */
        const int t = OP1_VOICES + i;
        ph[t][0] = ph[i][0]; ph[t][1] = ph[i][1]; vib_ph[t] = vib_ph[i];
        env[t] = env[i]; attack[t] = attack[i]; str_inc[t] = str_inc[i]; str_no[t] = str_no[i];
        dc[i] = 0;
    }
    if (!heard[i]) dc[i] = 0;                          /* it had faded right out: nothing to let down */
    was_string[i] = 0;
    stabs[i] = 0; deep_g[i] = 0;
    for (int k = 0; k < 5; k++) ph[i][k] = 0;
    env[i] = 32767; attack[i] = 0; lp[i] = 0; vib_ph[i] = 0;
    vnote[i] = (uint8_t)midi; age[i] = 0;
    const int base = base_of(midi);
    if (base >= 0) { modify(i, base, midi - vnote[base]); return; }
    if (midi > CHORD_HI) {                          /* strum plate */
        const int k = midi - (CHORD_HI + 1);
        str_inc[i] = string_inc(k);
        str_no[i] = (uint8_t)k;
        role[i] = R_STRUM;
        return;
    }
    degree = (uint8_t)(midi % 12); extra = X_NONE; role[i] = R_CHORD;
    int alone = 1;                                  /* a chord after letting go starts the bar again */
    for (int j = 0; j < OP1_VOICES; j++) if (j != i && role[j] == R_CHORD && down[j]) alone = 0;
    if (alone) rhythm_restart();
    drummer = i;
    set_chord();
    for (int above = X_SUS4; above >= X_FLIP; above--)     /* pressed together, the upper key may have been seen first */
        for (int j = 0; j < OP1_VOICES; j++)
            if (j != i && (role[j] == R_CHORD || role[j] == R_STRUM) && down[j] && age[j] < TOGETHER && vnote[j] == midi + above) {
                modify(j, i, above);
                env[j] = 0;
            }
}

/* The OP-1 halves the voice rate on its way out, so the strings and chords are worked out at half of it and filled in
 * here: half the work. prev carries the last sample over to the next block */
#define HALF (OP1_BLOCK / 2)
static int16_t prev_s[SLOTS], prev_c[OP1_VOICES];
static void fill_in(int16_t *out, int16_t *prev)
{
    const int16_t last = out[HALF - 1];
    for (int n = HALF - 1; n >= 0; n--) {
        const int32_t cur = out[n], before = n ? out[n - 1] : *prev;
        out[2 * n + 1] = (int16_t)cur;
        out[2 * n] = (int16_t)((cur + before) >> 1);
    }
    *prev = last;
}

/* one ringing string: a block of it, and its slow dying away */
static void string_run(int k, int16_t *out, int32_t tone, int32_t ring, int32_t strum_gain, int32_t wob)
{
    const int16_t *tab = op1_sin_tab();
    if (env[k] < 40) {                                        /* died away: cost nothing */
        for (int n = 0; n < OP1_BLOCK; n++) out[n] = 0;
        prev_s[k] = 0; twang[str_no[k]] = 0; env[k] = 0;
        return;
    }
    str_inc[k] = string_inc(str_no[k]);       /* as on a real one, ringing strings move to a new chord */
    uint32_t d = str_inc[k]; d += (uint32_t)((int32_t)(d >> 15) * wob);
    const int32_t a3 = tone / 3, a5 = ((tone * tone) >> 15) / 5, a7 = ((tone * tone) >> 15) / 7;
    const uint32_t top = 876000000u;                        /* leave out overtones above 18 kHz */
    const int32_t g3 = d < top / 3 ? a3 : 0, g5 = d < top / 5 ? a5 : 0, g7 = d < top / 7 ? a7 : 0;
    const int voice = strum_sound;
    const uint32_t d2 = (d >> 12) * 11289u;                 /* the bell's clang, 2.756 times up */
    const int32_t e = env[k], e2 = (e * e) >> 15;           /* overtones that die before the note does */
    const int32_t br = (e2 * (8192 + ((tone * 3) >> 2))) >> 15;
    const int32_t clang = d2 < top ? 4000 + (br >> 1) : 0;
    const int32_t e4 = (e2 * e2) >> 15, e8 = (e4 * e4) >> 15;      /* shorter and shorter ticks */
    const uint32_t d3 = voice == 12 ? d + d + (d >> 9) : d;          /* GLASS: an octave up, slightly out */
    const int32_t am = 24000 + (op1_sin_q(tab, (int32_t)(vib_ph[k] >> 19)) >> 2);      /* VIBES: the motor */
    const uint32_t step = voice == 13 ? d + (d >> 15) * (uint32_t)(e8 * 2)               /* LASER: falls on to its note */
                        : voice == 9 ? d + (uint32_t)((int32_t)(d >> 15) * (op1_sin_q(tab, (int32_t)(vib_ph[k] >> 19)) >> 8))
                        : d;
    const int slow = voice == 9 ? 3 : 0;                             /* FLUTE: breathed, not struck */
    for (int n = 0; n < HALF; n++) {
        ph[k][0] += step * 2u;
        const uint32_t p = ph[k][0];
        const int32_t at = (int32_t)(p >> 19);
/* an overtone m times up, left out where it would fold back */
#define H(m) (d < top / (m) ? op1_sin_q(tab, (int32_t)((p * (m)) >> 19)) : 0)
        int32_t s;
        switch (voice) {
        case 0:                                              /* HARP: a rounded square */
            s = op1_sin_q(tab, at);
            s += (op1_sin_q(tab, (int32_t)((p * 3u) >> 19)) * g3) >> 15;
            s += (op1_sin_q(tab, (int32_t)((p * 5u) >> 19)) * g5) >> 15;
            s += (op1_sin_q(tab, (int32_t)((p * 7u) >> 19)) * g7) >> 15;
            break;
        case 1:                                              /* BELLS: a pure note and one that does not fit it */
            ph[k][1] += d2 * 2u;
            s = ((op1_sin_q(tab, at) * 24000) >> 15) + ((op1_sin_q(tab, (int32_t)(ph[k][1] >> 19)) * clang) >> 15);
            break;
        case 2:                                              /* MUSIC BOX: an octave up, with a tick on top */
            s = H(2u) + ((H(8u) * (br >> 1)) >> 15);
            break;
        case 3:                                              /* PLUCK: all the overtones, gone quickly */
            s = op1_sin_q(tab, at) + ((H(2u) * br) >> 16) + ((H(3u) * (br / 3)) >> 15) + ((H(4u) * (br >> 2)) >> 15);
            break;
        case 4:                                              /* SITAR: bent out of shape, buzzing */
            s = op1_sin_q(tab, at + (((H(3u) + H(2u)) * (6000 + (br >> 1))) >> 18));
            break;
        case 5:                                              /* STEEL PAN */
            s = ((op1_sin_q(tab, at + ((H(2u) * br) >> 19)) * 24000) >> 15) + ((H(2u) * br) >> 17) + ((H(3u) * e4) >> 17);
            break;
        case 6:                                              /* VIBES: a bar with a slow shimmer */
            s = ((op1_sin_q(tab, at) + ((H(4u) * br) >> 17)) * am) >> 15;
            break;
        case 7:                                              /* MARIMBA: wood */
            s = op1_sin_q(tab, at) + ((H(4u) * e4) >> 16);
            break;
        case 8:                                              /* BANJO: bright and nasal */
            s = op1_sin_q(tab, at + ((op1_sin_q(tab, at) * br) >> 18)) + ((H(5u) * br) >> 16);
            break;
        case 9:                                              /* FLUTE */
            s = op1_sin_q(tab, at) + (H(2u) >> 3) + (H(3u) >> 5);
            break;
        case 10:                                             /* ORGAN: four drawbars */
            s = ((op1_sin_q(tab, at) + ((H(2u) * 5) >> 3) + (H(3u) >> 2) + ((H(4u) * 3) >> 3)) * 19000) >> 15;
            break;
        case 11:                                             /* 8 BIT: a thin pulse */
            s = p < 0x40000000u ? 18000 : -6000;
            break;
        case 12:                                             /* GLASS */
            ph[k][1] += d3 * 2u;
            s = ((op1_sin_q(tab, at) * 20000) >> 15) + ((op1_sin_q(tab, (int32_t)(ph[k][1] >> 19)) * 13000) >> 15)
              + ((H(5u) * br) >> 17);
            break;
        default:                                             /* LASER */
            s = op1_sin_q(tab, at + ((op1_sin_q(tab, at) * br) >> 19));
            break;
        }
#undef H
        if (attack[k] < 512) attack[k] += slow ? !(n & 1) : 2;    /* 6 ms in: soft, no click */
        s = ((s >> 1) * ((env[k] * attack[k]) >> 9)) >> 15;
        out[n] = loud(((s * strum_gain) >> 16) * 5);            /* +14 dB */
    }
    fill_in(out, &prev_s[k]);
    int sh = 8 + (ring >> 12);                              /* per block: about 0.4 s .. 45 s to die away */
    if (voice == 7 || voice == 8) sh = sh > 9 ? sh - 2 : 7;  /* wood and banjo die sooner, */
    if (voice == 9 || voice == 10) sh += 1;                  /* breath and pipes hang on */
    env[k] -= (env[k] >> sh) + (env[k] > 0);
    if (env[k] < 0) env[k] = 0;
    twang[str_no[k]] = (int16_t)env[k];
}

static void render_voice(void *self, int16_t *out, const int16_t *params)
{
    const int i = op1_voice_index(self);
    const int16_t *tab = op1_sin_tab();
    const int key = (WORD(params, 5) > 0 ? WORD(params, 5) * 24 : 0) >> 15;
    if (key != key_no) { key_no = (uint8_t)key; degree = (uint8_t)(key % 12); extra = X_NONE; set_chord(); }   /* a new key starts on its own chord */
    if (role[i] == R_NEW) start(i, which_key(i, key_note(note_of((uint32_t)OP1_PITCH_INC[0]))));
    else if (role[i] == R_CHORD && down[i] && !GC_KEY_DOWN(vnote[i] - CHORD_LO)) {
        const uint32_t m = unclaimed(i) & 0xFFFu;                 /* mono and legato: the voice moves to a new key */
        for (int k = 0; k < 12; k++) if (m & (1u << k)) { start(i, CHORD_LO + k); break; }
    }
    if (kept[i] && role[i] == R_CHORD) down[i] = GC_KEY_DOWN(vnote[i] - CHORD_LO) ? 1 : 0;   /* its own key says */
    calls++; seen[i] = calls;
    if (age[i] < 255) age[i]++;

    strum_sound = (uint8_t)sound_of(WORD(params, 0));
    const int32_t tone = tone_turn * 3276, ring = WORD(params, 1), rhythm = shift_hold >= 0 ? shift_hold : params[2];
    const int32_t gain = (WORD(params, 3) * op1_voice_vel_gain(self)) >> 15;
    const int bal = balance_of(WORD(params, 7));
    const int dbal = drum_bal;
    int32_t chord_gain = (gain * chord_mix(bal)) >> 15;
    if (dbal < 0) chord_gain = chord_gain * (10 + dbal) / 10;
    if (chords_off) chord_gain = 0;
    const int32_t strum_gain = (gain * strum_mix(bal)) >> 15;
    const int32_t fx = WORD(params, 6) > 0 ? WORD(params, 6) : 0;          /* green push: vibrato, then tremolo */
    const int32_t vib = fx < 16384 ? fx * 2 : 0, trem = fx < 16384 ? 0 : (fx - 16384) * 2;
    vib_ph[i] += 32000000u;                                    /* about 5 Hz */
    const int32_t wob = (op1_sin_q(tab, (int32_t)(vib_ph[i] >> 19)) * vib) >> 20;          /* Q15 pitch offset */

    if (role[i] == R_FLIP) { for (int n = 0; n < OP1_BLOCK; n++) out[n] = 0; return; }

    if (role[i] == R_STRUM) {
        string_run(i, out, tone, ring, strum_gain, wob);
        tremolo(i, out, trem);
        return;
    }

    if (down[i]) put_back(i);
    /* the chord: a soft organ of near-square waves; follows the type buttons while held */
    if (down[i]) { vroot[i] = chord_root; vtype[i] = chord_type; }    /* a chord let go fades as it was */
    const uint8_t *iv = shape[vtype[i]];
    const int root = 53 + (vroot[i] + 12 - 5) % 12;                 /* F3 .. E4 */
    const int pat = (rhythm * PATTERNS) >> 15;                              /* 0 = off */
    const int leads = drummer == i || drummer < 0 || role[drummer] != R_CHORD || (down[i] && !down[drummer]);
    if (leads) drummer = i;
    if (pat && leads) {
        op1_beat_t bc;
        op1_beat_clock(&bc);
        rhythm_clock(&pattern[pat - 1], bc.len > 0 ? bc.len : 22050 << 14);
    }
    uint32_t d[5];
    const int32_t want4 = iv[3] != 255 ? 1024 : 0;              /* the fourth note fades in and out */
    for (int k = 0; k < 3; k++) d[k] = note_inc(root + iv[k]);
    d[3] = note_inc(root + (want4 ? iv[3] : 12));
    int notes = want4 || fourth[i] ? 4 : 3;
    const int deeper = bass_low;
    d[4] = note_inc(root - (deeper ? 24 : 12) + (pat && bass_tune != R_ ? bass_tune : (bass_fifth ? iv[2] : 0)));                   /* bass */
    const int32_t odd = 3000 + (tone >> 1);
    const int32_t cut = 6000 + (tone >> 1) + (tone >> 2);                   /* one-pole low-pass */
    const int32_t level = pat ? 7000 + chop_env : 32767;                   /* steady organ, or stabs */
    /* the bass is its own instrument: it follows LEVEL and its own knob, not the chords. With no rhythm it only holds a
     * note once turned up past the middle */
    const int bass = 5 + bass_turn;
    const int32_t low_env = !leads ? 0 : (pat ? bass_env : (bass > 5 ? (bass - 5) * 4000 : 0));
    const int32_t cut2 = 2 * cut - ((cut * cut) >> 15);                   /* the same filter at half the rate */
    const int quiet = !down[i] && attack[i] == 0;            /* let go and faded: nothing to work out */
    if (quiet) { for (int n = 0; n < OP1_BLOCK; n++) out[n] = 0; lp[i] = 0; prev_c[i] = 0; }
    else for (int n = 0; n < HALF; n++) {
        int32_t s = 0;
        if (fourth[i] < want4) fourth[i] += 2; else if (fourth[i] > want4) fourth[i] -= 2;
        for (int k = 0; k < notes; k++) {
            ph[i][k] += d[k] * 2u;
            const uint32_t p = ph[i][k];
            const int32_t one = (op1_sin_q(tab, (int32_t)(p >> 19))
                  + (((op1_sin_q(tab, (int32_t)((p * 3u) >> 19)) / 3 + op1_sin_q(tab, (int32_t)((p * 5u) >> 19)) / 5) * odd) >> 15)) >> 3;
            s += k == 3 ? (one * fourth[i]) >> 10 : one;
        }
        lp[i] += ((s - lp[i]) * cut2) >> 15;
        ph[i][4] += d[4] * 2u;
        int32_t low = op1_sin_q(tab, (int32_t)(ph[i][4] >> 19));
        if (deeper) low = (low * 27000 + op1_sin_q(tab, (int32_t)((ph[i][4] * 2u) >> 19)) * 9000) >> 15;   /* a little of the
                                                                   * octave above, so small speakers still hear it */
        if (down[i]) { if (attack[i] < 1024) attack[i] += 2; }  /* on and off with the key, 12 ms each way, */
        else if (attack[i] > 0) attack[i] -= 2;               /* whatever the release on T2 says */
        stabs[i] += (level * 256 - stabs[i]) >> 7;                           /* about 3 ms */
        deep_g[i] += ((low_env * bass / 5) * 128 - deep_g[i]) >> 7;
        const int32_t chords = ((lp[i] * (stabs[i] >> 8)) >> 15) * attack[i] >> 10;
        const int32_t deep = ((low * (deep_g[i] >> 7)) >> 16) * attack[i] >> 10;
        out[n] = loud(((chords * chord_gain + deep * gain) >> 16) * 5);
    }
    if (!quiet) fill_in(out, &prev_c[i]);
    if (pat && leads) {                                         /* the drums fade when the last chord key goes */
        int any = 0;
        for (int j = 0; j < OP1_VOICES; j++) if (role[j] == R_CHORD && down[j]) any = 1;
        if (any) drum_fade = 1024; else drum_fade -= drum_fade > 128 ? 128 : drum_fade;
        if (drum_fade) drums(out, ((dbal > 0 ? gain * (10 - dbal) / 10 : gain) * drum_fade) >> 10);
    }                       /* vibrato and tremolo are for the strum only */
}

static void gc_render(void *self, int16_t *out, const int16_t *params)
{
    const int i = op1_voice_index(self);
    render_voice(self, out, params);
    const int t = OP1_VOICES + i;
    heard[i] = OP1_VOICE_ENV[OP1_BLOCK - 1] > 0 ? OP1_VOICE_ENV[OP1_BLOCK - 1] : 0;
    if (!down[i] && !heard[i]) env[t] = 0;      /* let go and faded out: nothing left to bring back later */
    if (env[t] > 0) {
        static int16_t tail[OP1_BLOCK];
        const int32_t gain = (WORD(params, 3) * op1_voice_vel_gain(self)) >> 15;
        string_run(t, tail, tone_turn * 3276, WORD(params, 1), (gain * strum_mix(balance_of(WORD(params, 7)))) >> 15, 0);
        const int32_t fx = WORD(params, 6) > 0 ? WORD(params, 6) : 0;
        tremolo(t, tail, fx < 16384 ? 0 : (fx - 16384) * 2);
        for (int n = 0; n < OP1_BLOCK; n++) out[n] = op1_sat16(out[n] + tail[n]);
        if (env[t] < 40) env[t] = 0;
    }
    if (dc[i]) {                                  /* what was sounding before a restart: let it down gently */
        int32_t v = dc[i];
        for (int n = 0; n < OP1_BLOCK; n++) {
            out[n] = op1_sat16(out[n] + v);
            v -= v / 128 + (v > 0) - (v < 0);
        }
        dc[i] = v;
    }
    was[i] = out[OP1_BLOCK - 1];
}

const op1_engine_t ENGINE_zenchord = { gc_note_on, gc_render, gc_note_off,
    { OP1_PRESS_PAGE_STEPS(24), OP1_PRESS_PAGE, 0, OP1_PRESS_PAGE_STEPS(21) } };

extern const op1_engine_t ENGINE_zenchord;
/* ---- screen: a chilled face, floating inside spreading rings ---- */
static void ui_init(void *scr) { (void)scr; op1_engine_knob_steps(&ENGINE_zenchord, 0, SOUNDS); op1_engine_knob_steps(&ENGINE_zenchord, 2, PATTERNS); }

static void flat_sign(void *r, int32_t x, int32_t y, int size, const uint8_t *c)      /* a small "b" */
{
    const int32_t u = OP1_Q10(size);
    sf_line(r, x, y, x, y + 6 * u, 400 + 300 * size, c);
    sf_line(r, x, y + 3 * u, x + 2 * u, y + 4 * u, 400 + 300 * size, c);
    sf_line(r, x + 2 * u, y + 4 * u, x, y + 6 * u, 400 + 300 * size, c);
}

static const char letter[12] = { 'C', 'D', 'D', 'E', 'E', 'F', 'F', 'G', 'A', 'A', 'B', 'B' };
static const uint8_t mark[12] = { 0, 1, 0, 1, 0, 0, 2, 0, 1, 0, 1, 0 };     /* 1 flat, 2 sharp */
static const char *const quality[8] = { "DIM", "", "M", "7", "M7", "DIM7", "MAJ7", "SUS4" };

static int chord_name(void *r, int show, int x, int y, int size, int pc, int type, int32_t w, const uint8_t *c)
{
    const char head[3] = { letter[pc], mark[pc] == 2 ? '#' : 0, 0 };
    int at = x;
    if (show) sf_text(r, OP1_Q10(at), OP1_Q10(y), OP1_Q10(size), head, w, c);
    at += 6 * size * (mark[pc] == 2 ? 2 : 1);
    if (mark[pc] == 1) { if (show) flat_sign(r, OP1_Q10(at), OP1_Q10(y), size, c); at += 4 * size; }
    int n = 0;
    while (quality[type][n]) n++;
    if (n) {
        if (show) sf_text(r, OP1_Q10(at), OP1_Q10(y), OP1_Q10(size), quality[type], w, c);
        at += 6 * size * n;
    }
    return at - x;
}

/* a slowly turning rainbow: at in 8192 per trip round, dim in Q15 */
static void rainbow(uint8_t out[4], int32_t at, int32_t dim)
{
    for (int k = 0; k < 3; k++) {
        const int32_t v = 140 + ((ui_sin(at + k * 2731) * 115) >> 15);
        out[k] = (uint8_t)((v * dim) >> 15);
    }
    out[3] = 255;
}

static void ui_update(void *scr, int dt)
{
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    static uint32_t t, idle;
    static uint8_t last_calls;
    t++;
    const int sounding = calls != last_calls;
    last_calls = calls;
    idle += 17000000u;                                              /* a slow float, up and down */
    int16_t k[4];
    const int slot = OP1_SCREEN_SLOT;
    op1_synth_knobs_live(slot, k);
    shift_lock();
    shift_leave();
    shift_push();
    shift_white();
    shift_others();
    strum_sound = (uint8_t)sound_of(WORD(op1_synth_knobs(*GC_SLOT & 7), 0));
    const int16_t *w = op1_synth_knobs(slot);
    uint8_t c[4];
    const int32_t swell = (32767 - ui_sin((int32_t)((idle >> 19) + 2048u))) >> 1;
    const int cy = 76 - (swell >> 13);                              /* rises 4 px as it breathes in */

    /* what has just happened: a new chord, a string struck, the drums */
    static int16_t before[12];
    static struct { int32_t x, y; int8_t drift; uint8_t life, hue; } spark[14];
    static uint8_t next_spark, was_root, was_type = 255;
    static int32_t burst = 0, burst_hue, peek, open;
    if ((chord_root != was_root || chord_type != was_type) && was_type != 255) { burst = 32767; burst_hue = chord_root * 683; }
    was_root = chord_root; was_type = chord_type;
    int32_t ringing = 0;
    for (int s = 0; s < 12; s++) {
        const int32_t a = twang[s];
        if (a > before[s] + 6000) {                               /* plucked: a spark floats up from it */
            const int n = next_spark++ % 14;
            spark[n].x = OP1_Q10(105 + 10 * s); spark[n].y = OP1_Q10(118); spark[n].life = 40;
            spark[n].hue = (uint8_t)s; spark[n].drift = (int8_t)(s - 6);
            peek += 260;
        }
        before[s] = (int16_t)(a - (a >> 4));
        ringing += a >> 2;
    }
    if (ringing > 32767) ringing = 32767;
    peek -= 24; peek = peek < 0 ? 0 : (peek > 1024 ? 1024 : peek);      /* a fast strum gets a look */
    open += ((sounding ? 14000 + (ringing >> 1) + (bass_env >> 2) : ringing >> 1) - open) >> 3;
    const int drums = sounding && (bass_env > 200 || s_e > 200 || h_e > 200);
    const int32_t kick = drums ? k_e : 0, snare = drums ? s_e : 0, hat = drums ? h_e : 0;
    static int32_t sway_to, sway;                                      /* the head tips over on each snare */
    static uint8_t snared;
    if (snare > 14000 && !snared) { sway_to = sway_to > 0 ? -OP1_Q10(3) : OP1_Q10(3); snared = 1; }
    if (snare < 8000) snared = 0;
    if (!drums) sway_to = 0;
    sway += (sway_to - sway) >> 2;

    /* the strum sound colours the face and halo, the rhythm colours the rings and lotus (no rhythm: they cycle) */
    const int rp = ((shift_hold >= 0 ? shift_hold : k[2]) * PATTERNS) >> 15;
    const int32_t sound_hue = strum_sound * 1755 + (ui_sin((int32_t)(t * 60u)) >> 6);      /* a little life in it */
    const int32_t beat_hue = rp ? (rp - 1) * 1575 + 2000 : (int32_t)(t * 24u);

    /* rings drift outwards, petals turning on them; a kick pushes them out */
    for (int ring = 0; ring < 5; ring++) {
        const int rad = 28 + (int)((t / 3u + (uint32_t)ring * 6u) % 30u) + (kick >> 13);
        const int32_t fade = 32767 - (rad - 28) * 800;
        rainbow(c, beat_hue - rad * (rp ? 28 : 110), (fade * (sounding ? 32767 : 18000)) >> 15);
        const int turn = (int)(t * (ring & 1 ? 9u : 8183u));
        const int span = 560 + (ringing >> 6);                         /* the dashes lengthen as strings ring */
        for (int p = 0; p < 8; p++)
            h_arc(r, OP1_Q10(160), OP1_Q10(78), OP1_Q10(rad), OP1_Q10(rad), turn + p * 1024, turn + p * 1024 + span, 4, 900, c);
    }
    /* a new chord: a wave of light goes out from the middle */
    if (burst > 1500) {
        const int rad = 24 + ((32767 - burst) >> 9);
        rainbow(c, burst_hue, burst);
        h_arc(r, OP1_Q10(160), OP1_Q10(78), OP1_Q10(rad * 3 / 2), OP1_Q10(rad), 0, 8192, 32, 1800, c);
        burst -= (burst >> 3) + 200;
    }
    /* stars far off, twinkling in turn; the hi-hat lights them */
    static const uint8_t sky[8][2] = { {92,30}, {228,34}, {88,64}, {233,70}, {96,100}, {224,104}, {120,14}, {204,12} };
    for (int s = 0; s < 8; s++) {
        const int32_t b = ui_sin((int32_t)(t * 130u + (uint32_t)s * 1900u));
        rainbow(c, s * 1100 + (int32_t)(t * 12u), 10000 + (b > 0 ? b >> 1 : 0));
        const int len = hat > 5000 && ((s + (int)(t >> 2)) & 1) ? 5 : (b > 26000 ? 3 : 1);
        sf_line(r, OP1_Q10(sky[s][0] - len), OP1_Q10(sky[s][1]), OP1_Q10(sky[s][0] + len), OP1_Q10(sky[s][1]), 900, c);
        sf_line(r, OP1_Q10(sky[s][0]), OP1_Q10(sky[s][1] - len), OP1_Q10(sky[s][0]), OP1_Q10(sky[s][1] + len), 900, c);
    }
    /* each string struck leaves a ripple of its own colour */
    for (int s = 0; s < 12; s++) {
        const int32_t a = twang[s];
        twang[s] = (int16_t)(a - (a >> 4));
        if (a < 1500) continue;
        const int rad = 2 + ((32767 - a) >> 12);
        rainbow(c, s * 683, a);
        h_arc(r, OP1_Q10(105 + 10 * s), OP1_Q10(122), OP1_Q10(rad), OP1_Q10(rad), 0, 8192, 10, 900, c);
    }
    /* the face, nodding to the drums, on its lotus, its halo turning through the colours */
    const int32_t hop = sounding ? (bass_env > chop_env ? bass_env : chop_env) >> 4 : 0;       /* Q10, up to 2 px */
    const int32_t fx0 = OP1_Q10(160) + sway, fy = OP1_Q10(cy + 4) - hop;
    rainbow(c, beat_hue + (rp ? 0 : 4096), 20000 + (open >> 2));
    lotus(r, OP1_Q10(160), OP1_Q10(116), open, c);
    rainbow(c, sound_hue, 32767);
    face(r, fx0, fy, sounding ? 9000 + (ui_sin((int32_t)(t * 500u)) >> 3) : 0, peek, c);
    rainbow(c, sound_hue + 1400, 32767);
    h_arc(r, fx0 + (sway >> 1), OP1_Q10(cy - 25) - hop, OP1_Q10(14) + (ringing >> 3), OP1_Q10(3), 0, 8192, 14, 1200, c);
    if (burst > 6000)                                                 /* the third eye shines */
        for (int p = 0; p < 6; p++) {
            const int32_t a = p * 1365 + (int32_t)(t * 90u), far = 4 + (burst >> 12);
            sf_line(r, fx0 + ((OP1_Q10(4) >> 3) * ui_cos(a) >> 12), fy - OP1_Q10(16) + ((OP1_Q10(4) >> 3) * ui_sin(a) >> 12),
                    fx0 + ((OP1_Q10(far) >> 3) * ui_cos(a) >> 12), fy - OP1_Q10(16) + ((OP1_Q10(far) >> 3) * ui_sin(a) >> 12), 900, c);
        }
    /* the sparks, rising and drifting apart */
    for (int n = 0; n < 14; n++) {
        if (!spark[n].life) continue;
        spark[n].life--;
        spark[n].y -= OP1_Q10(2) + 256;
        spark[n].x += spark[n].drift * 90 + (ui_sin((int32_t)(t * 300u + (uint32_t)n * 900u)) >> 5);
        const int32_t len = OP1_Q10(1) + spark[n].life * 60;
        rainbow(c, spark[n].hue * 683, 8000 + spark[n].life * 600);
        sf_line(r, spark[n].x - len, spark[n].y, spark[n].x + len, spark[n].y, 900, c);
        sf_line(r, spark[n].x, spark[n].y - len, spark[n].x, spark[n].y + len, 900, c);
    }
    /* left alone, it hums to itself */
    if (!sounding && ringing < 1000) {
        const int up = (int)(t % 90u);
        rainbow(c, (int32_t)(t * 20u), 32767 - up * 340);
        sf_text(r, OP1_Q10(196 + (up >> 3)), OP1_Q10(70 - (up >> 1)), OP1_Q10(1), "OM", 900, c);
    }

    /* chord above, key below in blue */
    const int key = (WORD(w, 5) > 0 ? WORD(w, 5) * 24 : 0) >> 15;
    const int tonic = key % 12, minor = key >= 12;
    int root = chord_root, type = chord_type;
    if (key != key_no) chord_of(key, tonic, 0, &root, &type);       /* a new key shows its own chord */
    static const uint8_t lit[4] = { 0xff, 0xf1, 0xdc, 255 };
    const int wide = chord_name(r, 0, 0, 0, 2, root, type, 1800, lit);
    chord_name(r, 1, 160 - wide / 2, 5, 2, root, type, 1800, lit);
    if (locked) sf_text(r, OP1_Q10(141), OP1_Q10(22), OP1_Q10(1), "LOCKED", 1300, ui_col[2]);
    if (chords_off) sf_text(r, OP1_Q10(130), OP1_Q10(locked ? 34 : 22), OP1_Q10(1), "CHORDS OFF", 1100, ui_col[3]);
    const int kw = 24 + chord_name(r, 0, 0, 0, 1, tonic, Q_MAJ, 1100, ui_col[0]) + 6 + 18;
    int kx = 160 - kw / 2;
    sf_text(r, OP1_Q10(kx), OP1_Q10(128), OP1_Q10(1), "KEY", 1100, ui_col[0]);
    kx += 24;
    kx += chord_name(r, 1, kx, 128, 1, tonic, Q_MAJ, 1100, ui_col[0]) + 6;
    sf_text(r, OP1_Q10(kx), OP1_Q10(128), OP1_Q10(1), minor ? "MIN" : "MAJ", 1100, ui_col[0]);

    static const char *const sound_name[SOUNDS] = { "HARP", "BELLS", "MUSIC BOX", "PLUCK", "SITAR", "STEEL PAN", "VIBES", "MARIMBA",
                                                  "BANJO", "FLUTE", "ORGAN", "8 BIT", "GLASS", "LASER" };
    const int shifted = held[held_at[0]] != 0;
    if (shifted) {
        const int b = bass_turn, n = b < 0 ? -b : b;
        char m[3] = { b < 0 ? '-' : '+', (char)('0' + n), 0 };
        ui_corner(r, 0, "TONE", tone_turn * 3276, 0, 0);
        ui_corner(r, 1, bass_low ? "LOW BASS" : "BASS", (5 + b) * 3276, b == -5 ? "OFF" : (b ? m : "MID"), 0);
    } else {
        ui_corner(r, 0, op1_eng_page[0] ? "KEY" : "STRUM", k[0], op1_eng_page[0] ? (minor ? "MIN" : "MAJ") : sound_name[strum_sound],
                  op1_eng_page[0]);
        const int32_t fx = w[6] > 0 ? w[6] : 0;
        ui_corner(r, 1, !op1_eng_page[1] ? "RING" : (fx < 16384 ? "VIBRATO" : "TREMOLO"),
                  !op1_eng_page[1] ? k[1] : (fx < 16384 ? fx * 2 : (fx - 16384) * 2), 0, op1_eng_page[1]);
    }
    const int pat = ((shift_hold >= 0 ? shift_hold : k[2]) * PATTERNS) >> 15;
    if (shift_hold >= 0) {                                    /* Shift held: drums against chords */
        const int d = drum_bal, n = d < 0 ? -d : d;
        char m[4] = { d < 0 ? 'D' : 'C', 0, 0, 0 };
        if (n == 10) { m[1] = '1'; m[2] = '0'; } else m[1] = (char)('0' + n);
        ui_corner(r, 2, "DRUMS", (10 - d) * 1638, d ? m : "EVEN", 0);
    } else
        ui_corner(r, 2, "RHYTHM", 0, pat ? pattern[pat - 1].name : "OFF", 0);
    const int bal = balance_of(WORD(w, 7));
    char side[5] = { bal < 0 ? 'C' : 'S', 0, 0, 0, 0 };
    const int far = bal < 0 ? -bal : bal;
    if (far == 10) { side[1] = '1'; side[2] = '0'; } else side[1] = (char)('0' + far);
    const int32_t lvl = k[3];
    if (shifted)                                              /* Shift held: chords on or off */
        ui_corner(r, 3, "CHORDS", 0, chords_off ? "OFF" : "ON", 0);
    else
        ui_corner(r, 3, op1_eng_page[3] ? "BALANCE" : "LEVEL", lvl,
              op1_eng_page[3] ? (bal ? side : "EVEN") : 0, op1_eng_page[3]);
}

const op1_screen_t SCREEN_zenchord = { ui_init, ui_update };
