/*
 * Text chat's lines and its box (to-do 428; text_chat.c has the rest). Drawn by the overlay with the page kit's font (the
 * game's own letters) behind our menus, as the score line: on the left between the kill list and the radar, in the lobby at
 * the lower left. The user (2026-12-25): a line stays 10 seconds, 5 at most; the open box shows the last ten; names in the
 * team's colour; Tab switches between everyone and the team only while the box is open; "Not usable with controller" (the
 * box reads no pad key; the pad stays the game's meanwhile, overlay.cpp MENU_CHAT).
 *
 * The text comes from other players: it goes to gp_text as it is, never through T(), gp_tr() or a format string.
 * Everything here runs on the overlay's thread inside the ImGui frame, but text_chat_cancel (the window's).
 */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "imgui.h"
#include "game_page.h"
#include "text_chat.h"
#include "ui_text.h"
#include "voice_chat.h"                 /* voice_board_up */
#ifndef _WIN32
#include "game_window_posix.h"          /* Ctrl+V */
#endif

extern "C" void conker_GetHud(int *shape, int *area, int *bubble43, int *pause43);     /* recomp_manual.c */

/* Page units (about 890 to the picture's height) and parts of the picture's height. */
#define SIZE        25.0f               /* the letters */
#define PITCH       30.0f               /* a row */
#define HINT_SIZE   20.0f
#define LEFT        0.06f               /* the radar's left edge, HUD Shape and Placement aside */
#define WIDTH       0.65f               /* a row at most: clear of the sights at 16:9 ... */
#define OFF_MIDDLE  0.08f               /* ... and this far from the middle on narrower pictures */
#define ROWS        8                   /* the lines without the box: this many rows at most */
#define ROWS_OPEN   15
/* In a match (the user 2026-12-26: "it takes up too much real estate. Can we make it narrower, and also lower, closer to the
 * radar"): no wider than the radar, which ends 0.427 across, and right above it; the voice names stand right of it. */
#define WIDTH_MATCH 0.37f
#define ROWS_MATCH  8                   /* the open box's rows of talk there */
#define BOTTOM      0.70f               /* where the newest line ends, from the top */
#define BOTTOM_OPEN 0.715f              /* the open box's lower edge */
#define LOBBY       0.84f               /* the same in the lobby */
#define LOBBY_OPEN  0.90f
#define BOARD       0.995f              /* the pause's or the results' board: the newest line alone, under it (as voice's) */
#define ROWS_BOARD  2
#define FADE_S      1.0f

static const float WHITE[3] = { 1.0f, 1.0f, 1.0f }, PALE[3] = { 0.71f, 0.76f, 0.59f }, WARN[3] = { 1.0f, 0.58f, 0.30f };
static const float SHC[3] = { 0.47f, 0.88f, 0.45f }, TEDIZ[3] = { 1.0f, 0.45f, 0.40f }, GOLD[3] = { 0.93f, 0.79f, 0.48f };

/* The picture's measures for this frame, in page units (0 in the middle, y up). */
struct Place {
    float left, width, bottom, half_h;
    unsigned w, h;
};

static Place place_of(unsigned w, unsigned h, bool open, bool board)
{
    Place p;
    const float ky = gp_px_per_unit(), fh = (float)h, fw = (float)w, wide = fw / fh * 0.75f;
    int shape, area, bubble, pause;
    float ex, ey, x = LEFT * fh, most = text_chat_online() == 2 ? WIDTH_MATCH : WIDTH;
    gp_to_px(1.0f, 0.0f, &ex, &ey);
    ex -= 0.5f * fw;
    const float kx = ex > 0.01f ? ex : ky;      /* a unit across, in pixels */
    if (text_chat_online() == 2 && wide > 1.0f) {   /* with the radar, as voice_hud_x (overlay.cpp) */
        conker_GetHud(&shape, &area, &bubble, &pause);
        x = !shape ? x * wide : x + (1.0f - (float)area / 100.0f) * 0.5f * (fw - fh / 0.75f);
        if (!shape)                     /* a stretched HUD: the radar is wider too */
            most *= wide;
    }
    float width = 0.5f * fw - OFF_MIDDLE * fh - x;
    if (width > most * fh)
        width = most * fh;
    if (width < 0.25f * fh)
        width = 0.25f * fh;
    const bool match = text_chat_online() == 2;
    if (board && !open) {               /* most of the picture's width: one row, seldom two */
        x = 0.03f * fw;
        width = fw - 2.0f * x;
    }
    const float b = board && !open ? BOARD : open ? (match ? BOTTOM_OPEN : LOBBY_OPEN) : (match ? BOTTOM : LOBBY);
    p.left = (x - 0.5f * fw) / kx;
    p.width = width / kx;
    p.half_h = 0.5f * fh / ky;
    p.bottom = p.half_h - b * fh / ky;
    p.w = w;
    p.h = h;
    return p;
}

static GpText style(const float *rgb, float a, float size = SIZE)
{
    GpText t = {};
    t.font = GP_FONT_TEXT;
    t.size = size;
    t.r = rgb[0];
    t.g = rgb[1];
    t.b = rgb[2];
    t.a = a;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_LEFT;
    return t;
}

/* A piece of a row, its letters' middle at `mid` and its left end at x; the width. (The kit draws a line's letters a
 * little below y and starts them 0.8 x size to the left of x: online_overlay.cpp.) */
static float piece(float x, float mid, const char *s, const GpText &t)
{
    if (!*s)
        return 0.0f;
    gp_text(x + 0.8f * t.size, mid + 0.055f * t.size, s, &t);
    return gp_text_width(s, &t);
}

static float width_of(const std::string &s, const GpText &t)
{
    return s.empty() ? 0.0f : gp_text_width(s.c_str(), &t);
}

/* s in rows at most `width` wide, the first one starting `first` in: at spaces, a longer word anywhere (gp_text_wrapped
 * lets one run out of the picture). The letters' widths simply add up. */
static void wrap(const std::string &s, float first, float width, std::vector<std::string> *out)
{
    const GpText t = style(WHITE, 1.0f);
    const char *p = s.c_str(), *start = p, *brk = p;
    float w = first;
    out->clear();
    while (*p) {
        const char *q = p;
        if (!text_chat_next(&q))
            break;
        const float cw = gp_text_width(std::string(p, (size_t)(q - p)).c_str(), &t);
        if (*p == ' ')
            brk = p;
        else if (w + cw > width && p > start) {
            const char *cut = brk > start ? brk : p;
            out->push_back(std::string(start, (size_t)(cut - start)));
            for (start = cut; *start == ' '; start++)
                ;
            p = brk = start;
            w = 0.0f;
            continue;
        }
        w += cw;
        p = q;
    }
    out->push_back(std::string(start, (size_t)(p - start)));
}

/* A line of the talk in rows, kept until something about it changes: measuring letter by letter every frame costs. */
struct Rows {
    std::string key;
    std::vector<std::string> row;
    std::string to, who;                /* "(Team) ", "Name: " */
    float to_w = 0.0f, who_w = 0.0f, widest = 0.0f;
};

static const Rows &rows_of(const TextChatLine &l, const Place &p)
{
    static Rows kept[32];
    Rows &r = kept[l.serial % 32u];
    char num[96];
    snprintf(num, sizeof num, "%u %u %u %.1f %d ", l.serial, p.w, p.h, p.width, l.team_only);
    std::string key = num;
    key += gp_lang();
    key += '\n';
    key += l.name;
    key += '\n';
    key += l.text;
    if (r.key == key)
        return r;
    const GpText t = style(WHITE, 1.0f);
    r.to = l.team_only ? std::string(gp_tr(N_("(Team)"))) + " " : std::string();
    r.who = std::string(l.name[0] ? l.name : gp_tr(N_("You"))) + ": ";
    r.to_w = width_of(r.to, t);
    r.who_w = width_of(r.who, t);
    wrap(l.text, r.to_w + r.who_w, p.width, &r.row);
    r.widest = 0.0f;
    for (size_t i = 0; i < r.row.size(); i++) {
        const float w = width_of(r.row[i], t) + (i ? 0.0f : r.to_w + r.who_w);
        if (w > r.widest)
            r.widest = w;
    }
    if (r.who_w > 0.0f)                 /* 0: the font is not there yet */
        r.key = key;
    return r;
}

/* The lines from `bottom` upwards, the newest lowest, at most `most` rows (a line that doesn't fit whole is left out).
 * draw false: only measured. The height; *widest the longest row. */
static float lines_up(const TextChatLine *l, int n, const Place &p, float bottom, int most, bool fade, bool draw, float *widest)
{
    float y = bottom;
    int used = 0;
    for (int i = n - 1; i >= 0; i--) {
        const Rows &r = rows_of(l[i], p);
        const int k = (int)r.row.size();
        if (used + k > most)
            break;
        used += k;
        y += PITCH * (float)k;
        if (widest && r.widest > *widest)
            *widest = r.widest;
        if (!draw)
            continue;
        const float left = TEXT_CHAT_SHOW_S - l[i].age;
        const float a = !fade || left > FADE_S ? 1.0f : left < 0.0f ? 0.0f : left / FADE_S;
        const float *who = l[i].team == 0 ? SHC : l[i].team == 1 ? TEDIZ : GOLD;
        float x = p.left, mid = y - 0.5f * PITCH;
        x += piece(x, mid, r.to.c_str(), style(PALE, a));
        x += piece(x, mid, r.who.c_str(), style(who, a));
        for (int j = 0; j < k; j++, mid -= PITCH, x = p.left)
            piece(x, mid, r.row[(size_t)j].c_str(), style(WHITE, a));
    }
    return y - bottom;
}

extern "C" void text_chat_draw(void *dev, unsigned w, unsigned h)
{
    static TextChatLine l[TEXT_CHAT_SHOWN];
    const int n = text_chat_lines(l, TEXT_CHAT_SHOWN, TEXT_CHAT_SHOW_S);
    if (!n || !gp_hud_begin(dev, w, h))
        return;
    const bool board = voice_board_up() != 0;
    const Place p = place_of(w, h, false, board);
    const TextChatLine *from = board ? l + n - 1 : l;
    const int many = board ? 1 : n, rows = board ? ROWS_BOARD : ROWS;
    float widest = 0.0f;
    const float tall = lines_up(from, many, p, p.bottom, rows, true, false, &widest);
    const float left = TEXT_CHAT_SHOW_S - l[n - 1].age;         /* the backdrop goes with the newest */
    gp_backdrop_box(p.left - 4.0f, p.bottom + 4.0f, p.left + widest + 4.0f, p.bottom + tall - 4.0f, 26.0f,
                    0.55f * (left > FADE_S ? 1.0f : left > 0.0f ? left / FADE_S : 0.0f));
    lines_up(from, many, p, p.bottom, rows, true, true, NULL);
    gp_hud_end();
}

/* ==== the box ==== */

/* What is being written: kept when a load or another menu of ours closes the box, dropped by Esc. */
static uint32_t s_text[TEXT_CHAT_LETTERS];
static int s_n, s_at;                   /* its letters; the caret is before letter s_at */
static bool s_team;                     /* Tab's pick, the last one again when the box opens */
static const char *s_note;              /* why the last Enter sent nothing (English, N_) */
static double s_note_until;
static volatile LONG s_cancel;

extern "C" void text_chat_cancel(void)
{
    InterlockedExchange(&s_cancel, 1);
}

static void put_utf8(std::string *s, uint32_t c)
{
    if (c < 0x80u)
        *s += (char)c;
    else if (c < 0x800u) {
        *s += (char)(0xC0u | c >> 6);
        *s += (char)(0x80u | (c & 0x3Fu));
    } else if (c < 0x10000u) {
        *s += (char)(0xE0u | c >> 12);
        *s += (char)(0x80u | (c >> 6 & 0x3Fu));
        *s += (char)(0x80u | (c & 0x3Fu));
    } else {
        *s += (char)(0xF0u | c >> 18);
        *s += (char)(0x80u | (c >> 12 & 0x3Fu));
        *s += (char)(0x80u | (c >> 6 & 0x3Fu));
        *s += (char)(0x80u | (c & 0x3Fu));
    }
}

static bool type_in(uint32_t c)
{
    if (c == 0x3000u || c == 0xA0u || c == '\t' || c == '\n' || c == '\r')
        c = ' ';
    if (c < 0x20u || (c >= 0xD800u && c <= 0xDFFFu) || !text_chat_char_ok(c) || (c == ' ' && !s_n))
        return true;                    /* not a letter: left out without a word */
    if (s_n >= TEXT_CHAT_LETTERS)
        return false;
    memmove(s_text + s_at + 1, s_text + s_at, sizeof s_text[0] * (size_t)(s_n - s_at));
    s_text[s_at++] = c;
    s_n++;
    return true;
}

static void paste(void)
{
#ifdef _WIN32
    if (!OpenClipboard(NULL))
        return;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *w = h ? (const wchar_t *)GlobalLock(h) : NULL;
    for (; w && *w && s_n < TEXT_CHAT_LETTERS; w++)
        type_in((uint32_t)*w);          /* a letter in two halves (an emoji) is left out */
    if (h && w)
        GlobalUnlock(h);
    CloseClipboard();
#else
    char buf[TEXT_CHAT_BYTES];
    if (!xbox_FramebufferWindowHandle())
        return;
    buf[0] = 0;
    xbox_FramebufferWindowGetClipboard(buf, sizeof buf);
    buf[sizeof buf - 1] = 0;
    const char *p = buf;
    uint32_t c;
    while (s_n < TEXT_CHAT_LETTERS && (c = text_chat_next(&p)) != 0)
        type_in(c);
#endif
}

static void say(const char *en)
{
    s_note = en;
    s_note_until = ImGui::GetTime() + 2.5;
    gp_sound(GP_CUE_CANT);
}

/* The keyboard's keys (never the pad's: "Not usable with controller"). false = the box closes. Esc is the overlay's own
 * close (drain_events). */
static bool keys(void)
{
    ImGuiIO &io = ImGui::GetIO();
    bool room = true;
    for (int i = 0; i < io.InputQueueCharacters.Size; i++)
        room = type_in((uint32_t)io.InputQueueCharacters[i]) && room;
    if (io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_V, false))
        paste();
    if (!room)
        gp_sound(GP_CUE_CANT);
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && s_at > 0)
        s_at--;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && s_at < s_n)
        s_at++;
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false))
        s_at = 0;
    if (ImGui::IsKeyPressed(ImGuiKey_End, false))
        s_at = s_n;
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && s_at > 0) {
        memmove(s_text + s_at - 1, s_text + s_at, sizeof s_text[0] * (size_t)(s_n - s_at));
        s_at--;
        s_n--;
    } else if (ImGui::IsKeyPressed(ImGuiKey_Delete) && s_at < s_n) {
        memmove(s_text + s_at, s_text + s_at + 1, sizeof s_text[0] * (size_t)(s_n - s_at - 1));
        s_n--;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) && text_chat_teams()) {
        s_team = !s_team;
        gp_sound(GP_CUE_MOVE);
    }
    if (!ImGui::IsKeyPressed(ImGuiKey_Enter, false) || io.KeyAlt)      /* Alt+Enter is full screen */
        return true;
    std::string s;
    for (int i = 0; i < s_n; i++)
        put_utf8(&s, s_text[i]);
    switch (text_chat_send(s.c_str(), s_team && text_chat_teams())) {
    case TEXT_CHAT_TOO_FAST:
        say(N_("Slow down"));
        return true;
    case TEXT_CHAT_NOT_HERE:
    case TEXT_CHAT_NO_TEAM:             /* the match ended this moment: look at who it goes to, press Enter again */
        gp_sound(GP_CUE_CANT);
        return true;
    default:                            /* sent, or nothing written */
        s_n = s_at = 0;
        return false;
    }
}

extern "C" int text_chat_box(void *dev, unsigned w, unsigned h)
{
    static TextChatLine l[TEXT_CHAT_OLD];
    static std::string kept;            /* the draft measured last, and its rows */
    static std::vector<std::string> row;
    if (InterlockedExchange(&s_cancel, 0))
        s_n = s_at = 0;                 /* the Esc of the last time */
    if (!text_chat_online() || !keys())
        return 0;
    if (!gp_hud_begin(dev, w, h))
        return 0;
    const Place p = place_of(w, h, true, false);
    const bool teams = text_chat_teams() != 0, team = s_team && teams;
    const std::string to = std::string(team ? gp_tr(N_("Team:")) : gp_tr(N_("All:"))) + " ";
    const GpText lab = style(GOLD, 1.0f), ink = style(WHITE, 1.0f), hint = style(PALE, 0.9f, HINT_SIZE);
    const float to_w = width_of(to, lab);

    /* The text being written; the caret is found again in the wrapped rows by the letters before it (a break swallows
     * the spaces it is made at). */
    std::string text;
    for (int i = 0; i < s_n; i++)
        put_utf8(&text, s_text[i]);
    {
        std::vector<char> shown(text.c_str(), text.c_str() + text.size() + 1);
        text_chat_hide_codes(shown.data());     /* streamer mode: a pasted room code (the same length) */
        text = shown.data();
    }
    char num[64];
    snprintf(num, sizeof num, "%u %u %.1f %.1f ", w, h, p.width, to_w);
    if (kept != num + text) {
        wrap(text, to_w, p.width - 6.0f, &row);
        kept = num + text;
    }
    size_t c_row = 0, c_byte = 0;
    {
        size_t before = 0, off = 0;
        for (int i = 0; i < s_at; i++) {
            std::string one;
            put_utf8(&one, s_text[i]);
            before += one.size();
        }
        for (size_t i = 0; i < row.size(); i++) {
            c_row = i;
            c_byte = before > off ? before - off : 0;
            if (c_byte > row[i].size())
                c_byte = row[i].size();
            size_t next = off + row[i].size();
            while (next < text.size() && text[next] == ' ' && i + 1 < row.size())
                next++;
            if (before < next || i + 1 == row.size())
                break;
            off = next;
        }
    }

    const int n = text_chat_lines(l, TEXT_CHAT_OLD, 0.0f);
    const float hint_y = p.bottom + 0.5f * PITCH, draft = p.bottom + PITCH * 1.15f;
    const float lines_at = draft + PITCH * (float)row.size() + 0.35f * PITCH;
    const int most = text_chat_online() == 2 ? ROWS_MATCH : ROWS_OPEN;
    const float tall = lines_up(l, n, p, lines_at, most, false, false, NULL);
    gp_backdrop_box(p.left - 6.0f, p.bottom, p.left + p.width + 6.0f, lines_at + tall, 30.0f, 0.85f);
    lines_up(l, n, p, lines_at, most, false, true, NULL);

    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    float x0, y0, x1, y1;
    gp_to_px(p.left - 6.0f, lines_at - 0.1f * PITCH, &x0, &y0);
    gp_to_px(p.left + p.width + 6.0f, draft - 0.05f * PITCH, &x1, &y1);
    if (dl) {
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(6, 14, 26, 200), 5.0f);
        dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(221, 187, 115, 150), 5.0f, 0, 1.5f);
    }
    for (size_t i = 0; i < row.size(); i++) {
        const float mid = draft + PITCH * ((float)(row.size() - i) - 0.5f);
        float x = p.left;
        if (!i)
            x += piece(x, mid, to.c_str(), lab);
        piece(x, mid, row[i].c_str(), ink);
        if (dl && i == c_row && fmod(ImGui::GetTime(), 1.0) < 0.6) {
            const float cx = x + width_of(row[i].substr(0, c_byte), ink) + 1.0f;
            gp_to_px(cx, mid + 0.42f * PITCH, &x0, &y0);
            gp_to_px(cx, mid - 0.42f * PITCH, &x1, &y1);
            dl->AddLine(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(255, 255, 255, 255), h >= 1080 ? 2.5f : 1.5f);
        }
    }
    if (s_note && ImGui::GetTime() < s_note_until)
        piece(p.left, hint_y, gp_tr(s_note), style(WARN, 1.0f, HINT_SIZE));
    else {
        const char *say_it = !teams ? gp_tr(N_("Enter: send   Esc: close")) : gp_tr(N_("Enter: send   Tab: All / Team   Esc: close"));
        GpText t = hint;
        const float sw = gp_text_width(say_it, &t);
        if (sw > p.width)
            t.size *= p.width / sw;     /* a longer language at 4:3 */
        piece(p.left, hint_y, say_it, t);
    }
    gp_hud_end();
    return 1;
}
