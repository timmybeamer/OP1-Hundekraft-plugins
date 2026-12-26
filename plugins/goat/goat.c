/* GOAT: cross-modulating drone voices (one screaming goat per voice).
 * Each voice is a pair of sine oscillators that phase-modulate each other; voices 0/1, 2/3, 4/5
 * also modulate their partner. Two square-ish LFOs multiplied together ("hyper") sway the depth.
 *   blue  : wave, sine - triangle - square
 *   green : cross-modulation depth
 *   white : hyper LFO speed
 *   orange: level (its push is HOLD, in the goathold plugin)
 *   push blue : interval of the second oscillator (unison .. two octaves)
 *   push green: total feedback (all voices modulate each other)
 *   push white: vibrato depth
 * Built in: a few cents of detune per voice; the top third of green also brings in a second partner (quads);
 * white below half combines the two hyper LFOs with AND, above half with OR.
 * Shift + push orange: sub sine, one octave down, on / off.
 * Shift + turn: blue GLIDE between notes, green CHEW (chops the sound on the beat), white DRIFT (each voice wanders
 * in pitch), orange LOW PASS, open by default. None of these is saved with the sound: every preset word is taken.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "../../screens/stroke_font.h"
#include "art.h"
#include "goat.h"
#include "goats.h"

typedef struct {                      /* 0x24 bytes max */
    uint32_t vtable;                  /* firmware-owned */
    uint32_t ph1, ph2;                /* oscillator phases */
    int32_t  y1, y2;                  /* last outputs, Q15 */
    uint32_t lfo_a, lfo_b;            /* hyper LFO phases, advanced once per call */
    int32_t  depth;                   /* smoothed modulation depth */
    uint32_t vib;                     /* vibrato phase */
} goat_voice_t;

static const int16_t detune[OP1_VOICES] = { 0, 132, -95, 76, -151, 57 };   /* Q15 pitch offsets, up to 8 cents */
static uint32_t sub_ph[OP1_VOICES];
static volatile uint8_t sub_on;
static int16_t bus[OP1_VOICES][OP1_BLOCK];  /* each voice's last block, read by its partner */
static uint8_t age[OP1_VOICES];
static volatile int16_t level[OP1_VOICES];     /* each voice's envelope, for the screen */
static volatile uint8_t beat[OP1_VOICES];      /* counts render calls */             /* render calls since the voice last played */

static volatile uint8_t glide;                  /* 0 = off .. 10 */
static volatile uint8_t dark;                   /* 0 = filter open .. 20 = fully closed */
static uint8_t fresh[OP1_VOICES];
static volatile uint8_t chew;                   /* 0 = off, then 1/4, 1/8, 1/16, 1/32 */
static volatile uint8_t drift;                  /* 0 .. 10 */
static int32_t chew_at[OP1_VOICES], chew_g[OP1_VOICES];    /* place in the beat (1/16384 samples), gate Q15 */
static int32_t stray[OP1_VOICES], stray_to[OP1_VOICES], stray_in[OP1_VOICES];      /* wandering pitch, Q8 */
static uint32_t dice = 0x6D2B79F5u;
static uint32_t gl_at[OP1_VOICES], gl_last;     /* the pitch each voice has slid to; the last note asked for */
static int32_t lp1[OP1_VOICES], lp2[OP1_VOICES], lp_a[OP1_VOICES];         /* two one-poles, state in Q8 */
/* how much of the way to the target pitch each block goes, Q15: about 20 ms to 0.9 s */
static const int16_t glide_k[10] = { 2378, 1189, 679, 432, 297, 207, 148, 106, 73, 53 };
/* filter coefficients, Q15: 80 Hz to 12 kHz */
static const int16_t lp_k[20] = { 186, 242, 315, 409, 532, 691, 896, 1162, 1504, 1944, 2508, 3227, 4137, 5279, 6698, 8437, 10527, 12981, 15775, 18830 };

/* Shift + turn: the knob's word is kept and put back, so the sound is not changed */
#ifndef GOAT_SHIFT
#define GOAT_SHIFT (*(volatile uint8_t *)0x01DD7F78)
#define GOAT_SLOT ((volatile int *)0xFF8016D4)
#define GOAT_PATCH_KNOBS(slot, w) (((void (*)(void *, const int16_t *))0x01A00D14)((void *)(0x01DDD7E8 + (slot) * 0x38), (w)))
#endif
static volatile int32_t held[8];                /* word + 1 while Shift is held, 0 = not held */
static int16_t base_of_word[8];
static uint8_t held_at[4] = { 0, 1, 2, 3 };
static int8_t held_slot;
#define WORD(params, i) (held[i] ? held[i] - 1 : (params)[i])

static volatile uint8_t locked = 0;                 /* the Shift page held on without Shift */
static int shift_on(void) { return GOAT_SHIFT || locked; }

/* two quick taps of Shift hold its page on; two more let it go. Called from the screen */
static void shift_lock(void)
{
    static uint8_t was;
    static int down_for, since = 100;
    const int now = GOAT_SHIFT != 0;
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

static void shift_turns(void)
{
    const int slot = *GOAT_SLOT & 7;
    int16_t *w = (int16_t *)op1_synth_knobs(slot);
    for (int j = 0; j < 4; j++) {
        const int i = j < 3 && op1_eng_page[j] ? 5 + j : j;     /* orange's push is used up at once: always word 3 */
        const int h = held_at[j];
        if (held[h] && slot != held_slot) {                     /* another synth key */
            if (locked) {                                       /* give the first sound its own value back */
                int16_t *old = (int16_t *)op1_synth_knobs(held_slot);
                old[h] = (int16_t)(held[h] - 1); GOAT_PATCH_KNOBS(held_slot, old);
            }
            held[h] = 0;
        }
        if (held[h] && (!shift_on() || i != h)) { w[h] = (int16_t)(held[h] - 1); held[h] = 0; GOAT_PATCH_KNOBS(slot, w); }
        if (!shift_on()) continue;
        if (!held[i]) {                         /* step in from the ends, so a turn either way shows */
            const int v = w[i], base = v < 4000 ? 4000 : (v > 28000 ? 28000 : v);
            held_at[j] = (uint8_t)i; held_slot = (int8_t)slot; base_of_word[i] = (int16_t)base;
            held[i] = v + 1;
            w[i] = (int16_t)base;
            continue;
        }
        if (w[i] == base_of_word[i]) continue;
        const int way = w[i] > base_of_word[i] ? 1 : -1;
        if (j == 0)      { const int v = glide + way; if (v >= 0 && v <= 10) glide = (uint8_t)v; }
        else if (j == 1) { const int v = chew + way;  if (v >= 0 && v <= 4) chew = (uint8_t)v; }
        else if (j == 2) { const int v = drift + way; if (v >= 0 && v <= 10) drift = (uint8_t)v; }
        else             { const int v = dark - way;  if (v >= 0 && v <= 20) dark = (uint8_t)v; }     /* left closes it */
        w[i] = base_of_word[i];
        GOAT_PATCH_KNOBS(slot, w);
    }
}

static void goat_note_on(void *self, const int16_t *params)
{
    goat_voice_t *v = (goat_voice_t *)self; (void)params;
    const int i = op1_voice_index(self);
    v->ph1 = 0; v->ph2 = 0x40000000u; v->y1 = 0; v->y2 = 0;
    v->lfo_a = (uint32_t)i * 0x2AAAAAAAu; v->lfo_b = 0; v->depth = 0;
    v->vib = (uint32_t)i * 0x50000000u;
    sub_ph[i] = 0;
    fresh[i] = 1; lp1[i] = 0; lp2[i] = 0;
    chew_g[i] = 32767; stray_in[i] = 0;
}

/* slow triangle shaped toward a square, 0..32767 */
static inline int32_t lfo_wave(uint32_t ph)
{
    int32_t t = (int32_t)(ph >> 16);
    t = t < 32768 ? t : 65535 - t;            /* triangle 0..32767 */
    t = (t - 16384) * 3 + 16384;              /* steeper edges */
    return t < 0 ? 0 : (t > 32767 ? 32767 : t);
}

/* k: 8192 = one cycle; w: 0 sine, 16384 triangle, 32767 square (soft edged) */
static inline int32_t osc(const int16_t *tab, int32_t k, int32_t w)
{
    if (!w) return op1_sin_q(tab, k);
    int32_t t = ((k + 2048) & 8191);
    t = ((t < 4096 ? t : 8192 - t) - 2048) * 16;           /* triangle, in step with the sine */
    t = t > 32767 ? 32767 : t;
    if (w <= 16384) { const int32_t a = op1_sin_q(tab, k); return a + (((t - a) >> 1) * w >> 13); }
    int32_t q = t * 6;
    q = q > 24000 ? 24000 : (q < -24000 ? -24000 : q);
    return t + (((q - t) >> 1) * (w - 16384) >> 13);
}

static void goat_render(void *self, int16_t *out, const int16_t *params)
{
    goat_voice_t *v = (goat_voice_t *)self;
    const int i = op1_voice_index(self), p = i ^ 1;
    const int16_t *tab = op1_sin_tab();
    const int32_t *inc = OP1_PITCH_INC;

    for (int k = 0; k < OP1_VOICES; k++) if (age[k] < 255) age[k]++;
    age[i] = 0;
    level[i] = OP1_VOICE_ENV[OP1_BLOCK - 1] > 0 ? OP1_VOICE_ENV[OP1_BLOCK - 1] : 0;
    beat[i]++;
    const int partner = age[p] <= OP1_VOICES;

    /* interval: Q8 ratio 1.0 .. 4.0, with a slight detune so unison still beats */
    const uint32_t ratio = 256 + (uint32_t)(((WORD(params, 5) > 0 ? WORD(params, 5) : 0) * 768) >> 15);

    /* hyper LFO: two rates in a non-integer ratio, multiplied. Periods roughly 20 s .. 0.2 s */
    const uint32_t rate = 300000u + (uint32_t)(WORD(params, 2) >> 4) * (uint32_t)(WORD(params, 2) >> 4) * 7u;
    v->lfo_a += rate; v->lfo_b += rate + (rate >> 1) + (rate >> 5);
    const int32_t la = lfo_wave(v->lfo_a), lb = lfo_wave(v->lfo_b);
    const int32_t both = (la * lb) >> 15;
    const int32_t hyper = WORD(params, 2) < 16384 ? both : la + lb - both;            /* AND, or OR */

    /* quads: past two thirds of green a voice is also modulated by the one two places on */
    const int q = i + 2 < OP1_VOICES ? i + 2 : i + 2 - OP1_VOICES;
    int32_t quad = (WORD(params, 1) - 21845) * 3;
    quad = quad < 0 || age[q] > OP1_VOICES ? 0 : (quad > 32767 ? 32767 : quad);
    const int32_t tune = detune[i];

    const int32_t target = (WORD(params, 1) * (16384 + (hyper >> 1))) >> 15;
    int32_t depth = v->depth;
    depth += (target - depth) >> 3;

    const int32_t gain = (WORD(params, 3) * op1_voice_vel_gain(self)) >> 15;
    const int32_t wave = WORD(params, 0) > 0 ? WORD(params, 0) : 0, total = WORD(params, 6), vibd = WORD(params, 7);
    v->vib += 34000000u + (uint32_t)i * 2300000u;                 /* about 5.4 .. 7 Hz, different per voice */
    const int32_t vib = ((lfo_wave(v->vib) - 16384) * vibd) >> 19; /* Q15 pitch offset, about half a semitone */

    int16_t all[OP1_BLOCK];                                        /* every sounding voice, for total feedback */
    if (total > 0) {
        for (int n = 0; n < OP1_BLOCK; n++) all[n] = 0;
        for (int j = 0; j < OP1_VOICES; j++)
            if (age[j] <= OP1_VOICES)
                for (int n = 0; n < OP1_BLOCK; n++) all[n] = op1_sat16(all[n] + (bus[j][n] >> 1));
    }
    const int sub = sub_on;
    uint32_t ph3 = sub_ph[i];
    uint32_t ph1 = v->ph1, ph2 = v->ph2; int32_t y1 = v->y1, y2 = v->y2;

    /* glide: start from the last note played and close the gap a little each block */
    const uint32_t want = (uint32_t)inc[0];
    if (fresh[i]) { fresh[i] = 0; gl_at[i] = glide && gl_last ? gl_last : want; gl_last = want; lp_a[i] = dark ? lp_k[20 - dark] : 32767; }
    int32_t gap = (int32_t)(gl_at[i] - want);
    if (!glide || (gap < 2048 && gap > -2048)) gap = 0;
    else gap -= (int32_t)(((int64_t)gap * glide_k[glide - 1]) >> 15);
    gl_at[i] = want + (uint32_t)gap;

    const int32_t cut = dark ? lp_k[20 - dark] : 32767;
    lp_a[i] += (cut - lp_a[i]) >> 3;                            /* turned smoothly */
    const int filtered = dark || lp_a[i] < 30000;
    int32_t z1 = lp1[i], z2 = lp2[i]; const int32_t a = lp_a[i];

    /* drift: every second or two each voice picks somewhere new to wander to, up to about 60 cents off */
    if (--stray_in[i] < 0) {
        dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5;
        stray_to[i] = ((int32_t)(int16_t)(dice >> 16) * drift * 120) >> 7;
        stray_in[i] = 500 + (int32_t)(dice & 1023u);
    }
    stray[i] += ((drift ? stray_to[i] : 0) - stray[i]) >> 9;
    const int32_t wander = stray[i] >> 8;

    /* chew: open for the first half of each division of the beat. Every voice reads the same clock */
    int32_t period = 0, at = chew_at[i];
    if (chew) {
        op1_beat_t bc;
        op1_beat_clock(&bc);
        const int32_t len = bc.len > 0 ? bc.len : 22050 << 14;
        period = len >> (chew - 1);
        if (bc.len > 0 && bc.step > 0) at = len - bc.next;
        else at += 0x100000;                                     /* tape stopped: carry on alone */
        if (at < 0) at = 0;
        chew_at[i] = at % len;
        at %= period;
    }
    int32_t g = chew_g[i];

    for (int n = 0; n < OP1_BLOCK; n++) {
        uint32_t d = (uint32_t)inc[n] + (uint32_t)gap;
        d += (uint32_t)((int32_t)(d >> 15) * (vib + tune + wander));
        ph1 += d;
        ph2 += (d >> 8) * ratio + (d >> 11);
        int32_t m1 = y2;
        if (partner) m1 = (m1 + bus[p][n]) >> 1;
        /* depth * signal -> phase offset, up to about +-half a cycle (8192 = one cycle) */
        if (quad) m1 = op1_sat16(m1 + ((bus[q][n] * quad) >> 15));
        if (total > 0) m1 = op1_sat16(m1 + ((all[n] * total) >> 15));
        y1 = osc(tab, (int32_t)(ph1 >> 19) + ((m1 * depth) >> 18), wave);
        y2 = osc(tab, (int32_t)(ph2 >> 19) + ((y1 * depth) >> 18), wave);
        const int32_t s = (y1 + y2) >> 1;
        bus[i][n] = (int16_t)s;
        int32_t mix = s;
        ph3 += d >> 1;
        if (sub) mix += op1_sin_q(tab, (int32_t)(ph3 >> 19)) >> 1;   /* not fed back into the cross-mod */
        if (filtered) {
            z1 += ((((mix * 256) - z1) >> 8) * a) >> 7;
            z2 += (((z1 - z2) >> 8) * a) >> 7;
            mix = z2 >> 8;
        } else
            z1 = z2 = mix * 256;                                 /* ready for when it closes: no click */
        int32_t o = op1_sat16((mix * gain) >> 16);
        if (period) {
            at += 8192;                                         /* half an output sample */
            if (at >= period) at -= period;
            if (at < (period >> 1)) { g += 64; if (g > 32767) g = 32767; }    /* 6 ms each way: no click */
            else                    { g -= 64; if (g < 0) g = 0; }
            o = (o * g) >> 15;
        }
        out[n] = (int16_t)o;
    }
    chew_g[i] = period ? g : 32767;
    lp1[i] = z1; lp2[i] = z2;
    v->ph1 = ph1; v->ph2 = ph2; v->y1 = y1; v->y2 = y2; v->depth = depth;
    sub_ph[i] = ph3;
}

/* the two words after the engine are how goathold recognises it (firmware gives feature files no engine names) */
const struct { op1_engine_t engine; uint32_t tag[2]; } ENGINE_goat = {
    { goat_note_on, goat_render, 0, { OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_PAGE } },
    { 0x54414F47u, 0x444C4F48u } };

/* ---- screen: the organism ---- */
static void ui_init(void *scr) { (void)scr; }
static void ui_update(void *scr, int dt)
{
    /* a plain orange push is taken by goathold, so this page flag only flips on Shift + push: use it as a switch,
     * and clear it at once so that turning orange still sets the level */
    if (op1_eng_page[3]) { sub_on ^= 1; op1_eng_page[3] = 0; }
    shift_lock();
    shift_turns();
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    int16_t k[4];
    const int slot = OP1_SCREEN_SLOT;
    op1_synth_knobs_live(slot, k);
    const int16_t *w = op1_synth_knobs(slot);
    static org_t o;
    static uint8_t seen[OP1_VOICES], idle[OP1_VOICES];
    o.cross = (int16_t)WORD(k, 1); o.rate = (int16_t)WORD(k, 2); o.level = held[3] ? (int16_t)(held[3] - 1) : k[3];
    o.wave = WORD(k, 0) > 0 ? WORD(k, 0) : 0; o.total = WORD(w, 6) > 0 ? WORD(w, 6) : 0; o.vib = WORD(w, 7) > 0 ? WORD(w, 7) : 0;
    o.t++; o.pulse += 150 + (o.rate >> 5);
    for (int i = 0; i < OP1_VOICES; i++) {                      /* a voice that stopped rendering falls asleep */
        if (seen[i] != beat[i]) { seen[i] = beat[i]; idle[i] = 0; } else if (idle[i] < 8) idle[i]++;
        const int32_t want = idle[i] < 8 ? level[i] : 0;
        o.awake[i] += (want - o.awake[i]) >> 1;
    }
    organism_draw(r, &o);
    if (locked) sf_text(r, OP1_Q10(136), OP1_Q10(5), 1536, "LOCKED", 1500, ui_col[2]);
    if (sub_on) sf_text(r, OP1_Q10(204), OP1_Q10(5), 1536, "+SUB", 1500, ui_col[3]);
    if (shift_on()) {                      /* Shift held: show what it does */
        ui_corner(r, 0, "GLIDE", glide * 3276, glide ? 0 : "OFF", 0);
        static const char *const bite[5] = { "OFF", "1/4", "1/8", "1/16", "1/32" };
        ui_corner(r, 1, "CHEW", chew * 8191, bite[chew], 0);
        ui_corner(r, 2, "DRIFT", drift * 3276, drift ? 0 : "OFF", 0);
        ui_corner(r, 3, "LOW PASS", (20 - dark) * 1638, dark ? 0 : "OPEN", 0);
        sf_text(r, OP1_Q10(124), OP1_Q10(134), 1536, locked ? (sub_on ? "SUB ON" : "SUB OFF") : (sub_on ? "PUSH SUB ON" : "PUSH SUB OFF"), 1500, ui_col[3]);
        return;
    }
    if (!op1_eng_page[0]) ui_wave_slider(r, o.wave);
    static const char *const one[4] = { "WAVE", "CROSSMOD", "LFO RATE", "LEVEL" };
    static const char *const two[3] = { "PITCH", "FEEDBACK", "VIBRATO" };
    for (int i = 0; i < 4; i++) {
        const int second = i < 3 && op1_eng_page[i];
        const int32_t v = second ? w[5 + i] : k[i];
        const char *word = 0;
        if (!second && i == 0) word = v < 8192 ? "SINE" : (v < 24576 ? "TRI" : "SQR");
        const char *name = second ? two[i] : one[i];
        if (i == 2 && !second) name = k[2] < 16384 ? "LFO AND" : "LFO OR";
        ui_corner(r, i, name, v, word, second);
    }
}
const op1_screen_t SCREEN_goat = { ui_init, ui_update };
