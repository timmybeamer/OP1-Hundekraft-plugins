/* Screen: the bobber, a man in a float helmet and jetsuit, above the water. He flies side to side, sinks with
 * the gain reduction and fires his jets when all the ratio buttons are in. Copyright (C) 2026 Tim Bran. GPL-3.0. */
static void seg(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int w, const uint8_t *c)
{ sf_line(r, x0, y0, x1, y1, w, c); }

/* an ellipse arc, angles 8192 = a turn (0 = right, 2048 = down), radii in Q10 */
static void arc(void *r, int32_t cx, int32_t cy, int32_t rx, int32_t ry, int from, int to, int steps, int w, const uint8_t *c)
{
    int32_t px = 0, py = 0;
    for (int i = 0; i <= steps; i++) {
        const int32_t a = from + (to - from) * i / steps;
        const int32_t x = cx + (int32_t)(((int64_t)rx * ui_cos(a)) >> 15), y = cy + (int32_t)(((int64_t)ry * ui_sin(a)) >> 15);
        if (i) seg(r, px, py, x, y, w, c);
        px = x; py = y;
    }
}

static void bobber_draw(void *r, int32_t x, int32_t y, int dir, int flames, uint32_t t, int strain)
{
    static const uint8_t suit[4] = { 0xff, 0x8c, 0x2e, 255 }, skin[4] = { 0xf5, 0xc0, 0x96, 255 },
                         leather[4] = { 0xa8, 0x6a, 0x3c, 255 }, white[4] = { 0xff, 0xf6, 0xe8, 255 },
                         steel[4] = { 0x9a, 0xa8, 0xc0, 255 }, red[4] = { 0xff, 0x45, 0x3a, 255 },
                         gold[4] = { 0xff, 0xc8, 0x40, 255 }, eye[4] = { 0x60, 0xe0, 0xff, 255 },
                         flame[4] = { 0xff, 0x8a, 0x20, 255 }, core[4] = { 0xff, 0xee, 0x70, 255 };
#define X(px) (x + dir * OP1_Q10(px))
#define Y(py) (y + OP1_Q10(py))
#define L(x0, y0, x1, y1, w, c) seg(r, X(x0), Y(y0), X(x1), Y(y1), w, c)
    /* jetpack: two tanks on his back */
    for (int j = 0; j < 2; j++) {
        const int bx = -11 - 7 * j;
        L(bx, -5, bx, 10, 4600, steel);
        L(bx - 2, -8, bx + 2, -8, 2400, red);
        L(bx - 2, 14, bx + 2, 14, 2000, steel);
        if (flames) {
            const int len = 10 + ((ui_sin((int32_t)(t * 2900u + (uint32_t)j * 3000u)) * 6) >> 15);
            L(bx - 3, 16, bx - 1, 16 + len, 1800, flame);   L(bx + 3, 16, bx + 1, 16 + len, 1800, flame);
            L(bx - 1, 16 + len, bx, 22 + len, 1200, flame); L(bx + 1, 16 + len, bx, 22 + len, 1200, flame);
            L(bx, 16, bx, 14 + len, 1800, core);
        }
    }
    /* helmet: a fishing float, red above and white below, with an aerial and a porthole */
    arc(r, x, Y(-16), OP1_Q10(11), OP1_Q10(11), 4096, 8192, 12, 2600, red);
    arc(r, x, Y(-16), OP1_Q10(11), OP1_Q10(11), 0, 4096, 12, 2600, white);
    L(-11, -16, -3, -16, 1800, red);
    L(0, -27, 0, -33, 1200, steel);
    arc(r, x, Y(-34), OP1_Q10(2), OP1_Q10(2), 0, 8192, 8, 1800, red);
    arc(r, X(4), Y(-16), OP1_Q10(6), OP1_Q10(6), 0, 8192, 14, 1600, gold);
    if (strain > 6) { L(1, -18, 4, -16, 1300, eye); L(4, -16, 1, -14, 1300, eye); }      /* squinting */
    else            { L(3, -17, 4, -17, 2400, eye); L(7, -17, 8, -17, 2000, eye); }
    /* scarf streaming behind */
    {
        int32_t px = X(-3), py = Y(-6);
        for (int i = 1; i <= 4; i++) {
            const int32_t qx = X(-3 - 7 * i), qy = Y(-6 - i) + ((ui_sin((int32_t)(t * 1900u) - i * 1900) * i) >> 6);
            seg(r, px, py, qx, qy, 2200, red);
            px = qx; py = qy;
        }
    }
    /* jumpsuit: torso, belt, harness strap */
    L(-6, -6, 6, -6, 1600, suit); L(6, -6, 5, 9, 1600, suit); L(5, 9, -5, 9, 1600, suit); L(-5, 9, -6, -6, 1600, suit);
    L(-5, 6, 5, 6, 1600, leather);
    L(5, -5, -5, 6, 1100, leather);
    /* arms: the front one reaches ahead, the back one trails */
    L(4, -3, 11, 2, 2600, suit);  L(11, 2, 18, -2, 2400, suit);  L(18, -2, 20, -3, 2800, leather);
    L(-4, -3, -8, 3, 2400, suit); L(-8, 3, -6, 9, 2200, suit);   L(-6, 9, -5, 11, 2600, leather);
    /* legs and boots, trailing as he flies */
    L(3, 10, 5, 18, 3000, suit);   L(5, 18, 2, 24, 2800, suit);   L(2, 24, 7, 26, 3200, leather);
    L(-3, 10, -4, 18, 3000, suit); L(-4, 18, -8, 23, 2800, suit); L(-8, 23, -3, 26, 3200, leather);
#undef L
#undef X
#undef Y
}

/* the water: a second ripple under it with DIST 2, jagged with DIST 3 */
static void water_draw(void *r, uint32_t t, int dist)
{
    static const uint8_t sea[4] = { 0x2c, 0x8f, 0xd8, 255 };
    for (int line = 0; line < ((dist & 1) ? 2 : 1); line++) {
        const uint8_t *c = line ? ui_col[1] : sea;
        int32_t py = 0;
        for (int i = 0; i <= 24; i++) {
            int32_t y = OP1_Q10(96 + 4 * line) + ((ui_sin((int32_t)(i * 1700u + t * 700u + 2000u * (uint32_t)line)) * 3) >> 5);
            if (dist & 2) y = OP1_Q10(96 + 4 * line) + (((i + (int)(t / 3u)) & 1) ? OP1_Q10(3) : -OP1_Q10(3));
            if (i) seg(r, OP1_Q10(88 + 6 * (i - 1)), py, OP1_Q10(88 + 6 * i), y, 1300, (dist & 2) ? ui_col[1] : c);
            py = y;
        }
    }
}

/* DIST 2: a green second image of him, just behind */
static void ghost_draw(void *r, int32_t x, int32_t y, int dir)
{
    uint8_t c[4];
    ui_shade(c, ui_col[1], 19000);
    arc(r, x, y - OP1_Q10(16), OP1_Q10(11), OP1_Q10(11), 0, 8192, 14, 1400, c);
#define L(x0, y0, x1, y1) seg(r, x + dir * OP1_Q10(x0), y + OP1_Q10(y0), x + dir * OP1_Q10(x1), y + OP1_Q10(y1), 1400, c)
    L(-6, -5, -5, 9);  L(-5, 9, -4, 18);  L(-4, 18, -8, 23);  L(6, -5, 5, 9);  L(5, 9, 5, 18);  L(5, 18, 2, 24);
#undef L
}

/* DIST 3: green sparks of electricity crackling round him */
static void zaps_draw(void *r, int32_t x, int32_t y, uint32_t t)
{
    for (int i = 0; i < 5; i++) {
        const uint32_t h = (t / 2u + (uint32_t)i * 7u) * 2654435761u;
        const int32_t a = i * 1638 + (int32_t)(h >> 22);
        const int32_t ca = ui_cos(a), sa = ui_sin(a);
        int32_t px = x + ca * 22 / 32, py = y - OP1_Q10(2) + sa * 24 / 32;
        for (int k = 1; k <= 3; k++) {
            const int d = 22 + 5 * k, side = (k & 1) ? 4 : -4;
            const int32_t qx = x + ((ca * d - sa * side) >> 5), qy = y - OP1_Q10(2) + ((sa * d + ca * side) >> 5);
            seg(r, px, py, qx, qy, 1100, ui_col[1]);
            px = qx; py = qy;
        }
    }
}

/* NUKE: a mushroom cloud boils up out of the water, taller the harder it squashes, with rings spreading below */
static void nuke_draw(void *r, uint32_t t, int db)
{
    uint8_t c[4], faint[4];
    ui_shade(c, ui_col[0], 24000); ui_shade(faint, ui_col[0], 12000);
    const int rise = db > 20 ? 20 : db;
    const int32_t cx = OP1_Q10(330 - (int)(t / 2u % 340u)), top = OP1_Q10(52 - rise / 2), base = OP1_Q10(96);
    const int32_t swell = ui_sin((int32_t)(t * 420u)) >> 4;
    for (int side = -1; side <= 1; side += 2) {                                   /* stem */
        seg(r, cx + side * OP1_Q10(17), base, cx + side * OP1_Q10(8), top + OP1_Q10(34), 1800, c);
        seg(r, cx + side * OP1_Q10(8), top + OP1_Q10(34), cx + side * OP1_Q10(10), top + OP1_Q10(14), 1800, c);
    }
    arc(r, cx, top, OP1_Q10(26) + swell, OP1_Q10(18) + swell, 4096, 8192, 14, 2200, c);      /* cap */
    for (int i = -1; i <= 1; i++)                                                               /* billows */
        arc(r, cx + i * OP1_Q10(17), top, OP1_Q10(10) + swell / 2, OP1_Q10(9) + swell / 2, 0, 4096, 8, 1800, c);
    arc(r, cx, top + OP1_Q10(22), OP1_Q10(20) + swell, OP1_Q10(4), 0, 8192, 16, 1100, faint);
    for (int i = 0; i < 2; i++) {                                                               /* shock rings */
        const int age = (int)((t * 2u + (uint32_t)i * 24u) % 48u);
        arc(r, cx, base, OP1_Q10(10 + age), OP1_Q10(2 + age / 8), 0, 8192, 24, 900, faint);
    }
}

/* ---- the sky going by: the higher the ratio, the higher he flies ---- */
/* where a thing is now: it enters on the right, leaves on the left and comes round again */
static int scroll_x(int start, uint32_t t, int speed) { return 359 - (int)((t * (uint32_t)speed / 4u + (uint32_t)start) % 400u); }

/* keep the scenery off the four corner read-outs */
static int clear_at(int x, int y, int half_w, int half_h)
{
    const int side = x - half_w < 82 || x + half_w > 238;
    return x + half_w < 318 && x - half_w > 1 && !(side && ((y + half_h > 17 && y - half_h < 50) || y + half_h > 112));
}

static void cloud(void *r, int x, int y, int s, const uint8_t *c)
{
    if (!clear_at(x, y, 2 * s + 2, s)) return;
    const int32_t X = OP1_Q10(x), Y = OP1_Q10(y), u = OP1_Q10(s);
    arc(r, X - u, Y, u, u * 3 / 4, 2048, 6800, 6, 1100, c);
    arc(r, X, Y - u / 3, u, u, 4600, 7600, 6, 1100, c);
    arc(r, X + u, Y, u, u * 3 / 4, 5600, 10240, 6, 1100, c);
    seg(r, X - u, Y + u * 3 / 4, X + u, Y + u * 3 / 4, 1100, c);
}

static void planet(void *r, int x, int y, int rad, int ringed, const uint8_t *c, const uint8_t *ring)
{
    if (!clear_at(x, y, ringed ? rad * 2 : rad, rad)) return;
    const int32_t X = OP1_Q10(x), Y = OP1_Q10(y), R = OP1_Q10(rad);
    arc(r, X, Y, R, R, 0, 8192, 14, 1500, c);
    arc(r, X, Y, R * 2 / 3, R * 2 / 3, 4300, 5900, 4, 900, c);
    if (ringed) arc(r, X, Y, R * 2, R / 2, 7700, 12800, 16, 1000, ring);    /* passes in front only */
}

static void star(void *r, int x, int y, int len, const uint8_t *c)
{
    if (!clear_at(x, y, len + 1, 2)) return;
    seg(r, OP1_Q10(x), OP1_Q10(y), OP1_Q10(x + len), OP1_Q10(y), len > 1 ? 800 : 1500, c);
}

/* light speed: streaks that stretch and tear past as the speed builds (warp 0..64), cut short of the read-outs */
static void warp_draw(void *r, uint32_t travel, int warp)
{
    static const uint8_t white[4] = { 0xf0, 0xf6, 0xff, 255 }, blue[4] = { 0x6c, 0xa8, 0xff, 255 },
                         deep[4] = { 0x38, 0x58, 0xb8, 255 };
    static const uint8_t lane[18] = { 4, 12, 20, 27, 34, 41, 48, 55, 61, 68, 74, 80, 86, 91, 8, 38, 64, 84 };
    for (int i = 0; i < 18; i++) {
        const int len = 3 + warp * (8 + (i % 5) * 4) / 16;
        const int x = 320 - (int)((travel * (uint32_t)(6 + i % 4) / 16u + (uint32_t)i * 137u) % 430u);
        const uint8_t *c = i % 3 == 0 ? white : (i % 3 == 1 ? blue : deep);
        for (int at = 0; at < len; at += 8) {
            const int a = x + at, w = len - at < 8 ? len - at : 8;
            if (w > 1 && clear_at(a + w / 2, lane[i], w / 2, 2))
                seg(r, OP1_Q10(a), OP1_Q10(lane[i]), OP1_Q10(a + w), OP1_Q10(lane[i]), i % 3 == 0 ? 1200 : 800, c);
        }
    }
}

static void sky_draw(void *r, uint32_t t, int ratio, uint32_t travel, int warp)
{
    static const uint8_t white[4] = { 0xb8, 0xc8, 0xe8, 255 }, grey[4] = { 0x60, 0x70, 0x98, 255 },
                         sun[4] = { 0xff, 0xd0, 0x50, 255 }, moon[4] = { 0xe8, 0xe4, 0xc8, 255 },
                         mars[4] = { 0xd8, 0x60, 0x48, 255 }, gas[4] = { 0xc8, 0x98, 0xf0, 255 },
                         ice[4] = { 0x58, 0xd8, 0xd0, 255 };
    static const uint8_t at[14][2] = { {20,7}, {52,66}, {95,4}, {130,86}, {175,12}, {205,72}, {240,58}, {270,9},
                                       {300,80}, {66,90}, {150,56}, {110,30}, {222,28}, {188,90} };
    if (ratio == 5) {                                                    /* NUKE: light speed */
        warp_draw(r, travel, warp);
        planet(r, scroll_x(40, travel / 16u, 9), 72, 8, 1, gas, moon);
        planet(r, scroll_x(250, travel / 16u, 13), 16, 5, 0, mars, mars);
        return;
    }
    if (ratio >= 2) {                                                    /* 12 and up: stars; ALL: they streak */
        const int len = ratio >= 4 ? 9 : 0, speed = ratio >= 4 ? 24 : 3;
        for (int i = 0; i < 14; i++)
            star(r, scroll_x(at[i][0] * 4 / 3, t, speed + (i & 1) * 2), at[i][1], len, (i % 3) ? grey : white);
    }
    if (ratio <= 1) {                                                    /* 4 and 8: clouds */
        cloud(r, scroll_x(0, t, 6), 62, 11, white);
        cloud(r, scroll_x(110, t, 4), 11, 7, grey);
        cloud(r, scroll_x(215, t, 9), 80, 9, white);
        cloud(r, scroll_x(310, t, 3), 46, 8, grey);
    }
    if (ratio == 1) planet(r, scroll_x(60, t, 1), 14, 9, 0, sun, sun);   /* 8: up with the sun and the birds */
    if (ratio == 1) for (int i = 0; i < 3; i++) {
        const int x = scroll_x(170 + 18 * i, t, 7), y = 68 + 7 * (i & 1), flap = (ui_sin((int32_t)(t * 1500u + (uint32_t)i * 2000u)) * 3) >> 15;
        if (clear_at(x, y, 6, 4)) {
            seg(r, OP1_Q10(x - 5), OP1_Q10(y - flap), OP1_Q10(x), OP1_Q10(y), 900, white);
            seg(r, OP1_Q10(x), OP1_Q10(y), OP1_Q10(x + 5), OP1_Q10(y - flap), 900, white);
        }
    }
    if (ratio == 2) {                                                    /* 12: the moon over the last clouds */
        planet(r, scroll_x(80, t, 2), 40, 13, 0, moon, moon);
        cloud(r, scroll_x(250, t, 5), 82, 9, grey);
    }
    if (ratio >= 3 && ratio <= 4) {                                      /* 20 and ALL: out among the planets */
        const int fast = ratio == 4 ? 3 : 1;
        planet(r, scroll_x(20, t, 3 * fast), 68, 11, 1, gas, moon);
        planet(r, scroll_x(160, t, 2 * fast), 14, 7, 0, mars, mars);
        planet(r, scroll_x(285, t, 4 * fast), 82, 6, 0, ice, ice);
    }
    if (ratio == 4) {                                                    /* ALL: a comet tears past */
        const int x = scroll_x(90, t, 34);
        if (clear_at(x + 14, 58, 18, 8)) {
            planet(r, x, 58, 3, 0, sun, sun);
            for (int i = -1; i <= 1; i++) seg(r, OP1_Q10(x + 5), OP1_Q10(58 + 2 * i), OP1_Q10(x + 30), OP1_Q10(58 + 5 * i), 900, sun);
        }
    }
}
