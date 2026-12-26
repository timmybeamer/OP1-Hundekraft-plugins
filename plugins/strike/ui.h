/* small drawing helpers. Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
static const uint8_t ui_col[4][4] = { { 0x4a, 0x7d, 0xff, 255 }, { 0x2f, 0xd6, 0x7a, 255 },
                                      { 0xf0, 0xf0, 0xf0, 255 }, { 0xff, 0x6a, 0x2a, 255 } };

static inline int32_t ui_sin(int32_t k) { return OP1_SINE_TABLE[k & 8191]; }      /* 8192 = one turn, Q15 */
static inline int32_t ui_cos(int32_t k) { return ui_sin(k + 2048); }

static void ui_shade(uint8_t out[4], const uint8_t *c, int32_t q15)               /* c, dimmed */
{
    for (int i = 0; i < 3; i++) out[i] = (uint8_t)((c[i] * q15) >> 15);
    out[3] = 255;
}

