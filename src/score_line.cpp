/*
 * The score line of Free for All and Gun Game (to-do 465; docs/game-modes.md "The score line"): one quiet line at the
 * bottom right, under the weapon panel, with the player's place and kills ("Pos: 1/9 | Kills: 9/20", the user 2026-12-26)
 * or weapon ("Pos: 1/9 | Weapon: 3/10"), and "You have the lead" / "You lost the lead" for two seconds when that changes. The user,
 * 2026-12-25: "One quiet line (place and kills), plus a message when you take or lose the lead", "Bottom right on the
 * soft dark backdrop", on by default (score_line). The numbers: gm_standing (game_modes.c), one set per view.
 *
 * Drawn by the overlay in the game's multiplayer lettering (gp_mp_style; the user 2026-12-26: "the font used by the game in
 * other sections of multiplayer in the original game") on the page kit's backdrop, behind our menus, as the boss rush's timer. In split
 * screen each half has its own. The names stay on the pause board.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "imgui.h"
#include "game_modes.h"
#include "dive.h"
#include "game_page.h"
#include "hud_colour.h"
#include "settings.h"
#include "ui_text.h"

#define LINE_SIZE   27.0f
#define LEAD_SIZE   36.0f

static int s_top;                       /* the console's `standing top`: the line at the top middle, to compare */

extern "C" void score_line_place(int top)
{
    s_top = top;
}

/* "Kills: 9/20", without a limit "Kills: 9". */
static void line_part(char *out, size_t n, const char *word, int value, int limit)
{
    if (limit > 0)
        snprintf(out, n, "%s %d/%d", word, value, limit);
    else
        snprintf(out, n, "%s %d", word, value);
}

static void line_text(const GmStanding *s, char *out, size_t n)
{
    char pos[64], what[96];

    if (s->mode == GM_ATTACK) {         /* which goal, and what to do with it */
        char goal[80];
        snprintf(goal, sizeof goal, gp_tr(N_("Goal %d of %d")), s->atk.goal, s->atk.goals);
        if (s->atk.name[0])
            snprintf(out, n, "%s | %s %s", goal, gp_tr(s->atk.attacking ? N_("Attack:") : N_("Defend:")), s->atk.name);
        else
            snprintf(out, n, "%s | %s", goal, gp_tr(s->atk.attacking ? N_("Attack") : N_("Defend")));
        return;
    }
    if (s->mode == GM_INF) {            /* to-do 439: no places, how many are left */
        snprintf(out, n, gp_tr(N_("Survivors left: %d")), s->value);
        return;
    }
    if (s->mode == GM_JUG) {            /* to-do 523: points, and who it is */
        char who[128] = "";
        if (s->is_jug)
            snprintf(who, sizeof who, "%s | ", gp_tr(N_("You are the Juggernaut")));
        else if (s->who[0]) {
            char t[112];
            snprintf(t, sizeof t, gp_tr(N_("Juggernaut: %s")), s->who);
            snprintf(who, sizeof who, "%s | ", t);
        }
        line_part(pos, sizeof pos, gp_tr(N_("Pos:")), s->place, s->players);
        line_part(what, sizeof what, gp_tr(N_("Points:")), s->value, s->limit);
        snprintf(out, n, "%s%s | %s", who, pos, what);
        return;
    }
    line_part(pos, sizeof pos, gp_tr(N_("Pos:")), s->place, s->players);
    line_part(what, sizeof what, gp_tr(s->gun_game ? N_("Weapon:") : N_("Kills:")), s->value, s->limit);
    snprintf(out, n, "%s | %s", pos, what);
}

/* Attack and Defend: the open goal over the world, a diamond with its number, what has been taken of it under it, and the ring to stand in.
 * The places are the last frame's camera's (attack.c picture). x0..y1: this view's part of the picture in pixels. */
static void goal_marker(const AttackView *a, float x0, float y0, float x1, float y1)
{
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    const float w = x1 - x0, h = y1 - y0, u = h / 1080.0f, cx = x0 + w * 0.5f, cy = y0 + h * 0.5f;
    const ImU32 c = a->contested ? IM_COL32(255, 80, 60, 235) : a->fuse || a->progress > 0.0f ? IM_COL32(255, 205, 70, 235) : IM_COL32(255, 255, 255, 215);
    const ImU32 dark = IM_COL32(0, 0, 0, 150);
    float mx = a->at[0], my = a->at[1];
    if (!dl)
        return;
    dl->PushClipRect(ImVec2(x0, y0), ImVec2(x1, y1), true);
    if (a->dist < 6000.0f)
        for (int i = 0; i < ATTACK_RING; i++) {
            const float *p = a->ring[i], *q = a->ring[(i + 1) % ATTACK_RING];
            if (p[2] > 0.0f && q[2] > 0.0f)
                dl->AddLine(ImVec2(cx + p[0] * w * 0.5f, cy - p[1] * h * 0.5f), ImVec2(cx + q[0] * w * 0.5f, cy - q[1] * h * 0.5f), (c & 0x00FFFFFFu) | 0xA0000000u, 3.0f * u);
        }
    /* off the picture: at its edge, on the side to turn to */
    const float ex = 0.93f, ey = 0.80f;
    if (a->at[2] <= 0.0f || fabsf(mx) > ex || fabsf(my) > ey) {
        if (a->at[2] <= 0.0f || fabsf(mx) > ex)
            mx = mx < 0.0f ? -ex : ex;
        my = my < -0.35f ? -0.35f : my > (fabsf(mx) > 0.6f ? 0.35f : ey) ? (fabsf(mx) > 0.6f ? 0.35f : ey) : my;   /* (clear of the HUD's corners) */
    }
    const ImVec2 m(cx + mx * w * 0.5f, cy - my * h * 0.5f);
    const float r = 26.0f * u;
    dl->AddQuadFilled(ImVec2(m.x, m.y - r - 4 * u), ImVec2(m.x + r + 4 * u, m.y), ImVec2(m.x, m.y + r + 4 * u), ImVec2(m.x - r - 4 * u, m.y), dark);
    dl->AddQuad(ImVec2(m.x, m.y - r), ImVec2(m.x + r, m.y), ImVec2(m.x, m.y + r), ImVec2(m.x - r, m.y), c, 3.5f * u);
    char no[8];
    snprintf(no, sizeof no, "%d", a->fuse ? a->fuse : a->goal);
    ImFont *f = ImGui::GetFont();
    const float fs = 30.0f * u;
    const ImVec2 t = f->CalcTextSizeA(fs, 1e9f, 0.0f, no);
    dl->AddText(f, fs, ImVec2(m.x - t.x * 0.5f, m.y - t.y * 0.5f), c, no);
    if (a->progress > 0.0f && !a->fuse) {
        const float bw = 90.0f * u, by = m.y + r + 12.0f * u, bh = 10.0f * u;
        dl->AddRectFilled(ImVec2(m.x - bw * 0.5f - 2 * u, by - 2 * u), ImVec2(m.x + bw * 0.5f + 2 * u, by + bh + 2 * u), dark, 3.0f * u);
        dl->AddRectFilled(ImVec2(m.x - bw * 0.5f, by), ImVec2(m.x - bw * 0.5f + bw * a->progress, by + bh), c, 2.0f * u);
    }
    dl->PopClipRect();
}

extern "C" int conker_MpPauseOpen(void);        /* recomp_manual.c */

/* A diver's air (dive.c): ten bubbles right under his health bar (the user 2026-12-29: at the top's middle "it would block the multiplayer score display"),
 * one after the other goes; none left, they blink red while his health goes. right = the bar's own right end in pixels (LINE_RIGHT of votes_draw.cpp, whose
 * question comes below them); y0 = the top of his part of the picture, h = how high that is. */
static void air_draw(float part, float right, float y0, float h)
{
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    const float u = h / 1080.0f, r = 9.5f * u, step = 25.0f * u, cy = y0 + h * 0.164f, left = right - h * 0.127f - 4.5f * step;       /* (its middle: half its width further in) */
    float rgb[3];
    if (!dl)
        return;
    hud_colour_now(rgb);
    const ImU32 c = IM_COL32((int)(rgb[0] * 255.0f), (int)(rgb[1] * 255.0f), (int)(rgb[2] * 255.0f), 255);
    const bool out = part <= 0.0f, lit = fmod(ImGui::GetTime(), 0.6) < 0.35;
    dl->AddRectFilled(ImVec2(left - 1.7f * r, cy - 1.5f * r), ImVec2(left + 9.0f * step + 1.7f * r, cy + 1.5f * r), IM_COL32(0, 0, 0, 90), 1.5f * r);
    for (int i = 0; i < 10; i++) {
        const ImVec2 m(left + (float)i * step, cy);
        const float has = fminf(1.0f, fmaxf(0.0f, part * 10.0f - (float)i));
        dl->AddCircle(m, r, out ? IM_COL32(255, 70, 50, lit ? 255 : 90) : (c & 0x00FFFFFFu) | 0x60000000u, 0, 2.0f * u);
        if (has <= 0.0f)
            continue;
        dl->AddCircleFilled(m, r * (0.35f + 0.65f * has), (c & 0x00FFFFFFu) | 0xC8000000u);
        dl->AddCircleFilled(ImVec2(m.x - 0.34f * r, m.y - 0.36f * r), 0.22f * r, IM_COL32(255, 255, 255, 230));
    }
}

static bool air_up(void)
{
    float part;
    int views;
    for (int i = 0; i < 2; i++)
        if (dive_air(i, &part, &views))
            return !conker_MpPauseOpen();
    return false;
}

static bool lines_on(void)
{
    const char *v = settings_get("score_line");
    return !(v && !strcmp(v, "0")) && !conker_MpPauseOpen();       /* asked here: a solo pause stops the numbers' own frames */
}

extern "C" int score_line_up(void)
{
    GmStanding s;
    if (air_up())
        return 1;
    if (!lines_on())
        return 0;
    for (int i = 0; i < 2; i++)
        if (gm_standing(i, &s) && s.shown)
            return 1;
    return 0;
}

extern "C" void score_line_draw(void *dev, unsigned w, unsigned h)
{
    if (!score_line_up() || !gp_hud_begin(dev, w, h))
        return;
    const float k = gp_px_per_unit(), half_h = 0.5f * (float)h / k;
    float ex, ey;
    gp_to_px(1.0f, 0.0f, &ex, &ey);     /* a unit across, in pixels (the page's letters are wider at 4:3) */
    ex -= 0.5f * (float)w;
    const float half_w = 0.5f * (float)w / (ex > 0.01f ? ex : k);
    for (int i = 0; i < 2 && air_up(); i++) {
        float part;
        int views;
        if (dive_air(i, &part, &views))
        {
            float rx, ry;
            gp_to_px(half_w - 90.0f, 0.0f, &rx, &ry);
            air_draw(part, rx, views == 2 && i == 1 ? (float)h * 0.5f : 0.0f, views == 2 ? (float)h * 0.5f : (float)h);
        }
    }
    for (int i = 0; i < 2 && lines_on(); i++) {
        GmStanding s;
        char text[256];
        if (!gm_standing(i, &s) || !s.shown)
            continue;
        /* this view's part of the picture: all of it, or the upper / lower half */
        const float top = s.views == 2 && i == 1 ? 0.0f : half_h;
        const float bottom = s.views == 2 && i == 0 ? 0.0f : -half_h;
        if (s.mode == GM_ATTACK)
            goal_marker(&s.atk, 0.0f, s.views == 2 && i == 1 ? (float)h * 0.5f : 0.0f, (float)w, s.views == 2 && i == 0 ? (float)h * 0.5f : (float)h);
        line_text(&s, text, sizeof text);
        const GpText t = gp_mp_style(LINE_SIZE, GP_MP_WHITE, 0.95f, s_top ? GP_ALIGN_CENTRE : GP_ALIGN_RIGHT);
        const float tw = gp_text_width(text, &t);
        const float x = s_top ? 0.0f : half_w - 78.0f, y = s_top ? top - 60.0f : bottom + 34.0f;
        const float x0 = s_top ? -0.5f * tw : x - tw, x1 = s_top ? 0.5f * tw : x;
        gp_backdrop_box(x0 - 4.0f, y - LINE_SIZE * 0.45f, x1 + 4.0f, y + LINE_SIZE * 0.45f, 26.0f, 0.62f);
        gp_mp_text(x, y, text, &t);
        if (s.lead_age >= 0.0f && s.lead_age < GM_LEAD_SHOW_S) {
            const float in = s.lead_age / 0.2f, out = (GM_LEAD_SHOW_S - s.lead_age) / 0.4f;
            const float a = in < 1.0f ? in : out < 1.0f ? out : 1.0f;
            const char *say = gp_tr(s.lead_won ? N_("You have the lead") : N_("You lost the lead"));
            const GpText m = gp_mp_style(LEAD_SIZE, GP_MP_WHITE, a, GP_ALIGN_CENTRE);
            const float mw = gp_text_width(say, &m), my = top - (top - bottom) * 0.17f;
            gp_backdrop_box(-0.5f * mw - 4.0f, my - LEAD_SIZE * 0.45f, 0.5f * mw + 4.0f, my + LEAD_SIZE * 0.45f, 34.0f,
                            0.7f * a);
            gp_mp_text(0.0f, my, say, &m);
        }
    }
    gp_hud_end();
}
