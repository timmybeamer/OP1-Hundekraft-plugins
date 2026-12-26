/* STRIKE's live effects, on the drums only: rolls, echo throw, crush, reverse, tape stop, gate, glitch,
 * half speed, riser, robot, ring and mangle, and a DJ filter.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
enum { P_OFF, P_R8, P_R16, P_R32, P_ECHO, P_CRUSH, P_BACK, P_STOP, P_GATE, P_GLITCH, P_SLOW, P_RISE, P_ROBOT, P_RING, P_MANGLE, PUNCHES };
static const char *const punch_name[PUNCHES] = { "OFF", "ROLL8", "ROL16", "ROL32", "ECHO", "CRUSH", "BACK", "STOP", "GATE", "GLTCH", "SLOW", "RISE", "ROBOT", "RING", "MANGL" };
#define REC 32768
#define ECHO_LEN 44100
typedef struct {
    int16_t *rec, *echo;                  /* REC and ECHO_LEN samples */
    int w, ew, was;
    int start, len, k;                    /* the slice being repeated or run backwards */
    uint32_t read, speed, t;              /* tape stop: Q16 */
    int32_t held, lp1, lp2, wet;          /* wet 0..64: eases in and out */
    int last;
    uint32_t dice;
    int src, mode;                        /* glitch: the piece in hand and what to do with it */
    int16_t comb[196];
    int cw;
} punch_t;

static void punch_reset(punch_t *P, int16_t *mem)
{
    P->rec = mem; P->echo = mem + REC;
    for (int i = 0; i < REC + ECHO_LEN; i++) mem[i] = 0;
    P->w = P->ew = P->was = P->k = 0; P->start = 0; P->len = 1; P->read = P->speed = P->t = 0;
    P->held = P->lp1 = P->lp2 = P->wet = 0; P->last = P_OFF;
    P->dice = 0x2545F491u; P->src = P->mode = P->cw = 0;
    for (int i = 0; i < 196; i++) P->comb[i] = 0;
}

/* a loop point without a tick: fade the first and last 48 samples of the slice */
static inline int32_t edges(int32_t x, int k, int len)
{
    if (k < 48) return (x * k) / 48;
    if (len - k < 48) return (x * (len - k)) / 48;
    return x;
}

static void punch_run(punch_t *P, int32_t *mix, int count, int fx, int filter, int32_t beat_len)
{
    int beat = beat_len >> 14;                                  /* samples in a beat */
    if (beat < 4000) beat = 22050;
    if (fx != P->was) {
        if (fx != P_OFF) {
            int len = fx == P_R8 ? beat / 2 : fx == P_R16 ? beat / 4 : fx == P_R32 ? beat / 8 : beat;
            if (len > REC - 256) len = REC - 256;
            P->len = len; P->k = 0; P->start = P->w - len;       /* the slice just heard */
            if (P->start < 0) P->start += REC;
            P->read = 0; P->speed = 65536; P->t = 0;
            if (fx == P_RISE) P->len = beat / 2 > REC - 256 ? REC - 256 : beat / 2, P->start = (P->w - P->len + REC) % REC;
            if (fx == P_ROBOT) for (int i = 0; i < 196; i++) P->comb[i] = 0;
            P->last = fx;
        }
        P->was = fx;
    }
    static const uint16_t low[10]  = { 17000, 12000, 8600, 6000, 4200, 2900, 2000, 1400, 950, 650 };
    static const uint16_t high[10] = { 500, 900, 1500, 2300, 3300, 4600, 6300, 8600, 11500, 15000 };
    const int n_f = filter < 0 ? -filter : filter;
    const int32_t a = n_f ? (filter < 0 ? low[n_f - 1] : high[n_f - 1]) : 0;
    const uint32_t slow = 65536u / (uint32_t)beat + 1;          /* tape stop takes a beat */
    for (int n = 0; n < count; n++) {
        const int32_t dry = mix[n];
        P->rec[P->w] = op1_sat16(dry >> 1);
        const int use = fx != P_OFF ? fx : P->last;             /* while easing out, keep doing the last thing */
        if (fx != P_OFF) { if (P->wet < 64) P->wet++; } else if (P->wet > 0) P->wet--;
        int32_t wet = dry;
        if (P->wet) {
            if (use >= P_R8 && use <= P_R32) {
                int at = P->start + P->k; if (at >= REC) at -= REC;
                wet = edges(P->rec[at] * 2, P->k, P->len);
                if (++P->k >= P->len) P->k = 0;
            } else if (use == P_BACK) {
                int at = P->start + P->len - 1 - P->k; if (at >= REC) at -= REC; if (at >= REC) at -= REC;
                wet = edges(P->rec[at] * 2, P->k, P->len);
                if (++P->k >= P->len) P->k = 0;
            } else if (use == P_CRUSH) {
                if ((P->t++ % 7u) == 0) P->held = (dry >> 11) * 2048;
                wet = P->held;
            } else if (use == P_STOP) {
                int at = P->start + (int)(P->read >> 16); while (at >= REC) at -= REC;
                /* starts a beat back and slows to nothing */
                wet = (P->rec[at] * 2 * (int32_t)(P->speed >> 8)) >> 8;
                P->read += P->speed;
                if (P->speed > slow) P->speed -= slow; else P->speed = 0;
            } else if (use == P_GATE) {
                const int q = beat / 4, k = P->k;
                wet = k < q / 2 ? (k < 48 ? (dry * k) / 48 : dry) : (k - q / 2 < 48 ? (dry * (48 - (k - q / 2))) / 48 : 0);
                if (++P->k >= q) P->k = 0;
            }
        }
        if (P->wet) {
            if (use == P_GLITCH) {                               /* every sixteenth, another piece another way */
                const int q = beat / 4 > 8000 ? 8000 : beat / 4;
                if (P->k >= q || P->t++ == 0) {
                    P->k = 0;
                    P->dice ^= P->dice << 13; P->dice ^= P->dice >> 17; P->dice ^= P->dice << 5;
                    P->mode = (int)(P->dice & 7u);
                    P->src = (int)(1u + ((P->dice >> 8) % 4u)) * q;                 /* this far back */
                    if (P->src >= REC) P->src = q;
                }
                int i = P->k;
                if (P->mode == 1) i = q - 1 - P->k;                    /* backwards */
                else if (P->mode == 2) i = (P->k * 2) % q;             /* twice as fast */
                else if (P->mode == 3) i = P->k % (q / 4);             /* stuck */
                else if (P->mode == 4) i = P->k >> 1;                  /* dragged */
                int at = P->w - P->src + i; while (at < 0) at += REC; while (at >= REC) at -= REC;
                wet = P->mode == 5 ? 0 : edges(P->rec[at] * 2, P->k, q);
                P->k++;
            } else if (use == P_SLOW) {                           /* half speed: an octave down */
                int at = P->start + (P->k >> 1); while (at >= REC) at -= REC;
                wet = edges(P->rec[at] * 2, P->k, P->len);
                if (++P->k >= P->len) P->k = 0;
            } else if (use == P_RISE) {                           /* a roll that climbs */
                const int at_in = (int)(P->read >> 16);
                int at = P->start + at_in; while (at >= REC) at -= REC;
                wet = edges(P->rec[at] * 2, at_in, P->len);
                P->read += P->speed;
                if ((int)(P->read >> 16) >= P->len) {
                    P->read = 0; P->speed += P->speed >> 3; P->len -= P->len >> 3;
                    if (P->len < 600 || P->speed > 400000) { P->speed = 65536; P->len = beat / 2 > REC - 256 ? REC - 256 : beat / 2; }
                }
            } else if (use == P_ROBOT) {                          /* a short, ringing tube */
                const int32_t back = P->comb[P->cw];
                const int32_t v = (dry >> 3) + ((back * 27000) >> 15);
                P->comb[P->cw] = op1_sat16(v);
                if (++P->cw >= 196) P->cw = 0;
                wet = v * 3;
            } else if (use == P_RING) {                           /* against a wandering tone */
                P->read += 30000000u + (uint32_t)(op1_sin_q(op1_sin_tab(), (int32_t)((P->t++ * 6u) >> 3)) + 32767) * 900u;
                wet = ((dry >> 3) * op1_sin_q(op1_sin_tab(), (int32_t)(P->read >> 19))) >> 11;
            } else if (use == P_MANGLE) {                         /* bits folded over each other */
                int32_t v = dry >> 2;
                if (v > 32767) v = 32767; else if (v < -32767) v = -32767;
                wet = ((v & ~1023) ^ ((v * 8) & 0x3C00)) * 2;
            }
        }
        int32_t out = dry + (((wet - dry) * P->wet) >> 6);
        /* echo: three sixteenths, fed only while ECHO is held, so the tail rings on afterwards */
        int back = P->ew - (beat * 3) / 4; while (back < 0) back += ECHO_LEN;
        const int32_t e = P->echo[back];
        P->echo[P->ew] = op1_sat16((fx == P_ECHO ? out >> 1 : 0) + ((e * 18000) >> 15));
        if (++P->ew >= ECHO_LEN) P->ew = 0;
        out += e * 2;
        if (out > 90000) out = 90000; else if (out < -90000) out = -90000;
        if (a) {
            P->lp1 += (((out - P->lp1) >> 2) * a) >> 13;
            P->lp2 += (((P->lp1 - P->lp2) >> 2) * a) >> 13;
            out = filter < 0 ? P->lp2 : out - P->lp2;
        } else P->lp1 = P->lp2 = out;
        mix[n] = out;
        if (++P->w >= REC) P->w = 0;
    }
}
