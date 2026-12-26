/* STRIKE's drum engine: eight synthesised voices (a swept oscillator and filtered noise each), nine kits to mix from,
 * and the sequencer. No samples. Copyright (C) 2026 Tim Bran.
 * GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "beats.h"

#define KITS 9
enum { W_SINE, W_TRI, W_SQUARE, W_METAL, W_TWIN };          /* twin: two sines, a drum head */
enum { F_LP, F_BP, F_HP };
/* hz: the note it settles on; sweep: how far above it starts; pd: how fast it falls; tone: how much oscillator against
 * noise (0..16); filt: noise filter, its corner; res: 0 (ringing) .. 16 (plain); d: how fast it dies (1 slow .. 400);
 * drive: 8 = clean; level: 0..16; again: extra strikes (a clap); wob: pitch wobble (a bleat);
 * click: a very short burst of noise at the front (beater, stick) */
typedef struct { uint16_t hz, sweep, pd; uint8_t wave, tone, mode; uint16_t filt; uint8_t res; uint16_t d; uint8_t drive, level, again, wob, click; } sound_t;

static const char *const kit_name[KITS] = { "NEON", "DEEP", "GARAGE", "JUNK", "GLITCH", "FARM", "BLIP", "808", "REAL" };
static const sound_t kit[KITS][LANES] = {
 {  /* NEON: tight and modern */
  { 48, 160, 30, W_SINE, 16, F_LP, 2000, 12, 5, 13, 16, 0, 0 },      { 190, 120, 40, W_TRI, 7, F_BP, 3200, 10, 11, 10, 13, 0, 0 },
  { 900, 0, 1, W_SINE, 0, F_BP, 1400, 5, 12, 11, 13, 3, 0 },         { 420, 0, 1, W_METAL, 6, F_HP, 7200, 12, 55, 8, 8, 0, 0 },
  { 420, 0, 1, W_METAL, 6, F_HP, 6800, 12, 8, 8, 8, 0, 0 },          { 95, 80, 20, W_SINE, 15, F_LP, 1200, 12, 9, 10, 12, 0, 0 },
  { 620, 200, 90, W_SQUARE, 13, F_BP, 2400, 8, 30, 8, 8, 0, 0 },     { 200, 2400, 45, W_SINE, 16, F_HP, 4000, 12, 14, 9, 9, 0, 0 } },
 {  /* DEEP: long and low */
  { 42, 90, 22, W_SINE, 16, F_LP, 800, 14, 2, 10, 16, 0, 0 },        { 165, 40, 25, W_SINE, 6, F_BP, 2200, 11, 8, 8, 12, 0, 0 },
  { 800, 0, 1, W_SINE, 0, F_BP, 1100, 7, 8, 8, 12, 3, 0 },           { 320, 0, 1, W_METAL, 3, F_HP, 7000, 13, 70, 8, 7, 0, 0 },
  { 320, 0, 1, W_METAL, 3, F_HP, 6200, 13, 6, 8, 7, 0, 0 },          { 62, 50, 14, W_SINE, 16, F_LP, 700, 13, 4, 9, 13, 0, 0 },
  { 1650, 0, 1, W_SINE, 16, F_BP, 2000, 8, 90, 8, 7, 0, 0 },         { 110, 500, 6, W_TRI, 16, F_LP, 1500, 8, 4, 9, 8, 0, 0 } },
 {  /* GARAGE: dry and punchy */
  { 62, 190, 55, W_SINE, 15, F_LP, 3500, 9, 10, 14, 16, 0, 0 },      { 210, 90, 60, W_TRI, 6, F_BP, 4200, 13, 13, 12, 14, 0, 0 },
  { 900, 0, 1, W_SINE, 0, F_BP, 1800, 6, 18, 12, 12, 2, 0 },         { 530, 0, 1, W_METAL, 2, F_HP, 6400, 10, 45, 10, 8, 0, 0 },
  { 530, 0, 1, W_METAL, 2, F_HP, 5600, 10, 7, 10, 8, 0, 0 },         { 130, 70, 25, W_TRI, 13, F_BP, 900, 10, 13, 12, 12, 0, 0 },
  { 340, 60, 40, W_TRI, 14, F_BP, 1800, 9, 26, 11, 9, 0, 0 },        { 3100, 0, 1, W_METAL, 9, F_HP, 4800, 12, 3, 9, 7, 0, 0 } },
 {  /* JUNK: bins, pans and pipes */
  { 70, 260, 18, W_TRI, 13, F_LP, 1600, 6, 8, 18, 14, 0, 0 },        { 380, 30, 30, W_SQUARE, 8, F_BP, 2600, 3, 14, 16, 11, 0, 0 },
  { 1300, 0, 1, W_METAL, 4, F_BP, 3000, 2, 14, 14, 10, 1, 0 },       { 1900, 0, 1, W_METAL, 10, F_HP, 5200, 6, 40, 12, 7, 0, 0 },
  { 740, 0, 1, W_METAL, 11, F_BP, 4200, 4, 7, 12, 8, 0, 0 },         { 230, 12, 8, W_METAL, 15, F_BP, 800, 3, 10, 14, 10, 0, 0 },
  { 860, 0, 1, W_SQUARE, 14, F_BP, 1700, 2, 22, 10, 8, 0, 0 },       { 510, 900, 70, W_SQUARE, 12, F_BP, 2200, 2, 9, 12, 8, 0, 0 } },
 {  /* GLITCH: clicks and data */
  { 55, 900, 160, W_SINE, 16, F_LP, 5000, 10, 12, 16, 15, 0, 0 },    { 1100, 600, 200, W_SQUARE, 3, F_HP, 3000, 8, 30, 14, 10, 0, 0 },
  { 2000, 0, 1, W_SINE, 0, F_BP, 5000, 2, 30, 14, 10, 4, 0 },        { 6000, 0, 1, W_SQUARE, 4, F_HP, 7200, 6, 160, 10, 8, 0, 0 },
  { 4400, 0, 1, W_METAL, 8, F_HP, 6000, 5, 20, 10, 7, 0, 0 },        { 80, 1400, 60, W_SQUARE, 14, F_LP, 1400, 4, 18, 14, 10, 0, 0 },
  { 2600, 0, 1, W_SINE, 16, F_BP, 2600, 8, 110, 8, 8, 0, 0 },        { 300, 3600, 12, W_SQUARE, 13, F_BP, 3000, 2, 12, 12, 7, 1, 60 } },
 {  /* FARM: hoof, bleat, bell */
  { 58, 130, 40, W_TRI, 14, F_LP, 1100, 8, 9, 14, 16, 0, 0 },        { 430, 40, 6, W_SQUARE, 13, F_BP, 1500, 3, 6, 11, 11, 0, 90 },
  { 700, 0, 1, W_SINE, 0, F_BP, 900, 4, 22, 14, 13, 2, 0 },          { 800, 0, 1, W_SINE, 0, F_HP, 4800, 14, 50, 9, 9, 0, 0 },
  { 800, 0, 1, W_SINE, 1, F_BP, 3600, 5, 9, 9, 9, 0, 0 },            { 180, 220, 45, W_SINE, 15, F_BP, 700, 8, 16, 12, 12, 0, 0 },
  { 560, 0, 1, W_SQUARE, 16, F_BP, 2000, 6, 7, 9, 8, 0, 0 },         { 290, 60, 4, W_SQUARE, 15, F_BP, 1100, 3, 3, 12, 9, 0, 120 } },
 {  /* BLIP: dark, minimal, clicks and soft bleeps */
  { 50, 420, 110, W_SINE, 16, F_LP, 900, 12, 6, 9, 16, 0, 0 },       { 240, 600, 150, W_SINE, 4, F_HP, 4500, 9, 40, 9, 11, 0, 0 },
  { 900, 0, 1, W_SINE, 0, F_BP, 2600, 5, 24, 9, 11, 2, 0 },          { 3000, 0, 1, W_SQUARE, 2, F_HP, 7000, 8, 200, 9, 9, 0, 0 },
  { 3000, 0, 1, W_SINE, 0, F_HP, 5500, 12, 10, 8, 7, 0, 0 },         { 74, 60, 30, W_SINE, 16, F_LP, 600, 13, 14, 9, 14, 0, 0 },
  { 1320, 300, 180, W_SINE, 16, F_BP, 2000, 8, 40, 8, 9, 0, 0 },     { 660, 80, 20, W_TRI, 16, F_LP, 2500, 8, 12, 9, 9, 0, 30 } },
 {  /* 808: the long boom, after the classic analogue box */
  { 46, 110, 70, W_SINE, 16, F_LP, 1500, 12, 2, 11, 16, 0, 0, 5 },   { 178, 40, 60, W_TWIN, 8, F_HP, 1800, 12, 9, 10, 14, 0, 0, 4 },
  { 900, 0, 1, W_SINE, 0, F_BP, 1050, 5, 9, 11, 14, 3, 0 },          { 540, 0, 1, W_METAL, 4, F_HP, 7400, 12, 28, 9, 9, 0, 0 },
  { 540, 0, 1, W_METAL, 4, F_HP, 7000, 12, 5, 9, 8, 0, 0 },          { 82, 45, 14, W_SINE, 16, F_LP, 1000, 12, 4, 9, 13, 0, 0 },
  { 560, 0, 1, W_SQUARE, 16, F_BP, 900, 6, 8, 9, 9, 0, 0 },          { 2450, 0, 1, W_SINE, 16, F_BP, 2500, 8, 60, 9, 10, 0, 0, 3 } },
 {  /* REAL: an acoustic kit, modelled: heads, wires and cymbals */
  { 58, 170, 90, W_SINE, 15, F_LP, 2500, 11, 7, 12, 16, 0, 0, 11 },  { 188, 30, 40, W_TWIN, 6, F_BP, 4600, 14, 8, 11, 15, 0, 0, 9 },
  { 900, 0, 1, W_SINE, 0, F_BP, 1250, 8, 14, 10, 13, 1, 0, 5 },      { 610, 0, 1, W_METAL, 2, F_HP, 7600, 13, 26, 9, 9, 0, 0, 3 },
  { 610, 0, 1, W_METAL, 2, F_HP, 6400, 13, 4, 9, 8, 0, 0, 3 },       { 92, 40, 12, W_TWIN, 14, F_LP, 700, 12, 5, 10, 14, 0, 0, 8 },
  { 158, 60, 14, W_TWIN, 14, F_BP, 900, 12, 7, 10, 13, 0, 0, 8 },    { 830, 0, 1, W_METAL, 7, F_HP, 5200, 14, 3, 8, 6, 0, 0, 4 } } };

typedef struct {
    uint32_t ph, ph2, ph3, ph4, ph5, ph6, rnd, wph;
    int32_t envn, dn, tail;                        /* the noise has its own fall; tail: a clap's last one */
    int32_t env, pe, lp, bp, vel;
    int32_t inc, sweep, mtone, f, q, d, pd, drive, level, wob, click;      /* worked out when struck */
    uint8_t wave, mode, again;
    int16_t wait;
} voice_t;
typedef struct {
    voice_t v[LANES];
    uint32_t acc, hum;                  /* time into the step, 1/16384 samples */
    int32_t step, bar;
    uint8_t started, beat_was;
    uint8_t queue[LANES];               /* strikes still to come in this step */
    uint32_t next[LANES], gap[LANES];
    uint8_t qvel[LANES];
    uint8_t filling, filled, fill_seen;
} drums_t;
/* what the player has chosen */
typedef struct { int beat, swing, morph, density, tune; uint8_t from[LANES], mute, fills; } choice_t;
/* what the screen watches */
typedef struct { uint8_t hits[LANES]; int16_t level[LANES]; uint8_t step, len, beat; uint16_t frac; int32_t beat_len; } view_t;

static int32_t mixi(int32_t a, int32_t b, int32_t m) { return a + (((b - a) * m) >> 7); }     /* m 0..128 */

static void strike(drums_t *D, const choice_t *c, int l, int vel)
{
    voice_t *v = &D->v[l];
    const sound_t *a = &kit[c->from[l]][l], *b = &kit[(c->from[l] + 1) % KITS][l];
    const int32_t m = c->morph;                           /* towards the same drum of the next kit */
    int32_t hz = mixi(a->hz, b->hz, m), sweep = mixi(a->sweep, b->sweep, m);
    const int32_t tune = 256 + (c->tune - 16384) / 90;    /* about 0.3 .. 1.7 */
    hz = (hz * tune) >> 8; sweep = (sweep * tune) >> 8;
    if (hz > 9000) hz = 9000;
    if (sweep > 6000) sweep = 6000;
    v->inc = hz * 97391; v->sweep = (sweep * 97391) >> 15;
    v->pd = mixi(a->pd, b->pd, m);
    v->mtone = mixi(a->tone, b->tone, m);
    int32_t fc = mixi(a->filt, b->filt, m);
    if (fc > 7300) fc = 7300;
    v->f = (fc * 9) >> 1;                                 /* Q15, near enough 2 sin(pi fc / 44100) */
    v->q = 2500 + mixi(a->res, b->res, m) * 1700;
    v->d = mixi(a->d, b->d, m);
    if (!v->rnd) v->rnd = 0x1234567u + (uint32_t)l * 7919u;
    /* no two hits quite alike: a little of level, brightness and length */
    v->rnd ^= v->rnd << 13; v->rnd ^= v->rnd >> 17; v->rnd ^= v->rnd << 5;
    const int32_t h1 = (int32_t)(v->rnd & 255) - 128, h2 = (int32_t)((v->rnd >> 8) & 255) - 128;
    v->f += (v->f * h1) >> 11;                            /* +-6% */
    v->d += (v->d * h2) >> 11;
    vel -= (vel * (int)((v->rnd >> 16) & 255)) >> 11;     /* up to 12% softer */
    v->dn = v->d; v->tail = 0;
    if ((l == 3 || l == 4) && c->from[l] >= 2) vel = (vel * 9) >> 4;     /* GARAGE on: hats about 5 dB down */
    v->drive = mixi(a->drive, b->drive, m);
    v->level = mixi(a->level, b->level, m);
    v->wob = mixi(a->wob, b->wob, m);
    v->click = mixi(a->click, b->click, m) << 10;
    if (l == 0) { v->dn = v->d * 6; v->click += 2 << 10; }              /* kick: the beater's noise is soon gone */
    if (l == 1) { v->dn = v->d - (v->d >> 2); v->d *= 2; v->click += 5 << 10; }   /* snare: short head, longer wires */
    if (l == 2) { v->tail = v->d - (v->d >> 2); v->dn = v->d * 6; v->click += 3 << 10; }  /* clap: claps, then the room */
    if (v->dn < 1) v->dn = 1;
    if (l == 0) v->drive += v->drive >> 2;                              /* a warmer, fuller kick */
    const sound_t *near = m < 64 ? a : b;
    v->wave = near->wave; v->mode = near->mode; v->again = near->again;
    v->env = v->envn = 1 << 30; v->pe = 1 << 30; v->vel = vel; v->wait = 441;
    v->ph = v->ph2 = v->ph3 = v->ph4 = v->ph5 = v->ph6 = 0;
    if (v->again == 0 && v->tail) v->dn = v->tail;
    if (l == 3 && D->v[4].env) { D->v[4].d = D->v[4].dn = 180; }       /* the closed hat shuts the open one */
}

/* add one voice to the mix; returns how loud it is, for the screen */
static int voice_run(voice_t *v, int32_t *mix, int count, const int16_t *tab)
{
    if (v->env < (1 << 18) && v->envn < (1 << 18)) { v->env = v->envn = 0; v->lp = v->bp = 0; return 0; }
    const int32_t gain = (v->level * v->vel) >> 4;        /* Q8-ish: 0 .. 255 */
    for (int n = 0; n < count; n++) {
        if (v->again && --v->wait <= 0) { v->env = v->envn = 1 << 30; v->again--; v->wait = 441; if (!v->again && v->tail) v->dn = v->tail; }
        int32_t inc = v->inc + v->sweep * (v->pe >> 15);
        v->pe -= (v->pe >> 15) * v->pd;
        if (v->wob) { v->wph += 1070000u; inc += (inc >> 15) * ((op1_sin_q(tab, (int32_t)(v->wph >> 19)) * v->wob) >> 10); }
        v->ph += (uint32_t)inc;
        int32_t osc;
        const int cymbal = v->wave == W_METAL && v->mode == F_HP;
        if (cymbal) {                                     /* six squares, spaced as on the old analogue boxes */
            const uint32_t u = (uint32_t)inc;
            v->ph2 += (u >> 2) + (u >> 3);                                   /* .375 */
            v->ph3 += (u >> 1) + (u >> 4);                                   /* .56 */
            v->ph4 += u - (u >> 2) - (u >> 4);                               /* .69 */
            v->ph5 += u - (u >> 5);                                          /* .97 */
            v->ph6 += u + (u >> 1) - (u >> 6);                               /* 1.48 */
            osc = (((v->ph & 0x80000000u) ? -2700 : 2700) + ((v->ph2 & 0x80000000u) ? -2700 : 2700)
                 + ((v->ph3 & 0x80000000u) ? -2700 : 2700) + ((v->ph4 & 0x80000000u) ? -2700 : 2700)
                 + ((v->ph5 & 0x80000000u) ? -2700 : 2700) + ((v->ph6 & 0x80000000u) ? -2700 : 2700));
        }
        else if (v->wave == W_SINE) osc = op1_sin_q(tab, (int32_t)(v->ph >> 19));
        else if (v->wave == W_TRI) { const int32_t s = (int32_t)v->ph >> 15; osc = (s < 0 ? -s : s) * 1 - 32768; osc = osc > 32767 ? 32767 : osc; }
        else if (v->wave == W_SQUARE) osc = v->ph & 0x80000000u ? -20000 : 20000;
        else if (v->wave == W_TWIN) {
            v->ph2 += (uint32_t)inc + ((uint32_t)inc >> 1) + ((uint32_t)inc >> 2) + ((uint32_t)inc >> 4);
            osc = (op1_sin_q(tab, (int32_t)(v->ph >> 19)) * 5 + op1_sin_q(tab, (int32_t)(v->ph2 >> 19)) * 3) >> 3;
        }
        else {                                            /* metal: three squares that do not agree */
            v->ph2 += (uint32_t)inc + ((uint32_t)inc >> 1) - ((uint32_t)inc >> 6);
            v->ph3 += ((uint32_t)inc << 1) + ((uint32_t)inc >> 3);
            osc = (v->ph ^ v->ph2 ^ v->ph3) & 0x80000000u ? -20000 : 20000;
        }
        int32_t s = 0, noisy = 0;
        const int32_t metal = v->mtone > 10 ? 16 : v->mtone + 6;
        if (cymbal || v->mtone < 16) {
            v->rnd ^= v->rnd << 13; v->rnd ^= v->rnd >> 17; v->rnd ^= v->rnd << 5;
            int32_t noise = (int32_t)v->rnd >> 17;        /* +-16384 */
            if (cymbal) noise = (noise * (16 - metal) + osc * metal) >> 4;     /* both through the high filter */
            v->lp += ((v->f >> 1) * v->bp) >> 14;
            const int32_t hp = noise - v->lp - (((v->q >> 1) * v->bp) >> 14);
            v->bp += ((v->f >> 1) * hp) >> 14;
            if (v->bp > 40000) v->bp = 40000; else if (v->bp < -40000) v->bp = -40000;
            if (v->lp > 40000) v->lp = 40000; else if (v->lp < -40000) v->lp = -40000;
            const int32_t fil = v->mode == F_LP ? v->lp : (v->mode == F_BP ? v->bp : hp);
            noisy = (fil * (cymbal ? 16 : 16 - v->mtone)) >> 3;
        }
        if (!cymbal) {
            if (v->wave == W_METAL) s = ((osc - (int32_t)((v->ph & 0x80000000u) ? -9000 : 9000)) * v->mtone) >> 5;
            else s = (osc * v->mtone) >> 4;
        }
        /* each part with its own fall */
        if (noisy > 60000) noisy = 60000; else if (noisy < -60000) noisy = -60000;
        s = ((s * (v->env >> 15)) >> 15) + ((noisy * (v->envn >> 15)) >> 15);
        if (v->click > 64) {
            v->rnd ^= v->rnd << 13; v->rnd ^= v->rnd >> 17; v->rnd ^= v->rnd << 5;
            s += (((((int32_t)v->rnd >> 17) * v->click) >> 14) * (v->envn >> 15)) >> 15;
            v->click -= v->click >> 6;
        }
        s = (s * v->drive) >> 3;                          /* drive into a soft ceiling */
        if (s > 20000) s = 20000 + ((s - 20000) >> 3); else if (s < -20000) s = -20000 + ((s + 20000) >> 3);
        if (s > 30000) s = 30000; else if (s < -30000) s = -30000;
        mix[n] += (s * gain) >> 8;
        v->env -= (v->env >> 15) * v->d;
        v->envn -= (v->envn >> 15) * v->dn;
    }
    return ((v->env > v->envn ? v->env : v->envn) >> 15) * v->vel >> 8;
}

static void queue_hit(drums_t *D, int l, char what, uint32_t step_len)
{
    if (!what || what == '.') return;
    const int times = what == 'r' ? 2 : (what == 't' ? 3 : 1);
    D->queue[l] = (uint8_t)times; D->qvel[l] = what == 'o' ? 90 : 255;
    D->gap[l] = step_len / (uint32_t)times; D->next[l] = 0;
}

/* a new step: read the beat, thinned or filled out by density (0..10, 5 as written) */
static void play_step(drums_t *D, const choice_t *c, uint32_t step_len)
{
    const beat_t *b = &beat[c->beat];
    const int s = D->step, dens = c->density;
    const int fill = dens >= 5 && (D->bar & 3) == 3 && s >= b->len - 4;
    D->hum = D->hum * 1103515245u + 12345u;
    const int die = (int)((D->hum >> 16) & 15);
    /* a fill asked for by hand runs over the last eight steps, then lands on a crash */
    const int left = b->len - s;                          /* 1 .. len */
    const int crash = s == 0 && D->filled;
    if (crash) D->filling = D->filled = 0;
    const int roll = D->filling && left <= 8;
    if (roll) D->filled = 1;
    for (int l = 0; l < LANES; l++) {
        char what = b->lane[l] ? b->lane[l][s] : '.';
        if (dens < 5 && what == 'o' && dens < 4) what = '.';
        if (dens < 4 && (what == 'r' || what == 't')) what = 'x';
        if (dens < 3 && l >= 5) what = '.';
        if (dens < 2 && l == 4) what = '.';
        if (dens < 1 && l == 3 && (s & 3)) what = '.';
        if (dens > 5 && what == '.') {
            if (l == 3 && die < (dens - 5) * 2) what = 'o';
            if (l == 6 && dens > 7 && die == 7) what = 'o';
            if (l == 0 && dens > 8 && die == 11 && (s & 1)) what = 'o';
        }
        if (fill) {
            if (l == 1 && s >= b->len - 2) what = dens > 7 ? 'r' : 'x';
            if (l == 5 && (s == b->len - 4 || s == b->len - 3)) what = 'x';
        }
        if (roll) {
            what = '.';
            if (l == 0 && (left == 8 || left == 4)) what = 'x';
            if (l == 1 && left <= 4) what = left <= 2 ? 'r' : 'x';
            if (l == 6 && (left == 8 || left == 7)) what = 'x';
            if (l == 5 && (left == 6 || left == 5)) what = 'x';
        }
        if (crash && (l == 0 || l == 4)) what = 'x';
        if (c->mute & (1 << l)) what = '.';
        queue_hit(D, l, what, step_len);
    }
}

/* one block of 64 samples. follow: the tape is moving and tape_pos says where we are in the song */
static void drums_run(drums_t *D, const choice_t *c, int32_t *mix, int count, int32_t beat_len, int follow,
                      int32_t tape_pos, int32_t step_clock, int playing, view_t *view)
{
    const beat_t *b = &beat[c->beat];
    if (beat_len <= (1 << 20)) beat_len = 22050 << 14;
    const uint32_t len = (uint32_t)beat_len >> 2;                          /* a sixteenth */
    int swing = b->swing + c->swing; if (swing > 14) swing = 14;           /* in 32nds of a step */
    if (c->fills != D->fill_seen) { D->fill_seen = c->fills; if (playing) D->filling = 1; }
    if (!playing) { D->filling = D->filled = 0; D->started = 0; for (int l = 0; l < LANES; l++) D->queue[l] = 0; }
    else {
        int fire = 0;
        const int32_t odd = (D->step & 1) ? -1 : 1;                       /* the off step comes late */
        const uint32_t this_len = len + odd * (int32_t)((len >> 5) * (uint32_t)swing);
        if (follow) {
            const int32_t s_len = beat_len >> 16;                          /* a sixteenth, in tape samples */
            const int32_t at = s_len > 0 ? tape_pos / s_len : 0;
            const int32_t into = s_len > 0 ? tape_pos - at * s_len : 0;
            const int late = (at & 1) && into < (s_len >> 5) * swing;
            const int32_t a2 = late ? at - 1 : at;
            if (a2 >= 0 && (!D->started || a2 % b->len != D->step || a2 / b->len != D->bar)) {
                D->step = a2 % b->len; D->bar = a2 / b->len; D->acc = (uint32_t)into << 14; fire = 1; D->started = 1;
            } else D->acc += (uint32_t)step_clock;
        } else if (!D->started) { D->started = 1; D->step = 0; D->bar = 0; D->acc = 0; fire = 1; }
        else {
            D->acc += (uint32_t)count << 14;
            if (D->acc >= this_len) {
                D->acc -= this_len; if (D->acc >= len) D->acc = 0;
                if (++D->step >= b->len) { D->step = 0; D->bar++; }
                fire = 1;
            }
        }
        if (D->step >= b->len) D->step = 0;
        if (fire) play_step(D, c, len);
    }
    const int16_t *tab = op1_sin_tab();
    for (int l = 0; l < LANES; l++) {
        if (c->mute & (1 << l)) D->queue[l] = 0;
        if (D->queue[l]) {
            if (D->next[l] < ((uint32_t)count << 14)) {
                strike(D, c, l, D->qvel[l]);
                if (l == 3) D->v[4].env >>= 3;                             /* the closed hat shuts the open one */
                view->hits[l]++; D->queue[l]--; D->next[l] += D->gap[l];
            }
            D->next[l] -= (uint32_t)count << 14;
        }
        view->level[l] = (int16_t)voice_run(&D->v[l], mix, count, tab);
    }
    view->step = (uint8_t)D->step; view->len = b->len; view->beat = (uint8_t)c->beat; view->beat_len = beat_len;
    const uint32_t q = len >> 8;
    view->frac = (uint16_t)(q ? (D->acc / q > 255 ? 255 : D->acc / q) : 0);
}
