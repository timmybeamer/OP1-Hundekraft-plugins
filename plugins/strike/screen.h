/* STRIKE's screen: the drum list on the left, and the beat as a tilted orbit of eight rings round a centrepiece that changes with the style of beat.
 * Short lines and integers only. Copyright (C) 2026 Tim Bran.
 * GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#define CX 196
#define CY 78
#define BITS 56
static const uint8_t lane_col[LANES][3] = { { 255,70,90 }, { 255,150,40 }, { 255,225,60 }, { 110,240,110 },
                                            { 40,220,200 }, { 60,160,255 }, { 140,110,255 }, { 240,90,230 } };
static const char *const lane_name[LANES] = { "KICK", "SNAR", "CLAP", "HAT", "OPEN", "LOW", "HIGH", "ZAP" };
static const char *const kit_short[KITS] = { "NE", "DE", "GA", "JU", "GL", "FA", "BL", "80", "RE" };

typedef struct { int sel, playing, bpm, shift, page[4], level, punch, filter, armed, mute, locked; } look_t;
typedef struct { int16_t x, y, vx, vy; uint8_t life, lane; } bit_t;
typedef struct {
    bit_t bit[BITS];
    uint8_t seen[LANES], next;
    int32_t flash[LANES], wave[3], spin, tilt, kick, snare;
    uint32_t t, dice;
} art_t;

static void tint(uint8_t out[4], int l, int32_t q15)
{
    for (int i = 0; i < 3; i++) out[i] = (uint8_t)((lane_col[l][i] * q15) >> 15);
    out[3] = 255;
}
static void px(void *r, int x0, int y0, int x1, int y1, int w, const uint8_t *c)
{
    sf_line(r, OP1_Q10(x0), OP1_Q10(y0), OP1_Q10(x1), OP1_Q10(y1), w, c);
}
/* a point on ring rx at angle a (8192 a turn, 0 at the top), in Q10 */
static void orbit(int rx, int32_t a, int32_t *x, int32_t *y)
{
    a -= 2048;
    *x = OP1_Q10(CX) + ((rx * ui_cos(a)) >> 5);
    *y = OP1_Q10(CY) + ((((rx * 133) >> 8) * ui_sin(a)) >> 5);
}
static void arc(void *r, int rx, int32_t from, int32_t span, int parts, int w, const uint8_t *c)
{
    int32_t x0, y0, x1, y1;
    orbit(rx, from, &x0, &y0);
    for (int k = 1; k <= parts; k++) {
        orbit(rx, from + span * k / parts, &x1, &y1);
        sf_line(r, x0, y0, x1, y1, w, c);
        x0 = x1; y0 = y1;
    }
}

/* the core: a twenty-sided wire solid, tumbling; the beat swells it and morph drives every other point out */
static void core(void *r, const art_t *A, int morph, const uint8_t *front, const uint8_t *back)
{
    static const int8_t P[12][3] = { {0,53,86},{0,-53,86},{0,53,-86},{0,-53,-86},{53,86,0},{-53,86,0},
                                     {53,-86,0},{-53,-86,0},{86,0,53},{-86,0,53},{86,0,-53},{-86,0,-53} };
    static const uint8_t E[30][2] = { {0,1},{0,4},{0,5},{0,8},{0,9},{1,6},{1,7},{1,8},{1,9},{2,3},{2,4},{2,5},
        {2,10},{2,11},{3,6},{3,7},{3,10},{3,11},{4,5},{4,8},{4,10},{5,9},{5,11},{6,7},{6,8},{6,10},{7,9},{7,11},
        {8,10},{9,11} };
    int32_t x[12], y[12], z[12];
    const int32_t ca = ui_cos(A->spin), sa = ui_sin(A->spin), cb = ui_cos(A->tilt), sb = ui_sin(A->tilt);
    const int size = 17 + (int)((A->kick * 9) >> 15);
    const int lift = (int)(ui_sin((int32_t)(A->t * 90u)) * 3 >> 15);
    for (int i = 0; i < 12; i++) {
        const int reach = size + ((i & 1) ? (morph * size) >> 7 : -((morph * size) >> 9));
        const int32_t px_ = P[i][0] * reach, py_ = P[i][1] * reach, pz_ = P[i][2] * reach;
        const int32_t x1 = (px_ * ca - pz_ * sa) >> 15, z1 = (px_ * sa + pz_ * ca) >> 15;
        const int32_t y1 = (py_ * cb - z1 * sb) >> 15;
        z[i] = (py_ * sb + z1 * cb) >> 15;
        x[i] = OP1_Q10(CX) + (x1 * 1024) / 100;
        y[i] = OP1_Q10(CY - 6 + lift) + (y1 * 1024) / 100;
    }
    for (int near = 0; near < 2; near++)
        for (int e = 0; e < 30; e++) {
            const int a = E[e][0], b = E[e][1];
            if ((z[a] + z[b] < 0) != near) continue;
            sf_line(r, x[a], y[a], x[b], y[b], near ? 1300 + (A->snare >> 5) : 600, near ? front : back);
        }
}

/* each style of beat has its own centrepiece, in its own colour */
static int style_of(int beat_at)
{
    static const uint8_t upto[7] = { 6, 14, 20, 24, 32, 42, 50 };    /* house, techno, breaks, trap, uk, club, odd */
    int s = 0;
    while (s < 7 && beat_at >= upto[s]) s++;
    return s;                                                       /* 7: the 3/4 and 6/8 ones */
}
/* an ellipse of straight pieces round (cx, cy), all in Q10 but the radii, which are pixels */
static void ring(void *r, int32_t cx, int32_t cy, int rx, int ry, int parts, int32_t turn, int w, const uint8_t *c)
{
    int32_t x0 = cx + ((rx * ui_cos(turn)) >> 5), y0 = cy + ((ry * ui_sin(turn)) >> 5);
    for (int k = 1; k <= parts; k++) {
        const int32_t a = turn + 8192 * k / parts;
        const int32_t x1 = cx + ((rx * ui_cos(a)) >> 5), y1 = cy + ((ry * ui_sin(a)) >> 5);
        sf_line(r, x0, y0, x1, y1, w, c);
        x0 = x1; y0 = y1;
    }
}
static void centre(void *r, const art_t *A, int style, const view_t *v, int morph, const uint8_t *front, const uint8_t *back)
{
    const int32_t cx = OP1_Q10(CX), cy = OP1_Q10(CY - 6);
    const int kick = (int)((A->kick * 7) >> 15), snare = (int)(A->snare >> 12);
    const int w = 1200 + (A->snare >> 5);
    if (style == 0) {                                               /* house, disco: a mirror ball */
        const int R = 21 + kick;
        sf_line(r, cx, OP1_Q10(22), cx, cy - OP1_Q10(R), 600, back);
        ring(r, cx, cy, R, R, 18, 0, w, front);
        for (int k = -1; k <= 1; k++) ring(r, cx, cy + OP1_Q10(k * R / 2), k ? R * 7 / 8 : R, R / 6, 10, 0, 700, back);
        for (int k = 0; k < 3; k++) {
            int m = (R * ui_sin((int32_t)(A->spin / 2) + k * 1365)) >> 15;
            ring(r, cx, cy, m < 0 ? -m : m, R, 10, 0, 800, front);
        }
        for (int k = 0; k < 4; k++) {                               /* glints */
            const int32_t a = (int32_t)(A->t * 40u) + k * 2048 + 700;
            const int from = R + 4, to = R + 7 + snare;
            sf_line(r, cx + ((from * ui_cos(a)) >> 5), cy + ((from * ui_sin(a)) >> 5),
                    cx + ((to * ui_cos(a)) >> 5), cy + ((to * ui_sin(a)) >> 5), 1100, front);
        }
    } else if (style == 1) {                                        /* techno, electro: the wire solid */
        core(r, A, morph, front, back);
    } else if (style == 2) {                                        /* breaks, hip hop: a record */
        const int32_t turn = A->spin * 3 - (A->snare >> 4);         /* the snare drags it back */
        ring(r, cx, cy, 33, 19, 20, 0, w, front);
        ring(r, cx, cy, 26, 15, 16, 0, 600, back);
        ring(r, cx, cy, 19, 11, 14, 0, 600, back);
        ring(r, cx, cy, 9 + kick / 2, 5 + kick / 3, 10, 0, 1800, front);
        for (int k = 0; k < 2; k++) {
            const int32_t a = turn + k * 4096;
            sf_line(r, cx + ((12 * ui_cos(a)) >> 5), cy + ((7 * ui_sin(a)) >> 5),
                    cx + ((31 * ui_cos(a)) >> 5), cy + ((18 * ui_sin(a)) >> 5), 900, front);
        }
        sf_line(r, cx + OP1_Q10(40), cy - OP1_Q10(20), cx + OP1_Q10(34), cy - OP1_Q10(2), 1400, ui_col[2]);
        sf_line(r, cx + OP1_Q10(34), cy - OP1_Q10(2), cx + OP1_Q10(21), cy + OP1_Q10(5), 1400, ui_col[2]);
    } else if (style == 3) {                                        /* trap, grime: a speaker that pumps */
        ring(r, cx, cy, 25, 25, 20, 0, 1400, front);
        ring(r, cx, cy, 17 + kick, 17 + kick, 16, 0, w, front);
        ring(r, cx, cy, 7 + kick / 2, 7 + kick / 2, 10, 0, 2200, front);
        for (int k = 0; k < 4; k++) ring(r, cx + OP1_Q10((k & 1) ? 26 : -26), cy + OP1_Q10((k & 2) ? 22 : -22), 2, 2, 5, 0, 800, back);
        for (int k = 0; k < 3 && A->kick > 2000 + k * 6000; k++)    /* air moving */
            for (int side = -1; side <= 1; side += 2) {
                const int x = side * (32 + k * 5);
                sf_line(r, cx + OP1_Q10(x), cy - OP1_Q10(7 + k * 2), cx + OP1_Q10(x + side * 2), cy, 900, front);
                sf_line(r, cx + OP1_Q10(x + side * 2), cy, cx + OP1_Q10(x), cy + OP1_Q10(7 + k * 2), 900, front);
            }
    } else if (style == 4) {                                        /* UK and bass: a tunnel coming at you */
        for (int k = 0; k < 6; k++) {
            const int far = (int)((A->t * 2u + (uint32_t)k * 16u) % 96u);
            const int R = 3 + (far * far) / 300 + (far > 48 ? kick / 2 : 0);
            ring(r, cx, cy, R * 3 / 2, R, 6, far * 24 + A->spin / 4, 500 + far * 12, far > 40 ? front : back);
        }
    } else if (style == 5) {                                        /* club and global: a sun, a ray for each hit */
        ring(r, cx, cy, 11 + kick, 11 + kick, 16, 0, w, front);
        for (int k = 0; k < 16; k++) {
            const int32_t a = k * 512 + A->spin / 3;
            const int from = 15 + kick, to = from + 4 + (int)((A->flash[k & 7] * 13) >> 15) + ((k & 1) ? 0 : 3);
            sf_line(r, cx + ((from * ui_cos(a)) >> 5), cy + ((from * ui_sin(a)) >> 5),
                    cx + ((to * ui_cos(a)) >> 5), cy + ((to * ui_sin(a)) >> 5), 1000, (k & 1) ? back : front);
        }
    } else if (style == 6) {                                        /* rock and odd ones: a knot that writhes */
        const int Rx = 34 + kick, Ry = 21 + snare;
        int32_t x0 = 0, y0 = 0;
        for (int k = 0; k <= 48; k++) {
            const int32_t a = k * 8192 / 48;
            const int32_t x1 = cx + ((Rx * ui_sin(a * 3 + A->spin)) >> 5), y1 = cy + ((Ry * ui_sin(a * (2 + (morph > 63)) + A->tilt)) >> 5);
            if (k) sf_line(r, x0, y0, x1, y1, w - 300, (k / 8) & 1 ? back : front);
            x0 = x1; y0 = y1;
        }
    } else {                                                        /* 3/4 and 6/8: a metronome */
        const int32_t swing = (ui_sin((int32_t)(((int32_t)v->step * 256 + v->frac) * 8192 / ((v->len ? v->len : 12) * 128))) * 900) >> 15;
        const int32_t foot = cy + OP1_Q10(20);
        const int32_t tx = cx + ((40 * ui_sin(swing)) >> 5), ty = foot - ((40 * ui_cos(swing)) >> 5);
        sf_line(r, cx - OP1_Q10(20), foot + OP1_Q10(5), cx - OP1_Q10(7), cy - OP1_Q10(22), 900, back);
        sf_line(r, cx - OP1_Q10(7), cy - OP1_Q10(22), cx + OP1_Q10(7), cy - OP1_Q10(22), 900, back);
        sf_line(r, cx + OP1_Q10(7), cy - OP1_Q10(22), cx + OP1_Q10(20), foot + OP1_Q10(5), 900, back);
        sf_line(r, cx - OP1_Q10(20), foot + OP1_Q10(5), cx + OP1_Q10(20), foot + OP1_Q10(5), 1400, front);
        sf_line(r, cx, foot, tx, ty, 1500, front);
        ring(r, cx + ((27 * ui_sin(swing)) >> 5), foot - ((27 * ui_cos(swing)) >> 5), 5 + kick / 2, 5 + kick / 2, 8, 0, 1800, front);
    }
}

/* a little picture of the sound: how long it lasts and how noisy it is */
static void thumb(void *r, int x, int y, const sound_t *s, const uint8_t *c)
{
    int amp = 5 * 16, lx = x, ly = y;
    const int fall = s->d > 120 ? 40 : 6 + s->d / 3;
    uint32_t n = 12345u + s->filt;
    int ph = 0;
    for (int i = 1; i <= 9; i++) {
        n = n * 1103515245u + 12345u;
        ph += 1 + (s->hz > 300) + (s->sweep > 500 && i < 4);
        int v = (ph & 1) ? amp : -amp;
        v = (v * s->tone + (int)((n >> 16) % (2u * amp + 1) - amp) * (16 - s->tone)) >> 4;
        const int nx = x + i * 3, ny = y + (v >> 4);
        px(r, lx, ly, nx, ny, 800, c);
        lx = nx; ly = ny;
        amp -= (amp * fall) >> 6;
    }
}

static void strike_draw(void *r, art_t *A, const view_t *v, const choice_t *c, const look_t *u)
{
    uint8_t col[4], dim[4], white[4] = { 235, 240, 255, 255 }, grey[4] = { 70, 78, 100, 255 };
    const beat_t *b = &beat[c->beat];
    const int go = u->playing;                                  /* stopped: everything holds still */
    A->t += go;
    if (!go) { for (int i = 0; i < BITS; i++) A->bit[i].life = 0; for (int k = 0; k < 3; k++) A->wave[k] = 0; A->kick = A->snare = 0; }
    for (int l = 0; l < LANES; l++) {
        A->flash[l] -= A->flash[l] >> 2;
        if (A->seen[l] == v->hits[l]) continue;
        A->seen[l] = v->hits[l];
        A->flash[l] = 32767;
        if (l == 0) { A->kick = 32767; for (int k = 0; k < 3; k++) if (!A->wave[k]) { A->wave[k] = 1; break; } }
        if (l == 1 || l == 2) A->snare = 32767;
        const int many = l == 1 || l == 2 ? 10 : (l == 0 || l == 7 ? 7 : 3);
        int32_t sx, sy;
        orbit(38 + l * 9, (int32_t)v->step * 8192 / b->len, &sx, &sy);
        for (int k = 0; k < many; k++) {
            A->dice = A->dice * 1103515245u + 12345u;
            bit_t *q = &A->bit[A->next];
            A->next = (uint8_t)((A->next + 1) % BITS);
            q->x = (int16_t)(sx >> 6); q->y = (int16_t)(sy >> 6);       /* Q4 */
            q->vx = (int16_t)(((int)((A->dice >> 8) & 63) - 32));
            q->vy = (int16_t)(-(int)((A->dice >> 17) & 47) - 6);
            q->life = (uint8_t)(14 + ((A->dice >> 24) & 7)); q->lane = (uint8_t)l;
        }
    }
    if (go) A->spin += 34 + (A->kick >> 8);
    if (go) A->tilt += 13 + (A->snare >> 9);
    A->kick -= A->kick >> 2; A->snare -= A->snare >> 2;

    /* dust drifting outwards */
    for (int i = 0; i < 22; i++) {
        const int32_t a = i * 2731, far = (int32_t)((A->t * (2 + i % 3) + i * 47u) % 150u);
        const int x = CX + ((far * ui_cos(a)) >> 15), y = CY + ((far * ui_sin(a)) >> 16);
        if (x < 90 || x > 317 || y < 22 || y > 134) continue;
        col[0] = col[1] = (uint8_t)(20 + far / 2); col[2] = (uint8_t)(40 + far); col[3] = 255;
        px(r, x, y, x + 1, y, 700, col);
    }
    /* kick shockwaves */
    for (int k = 0; k < 3; k++) {
        if (!A->wave[k]) continue;
        const int rx = 30 + A->wave[k] * 13;
        if (rx > 112) { A->wave[k] = 0; continue; }
        tint(col, 0, 26000 - A->wave[k] * 3800);
        arc(r, rx, 0, 8192, 24, 900, col);
        A->wave[k]++;
    }
    /* rings and the steps on them, outer first */
    for (int l = LANES - 1; l >= 0; l--) {
        const int rx = 38 + l * 9;
        tint(dim, l, 4500 + (A->flash[l] >> 2));
        arc(r, rx, 0, 8192, 24, 600, dim);
        if (!b->lane[l] || (u->mute & (1 << l))) continue;
        const int span = 8192 / b->len;
        for (int s = 0; s < b->len; s++) {
            const char what = b->lane[l][s];
            if (what == '.') continue;
            const int now = u->playing && s == v->step;
            if (now) tint(col, l, 32767); else tint(col, l, what == 'o' ? 11000 : 20000);
            if (now && A->flash[l] > 16000) { col[0] = col[1] = col[2] = 255; }
            arc(r, rx, s * span - span / 4, span / 2, 2, now ? 3200 : (l == u->sel ? 2600 : 1700), col);
        }
    }
    /* the sweeping beam, with its tail */
    const int32_t at = ((int32_t)v->step * 256 + v->frac) * 8192 / (b->len * 256);
    for (int k = 5; k >= 0; k--) {
        int32_t x0, y0, x1, y1;
        orbit(30, at - k * 90, &x0, &y0);
        orbit(106, at - k * 90, &x1, &y1);
        col[0] = col[1] = (uint8_t)(200 >> k); col[2] = (uint8_t)(255 >> (k > 3 ? k - 3 : 0)); col[3] = 255;
        if (k) { col[2] = (uint8_t)(230 >> k); }
        sf_line(r, x0, y0, x1, y1, k ? 700 : 1300, col);
    }
    /* the centrepiece */
    const int style = style_of(c->beat);
    tint(col, (style + 5) % LANES, 24000 + (A->kick >> 3));
    if (A->snare > 20000) { col[0] = col[1] = col[2] = 255; }
    tint(dim, (style + 5) % LANES, 9000);
    centre(r, A, style, v, c->morph, col, dim);
    /* sparks */
    for (int i = 0; i < BITS; i++) {
        bit_t *q = &A->bit[i];
        if (!q->life) continue;
        const int32_t x = q->x, y = q->y;
        q->x = (int16_t)(q->x + q->vx); q->y = (int16_t)(q->y + q->vy);
        q->vy = (int16_t)(q->vy + 5); q->life--;
        if (q->x < 90 * 16 || q->x > 318 * 16 || q->y < 20 * 16 || q->y > 135 * 16) { q->life = 0; continue; }
        tint(col, q->lane, 9000 + q->life * 1100);
        sf_line(r, x * 64, y * 64, q->x * 64, q->y * 64, 500 + q->life * 55, col);
    }
    /* the drum list */
    for (int l = 0; l < LANES; l++) {
        const int y = 27 + l * 14;
        tint(col, l, 13000 + (A->flash[l] >> 1) + (l == u->sel ? 6000 : 0));
        thumb(r, 5, y, &kit[c->from[l]][l], col);
        const int off = (u->mute >> l) & 1;
        if (off) { col[0] = grey[0]; col[1] = grey[1]; col[2] = grey[2]; px(r, 34, y, 62, y, 1100, ui_col[3]); }
        sf_text(r, OP1_Q10(36), OP1_Q10(y - 4), 1024, lane_name[l], l == u->sel ? 1500 : 1000, col);
        sf_text(r, OP1_Q10(64), OP1_Q10(y - 4), 1024, kit_short[c->from[l]], 900, l == u->sel ? white : grey);
        const int w = (v->level[l] * 30) >> 15;
        if (w > 1) { tint(col, l, 32767); px(r, 36, y + 5, 36 + (w > 40 ? 40 : w), y + 5, 900, col); }
        if (l == u->sel) {
            const uint8_t *g = ui_col[1];
            px(r, 2, y - 7, 78, y - 7, 1000, g); px(r, 78, y - 7, 78, y + 7, 1000, g);
            px(r, 78, y + 7, 2, y + 7, 1000, g); px(r, 2, y + 7, 2, y - 7, 1000, g);
        }
    }
    /* top line, each word in its knob's colour; a bar under it marks the pushed setting */
    static const char *const second[4] = { "SWING", "KIT", "MORPH", "" };
    char num[4][8];
    const int vals[4] = { c->swing, 0, (c->morph * 99) >> 7, u->level };
    for (int i = 0; i < 4; i++) { const int n = vals[i]; num[i][0] = (char)('0' + n / 10 % 10); num[i][1] = (char)('0' + n % 10); num[i][2] = 0; }
    const char *top[4] = { b->name, lane_name[u->sel], kit_name[c->from[u->sel]], u->playing ? num[3] : "STOP" };
    static const int16_t tx[4] = { 3, 98, 172, 268 };
    for (int i = 0; i < 4 && !u->shift; i++) {
        const char *word = top[i];
        if (i < 3 && u->page[i]) {
            if (i == 1) word = kit_name[c->from[0]];
            else {
                char *o = num[i];
                const char *h = second[i];
                const int n = vals[i];
                int k = 0;
                while (h[k] && k < 4) { o[k] = h[k]; k++; }
                o[k++] = ' '; o[k++] = (char)('0' + n / 10 % 10); o[k++] = (char)('0' + n % 10); o[k] = 0;
                word = o;
            }
        }
        sf_text(r, OP1_Q10(tx[i]), OP1_Q10(4), 2048, word, 1800, ui_col[i]);
        if (i < 3 && u->page[i]) px(r, tx[i], 19, tx[i] + 24, 19, 1500, ui_col[i]);
    }
    char bpm[8] = { (char)('0' + u->bpm / 100 % 10), (char)('0' + u->bpm / 10 % 10), (char)('0' + u->bpm % 10), ' ', 'B', 'P', 'M', 0 };
    sf_text(r, OP1_Q10(274), OP1_Q10(130), 1024, u->bpm < 100 ? bpm + 1 : bpm, 1000, grey);
    if (u->shift) {                                             /* Shift held: the top line shows what it turns */
        const int f = u->filter, m = f < 0 ? -f : f, t = (c->tune * 100) >> 15;
        char filt[8] = { f < 0 ? 'L' : 'H', 'P', ' ', (char)('0' + m / 10), (char)('0' + m % 10), 0 };
        char busy[8] = { 'B', 'U', 'S', 'Y', (char)(c->density > 9 ? '1' : ' '), (char)('0' + c->density % 10), 0 };
        char tune[8] = { 'T', 'U', 'N', ' ', (char)('0' + t / 10 % 10), (char)('0' + t % 10), 0 };
        sf_text(r, OP1_Q10(3), OP1_Q10(4), 2048, f ? filt : "FILTER", 1800, ui_col[0]);
        sf_text(r, OP1_Q10(78), OP1_Q10(4), 2048, busy, 1800, ui_col[1]);
        sf_text(r, OP1_Q10(164), OP1_Q10(4), 2048, tune, 1800, ui_col[2]);
        sf_text(r, OP1_Q10(252), OP1_Q10(4), 2048, punch_name[u->armed], u->punch ? 1800 : 1100, ui_col[3]);
        static const char *const push[4] = { "FILL", "MUTE", "ALL ON", "FIRE" };
        static const int16_t px_[4] = { 90, 132, 176, 230 };
        for (int i = 0; i < 4; i++) sf_text(r, OP1_Q10(px_[i]), OP1_Q10(129), 1024, push[i], 1200, ui_col[i]);
    }
    if (u->locked) sf_text(r, OP1_Q10(138), OP1_Q10(24), 1024, "LOCKED", 1300, ui_col[2]);
    if (u->punch) {                                             /* a live effect: a frame of torn orange lines */
        for (int i = 0; i < 9; i++) {
            A->dice = A->dice * 1103515245u + 12345u;
            const int y = 24 + (int)((A->dice >> 16) % 108u), x = 84 + (int)((A->dice >> 8) % 190u);
            px(r, x, y, x + 8 + (int)(A->dice & 31u), y, 900 + (u->punch << 7), ui_col[3]);
        }
        px(r, 82, 22, 317, 22, 1400, ui_col[3]); px(r, 317, 22, 317, 137, 1400, ui_col[3]);
        px(r, 317, 137, 82, 137, 1400, ui_col[3]); px(r, 82, 137, 82, 22, 1400, ui_col[3]);
    }
}
