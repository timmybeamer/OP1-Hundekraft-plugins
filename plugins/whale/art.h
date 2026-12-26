/* Shared drawing for the GOAT screens: short raster lines only, integers only.
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
static const uint8_t ui_col[4][4] = { { 0x4a, 0x7d, 0xff, 255 }, { 0x2f, 0xd6, 0x7a, 255 },
                                      { 0xf0, 0xf0, 0xf0, 255 }, { 0xff, 0x6a, 0x2a, 255 } };

static inline int32_t ui_sin(int32_t k) { return OP1_SINE_TABLE[k & 8191]; }      /* 8192 = one turn, Q15 */
static inline int32_t ui_cos(int32_t k) { return ui_sin(k + 2048); }

static void ui_shade(uint8_t out[4], const uint8_t *c, int32_t q15)               /* c, dimmed */
{
    for (int i = 0; i < 3; i++) out[i] = (uint8_t)((c[i] * q15) >> 15);
    out[3] = 255;
}

/* corner readout: 0 top left (blue), 1 top right (green), 2 bottom left (white), 3 bottom right (orange).
 * word NULL shows the value as 0..99; an underline marks the second setting. */
static void ui_corner(void *r, int corner, const char *name, int32_t value, const char *word, int second)
{
    const uint8_t *c = ui_col[corner];
    char d[3] = { 0, 0, 0 };
    if (!word) {
        const int v = (value * 100) >> 15;
        if (v >= 10) { d[0] = (char)('0' + v / 10); d[1] = (char)('0' + v % 10); } else d[0] = (char)('0' + v);
        word = d;
    }
    int ln = 0, lw = 0;
    while (name[ln]) ln++;
    while (word[lw]) lw++;
    const int right = corner & 1, bottom = corner >> 1;
    const int y = bottom ? 116 : 20;
    const int xn = right ? 312 - 9 * ln : 8, xw = right ? 312 - 12 * lw : 8;
    sf_text(r, OP1_Q10(xn), OP1_Q10(y), 1536, name, 1500, c);
    if (second) sf_line(r, OP1_Q10(xn), OP1_Q10(y + 11), OP1_Q10(xn + 9), OP1_Q10(y + 11), 1500, c);
    sf_text(r, OP1_Q10(xw), OP1_Q10(y + 14), OP1_Q10(2), word, 1800, c);
}

/* wave slider, shown while blue is on its second setting: sine - triangle - square */
static void ui_wave_slider(void *r, int32_t value)
{
    const uint8_t *c = ui_col[0];
    uint8_t dim[4];
    ui_shade(dim, c, 12000);
    for (int i = 0; i < 16; i++)                                   /* track x 96..224, short lines only */
        sf_line(r, OP1_Q10(96 + 8 * i), OP1_Q10(127), OP1_Q10(104 + 8 * i), OP1_Q10(127), 1200, dim);
    for (int i = 0; i < 3; i++)                                    /* notches: sine, triangle, square */
        sf_line(r, OP1_Q10(96 + 64 * i), OP1_Q10(124), OP1_Q10(96 + 64 * i), OP1_Q10(130), 1200, dim);
    const int32_t x = OP1_Q10(96) + (value << 2);                  /* 0..32767 -> 0..128 px */
    sf_line(r, x, OP1_Q10(122), x, OP1_Q10(132), 3400, c);
    const char *word = value < 8192 ? "SINE" : (value < 24576 ? "TRIANGLE" : "SQUARE");
    int n = 0;
    while (word[n]) n++;
    sf_text(r, OP1_Q10(160) - OP1_Q10(9 * n - 3) / 2, OP1_Q10(133), 1536, word, 1500, c);
}
