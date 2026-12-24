/* BOBBER FET compressor core: 1176-style pushed hard: character and smash over accuracy, fixed threshold, INPUT drives into it. Integers only.
 * Levels are in "octaves" (6.02 dB each), Q16. Copyright (C) 2026 Tim Bran. GPL-3.0-or-later. */
#define OCT(db) ((int32_t)((db) * 65536.0 / 6.0206))     /* constants only: folded by the compiler */

typedef struct { int32_t env, slow, dc_x, dc_y; } bf_state_t;

/* log2 of 1..2^30, Q16 */
static inline int32_t log2_q16(uint32_t v)
{
    if (!v) return 0;
    const int n = 31 - __builtin_clz(v);
    const int32_t f = (int32_t)(n >= 16 ? v >> (n - 16) : v << (16 - n)) - 65536;       /* 0..1 */
    const int32_t h = f >> 1;                                                            /* Q15 */
    const int32_t bend = (h * (32768 - h)) >> 15;                                        /* log curves above the line */
    return (n << 16) + f + ((bend * 22600) >> 15);
}

/* 2^x (x Q16) as mantissa Q14 and whole part */
static inline int32_t exp2_parts(int32_t x, int *whole)
{
    *whole = x >> 16;
    const int32_t f = (x & 0xffff) >> 1;                                                 /* Q15 */
    return 16384 + ((f * (10756 + ((f * 5628) >> 15))) >> 15);
}

static inline uint32_t tau_of(int32_t longest, int32_t knob, int32_t octaves_q16)         /* knob up = faster */
{
    int w;
    const int32_t m = exp2_parts(-(int32_t)(((int64_t)knob * octaves_q16) >> 15), &w);
    const uint32_t t = (uint32_t)(((int64_t)longest * m) >> (14 - w));
    return t ? t : 1;
}

/* one block in place; returns the deepest gain reduction of the block (octaves Q16) */
static int32_t bf_block(bf_state_t *s, int16_t *buf, int len, int32_t input, int32_t output, int32_t attack,
                        int32_t release, int ratio,
                        int dist)                               /* bit 0: even harmonics (2), bit 1: odd (3) */
{
    /* ratio 4 8 12 20 ALL NUKE: share of the overshoot taken off (Q15), threshold, and FET dirt */
    static const int32_t slope[6] = { 27500, 30500, 31800, 32700, 38500, 32760 };
    static const int32_t thresh[6] = { (15 << 16) - OCT(24), (15 << 16) - OCT(22), (15 << 16) - OCT(20),
                                       (15 << 16) - OCT(18), (15 << 16) - OCT(26),
                                       (15 << 16) - OCT(32) };
    const int all = ratio == 4;
    const int32_t in_g = -OCT(12) + (int32_t)(((int64_t)input * OCT(60)) >> 15);         /* -12 .. +48 dB */
    const int32_t out_g = -OCT(24) + (int32_t)(((int64_t)output * OCT(48)) >> 15);       /* -24 .. +24 dB */
    uint32_t ta = tau_of(35, attack, 348800);                                            /* 800 .. 20 us */
    const uint32_t tr = tau_of(30000, release, 341000);                                  /* 680 .. 18 ms */
    if (all) ta = ta * 4 + 8;                                /* all buttons in: the front of a hit slips through */
    const int32_t ka = (int32_t)(65536u / (ta + 1));                                     /* Q16 */
    int32_t kr = (int32_t)((1u << 24) / tr); if (kr < 1) kr = 1;                         /* Q24 */
    int32_t deepest = 0;
    for (int n = 0; n < len; n++) {
        const int32_t x = buf[n];
        const uint32_t mag = (uint32_t)(x < 0 ? -x : x);
        const int32_t over = log2_q16(mag) + in_g - thresh[ratio];
        int32_t want = 0;
        const int32_t knee = OCT(3);
        if (over > knee) want = over;
        else if (over > -knee) { const int32_t u = (over + knee) >> 6; want = (u * u) / (knee >> 10); }   /* soft knee */
        want = (int32_t)(((int64_t)want * slope[ratio]) >> 15);
        if (want > (10 << 16)) want = 10 << 16;
        if (want > s->env) s->env += (int32_t)(((int64_t)(want - s->env) * ka) >> 16);
        else s->env -= (int32_t)(((int64_t)(s->env - want) * kr) >> 24);
        /* programme-dependent release: long loud passages also charge a slower hold */
        if (s->env > s->slow) s->slow += (s->env - s->slow) >> 12;
        else s->slow -= (int32_t)(((int64_t)(s->slow - s->env) * (kr >> 2)) >> 24);
        const int32_t gr = s->env > s->slow ? s->env : s->slow;
        if (gr > deepest) deepest = gr;

        int32_t total = in_g + out_g - gr + (ratio == 5 ? OCT(12) : 0);   /* NUKE: make some of it back */
        if (total > (10 << 16)) total = 10 << 16;
        int w;
        const int32_t m = exp2_parts(total, &w);
        int32_t y = (x * m) >> (14 - w);                    /* Q15, may be well over full scale */
        /* the FET: a little even harmonic that grows with the squeeze, then a soft clip */
        const int32_t c = y > 49151 ? 49151 : (y < -49151 ? -49151 : y);
        int32_t dirt = (gr >> 4) + (all ? 12000 : 5000);
        if (dirt > 16000) dirt = 16000;
        if (dist & 1) dirt += 16000;                       /* DIST 2 */
        const int32_t h = c >> 1;
        int32_t v = c + ((((h * h) >> 15) * dirt) >> 13);
        v += (v * (all ? 5 : 3)) >> 2;                      /* driven into the clip: x1.75, x2.25 with all in */
        if (dist & 2) v *= 3;                              /* DIST 3: much harder into the clip */
        v = v > 49151 ? 49151 : (v < -49151 ? -49151 : v);
        const int32_t a = v >> 1;
        const int32_t cube = (((a * a) >> 15) * a) >> 15;
        v -= (cube * 38836) >> 15;                          /* v - 4/27 v^3: tops out at full scale */
        /* take out the offset the even harmonic makes */
        const int32_t d = v - s->dc_x + s->dc_y - (s->dc_y >> 9);
        s->dc_x = v; s->dc_y = d;
        buf[n] = op1_sat16(d);
    }
    return deepest;
}
