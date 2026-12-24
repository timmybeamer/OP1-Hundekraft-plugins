/* GOAT ECHO: one goat screams, its MAAs fly off and fade.
 * time: spacing and one tail wag per echo; feedback: how many, and how big the wag; depth / mod rate: wobble; drive: bulging eyes; source: smooth, stepped or
 * following the sound; mix: brightness; shimmer: night sky with a moon, stars and clouds; freeze: stopped mid-scream.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
typedef struct {
    int32_t time, fb, depth, mix, drive, src;        /* 0..32767; src: 0 triangle, 1 hyper, 2 self */
    int frozen, shimmer;
    uint32_t t;
    int32_t sound;                                   /* FX output level 0..32767 */
    int32_t tail;                                    /* place in the current echo (8192 = one echo) */
    uint32_t grow, wob, lfo;                         /* travel (Q10 px), wobble phase (8192 = a turn), audio LFO (2^32 = a turn) */
} echo_t;

#define GOAT_RIGHT 26                                       /* px the scene sits right of where it was drawn */

/* woolly side-on body, standing on a little hill; x follows the head's shake */
static void goat_body(void *r, int32_t dx, int32_t lit, int sky, uint32_t t, int32_t swing)
{
    uint8_t fur[4], far[4], hoof[4], grass[4];
    g_rgb(fur, 0xff, 0xf1, 0xdc, lit); g_rgb(far, 0xff, 0xf1, 0xdc, lit >> 1);
    g_rgb(hoof, 0xe8, 0xb0, 0x62, lit); g_rgb(grass, 0x2f, 0xd6, 0x7a, 22000);
#define BC(x0, y0, cx, cy, x1, y1, n, w, col) g_curve(r, dx + OP1_Q10(x0), OP1_Q10(y0), dx + OP1_Q10(cx), OP1_Q10(cy), \
                                                     dx + OP1_Q10(x1), OP1_Q10(y1), n, w, col)
    /* fleecy back, neck to rump */
    BC(103,66, 100,73, 92,71, 3, 1600, fur);
    BC(92,71, 86,62, 78,69, 5, 1600, fur);
    BC(78,69, 71,60, 63,68, 5, 1600, fur);
    BC(63,68, 55,61, 48,70, 5, 1600, fur);
    BC(48,70, 34,73, 39,83, 5, 1600, fur);
    BC(39,83, 39,92, 50,93, 4, 1600, fur);
    /* fluffy belly and chest */
    BC(50,93, 56,99, 64,93, 4, 1400, fur);
    BC(64,93, 72,99, 80,93, 4, 1400, fur);
    BC(80,93, 88,99, 95,92, 4, 1400, fur);
    BC(95,92, 108,90, 108,80, 5, 1400, fur);
    /* flicked-up tail */
    {                                                        /* it wags about its root, the tip the most */
        static const int8_t at[3][2] = { { -17, -2 }, { -13, -14 }, { -1, -13 } };      /* left side, tip, right side */
        int32_t px[3], py[3];
        for (int i = 0; i < 3; i++) {
            const int32_t a = i == 1 ? swing : (swing * 5) >> 3, sn = ui_sin(a), cs = ui_cos(a);
            const int32_t x = OP1_Q10(at[i][0]), y = OP1_Q10(at[i][1]);
            px[i] = dx + OP1_Q10(45) + ((x * cs - y * sn) >> 15);
            py[i] = OP1_Q10(70) + ((x * sn + y * cs) >> 15);
        }
        g_curve(r, dx + OP1_Q10(42), OP1_Q10(72), px[0], py[0], px[1], py[1], 5, 1500, fur);
        g_curve(r, px[1], py[1], px[2], py[2], dx + OP1_Q10(48), OP1_Q10(69), 5, 1500, fur);
    }
    /* far legs, then near legs with hooves */
    BC(60,95, 63,103, 61,109, 3, 1100, far);
    BC(94,94, 98,102, 97,109, 3, 1100, far);
    BC(47,91, 40,100, 48,103, 4, 1500, fur);
    BC(48,103, 49,106, 48,110, 2, 1500, fur);
    BC(86,95, 85,103, 87,110, 4, 1500, fur);
    sf_line(r, dx + OP1_Q10(48), OP1_Q10(110), dx + OP1_Q10(52), OP1_Q10(111), 3000, hoof);
    sf_line(r, dx + OP1_Q10(87), OP1_Q10(110), dx + OP1_Q10(91), OP1_Q10(111), 3000, hoof);
#undef BC
    if (sky) {                                               /* shimmer: standing on drifting clouds */
        uint8_t cloud[4];
        g_rgb(cloud, 0xbc, 0xd0, 0xff, 30000);
        const int32_t drift = (int32_t)((t * 300u) % (uint32_t)OP1_Q10(23));
        for (int i = 0; i < 8; i++) {
            const int32_t x = OP1_Q10(10 + GOAT_RIGHT) + i * OP1_Q10(23) + drift;
            g_curve(r, x, OP1_Q10(113), x + OP1_Q10(11), OP1_Q10(i & 1 ? 103 : 106), x + OP1_Q10(23), OP1_Q10(113), 6, 1500, cloud);
        }
        return;
    }
    /* the hill and a few tufts of grass (they stay put while the goat shakes) */
    g_curve(r, OP1_Q10(22 + GOAT_RIGHT), OP1_Q10(114), OP1_Q10(110 + GOAT_RIGHT), OP1_Q10(108), OP1_Q10(206 + GOAT_RIGHT), OP1_Q10(114),
            16, 1100, grass);
    static const uint8_t tuft[5][2] = { {30,113}, {72,111}, {128,111}, {160,111}, {194,113} };
    for (int i = 0; i < 5; i++) {
        const int32_t tx = OP1_Q10(tuft[i][0] + GOAT_RIGHT), ty = OP1_Q10(tuft[i][1]);
        g_curve(r, tx, ty, tx - OP1_Q10(1), ty - OP1_Q10(4), tx - OP1_Q10(4), ty - OP1_Q10(5), 3, 900, grass);
        g_curve(r, tx, ty, tx, ty - OP1_Q10(5), tx + OP1_Q10(2), ty - OP1_Q10(7), 3, 900, grass);
    }
}

/* shimmer: a crescent moon and twinkling stars */
static void goat_sky(void *r, uint32_t t)
{
    uint8_t c[4];
    g_rgb(c, 0xff, 0xe8, 0x8a, 32767);
    g_curve(r, OP1_Q10(76), OP1_Q10(19), OP1_Q10(48), OP1_Q10(31), OP1_Q10(76), OP1_Q10(43), 12, 2200, c);
    g_curve(r, OP1_Q10(76), OP1_Q10(19), OP1_Q10(62), OP1_Q10(31), OP1_Q10(76), OP1_Q10(43), 10, 1400, c);
    static const uint8_t star[12][2] = { {58,10}, {102,13}, {142,10}, {174,28}, {212,52}, {228,80}, {190,96}, {156,101},
                                         {16,62}, {24,98}, {62,50}, {206,12} };
    for (int i = 0; i < 12; i++) {
        const int32_t glow = 16384 + (ui_sin((int32_t)(t * (260u + 37u * (uint32_t)i) + 1700u * (uint32_t)i)) >> 1);  /* 0..1 */
        const int32_t a = OP1_Q10(1) + ((glow * 3) >> 5), x = OP1_Q10(star[i][0]), y = OP1_Q10(star[i][1]);
        g_rgb(c, 0xff, 0xff, 0xff, 9000 + ((glow * 23000) >> 15));
        sf_line(r, x - a, y, x + a, y, 900, c);
        sf_line(r, x, y - a, x, y + a, 900, c);
    }
}

/* a round, bouncy M or A in the font's 4 x 6 box, s [Q10] per unit; returns where the next letter goes */
static int32_t goat_letter(void *r, int32_t x, int32_t y, int32_t s, int is_m, const uint8_t *c)
{
    if (is_m) {
        g_curve(r, x, y + 6 * s, x, y - 2 * s, x + 2 * s, y + 3 * s, 6, 1700, c);
        g_curve(r, x + 2 * s, y + 3 * s, x + 4 * s, y - 2 * s, x + 4 * s, y + 6 * s, 6, 1700, c);
    } else {
        g_curve(r, x, y + 6 * s, x + 2 * s, y - 6 * s, x + 4 * s, y + 6 * s, 9, 1700, c);
        g_curve(r, x + s, y + 3 * s, x + 2 * s, y + 4 * s, x + 3 * s, y + 3 * s, 3, 1300, c);
    }
    return x + 6 * s;
}

static void echo_draw(void *r, const echo_t *e)
{
    uint8_t c[4];
    int32_t open = e->sound * 3;
    open = open > 32767 ? 32767 : open;
    if (e->frozen) open = 28000;
    const int32_t shake = open > 4000 && !e->frozen ? ui_sin((int32_t)(e->t * 3300u)) >> 5 : 0;
    const int32_t lit = open > 2000 ? 32767 : 22000;
    const uint32_t ft = e->frozen ? 0u : e->t;                                 /* freeze stops all movement */
    const int wag = e->frozen ? 0 : (ui_sin((int32_t)(e->lfo >> 19)) * (4 + (e->drive >> 13))) >> 15;  /* ears: in time with the mod LFO, bigger with distortion */
    if (e->shimmer) goat_sky(r, ft);
    const int32_t swing = (ui_sin(e->tail) * (300 + (e->fb >> 6))) >> 15;    /* 13 to 36 degrees each way */
    goat_body(r, shake + OP1_Q10(GOAT_RIGHT), lit, e->shimmer, ft, swing);
    goat(r, OP1_Q10(116 + GOAT_RIGHT) + shake, OP1_Q10(62), 1340, open, 0, 0, e->drive, (open > 2000 ? -2 : 1) + wag, lit);

    int32_t phase = (int32_t)e->wob;
    if (e->src == 1) phase = ui_sin((int32_t)e->wob) > 0 ? 2048 : -2048;
    if (e->src == 2) phase = e->sound >> 2;
    const int n = 1 + ((e->fb * 4 + 16384) >> 15);                             /* 1..5 */
    const int32_t gap = OP1_Q10(13) + ((e->time * 20) >> 5);                  /* 13..33 px */
    const int32_t travel = (int32_t)(e->grow % (uint32_t)gap);
    for (int j = 0; j < n; j++) {
        const int32_t x = OP1_Q10(148 + GOAT_RIGHT) + j * gap + travel;
        if (x > OP1_Q10(214)) break;
        const int32_t far = ((x - OP1_Q10(148 + GOAT_RIGHT)) >> 10) * 3 / 2;    /* 0..60: how far gone */
        const int32_t size = 1900 - far * 17;                                  /* shrinking */
        const int32_t y = OP1_Q10(56) + ((j & 1) ? OP1_Q10(1) * far / 2 : -OP1_Q10(1) * far / 2)
                        + ((ui_sin(phase + j * 1800) * (e->depth >> 5)) >> 12);
        ui_shade(c, ui_col[e->frozen ? 3 : 0], ((32767 - far * 320) * (12000 + ((e->mix * 20000) >> 15))) >> 15);
        int32_t lx = x + ((ui_sin((int32_t)(ft * 230u + (uint32_t)j * 2100u)) * 3) >> 5);    /* sway, up to 3 px */
        for (int k = 0; k < 3; k++) {                                          /* each letter floats on its own, up to 6 px */
            const int32_t bob = (ui_sin((int32_t)(ft * 340u + (uint32_t)(j * 1900 + k * 1400))) * 3) >> 4;
            lx = goat_letter(r, lx, y + bob, size, k == 0, c);
        }
    }

}
