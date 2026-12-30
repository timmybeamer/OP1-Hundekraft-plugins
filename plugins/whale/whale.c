/* WHALE: a performance bass synth. Deep sub, nine wild filters and a short, choppy arpeggio on the keys you hold.
 *   blue  : cutoff          (push: wave, sine - saw - square - growl)
 *   green : resonance       (push: filter, LOW ACID BAND TALK COMB FOLD LADDER CRUSH SCREAM)
 *   white : arpeggio speed, OFF 1/8 1/8T 1/16 1/16T 1/32   (push: chop, how short each note is)
 *   orange: level           (push: sub HOLDs under the arpeggio, or CHOPs with it)
 *   Shift + turn: blue PATTERN, green WOBBLE, white SUB level, orange DRIVE.
 *   Shift + push blue: GLIDE, off / short / long.    green: ROLL, the arpeggio at double speed until Shift is let go.
 *   Shift + push white: GROOVE, off / swing / hard swing / accent / both.
 *   Shift + push orange: DIVE, the whole thing sinks until Shift is let go.
 *   Tap Shift twice to lock the Shift page on; tap twice again to leave it.
 * SUB turns both ways from off: right is SPKR (with a quieter octave so a small speaker carries it),
 * left is LINE (a low sine with a little harmonic, no octave).
 * Shift settings and the sub switch are not saved with the sound.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "../../screens/stroke_font.h"
#include "art.h"
#include "tab.h"

#define TYPES 9
#define RATES 6
#define INNER (OP1_BLOCK / 2)           /* worked out at 44.1 kHz and filled in */
#define COMB 1024

typedef struct { uint32_t vtable; } whale_voice_t;
typedef struct {
    uint32_t ph1, ph2, ph3, sph, gph;
    int32_t low, band, low2, band2, f, fenv, gate, sgate, prev, cw, rel;
    int32_t loud;                               /* 32767, less for an unaccented note */
    uint32_t cph; int32_t hold;                 /* CRUSH: its own clock and the sample it is sitting on */
    uint32_t gl;                                /* where a glide has got to, 0 = not gliding */
} vs_t;
static vs_t vs[OP1_VOICES];
static int16_t comb[OP1_VOICES][COMB];
static volatile uint8_t down[OP1_VOICES];
static uint8_t age[OP1_VOICES], oct_up[OP1_VOICES], rest;
#define PATTERNS 20
static uint32_t pitch[OP1_VOICES];
static volatile int16_t level[OP1_VOICES];
static uint32_t seen_mask, pos;
static int32_t last_step = -1, period;          /* period 0: no arpeggio */
static int cur = -1, lowest = -1;
static volatile uint32_t steps;                 /* counts arpeggio notes, for the screen */
static volatile uint32_t blocks;
static volatile int8_t subl = 8;                /* sub level: above 0 for the speaker, below 0 for line out */
static volatile uint8_t pattern, wobble, drive = 1, sub_hold = 1, diving;
static volatile uint8_t glide, groove, rolling, locked;
static uint32_t st_start, st_len, last_pitch;   /* the step in hand, and the last pitch heard */
static volatile int32_t dive;                   /* 0 .. 32767 */

#ifndef WH_SHIFT
#define WH_SHIFT (*(volatile uint8_t *)0x01DD7F78)
#define WH_SLOT ((volatile int *)0xFF8016D4)
#define WH_PATCH_KNOBS(slot, w) (((void (*)(void *, const int16_t *))0x01A00D14)((void *)(0x01DDD7E8 + (slot) * 0x38), (w)))
#endif
static volatile int32_t held[8];                /* word + 1 while Shift is held */
static int16_t base_of_word[8];
static uint8_t held_at[4] = { 0, 1, 2, 3 };
static int8_t held_slot;
#define WORD(params, i) (held[i] ? held[i] - 1 : (params)[i])

static int pick(int32_t q15, int n) { const int v = q15 > 0 ? (q15 * n) >> 15 : 0; return v < n ? v : n - 1; }
static inline int32_t clampi(int32_t v, int32_t m) { return v > m ? m : (v < -m ? -m : v); }

static void wh_note_on(void *self, const int16_t *params)
{
    (void)params;
    const int i = op1_voice_index(self);
    vs_t *s = &vs[i];
    s->ph1 = 0; s->ph2 = 0x55555555u; s->ph3 = 0; s->sph = 0; s->gph = 0;
    s->low = s->band = s->low2 = s->band2 = s->prev = 0; s->f = 0; s->fenv = 32767; s->gate = 0; s->sgate = 0; s->cw = 0; s->rel = 32767; s->loud = 32767; s->cph = 0; s->hold = 0; s->gl = glide ? last_pitch : 0;
    for (int n = 0; n < COMB; n++) comb[i][n] = 0;
    int others = 0;
    for (int j = 0; j < OP1_VOICES; j++) if (j != i && down[j]) others = 1;
    if (!others) { pos = 0; last_step = -1; }           /* the first key starts the arpeggio */
    down[i] = 1; pitch[i] = 0; oct_up[i] = 0;
}
static void wh_note_off(void *self) { down[op1_voice_index(self)] = 0; }

/* once per block, before any voice: the clock, and which voice the arpeggio is on */
static void new_block(const int rate)
{
    blocks++;
    for (int k = 0; k < OP1_VOICES; k++) if (age[k] < 255) age[k]++;

    int list[OP1_VOICES], n = 0;
    for (int j = 0; j < OP1_VOICES; j++) {
        if (!down[j] || age[j] > 3 || !pitch[j]) continue;
        int k = n++;
        while (k > 0 && pitch[list[k - 1]] > pitch[j]) { list[k] = list[k - 1]; k--; }
        list[k] = j;
    }
    if (n) lowest = list[0];

    op1_beat_t bc;
    op1_beat_clock(&bc);
    const int32_t len = (bc.len > (1 << 20) ? bc.len : 22050 << 14) >> 6;       /* a quarter note */
    pos += 16384u;                                                             /* 64 samples at 44.1 kHz */
    if (bc.len > 0 && bc.step > 0) {                                           /* tape rolling: sit on its beat */
        const int32_t within = len - (bc.next >> 6);
        uint32_t k = pos - pos % (uint32_t)len + (uint32_t)(within > 0 ? within : 0);
        if ((int32_t)(pos - k) > (len >> 1)) k += (uint32_t)len;
        else if ((int32_t)(k - pos) > (len >> 1) && k >= (uint32_t)len) k -= (uint32_t)len;
        pos = k;
    }
    static const uint8_t div[RATES] = { 1, 2, 3, 4, 6, 8 };
    period = rate ? len / (div[rate] << rolling) : 0;
    if (!period) { cur = -1; return; }
    /* swing: every other step starts late */
    const uint32_t two = 2u * (uint32_t)period, in = pos % two;
    const uint32_t late = groove == 1 || groove == 4 ? (uint32_t)period / 5u : (groove == 2 ? (uint32_t)period / 3u : 0);
    const int odd = in >= (uint32_t)period + late;
    const int32_t step = (int32_t)(pos / two) * 2 + odd;
    st_start = pos - in + (odd ? (uint32_t)period + late : 0);
    st_len = odd ? (uint32_t)period - late : (uint32_t)period + late;
    if (!n) return;                                   /* all let go: the last note rings out alone */
    int held_cur = 0;
    for (int k = 0; k < n; k++) if (list[k] == cur) held_cur = 1;
    if (step == last_step && held_cur) return;
    last_step = step;
    int at = 0, up = 0;
    rest = 0;
    const uint32_t roll = ((uint32_t)step * 2654435761u) >> 16;            /* the same dice each time round */
    const int k = step % n, r = n - 1;
    switch (pattern) {
    case 1:  at = r - k; break;                                                                  /* down */
    case 2:  { const int round = n > 1 ? 2 * r : 1, j = step % round; at = j < n ? j : round - j; break; }
    case 3:  at = (int)(roll % (uint32_t)n); break;                                              /* random */
    case 4:  at = k; up = (step / n) & 1; break;                                                 /* octave */
    case 5:  at = (step >> 1) % n; break;                                                        /* twice */
    case 6:  at = (step / 3) % n; break;                                                         /* thrice */
    case 7:  at = (step >> 1) % n; up = step & 1; break;                                         /* each note low, high */
    case 8:  at = (((step % (2 * n)) >> 1) + (step & 1)) % n; break;                             /* pairs */
    case 9:  at = (step & 1) && r ? 1 + (step >> 1) % r : 0; break;                              /* pedal on the bottom */
    case 10: at = (step & 1) && r ? (step >> 1) % r : r; break;                                  /* pedal on the top */
    case 11: at = (k & 1) ? r - (k >> 1) : k >> 1; break;                                        /* from the outside in */
    case 12: at = ((step >> 1) + (step & 1) * 2) % n; break;                                     /* skip */
    case 13: at = k; up = (step / n) % 3; break;                                                 /* climb three octaves */
    case 14: at = r - k; up = 2 - (step / n) % 3; break;                                         /* fall three octaves */
    case 15: { static int walk; static uint32_t dice_ = 9u; walk += ((dice_ = dice_ * 1103515245u + 12345u) & 0x40000000u) ? 1 : -1;                                     /* drunk */
               if (walk < 0) walk = n > 1; if (walk >= n) walk = n > 1 ? n - 2 : 0; at = walk; break; }
    case 16: { const int j = step & 7; rest = !(j == 0 || j == 3 || j == 6);                     /* 3-3-2 */
               at = ((step >> 3) * 3 + j / 3) % n; break; }
    case 17: rest = (step & 3) == 1; at = (step >> 2) % n; break;                                /* gallop */
    case 18: { const uint32_t d = (((uint32_t)(step & 15) + 7u) * 2654435761u) >> 20;            /* morse */
               rest = (d & 3) == 0; at = k; up = (d & 12) == 12; break; }
    case 19: rest = (roll & 7) < 2; at = (int)((roll >> 3) % (uint32_t)n); up = (int)((roll >> 9) % 3u); break;   /* chaos */
    default: at = k;
    }
    cur = list[at]; oct_up[cur] = (uint8_t)up;
    const int soft = groove >= 3 && !((0x49 >> (step & 7)) & 1);          /* accents fall 3-3-2 */
    vs[cur].fenv = soft ? 6000 : 32767;
    vs[cur].loud = soft ? 17000 : 32767;
    vs[cur].gl = glide ? last_pitch : 0;
    steps++;
}

static void wh_render(void *self, int16_t *out, const int16_t *params)
{
    const int i = op1_voice_index(self);
    vs_t *s = &vs[i];
    const int16_t *tab = op1_sin_tab();
    const int rate = pick(WORD(params, 2), RATES);
    if (seen_mask & (1u << i)) seen_mask = 0;
    if (!seen_mask) {
        new_block(rate);
        if (diving) { dive += 40; if (dive > 32767) dive = 32767; }
        else { dive -= 40; if (dive < 0) dive = 0; }    /* swoops back up as slowly as it went down */
    }
    seen_mask |= 1u << i;
    age[i] = 0;
    pitch[i] = (uint32_t)OP1_PITCH_INC[0];
    level[i] = OP1_VOICE_ENV[OP1_BLOCK - 1] > 0 ? OP1_VOICE_ENV[OP1_BLOCK - 1] : 0;

    /* who sounds: every voice with no arpeggio; otherwise the arpeggio's, plus the lowest key's held sub */
    int plays = 1, open = 1;
    if (period) {
        plays = cur == i;
        const int32_t chop = WORD(params, 7) > 0 ? WORD(params, 7) : 0;
        const int32_t sl = (int32_t)st_len;
        int32_t lit = (sl >> 4) + (int32_t)(((int64_t)(sl - (sl >> 3)) * chop) >> 15);
        if (glide && lit < sl - (sl >> 2)) lit = sl - (sl >> 2);        /* a slide needs a longer note */
        open = plays && !rest && (int32_t)(pos - st_start) < lit;
    }
    const int subs = !period ? i == lowest || !down[i] : (sub_hold ? i == lowest : plays);
    const int sub_open = !period || sub_hold || open;
    if ((!plays && !subs && !s->gate && !s->sgate) || (!down[i] && !s->rel)) {             /* silent: nothing to work out */
        for (int n = 0; n < OP1_BLOCK; n++) out[n] = 0;
        s->prev = 0;
        return;
    }

    const int type = pick(WORD(params, 6), TYPES);
    const int32_t wave = WORD(params, 5) > 0 ? WORD(params, 5) : 0;
    const int32_t reso = WORD(params, 1) > 0 ? WORD(params, 1) : 0;
    const int32_t gain = (WORD(params, 3) * op1_voice_vel_gain(self)) >> 15;

    /* cutoff: the knob, the snap on each note, the wobble and the dive */
    int32_t cut = WORD(params, 0);
    cut += (s->fenv * (type == 1 ? 17000 : 9000)) >> 15;
    s->fenv -= s->fenv >> 6;
    if (wobble) {
        op1_beat_t bc;
        op1_beat_clock(&bc);
        const uint32_t len = (uint32_t)((bc.len > (1 << 20) ? bc.len : 22050 << 14) >> 6) >> (wobble - 1);
        const int32_t ph = (int32_t)((pos % len) / (len >> 8));          /* 0..255 */
        const int32_t tri = ph < 128 ? ph : 255 - ph;                    /* 0..127 */
        cut += (tri - 80) * 190;
    }
    cut -= dive >> 1;
    cut = cut < 0 ? 0 : (cut > 32767 ? 32767 : cut);
    const int ci = cut >> 10;
    const int32_t ft = cut_tab[ci] + (((cut_tab[ci + 1] - cut_tab[ci]) * (cut & 1023)) >> 10);
    if (!s->f) s->f = ft;
    s->f += (ft - s->f) >> 1;
    const int32_t f = s->f;
    const int32_t q = 22000 - ((reso * 20600) >> 15);                    /* damping, Q14 */
    const int32_t va = (cut * 4) >> 15, vf = (cut * 4) & 32767;          /* TALK: cutoff walks the vowels */
    const int32_t fa = vowel[va][0] + (((vowel[va + 1][0] - vowel[va][0]) * (vf >> 1)) >> 14);
    const int32_t fb_ = vowel[va][1] + (((vowel[va + 1][1] - vowel[va][1]) * (vf >> 1)) >> 14);
    int delay = 40000 / (cut_tab[ci] / 3 + 20);                          /* COMB: cutoff tunes it */
    delay = delay > COMB - 2 ? COMB - 2 : (delay < 8 ? 8 : delay);
    const int32_t comb_fb = 16000 + ((reso * 15500) >> 15);
    const int32_t push = 8 + drive * 3 + (type == 1 ? 6 : 0);
    const int32_t talk_q = 5500 - ((reso * 4900) >> 15);                 /* TALK: soft vowels to very vocal */
    const int32_t lf = f > 26000 ? 26000 : f;                            /* LADDER */
    const int32_t lk = (reso * (15000 - (lf >> 3))) >> 15;               /* feedback, Q12: eased off up high */
    const uint32_t crush_step = (uint32_t)f << 17;                       /* CRUSH: cutoff is the sample rate, */
    const int32_t crush_mask = ~((1 << ((reso * 11) >> 15)) - 1);        /* resonance takes bits away */

    /* pitch: an octave under the keys, and the sub an octave under that where there is room */
    uint32_t base = pitch[i] << oct_up[i];                     /* the voice: an octave under the key */
    if (s->gl && glide && plays) {                                       /* slide in from the last note */
        const int32_t gap = (int32_t)((base >> 8) - (s->gl >> 8));
        s->gl += (uint32_t)((gap >> (glide == 1 ? 4 : 6)) * 256);
        base = s->gl;
    }
    const uint32_t heard = base >> oct_up[i];
    if (plays && open) last_pitch = base;
    base -= (base >> 15) * (uint32_t)(dive >> 1);
    uint32_t low = period && sub_hold ? pitch[i] : heard;        /* sph moves low/2: two octaves under the key */
    while (low && low < 6820000u) low <<= 1;    /* but never under 35 Hz, where it cannot be heard */
    low -= (low >> 15) * (uint32_t)(dive >> 1);
    const int32_t suba = (subl < 0 ? -subl : subl) * 3200;
    const int octave = subl > 0;                 /* the octave above helps a small speaker; line out has no need */
    /* LINE: a sine with a touch of harmonics and no octave, added after the drive and clipping so nothing bends it; the rest makes room for it */
    const int32_t pure = subl < 0 ? (suba * 15) >> 4 : 0;
    int32_t room = 32767 - ((pure * (gain >> 3)) >> 12);
    if (room < 10000) room = 10000;              /* the rest never goes quieter than this */

    int32_t prev = s->prev, g = s->gate, sg = s->sgate, bl = s->low, bb = s->band, bl2 = s->low2, bb2 = s->band2;
    int cw = s->cw;
    int32_t rel = s->rel;
    for (int n = 0; n < INNER; n++) {
        int32_t y = 0, clean = 0;
        if (g || open) {
            s->ph1 += base; s->ph2 += base + (base >> 8); s->ph3 += base - (base >> 8);
            const int32_t saw = (((int32_t)s->ph1 >> 18) + ((int32_t)s->ph2 >> 18) + ((int32_t)s->ph3 >> 18));
            /* the wave knob walks sine - saw (three, a little apart) - square - growl */
            const int32_t sq = (s->ph1 & 0x80000000u ? -11000 : 11000) + (s->ph2 & 0x80000000u ? -7000 : 7000);
            const int32_t sine = op1_sin_q(tab, (int32_t)(s->ph1 >> 19)) >> 1;
            int32_t x;
            if (wave < 10923) x = sine + (((saw - sine) >> 2) * ((wave * 3) >> 1) >> 12);
            else if (wave < 21846) x = saw + (((sq - saw) >> 2) * (((wave - 10923) * 3) >> 1) >> 12);
            else {                                                       /* growl: a sine bent by its own octave */
                const int32_t m = op1_sin_q(tab, (int32_t)(s->ph2 >> 18)), bend = ((wave - 21846) * 3) >> 1;
                const int32_t gr = op1_sin_q(tab, (int32_t)(s->ph1 >> 19) + ((m * (bend >> 2)) >> 15)) >> 1;
                x = sq + (((gr - sq) >> 2) * bend >> 12);
            }
            if (type == 3) {                                             /* TALK: two peaks */
                int32_t h = (x * 128) - bl - ((talk_q * (bb >> 9)) >> 5);
                bb = clampi(bb + ((fa * (h >> 9)) >> 6), 12000000); bl = clampi(bl + ((fa * (bb >> 9)) >> 6), 12000000);
                h = (x * 128) - bl2 - ((talk_q * (bb2 >> 9)) >> 5);
                bb2 = clampi(bb2 + ((fb_ * (h >> 9)) >> 6), 12000000); bl2 = clampi(bl2 + ((fb_ * (bb2 >> 9)) >> 6), 12000000);
                y = (bb + bb2) >> 8;
            } else if (type == 4) {                                      /* COMB */
                int r = cw - delay; r &= COMB - 1;
                y = clampi((x >> 1) + ((comb[i][r] * comb_fb) >> 15), 30000);
                comb[i][cw] = (int16_t)y; cw = (cw + 1) & (COMB - 1);
            } else if (type == 6) {                                      /* LADDER: four poles and the loop round them */
                const int32_t in = clampi(x + (((x >> 2) * lk) >> 12) - (((bb2 >> 7) * lk) >> 12), 30000) * 128;
                bl = clampi(bl + ((lf * ((in - bl) >> 9)) >> 6), 12000000);
                bb = clampi(bb + ((lf * ((bl - bb) >> 9)) >> 6), 12000000);
                bl2 = clampi(bl2 + ((lf * ((bb - bl2) >> 9)) >> 6), 12000000);
                bb2 = clampi(bb2 + ((lf * ((bl2 - bb2) >> 9)) >> 6), 12000000);
                y = ((bb2 >> 7) * 3) >> 1;
            } else if (type == 7) {                                      /* CRUSH */
                const uint32_t was_ph = s->cph;
                s->cph += crush_step;
                if (s->cph < was_ph) s->hold = x & crush_mask;
                y = s->hold;
            } else if (type == 8) {                                      /* SCREAM: the peak fed back, clipping */
                const int32_t back = ((clampi(bb >> 6, 14000)) * (reso >> 9)) >> 5;
                const int32_t in = clampi(x * 2 + back, 18000) * 128;
                const int32_t h = in - bl - ((9000 * (bb >> 9)) >> 5);
                bb = clampi(bb + ((f * (h >> 9)) >> 6), 3000000);
                bl = clampi(bl + ((f * (bb >> 9)) >> 6), 3000000);
                y = clampi((bb >> 7) + (bl >> 8), 17000);
            } else {
                const int32_t h = (x * 128) - bl - ((q * (bb >> 9)) >> 5);
                bb = clampi(bb + ((f * (h >> 9)) >> 6), 12000000);
                bl = clampi(bl + ((f * (bb >> 9)) >> 6), 12000000);
                y = type == 2 ? bb >> 7 : bl >> 7;
                if (type == 5) {                                         /* FOLD: drive it over and back */
                    int32_t z = (y * (16 + (reso >> 10))) >> 4;
                    z = (z + 16384) & 65535;
                    y = (z < 32768 ? z : 65535 - z) - 16384;
                }
            }
            y = (clampi(y, 60000) * push) >> 3;
            if (y > 16000) y = 16000 + ((y - 16000) >> 3); else if (y < -16000) y = -16000 + ((y + 16000) >> 3);
            y = clampi(y, 24000);
        }
        if (open) { g += 512; if (g > 32767) g = 32767; } else { g -= 256; if (g < 0) g = 0; }    /* 1.5 and 3 ms */
        y = (y * g) >> 15;
        if (subs && sub_open) { sg += 256; if (sg > 32767) sg = 32767; } else { sg -= 128; if (sg < 0) sg = 0; }
        if (sg) {
            s->sph += low >> 1;
            if (octave) {
                /* the deep sine, rounded off towards a square, with a little of the octave above so it is heard */
                const int32_t deep = clampi(op1_sin_q(tab, (int32_t)(s->sph >> 19)) * 2, 26000);
                const int32_t u = deep + ((op1_sin_q(tab, (int32_t)(s->sph >> 18)) * 3) >> 3);
                y += (((u * suba) >> 15) * sg) >> 15;
            } else {
                /* a sine leaned gently towards a square: about a tenth of third harmonic, so the ear can find it */
                const int32_t a = op1_sin_q(tab, (int32_t)(s->sph >> 19));
                const int32_t lean = (a * (49152 - (((a * a) >> 15) >> 1))) >> 15;
                clean = (((lean * pure) >> 15) * sg) >> 15;
            }
        }
        int32_t o = (clampi(y, 60000) * (gain >> 3)) >> (period ? 11 : 12);    /* one note at a time can be louder */
        if (o > 22000) o = 22000 + ((o - 22000) >> 2); else if (o < -22000) o = -22000 + ((o + 22000) >> 2);
        if (pure) {
            o = ((o * (room >> 1)) >> 14) + ((clean * (gain >> 3)) >> 12);
            if (o > 29000) o = 29000 + ((o - 29000) >> 2); else if (o < -29000) o = -29000 + ((o + 29000) >> 2);
        }
        o = clampi(o, 32000);
        if (!down[i]) { rel -= 8; if (rel < 0) rel = 0; }          /* key up: gone in under a tenth of a second */
        o = (o * rel) >> 15;
        o = (o * s->loud) >> 15;
        out[2 * n] = (int16_t)((prev + o) >> 1); out[2 * n + 1] = (int16_t)o; prev = o;
    }
    s->prev = prev; s->gate = g; s->sgate = sg; s->low = bl; s->band = bb; s->low2 = bl2; s->band2 = bb2; s->cw = cw; s->rel = rel;
}

const op1_engine_t ENGINE_whale = { wh_note_on, wh_render, wh_note_off,
    { OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_PAGE } };

/* ---- screen ---- */
static int shifted(void) { return WH_SHIFT || locked; }

/* two quick taps of Shift hold its page on */
static void shift_lock(void)
{
    static uint8_t was;
    static int down_for, since = 100;
    const int now = WH_SHIFT != 0;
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

/* Shift + push blue, green or white: the core turns that knob's page over, so turn it back and act */
static void shift_pushes(void)
{
    static uint8_t was[3], known;
    for (int k = 0; k < 3; k++) {
        const uint8_t now = op1_eng_page[k];
        if (known && now != was[k] && shifted()) {
            op1_eng_page[k] = was[k];
            if (k == 0) glide = (uint8_t)((glide + 1) % 3);
            else if (k == 1) rolling ^= 1;
            else groove = (uint8_t)((groove + 1) % 5);
        } else was[k] = now;
    }
    known = 1;
}

static void shift_turns(void)
{
    const int slot = *WH_SLOT & 7;
    int16_t *w = (int16_t *)op1_synth_knobs(slot);
    for (int j = 0; j < 4; j++) {
        const int i = j < 3 && op1_eng_page[j] ? 5 + j : j;
        const int h = held_at[j];
        if (held[h] && slot != held_slot) held[h] = 0;
        if (held[h] && (!shifted() || i != h)) { w[h] = (int16_t)(held[h] - 1); held[h] = 0; WH_PATCH_KNOBS(slot, w); }
        if (!shifted()) continue;
        if (!held[i]) {
            const int v = w[i], base = v < 4000 ? 4000 : (v > 28000 ? 28000 : v);
            held_at[j] = (uint8_t)i; held_slot = (int8_t)slot; base_of_word[i] = (int16_t)base;
            held[i] = v + 1;
            w[i] = (int16_t)base;
            continue;
        }
        if (w[i] == base_of_word[i]) continue;
        const int way = w[i] > base_of_word[i] ? 1 : -1;
        if (j == 0)      { const int v = pattern + way; if (v >= 0 && v < PATTERNS) pattern = (uint8_t)v; }
        else if (j == 1) { const int v = wobble + way;  if (v >= 0 && v <= 4) wobble = (uint8_t)v; }
        else if (j == 2) { const int v = subl + way;    if (v >= -10 && v <= 10) subl = (int8_t)v; }
        else             { const int v = drive + way;   if (v >= 0 && v <= 10) drive = (uint8_t)v; }
        w[i] = base_of_word[i];
        WH_PATCH_KNOBS(slot, w);
    }
}

/* Fewer turns: the two selectors (arp speed, filter) move one place per click, the rest go several times faster.
 * A big jump is a sound being loaded, not a turn, and is left alone. */
static int32_t last_word[8];                    /* word + 1, 0 = not seen yet */
static int last_slot = -1;
static void quick_turns(void)
{
    const int slot = *WH_SLOT & 7;
    int16_t *w = (int16_t *)op1_synth_knobs(slot);
    if (shifted() || slot != last_slot) {
        for (int i = 0; i < 8; i++) last_word[i] = 0;
        last_slot = slot;
        if (shifted()) return;
    }
    int changed = 0;                            /* several words at once: a sound was loaded */
    for (int i = 0; i < 8; i++) if (i != 4 && last_word[i] && w[i] != last_word[i] - 1) changed++;
    if (changed > 1) for (int i = 0; i < 8; i++) last_word[i] = 0;
    for (int k = 0; k < 4; k++) {
        const int i = k < 3 && op1_eng_page[k] ? 5 + k : k;
        const int was = last_word[i] - 1, now = w[i], d = now - was;
        if (!last_word[i] || d > 2500 || d < -2500 || (d < 32 && d > -32)) { last_word[i] = now + 1; continue; }
        int v;
        if (i == 2 || i == 6) {
            const int n = i == 2 ? RATES : TYPES;
            v = pick(was, n) + (d > 0 ? 1 : -1);
            v = v < 0 ? 0 : (v >= n ? n - 1 : v);
            v = ((2 * v + 1) * 32767) / (2 * n);
        } else {
            v = was + d * (i == 3 ? 3 : 4);
            v = v < 0 ? 0 : (v > 32767 ? 32767 : v);
        }
        w[i] = (int16_t)v;
        WH_PATCH_KNOBS(slot, w);
        last_word[i] = w[i] + 1;
    }
    for (int i = 0; i < 8; i++) last_word[i] = w[i] + 1;       /* watch them all, both pages */
}

static void curve(void *r, int x0, int y0, int cx, int cy, int x1, int y1, int w, const uint8_t *c)
{
    int px = x0 * 1024, py = y0 * 1024;
    for (int k = 1; k <= 8; k++) {
        const int a = (8 - k) * (8 - k), b = 2 * k * (8 - k), d = k * k;
        const int qx = (a * x0 + b * cx + d * x1) * 16, qy = (a * y0 + b * cy + d * y1) * 16;
        sf_line(r, px, py, qx, qy, w, c);
        px = qx; py = qy;
    }
}
static void ring(void *r, int x, int y, int rx, int ry, int parts, int w, const uint8_t *c)
{
    int px = (x + rx) * 1024, py = y * 1024;
    for (int i = 1; i <= parts; i++) {
        const int32_t a = 8192 * i / parts;
        const int qx = x * 1024 + ((rx * ui_cos(a)) >> 5), qy = y * 1024 + ((ry * ui_sin(a)) >> 5);
        sf_line(r, px, py, qx, qy, w, c);
        px = qx; py = qy;
    }
}

typedef struct { uint32_t t, steps, blocks; int flap, spout, idle, loud; } art_t;

static void whale_draw(void *r, art_t *A, int32_t cut, int32_t reso, int type)
{
    /* it only moves while something sounds */
    if (A->blocks != blocks) { A->blocks = blocks; A->idle = 0; } else if (A->idle < 8) A->idle++;
    int loud = 0;
    for (int i = 0; i < OP1_VOICES; i++) if (level[i] > loud) loud = level[i];
    const int alive = A->idle < 8;
    A->loud += ((alive ? loud : 0) - A->loud) >> 1;
    if (alive) A->t++;
    if (A->steps != steps) { A->steps = steps; A->flap = 32767; A->spout = 1; }
    A->flap -= A->flap >> 3;

    static const uint8_t tint[TYPES][3] = { { 70, 150, 255 }, { 120, 255, 90 }, { 60, 220, 210 }, { 255, 130, 220 },
                                            { 255, 190, 70 }, { 255, 90, 70 }, { 255, 170, 50 }, { 230, 230, 80 }, { 255, 70, 60 } };
    uint8_t c[4] = { tint[type][0], tint[type][1], tint[type][2], 255 }, dim[4], sea[4] = { 30, 70, 130, 255 };
    uint8_t white[4] = { 235, 242, 255, 255 };
    ui_shade(dim, c, 12000);
    const int bob = (ui_sin((int32_t)(A->t * 150u)) * 3) >> 15;
    const int sink = (dive * 26) >> 15;
    const int y = 74 + bob + sink;
    const int flap = ((A->flap >> 11) * (A->steps & 1 ? 1 : -1)) + ((ui_sin((int32_t)(A->t * 260u)) * 3) >> 15);

    /* sub: rings spreading from under the belly */
    if (A->loud > 500)
        for (int k = 0; k < 3; k++) {
            const int far = (int)((A->t * 3u + (uint32_t)k * 20u) % 60u);
            if (k * 4 < (subl < 0 ? -subl : subl)) ring(r, 150, y + 8, 40 + far, 10 + (far >> 2), 20, 500, dim);
        }
    /* the sea */
    for (int x = 68; x < 252; x += 16) {
        const int yy = 114 + ((ui_sin((int32_t)(A->t * 200u) + x * 90) * 2) >> 15);
        curve(r, x, yy, x + 8, yy - 3 - (wobble << 1), x + 16, yy, 800, sea);
    }
    /* body: head on the left, tail up on the right */
    curve(r, 96, y, 98, y - 34, 150, y - 30, 1900, c);
    curve(r, 150, y - 30, 190, y - 26, 208, y - 4, 1900, c);
    curve(r, 208, y - 4, 218, y + 4, 226, y - 12 - flap, 1900, c);
    const int tx = 228, ty = y - 14 - flap;
    curve(r, tx - 2, ty + 2, tx - 16, ty - 16, tx - 20, ty - 2, 1700, c);
    curve(r, tx - 20, ty - 2, tx - 8, ty - 4, tx, ty - 4, 1700, c);
    curve(r, tx, ty - 4, tx + 8, ty - 22, tx + 22, ty - 12, 1700, c);
    curve(r, tx + 22, ty - 12, tx + 12, ty - 6, tx + 2, ty + 2, 1700, c);
    const int jaw = 2 + ((cut * 14) >> 15);                      /* the mouth opens with the filter */
    curve(r, 96, y, 104, y + jaw + 18, 150, y + 24, 1900, c);
    curve(r, 150, y + 24, 196, y + 22, 214, y + 1, 1900, c);
    curve(r, 214, y + 1, 222, y - 4, 230, y - 12 - flap, 1900, c);
    curve(r, 97, y + 2, 120, y + 8, 144, y + 4, 1300, c);
    curve(r, 100, y + 2 + (jaw >> 1), 118, y + 8 + jaw, 144, y + 4, 1300, c);
    for (int k = 0; k < 4; k++)                                  /* grooves under the chin */
        curve(r, 108 + k * 9, y + 14 + k * 2, 132 + k * 8, y + 20 + k, 158 + k * 10, y + 15 - k, 600, dim);
    curve(r, 152, y + 8, 156, y + 30, 176, y + 26, 1400, c);     /* flipper */
    curve(r, 176, y + 26, 168, y + 18, 166, y + 8, 1400, c);
    const int eye = 2 + ((reso * 4) >> 15);                      /* and the eye widens with resonance */
    ring(r, 122, y - 6, eye + 2, eye + 2, 10, 1100, white);
    ring(r, 122, y - 6, 1, 1, 6, 1800, white);
    /* a spout for each note */
    if (A->spout) {
        const int h = A->spout * 3;
        for (int k = -2; k <= 2; k++)
            curve(r, 138, y - 32, 138 + k * 3, y - 36 - h, 138 + k * (4 + A->spout * 2), y - 34 - h + k * k * 2, 800, white);
        if (++A->spout > 5) A->spout = 0;
    }
    /* bubbles, more when diving */
    if (A->loud > 500 || dive)
        for (int k = 0; k < 4 + (dive >> 12); k++) {
            const int far = (int)((A->t * 2u + (uint32_t)k * 23u) % 70u);
            ring(r, 90 - (k % 3) * 6, y + 6 - far + (k % 5) * 3, 1 + (k & 1), 1 + (k & 1), 6, 600, dim);
        }
}


static void turn_mark(void *r,int x,int y,const uint8_t*c){ int px=0,py=0; for(int i=0;i<=9;i++){int a=8192*i/12+600; int qx=x*1024+((5*ui_cos(a))>>5), qy=y*1024+((5*ui_sin(a))>>5); if(i) sf_line(r,px,py,qx,qy,1100,c); px=qx;py=qy;}
  sf_line(r,px,py,px+3*1024,py-1024,1100,c); sf_line(r,px,py,px,py-3*1024,1100,c); }
static void cap(void *r,int k,int y,const char*t){ int n=0; while(t[n]) n++; int w=9*n+9, x=(k&1)?312-w:8; const uint8_t*c=ui_col[k];
  int X[8]={x+3,x+w-3,x+w,x+w,x+w-3,x+3,x,x}, Y[8]={y,y,y+3,y+12,y+15,y+15,y+12,y+3};
  for(int i=0;i<8;i++) sf_line(r,OP1_Q10(X[i]),OP1_Q10(Y[i]),OP1_Q10(X[(i+1)&7]),OP1_Q10(Y[(i+1)&7]),1100,c);
  sf_text(r,OP1_Q10(x+6),OP1_Q10(y+4),1536,t,1500,c); }
static void arrows(void *r,const char*const*nm){ for(int k=0;k<4;k++){ int n=0; while(nm[k][n]) n++; int y=(k>>1)?116:20; turn_mark(r,(k&1)?312-9*n-9:8+9*n+7,y+4,ui_col[k]); } }
static void ui_init(void *scr) { (void)scr; }
static void ui_update(void *scr, int dt)
{
    static art_t A;
    static int flash;                               /* the sub switch, shown large for a moment */
    shift_lock();
    shift_pushes();
    if (op1_eng_page[3]) {                          /* orange's push is used as a switch */
        if (shifted()) diving = !diving; else { sub_hold ^= 1; flash = 30; }
        op1_eng_page[3] = 0;
    }
    if (!shifted()) diving = rolling = 0;
    shift_turns();
    quick_turns();
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    const int slot = OP1_SCREEN_SLOT;
    int16_t k[4];
    op1_synth_knobs_live(slot, k);
    const int16_t *w = op1_synth_knobs(slot);
    const int type = pick(WORD(w, 6), TYPES);
    whale_draw(r, &A, WORD(k, 0), WORD(k, 1), type);
    static const char *const types[TYPES] = { "LOW", "ACID", "BAND", "TALK", "COMB", "FOLD", "LADDER", "CRUSH", "SCREAM" };
    static const char *const rates[RATES] = { "OFF", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
    static const char *const pats[PATTERNS] = { "UP", "DOWN", "UPDOWN", "RANDOM", "OCTAVE", "TWICE", "THRICE", "HI-LO", "PAIRS",
        "PEDAL", "TOPPED", "INWARD", "SKIP", "CLIMB", "FALL", "DRUNK", "3-3-2", "GALLOP", "MORSE", "CHAOS" };
    static const char *const wobs[5] = { "OFF", "1/4", "1/8", "1/16", "1/32" };
    if (shifted()) {
        ui_corner(r, 0, "PATTERN", 0, pats[pattern], 0);
        ui_corner(r, 1, "WOBBLE", 0, wobs[wobble], 0);
        ui_corner(r, 2, "SUB", (subl < 0 ? -subl : subl) * 3277, subl ? 0 : "OFF", 0);
        ui_corner(r, 3, "DRIVE", drive * 3277, 0, 0);
        static const char *const nm[4]={"PATTERN","WOBBLE","SUB","DRIVE"}; arrows(r,nm);
        static const char *const gl[3] = { "NO GLIDE", "GLIDE 1", "GLIDE 2" };
        static const char *const gr[5] = { "GROOVE", "SWING 1", "SWING 2", "ACCENT", "SW ACC" };
        cap(r,0,52,gl[glide]); cap(r,1,52,rolling?"ROLLING":"ROLL"); cap(r,2,96,gr[groove]); cap(r,3,96,diving?"DIVING":"DIVE");
        if (subl) sf_text(r, OP1_Q10(58), OP1_Q10(130), 1536, subl > 0 ? "SPKR" : "LINE", 1500, ui_col[2]);
        if (locked) sf_text(r, OP1_Q10(124), OP1_Q10(5), 2048, "LOCKED", 1700, ui_col[2]);
        return;
    }
    const char *nm[4];
    if (op1_eng_page[0]) { const int32_t v = w[5]; nm[0]="WAVE"; ui_corner(r, 0, "WAVE", v, v < 5461 ? "SINE" : (v < 16384 ? "SAW" : (v < 27307 ? "SQUARE" : "GROWL")), 0); }
    else { nm[0]= type == 3 ? "VOWEL" : (type == 4 ? "TUNE" : (type == 7 ? "RATE" : "CUTOFF")); ui_corner(r, 0, nm[0], k[0], 0, 0); }
    if (op1_eng_page[1]) { nm[1]="FILTER"; ui_corner(r, 1, "FILTER", 0, types[type], 0); }
    else { nm[1]="RESO"; ui_corner(r, 1, "RESO", k[1], 0, 0); }
    if (op1_eng_page[2]) { nm[2]="CHOP"; ui_corner(r, 2, "CHOP", w[7], 0, 0); }
    else { nm[2]="ARP"; ui_corner(r, 2, "ARP", 0, rates[pick(k[2], RATES)], 0); }
    nm[3]="LEVEL"; ui_corner(r, 3, "LEVEL", k[3], 0, 0);
    arrows(r,nm);
    cap(r,0,52,op1_eng_page[0]?"CUTOFF":"WAVE"); cap(r,1,52,op1_eng_page[1]?"RESO":"FILTER");
    cap(r,2,96,op1_eng_page[2]?"ARP":"CHOP"); cap(r,3,96,sub_hold?"SUB HOLD":"SUB CHOP");
    sf_text(r, OP1_Q10(130), OP1_Q10(5), 2048, "WHALE", 1700, ui_col[0]);
}
const op1_screen_t SCREEN_whale = { ui_init, ui_update };
