/* STRIKE: a synthesised drum machine that runs as an effect, so it keeps playing while you play over it.
 *   blue  : beat (push: swing)
 *   green : which drum (push: put the whole kit on one set of sounds)
 *   white : the sound of the chosen drum, from any kit (push: morph towards the next kit)
 *   orange: drum level (push: play / stop; it starts stopped)
 *   Shift + turn: blue DJ FILTER, green BUSY (fewer or more hits and fills), white TUNE,
 *                 orange PUNCH: chooses a live effect; Shift + push orange
 *                 sets it going, until Shift is let go (or orange is pushed again).
 *   Shift + push: blue FILL, green MUTE or unmute the chosen drum, white bring every drum back.
 * The single-drum mix and the Shift settings are not saved with the sound.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "../../screens/stroke_font.h"
#include "ui.h"
#include "engine.h"
#include "punch.h"
#include "screen.h"
#include "hw.h"

static drums_t st[3];
static view_t view;
static volatile uint8_t from[LANES], sel = 0, busy = 5;
static volatile int16_t tune = 16384;
static int8_t kit_seen = -1;
static volatile uint8_t punch = P_R8, punching = 0;        /* the effect chosen, and whether it is going */
/* a push of orange flips the core's latch flag: without Shift it is play / stop, with Shift the effect */
static uint8_t running[3], seen_flag[3];
static volatile uint8_t muted = 0, fills = 0;      /* drums dropped out; fills asked for */
static uint8_t page_was[3][3], page_known[3];
static volatile int8_t filter = 0;                 /* -10 low-pass .. +10 high-pass */
static punch_t fxs[3];
static volatile int32_t held[8];                   /* word + 1 while Shift is held */
static int16_t base_of_word[8];
static uint8_t held_at[4] = { 0, 1, 2, 3 };
static int16_t *volatile held_w;

static volatile uint8_t locked = 0;                 /* the Shift page held on without Shift */
static int shift_on(void) { return ST_SHIFT || locked; }

/* two quick taps of Shift hold its page on; two more let it go. Called from the screen */
static void shift_lock(void)
{
    static uint8_t was;
    static int down_for, since = 100;
    const int now = ST_SHIFT != 0;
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

static int pick(int32_t q15, int n) { const int v = q15 > 0 ? (q15 * n) >> 15 : 0; return v < n ? v : n - 1; }

static void choose(choice_t *c, const int32_t q0, const int32_t swing, const int32_t morph)
{
    c->beat = pick(q0, BEATS);
    c->swing = pick(swing, 13);
    c->morph = pick(morph, 129);
    c->density = busy; c->tune = tune; c->mute = muted; c->fills = fills;
    for (int l = 0; l < LANES; l++) c->from[l] = from[l];
}

static void st_init(int pos)
{
    drums_t *D = &st[pos % 3];
    locked = 0;
    for (int i = 0; i < 8; i++) held[i] = 0;
    held_w = 0;
    uint8_t *p = (uint8_t *)D;
    for (unsigned i = 0; i < sizeof *D; i++) p[i] = 0;
    muted = 0; page_known[pos % 3] = 0;
    punch_reset(&fxs[pos % 3], (int16_t *)op1_fx_scratch(pos));
    running[pos % 3] = 0;
    seen_flag[pos % 3] = op1_fx_page[pos % 3][3];
}

static void st_render(int pos, int16_t *buf, const int16_t *params)
{
    int16_t p[8];
    for (int i = 0; i < 8; i++) p[i] = held[i] ? (int16_t)(held[i] - 1) : params[i];
    const int all = pick(p[6], KITS);
    if (all != kit_seen) { kit_seen = (int8_t)all; for (int l = 0; l < LANES; l++) from[l] = (uint8_t)all; }
    choice_t c;
    choose(&c, op1_fx_param_q15(p, 0), p[5], p[7]);
    op1_beat_t bc;
    op1_beat_clock(&bc);
    int32_t mix[OP1_FX_BLOCK];
    for (int n = 0; n < OP1_FX_BLOCK; n++) mix[n] = 0;
    const uint8_t flag = op1_fx_page[pos][3];
    if (flag != seen_flag[pos % 3]) {
        seen_flag[pos % 3] = flag;
        if (shift_on()) punching = !punching; else running[pos % 3] = !running[pos % 3];
    }
    const int playing = running[pos % 3];
    drums_run(&st[pos % 3], &c, mix, OP1_FX_BLOCK, bc.len, bc.follows_tape && bc.step > 0, bc.tape_pos, bc.step,
              playing, &view);
    if (!shift_on()) punching = 0;
    punch_run(&fxs[pos % 3], mix, OP1_FX_BLOCK, punching ? punch : P_OFF, filter, view.beat_len);
    const int32_t level = op1_fx_param_q15(p, 3);
    for (int n = 0; n < OP1_FX_BLOCK; n++) {
        int32_t d = mix[n];
        if (d > 90000) d = 90000; else if (d < -90000) d = -90000;
        d = (d * (level >> 2)) >> 14;              /* 6 dB down: it sat well over everything else */
        if (d > 22000) d = 22000 + ((d - 22000) >> 2); else if (d < -22000) d = -22000 + ((d + 22000) >> 2);
        buf[n] = op1_sat16(buf[n] + d);
    }
}

const op1_fx_t FX_strike = { st_init, st_render,
    { OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_LATCH } };

/* the raw word that reads back as this place on a knob */
static int16_t word_for(int i, int32_t q15)
{
    int lo = ST_RANGE(i)[0], hi = ST_RANGE(i)[1];
    if (hi <= lo) { lo = 0; hi = 32767; }
    return (int16_t)(lo + ((q15 * (hi - lo)) >> 15));
}

/* Shift + turn: the knob's word is put back after each nudge */
static void shift_turns(int pos)
{
    int16_t *w = (int16_t *)op1_fx_knobs(pos);
    if (held_w && held_w != w) {                                /* another effect slot */
        if (locked) for (int i = 0; i < 8; i++) if (held[i]) held_w[i] = (int16_t)(held[i] - 1);
        for (int i = 0; i < 8; i++) held[i] = 0;
        held_w = 0; locked = 0;
    }
    for (int k = 0; k < 4; k++) {
        const int j = k, i = k < 3 && op1_fx_page[pos][k] ? 5 + k : k, h = held_at[j];
        if (held[h] && (!shift_on() || i != h)) {
            w[h] = (int16_t)(held[h] - 1); held[h] = 0;
            if (pos != 2) ST_PATCH_FX(pos, w);
        }
        if (!shift_on()) continue;
        if (!held[i]) {
            int lo = 0, hi = 32767;
            if (i < 4 && ST_RANGE(i)[1] > ST_RANGE(i)[0]) { lo = ST_RANGE(i)[0]; hi = ST_RANGE(i)[1]; }
            const int v = w[i], in = (hi - lo) >> 3;
            const int base = v < lo + in ? lo + in : (v > hi - in ? hi - in : v);
            held_at[j] = (uint8_t)i; held_w = w; base_of_word[i] = (int16_t)base;
            held[i] = v + 1;
            w[i] = (int16_t)base;
            continue;
        }
        if (w[i] == base_of_word[i]) continue;
        const int way = w[i] > base_of_word[i] ? 1 : -1;
        if (k == 0) { const int v = filter + way; if (v >= -10 && v <= 10) filter = (int8_t)v; }
        else if (k == 1) { const int v = busy + way; if (v >= 0 && v <= 10) busy = (uint8_t)v; }
        else if (k == 2) { const int v = tune + way * 1024; if (v >= 0 && v <= 32767) tune = (int16_t)v; }
        else { const int v = punch + way; if (v >= 1 && v < PUNCHES) punch = (uint8_t)v; }
        w[i] = base_of_word[i];
        if (pos != 2) ST_PATCH_FX(pos, w);
    }
    if (!shift_on()) held_w = 0;
}

/* Shift + push blue, green or white: the core turns that knob's page over, so turn it back and act */
static void shift_pushes(int pos)
{
    for (int k = 0; k < 3; k++) {
        const uint8_t now = op1_fx_page[pos][k];
        if (page_known[pos] && now != page_was[pos][k] && shift_on()) {
            op1_fx_page[pos][k] = page_was[pos][k];
            if (k == 0) fills++;
            else if (k == 1) muted ^= (uint8_t)(1 << sel);
            else muted = 0;
        } else page_was[pos][k] = now;
    }
    page_known[pos] = 1;
}

static void ui_init(void *scr) { (void)scr; }
static void ui_update(void *scr, int dt)
{
    static art_t art;
    static int last_sel = -1, last_white = -1, last_from = -1;
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    const int pos = op1_fx_screen_pos();
    shift_lock();
    shift_pushes(pos);
    shift_turns(pos);
    int16_t *w = (int16_t *)op1_fx_knobs(pos);
    int16_t p[8];
    for (int i = 0; i < 8; i++) p[i] = held[i] ? (int16_t)(held[i] - 1) : w[i];
    if (!held[1]) sel = (uint8_t)pick(op1_fx_param_q15(p, 1), LANES);
    if (!held[2] && !op1_fx_page[pos][2]) {                     /* white: the chosen drum's own sound */
        const int at = pick(op1_fx_param_q15(p, 2), KITS);
        if (sel != last_sel || from[sel] != last_from) {        /* show that drum's sound on the knob */
            w[2] = word_for(2, (2 * from[sel] + 1) * 32768 / (2 * KITS));
            if (pos != 2) ST_PATCH_FX(pos, w);
            last_white = from[sel];
        } else if (at != last_white) { from[sel] = (uint8_t)at; last_white = at; }
        last_sel = sel; last_from = from[sel];
    } else if (op1_fx_page[pos][2]) last_sel = -1;
    choice_t c;
    choose(&c, op1_fx_param_q15(p, 0), p[5], p[7]);
    op1_beat_t bc;
    op1_beat_clock(&bc);
    look_t u;
    u.punch = shift_on() && punching ? punch : P_OFF; u.armed = punch; u.filter = filter;
    u.mute = muted; u.sel = sel; u.playing = running[pos % 3]; u.shift = shift_on(); u.locked = locked;
    u.bpm = (bc.len >> 14) > 0 ? (2646000 + (bc.len >> 15)) / (bc.len >> 14) : 120;
    for (int i = 0; i < 4; i++) u.page[i] = i < 3 && op1_fx_page[pos][i];
    u.level = (op1_fx_param_q15(p, 3) * 99) >> 15;
    strike_draw(r, &art, &view, &c, &u);
}
const op1_screen_t SCREEN_strike = { ui_init, ui_update };
