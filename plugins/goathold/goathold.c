/* GOAT HOLD: push the orange encoder on the goat synth screen. While on, each keyboard key toggles its note:
 * tap to leave it droning, tap again to stop it. Up to six.
 * Adapted 2026 by Tim Bran from latch, Copyright (C) 2026 Hundekraft.
 * GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "../../op1_feature.h"
#include "../../op1_feature_sound.h"
#include "../../screens/stroke_font.h"
#define KEY_SOUNDING(i) (((volatile uint8_t *)0x01AAD488)[i])
#define DRUM_BANK()     (*(volatile int *)0x01DE4C40 == 1)
#define SYNTH_OCTAVE()  (((const volatile int *)0x01DFE4E0)[*(volatile int *)0xFF8016D4 & 7])
#define CUR_MODE()      (*(volatile int *)0xFF907D58)
#define SCREEN_ENGINE 0x14
/* the selected synth is goat when its engine carries goat.c's two tag words */
static int goat_selected(void)
{
    const int n = op1_synth_knobs(*(volatile int *)0xFF8016D4 & 7)[4] - OP1_ENGINE_MAGIC;
    if (n <= 0 || n > OP1_MAX_ORDER) return 0;
    const uint32_t *w = (const uint32_t *)op1_sound_engine(n);
    const int at = sizeof(op1_engine_t) / 4;
    return w && w[at] == 0x54414F47u && w[at + 1] == 0x444C4F48u;
}
#define KEY_RED    0x3E
#define KEY_STOP   0x23
#define KEY_DRUM   0x03

enum { NONE, DOWN, LATCHED };
static uint8_t on, state[24];
static op1_note note[24];
static uint32_t down;                    /* keyboard keys physically down (any mode) */
static int pending = -1, expected;       /* the key whose note the next note_in down should be */
static uint8_t red_taken;
static uint32_t swallowed;                /* key-downs that only stopped a held note */

/* KeyHandler key code -> keyboard index 0..23 (note_key_index 0x019C3322), -1 for other keys */
static int key_index(int code)
{
    static const int8_t idx[0x36] = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,  1,  3,  5,      /* 0x00..0x0F: f3# g3# a3# */
        -1, -1, -1, -1, -1, -1, 10, 13, 15, 17, 20, 22,  7,  9, 11, 12,      /* 0x10..0x1F */
         8, -1, -1, -1, -1, -1, -1,  0,  2,  4,  6, -1, -1, -1, -1, -1,      /* 0x20..0x2F */
        14, 16, 18, 19, 21, 23 };                                            /* 0x30..0x35 */
    return code >= 0 && code < 0x36 ? idx[code] : -1;
}
static int sound_key(int code) { return (code >= 0x2D && code <= 0x2F) || (code >= 0x10 && code <= 0x14); }

static void release(int i)
{
    if (state[i] == LATCHED) {
        state[i] = NONE;
        if (!DRUM_BANK()) { op1_note n = note[i]; n.velocity = 0x40; op1_key_up(&n); }  /* as the stock key-up */
    }
}
static int any_latched(void) { for (int i = 0; i < 24; i++) if (state[i] == LATCHED) return 1; return 0; }
static void release_all(void) { for (int i = 0; i < 24; i++) release(i); }
static void forget(void) { for (int i = 0; i < 24; i++) if (state[i] == LATCHED) state[i] = NONE; }

static void set_on(int v)
{
    on = (uint8_t)v;
    if (!on) {
        release_all();
        for (int i = 0; i < 24; i++) state[i] = NONE;     /* keys still down go up the stock way */
    }
}

static int input(const op1_input *in)
{
    if (in->type != OP1_IN_KEY) return 0;
    int code = in->code, i = key_index(code);
    pending = -1;
    if (i >= 0) {
        uint32_t bit = 1u << i;
        if (in->pressed) {
            down |= bit;
            if (!on || DRUM_BANK()) return 0;
            if (state[i] == LATCHED) { release(i); swallowed |= bit; return 1; }
            int busy = 0;
            for (int k = 0; k < 24; k++) busy += state[k] != NONE;
            if (busy >= OP1_VOICES) return 0;              /* all six in use: plays, but is not held */
            pending = i; expected = i + 0x35 + 12 * SYNTH_OCTAVE();
            return 0;
        }
        down &= ~bit;
        if (swallowed & bit) { swallowed &= ~bit; return 1; }
        if (state[i] != DOWN) return 0;
        state[i] = NONE;
        if (!on || DRUM_BANK() || !KEY_SOUNDING(i)) return 0;   /* a player's key, or the stock code's to release */
        KEY_SOUNDING(i) = 0;                               /* what the stock key-up would clear: the next press is safe */
        state[i] = LATCHED;
        return 1;
    }
    if (code == KEY_RED && in->mode == 0 && in->screen == SCREEN_ENGINE && !in->shift && goat_selected()) {
        if (in->pressed) { red_taken = 1; set_on(!on); return 1; }
    }
    if (code == KEY_RED && !in->pressed && red_taken) { red_taken = 0; return 1; }
    if (in->pressed && (code == KEY_STOP || code == KEY_DRUM || sound_key(code))) release_all();   /* before the bank
                                                                     * or slot changes: the note offs go to this synth */
    return 0;
}

static void note_down(const op1_note *n, int param)
{
    (void)param;
    if (pending < 0) return;
    if (n->note == expected) { note[pending] = *n; state[pending] = DOWN; }
    pending = -1;
}
static const op1_note_input observe = { .down = note_down };

static void event(int id, int32_t arg)
{
    (void)arg;
    if (id == OP1_EV_NOTES_RESET) forget();               /* the stock voice reset has silenced them */
    if (id == OP1_EV_SLOT || (id == OP1_EV_MODE && DRUM_BANK())) { if (DRUM_BANK()) forget(); else release_all(); }
}

/* a small "HOLD n" (n notes held) under the CROSSMOD readout on the synth screen */
static void overlay(void *r, int32_t screen)
{
    static const uint8_t orange[4] = { 0xff, 0x6a, 0x2a, 255 };    /* the knob that is pushed */
    if (!on || CUR_MODE() != 0 || screen != SCREEN_ENGINE) return;
    int n = 0;
    for (int i = 0; i < 24; i++) n += state[i] == LATCHED;
    char t[8] = "HOLD";
    int len = 4;
    if (n > 0) {
        t[len++] = ' ';
        if (n >= 10) t[len++] = (char)('0' + n / 10);
        t[len++] = (char)('0' + n % 10);
    }
    t[len] = 0;
    sf_text(r, OP1_Q10(312 - 9 * len), OP1_Q10(52), 1536, t, 1500, orange);   /* right-aligned with CROSSMOD */
}

const op1_feature_t FEATURE_goathold = { .api = OP1_FEATURE_API, .priority = 950, .name = "goathold", .input = input,
    .note_in = &observe, .event = event, .overlay = overlay };
