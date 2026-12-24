/* BOBBER FET: a 1176-style FET compressor.
 *   blue  : input (drives into the fixed threshold)   push blue, then turn: ratio 4, 8, 12, 20, ALL, NUKE
 *   green : output                                    push green, then turn: distortion off, 2, 3, 2+3
 *   white : attack  (clockwise = faster, 800 to 20 microseconds)
 *   orange: release (clockwise = faster, 680 to 18 ms)
 * Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "../../screens/stroke_font.h"
#include "art.h"
#include "comp.h"
#include "bobber.h"

static bf_state_t st[3];
static volatile int32_t squeeze[3];                                    /* gain reduction for the screen, Q16 */

static int ratio_of(const int16_t *p)
{
    const int i = (p[5] > 0 ? p[5] * 6 : 0) >> 15;
    return i > 5 ? 5 : i;
}

static int dist_of(const int16_t *p)
{
    const int i = (p[6] > 0 ? p[6] * 4 : 0) >> 15;
    return i > 3 ? 3 : i;
}

static void bf_init(int pos)
{
    bf_state_t *s = &st[pos % 3];
    s->env = 0; s->slow = 0; s->dc_x = 0; s->dc_y = 0; squeeze[pos % 3] = 0;
}

static void bf_render(int pos, int16_t *buf, const int16_t *p)
{
    const int32_t gr = bf_block(&st[pos % 3], buf, OP1_FX_BLOCK, op1_fx_param_q15(p, 0), op1_fx_param_q15(p, 1),
                                op1_fx_param_q15(p, 2), op1_fx_param_q15(p, 3), ratio_of(p), dist_of(p));
    if (gr > squeeze[pos % 3]) squeeze[pos % 3] = gr;      /* hold the deepest dip until the screen has seen it */
}

const op1_fx_t FX_bobberfet = { bf_init, bf_render, { OP1_PRESS_PAGE_STEPS(6), OP1_PRESS_PAGE_STEPS(4), 0, 0 } };

/* ---- screen ---- */
static void ui_init(void *scr) { (void)scr; }
static void ui_update(void *scr, int dt)
{
    op1_screen_draw(scr, dt);
    void *r = op1_raster();
    int16_t k[4];
    op1_fx_knobs_live(k);
    const int pos = op1_fx_screen_pos();
    const int ratio = ratio_of(op1_fx_knobs(pos));
    static uint32_t t;
    static int32_t shown;                                              /* gain reduction, eased, Q16 */
    t++;
    const int32_t hit = squeeze[pos % 3];
    squeeze[pos % 3] = 0;
    if (hit > shown) shown = hit;                                      /* straight down on a hit .. */
    else shown -= (shown - hit) >> 1;                                  /* .. and eases back up */
    int db = (int)((shown >> 6) * 6) >> 10;                            /* whole dB */
    if (db > 24) db = 24;

    const int dist = dist_of(op1_fx_knobs(pos));
    const int nuke = ratio == 5;
    static uint32_t travel;                                            /* how far, and how fast, at light speed */
    static int warp;
    warp = nuke ? (warp < 64 ? warp + 2 : 64) : 0;                     /* about a second to get up to speed */
    travel += (uint32_t)warp;
    sky_draw(r, t, ratio, travel, warp);                               /* all of this goes behind him */
    if (nuke) nuke_draw(r, t, db);
    water_draw(r, t + travel / 16u, dist);                             /* the water rushes too */
    /* he holds the middle while the world goes by: up high, sinking with the gain reduction */
    int32_t sink = (shown >> 6) * 12;                                  /* 2 px per dB, Q10 */
    sink = sink > OP1_Q10(30) ? OP1_Q10(30) : sink;
    const int32_t x = OP1_Q10(160), y = OP1_Q10(40) + sink + ((ui_sin((int32_t)(t * 420u)) * 3) >> 5);
    const int32_t rattle = nuke ? ui_sin((int32_t)(t * 3300u)) >> 5 : 0;            /* the blast shakes him */
    if (dist & 1) ghost_draw(r, x - OP1_Q10(13) + rattle, y - OP1_Q10(4), 1);
    bobber_draw(r, x + rattle, y - rattle / 2, 1, ratio >= 4, t, db);
    if (dist & 2) zaps_draw(r, x, y, t);

    /* the ratio buttons: all four light up for ALL */
    static const char *const btn[4] = { "4", "8", "12", "20" };
    static const uint8_t off[4] = { 0x50, 0x58, 0x70, 255 };
    for (int i = 0; i < 4; i++) {
        const int on = ratio == 4 || ratio == i;
        const int bx = 104 + 26 * i;
        sf_text(r, OP1_Q10(bx - (i < 2 ? 3 : 6)), OP1_Q10(105), 1536, btn[i], 1500, on ? ui_col[0] : off);
        sf_line(r, OP1_Q10(bx - 8), OP1_Q10(118), OP1_Q10(bx + 8), OP1_Q10(118), on ? 3200 : 1200, on ? ui_col[0] : off);
    }
    sf_text(r, OP1_Q10(204), OP1_Q10(105), 1536, "NUKE", 1500, nuke ? ui_col[0] : off);
    sf_line(r, OP1_Q10(204), OP1_Q10(118), OP1_Q10(226), OP1_Q10(118), nuke ? 3200 : 1200, nuke ? ui_col[0] : off);
    static const char *const dword[4] = { "OFF", "2", "3", "2+3" };
    if (dist) {                                                        /* in green: the knob that set it */
        sf_text(r, OP1_Q10(153), OP1_Q10(125), 1536, "DIST", 1500, ui_col[1]);
        sf_text(r, OP1_Q10(194), OP1_Q10(125), 1536, dword[dist], 1500, ui_col[1]);
    }
    char g[8];
    int n = 0;
    if (db) g[n++] = '-';
    if (db >= 10) g[n++] = (char)('0' + db / 10);
    g[n++] = (char)('0' + db % 10); g[n++] = 'D'; g[n++] = 'B'; g[n] = 0;
    sf_text(r, OP1_Q10(dist ? 141 - 9 * n : 160 - 9 * n / 2), OP1_Q10(125), 1536, g, 1500, ui_col[2]);

    static const char *const word[6] = { "4", "8", "12", "20", "ALL", "NUKE" };
    ui_corner(r, 0, op1_fx_page[pos][0] ? "RATIO" : "INPUT", k[0], op1_fx_page[pos][0] ? word[ratio] : 0,
              op1_fx_page[pos][0]);
    ui_corner(r, 1, op1_fx_page[pos][1] ? "DIST" : "OUTPUT", k[1], op1_fx_page[pos][1] ? dword[dist] : 0,
              op1_fx_page[pos][1]);
    ui_corner(r, 2, "ATTACK", k[2], 0, 0);
    ui_corner(r, 3, "RELEASE", k[3], 0, 0);
}
const op1_screen_t SCREEN_bobberfet = { ui_init, ui_update };
