/*
 * Match awards and streaks, drawn (to-do 510; the numbers: match_awards.c). By the overlay, on its own thread, with the
 * page kit:
 *
 * - on the results screen up to four lines in the board's own lettering (gp_mp_style; the user 2026-12-26: "change the font
 *   to match multiplayers better. The in game displays are fine") in the strip above the board, left of the glass cylinder (seen free with 16
 *   players: the board's frame begins 14 % down the picture);
 * - in the match "Killing spree" / "Unstoppable" across the middle of the player's own view, under the score line's
 *   "You have the lead" and above the game's own points lines (y 150 of 480, 85 in a half view).
 */
#include <stdio.h>
#include <string.h>

#include "game_page.h"
#include "match_awards.h"
#include "ui_text.h"

#define ROW_SIZE  22.0f         /* four rows in the 124 units above the board */
#define ROW_STEP  26.0f
#define BOARD_WIDE 1.72f        /* the board's names: its pane is stretched across, so its letters are wider than the HUD's */
#define ROW_TOP   22.0f
#define STRIP_X   -565.0f       /* the board's left edge and the glass's pipes, from the middle, in units of height: the */
#define STRIP_W   700.0f        /* results' panes keep their 4:3 place at any width */

static GpText style(float size, float a, int gold)
{
    GpText t = {};
    t.font = GP_FONT_PAGE;
    t.size = size;
    t.r = 1.0f;
    t.g = gold ? 0.85f : 1.0f;
    t.b = gold ? 0.25f : 1.0f;
    t.a = a;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_LEFT;
    return t;
}

static const char *kind_text(int kind)
{
    return kind == MA_KILLS ? gp_tr(N_("Most kills")) : kind == MA_DEATHS ? gp_tr(N_("Most deaths"))
           : kind == MA_LIFE ? gp_tr(N_("Longest life")) : gp_tr(N_("Best streak"));
}

static void board_draw(const MatchAward *a, int n, float top, float x_unit)
{
    char value[MA_COUNT][32];
    float size = ROW_SIZE, step = ROW_STEP, wl = 0.0f, wn = 0.0f, wv = 0.0f, gap = 22.0f * x_unit;
    const float x0 = STRIP_X * x_unit, room = STRIP_W * x_unit;
    int i;

    GpText m = gp_mp_style(size, GP_MP_WHITE, 1.0f, GP_ALIGN_LEFT);
    m.wide = BOARD_WIDE;
    for (i = 0; i < n; i++) {
        float w;
        if (a[i].kind == MA_LIFE)
            snprintf(value[i], sizeof value[i], "%d:%02d", a[i].value / 60, a[i].value % 60);
        else
            snprintf(value[i], sizeof value[i], "%d", a[i].value);
        if ((w = gp_text_width(kind_text(a[i].kind), &m)) > wl)
            wl = w;
        if ((w = gp_text_width(a[i].name, &m)) > wn)
            wn = w;
        if ((w = gp_text_width(value[i], &m)) > wv)
            wv = w;
    }
    const float all = wl + wn + wv + 2.0f * gap;
    if (all > room) {                   /* long names or words: everything smaller together */
        const float f = room / all;
        size *= f;
        wl *= f;
        wn *= f;
        wv *= f;
        gap *= f;
    }
    GpText label = gp_mp_style(size, GP_MP_TITLE, 1.0f, GP_ALIGN_LEFT);
    GpText text = gp_mp_style(size, GP_MP_WHITE, 1.0f, GP_ALIGN_LEFT);
    label.wide = text.wide = BOARD_WIDE;
    const float y0 = top - ROW_TOP, xn = x0 + wl + gap, xv = xn + wn + gap;
    gp_backdrop_box(x0 - 4.0f, y0 - step * (float)(n - 1) - size * 0.5f, xv + wv + 4.0f, y0 + size * 0.5f, 16.0f, 0.62f);
    for (i = 0; i < n; i++) {
        const float y = y0 - step * (float)i;
        gp_mp_text(x0, y, kind_text(a[i].kind), &label);
        gp_mp_text(xn, y, a[i].name, &text);
        gp_mp_text(xv, y, value[i], &text);
    }
}

extern "C" int conker_MpPauseOpen(void);        /* recomp_manual.c */

static void big_draw(int view, float half_h)
{
    int views, spree;
    float age;

    if (conker_MpPauseOpen() || !match_awards_big(view, &views, &spree, &age))
        return;
    /* this view's part of the picture, as the score line has it; its lead message ends 32 units under 17 % of that */
    const float top = views == 2 && view == 1 ? 0.0f : half_h, bottom = views == 2 && view == 0 ? 0.0f : -half_h;
    const float size = views == 2 ? 34.0f : 48.0f;
    const float y = top - (top - bottom) * 0.17f - 32.0f - (views == 2 ? 10.0f : 16.0f);
    const float in = age / 0.15f, out = (MATCH_AWARDS_BIG_S - age) / 0.4f;
    const float a = in < 1.0f ? in : out < 1.0f ? out : 1.0f;
    const char *say = gp_tr(spree == 2 ? N_("Unstoppable") : N_("Killing spree"));
    GpText t = style(size, a, 1);
    t.align = GP_ALIGN_CENTRE;
    const float w = gp_text_width(say, &t);
    gp_backdrop_box(-0.5f * w - 4.0f, y - size * 0.7f, 0.5f * w + 4.0f, y + size * 0.2f, 30.0f, 0.65f * a);
    gp_text(0.0f, y, say, &t);
}

extern "C" int match_awards_up(void)
{
    MatchAward a[MA_COUNT];
    int views, spree;
    float age;

    return match_awards_big(0, &views, &spree, &age) || match_awards_big(1, &views, &spree, &age)
           || match_awards_board(a) > 0;
}

extern "C" void match_awards_draw(void *dev, unsigned w, unsigned h)
{
    MatchAward a[MA_COUNT];
    const int n = match_awards_board(a);
    float ex, ey;

    if (!gp_hud_begin(dev, w, h))
        return;
    const float k = gp_px_per_unit(), half_h = 0.5f * (float)h / k;
    gp_to_px(1.0f, 0.0f, &ex, &ey);     /* a unit across in pixels: not the same as one up */
    ex -= 0.5f * (float)w;
    if (n > 0)
        board_draw(a, n, half_h, ex > 0.01f ? k / ex : 1.0f);
    big_draw(0, half_h);
    big_draw(1, half_h);
    gp_hud_end();
}
