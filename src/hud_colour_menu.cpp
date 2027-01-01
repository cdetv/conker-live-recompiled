/* The HUD Colour screen (to-do 545; hud_colour.h). The user (2026-12-28): "When you select the options, it opens a new
 * screen. At the top is a preview of some hud items, and at the bottom left is a color selector. Make it similar to gimps,
 * with a main color slider on the right side of the color selector and a fine tune selector on the left side of the color
 * selector. These can be navigated to with the d-pad/joystick and the user can press A to toggle activate/deactivate it (or
 * hold a. selectors move when held and stop when released). PC users use mouse. On the bottom right, next to the sliders, is
 * a menu of presets, including the default. The live preview changes in real time as the user adjust their sliders."
 *
 * The picker is GIMP's: a square, across it the colour from white to full, down it to black, and beside it the bar of hues,
 * both marked with a line right through. The keyboard moves like the D-pad (Enter, E or Space = A). The preview is the
 * game's own HUD pictures (carved, caff_cache.c "hudpic"), recoloured here the way the toolkit does it in a match. A change
 * counts at once (hud_colour_live) and is saved when it settles. Overlay thread. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "imgui.h"
#include "game_page.h"
#include "hud_colour.h"
#include "options.h"
#include "settings.h"
#include "ui_text.h"

/* Page units (0 in the middle, y up; the picture is about 890 high). */
#define VIEW_X0   -520.0f               /* the preview */
#define VIEW_X1    520.0f
#define VIEW_Y0    338.0f
#define VIEW_Y1     84.0f
#define SQ_X0     -520.0f               /* the square */
#define SQ_X1     -180.0f
#define SQ_Y0       44.0f
#define SQ_Y1     -296.0f
#define HUE_X0    -160.0f               /* the hues' bar */
#define HUE_X1    -116.0f
#define PRE_X0     -60.0f               /* the presets: two columns */
#define PRE_DX     300.0f
#define PRE_Y0      12.0f               /* the first row's middle */
#define PRE_DY      64.0f
#define PRE_ROWS     5
#define TAP_S       0.30                /* A let go before this = a press that keeps hold */

struct Preset { const char *name; float r, g, b; };
static const Preset s_pre[] = {         /* down the first column, then the second */
    { N_("Default"), 0.4f, 0.8f, 1.0f },
    { N_("Red"), 1.0f, 0.22f, 0.18f },
    { N_("Orange"), 1.0f, 0.55f, 0.12f },
    { N_("Yellow"), 1.0f, 0.88f, 0.2f },
    { N_("Green"), 0.35f, 1.0f, 0.3f },
    { N_("Turquoise"), 0.15f, 1.0f, 0.75f },
    { N_("Blue"), 0.25f, 0.45f, 1.0f },
    { N_("Purple"), 0.65f, 0.35f, 1.0f },
    { N_("Pink"), 1.0f, 0.45f, 0.8f },
    { N_("White"), 1.0f, 1.0f, 1.0f },
};
#define N_PRE ((int)(sizeof(s_pre) / sizeof(s_pre[0])))

enum { F_SQUARE, F_HUE, F_PRE };        /* F_PRE + n: preset n */

static struct {
    float h, s, v;                      /* 0..1 each; the hue stays while the colour is grey */
    int focus;
    int grab;                           /* 0 no, 1 A held since the press, 2 kept by a tap */
    double grab_at;
    bool grab_moved;
    double dir_since;                   /* a direction held since, for the speed */
    int drag;                           /* the mouse: 1 the square, 2 the bar */
    bool unsaved;
    double saved_at;
    int pad_last;
    float alpha;
    double at;
} s_c;

static void rgb_now(float out[3])
{
    ImGui::ColorConvertHSVtoRGB(s_c.h, s_c.s, s_c.v, out[0], out[1], out[2]);
}

static void take(const float rgb[3])
{
    float h, s, v;
    ImGui::ColorConvertRGBtoHSV(rgb[0], rgb[1], rgb[2], h, s, v);
    if (s > 0.004f && v > 0.004f)
        s_c.h = h;
    if (v > 0.004f)
        s_c.s = s;
    s_c.v = v;
}

static void changed(void)
{
    s_c.unsaved = true;                 /* in force from this frame on: the page tells hud_colour_live every frame */
}

static void save(void)
{
    float c[3];
    char t[8];
    if (!s_c.unsaved)
        return;
    s_c.unsaved = false;
    s_c.saved_at = ImGui::GetTime();
    rgb_now(c);
    hud_colour_text(c, t);
    if (options_set(HUD_COLOUR_KEY, t))
        fprintf(stderr, "[HUDCOLOUR] %s\n", t);
}

static ImVec2 px(float x, float y)
{
    ImVec2 p;
    gp_to_px(x, y, &p.x, &p.y);
    return p;
}

static ImU32 ink(const float c[3], float a)
{
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], a * s_c.alpha));
}

static ImU32 grey(float l, float a)
{
    const float c[3] = { l, l, l };
    return ink(c, a);
}

/* A scribble with a thick pen: to and fro, each stroke a little off the last, then an outline of its own dark. */
extern "C" void hud_colour_splotch(void *draw_list, float x, float y, float r, const float rgb[3], float alpha)
{
    static const float pt[][2] = { { -0.98f, -0.10f }, { -0.42f, -0.72f }, { -0.66f, 0.42f }, { 0.06f, -0.80f },
                                   { -0.22f, 0.72f }, { 0.50f, -0.66f }, { 0.24f, 0.74f }, { 0.86f, -0.34f },
                                   { 0.66f, 0.50f }, { 1.02f, 0.10f } };
    const int n = (int)(sizeof(pt) / sizeof(pt[0]));
    ImDrawList *dl = (ImDrawList *)draw_list;
    if (!dl || r <= 1.0f)
        return;
    for (int pass = 0; pass < 2; pass++) {
        const float w = r * (pass ? 0.46f : 0.60f);
        const ImU32 c = pass ? ImGui::ColorConvertFloat4ToU32(ImVec4(rgb[0], rgb[1], rgb[2], alpha))
                             : ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, 0.55f * alpha));
        for (int i = 0; i < n; i++) {
            const ImVec2 p(x + pt[i][0] * r, y + pt[i][1] * r * 0.62f);
            dl->AddCircleFilled(p, 0.5f * w, c, 16);
            if (i)
                dl->AddLine(ImVec2(x + pt[i - 1][0] * r, y + pt[i - 1][1] * r * 0.62f), p, c, w);
        }
    }
}

/* ---- the preview ---------------------------------------------------------- */

#define HUDPIC "aid\\recomp\\hud\\"

/* A HUD picture, its top left at (x, y), k page units a texel; flip = upside down, as the game hangs the health's. */
static bool pic(const char *name, float x, float y, float w, float h, float k, const float to[3], bool flip = false)
{
    char rel[64];
    snprintf(rel, sizeof rel, HUDPIC "%s.rba", name);
    return gp_cache_picture_tint(rel, x, y, x + w * k, y - h * k, 0.0f, flip ? 1.0f : 0.0f, 1.0f, flip ? 0.0f : 1.0f, to, 1.0f) != 0;
}

static void preview(void)
{
    static const float blue[3] = { 0.4f, 0.8f, 1.0f }, lit[3] = { 0.55f, 0.85f, 1.0f };
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    float to[3], c[3];
    const float k = 1.95f;
    rgb_now(to);
    if (!dl)
        return;
    /* something like a map behind it: a dark ground and a lighter sky, so both show */
    const ImVec2 a = px(VIEW_X0, VIEW_Y0), b = px(VIEW_X1, VIEW_Y1), m = px(0.0f, VIEW_Y1 + 0.55f * (VIEW_Y0 - VIEW_Y1));
    dl->AddRectFilledMultiColor(a, ImVec2(b.x, m.y), grey(0.40f, 0.9f), grey(0.46f, 0.9f), grey(0.30f, 0.9f), grey(0.27f, 0.9f));
    dl->AddRectFilledMultiColor(ImVec2(a.x, m.y), b, grey(0.17f, 0.95f), grey(0.20f, 0.95f), grey(0.09f, 0.95f), grey(0.08f, 0.95f));
    dl->AddRect(a, b, grey(0.0f, 0.6f), 0.0f, 0, 2.0f);
    dl->PushClipRect(a, b, true);

    /* the clock on its strip, top left */
    hud_colour_map(blue, to, c);
    {
        const ImU32 mid = ink(c, 0.35f), end = ink(c, 0.0f);
        const ImVec2 p0 = px(VIEW_X0 + 24.0f, VIEW_Y0 - 22.0f), p1 = px(VIEW_X0 + 204.0f, VIEW_Y0 - 66.0f);
        const float xm = 0.5f * (p0.x + p1.x);
        dl->AddRectFilledMultiColor(p0, ImVec2(xm, p1.y), end, mid, mid, end);
        dl->AddRectFilledMultiColor(ImVec2(xm, p0.y), p1, mid, end, end, mid);
    }
    GpText t = gp_mp_style(30.0f, GP_MP_WHITE, 1.0f, GP_ALIGN_CENTRE);
    t.shadow = 0.0f;
    t.r = c[0]; t.g = c[1]; t.b = c[2];
    gp_mp_text(VIEW_X0 + 114.0f, VIEW_Y0 - 44.0f, "09:41", &t);

    /* the radar, bottom left, the player's own mark in it */
    pic("radar", VIEW_X0 + 40.0f, VIEW_Y1 + 150.0f, 128.0f, 64.0f, k, to);
    pic("pulse", VIEW_X0 + 40.0f + 47.0f * k, VIEW_Y1 + 150.0f - 23.0f * k, 32.0f, 16.0f, k, to);

    /* the energy, top middle: its frame, the cross on it, and a full bar under it */
    pic("health", -128.0f * k * 0.5f, VIEW_Y0 - 14.0f, 128.0f, 32.0f, k, to, true);
    hud_colour_map(lit, to, c);
    {
        const ImVec2 p0 = px(-44.0f * k, VIEW_Y0 - 14.0f - 23.0f * k), p1 = px(44.0f * k, VIEW_Y0 - 14.0f - 29.0f * k);
        dl->AddRectFilled(p0, p1, ink(c, 0.85f));
    }
    /* the respawn count, in the middle */
    hud_colour_map(blue, to, c);
    t = gp_mp_style(44.0f, GP_MP_WHITE, 1.0f, GP_ALIGN_CENTRE);
    t.shadow = 0.0f;
    t.r = c[0]; t.g = c[1]; t.b = c[2];
    gp_mp_text(0.0f, VIEW_Y0 - 150.0f, "0:10", &t);

    /* the weapon panel, bottom right: two pictures side by side */
    pic("panel_l", VIEW_X1 - 24.0f - 256.0f * k, VIEW_Y1 + 6.0f + 128.0f * k, 128.0f, 128.0f, k, to);
    pic("panel_r", VIEW_X1 - 24.0f - 128.0f * k, VIEW_Y1 + 6.0f + 128.0f * k, 128.0f, 128.0f, k, to);
    dl->PopClipRect();
}

/* ---- the picker ----------------------------------------------------------- */

static bool in_box(const ImVec2 &m, float x0, float y0, float x1, float y1, float grow)
{
    const ImVec2 a = px(x0 - grow, y0 + grow), b = px(x1 + grow, y1 - grow);
    return m.x >= a.x && m.x <= b.x && m.y >= a.y && m.y <= b.y;
}

static float clamp01(float v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

/* A box's frame: thin, white with the cursor on it, gold and thick while it is held. */
static void frame(float x0, float y0, float x1, float y1, bool on, bool held)
{
    static const float gold[3] = { 1.0f, 0.78f, 0.16f };
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    const float u = gp_px_per_unit(), g = (on ? 5.0f : 1.0f) * u;
    const ImVec2 a = px(x0, y0), b = px(x1, y1);
    dl->AddRect(ImVec2(a.x - g, a.y - g), ImVec2(b.x + g, b.y + g), held ? ink(gold, 1.0f) : grey(on ? 1.0f : 0.0f, on ? 0.95f : 0.7f),
                0.0f, 0, (held ? 5.0f : on ? 3.0f : 1.5f) * u);
}

static void picker(void)
{
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    const ImVec2 a = px(SQ_X0, SQ_Y0), b = px(SQ_X1, SQ_Y1), ha = px(HUE_X0, SQ_Y0), hb = px(HUE_X1, SQ_Y1);
    const float u = gp_px_per_unit();
    float full[3];
    if (!dl)
        return;
    ImGui::ColorConvertHSVtoRGB(s_c.h, 1.0f, 1.0f, full[0], full[1], full[2]);
    dl->AddRectFilledMultiColor(a, b, grey(1.0f, 1.0f), ink(full, 1.0f), ink(full, 1.0f), grey(1.0f, 1.0f));
    dl->AddRectFilledMultiColor(a, b, grey(0.0f, 0.0f), grey(0.0f, 0.0f), grey(0.0f, 1.0f), grey(0.0f, 1.0f));
    {                                   /* the place: a line down, a line across, white between two dark ones */
        const float x = a.x + s_c.s * (b.x - a.x), y = a.y + (1.0f - s_c.v) * (b.y - a.y), w = 1.6f * u;
        dl->AddRectFilled(ImVec2(x - 1.5f * w, a.y), ImVec2(x + 1.5f * w, b.y), grey(0.0f, 0.55f));
        dl->AddRectFilled(ImVec2(a.x, y - 1.5f * w), ImVec2(b.x, y + 1.5f * w), grey(0.0f, 0.55f));
        dl->AddRectFilled(ImVec2(x - 0.5f * w, a.y), ImVec2(x + 0.5f * w, b.y), grey(1.0f, 0.95f));
        dl->AddRectFilled(ImVec2(a.x, y - 0.5f * w), ImVec2(b.x, y + 0.5f * w), grey(1.0f, 0.95f));
    }
    for (int i = 0; i < 6; i++) {       /* red at the top through violet, blue and green to red, as GIMP's */
        float c0[3], c1[3];
        ImGui::ColorConvertHSVtoRGB((float)(6 - i) / 6.0f, 1.0f, 1.0f, c0[0], c0[1], c0[2]);
        ImGui::ColorConvertHSVtoRGB((float)(5 - i) / 6.0f, 1.0f, 1.0f, c1[0], c1[1], c1[2]);
        const float y0 = ha.y + (hb.y - ha.y) * (float)i / 6.0f, y1 = ha.y + (hb.y - ha.y) * (float)(i + 1) / 6.0f;
        dl->AddRectFilledMultiColor(ImVec2(ha.x, y0), ImVec2(hb.x, y1), ink(c0, 1.0f), ink(c0, 1.0f), ink(c1, 1.0f), ink(c1, 1.0f));
    }
    {
        const float y = ha.y + (1.0f - s_c.h) * (hb.y - ha.y), w = 2.0f * u;
        dl->AddRectFilled(ImVec2(ha.x, y - 1.5f * w), ImVec2(hb.x, y + 1.5f * w), grey(0.0f, 0.75f));
        dl->AddRectFilled(ImVec2(ha.x, y - 0.5f * w), ImVec2(hb.x, y + 0.5f * w), grey(1.0f, 1.0f));
    }
    frame(SQ_X0, SQ_Y0, SQ_X1, SQ_Y1, s_c.focus == F_SQUARE, (s_c.grab && s_c.focus == F_SQUARE) || s_c.drag == 1);
    frame(HUE_X0, SQ_Y0, HUE_X1, SQ_Y1, s_c.focus == F_HUE, (s_c.grab && s_c.focus == F_HUE) || s_c.drag == 2);
}

static void pre_place(int i, float *x, float *y)
{
    *x = PRE_X0 + (float)(i / PRE_ROWS) * PRE_DX;
    *y = PRE_Y0 - (float)(i % PRE_ROWS) * PRE_DY;
}

static void presets(void)
{
    const float u = gp_px_per_unit();
    float now[3];
    char mine[8], t[8];
    rgb_now(now);
    hud_colour_text(now, mine);
    for (int i = 0; i < N_PRE; i++) {
        const float c[3] = { s_pre[i].r, s_pre[i].g, s_pre[i].b };
        const bool on = s_c.focus == F_PRE + i;
        float x, y;
        pre_place(i, &x, &y);
        hud_colour_text(c, t);
        const bool is = !strcmp(t, mine);
        const ImVec2 p = px(x + 34.0f, y + 4.0f);      /* the letters' middle by eye: the splotch's strokes hang low */
        hud_colour_splotch(gp_draw_list(), p.x, p.y, 26.0f * u, c, s_c.alpha);
        GpText g = gp_mp_style(on ? 31.0f : 28.0f, is ? GP_MP_TITLE : GP_MP_WHITE, on ? 1.0f : is ? 0.9f : 0.62f, GP_ALIGN_LEFT);
        const char *name = gp_tr(s_pre[i].name);
        const float w = gp_text_width(name, &g), most = PRE_DX - 86.0f;
        if (w > most)
            g.size *= most / w;
        gp_mp_text(x + 74.0f, y, name, &g);
    }
}

/* ---- input ---------------------------------------------------------------- */

static bool down(ImGuiKey a, ImGuiKey b, ImGuiKey c)
{
    return ImGui::IsKeyDown(a) || ImGui::IsKeyDown(b) || ImGui::IsKeyDown(c);
}

static bool choose_down(void)
{
    return ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown) || ImGui::IsKeyDown(ImGuiKey_Enter) || ImGui::IsKeyDown(ImGuiKey_KeypadEnter)
        || ImGui::IsKeyDown(ImGuiKey_Space) || ImGui::IsKeyDown(ImGuiKey_E);
}

/* The held selector goes with the direction: a small step at once, then faster the longer it is held. */
static void held_move(void)
{
    const double now = ImGui::GetTime();
    const float dt = ImGui::GetIO().DeltaTime < 0.1f ? ImGui::GetIO().DeltaTime : 0.1f;
    const int x = (down(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow, ImGuiKey_D) ? 1 : 0)
                - (down(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, ImGuiKey_A) ? 1 : 0);
    const int y = (down(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow, ImGuiKey_W) ? 1 : 0)
                - (down(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow, ImGuiKey_S) ? 1 : 0);
    float d;
    if (!x && !y) {
        s_c.dir_since = 0.0;
        return;
    }
    if (s_c.dir_since == 0.0) {
        s_c.dir_since = now;
        d = 0.006f;
    } else {
        const float t = (float)(now - s_c.dir_since);
        d = t < 0.18f ? 0.0f : dt * (t < 1.2f ? 0.12f + 0.55f * (t - 0.18f) : 0.68f);
    }
    if (d <= 0.0f)
        return;
    if (s_c.focus == F_HUE) {
        if (!y)
            return;
        s_c.h = clamp01(s_c.h + d * (float)y);      /* up the bar: towards the red at the top */
    } else {
        s_c.s = clamp01(s_c.s + d * (float)x);
        s_c.v = clamp01(s_c.v + d * (float)y);
    }
    s_c.grab_moved = true;
    changed();
}

static void focus_move(int in)
{
    const int was = s_c.focus;
    int f = was;
    if (f == F_SQUARE) {
        if (in & GP_IN_RIGHT) f = F_HUE;
    } else if (f == F_HUE) {
        if (in & GP_IN_LEFT) f = F_SQUARE;
        else if (in & GP_IN_RIGHT) f = F_PRE;
    } else {
        int i = f - F_PRE, col = i / PRE_ROWS, row = i % PRE_ROWS;
        if (in & GP_IN_UP) row = row ? row - 1 : (in & GP_IN_REPEAT) ? 0 : PRE_ROWS - 1;
        if (in & GP_IN_DOWN) row = row < PRE_ROWS - 1 ? row + 1 : (in & GP_IN_REPEAT) ? row : 0;
        if (in & GP_IN_RIGHT) col = 1;
        if (in & GP_IN_LEFT) col--;
        f = col < 0 ? F_HUE : F_PRE + col * PRE_ROWS + row;
    }
    if (f != was) {
        s_c.focus = f;
        gp_sound(GP_CUE_MOVE);
    }
}

static void pick_preset(int i)
{
    const float c[3] = { s_pre[i].r, s_pre[i].g, s_pre[i].b };
    take(c);
    changed();
    save();
    gp_sound(GP_CUE_SELECT);
}

static void mouse(void)
{
    const ImVec2 m = ImGui::GetIO().MousePos;
    static ImVec2 last;
    const bool moved = m.x != last.x || m.y != last.y, click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    last = m;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && s_c.drag) {
        s_c.drag = 0;
        save();
    }
    if (click) {
        s_c.drag = in_box(m, SQ_X0, SQ_Y0, SQ_X1, SQ_Y1, 4.0f) ? 1 : in_box(m, HUE_X0, SQ_Y0, HUE_X1, SQ_Y1, 6.0f) ? 2 : 0;
        if (s_c.drag) {
            s_c.grab = 0;
            s_c.focus = s_c.drag == 1 ? F_SQUARE : F_HUE;
        }
    }
    if (s_c.drag && (moved || click)) {
        const ImVec2 a = px(SQ_X0, SQ_Y0), b = px(SQ_X1, SQ_Y1);
        const float y = clamp01((m.y - a.y) / (b.y - a.y));
        if (s_c.drag == 1) {
            s_c.s = clamp01((m.x - a.x) / (b.x - a.x));
            s_c.v = 1.0f - y;
        } else {
            s_c.h = 1.0f - y;
        }
        changed();
    }
    if (s_c.drag || s_c.grab || (!moved && !click))
        return;
    for (int i = 0; i < N_PRE; i++) {
        float x, y;
        pre_place(i, &x, &y);
        if (!in_box(m, x, y + 0.5f * PRE_DY - 2.0f, x + PRE_DX - 12.0f, y - 0.5f * PRE_DY + 2.0f, 0.0f))
            continue;
        if (s_c.focus != F_PRE + i) {
            s_c.focus = F_PRE + i;
            gp_sound(GP_CUE_MOVE);
        }
        if (click)
            pick_preset(i);
        return;
    }
}

/* ---- the page ------------------------------------------------------------- */

extern "C" void hud_colour_menu_start(void)
{
    float c[3];
    memset(&s_c, 0, sizeof s_c);
    s_c.pad_last = -1;
    s_c.focus = F_PRE;
    hud_colour_live(NULL);
    hud_colour_now(c);
    take(c);
    s_c.at = ImGui::GetTime();
    for (int i = 0; i < N_PRE; i++)     /* the cursor on the preset in use, else on the square */
        if (fabsf(c[0] - s_pre[i].r) + fabsf(c[1] - s_pre[i].g) + fabsf(c[2] - s_pre[i].b) < 0.02f) {
            s_c.focus = F_PRE + i;
            return;
        }
    s_c.focus = F_SQUARE;
}

extern "C" int hud_colour_menu_page(void)
{
    const double now = ImGui::GetTime();
    int in;
    s_c.alpha = clamp01((float)(now - s_c.at) / 0.2f);
    gp_input_kind(&s_c.pad_last);
    in = gp_input();
    gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);

    mouse();
    if (now - s_c.at < 0.15)
        in = 0;                         /* the press that opened it */
    if (s_c.grab) {
        held_move();
        if (s_c.grab == 1 && !choose_down()) {      /* let go: a tap keeps hold, anything longer ends it */
            if (now - s_c.grab_at < TAP_S && !s_c.grab_moved) {
                s_c.grab = 2;
            } else {
                s_c.grab = 0;
                save();
            }
        } else if (s_c.grab == 2 && (in & (GP_IN_CHOOSE | GP_IN_BACK))) {
            s_c.grab = 0;
            save();
            gp_sound(GP_CUE_SELECT);
        }
    } else if (in & GP_IN_BACK) {
        save();
        hud_colour_live(NULL);
        gp_sound(GP_CUE_BACK);
        return 0;
    } else if ((in & GP_IN_CHOOSE) && !s_c.drag) {
        if (s_c.focus >= F_PRE) {
            pick_preset(s_c.focus - F_PRE);
        } else {
            s_c.grab = 1;
            s_c.grab_at = now;
            s_c.grab_moved = false;
            s_c.dir_since = 0.0;
            gp_sound(GP_CUE_SELECT);
        }
    } else if (in) {
        focus_move(in);
    }

    if (s_c.unsaved && now - s_c.saved_at > 0.5)
        save();                         /* while it moves too: Start or F2 may close the screen under a held selector */

    GpText t = {};
    t.font = GP_FONT_TITLE;
    t.size = 40.0f;
    t.r = 1.0f; t.g = 0.78f; t.b = 0.16f;
    t.a = s_c.alpha;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_CENTRE;
    gp_text(0.0f, 402.0f, gp_tr(N_("HUD Colour")), &t);
    {
        float c[3];
        rgb_now(c);
        hud_colour_live(c);
    }
    preview();
    picker();
    presets();
    {
        const int btn[2] = { GP_BTN_A, GP_BTN_B };
        const char *word[2] = { s_c.focus >= F_PRE ? gp_tr(N_("Select")) : s_c.grab ? gp_tr(N_("Done")) : gp_tr(N_("Change")),
                                gp_tr(N_("Back")) };
        gp_prompts(btn, word, 2);
    }
    return 1;
}

static volatile LONG s_fresh;

static int page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_fresh, 0))
        hud_colour_menu_start();
    return hud_colour_menu_page();
}

extern "C" int hud_colour_menu_open(int over, const char *from)
{
    InterlockedExchange(&s_fresh, 1);
    if (!(over ? game_page_open_over(page, NULL, "HUD colour") : game_page_open(page, NULL, "HUD colour"))) {
        InterlockedExchange(&s_fresh, 0);
        return 0;
    }
    fprintf(stderr, "[HUDCOLOUR] opened from %s\n", from ? from : "?");
    return 1;
}
