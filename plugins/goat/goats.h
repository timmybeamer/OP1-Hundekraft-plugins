/* SCREAMING GOATS: one goat per voice, asleep until played.
 * crossmod: cross-eyed and wobbling; total feedback: they squash together; wave: mouth round, pointed or square;
 * vibrato: head shake; LFO rate: ear flapping; level: size.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
typedef struct {
    int32_t cross, rate, level, wave, total, vib;    /* 0..32767 */
    int32_t awake[6];                                /* 0..32767 */
    uint32_t t, pulse;                               /* frame count, LFO phase (8192 = a turn) */
} org_t;

static void organism_draw(void *r, const org_t *o)
{
    const int shape = o->wave < 8192 ? 0 : (o->wave < 24576 ? 1 : 2);
    const int32_t s = 700 + (o->level >> 7);                     /* about 0.7x .. 0.95x */
    for (int i = 0; i < 6; i++) {
        const int col = i % 3 - 1, row = i / 3;
        const int32_t aw = o->awake[i];
        int32_t x = OP1_Q10(160) + col * (OP1_Q10(52) - (o->total >> 1));       /* up to 16 px closer */
        int32_t y = OP1_Q10(row ? 84 : 36);
        if (aw > 2000) {                                          /* screaming: shaking, head thrown back */
            x += (ui_sin((int32_t)(o->t * 3100u + (uint32_t)i * 1500u)) * (o->vib >> 4)) >> 15;
            y -= (aw * 3) >> 5;
        }
        const int32_t jelly = aw > 2000 ? o->cross >> 3 : o->cross >> 4;        /* crossmod: up to 4 px, 2 asleep */
        const int32_t w = (int32_t)(o->t * 1500u + (uint32_t)i * 1400u);
        x += (ui_sin(w) * jelly) >> 15;
        y += (ui_sin(w * 2 + 1900) * jelly) >> 16;
        const int32_t stretch = (ui_sin(w + 2048) * (o->cross >> 9)) >> 15;     /* and they swell and shrink */
        const int ear = (ui_sin((int32_t)o->pulse + i * 1365) * 3) >> 15;
        goat(r, x, y, s + stretch, aw, shape, o->cross, aw > 2000 ? o->cross : 0, aw > 2000 ? ear : 1, aw > 2000 ? 32767 : 14000);
    }
}
