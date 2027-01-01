/* The Jukebox's box (to-do 518; the user 2026-12-26): "make it a small box that pops up on the bottom left side of the screen",
 * the track that plays with previous / play-pause / next, a seek bar and a loop button at its top, the track list below, "All"
 * first, one category at a time "with the bumpers"; closed while a tune plays: "a small darker area that continue to show the
 * track name (scrolling if it is longer ...) with a small progress line underneath", with a "Current track display" toggle.
 *
 * The box is a game-style list (game_page.h) in a small column, its head drawn here by hand. A plays a tune, A on the one
 * that plays holds it. Everywhere in the box: X play / pause, Y loop, LT / RT the track before / after, LB / RB the category,
 * left / right 5 seconds back / on; on the keyboard X, L, Page Up / Down, Tab, the arrows; the mouse clicks and drags. B
 * leaves the tune playing: "The music goes on until the level changes" (the user 2026-12-25). A tune not open yet is "???".
 * The playing: juke_play.c; what may play when, and the next track after one: jukebox.c. Overlay thread. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "imgui.h"
#include "jukebox.h"
#include "juke_play.h"
#include "debug_tools.h"
#include "edit_save.h"
#include "game_page.h"
#include "outfit.h"
#include "settings.h"
#include "ui_text.h"

#define SCALE      0.62f            /* the column's */
#define WIDTH      720.0f           /* the column, its own units (0.62 of them: 446 page units) */
#define MARGIN     34.0f            /* the box to the picture's edges, page units */
#define TOP        380.0f           /* the kit's list begins here (column units) */
#define HEAD       232.0f           /* the box's head above it */
#define ROWS       6
#define PITCH      50.0f
#define FOOT       64.0f            /* the prompts under the rows */
#define BAR_HALF   225.0f           /* the seek bar */
#define ROW_STRIP  1000             /* the toggle's id */
#define STRIP_W    300.0f           /* the strip while the box is closed, page units */
#define SEEK_STEP  5.0f

static volatile LONG s_fresh;
static GpList s_list;
static int s_cat = -2;              /* -2 All, -1 Menus, 0.. the chapters */
static int s_pad_last = -1;
static const float s_bottom = TOP - 14.0f - ROWS * PITCH;    /* the rows' lower edge: the box keeps its size with a short list */
static bool s_drag;

extern "C" int jukebox_menu_ok(void)
{
    return outfit_menu_ok();            /* not in a multiplayer match */
}

static const char *cat_name(int c)
{
    return c == -2 ? gp_tr(N_("All")) : c < 0 ? gp_tr(N_("Menus")) : edit_save_chapter_name(c);
}

static void time_text(float s, char *out, size_t n)
{
    snprintf(out, n, "%d:%02d", (int)s / 60, (int)s % 60);
}

static GpText text(int font, float size, float a, int align)
{
    GpText t = {};
    t.font = font;
    t.size = size;
    t.r = t.g = t.b = 1.0f;
    t.a = a;
    t.shadow = 0.7f;
    t.align = align;
    return t;
}

/* The mouse is in the box round (x, y), half sizes hw, hh (column units). */
static bool over(float x, float y, float hw, float hh)
{
    const ImVec2 m = ImGui::GetIO().MousePos;
    float x0, y0, x1, y1;
    gp_to_px(x - hw, y + hh, &x0, &y0);
    gp_to_px(x + hw, y - hh, &x1, &y1);
    return m.x >= x0 && m.x <= x1 && m.y >= y0 && m.y <= y1;
}

enum { B_PREV, B_PLAY, B_NEXT, B_LOOP };

/* One of the head's buttons with its key under it; 1 = clicked. */
static int button(int which, float x, float y, bool lit, const char *key)
{
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    const bool hot = over(x, y, 30.0f, 28.0f);
    float cx, cy, ex, ey;
    gp_to_px(x, y, &cx, &cy);
    gp_to_px(x, y - 15.0f, &ex, &ey);
    const float k = ey - cy;            /* half an icon in pixels */
    const ImU32 ink = lit || hot ? IM_COL32(255, 200, 40, 255) : IM_COL32(255, 255, 255, 225);
    if (dl && k > 0.0f) {
        auto tri = [&](float x0, float dir) {
            dl->AddTriangleFilled(ImVec2(x0, cy - k), ImVec2(x0 + dir * k * 1.5f, cy), ImVec2(x0, cy + k), ink);
        };
        if (which == B_PREV) {
            tri(cx + k * 0.9f, -1.0f);
            dl->AddRectFilled(ImVec2(cx - k, cy - k), ImVec2(cx - k * 0.65f, cy + k), ink);
        } else if (which == B_NEXT) {
            tri(cx - k * 0.9f, 1.0f);
            dl->AddRectFilled(ImVec2(cx + k * 0.65f, cy - k), ImVec2(cx + k, cy + k), ink);
        } else if (which == B_PLAY) {
            if (juke_play_tune() && !juke_play_paused()) {
                dl->AddRectFilled(ImVec2(cx - k * 0.8f, cy - k * 1.15f), ImVec2(cx - k * 0.2f, cy + k * 1.15f), ink);
                dl->AddRectFilled(ImVec2(cx + k * 0.2f, cy - k * 1.15f), ImVec2(cx + k * 0.8f, cy + k * 1.15f), ink);
            } else
                dl->AddTriangleFilled(ImVec2(cx - k * 0.8f, cy - k * 1.2f), ImVec2(cx + k * 1.1f, cy),
                                      ImVec2(cx - k * 0.8f, cy + k * 1.2f), ink);
        } else {                        /* the loop: a ring open at the top right, an arrow head on it */
            const float r = k * 0.95f, w = k * 0.28f, a = -0.6f;
            dl->PathArcTo(ImVec2(cx, cy), r, a, a + 5.3f, 24);
            dl->PathStroke(ink, 0, w);
            const float px = cx + r * cosf(a), py = cy + r * sinf(a);
            dl->AddTriangleFilled(ImVec2(px - k * 0.55f, py - k * 0.1f), ImVec2(px + k * 0.5f, py - k * 0.15f),
                                  ImVec2(px + k * 0.1f, py + k * 0.7f), ink);
        }
    }
    gp_keycap(key, x, y - 40.0f, 0.75f, 1);
    return hot && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

/* The box's head: the track, its bar, the buttons, the category. *step: -1 / 1 the track before / after. */
static void head(int *step, int *cat)
{
    const bool pad = s_pad_last > 0;
    const int tune = juke_play_tune();
    const char *title = tune ? jukebox_title(tune) : NULL;
    float at = 0.0f, len = 0.0f;
    char a[16], b[16];
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    const int known = juke_play_at(&at, &len);

    /* (gp_text puts a line's letters a little under y and starts them left of x: middles and centres are what is right) */
    GpText t = text(GP_FONT_TEXT, 36.0f, title ? 1.0f : 0.6f, GP_ALIGN_CENTRE);
    const char *say = title ? gp_tr(title) : gp_tr(N_("Nothing plays"));
    const float w = gp_text_width(say, &t);
    if (w > WIDTH - 40.0f)
        t.size *= (WIDTH - 40.0f) / w;
    gp_text(0.0f, TOP + HEAD - 30.0f, say, &t);

    /* the bar */
    const float by = TOP + HEAD - 74.0f;
    float x0, y0, x1, y1;
    gp_to_px(-BAR_HALF, by + 4.0f, &x0, &y0);
    gp_to_px(BAR_HALF, by - 4.0f, &x1, &y1);
    const float f = known && len > 0.0f ? at / len : 0.0f;
    if (dl) {
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(255, 255, 255, 60), 3.0f);
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + (x1 - x0) * f, y1), IM_COL32(255, 200, 40, 235), 3.0f);
        if (known)
            dl->AddCircleFilled(ImVec2(x0 + (x1 - x0) * f, 0.5f * (y0 + y1)), (y1 - y0) * 1.1f, IM_COL32(255, 235, 170, 255));
    }
    time_text(at, a, sizeof a);
    time_text(len, b, sizeof b);
    GpText tm = text(GP_FONT_TEXT, 25.0f, known ? 0.9f : 0.4f, GP_ALIGN_CENTRE);
    gp_text(-BAR_HALF - 52.0f, by + 1.0f, a, &tm);
    gp_text(BAR_HALF + 52.0f, by + 1.0f, b, &tm);
    if (known && over(0.0f, by, BAR_HALF + 8.0f, 16.0f) && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        s_drag = true;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        s_drag = false;
    if (s_drag && known) {
        const float g = (ImGui::GetIO().MousePos.x - x0) / (x1 - x0);
        juke_play_seek((g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g) * len);
    }

    const float y = TOP + HEAD - 124.0f;
    if (button(B_PREV, -110.0f, y, false, pad ? "LT" : "Page Up"))
        *step = -1;
    if (button(B_PLAY, 0.0f, y, false, "X"))
        *step = 2;
    if (button(B_NEXT, 110.0f, y, false, pad ? "RT" : "Page Down"))
        *step = 1;
    if (button(B_LOOP, 230.0f, y, juke_play_looped() != 0, pad ? "Y" : "L"))
        *step = 3;

    /* the category between its keys */
    const float cy = TOP + HEAD - 212.0f;
    GpText c = text(GP_FONT_TITLE, 34.0f, 1.0f, GP_ALIGN_CENTRE);
    c.g = 0.85f;
    c.b = 0.25f;
    gp_text(0.0f, cy, cat_name(s_cat), &c);
    gp_keycap(pad ? "LB" : "Shift+Tab", -240.0f, cy, 0.75f, 1);
    gp_keycap(pad ? "RB" : "Tab", 240.0f, cy, 0.75f, 1);
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        *cat = over(-240.0f, cy, 70.0f, 18.0f) ? -1 : over(240.0f, cy, 70.0f, 18.0f) ? 1 : *cat;
}

static bool key(ImGuiKey k)
{
    return ImGui::IsKeyPressed(k, false);
}

static bool key_rep(ImGuiKey k)
{
    return ImGui::IsKeyPressed(k, true);
}

static void cat_go(int by)
{
    for (int n = 0; n <= ES_CHAPTERS + 2; n++) {        /* the next one with a tune in it */
        s_cat += by;
        if (s_cat < -2)
            s_cat = ES_CHAPTERS - 1;
        else if (s_cat >= ES_CHAPTERS)
            s_cat = -2;
        if (s_cat == -2)
            break;
        int here = 0;
        for (int i = 0; i < jukebox_count(); i++)
            here |= jukebox_tune(i)->chapter == s_cat;
        if (here)
            break;
    }
    const float bottom = s_list.alpha;
    gp_list_open(&s_list);
    s_list.alpha = bottom;              /* (no fade for a new category) */
    gp_sound(GP_CUE_HORIZ);
}

extern "C" void jukebox_menu_start(void)
{
    jukebox_from_saves();
    gp_list_open(&s_list);
    s_drag = false;
}

extern "C" int jukebox_menu_page(void)
{
    const char *no = jukebox_refused();
    const int on = juke_play_tune();
    const float half = gp_picture_half_width();
    float width = WIDTH * SCALE;
    int step = 0, cat = 0, chapter = -2;
    GpRow r;
    GpEvent e;

    if (width > 2.0f * half - 2.0f * MARGIN)
        width = 2.0f * half - 2.0f * MARGIN;
    gp_input_kind(&s_pad_last);
    gp_page_column(-half + MARGIN + 0.5f * width, width, SCALE);
    const float top = (TOP + HEAD) * SCALE, bottom = (s_bottom - FOOT) * SCALE;
    const float lift = -445.0f + MARGIN - bottom;
    gp_backdrop_box(-half + MARGIN - 4.0f, bottom + lift, -half + MARGIN + width + 4.0f, top + lift, 26.0f, 0.92f);
    gp_page_lift(lift);
    head(&step, &cat);

    gp_list_begin(&s_list, NULL, NULL, 0);
    for (int i = 0; i < jukebox_count(); i++) {
        const JukeboxTune *t = jukebox_tune(i);
        const int open = jukebox_open(i);
        if (s_cat != -2 && t->chapter != s_cat)
            continue;
        if (s_cat == -2 && t->chapter != chapter) {
            chapter = t->chapter;
            memset(&r, 0, sizeof r);
            r.kind = GP_ROW_HEADING;
            r.label = cat_name(chapter);
            r.id = -1;
            gp_list_row(&s_list, &r);
        }
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_TEXT;
        r.label = open ? gp_tr(t->title) : "???";
        r.value = t->tune != on ? "" : juke_play_paused() ? gp_tr(N_("Paused")) : gp_tr(N_("Playing"));
        r.greyed = t->tune != on && (!open || no);
        r.id = i;
        gp_list_row(&s_list, &r);
    }
    memset(&r, 0, sizeof r);
    r.kind = GP_ROW_TOGGLE;
    r.label = gp_tr(N_("Current track display"));
    r.on = strcmp(settings_get("jukebox_display"), "0") != 0;
    r.id = ROW_STRIP;
    gp_list_row(&s_list, &r);
    s_list.max_rows = ROWS;
    s_list.row_pitch = PITCH;
    s_list.desc_h = 8.0f;
    s_list.flat = 1;
    gp_prompts_y(s_bottom - 32.0f);
    gp_prompts_fit(WIDTH - 20.0f);
    gp_prompts_size(0.8f, 30.0f);
    e = gp_list_end(&s_list);

    /* the keys that work everywhere in the box */
    if (key(ImGuiKey_GamepadFaceLeft) || key(ImGuiKey_X))
        step = 2;
    if (key(ImGuiKey_GamepadFaceUp) || key(ImGuiKey_L))
        step = 3;
    if (key(ImGuiKey_GamepadL2) || key(ImGuiKey_PageUp))
        step = -1;
    if (key(ImGuiKey_GamepadR2) || key(ImGuiKey_PageDown))
        step = 1;
    if (key(ImGuiKey_GamepadL1) || (key(ImGuiKey_Tab) && ImGui::GetIO().KeyShift))
        cat = -1;
    else if (key(ImGuiKey_GamepadR1) || key(ImGuiKey_Tab))
        cat = 1;
    if (e.id != ROW_STRIP) {
        const int by = key_rep(ImGuiKey_RightArrow) || key_rep(ImGuiKey_GamepadDpadRight) ? 1
                     : key_rep(ImGuiKey_LeftArrow) || key_rep(ImGuiKey_GamepadDpadLeft) ? -1 : 0;
        float at, len;
        if (by && juke_play_at(&at, &len))
            juke_play_seek(at + (float)by * SEEK_STEP);
    }
    if (cat)
        cat_go(cat);
    if (step == -1 || step == 1) {
        if (no || !jukebox_step(step, s_cat))
            gp_sound(GP_CUE_CANT);
    } else if (step == 2) {
        if (on)
            juke_play_pause(!juke_play_paused());
        else if (no || !jukebox_step(1, s_cat))
            gp_sound(GP_CUE_CANT);
    } else if (step == 3) {
        juke_play_loop(!juke_play_looped());
        settings_set("jukebox_loop", juke_play_looped() ? "1" : "0");
    }

    if (e.kind == GP_EV_BACK)
        return 0;
    if (e.id == ROW_STRIP && (e.kind == GP_EV_CHOOSE || e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT))
        settings_set("jukebox_display", strcmp(settings_get("jukebox_display"), "0") ? "0" : "1");
    else if (e.kind == GP_EV_CHOOSE && e.id >= 0 && e.id < jukebox_count()) {
        const JukeboxTune *t = jukebox_tune(e.id);
        if (t->tune == on)
            juke_play_pause(!juke_play_paused());
        else if (no || !jukebox_play(e.id, s_cat))
            gp_sound(GP_CUE_CANT);
    }
    return 1;
}

/* The page on its own (the Back + Start list): B closes it. */
static int page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_fresh, 0))
        jukebox_menu_start();
    if (!jukebox_menu_ok())
        return 0;                       /* a multiplayer match began under it */
    return jukebox_menu_page();
}

extern "C" int jukebox_menu_open_over(const char *from)
{
    if (!jukebox_menu_ok() || (game_page_up() && !game_page_building()))
        return 0;
    InterlockedExchange(&s_fresh, 1);
    if (!game_page_open_over(page, NULL, "jukebox")) {
        InterlockedExchange(&s_fresh, 0);
        return 0;
    }
    fprintf(stderr, "[JUKEBOX] box opened from %s\n", from ? from : "?");
    return 1;
}

/* ---- the strip while the box is closed ---- */

extern "C" int jukebox_strip_up(void)
{
    return juke_play_tune() && !juke_play_paused()      /* (the user 2026-12-27: "if the music is paused it doesn't show") */
        && strcmp(settings_get("jukebox_display"), "0") && jukebox_menu_ok();
}

extern "C" void jukebox_strip_draw(void *dev, unsigned w, unsigned h)
{
    const char *title = jukebox_title(juke_play_tune());
    float at, len, x0, y0, x1, y1;
    if (!title || !gp_hud_begin(dev, w, h))
        return;
    title = gp_tr(title);
    const float left = -gp_picture_half_width() + MARGIN, bottom = -445.0f + MARGIN;
    const int known = juke_play_at(&at, &len);
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    GpText t = text(GP_FONT_TEXT, 24.0f, 0.95f, GP_ALIGN_LEFT);
    const float tw = gp_text_width(title, &t), room = STRIP_W - 16.0f;

    gp_backdrop_box(left, bottom, left + STRIP_W, bottom + 40.0f, 14.0f, 0.6f);
    gp_to_px(left + 8.0f, bottom + 40.0f, &x0, &y0);
    gp_to_px(left + 8.0f + room, bottom + 10.0f, &x1, &y1);
    if (dl) {
        /* a name too long for the strip goes by, over and over, a gap between */
        const float gap = 50.0f, move = tw > room ? fmodf((float)ImGui::GetTime() * 32.0f, tw + gap) : 0.0f;
        dl->PushClipRect(ImVec2(x0, y0), ImVec2(x1, y1), true);
        for (int i = 0; i < (tw > room ? 2 : 1); i++)
            gp_text(left + 8.0f + 0.8f * t.size - move + (float)i * (tw + gap), bottom + 24.0f, title, &t);
        dl->PopClipRect();
        gp_to_px(left + 8.0f, bottom + 8.0f, &x0, &y0);
        gp_to_px(left + 8.0f + room, bottom + 5.0f, &x1, &y1);
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(255, 255, 255, 60));
        if (known && len > 0.0f)
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + (x1 - x0) * at / len, y1), IM_COL32(255, 200, 40, 230));
    }
    gp_hud_end();
}
