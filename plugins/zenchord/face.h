/* The chilled face on the ZENCHORD screen.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */

/* an oval, or part of one: angles in 8192 per turn, 0 = right, running clockwise on the screen */
static void h_arc(void *r, int32_t x, int32_t y, int32_t rx, int32_t ry, int from, int to, int n, int32_t w, const uint8_t *c)
{
    int32_t px = 0, py = 0;
    for (int i = 0; i <= n; i++) {
        const int32_t a = from + (to - from) * i / n;
        const int32_t qx = x + (((rx >> 3) * ui_cos(a)) >> 12), qy = y + (((ry >> 3) * ui_sin(a)) >> 12);
        if (i) sf_line(r, px, py, qx, qy, w, c);
        px = qx; py = qy;
    }
}

/* a lotus under the chin: five petals, spreading wider and taller the more there is to hear. open 0..32767 */
static void lotus(void *r, int32_t x, int32_t y, int32_t open, const uint8_t *c)
{
    const int32_t u = OP1_Q10(1);
    const int32_t wide = 10 + (open >> 12), tall = 8 + (open >> 11);
    for (int p = -2; p <= 2; p++) {
        const int a = p < 0 ? -p : p;
        const int32_t tx = x + p * wide * u, ty = y - (tall - 2 * a) * u;
        sf_line(r, x + p * 2 * u, y, tx - 4 * u, ty + 4 * u, 1000, c);
        sf_line(r, tx - 4 * u, ty + 4 * u, tx, ty, 1000, c);
        sf_line(r, tx, ty, tx + 4 * u, ty + 4 * u, 1000, c);
        sf_line(r, tx + 4 * u, ty + 4 * u, x + p * 2 * u, y, 1000, c);
    }
}

/* eyes shut, easy smile. sing 0..32767 parts the lips; peek 0..1024 opens the eyes; skin is the outline colour */
static void face(void *r, int32_t x, int32_t y, int32_t sing, int32_t peek, const uint8_t *skin)
{
    static const uint8_t calm[4] = { 0xff, 0xf1, 0xdc, 255 }, rose[4] = { 0xff, 0x80, 0x98, 255 },
                         third[4] = { 0xff, 0xd0, 0x50, 255 };
    const int32_t u = OP1_Q10(1);
    h_arc(r, x, y - 2 * u, 21 * u, 23 * u, 0, 8192, 30, 2200, skin);                   /* head */
    for (int m = -1; m <= 1; m += 2) {
        h_arc(r, x + m * 21 * u, y, 4 * u, 6 * u, m > 0 ? -2048 : 2048, m > 0 ? 2048 : 6144, 8, 1800, skin);  /* ears */
        if (peek > 80) {                                                               /* one look to see who */
            const int32_t h = (4 * peek) * u >> 10;
            h_arc(r, x + m * 9 * u, y - 4 * u, 5 * u, h, 0, 8192, 12, 1500, calm);
            h_arc(r, x + m * 9 * u, y - 4 * u, 2 * u, h >> 1, 0, 8192, 8, 1500, third);
        } else
            h_arc(r, x + m * 9 * u, y - 5 * u, 6 * u, 4 * u, 500, 3596, 10, 1800, calm);   /* shut eyes */
        h_arc(r, x + m * 9 * u, y - 11 * u, 7 * u, 3 * u, 4700, 7600, 8, 900, skin);   /* brows, unbothered */
        h_arc(r, x + m * 12 * u, y + 4 * u, 3 * u, u, 0, 8192, 8, 1100, rose);         /* cheeks */
    }
    h_arc(r, x, y - 16 * u, 2 * u, 2 * u, 0, 8192, 8, 2000, third);                    /* third eye */
    h_arc(r, x, y + u, 2 * u, 3 * u, 600, 3500, 6, 1100, skin);                        /* nose */
    h_arc(r, x, y + 6 * u, 9 * u, 6 * u, 700, 3396, 12, 1600, rose);                   /* smile */
    if (sing > 2000) h_arc(r, x, y + 9 * u, 6 * u, u + ((sing * 3) >> 5), 300, 3796, 10, 1200, rose);
}
