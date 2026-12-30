/* GOAT DELAY: two modulated delay lines with saturating feedback.
 *   blue  : time   (press for page 2: modulation speed)
 *   green : feedback (runs away near the top, held by the soft clip)
 *   white : modulation depth
 *   orange: mix
 *   push green: distortion (after the delay)
 *   push white: what moves the delay time: triangle LFOs, hyper (square) LFO, or its own output
 *   push orange: FREEZE, loop what is in the delay (nothing new goes in)
 * Shift + push orange: SHIMMER, the fed-back repeats rise an octave, on / off.
 * Shift + turn:  blue SYNC (repeats on the OP-1's beat), green TONE (darker or thinner repeats), white REVERSE,
 *                orange DUCK (repeats drop while you play). None of these four is saved with the sound.
 * Shift + push blue: TILT on / off (accelerometer), level = how it is held at that moment: tip towards or away for
 *                more feedback, tilt sideways for longer / shorter time, shake for wobble, turn face down to freeze.
 *                Not saved with the sound.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "../../screens/stroke_font.h"
#include "art.h"
#include "goat.h"
#include "goatecho.h"

#define LINE 44100                       /* samples per line; two lines fit the 176460-byte scratch */

typedef struct {
    uint32_t w, lfo1, lfo2;
    int32_t  t1, t2;                     /* current delay times, Q8 samples */
    int32_t  g1, g2;                     /* the knob's times, smoothed, so its steps don't click */
    int32_t  damp1, damp2;
    uint32_t h1, h2;                     /* hyper LFO */
    int32_t  hyp, self;                  /* smoothed modulators */
    int32_t  loop1, loop2;               /* frozen loop lengths, samples; 0 = running */
    int32_t  fade;                       /* 0 = live .. FADE = looping */
    uint32_t sweep;                      /* pitch shifter position */
    int32_t  sh1, sh2;                   /* shifted signal, smoothed */
    int32_t  tl1, tl2;                   /* tone filters on the repeats */
    int32_t  rv1, rv2;                   /* reverse: place in the grain */
    int32_t  env;                        /* how loud the input is, Q8, for ducking */
    int32_t  ax[3];                      /* accelerometer, smoothed, Q8 */
    int32_t  hx, hy;                     /* how it was held when TILT went on */
    int32_t  shake, dep;                 /* shake envelope; the mod depth it gives, smoothed, Q8 */
    uint8_t  was_tilt;
} gd_state_t;
static gd_state_t st[3];
static volatile uint8_t freeze[3], shimmer[3], latch_seen[3];   /* set by the screen from the orange push */
static volatile uint32_t ear_phase[3];                          /* mod LFO position, for the goat's ears */
static uint32_t tail_acc[3];                                    /* time into the current echo, Q8 samples */
static volatile uint16_t tail_phase[3];                         /* the same as 8192 = one echo, for the tail */
static volatile uint8_t tilt[3], flipped[3];                   /* TILT switch; face down */
static uint8_t page_seen[3];
/* ADXL345 copy: X left side up +, Y front edge up -, Z up +, 1 g = 16384 (docs/36, as used by "aether") */
#ifndef GD_ACCEL
#define GD_ACCEL ((const volatile int16_t *)0xFF801054)
#endif
#define DEAD 1500                                               /* about 5 degrees */
#define FULL 8192                                               /* 30 degrees past that: all the way */
#define FADE 256                                                /* freeze crossfade, samples (6 ms) */
#define WIN 2048                                                /* pitch shifter window, samples */

#define SYNCS 6                           /* off, 1/16, 1/8, dotted 1/8, 1/4, 1/2 */
static volatile uint8_t sync_to, backwards, duck;               /* duck 0..5 */
static volatile int8_t tone;                                    /* -5 darkest .. 0 as it was .. +5 thinnest */
/* one-pole coefficients, Q15: low-pass 4k, 2k5, 1k6, 1k, 600 Hz; high-pass 150, 300, 500, 800, 1200 Hz */
static const int16_t dark_k[5] = { 14300, 9800, 6600, 4400, 2700 }, thin_k[5] = { 694, 1374, 2268, 3575, 5175 };

/* Shift + turn: the knob's word is kept and put back, so the sound is not changed */
#ifndef GD_SHIFT
#define GD_SHIFT (*(volatile uint8_t *)0x01DD7F78)
#define GD_PATCH_FX(pos, w) (((void (*)(void *, const int16_t *))0x019FF664)((void *)(((pos) ? 0x01DDD9A8 : 0x01DDD7E8) \
        + (*(volatile int *)((pos) ? 0xFF8016D8 : 0xFF8016D4) & 7) * 0x38), (w)))
#define GD_RANGE(i) ((const volatile int16_t *)(0x01DE5C50 + 5 * 0x30 + (i) * 6))
#endif
static volatile int32_t held[8];         /* word + 1 while Shift is held, 0 = not held */
static int16_t base_of_word[8];
static uint8_t held_at[4] = { 0, 1, 2, 3 };
static int16_t *volatile held_w;         /* whose words they are */
static volatile int8_t held_pos = -1;

static volatile uint8_t locked = 0;                 /* the Shift page held on without Shift */
static int shift_on(void) { return GD_SHIFT || locked; }

/* two quick taps of Shift hold its page on; two more let it go. Called from the screen */
static void shift_lock(void)
{
    static uint8_t was;
    static int down_for, since = 100;
    const int now = GD_SHIFT != 0;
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

static void shift_turn(int knob, int way)
{
    if (knob == 0)      { const int v = sync_to + way; if (v >= 0 && v < SYNCS) sync_to = (uint8_t)v; }
    else if (knob == 1) { const int v = tone + way; if (v >= -5 && v <= 5) tone = (int8_t)v; }
    else if (knob == 2) backwards = way > 0;
    else                { const int v = duck + way; if (v >= 0 && v <= 5) duck = (uint8_t)v; }
}

static void shift_turns(int pos)
{
    int16_t *w = (int16_t *)op1_fx_knobs(pos);
    if (held_w && held_w != w) {                                /* another effect slot */
        if (locked) for (int i = 0; i < 8; i++) if (held[i]) held_w[i] = (int16_t)(held[i] - 1);
        for (int i = 0; i < 8; i++) held[i] = 0;
        held_w = 0; locked = 0;
    }
    for (int k = 0; k < 4; k++) {
        const int i = k < 3 && op1_fx_page[pos][k] ? 5 + k : k;
        const int h = held_at[k];
        if (held[h] && (!shift_on() || i != h)) {                  /* let go, or the page flipped: put it back */
            w[h] = (int16_t)(held[h] - 1); held[h] = 0;
            if (pos != 2) GD_PATCH_FX(pos, w);
        }
        if (!shift_on()) continue;
        if (!held[i]) {                          /* step in from the ends, so a turn either way shows */
            int lo = 0, hi = 32767;
            if (i < 4 && GD_RANGE(i)[1] > GD_RANGE(i)[0]) { lo = GD_RANGE(i)[0]; hi = GD_RANGE(i)[1]; }
            const int v = w[i], in = (hi - lo) >> 3;
            const int base = v < lo + in ? lo + in : (v > hi - in ? hi - in : v);
            held_at[k] = (uint8_t)i; held_w = w; held_pos = (int8_t)pos; base_of_word[i] = (int16_t)base;
            held[i] = v + 1;
            w[i] = (int16_t)base;
            continue;
        }
        if (w[i] == base_of_word[i]) continue;
        shift_turn(k, w[i] > base_of_word[i] ? 1 : -1);
        w[i] = base_of_word[i];
        if (pos != 2) GD_PATCH_FX(pos, w);
    }
    if (!shift_on()) { held_w = 0; held_pos = -1; }
}

static void gd_init(int pos)
{
    locked = 0;
    for (int i = 0; i < 8; i++) held[i] = 0;
    held_w = 0; held_pos = -1;
    gd_state_t *s = &st[pos % 3];
    int16_t *buf = (int16_t *)op1_fx_scratch(pos);
    for (int i = 0; i < 2 * LINE; i++) buf[i] = 0;
    s->w = 0; s->lfo1 = 0; s->lfo2 = 0x40000000u;
    s->t1 = s->g1 = 8000 << 8; s->t2 = s->g2 = 11000 << 8; s->damp1 = 0; s->damp2 = 0;
    s->h1 = 0; s->h2 = 0; s->hyp = 0; s->self = 0; s->loop1 = 0; s->loop2 = 0;
    freeze[pos % 3] = 0; latch_seen[pos % 3] = 0; s->sweep = 0; s->fade = 0; s->sh1 = 0; s->sh2 = 0;
    s->tl1 = 0; s->tl2 = 0; s->rv1 = 0; s->rv2 = 0; s->env = 0;
    for (int i = 0; i < 3; i++) s->ax[i] = GD_ACCEL[i] * 256;
    s->hx = s->hy = 0; s->shake = 0; s->dep = 0; s->was_tilt = 0;
    tilt[pos % 3] = 0; flipped[pos % 3] = 0; page_seen[pos % 3] = 255;
}

static inline int32_t tri(uint32_t ph)   /* -16384 .. 16383 */
{
    int32_t t = (int32_t)(ph >> 16);
    return (t < 32768 ? t : 65535 - t) - 16384;
}

static inline int32_t tap(const int16_t *line, uint32_t w, int32_t d)
{
    int32_t i = (int32_t)w - (d >> 8);
    if (i < 0) i += LINE;
    int32_t j = i ? i - 1 : LINE - 1;
    int32_t a = line[i];
    return a + (((line[j] - a) * (d & 255)) >> 8);
}

static inline int32_t tilt_amount(int32_t d)        /* signed, dead zone, -32767 .. 32767 */
{
    int32_t a = (d < 0 ? -d : d) - DEAD;
    if (a <= 0) return 0;
    if (a > FULL) a = FULL;
    a = a * 4 > 32767 ? 32767 : a * 4;
    return d < 0 ? -a : a;
}

/* change of delay time per sample, Q8: at most half a sample, so turning TIME bends the pitch and doesn't crackle */
static inline int32_t glide(int32_t diff)
{
    const int32_t v = diff >> 10;
    return v > 128 ? 128 : (v < -128 ? -128 : v);
}

static inline int32_t soft(int32_t x)
{
    x = x > 32767 ? 32767 : (x < -32767 ? -32767 : x);
    return x - ((((((x * x) >> 15) * x) >> 15) * 10923) >> 15);
}

/* the line, one octave up: two taps closing in at one sample per sample, crossfaded */
static inline int32_t octave(const int16_t *line, uint32_t w, int32_t d, uint32_t sweep)
{
    const int32_t a = WIN - 1 - (int32_t)(sweep & (WIN - 1));
    const int32_t b = WIN - 1 - (int32_t)((sweep + WIN / 2) & (WIN - 1));
    const int32_t ga = a < WIN / 2 ? a : WIN - a;               /* 0 where a tap jumps */
    const int32_t va = tap(line, w, d + (a << 8)), vb = tap(line, w, d + (b << 8));
    return (va * ga + vb * (WIN / 2 - ga)) >> 10;
}

/* a tap running backwards through the last len samples: two of them half a grain apart, crossfaded */
static inline int32_t reverse(const int16_t *line, uint32_t w, int32_t at, int32_t len, int32_t k, int32_t mod)
{
    const int32_t half = len >> 1;
    int32_t other = at + half;
    if (other >= len) other -= len;
    int32_t wa = at < half ? at : len - at;
    if (wa > half) wa = half;
    wa = (wa * k) >> 15;                                        /* 0 where this tap jumps .. 32768 */
    int32_t da = ((2 * at + 2) << 8) + mod, db = ((2 * other + 2) << 8) + mod;
    if (da < (2 << 8)) da = 2 << 8;
    if (db < (2 << 8)) db = 2 << 8;
    return (tap(line, w, da) * wa + tap(line, w, db) * (32768 - wa)) >> 15;
}

static inline int32_t clamp16(int32_t x) { return x > 32767 ? 32767 : (x < -32767 ? -32767 : x); }

static void gd_render(int pos, int16_t *buf, const int16_t *params)
{
    int16_t p[8];                                               /* the words as set, not as Shift is nudging them */
    for (int i = 0; i < 8; i++) p[i] = held_pos == pos && held[i] ? (int16_t)(held[i] - 1) : params[i];
    gd_state_t *s = &st[pos % 3];
    int16_t *a = (int16_t *)op1_fx_scratch(pos), *b = a + LINE;
    const int32_t time  = op1_fx_param_q15(p, 0);
    int32_t fb          = (op1_fx_param_q15(p, 1) * 38000) >> 15;   /* up to about 1.16x */
    const int32_t depth = op1_fx_param_q15(p, 2);
    const int32_t mix   = op1_fx_param_q15(p, 3);
    const int32_t speed = p[5] > 0 ? p[5] : 4000;                   /* page 2 */

    /* 10 ms .. 0.9 s; the second line is about 1.37x longer */
    const int32_t base = 441 + (((time * time) >> 15) * 28000 >> 15);
    int32_t set1 = base << 8, set2 = (base + (base >> 2) + (base >> 3)) << 8;
    if (sync_to) {                                              /* both lines on the beat */
        static const uint8_t quarters[SYNCS] = { 0, 1, 2, 3, 4, 8 };    /* of a quarter of a beat */
        op1_beat_t bc;
        op1_beat_clock(&bc);
        if (bc.len > 0) {
            int32_t d = ((bc.len >> 14) * quarters[sync_to]) >> 2;
            while (d > LINE - 700) d >>= 1;                     /* slow tempo: half as long, still in time */
            set1 = set2 = d << 8;
        }
    }
    uint32_t r = 3000u + (uint32_t)speed * 24u;                     /* per sample */

    /* TILT: read once a block */
    const int on = tilt[pos % 3];
    int32_t moved = 0;
    for (int i = 0; i < 3; i++) {
        const int32_t raw = GD_ACCEL[i];
        const int32_t d = raw - (s->ax[i] >> 8);
        moved += d < 0 ? -d : d;
        s->ax[i] += (raw * 256 - s->ax[i]) >> 6;
    }
    if (on && !s->was_tilt) { s->hx = s->ax[0] >> 8; s->hy = s->ax[1] >> 8; s->shake = 0; }
    s->was_tilt = (uint8_t)on;
    int32_t hit = moved - 2500;
    hit = !on || hit < 0 ? 0 : (hit > 12000 ? 12000 : hit);
    if (hit > s->shake) s->shake += (hit - s->shake) >> 5;
    else s->shake -= (s->shake >> 9) + (s->shake > 0);
    if (on) {
        const int32_t ty = tilt_amount((s->ax[1] >> 8) - s->hy), tx = tilt_amount((s->ax[0] >> 8) - s->hx);
        if (fb < 39500) fb += ((39500 - fb) * (ty < 0 ? -ty : ty)) >> 15;     /* tipped either way: more */
        if (!sync_to) {                                                         /* on the beat: time stays */
            set1 += (int32_t)(((int64_t)set1 * tx) >> 16);                      /* half as long .. half again */
            set2 += (int32_t)(((int64_t)set2 * tx) >> 16);
            const int32_t lo = 441 << 8, hi = (LINE - 700) << 8;
            set1 = set1 < lo ? lo : (set1 > hi ? hi : set1);
            set2 = set2 < lo ? lo : (set2 > hi ? hi : set2);
        }
        r += (uint32_t)s->shake * 8u;
    }
    int32_t deeper = depth + s->shake * 3;
    if (deeper > 32767) deeper = 32767;
    const int32_t dep_to = (deeper - depth) << 8;
    const int down = on && (s->ax[2] >> 8) < -10000;            /* face down: freeze while it is */
    flipped[pos % 3] = (uint8_t)down;

    const int32_t drive = p[6] > 0 ? p[6] : 0, src = p[7];
    const int32_t gain = 4096 + (drive >> 0);                        /* Q12: 1x .. 9x */

    const int frozen = freeze[pos % 3] || down, shim = shimmer[pos % 3];
    if (!frozen && !s->fade) s->loop1 = s->loop2 = 0;
    else if (frozen && !s->loop1) { s->loop1 = s->t1 >> 8; s->loop2 = s->t2 >> 8; }

    const int back = backwards, amt = duck, col = tone;
    int32_t len1 = s->t1 >> 8, len2 = s->t2 >> 8;               /* reverse grains: the delay time, up to half a line */
    len1 = len1 < 441 ? 441 : (len1 > LINE / 2 - 600 ? LINE / 2 - 600 : len1);
    len2 = len2 < 441 ? 441 : (len2 > LINE / 2 - 600 ? LINE / 2 - 600 : len2);
    const int32_t k1 = (1 << 30) / (len1 >> 1), k2 = (1 << 30) / (len2 >> 1);
    const int32_t tk = col < 0 ? dark_k[-col - 1] : (col > 0 ? thin_k[col - 1] : 0);

    for (int n = 0; n < OP1_FX_BLOCK; n++) {
        s->h1 += r * 3u; s->h2 += r * 4u + (r >> 1);
        const int32_t sq = (s->h1 & s->h2 & 0x80000000u) ? 16000 : -16000;
        s->hyp += (sq - s->hyp) >> 9;
        s->lfo1 += r; s->lfo2 += r + (r >> 2) + (r >> 4);
        s->g1 += (set1 - s->g1) >> 10;                              /* glide like tape: ease in, */
        s->g2 += (set2 - s->g2) >> 10;
        s->t1 += glide(s->g1 - s->t1);                              /* and never faster than the limit */
        s->t2 += glide(s->g2 - s->t2);
        int32_t m1 = tri(s->lfo1), m2 = tri(s->lfo2);
        if (src >= 21845) m1 = m2 = s->self;
        else if (src >= 10923) m1 = m2 = s->hyp;
        s->dep += (dep_to - s->dep) >> 9;
        const int32_t dp = (depth + (s->dep >> 8)) >> 2;
        int32_t d1 = s->t1 + ((m1 * dp) >> 10);                  /* up to about +-500 samples */
        int32_t d2 = s->t2 + ((m2 * dp) >> 10);
        if (d1 < (2 << 8)) d1 = 2 << 8;
        if (d2 < (2 << 8)) d2 = 2 << 8;
        int32_t y1, y2;
        if (back) {
            if (++s->rv1 >= len1) s->rv1 = 0;
            if (++s->rv2 >= len2) s->rv2 = 0;
            y1 = reverse(a, s->w, s->rv1, len1, k1, d1 - s->t1);
            y2 = reverse(b, s->w, s->rv2, len2, k2, d2 - s->t2);
        } else {
            y1 = tap(a, s->w, d1); y2 = tap(b, s->w, d2);
        }
        s->damp1 += (y1 - s->damp1) >> 1;
        s->damp2 += (y2 - s->damp2) >> 1;
        const int32_t in = buf[n];
        int32_t f1 = s->damp1, f2 = s->damp2;                       /* what gets fed back */
        if (shim) {
            s->sweep++;
            s->sh1 += (octave(a, s->w, d1, s->sweep) - s->sh1) >> 1;
            s->sh2 += (octave(b, s->w, d2, s->sweep) - s->sh2) >> 1;
            f1 = (f1 + 3 * s->sh1) >> 2;
            f2 = (f2 + 3 * s->sh2) >> 2;
        }
        if (col) {
            s->tl1 += ((f1 - s->tl1) * tk) >> 15;
            s->tl2 += ((f2 - s->tl2) * tk) >> 15;
            f1 = col < 0 ? s->tl1 : clamp16(f1 - s->tl1);
            f2 = col < 0 ? s->tl2 : clamp16(f2 - s->tl2);
        }
        int32_t na = soft(in + ((f2 * fb) >> 15));                  /* lines cross-feed */
        int32_t nb = soft(in + ((f1 * fb) >> 15));
        if (s->loop1) {                                             /* freeze: fade into a lossless loop, and out */
            if (frozen) { if (s->fade < FADE) s->fade++; }
            else if (s->fade) s->fade--;
            int32_t i1 = (int32_t)s->w - s->loop1, i2 = (int32_t)s->w - s->loop2;
            const int32_t la = a[i1 < 0 ? i1 + LINE : i1], lb = b[i2 < 0 ? i2 + LINE : i2];
            na += ((la - na) * s->fade) >> 8;
            nb += ((lb - nb) * s->fade) >> 8;
        }
        a[s->w] = (int16_t)na;
        b[s->w] = (int16_t)nb;
        if (++s->w >= LINE) s->w = 0;
        const int32_t wet = (y1 + y2) >> 1;
        s->self += ((wet >> 1) - s->self) >> 6;
        const int32_t loud = (in < 0 ? -in : in) * 256;             /* quick to duck, slow to come back */
        s->env += (loud - s->env) >> (loud > s->env ? 6 : 13);
        int32_t heard = wet;
        if (amt) {
            int32_t lv = (s->env >> 8) * 4;
            if (lv > 32767) lv = 32767;
            heard = (wet * (32767 - lv * amt / 5)) >> 15;
        }
        int32_t out = in + (((heard - in) * mix) >> 15);
        if (drive) {
            const int32_t hot = (soft((out * (gain >> 2)) >> 10) * 3) >> 1;
            out += ((hot - out) * (drive >> 1)) >> 14;
        }
        buf[n] = op1_sat16(out);
    }
    ear_phase[pos % 3] = s->lfo1;
    uint32_t period = (uint32_t)s->t1;                          /* one wag per echo; very short echoes: every 2nd, 4th .. */
    while (period < (4410u << 8)) period <<= 1;                 /* .. so the screen can still show it (10 a second) */
    tail_acc[pos % 3] += OP1_FX_BLOCK << 8;
    while (tail_acc[pos % 3] >= period) tail_acc[pos % 3] -= period;
    tail_phase[pos % 3] = (uint16_t)(tail_acc[pos % 3] / (period >> 13));
}

const op1_fx_t FX_goatdelay = { gd_init, gd_render,
    { OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_LATCH } };

/* ---- screen: the echo ---- */
static void ui_init(void *scr) { (void)scr; }
static void ui_update(void *scr, int dt)
{
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    int16_t k[4];
    op1_fx_knobs_live(k);
    const int pos = op1_fx_screen_pos();
    shift_lock();
    const uint8_t page = op1_fx_page[pos][0];                   /* flips on every blue push */
    if (page_seen[pos] == 255) page_seen[pos] = page;
    else if (page != page_seen[pos]) {
        if (shift_on()) { tilt[pos] ^= 1; op1_fx_page[pos][0] = page_seen[pos]; }
        else page_seen[pos] = page;
    }
    shift_turns(pos);
    const int16_t *raw = op1_fx_knobs(pos);
    int16_t w[8];
    for (int i = 0; i < 8; i++) w[i] = held[i] ? (int16_t)(held[i] - 1) : raw[i];
    for (int i = 0; i < 4; i++) if (held[i]) {                  /* the live value is the nudged one: work it out */
        const int lo = GD_RANGE(i)[0], hi = GD_RANGE(i)[1];
        k[i] = (int16_t)(hi > lo ? ((w[i] - lo) * 32767) / (hi - lo) : w[i]);
    }
    static echo_t e;
    const uint8_t latch = op1_fx_page[pos][3];                 /* flips on every orange push */
    if (latch != latch_seen[pos]) {
        if (shift_on()) {                 /* Shift held: it was the shimmer switch */
            shimmer[pos] ^= 1;
            op1_fx_page[pos][3] = latch_seen[pos];
        } else {
            freeze[pos] = latch;
            latch_seen[pos] = latch;
        }
    }
    const int32_t speed = w[5] > 0 ? w[5] : 4000;              /* what render uses when unset */
    e.time = k[0]; e.fb = k[1]; e.depth = k[2]; e.mix = k[3];
    e.drive = w[6] > 0 ? w[6] : 0;
    e.src = w[7] >= 21845 ? 2 : (w[7] >= 10923 ? 1 : 0);
    int32_t meter = *op1_fx_meter(pos);
    e.sound += ((meter < 0 ? 0 : meter) - e.sound) >> 1;
    e.frozen = freeze[pos] || flipped[pos];
    if (!e.frozen) e.grow += 2600 - (e.time >> 4);                            /* short delays ripple faster */
    e.wob += 120 + (speed >> 4);
    e.lfo = ear_phase[pos % 3];
    if (!e.frozen) e.tail = tail_phase[pos % 3];                              /* freeze holds it mid-air */
    e.shimmer = shimmer[pos];
    e.t++;
    echo_draw(r, &e);
    if (locked) sf_text(r, OP1_Q10(136), OP1_Q10(5), 1536, "LOCKED", 1500, ui_col[2]);
    if (shimmer[pos]) sf_text(r, OP1_Q10(128), OP1_Q10(134), 1536, "SHIMMER", 1500, ui_col[3]);
    if (tilt[pos] && !shift_on()) sf_text(r, OP1_Q10(141), OP1_Q10(18), 1536, "TILT", 1500, ui_col[0]);
    static const char *const division[SYNCS] = { "OFF", "1/16", "1/8", "1/8.", "1/4", "1/2" };
    if (shift_on()) {                                             /* Shift held: show what it does */
        const int c = tone, n = c < 0 ? -c : c;
        char col[6] = { 'D', 'A', 'R', 'K', (char)('0' + n), 0 };
        if (c > 0) { col[0] = 'T'; col[1] = 'H'; col[2] = 'I'; col[3] = 'N'; }
        ui_corner(r, 0, "SYNC", sync_to * 6553, division[sync_to], 0);
        ui_corner(r, 1, "TONE", (c + 5) * 3276, c ? col : "FLAT", 0);
        ui_corner(r, 2, "REVERSE", 0, backwards ? "ON" : "OFF", 0);
        ui_corner(r, 3, "DUCK", duck * 6553, duck ? 0 : "OFF", 0);
        sf_text(r, OP1_Q10(106), OP1_Q10(18), 1536, tilt[pos] ? "PUSH TILT ON" : "PUSH TILT OFF", 1500, ui_col[0]);
        sf_text(r, OP1_Q10(100), OP1_Q10(124), 1536, shimmer[pos] ? "PUSH SHIMMER ON" : "PUSH SHIMMER OFF", 1500, ui_col[3]);
        return;
    }
    static const char *const one[4] = { "TIME", "FEEDBACK", "DEPTH", "MIX" };
    static const char *const two[3] = { "MOD RATE", "DRIVE", "SOURCE" };
    for (int i = 0; i < 4; i++) {
        const int second = i < 3 && op1_fx_page[pos][i];
        int32_t v = second ? w[5 + i] : k[i];
        const char *word = 0;
        if (second && i == 0) v = speed;
        if (!second && i == 0 && sync_to) word = division[sync_to];
        if (second && i == 2) word = e.src == 2 ? "SELF" : (e.src == 1 ? "HYPER" : "TRI");
        ui_corner(r, i, i == 3 && e.frozen ? "FROZEN" : (second ? two[i] : one[i]), v, word, second);
    }
}
const op1_screen_t SCREEN_goatdelay = { ui_init, ui_update };
