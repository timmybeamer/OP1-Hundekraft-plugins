/* ZENCHORD rhythm section: drum machine, bass and chord stabs. The drums are synthesised in the manner of an
 * analogue home organ (falling sine kick, noise snare and hats, a tick for the rim); nothing is sampled.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#define PATTERNS 27                                /* with OFF */
typedef struct {
    const char *name, *kick, *snare, *hat, *rim, *chord, *root, *fifth;    /* x = hit, o = open hat */
    uint8_t per_beat, alternate;                   /* steps to a beat; alternate: every other bar the bass takes the fifth */
    const int8_t *line;                            /* a bass tune, two bars of semitones above the root, or none */
} pattern_t;

#define R_ (-128)                                  /* no new note */
/* DIGI's own bass tune, in the bouncing style of early digital dancehall */
static const int8_t digi_line[32] = {
    0, R_, R_, 12, R_, R_, 7, R_,   0, R_, R_, 10, R_, R_, 7, R_,
    0, R_, R_, 12, R_, R_, 10, R_,  5, R_, 7, R_,  0, R_, R_, R_ };

static const pattern_t pattern[PATTERNS - 1] = {
    { "ROCK",  "x.......x.x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", "................",
               "..x...x...x...x.", "x...............", "........x.......", 4, 0 },
    { "ROCK 2","x.x.....x.x..x..", "....x.......x...", "xxxxxxxxxxxxxxxx", "................",
               "..x...x...x...x.", "x.......x.......", "......x.......x.", 4, 0 },
    { "DISCO", "x...x...x...x...", "....x.......x...", "..o...o...o...o.", "................",
               "..x...x...x...x.", "x.......x.......", "....x.......x...", 4, 0 },
    { "SWING", "x..x..x..x..",     "...x.....x..",     "x..x.xx..x.x",     "............",
               "...x.....x..",     "x.....x.....",     "...x.....x..",     3, 0 },
    { "SLOW",  "x.....x.x...",     "...x.....x..",     "xxxxxxxxxxxx",     "............",
               "xxxxxxxxxxxx",     "x.....x.....",     "........x...",     3, 0 },
    { "BOSSA", "x..xx..xx..xx..x", "................", "x.x.x.x.x.x.x.x.", "x..x..x...x..x..",
               "..x..x....x..x..", "x.............x.", "......x.x.......", 4, 0 },
    { "MARCH", "x.......x.......", "....x.......x.xx", "................", "................",
               "....x.......x...", "x...............", "........x.......", 4, 0 },
    { "WALTZ", "x...........",     "....x...x...",     "x.x.x.x.x.x.",     "............",
               "....x...x...",     "x...........",     "............",     4, 1 },       /* 3/4 */
    { "6/8",   "x.....",           "...x..",           "xxxxxx",           "......",
               ".xx.xx",           "x.....",           "...x..",           3, 0 },
    /*            kick              snare             hat               rim               chord             root              fifth */
    { "REGGAE", "........x.......", "................", "x.x.x.x.x.x.x.x.", "........x.......",
               "..x...x...x...x.", "x.....x...x.....", "............x...", 4, 0 },       /* one drop */
    { "SKA",   "x...x...x...x...", "....x.......x...", "..o...o...o...o.", "................",
               "..x...x...x...x.", "x.......x.......", "....x.......x...", 4, 0 },
    { "DUB",   "x.........x.....", "........x.......", "x.x.x.xxx.x.x.o.", "....x.......x...",
               "....x...........", "x..x..........x.", "......x...x.....", 4, 0 },
    { "REGGAETON","x...x...x...x...", "...x..x....x..x.", "x.x.x.x.x.x.x.x.", "................",
               "..x...x...x...x.", "x.......x.......", "......x.......x.", 4, 0 },
    { "SAMBA", "x..xx..xx..xx..x", "..x..x.x..x..x.x", "xxxxxxxxxxxxxxxx", "x.x..x.x.x..x.x.",
               "..x..x..x.x..x..", "x.......x.......", "....x.......x...", 4, 0 },
    { "CUMBIA","x...x...x...x...", "................", "x.xxx.xxx.xxx.xx", "..x...x...x...x.",
               "..x...x...x...x.", "x.......x.......", "......x.......x.", 4, 0 },
    { "DIGI",  "x.......x.x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", "................",
               "..x...x...x...x.", "................", "................", 4, 0, digi_line },
    { "FUNK",  "x.x.......x..x..", "....x..x.x..x..x", "xxxxxxxxxxxxxxxx", "................",
               "......x.......x.", "x..x......x.....", "........x....x..", 4, 0 },
    { "HIPHOP","x......x.x......", "....x.......x...", "x.x.x.x.x.x.x.x.", "................",
               "........x.......", "x......x.x......", "...........x....", 4, 0 },
    { "BREAKS","x.x.......xx....", "....x..x.x..x..x", "x.x.x.x.x.x.x.o.", "................",
               "..x.......x.....", "x.x.......x.....", ".......x......x.", 4, 0 },
    { "HOUSE", "x...x...x...x...", "....x.......x...", "..o...o...o...o.", ".......x........",
               "..x..x....x..x..", "..x...x...x.....", "..............x.", 4, 0 },
    { "TECHNO","x...x...x...x...", "................", "xxoxxxoxxxoxxxox", "....x.......x...",
               "..........x.....", ".xx..xx..xx..xx.", "................", 4, 0 },
    { "DNB",   "x.x.......x.....", "....x.......x...", "x.x.x.x.x.x.x.x.", ".......x.x......",
               "........x.......", "x.........x.....", "......x.......x.", 8, 0 },   /* double time: 85 BPM on the OP-1 runs it at 170 */
    { "SHUFFLE","x.....x.....",     "...x.....x..",     "x.xx.xx.xx.x",     "............",
               "..x..x..x..x",     "x..x.....x..",     "......x.....",     3, 0 },
    { "TANGO", "x...x...x...x...", "............x.xx", "................", "x...x...x...x.x.",
               "x...x...x...x.x.", "x.....x.x.......", "............x...", 4, 0 },
    { "5/4",   "x.........x.x.......", "....x...x.......x...", "x.x.x.x.x.x.x.x.x.x.", "....................",
               "....x...x.....x.x...", "x...........x.......", "......x.........x...", 4, 0 },
    { "7/8",   "x.....x.x.....",   "....x.....x...",   "x.x.x.x.x.x.x.",   "..............",
               "....x...x...x.",   "x.....x.......",   "........x.....",   4, 0 },
};

static uint32_t r_acc, k_ph, t_ph, rim_ph, noise = 0x1234567u;
static uint8_t r_step = 0xFF, r_bar, bass_fifth, open_hat;
static int8_t bass_tune = R_;                      /* the note of a bass tune that is sounding, or none */
static int32_t k_e, k_inc, s_e, h_e, rim_e, bass_env, chop_env, n_held, n_prev, n_lp, n_count;

static void rhythm_restart(void) { r_step = 0xFF; }

/* once per block, from one voice: move through the bar and let the envelopes fall */
static void rhythm_clock(const pattern_t *p, int32_t beat_len)
{
    int steps = 0;
    while (p->kick[steps]) steps++;
    const uint32_t len = (uint32_t)beat_len / p->per_beat;
    k_e -= k_e >> 6;  s_e -= s_e >> 5;  h_e -= h_e >> (open_hat ? 6 : 3);  rim_e -= rim_e >> 3;
    bass_env -= bass_env >> 7;  chop_env -= (chop_env >> 6) + (chop_env > 0);
    k_inc -= (k_inc - 2680000) >> 4;                           /* the kick falls to about 55 Hz */
    r_acc += 64u << 14;
    if (r_step == 0xFF) { r_step = 0; r_bar = 0; r_acc = 0; }
    else if (r_acc >= len) {
        r_acc -= len;
        if (r_acc >= len) r_acc = 0;
        if (++r_step >= steps) { r_step = 0; r_bar++; }
    } else return;
    if (r_step >= steps) r_step = 0;                           /* the pattern was changed mid-bar */
    const int s = r_step;
    if (p->kick[s] == 'x') { k_e = 30000; k_inc = 7300000; k_ph = 0; }
    if (p->snare[s] == 'x') { s_e = 20000; t_ph = 0; }
    if (p->hat[s] != '.') { open_hat = p->hat[s] == 'o'; h_e = (s % p->per_beat) ? 7000 : 11000; }
    if (p->rim[s] == 'x') { rim_e = 14000; rim_ph = 0; }
    if (p->chord[s] == 'x') chop_env = 26000;
    if (!p->line) bass_tune = R_;
    else if (p->line[(r_bar & 1) * 16 + s] != R_) { bass_tune = p->line[(r_bar & 1) * 16 + s]; bass_env = 30000; }
    if (p->root[s] == 'x') { bass_env = 30000; bass_fifth = p->alternate && (r_bar & 1); }
    if (p->fifth[s] == 'x') { bass_env = 26000; bass_fifth = 1; }
}

/* add one block of drums at 88.2 kHz */
/* make-up gain runs into this: untouched up to three quarters of full scale, four to one above it */
static inline int16_t loud(int32_t x)
{
    if (x > 24000) x = 24000 + ((x - 24000) >> 2);
    else if (x < -24000) x = -24000 + ((x + 24000) >> 2);
    return op1_sat16(x);
}

static void drums(int16_t *out, int32_t gain)
{
    const int16_t *tab = op1_sin_tab();
    for (int n = 0; n < OP1_BLOCK; n++) {
        if (++n_count >= 4) {                                  /* noise at 22 kHz, so it survives the 2:1 down */
            n_count = 0;
            noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
            n_prev = n_held;
            n_held = (int32_t)(noise >> 17) - 16384;
        }
        n_lp += (n_held - n_lp) >> 4;
        k_ph += (uint32_t)k_inc;  t_ph += 8800000u;  rim_ph += 82800000u;          /* 180 Hz and 1.7 kHz */
        int32_t s = (op1_sin_q(tab, (int32_t)(k_ph >> 19)) * k_e) >> 15;
        s += (((n_held - n_lp) + (op1_sin_q(tab, (int32_t)(t_ph >> 19)) >> 2)) * s_e) >> 15;     /* snare */
        s += ((n_held - n_prev) * h_e) >> 16;                                                     /* hat */
        s += (op1_sin_q(tab, (int32_t)(rim_ph >> 19)) * rim_e) >> 16;
        out[n] = loud(out[n] + ((((s >> 1) * gain) >> 15) * 13 >> 2));     /* +10 dB */
    }
}
