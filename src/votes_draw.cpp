/*
 * Votes on servers, drawn (to-do 430; the counting: votes.c). By the overlay, on its own thread, in the game's
 * multiplayer lettering (gp_mp_style), as the score line and the match awards.
 *
 * - Top right, under the health bar (the user 2026-12-27: "Move the "skip this map"/vote messages to be on the top right, under
 *   the health bar"): the question and under it its two answers with their keys (9 Yes, 0 No) or buttons (LB + the D-pad's left /
 *   right), the one given in gold; how a vote about him stands; how it ended; why his ask was refused.
 * - "The players voted you out" after he left the match: in the middle, above the title's logo (the user 2026-12-26).
 * - The map vote's panel, over the results board and the lobby: three maps and "Same map again", each with its key (7, 8, 9,
 *   0) or LB and a direction (up, left, right, down), and its votes. In the lobby it stands at the top left, over the
 *   turning character: on the right it covered Ready, Mission Brief and the first player's class (2026-12-31, the user).
 */
#include <stdio.h>
#include <string.h>

#include "imgui.h"
#include "game_page.h"
#include "online_menus.h"
#include "ui_text.h"
#include "votes.h"

extern "C" int prompt_set_pad_prompts(void);   /* prompt_set.c: the Button Prompts pick, else the device used last */

#define LINE_Y     0.185f       /* from the top, of the picture's height: under the health bar */
#define LINE_RIGHT 90.0f        /* from the picture's right edge: the health bar's own right end */
#define OUT_Y      0.08f        /* "The players voted you out" */
#define LINE_SIZE  28.0f
#define ANSWER_SIZE 26.0f
#define ANSWER_STEP 38.0f
#define PANEL_X    150.0f       /* the panel's left edge from the middle, in units of height; its width */
#define PANEL_W    470.0f
#define LOBBY_L    0.031f       /* the same in the lobby, of the picture's width (the page fills it in every shape): inside */
#define LOBBY_R    0.293f       /* the character's window; chat is below it */
#define PANEL_EDGE 30.0f        /* ... never nearer to the picture's right edge */
#define PANEL_TOP  22.0f        /* under the picture's top edge; it ends above the winner's name in the glass */
#define ROW_SIZE   25.0f
#define ROW_STEP   36.0f

static GpText style(float size, int align, int gold, float a)
{
    GpText t = gp_mp_style(size, gold ? GP_MP_TITLE : GP_MP_WHITE, a, align);
    t.wide = gp_mp_style(size, GP_MP_WHITE, a, align).wide;     /* a row that turns gold keeps its width */
    return t;
}

static const char *refused_text(int why)
{
    switch (why) {
    case VR_BUSY:   return gp_tr(N_("Another vote is running"));
    case VR_WAIT:   return gp_tr(N_("You can ask for one vote a minute"));
    case VR_EARLY:  return gp_tr(N_("Votes start 30 seconds into the match"));
    case VR_FEW:    return gp_tr(N_("Not enough players for a vote"));
    case VR_AGAIN:  return gp_tr(N_("There was just a vote on that player"));
    case VR_SILENT: return gp_tr(N_("No answer from the host"));
    default:        return gp_tr(N_("That vote is not possible now"));
    }
}

/* The line's words, "" = none. */
static void line_words(const VotesView *v, char *out, size_t n)
{
    const char *name = v->name[0] ? v->name : "?";
    out[0] = 0;
    if (v->kicked)
        snprintf(out, n, "%s", gp_tr(N_("The players voted you out")));
    else if (v->refused)
        snprintf(out, n, "%s", refused_text(v->refused));
    else if (v->type == VOTE_MAP)
        return;
    else if (v->running && v->about_me)
        snprintf(out, n, gp_tr(N_("The players vote on putting you out: %d of %d")), v->yes, v->needed);
    else if (v->running) {
        if (v->type == VOTE_SKIP)
            snprintf(out, n, gp_tr(N_("Skip this map? %d of %d")), v->yes, v->needed);
        else
        snprintf(out, n, gp_tr(N_("Kick %s? %d of %d")), name, v->yes, v->needed);
    } else if (v->result == 2)
        snprintf(out, n, "%s", gp_tr(N_("Not enough votes")));
    else if (v->result == 1 && v->type == VOTE_SKIP)
        snprintf(out, n, "%s", gp_tr(N_("The players skipped this map")));
    else if (v->result == 1 && v->type == VOTE_KICK)
        snprintf(out, n, gp_tr(N_("%s was voted out")), name);
}

enum { D_UP, D_LEFT, D_RIGHT, D_DOWN };

/* A D-pad with one direction lit, centred at (x, y); its width in page units. Drawn by code: the sets have no picture of it. */
static float dpad(float x, float y, int dir, float a, int draw)
{
    const float r = 12.5f * gp_px_per_unit(), arm = r * 0.36f;
    float cx, cy, ux, uy;
    gp_to_px(x, y, &cx, &cy);
    gp_to_px(x + 1.0f, y, &ux, &uy);
    const float unit = ux - cx > 0.01f ? ux - cx : gp_px_per_unit();
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    if (draw && dl) {
        static const float dx[4] = { 0.0f, -1.0f, 1.0f, 0.0f }, dy[4] = { -1.0f, 0.0f, 0.0f, 1.0f };
        const int al = (int)(255.0f * a);
        const ImU32 body = IM_COL32(58, 60, 66, al), rim = IM_COL32(200, 200, 205, al), lit = IM_COL32(255, 175, 0, al);
        const float o = r * 0.09f + 1.0f, c = arm * 0.45f;
        dl->AddRectFilled(ImVec2(cx - arm - o, cy - r - o), ImVec2(cx + arm + o, cy + r + o), rim, c + o);
        dl->AddRectFilled(ImVec2(cx - r - o, cy - arm - o), ImVec2(cx + r + o, cy + arm + o), rim, c + o);
        dl->AddRectFilled(ImVec2(cx - arm, cy - r), ImVec2(cx + arm, cy + r), body, c);
        dl->AddRectFilled(ImVec2(cx - r, cy - arm), ImVec2(cx + r, cy + arm), body, c);
        const float ex = cx + dx[dir] * (r + arm) * 0.5f, ey = cy + dy[dir] * (r + arm) * 0.5f, h = (r - arm) * 0.5f;
        const float hx = dx[dir] != 0.0f ? h : arm, hy = dy[dir] != 0.0f ? h : arm;
        dl->AddRectFilled(ImVec2(ex - hx, ey - hy), ImVec2(ex + hx, ey + hy), lit, c);
    }
    return 2.2f * r / unit;
}

/* What gives answer k (0-3: 7, 8, 9, 0 or LB + up, left, right, down) from x on, its middle at y; the width. */
static float answer_key(int k, float x, float y, float a, int draw)
{
    static const char *const key[4] = { "7", "8", "9", "0" };
    if (!prompt_set_pad_prompts()) {
        const float w = gp_keycap(key[k], 0.0f, y, a, 0);
        if (draw)
            gp_keycap(key[k], x + 0.5f * w, y, a, 1);
        return w;
    }
    const char *lb = gp_tr("{LB}");
    const float w = gp_keycap(lb, 0.0f, y, a, 0), gap = 6.0f, d = dpad(0.0f, y, k, a, 0);
    if (draw) {
        gp_keycap(lb, x + 0.5f * w, y, a, 1);
        dpad(x + w + gap + 0.5f * d, y, k, a, 1);
    }
    return w + gap + d;
}

/* In the middle, or with its right end at the health bar's. */
static void line_draw(const char *say, float y, float right, int middle)
{
    const GpText t = style(LINE_SIZE, middle ? GP_ALIGN_CENTRE : GP_ALIGN_RIGHT, 0, 1.0f);
    const float w = gp_text_width(say, &t), x1 = middle ? 0.5f * w : right;
    gp_backdrop_box(x1 - w - 4.0f, y - 0.5f * LINE_SIZE, x1 + 4.0f, y + 0.5f * LINE_SIZE, 22.0f, 0.62f);
    gp_mp_text(middle ? 0.0f : right, y, say, &t);
}

/* "9 Yes   0 No" under the question; once he has answered his own in gold, the other faint. */
static void answers_draw(int voted, float y, float right)
{
    static const int key[2][2] = { { 2, 3 }, { 1, 2 } };        /* the keyboard's 9 and 0, the D-pad's left and right */
    const int pad = prompt_set_pad_prompts() != 0;
    const char *word[2] = { gp_tr(N_("Yes")), gp_tr(N_("No")) };
    float w[2], kw[2], x;
    for (int i = 0; i < 2; i++) {
        const GpText t = style(ANSWER_SIZE, GP_ALIGN_LEFT, 0, 1.0f);
        kw[i] = answer_key(key[pad][i], 0.0f, y, 1.0f, 0);
        w[i] = kw[i] + 10.0f + gp_text_width(word[i], &t);
    }
    x = right - w[0] - w[1] - 26.0f;
    gp_backdrop_box(x - 4.0f, y - 0.5f * ANSWER_SIZE, right + 4.0f, y + 0.5f * ANSWER_SIZE, 22.0f, 0.62f);
    for (int i = 0; i < 2; i++) {
        const float a = voted && voted != i + 1 ? 0.4f : 1.0f;
        const GpText t = style(ANSWER_SIZE, GP_ALIGN_LEFT, voted == i + 1, a);
        answer_key(key[pad][i], x, y, a, 1);
        gp_mp_text(x + kw[i] + 10.0f, y, word[i], &t);
        x += w[i] + 26.0f;
    }
}

static void panel_draw(const VotesView *v, float half_h, float half_w, float x_unit)
{
    const int lobby = !online_menus_in_match();     /* a results board still up counts as the match */
    float x0 = lobby ? (2.0f * LOBBY_L - 1.0f) * half_w : PANEL_X * x_unit;
    float x1 = lobby ? (2.0f * LOBBY_R - 1.0f) * half_w : x0 + PANEL_W * x_unit;
    const float y0 = half_h - PANEL_TOP, past = x1 - (half_w - PANEL_EDGE);
    if (past > 0.0f) {                      /* 4:3: the results' panel ran off the right edge, the votes cut (2026-12-31) */
        x0 -= past;
        x1 -= past;
    }
    const int over = !v->running;
    char s[128];
    int i;
    gp_backdrop_box(x0, y0 - ROW_STEP * 5.0f, x1, y0, 18.0f, 0.85f);
    GpText head = style(ROW_SIZE, GP_ALIGN_LEFT, 1, 1.0f), left = style(ROW_SIZE, GP_ALIGN_RIGHT, 1, 1.0f);
    snprintf(s, sizeof s, "%s", !over ? gp_tr(N_("Vote for the next map")) : v->won < 0 ? gp_tr(N_("Not enough votes"))
             : v->waiting ? gp_tr(N_("Waiting for the host")) : gp_tr(N_("Next map")));
    const float hw = gp_text_width(s, &head), hroom = x1 - x0 - 60.0f * x_unit;
    if (hw > hroom)
        head.size *= hroom / hw;
    gp_mp_text(x0, y0 - 0.5f * ROW_STEP, s, &head);
    if (!over) {
        snprintf(s, sizeof s, "%d", v->left_s);
        gp_mp_text(x1, y0 - 0.5f * ROW_STEP, s, &left);
    }
    float fit = 1.0f;                       /* one size for the four names: the longest must fit (a narrow picture's lobby) */
    for (i = 0; i < 4; i++) {
        const GpText t = style(ROW_SIZE, GP_ALIGN_LEFT, 0, 1.0f);
        const float kw = over ? 0.0f : answer_key(i, 0.0f, 0.0f, 1.0f, 0) + 12.0f;
        const float w = gp_text_width(i == 3 ? gp_tr(N_("Same map again")) : v->map[i][0] ? v->map[i] : "?", &t);
        const float room = x1 - x0 - 60.0f * x_unit - kw;
        if (w * fit > room)
            fit = room / w;
    }
    for (i = 0; i < 4; i++) {
        const float y = y0 - ROW_STEP * ((float)i + 1.5f);
        const int mine = i == v->pick, won = over && i == v->won;
        GpText t = style(ROW_SIZE, GP_ALIGN_LEFT, won || (!over && mine), over && !won ? 0.45f : 1.0f);
        const char *name = i == 3 ? gp_tr(N_("Same map again")) : v->map[i][0] ? v->map[i] : "?";
        const float kw = over ? 0.0f : answer_key(i, 0.0f, y, 1.0f, 0) + 12.0f;
        t.size *= fit;
        if (mine)
            gp_fill(x0 - 6.0f, y - 0.5f * ROW_STEP, x1 + 6.0f, y + 0.5f * ROW_STEP, 1.0f, 1.0f, 1.0f, 0.14f, 0.14f);
        if (!over)
            answer_key(i, x0, y, 1.0f, 1);
        gp_mp_text(x0 + kw, y, name, &t);
        t.size = ROW_SIZE;
        t.align = GP_ALIGN_RIGHT;
        snprintf(s, sizeof s, "%d", v->count[i]);
        gp_mp_text(x1, y, s, &t);
    }
}

extern "C" int votes_draw_up(void)
{
    VotesView v;
    return votes_view(&v);
}

extern "C" void votes_draw(void *dev, unsigned w, unsigned h)
{
    VotesView v;
    char say[160];
    if (!votes_view(&v) || !gp_hud_begin(dev, w, h))
        return;
    const float k = gp_px_per_unit(), half_h = 0.5f * (float)h / k;
    float ex, ey;
    gp_to_px(1.0f, 0.0f, &ex, &ey);         /* a unit across in pixels: not the same as one up */
    ex -= 0.5f * (float)w;
    const float x_unit = ex > 0.01f ? k / ex : 1.0f, half_w = 0.5f * (float)w / k * x_unit;
    const float right = half_w - LINE_RIGHT;
    line_words(&v, say, sizeof say);
    if (say[0]) {
        const float y = (1.0f - 2.0f * (v.kicked ? OUT_Y : LINE_Y)) * half_h;
        line_draw(say, y, right, v.kicked);
        if (!v.kicked && !v.refused && v.running && !v.about_me)
            answers_draw(v.voted, y - ANSWER_STEP, right);
    }
    if (v.type == VOTE_MAP && (v.running || v.result))
        panel_draw(&v, half_h, half_w, x_unit);
    gp_hud_end();
}
