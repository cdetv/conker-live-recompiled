/*
 * The Play page of Menu Layout Updated (to-do 322; docs/menus-1.0.0.md sections
 * 1-3 M1-M5, 7 answers 15-16): Game 3's board is Play; zoomed into (from the
 * boards or Pub Crawl's toilet door) it shows every story save in a list on the
 * left, New Game at the bottom, and on the right the game's own picture frame
 * of a save slot with the highlighted save's money, chocolate and tails under it
 * (and its play time on the plaque, as the original frame). A on a save plays it
 * at once; A on New Game starts one in the lowest free number; Y / Delete / a
 * click on the Y prompt asks "Do you want to delete Game X?" (a copy goes to
 * backups\ first); New Game highlighted = the empty frame; the cursor starts on
 * the save played last; B goes back to the boards.
 *
 * Drawn with the page kit (game_page.h) on menu_layout.h's save API; the game
 * side (menu_layout.c "the Play page") lays the frame out beside the list,
 * holds the slot page so it takes no press, opens this page and zooms out on B.
 * The list is the kit's letters in the look of its list rows (game_page_list.cpp
 * row_look: the cursor's row lit white, nearer and pulsing), placed on the left
 * (the kit's own list is the width of the picture); its rows', prompts' screen
 * boxes for the mouse are read from the vertices the kit drew. Menu Layout
 * Updated only (menu_layout_on).
 */
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <atomic>
#include <string>
#include <vector>

#include "imgui.h"

#include "game_page.h"
#include "menu_layout.h"
#include "ui_text.h"

/* ── Layout: the kit's page units (y up, 0 the middle; ~0.77 px a unit at 681
 * lines), the list's middle a little left of the left quarter, rows from under
 * the game's title (Play) down to the prompts. ── */
#define PP_X          (-350.0f)       /* the list's middle */
#define PP_TOP        168.0f          /* the first row's letters (gp_text's y) */
#define PP_PITCH      60.0f
#define PP_SIZE       40.0f
#define PP_VISIBLE    8               /* rows shown; more scroll */
#define PP_FADE_SEC   0.25f
#define PP_ARM_SEC    0.25            /* no answer in the first 0.25 s (as the kit, to-do 272) */
#define PP_WAIT_SEC   5.0             /* a request the game never answered */

/* The page style's row colour (game_page.cpp STY_RGB) and its lit row's moves. */
static const float STY[3] = { 0.7098f, 0.7569f, 0.5922f };
#define STY_ROW_Z     3.492f
#define STY_EASE      0.1f

struct PpRow {
    int number;                         /* Game N; 0 = New Game */
    std::string label;
};

struct PxBox {
    float x0, y0, x1, y1;
    bool ok;
};

static std::atomic<int> s_fresh;        /* play_page_open asked: start again */

static struct {
    std::vector<PpRow> rows;
    std::vector<float> lit;
    std::vector<PxBox> box;             /* each row's letters on the screen this frame */
    int cursor;
    float scroll, scroll_to;
    double opened_at;
    float alpha;
    float last_mx, last_my;
    float wheel;                        /* wheel notches not yet used */
    int busy;                           /* ML_PLAY / ML_NEW / ML_DELETE asked, the answer due */
    double busy_at;
    int busy_number;
    int asking;                         /* the delete question is up */
    GpQuestion q;
    int q_number;
    char q_text[160];
    int frame_sent;                     /* menu_layout_frame_want's last */
    int away;                           /* frames the game wasn't on the Play board */
} s;

/* ── The kit's vertices: what it drew since a mark, its box ── */

static int vtx_mark(void)
{
    return ImGui::GetForegroundDrawList()->VtxBuffer.Size;
}

static PxBox vtx_box(int from)
{
    const ImDrawList *dl = ImGui::GetForegroundDrawList();
    PxBox b = { 1e9f, 1e9f, -1e9f, -1e9f, false };
    for (int i = from; i < dl->VtxBuffer.Size; i++) {
        const ImVec2 p = dl->VtxBuffer[i].pos;
        b.x0 = p.x < b.x0 ? p.x : b.x0;
        b.y0 = p.y < b.y0 ? p.y : b.y0;
        b.x1 = p.x > b.x1 ? p.x : b.x1;
        b.y1 = p.y > b.y1 ? p.y : b.y1;
    }
    b.ok = b.x1 > b.x0 && b.y1 > b.y0;
    return b;
}

static void vtx_fade(int from, float k)
{
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    for (int i = from; i < dl->VtxBuffer.Size; i++) {
        ImU32 &c = dl->VtxBuffer[i].col;
        const unsigned a = (unsigned)((float)(c >> IM_COL32_A_SHIFT) * k + 0.5f);
        c = (c & ~IM_COL32_A_MASK) | ((ImU32)(a > 255u ? 255u : a) << IM_COL32_A_SHIFT);
    }
}

static bool in_box(const PxBox &b, ImVec2 m)
{
    return b.ok && m.x >= b.x0 && m.x <= b.x1 && m.y >= b.y0 && m.y <= b.y1;
}

static bool key(ImGuiKey k)
{
    return ImGui::IsKeyPressed(k, false);
}

static float approach(float v, float to, float step)
{
    return v < to ? (v + step > to ? to : v + step) : (v - step < to ? to : v - step);
}

/* ── The rows ── */

static void rows_read(void)
{
    const int keep = s.cursor >= 0 && s.cursor < (int)s.rows.size() ? s.rows[(size_t)s.cursor].number
                                                                       : -1;
    const int n = menu_layout_saves(1);
    char label[64], word[64];

    s.rows.clear();
    for (int i = 0; i < n; i++) {
        SaveInfo si;
        if (!menu_layout_save(i, &si))
            continue;
        menu_layout_save_label(si.number, label, sizeof label);
        s.rows.push_back(PpRow{ si.number, label });
    }
    menu_layout_new_game_word(word, sizeof word);
    s.rows.push_back(PpRow{ 0, *word ? word : gp_tr(N_("New Game")) });
    s.lit.assign(s.rows.size(), 0.0f);
    s.box.assign(s.rows.size(), PxBox{ 0, 0, 0, 0, false });
    /* the cursor: the same save again, else the row at its place (after a delete) */
    int c = -1;
    for (size_t i = 0; i < s.rows.size(); i++)
        if (s.rows[i].number == keep && keep > 0)
            c = (int)i;
    if (c < 0)
        c = s.cursor < 0 ? (int)s.rows.size() - 1
            : s.cursor < (int)s.rows.size() ? s.cursor : (int)s.rows.size() - 1;
    s.cursor = c;
    s.lit[(size_t)c] = 1.0f;
}

static void rows_say(void)
{
    fprintf(stderr, "[PLAYPAGE] %d save(s) and New Game; the cursor on %s\n",
            (int)s.rows.size() - 1, s.rows[(size_t)s.cursor].label.c_str());
}

static void fresh(void)
{
    s.rows.clear();
    s.cursor = -1;
    s.scroll = s.scroll_to = 0.0f;
    s.opened_at = ImGui::GetTime();
    s.alpha = 0.0f;
    s.last_mx = s.last_my = -FLT_MAX;
    s.wheel = 0.0f;
    s.busy = 0;
    s.asking = 0;
    s.frame_sent = -2;
    s.away = 0;
    rows_read();
    /* the cursor on the save played last (answer 16), else New Game */
    const int last = menu_layout_save_start();
    for (size_t i = 0; i < s.rows.size(); i++)
        if (last > 0 && s.rows[i].number == last) {
            s.lit.assign(s.rows.size(), 0.0f);
            s.cursor = (int)i;
            s.lit[i] = 1.0f;
        }
    rows_say();
}

/* One row as the kit's list rows (row_look): lit L whitens it, grows it by L / 8,
 * brings it nearer and pulses it. Its letters' box on the screen. */
static PxBox row_draw(int i, float y, float a, float clock)
{
    const float L = s.lit[(size_t)i];
    GpText t = {};
    t.font = GP_FONT_PAGE;
    t.size = PP_SIZE * (1.0f + 0.125f * L);
    t.r = STY[0] + (1.0f - STY[0]) * L;
    t.g = STY[1] + (1.0f - STY[1]) * L;
    t.b = STY[2] + (1.0f - STY[2]) * L;
    t.a = a * (0.7f + 0.3f * cosf(clock * 7.0f) * L);
    t.glow = 1;
    t.strength = 0.5f;
    t.shadow = 0.9f;
    t.z = STY_ROW_Z + 25.0f * L;
    t.halo = 0.8f - 0.25f * L;
    t.align = GP_ALIGN_CENTRE;
    const int v0 = vtx_mark();
    gp_text(PP_X, y + 4.0f * L, s.rows[(size_t)i].label.c_str(), &t);
    return vtx_box(v0);
}

/* ── Requests to the game thread ── */

static void ask(int what, int number)
{
    char msg[160];
    if (!menu_layout_ask(what, number, msg, sizeof msg)) {
        gp_sound(GP_CUE_CANT);
        fprintf(stderr, "[PLAYPAGE] refused: %s\n", msg);
        return;
    }
    s.busy = what;
    s.busy_at = ImGui::GetTime();
    s.busy_number = number;
}

/* 1 = the page goes (a save is starting). */
static int busy_poll(void)
{
    char msg[256];
    const int r = menu_layout_result(msg, sizeof msg);
    if (r == 0 && ImGui::GetTime() - s.busy_at < PP_WAIT_SEC)
        return 0;
    const int what = s.busy;
    s.busy = 0;
    if (r <= 0) {
        gp_sound(GP_CUE_CANT);
        fprintf(stderr, "[PLAYPAGE] %s\n", r < 0 ? msg : "no answer from the game");
        return 0;
    }
    fprintf(stderr, "[PLAYPAGE] %s\n", msg);
    if (what == ML_DELETE) {
        rows_read();
        rows_say();
        return 0;
    }
    return 1;
}

static void choose(void)
{
    const PpRow &r = s.rows[(size_t)s.cursor];
    gp_sound(GP_CUE_SELECT);
    if (r.number > 0) {
        fprintf(stderr, "[PLAYPAGE] A on %s: play it\n", r.label.c_str());
        ask(ML_PLAY, r.number);
    } else {
        fprintf(stderr, "[PLAYPAGE] A on New Game: Game %d\n", menu_layout_new_number());
        ask(ML_NEW, 0);
    }
}

static void delete_ask(void)
{
    const PpRow &r = s.rows[(size_t)s.cursor];
    if (r.number <= 0) {
        gp_sound(GP_CUE_CANT);
        return;
    }
    snprintf(s.q_text, sizeof s.q_text, gp_tr(N_("Do you want to\ndelete %s?")), r.label.c_str());
    s.q_number = r.number;
    s.asking = 1;
    gp_question_open(&s.q);             /* the cursor on No, as the game's Erase box */
    gp_sound(GP_CUE_SELECT);
    fprintf(stderr, "[PLAYPAGE] delete %s? asked\n", r.label.c_str());
}

/* ── The prompts: the kit's, one at a time, moved into a row under the list ── */

enum { PR_PLAY, PR_DELETE, PR_BACK, PR_COUNT };

static void prompts(float a, PxBox out[PR_COUNT], float col_x, bool can_delete)
{
    static const int btn[PR_COUNT] = { GP_BTN_A, GP_BTN_Y, GP_BTN_B };
    const char *words[PR_COUNT] = { gp_tr(N_("Play")), gp_tr(N_("Delete")), gp_tr(N_("Back")) };
    int from[PR_COUNT + 1];
    float total = 0.0f, gap = 0.0f;

    for (int i = 0; i < PR_COUNT; i++) {
        from[i] = vtx_mark();
        gp_prompts(&btn[i], &words[i], 1);
        out[i] = vtx_box(from[i]);
    }
    from[PR_COUNT] = vtx_mark();
    for (int i = 0; i < PR_COUNT; i++) {
        if (!out[i].ok)
            continue;
        gap = (out[i].y1 - out[i].y0) * 0.3f;
        total += out[i].x1 - out[i].x0;
    }
    total += 2.0f * gap;
    float x = col_x - 0.5f * total;
    for (int i = 0; i < PR_COUNT; i++) {
        if (!out[i].ok)
            continue;
        const float w = out[i].x1 - out[i].x0, dx = x - out[i].x0;
        /* (each call drew its prompt centred: from[i] .. from[i + 1]) */
        ImDrawList *dl = ImGui::GetForegroundDrawList();
        for (int v = from[i]; v < from[i + 1] && v < dl->VtxBuffer.Size; v++) {
            dl->VtxBuffer[v].pos.x += dx;
            ImU32 &c = dl->VtxBuffer[v].col;
            const float k = a * (i == PR_DELETE && !can_delete ? 0.35f : 1.0f);
            const unsigned al = (unsigned)((float)(c >> IM_COL32_A_SHIFT) * k + 0.5f);
            c = (c & ~IM_COL32_A_MASK) | ((ImU32)(al > 255u ? 255u : al) << IM_COL32_A_SHIFT);
        }
        out[i].x0 += dx;
        out[i].x1 += dx;
        x += w + gap;
    }
}

/* The kit follows the pad or the keys for its prompts' pictures through a list's
 * input (game_page_list.cpp input_kind): an empty list of ours (its pad_last kept,
 * its clock set back each frame so it takes no press itself), its own prompt
 * (B Back) left unseen. */
static void prompt_kind(void)
{
    static GpList l;
    static bool made;
    if (!made) {
        gp_list_open(&l);
        made = true;
    }
    l.opened_at = -1.0;                 /* opened this frame: not armed, it takes no press */
    gp_list_begin(&l, NULL, NULL, 0);
    const int v0 = vtx_mark();
    gp_list_end(&l);
    vtx_fade(v0, 0.0f);
}

/* ── The page ── */

static int play_builder(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    if (s_fresh.exchange(0) || s.rows.empty())
        fresh();
    /* the game left the Play board (a save started, the menu left, Original): the
     * page goes, the game's side puts its frame back */
    if (!menu_layout_page_place()) {
        if (++s.away > 3) {
            fprintf(stderr, "[PLAYPAGE] closed: the game left the Play board\n");
            return 0;
        }
    } else
        s.away = 0;
    menu_layout_page_alive();

    ImGuiIO &io = ImGui::GetIO();
    const double now = ImGui::GetTime();
    const float dt = io.DeltaTime > 0.0f && io.DeltaTime < 0.5f ? io.DeltaTime : 1.0f / 60.0f;
    const float clock = (float)fmod(now, 4096.0);
    const bool armed = now - s.opened_at >= PP_ARM_SEC && !s.busy;
    const int n = (int)s.rows.size();

    s.alpha = approach(s.alpha, 1.0f, dt / PP_FADE_SEC);
    if (s.busy && busy_poll())
        return 0;                       /* a save is starting: the game takes over */

    /* the frame beneath: the row with the cursor's save, or empty on New Game */
    {
        const int want = s.rows[(size_t)s.cursor].number > 0 ? s.rows[(size_t)s.cursor].number : -1;
        if (want != s.frame_sent) {
            menu_layout_frame_want(want);
            s.frame_sent = want;
        }
    }

    prompt_kind();

    /* the delete question over everything */
    float list_a = s.alpha;
    if (s.asking) {
        /* the 298 box's backdrop (the Options page's), as wide as the kit's list pages:
         * the frame on the right goes under it too */
        gp_backdrop_rect(GP_LIST_BACK_W, 720.0f, s.q.alpha);
        list_a *= 1.0f - s.q.alpha;
    }

    /* scrolling: the cursor kept in view with a row of room */
    {
        const int maxfirst = n > PP_VISIBLE ? n - PP_VISIBLE : 0, first = (int)(s.scroll_to + 0.5f);
        if (s.cursor < first + 1)
            s.scroll_to = (float)(s.cursor - 1 < 0 ? 0 : s.cursor - 1);
        else if (s.cursor > first + PP_VISIBLE - 2)
            s.scroll_to = (float)(s.cursor - PP_VISIBLE + 2 > maxfirst ? maxfirst
                                                                       : s.cursor - PP_VISIBLE + 2);
        if (n <= PP_VISIBLE)
            s.scroll_to = 0.0f;
        s.scroll = approach(s.scroll, s.scroll_to, dt * 14.0f * (1.0f + fabsf(s.scroll_to - s.scroll)));
    }

    /* the rows */
    for (int i = 0; i < n; i++)
        s.lit[(size_t)i] = approach(s.lit[(size_t)i], i == s.cursor ? 1.0f : 0.0f, dt / STY_EASE);
    float col_x = -1.0f, pitch_px = 0.0f, prev_cy = -1.0f;
    for (int i = 0; i < n; i++) {
        const float rel = (float)i - s.scroll;
        float a = list_a;
        s.box[(size_t)i].ok = false;
        if (rel < -0.5f || rel > PP_VISIBLE - 0.5f)
            continue;
        if (rel < 0.0f)
            a *= 1.0f + 2.0f * rel;
        if (rel > PP_VISIBLE - 1.0f)
            a *= 1.0f - 2.0f * (rel - (PP_VISIBLE - 1.0f));
        if (a <= 0.01f)
            continue;
        const PxBox b = row_draw(i, PP_TOP - rel * PP_PITCH, a, clock);
        s.box[(size_t)i] = b;
        if (!b.ok)
            continue;
        const float cy = 0.5f * (b.y0 + b.y1);
        if (prev_cy >= 0.0f && pitch_px <= 0.0f)
            pitch_px = cy - prev_cy;
        prev_cy = cy;
        if (col_x < 0.0f)
            col_x = 0.5f * (b.x0 + b.x1);
    }
    /* the mouse's rows: a band each, the column's width */
    float bx0 = 1e9f, bx1 = -1e9f;
    for (const PxBox &b : s.box)
        if (b.ok) {
            bx0 = b.x0 < bx0 ? b.x0 : bx0;
            bx1 = b.x1 > bx1 ? b.x1 : bx1;
        }
    if (pitch_px <= 0.0f)
        pitch_px = 60.0f;
    std::vector<PxBox> band(s.box.size());
    for (size_t i = 0; i < s.box.size(); i++) {
        const PxBox &b = s.box[i];
        const float cy = 0.5f * (b.y0 + b.y1);
        band[i] = PxBox{ bx0 - 0.3f * pitch_px, cy - 0.5f * pitch_px, bx1 + 0.3f * pitch_px,
                         cy + 0.5f * pitch_px, b.ok };
    }

    /* the prompts under the list */
    PxBox pbox[PR_COUNT];
    const bool can_delete = s.rows[(size_t)s.cursor].number > 0;
    if (col_x < 0.0f)
        col_x = 0.3f * (float)w;
    prompts(list_a, pbox, col_x, can_delete);

    /* the question's own frame and answer */
    if (s.asking) {
        const int ans = gp_question(&s.q, s.q_text, gp_tr(N_("Yes")), gp_tr(N_("No")));
        if (ans != GP_ANSWER_NONE) {
            s.asking = 0;
            if (ans == GP_ANSWER_YES) {
                fprintf(stderr, "[PLAYPAGE] delete Game %d: Yes\n", s.q_number);
                ask(ML_DELETE, s.q_number);
            } else
                fprintf(stderr, "[PLAYPAGE] delete Game %d: %s\n", s.q_number,
                        ans == GP_ANSWER_NO ? "No" : "back");
            s.opened_at = now - PP_ARM_SEC + 0.1;   /* the answer's press is not the list's */
        }
        return 1;
    }
    if (!armed)
        return 1;

    /* input: pad, the menus' keys, Y / Delete, the mouse (hover, click, wheel, the prompts) */
    const int in = gp_input();
    const ImVec2 m = io.MousePos;
    const bool mvalid = ImGui::IsMousePosValid(&m);
    const bool moved = mvalid && s.last_mx != -FLT_MAX && (m.x != s.last_mx || m.y != s.last_my);
    const bool click = mvalid && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    s.last_mx = m.x;
    s.last_my = m.y;

    if (in & GP_IN_BACK) {
        gp_sound(GP_CUE_BACK);
        fprintf(stderr, "[PLAYPAGE] B: back to the boards\n");
        menu_layout_page_back();
        return 0;
    }
    int to = s.cursor;
    if (in & GP_IN_UP)
        to--;
    if (in & GP_IN_DOWN)
        to++;
    s.wheel += io.MouseWheel;
    while (s.wheel >= 1.0f) {           /* the wheel: the menus' up / down (menu_mouse.cpp) */
        to--;
        s.wheel -= 1.0f;
    }
    while (s.wheel <= -1.0f) {
        to++;
        s.wheel += 1.0f;
    }
    int hover = -1;
    for (int i = 0; i < n; i++)
        if (in_box(band[(size_t)i], m))
            hover = i;
    if (hover >= 0 && moved)
        to = hover;
    to = to < 0 ? 0 : to >= n ? n - 1 : to;
    if (to != s.cursor) {
        fprintf(stderr, "[PLAYPAGE] cursor on %s (%s)\n", s.rows[(size_t)to].label.c_str(),
                (in & (GP_IN_UP | GP_IN_DOWN)) ? "pad / keys" : hover == to && moved ? "mouse"
                : "wheel");
        s.cursor = to;
        gp_sound(GP_CUE_VERT);
    }
    if (click) {
        if (in_box(pbox[PR_BACK], m)) {
            gp_sound(GP_CUE_BACK);
            fprintf(stderr, "[PLAYPAGE] the B prompt clicked: back to the boards\n");
            menu_layout_page_back();
            return 0;
        }
        if (in_box(pbox[PR_DELETE], m)) {
            delete_ask();
            return 1;
        }
        if (in_box(pbox[PR_PLAY], m) || hover >= 0) {
            if (hover >= 0)
                s.cursor = hover;
            choose();
            return 1;
        }
    }
    if (in & GP_IN_CHOOSE) {
        choose();
        return 1;
    }
    if (key(ImGuiKey_GamepadFaceUp) || key(ImGuiKey_Delete) || key(ImGuiKey_Y))
        delete_ask();
    return 1;
}

/* Any thread (the game's, menu_layout.c pl_update): the board was zoomed into. */
extern "C" int play_page_open(void)
{
    if (game_page_up())
        return 0;
    s_fresh.store(1);
    return game_page_open(play_builder, NULL, "play");
}
