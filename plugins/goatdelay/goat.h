/* The goat head shared by both GOAT screens, drawn with smooth curves made of short lines.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
static void g_rgb(uint8_t out[4], int red, int green, int blue, int32_t q15)
{
    out[0] = (uint8_t)((red * q15) >> 15); out[1] = (uint8_t)((green * q15) >> 15);
    out[2] = (uint8_t)((blue * q15) >> 15); out[3] = 255;
}

/* a curve from (x0,y0) to (x1,y1) pulled towards (cx,cy), all Q10, in n straight pieces */
static void g_curve(void *r, int32_t x0, int32_t y0, int32_t cx, int32_t cy, int32_t x1, int32_t y1, int n, int32_t w,
                    const uint8_t *c)
{
    int32_t px = x0, py = y0;
    for (int k = 1; k <= n; k++) {
        const int32_t a = (n - k) * (n - k), b = 2 * k * (n - k), d = k * k;
        const int32_t qx = (a * x0 + b * cx + d * x1) / (n * n), qy = (a * y0 + b * cy + d * y1) / (n * n);
        sf_line(r, px, py, qx, qy, w, c);
        px = qx; py = qy;
    }
}

/* the same in half pixels of an unscaled head, around (x, y), scaled by s; m = -1 flips it left to right */
static void g_q(void *r, int32_t x, int32_t y, int32_t s, int m, int x0, int y0, int cx, int cy, int x1, int y1,
                int n, int32_t w, const uint8_t *c)
{
    const int32_t h = s >> 1;
    g_curve(r, x + m * x0 * h, y + y0 * h, x + m * cx * h, y + cy * h, x + m * x1 * h, y + y1 * h, n, w, c);
}

static void g_ring(void *r, int32_t x, int32_t y, int32_t rx, int32_t ry, int n, int32_t w, const uint8_t *c)
{
    int32_t px = x + rx, py = y;
    for (int i = 1; i <= n; i++) {
        const int32_t a = 8192 * i / n;
        const int32_t qx = x + (((rx >> 3) * ui_cos(a)) >> 12), qy = y + (((ry >> 3) * ui_sin(a)) >> 12);
        sf_line(r, px, py, qx, qy, w, c);
        px = qx; py = qy;
    }
}

/* one solid horn: a smooth sweep, thick at the root and tapering to a point; coordinates as g_q */
static void g_horn(void *r, int32_t x, int32_t y, int32_t s, int m, int n, int32_t root, const uint8_t *c)
{
    static const int8_t p[4][2] = { { 8, -22 }, { 7, -49 }, { 36, -55 }, { 45, -30 } };  /* up, out and curling down */
    const int32_t h = s >> 1;
    int32_t px = x + m * p[0][0] * h, py = y + p[0][1] * h;
    for (int k = 1; k <= n; k++) {
        const int a = (n - k) * (n - k) * (n - k), b = 3 * k * (n - k) * (n - k), d = 3 * k * k * (n - k), e = k * k * k;
        const int32_t qx = x + m * (h * ((a * p[0][0] + b * p[1][0] + d * p[2][0] + e * p[3][0]) / (n * n))) / n;
        const int32_t qy = y + (h * ((a * p[0][1] + b * p[1][1] + d * p[2][1] + e * p[3][1]) / (n * n))) / n;
        sf_line(r, px, py, qx, qy, root - (root - 700) * (k - 1) / n, c);
        px = qx; py = qy;
    }
}

/* open 0..32767, shape 0 round / 1 pointed / 2 square, cross, bulge 0..32767, ear -8..8 px, lit 0..32767.
 * Kept to a few clean shapes: face, horns, ears, eyes, nostrils, mouth, beard. */
static void goat(void *r, int32_t x, int32_t y, int32_t s, int32_t open, int shape, int32_t cross, int32_t bulge,
                 int ear, int32_t lit)
{
    uint8_t fur[4], horn[4], pink[4], eye[4];
    const int asleep = lit < 16000;
    g_rgb(fur, asleep ? 0x8c : 0xff, asleep ? 0x9c : 0xf1, asleep ? 0xe8 : 0xdc, lit);
    g_rgb(horn, asleep ? 0x8c : 0xe8, asleep ? 0x9c : 0xb0, asleep ? 0xe8 : 0x62, lit);
    g_rgb(pink, 0xff, 0x6f, 0x8a, lit);
    g_rgb(eye, 0xff, 0xcc, 0x3a, asleep ? lit : 32767);
    const int big = s > 1100;
    const int n = big ? 8 : 4;
    const int32_t w = big ? 1600 : 1200;
    const int32_t drop = (s * (open >> 5)) >> 7;                    /* jaw, up to 8 px at 1x (Q10) */
    const int32_t chin = y + 13 * s + drop;

    for (int m = -1; m <= 1; m += 2) {
        g_q(r, x, y, s, m, 0,-23, 14,-23, 17,-14, n - 1, w, fur);   /* one outline: brow, cheek, chin */
        g_q(r, x, y, s, m, 17,-14, 19,-4, 13,8, n - 1, w, fur);
        g_curve(r, x + m * 6 * s + m * (s >> 1), y + 4 * s, x + m * 5 * s, chin, x, chin, n, w, fur);
        g_horn(r, x, y, s, m, big ? 14 : 8, big ? 6000 : 3800, horn);
        const int e = 2 * ear;
        g_q(r, x, y, s, m, 17,-14, 34,-23, 45,-6 + e, n, w, fur);
        g_q(r, x, y, s, m, 45,-6 + e, 31,-1 + e / 2, 17,-6, n, w, fur);
    }

    const int32_t pop = bulge >> 5;                                 /* 0..1023 */
    for (int m = -1; m <= 1; m += 2) {
        const int32_t ex = x + m * (4 * s + (s >> 1) + ((s * 2 * pop) >> 10)), ey = y - 5 * s;
        if (open <= 2000 && bulge <= 2000) {                        /* shut */
            g_curve(r, ex - 3 * s, ey, ex, ey + 3 * s, ex + 3 * s, ey, big ? 6 : 4, w, fur);
            continue;
        }
        g_ring(r, ex, ey, 3 * s + ((s * 4 * pop) >> 10), 3 * s + ((s * 4 * pop) >> 10), big ? 14 : 8, w, fur);
        const int32_t in = ex - m * ((s * (cross >> 7)) >> 7);      /* pupils drift inwards */
        sf_line(r, in - s, ey, in + s, ey, big ? 2600 : 2000, eye); /* flat goat pupils */
    }

    for (int m = -1; m <= 1; m += 2) sf_line(r, x + m * 2 * s, y + 2 * s, x + m * s, y + 3 * s, w, pink);

    const int32_t top = y + 6 * s, hw = 4 * s, deep = drop + 2 * s;
    if (open <= 2000) {
        g_q(r, x, y, s, 1, -7,14, 0,19, 7,14, big ? 6 : 4, w, fur);  /* small smile */
    } else if (shape == 1) {                                        /* pointed */
        sf_line(r, x - hw, top, x + hw, top, 1700, pink);
        sf_line(r, x - hw, top, x, top + deep, 1700, pink);
        sf_line(r, x + hw, top, x, top + deep, 1700, pink);
    } else if (shape == 2) {                                        /* square */
        sf_line(r, x - hw, top, x + hw, top, 1700, pink);
        sf_line(r, x + hw, top, x + hw, top + deep, 1700, pink);
        sf_line(r, x + hw, top + deep, x - hw, top + deep, 1700, pink);
        sf_line(r, x - hw, top + deep, x - hw, top, 1700, pink);
    } else {
        g_ring(r, x, top + deep / 2, hw, deep / 2, big ? 14 : 8, 1700, pink);
    }

    for (int m = -1; m <= 1; m += 2)                                /* beard */
        g_curve(r, x + m * 2 * s, chin, x + m * 2 * s, chin + 4 * s, x, chin + 7 * s, big ? 6 : 3, w, fur);
}
