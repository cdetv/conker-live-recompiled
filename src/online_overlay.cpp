/* The lobby's room code line (to-do 66, slice 3; the user: "Once on the pre-game player list, room
 * code is displayed at top left of player list"; copy "via button"). Drawn by the overlay with the
 * game-style page kit (game_page_passive: the game's own font and gold) just above the roster's top
 * left corner while the roster is on screen (online_menus_lobby_code: the roster drawn in the last
 * 150 ms, no Mission Brief movie, a code). "Copy" beside it, after a key box ("LB" / "Ctrl+C" by the
 * last input; to-do 377): a click copies the code (so do LB and Back on the pad and Ctrl+C,
 * online_menus.c); it reads "Copied" for 2 s; dim, lit under the pointer. Overlay thread, inside the
 * ImGui frame, only while no menu of ours is up. */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imgui.h"

#include "game_page.h"
#include "menu_mouse.h"
#include "online_menus.h"
#include "room_code.h"
#include "ui_text.h"
#ifndef _WIN32
#include "game_window_posix.h"          /* the Join keypad's Ctrl+V (to-do 390) */
#endif

#include "auto_balance.h"
extern "C" unsigned net_xnet_host_port(void);   /* net_xnet.h is C without C++ guards */
extern "C" int prompt_set_pad_prompts(void);   /* prompt_set.c: the Button Prompts pick, else the device used last */

/* Page units (x right, y up, 0 the picture's middle): above the roster panel's top left plate. */
#define LINE_X     (-170.0f)            /* the panel's left plate (1280 x 720: x ~ 485 px) */
#define LINE_Y     (418.0f)             /* the strip above the panel (first try 432: letters cut) */
#define LINE_SIZE  22.0f
#define COPY_GAP   18.0f
#define JOIN_X     (-425.0f)            /* the Join page's panel is wider: its left plate (1280 x 720: ~228 px) */

static const float GOLD[3] = { 0.866f, 0.735f, 0.452f };   /* the board titles' (the kit's) */

struct LobbyLine {
    char code[ROOM_CODE_MAX_LEN];
    int copied;
    int what;                           /* ONLINE_LOBBY_* */
    int join;                           /* the Join page's reply code line (not the lobby's) */
    int host;                           /* this copy hosts (Paste Reply only then) */
    int reply;                          /* ONLINE_REPLY_*: the lobby's reply line */
    int pub;                            /* ONLINE_PUBLIC_*: a Public game's listing (to-do 367) */
    char pub_why[48];                   /* ... the lobby server's refusal word */
};

/* "Copy"'s and "Paste Reply"'s boxes in the picture's pixels as last drawn (the window thread's
 * click looks here). */
static volatile float s_box[4], s_pbox[4];
static volatile DWORD s_box_at, s_pbox_at;
static volatile LONG s_box_join;        /* the Copy box is the Join page's (the reply code) */

/* The router opened no port (ONLINE_LOBBY_CODE_CLOSED): a warning in the strip under the roster
 * panel's bottom plate, orange, shrunk to the panel's width when a language runs long. The code line
 * above stays: with the port forwarded by hand the code works. */
#define WARN_X      LINE_X
#define WARN_Y      (-402.0f)           /* under the bottom plate (its edge ~ -390; -386 touched it) */
#define WARN_SIZE   20.0f
#define WARN_WIDTH  860.0f              /* the bottom plate's width from LINE_X (920 ran past its end) */

static void draw_closed_warning(const GpText *base)
{
    char line[256];
    GpText t = *base;
    float wd;
    snprintf(line, sizeof line,
             gp_tr(N_("Your router did not open the port by itself: if friends can't join, forward UDP %u or use Tailscale")),
             net_xnet_host_port());
    t.size = WARN_SIZE;
    t.r = 1.0f; t.g = 0.58f; t.b = 0.30f;
    wd = gp_text_width(line, &t);
    if (wd > WARN_WIDTH)
        t.size *= WARN_WIDTH / wd;
    gp_text(WARN_X, WARN_Y, line, &t);
}

/* The host's reply line (to-do 66, the reply code): in the warning strip under the roster, in place of
 * the closed-port warning while it has something to say. */
static void draw_reply_line(const GpText *base, int reply)
{
    GpText t = *base;
    float wd;
    const char *line = reply == ONLINE_REPLY_CONNECTING ? gp_tr(N_("Reply code taken: connecting to the player..."))
                     : reply == ONLINE_REPLY_NO_ANSWER
                       ? gp_tr(N_("No answer to the reply code: ask for a new one, or use Tailscale"))
                     : reply == ONLINE_REPLY_OTHER_ROOM ? gp_tr(N_("That reply code is for another room"))
                     : reply == ONLINE_REPLY_OWN_CODE ? gp_tr(N_("That is your own room code"))
                     : gp_tr(N_("That is not a reply code"));
    t.size = WARN_SIZE;
    if (reply == ONLINE_REPLY_CONNECTING) {
        t.r = 0.92f; t.g = 0.92f; t.b = 0.92f;
    } else {
        t.r = 1.0f; t.g = 0.58f; t.b = 0.30f;
    }
    wd = gp_text_width(line, &t);
    if (wd > WARN_WIDTH)
        t.size *= WARN_WIDTH / wd;
    gp_text(WARN_X, WARN_Y, line, &t);
}

/* To-do 367: a Public game's listing on the Servers page, in the strip under the roster (one line lower when a
 * warning or the reply line is there). */
static void draw_public_line(const GpText *base, int pub, const char *why, int below)
{
    char line[256];
    GpText t = *base;
    float wd;
    const char *reason;
    t.size = WARN_SIZE;
    t.r = t.g = t.b = 0.92f;
    switch (pub) {
    case ONLINE_PUBLIC_LISTED:
        snprintf(line, sizeof line, "%s", gp_tr(N_("Listed on the Servers page")));
        break;
    case ONLINE_PUBLIC_ASKING:
        snprintf(line, sizeof line, "%s", gp_tr(N_("Getting on the Servers page...")));
        break;
    case ONLINE_PUBLIC_UNSUPPORTED:
        snprintf(line, sizeof line, "%s", gp_tr(N_("The server browser needs libcurl, which this PC doesn't have.")));
        break;
    case ONLINE_PUBLIC_REFUSED:
        reason = !strcmp(why, "version_not_accepted") ? gp_tr(N_("the list does not take this version yet"))
               : !strcmp(why, "code_not_yours") || !strcmp(why, "use_ipv4")
                 ? gp_tr(N_("the list could not check your address"))
               : !strcmp(why, "code_not_public") ? gp_tr(N_("your room code is not public"))
               : !strcmp(why, "list_full") ? gp_tr(N_("the list is full"))
               : !strncmp(why, "bad_", 4) || !strcmp(why, "code_listed") ? gp_tr(N_("the list refused the game"))
               : gp_tr(N_("no answer from the list"));
        snprintf(line, sizeof line, gp_tr(N_("Not on the Servers page: %s")), reason);
        t.r = 1.0f; t.g = 0.58f; t.b = 0.30f;
        break;
    default:
        return;
    }
    wd = gp_text_width(line, &t);
    if (wd > WARN_WIDTH)
        t.size *= WARN_WIDTH / wd;
    gp_text(WARN_X, WARN_Y - (below ? 28.0f : 0.0f), line, &t);
}

/* To-do 377 (the user 2026-12-05 night): "make it so that the copy button is dimmer, and when you mouse over
 * the copy button it lights up"; Paste Reply the same ("matches the same mouse over light up"). LB copies
 * too, "represented with a box ... surrounding the letters "LB"": the prompts' key box before Copy, "LB"
 * after the pad was used last, else "Ctrl+C" (Claude's default, accepted). */
#define DIM_RGB    0.56f                /* a button's word, the pointer elsewhere */
#define HINT_GAP   16.0f                /* page units between the key box and its word */
#define KEYCAP_DY  1.0f                 /* the key box's middle below the line's y (the letters' middle: seen) */
static const float LIT_RGB[3] = { 1.0f, 0.96f, 0.84f };    /* lit: warm white, as the menus' hovered words */
static float s_copy_lit, s_paste_lit;   /* overlay thread: each button's light, eased 0..1 */
static int s_spots = -1;                /* RECOMP_MENU_SPOTS=1: the buttons' click boxes outlined */

/* The menus' pointer over a button's box as drawn last (px). */
static bool pointer_in(volatile float *b, DWORD at)
{
    float x, y;
    return at && GetTickCount() - at <= 200u && menu_mouse_pointer(&x, &y) && x >= b[0] && x <= b[2]
           && y >= b[1] && y <= b[3];
}

static float ease_to(float v, float to)
{
    float k = ImGui::GetIO().DeltaTime * 12.0f;
    if (k > 1.0f)
        k = 1.0f;
    v += (to - v) * k;
    return fabsf(v - to) < 0.01f ? to : v;
}

/* A button right after x (page units) on the code line: the key box `hint` (NULL none), then its word, dim
 * or lit (0..1); its click box in pixels into box[4] (both together); its width. */
static float draw_button(float x, const char *word, const char *hint, float lit, GpText *t, volatile float *box)
{
    float px0, py0, px1, py1, hw = 0.0f, cw = gp_text_width(word, t);
    if (hint) {
        hw = gp_keycap(hint, 0.0f, 0.0f, 1.0f, 0);
        gp_keycap(hint, x + 0.5f * hw, LINE_Y - KEYCAP_DY, t->a, 1);
        hw += HINT_GAP;
    }
    gp_to_px(x - 6.0f, LINE_Y + 4.0f, &px0, &py0);
    gp_to_px(x + hw + cw + 6.0f, LINE_Y - LINE_SIZE * 1.5f, &px1, &py1);
    box[0] = px0; box[1] = py0; box[2] = px1; box[3] = py1;
    t->r = DIM_RGB + (LIT_RGB[0] - DIM_RGB) * lit;
    t->g = DIM_RGB + (LIT_RGB[1] - DIM_RGB) * lit;
    t->b = DIM_RGB + (LIT_RGB[2] - DIM_RGB) * lit;
    gp_text(x + hw, LINE_Y, word, t);
    if (s_spots > 0)
        ImGui::GetForegroundDrawList()->AddRect(ImVec2(px0, py0), ImVec2(px1, py1),
                                                lit > 0.5f ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 160, 0, 255),
                                                0.0f, 0, 2.0f);
    return hw + cw;
}

/* The copy hint's key: the pad's LB with a controller's prompts (picked, or the pad used last), else Ctrl+C. */
static const char *copy_hint(void)
{
    return prompt_set_pad_prompts() ? "LB" : gp_tr(N_("Ctrl+C"));
}

/* Paste Reply's key (to-do 401): the pad's RB with a controller's prompts, else Ctrl+V. */
static const char *paste_hint(void)
{
    return prompt_set_pad_prompts() ? "RB" : gp_tr(N_("Ctrl+V"));
}

/* To-do 434: this machine's player was moved in the lobby, a line over the room code's for a few seconds. */
static int draw_balance_note(void *user, unsigned w, unsigned h)
{
    GpText t = {};
    (void)user;
    (void)w;
    (void)h;
    t.font = GP_FONT_PAGE;
    t.size = LINE_SIZE;
    t.r = GOLD[0]; t.g = GOLD[1]; t.b = GOLD[2]; t.a = 1.0f;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_CENTRE;
    gp_text(0.4f * LINE_SIZE, 395.0f, auto_balance_lobby_note() == 1 ? gp_tr(N_("Auto Balance: you are on the Tediz now"))
                                                                   : gp_tr(N_("Auto Balance: you are on the SHC now")), &t);
    return 1;
}

static int draw_line(void *user, unsigned w, unsigned h)
{
    const LobbyLine *l = (const LobbyLine *)user;
    char line[96];
    GpText t = {};
    float wd, x1;
    (void)w;
    (void)h;
    if (s_spots < 0) {
        const char *e = getenv("RECOMP_MENU_SPOTS");
        s_spots = e && *e == '1';
    }
    t.font = GP_FONT_PAGE;
    t.size = LINE_SIZE;
    t.r = GOLD[0]; t.g = GOLD[1]; t.b = GOLD[2]; t.a = 1.0f;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_LEFT;
    /* each button lights while the pointer is over it (its box as drawn last frame) */
    s_copy_lit = ease_to(s_copy_lit, pointer_in(s_box, s_box_at) ? 1.0f : 0.0f);
    s_paste_lit = ease_to(s_paste_lit, pointer_in(s_pbox, s_pbox_at) ? 1.0f : 0.0f);
    if (l->join) {
        /* The Join page: the joiner's reply code, "Copy" beside it (the plan: the room code line's
         * place in the lobby); the page's own title says to send it to the host. */
        snprintf(line, sizeof line, "%s: %s", gp_tr(N_("Reply code")), l->code);
        wd = gp_text(JOIN_X, LINE_Y, line, &t);
        draw_button(JOIN_X + wd + COPY_GAP, l->copied ? gp_tr(N_("Copied")) : gp_tr(N_("Copy")), copy_hint(),
                    s_copy_lit, &t, s_box);
        InterlockedExchange(&s_box_join, 1);
        s_box_at = GetTickCount();
        s_pbox_at = 0;
        return 1;
    }
    if (l->reply != ONLINE_REPLY_NONE)
        draw_reply_line(&t, l->reply);
    else if (l->what == ONLINE_LOBBY_CODE_CLOSED)
        draw_closed_warning(&t);
    draw_public_line(&t, l->pub, l->pub_why,
                     l->reply != ONLINE_REPLY_NONE || l->what == ONLINE_LOBBY_CODE_CLOSED);
    if (l->what != ONLINE_LOBBY_CODE && l->what != ONLINE_LOBBY_CODE_CLOSED) {
        /* A host with no code yet says why (no Copy). */
        const char *why = l->what == ONLINE_LOBBY_ASKING ? gp_tr(N_("Getting the room code..."))
                        : l->what == ONLINE_LOBBY_CGNAT
                          ? gp_tr(N_("No room code: this connection cannot host online (try Tailscale or ZeroTier)"))
                          : gp_tr(N_("No room code: the router gave no outside address"));
        gp_text(LINE_X, LINE_Y, why, &t);
        s_box_at = 0;
        s_pbox_at = 0;                  /* (no orange warning here: no Paste Reply, to-do 377) */
        return 1;
    }
    snprintf(line, sizeof line, "%s: %s", gp_tr(N_("Room code")), l->code);
    wd = gp_text(LINE_X, LINE_Y, line, &t);

    /* "Copy" with its key box, dim, lit under the pointer ("Copied" for 2 s): a click on it copies
     * (online_overlay_click); "Paste Reply" right of it takes a joiner's reply code from the clipboard
     * (as Ctrl+V does): only the host's, and only while the orange "router did not open the port"
     * warning is up (to-do 377, Claude's suggestion, accepted: a reply code is needed only then). */
    x1 = LINE_X + wd + COPY_GAP;
    x1 += draw_button(x1, l->copied ? gp_tr(N_("Copied")) : gp_tr(N_("Copy")), copy_hint(), s_copy_lit, &t, s_box)
          + COPY_GAP * 1.5f;
    InterlockedExchange(&s_box_join, 0);
    s_box_at = GetTickCount();
    if (l->host && l->what == ONLINE_LOBBY_CODE_CLOSED) {
        draw_button(x1, gp_tr(N_("Paste Reply")), paste_hint(), s_paste_lit, &t, s_pbox);
        s_pbox_at = GetTickCount();
    } else {
        s_pbox_at = 0;
    }
    return 1;
}

static int in_box(volatile float *b, DWORD at, int x, int y)
{
    return GetTickCount() - at <= 200u && (float)x >= b[0] && (float)x <= b[2] && (float)y >= b[1]
           && (float)y <= b[3];
}

/* The window thread (overlay.cpp's message hook, a left click at the picture's pixels): 1 = it was
 * on "Copy" or "Paste Reply" while the line is up (done; the game gets no click). */
extern "C" int online_overlay_click(int x, int y)
{
    if (in_box(s_box, s_box_at, x, y)) {
        if (s_box_join)
            online_menus_join_reply_copy("click");
        else
            online_menus_lobby_copy("click");
        return 1;
    }
    if (in_box(s_pbox, s_pbox_at, x, y)) {
        online_menus_reply_paste("click");
        return 1;
    }
    return 0;
}

/* ---- the keypad page (the Join page's X, "Enter Code") ------------------------------------------
 * The user (2026-12-02, after trying the game's keyboard): only numbers, dashes and a period, in a
 * standard phone layout with . where * is and - where # is; the bumpers move the cursor, X is
 * Backspace. Then (the user, the same day): a ':' key left of the Join key, and Paste beside the
 * field as a picture (a clipboard) instead of the word. Claude's additions: the Join key, Y pastes,
 * Start joins, B goes back; the PC's keys type (digits . - :, Backspace, Delete, Left / Right / Home
 * / End move the cursor, Enter joins, Esc goes back, Ctrl+V pastes); the mouse clicks keys. A
 * game-style page (game_page_open): while it is up the pad and keys are its own, so nothing reaches
 * the Join page beneath. */

#define KP_MAX      25                  /* dddd-dddd-dddd-dddd-ddddd, or 255.255.255.255:65535 */
#define KP_KEYS     15                  /* 0-11 the pad (row x 3 + column), 12 ':', 13 Join, 14 Paste */
#define KP_COL_X    170.0f              /* page units between the columns' centres */
#define KP_KEY_W    150.0f
#define KP_KEY_H    80.0f
#define KP_ROW0     150.0f              /* the top of the first row */
#define KP_ROW_DY   96.0f
#define KP_QUIET    0.2                 /* s: no input just after it opens (the X that opened it) */
#define KP_FIELD_X0 (-330.0f)            /* the field (page units), Paste right of it */
#define KP_FIELD_X1 235.0f
#define KP_FIELD_Y0 300.0f
#define KP_FIELD_Y1 225.0f
#define KP_PASTE_X0 255.0f
#define KP_PASTE_X1 330.0f

static const char k_pad[12] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', '.', '0', '-' };

static struct {
    char text[KP_MAX + 1];
    int len, cur;                       /* the text's length, the cursor (0..len) */
    int sel;                            /* the highlighted key */
    double opened;                      /* ImGui time of its first frame; 0 = not yet */
    int pad_last;                       /* to-do 481: the prompts show the pad's (1) or the keys' (gp_input_kind) */
} s_kp;
static volatile LONG s_kp_up;
static SRWLOCK s_kp_lock = SRWLOCK_INIT;   /* the console's typing (another thread) */
static char s_kp_typed[64];
static volatile LONG s_kp_join;

static void kp_insert(char c)
{
    if (s_kp.len >= KP_MAX || !online_menus_code_char((unsigned char)c))
        return;
    memmove(s_kp.text + s_kp.cur + 1, s_kp.text + s_kp.cur, (size_t)(s_kp.len - s_kp.cur + 1));
    s_kp.text[s_kp.cur++] = c;
    s_kp.len++;
}

static void kp_backspace(void)
{
    if (s_kp.cur <= 0)
        return;
    memmove(s_kp.text + s_kp.cur - 1, s_kp.text + s_kp.cur, (size_t)(s_kp.len - s_kp.cur + 1));
    s_kp.cur--;
    s_kp.len--;
}

static void kp_delete(void)
{
    if (s_kp.cur >= s_kp.len)
        return;
    memmove(s_kp.text + s_kp.cur, s_kp.text + s_kp.cur + 1, (size_t)(s_kp.len - s_kp.cur));
    s_kp.len--;
}

static void kp_paste(void)
{
#ifdef _WIN32
    HANDLE h;
    const wchar_t *w;
    int n = 0;
    if (!OpenClipboard(NULL))
        return;
    h = GetClipboardData(CF_UNICODETEXT);
    w = h ? (const wchar_t *)GlobalLock(h) : NULL;
    for (; w && *w; w++)
        if (*w < 0x80 && online_menus_code_char((unsigned)*w) && s_kp.len < KP_MAX) {
            kp_insert((char)*w);
            n++;
        }
    if (h && w)
        GlobalUnlock(h);
    CloseClipboard();
#else
    /* Linux (to-do 390): the toolkit window's clipboard, UTF-8; the same characters taken */
    char buf[256];
    const char *w;
    int n = 0;
    if (!xbox_FramebufferWindowHandle())
        return;
    xbox_FramebufferWindowGetClipboard(buf, sizeof buf);
    for (w = buf; *w; w++)
        if ((unsigned char)*w < 0x80 && online_menus_code_char((unsigned char)*w) && s_kp.len < KP_MAX) {
            kp_insert(*w);
            n++;
        }
#endif
    fprintf(stderr, "[ONLINE] keypad: pasted %d character(s)\n", n);
}

/* The key's box (page units): x0, y0 (top), x1, y1. */
static void kp_box(int k, float *b)
{
    float cx, w = KP_KEY_W;
    float top = KP_ROW0 - KP_ROW_DY * (float)(k < 12 ? k / 3 : 4);
    if (k == 14) {                      /* Paste: beside the field, as tall as it */
        b[0] = KP_PASTE_X0;
        b[1] = KP_FIELD_Y0;
        b[2] = KP_PASTE_X1;
        b[3] = KP_FIELD_Y1;
        return;
    }
    if (k < 12)
        cx = KP_COL_X * (float)(k % 3 - 1);
    else if (k == 12)                   /* ':' under '.' */
        cx = -KP_COL_X;
    else {
        cx = KP_COL_X * 0.5f;           /* Join: the two right columns */
        w = KP_KEY_W + KP_COL_X;
    }
    b[0] = cx - 0.5f * w;
    b[1] = top;
    b[2] = cx + 0.5f * w;
    b[3] = top - KP_KEY_H;
}

static ImU32 kp_rgba(float r, float g, float b, float a)
{
    return IM_COL32((int)(r * 255.0f), (int)(g * 255.0f), (int)(b * 255.0f), (int)(a * 255.0f));
}

/* The highlight's moves on the pad (the d-pad). Rows: 0 Paste (beside the field, over the right
 * column), 1-4 the grid, 5 ':' and Join. */
static int kp_move(int sel, int dx, int dy)
{
    int row = sel == 14 ? 0 : sel < 12 ? sel / 3 + 1 : 5;
    int col = sel < 12 ? sel % 3 : sel == 12 ? 0 : sel == 13 ? 1 : 2;
    if (dy) {
        row = (row + dy + 6) % 6;
        if (row == 0)
            return 14;
        if (row == 5)
            return col == 0 ? 12 : 13;
        return (row - 1) * 3 + col;
    }
    if (row == 0)
        return 14;
    if (row == 5)
        return sel == 12 ? 13 : 12;
    return (row - 1) * 3 + (col + dx + 3) % 3;
}

static int kp_join(void)
{
    s_kp.text[s_kp.len] = 0;
    fprintf(stderr, "[ONLINE] keypad: Join (%d character(s))\n", s_kp.len);
    online_menus_code_entered(s_kp.text);
    gp_sound(GP_CUE_CHOOSE);
    return 0;                           /* the page closes */
}

/* A key pressed (A, a click): 1 = the page stays. */
static int kp_press(int k)
{
    if (k < 12) {
        kp_insert(k_pad[k]);
        gp_sound(GP_CUE_SELECT);
        return 1;
    }
    if (k == 12) {
        kp_insert(':');
        gp_sound(GP_CUE_SELECT);
        return 1;
    }
    if (k == 14) {
        kp_paste();
        gp_sound(GP_CUE_SELECT);
        return 1;
    }
    return kp_join();
}

static bool kp_key(ImGuiKey k, bool repeat = false)
{
    return ImGui::IsKeyPressed(k, repeat);
}

static int kp_page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    ImGuiIO &io = ImGui::GetIO();
    const double now = ImGui::GetTime();
    if (s_kp.opened == 0.0)
        s_kp.opened = now;
    const bool live = now - s_kp.opened >= KP_QUIET;

    /* The console's `type` / `type enter` (tests). */
    {
        char typed[64];
        AcquireSRWLockExclusive(&s_kp_lock);
        memcpy(typed, s_kp_typed, sizeof typed);
        s_kp_typed[0] = 0;
        ReleaseSRWLockExclusive(&s_kp_lock);
        for (const char *c = typed; *c; c++)
            kp_insert(*c);
    }
    if (InterlockedExchange(&s_kp_join, 0)) {
        InterlockedExchange(&s_kp_up, 0);
        return kp_join();
    }

    /* To-do 481: the prompts follow the pad or the keys, as a list's do; the keypad's own keys (typing, Delete,
     * Home / End, Ctrl+V) and LB / RB count too. */
    gp_input_kind(&s_kp.pad_last);
    if (io.InputQueueCharacters.Size > 0 || kp_key(ImGuiKey_Delete) || kp_key(ImGuiKey_Home) || kp_key(ImGuiKey_End)
        || (io.KeyCtrl && kp_key(ImGuiKey_V)))
        s_kp.pad_last = 0;

    /* Input. */
    if (live) {
        int dx = 0, dy = 0;
        if (kp_key(ImGuiKey_GamepadDpadLeft, true)) dx = -1;
        if (kp_key(ImGuiKey_GamepadDpadRight, true)) dx = 1;
        if (kp_key(ImGuiKey_GamepadDpadUp, true) || kp_key(ImGuiKey_UpArrow, true)) dy = -1;
        if (kp_key(ImGuiKey_GamepadDpadDown, true) || kp_key(ImGuiKey_DownArrow, true)) dy = 1;
        if (dx || dy) {
            s_kp.sel = kp_move(s_kp.sel, dx, dy);
            gp_sound(GP_CUE_MOVE);
        }
        if (kp_key(ImGuiKey_GamepadL1, true) || kp_key(ImGuiKey_LeftArrow, true)) {
            if (s_kp.cur > 0) s_kp.cur--;
        }
        if (kp_key(ImGuiKey_GamepadR1, true) || kp_key(ImGuiKey_RightArrow, true)) {
            if (s_kp.cur < s_kp.len) s_kp.cur++;
        }
        if (kp_key(ImGuiKey_Home)) s_kp.cur = 0;
        if (kp_key(ImGuiKey_End)) s_kp.cur = s_kp.len;
        if (kp_key(ImGuiKey_GamepadFaceLeft, true) || kp_key(ImGuiKey_Backspace, true))
            kp_backspace();
        if (kp_key(ImGuiKey_Delete, true))
            kp_delete();
        if (kp_key(ImGuiKey_GamepadFaceUp) || (io.KeyCtrl && kp_key(ImGuiKey_V)))
            kp_paste();
        for (int i = 0; i < io.InputQueueCharacters.Size; i++) {
            const ImWchar c = io.InputQueueCharacters[i];
            if (c < 0x80 && !io.KeyCtrl)
                kp_insert((char)c);
        }
        if (kp_key(ImGuiKey_GamepadStart) || kp_key(ImGuiKey_Enter) || kp_key(ImGuiKey_KeypadEnter)) {
            InterlockedExchange(&s_kp_up, 0);
            return kp_join();
        }
        if (kp_key(ImGuiKey_GamepadFaceRight) || kp_key(ImGuiKey_Escape)) {
            gp_sound(GP_CUE_BACK);
            fprintf(stderr, "[ONLINE] keypad: back\n");
            InterlockedExchange(&s_kp_up, 0);
            return 0;
        }
        if (kp_key(ImGuiKey_GamepadFaceDown) && !kp_press(s_kp.sel)) {
            InterlockedExchange(&s_kp_up, 0);
            return 0;
        }
    }

    /* The page: a dark panel over the Join page (its own title would show through the kit's
     * soft backdrop: first look 2026-12-02), the title, the field, the keys, the prompts. */
    gp_backdrop_rect(500.0f, 500.0f, 1.0f);
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    {
        float q0x, q0y, q1x, q1y;
        gp_to_px(-470.0f, 440.0f, &q0x, &q0y);
        gp_to_px(470.0f, -420.0f, &q1x, &q1y);
        dl->AddRectFilled(ImVec2(q0x, q0y), ImVec2(q1x, q1y), kp_rgba(0.02f, 0.04f, 0.08f, 0.94f), 14.0f);
        dl->AddRect(ImVec2(q0x, q0y), ImVec2(q1x, q1y), kp_rgba(GOLD[0], GOLD[1], GOLD[2], 0.55f), 14.0f, 0,
                    2.0f);
    }
    GpText t = {};
    t.font = GP_FONT_TITLE;
    t.size = 34.0f;
    t.r = GOLD[0]; t.g = GOLD[1]; t.b = GOLD[2]; t.a = 1.0f;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_CENTRE;
    gp_text(0.0f, 380.0f, gp_tr(N_("Room code or address")), &t);

    /* The field and its cursor. */
    float f0x, f0y, f1x, f1y;
    gp_to_px(KP_FIELD_X0, KP_FIELD_Y0, &f0x, &f0y);
    gp_to_px(KP_FIELD_X1, KP_FIELD_Y1, &f1x, &f1y);
    dl->AddRectFilled(ImVec2(f0x, f0y), ImVec2(f1x, f1y), kp_rgba(0.02f, 0.05f, 0.10f, 0.85f), 6.0f);
    dl->AddRect(ImVec2(f0x, f0y), ImVec2(f1x, f1y), kp_rgba(GOLD[0], GOLD[1], GOLD[2], 0.8f), 6.0f, 0, 2.0f);
    GpText ft = t;
    ft.font = GP_FONT_TEXT;
    ft.size = 36.0f;
    ft.r = ft.g = ft.b = 0.95f;
    ft.align = GP_ALIGN_LEFT;
    s_kp.text[s_kp.len] = 0;
    /* To-do 486: streamer mode shows the typed or pasted code as stars (the cursor placed in them). */
    char shown[KP_MAX + 1];
    if (online_menus_streamer())
        online_menus_hide_code(s_kp.text, shown, sizeof shown);
    else
        memcpy(shown, s_kp.text, sizeof shown);
    /* (the kit draws a line's letters a little below y: 264 centres them in the field; and it
     * starts them 0.8 x size left of x, its pen offset, as gp_prompts brings back: seen live) */
    const float pen = 0.8f * ft.size;
    gp_text(-310.0f + pen, 264.0f, shown, &ft);
    {
        char pre[KP_MAX + 1];
        memcpy(pre, shown, (size_t)s_kp.cur);
        pre[s_kp.cur] = 0;
        const float cx = -310.0f + (s_kp.cur ? gp_text_width(pre, &ft) : 0.0f) + 2.0f;
        float c0x, c0y, c1x, c1y;
        gp_to_px(cx, 284.0f, &c0x, &c0y);
        gp_to_px(cx, 240.0f, &c1x, &c1y);
        if (fmod(now - s_kp.opened, 1.0) < 0.6)
            dl->AddLine(ImVec2(c0x, c0y), ImVec2(c1x, c1y), kp_rgba(GOLD[0], GOLD[1], GOLD[2], 1.0f), 3.0f);
    }

    /* The keys; the mouse highlights and clicks them. */
    const ImVec2 m = io.MousePos;
    for (int k = 0; k < KP_KEYS; k++) {
        float b[4], p0x, p0y, p1x, p1y;
        kp_box(k, b);
        gp_to_px(b[0], b[1], &p0x, &p0y);
        gp_to_px(b[2], b[3], &p1x, &p1y);
        const bool over = m.x >= p0x && m.x <= p1x && m.y >= p0y && m.y <= p1y;
        if (live && over && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) && s_kp.sel != k) {
            s_kp.sel = k;
            gp_sound(GP_CUE_MOVE);
        }
        if (live && over && ImGui::IsMouseClicked(0)) {
            s_kp.sel = k;
            if (!kp_press(k)) {
                InterlockedExchange(&s_kp_up, 0);
                return 0;
            }
        }
        const bool lit = s_kp.sel == k;
        dl->AddRectFilled(ImVec2(p0x, p0y), ImVec2(p1x, p1y),
                          lit ? kp_rgba(0.16f, 0.32f, 0.48f, 0.95f) : kp_rgba(0.04f, 0.10f, 0.18f, 0.85f), 8.0f);
        dl->AddRect(ImVec2(p0x, p0y), ImVec2(p1x, p1y),
                    lit ? kp_rgba(1.0f, 0.86f, 0.45f, 1.0f) : kp_rgba(0.35f, 0.65f, 0.85f, 0.7f), 8.0f, 0,
                    lit ? 3.0f : 1.5f);
        if (k == 14) {                  /* Paste: a clipboard, drawn */
            const ImU32 c = lit ? kp_rgba(1.0f, 0.86f, 0.45f, 1.0f) : kp_rgba(0.80f, 0.88f, 0.95f, 1.0f);
            const float s = (p1y - p0y) / 75.0f, mx = 0.5f * (p0x + p1x), my = 0.5f * (p0y + p1y);
            const ImVec2 b0(mx - 15.0f * s, my - 20.0f * s), b1(mx + 15.0f * s, my + 22.0f * s);
            dl->AddRect(b0, b1, c, 3.0f * s, 0, 2.5f * s);                       /* the board */
            dl->AddRectFilled(ImVec2(mx - 7.0f * s, my - 25.0f * s), ImVec2(mx + 7.0f * s, my - 15.0f * s),
                              c, 2.0f * s);                                         /* its clip */
            for (int i = 0; i < 3; i++)                                             /* the text on it */
                dl->AddLine(ImVec2(mx - 8.0f * s, my - 4.0f * s + 9.0f * s * (float)i),
                            ImVec2(mx + (i == 2 ? 2.0f : 8.0f) * s, my - 4.0f * s + 9.0f * s * (float)i), c,
                            2.0f * s);
            continue;
        }
        GpText kt = t;
        kt.size = k <= 12 ? 44.0f : 30.0f;
        if (!lit) {
            kt.r = 0.80f; kt.g = 0.88f; kt.b = 0.95f;
        }
        char label[48];
        if (k <= 12) {
            label[0] = k < 12 ? k_pad[k] : ':';
            label[1] = 0;
        } else {
            snprintf(label, sizeof label, "%s", gp_tr(N_("Join")));
        }
        gp_text(0.5f * (b[0] + b[2]), b[1] - 38.0f, label, &kt);    /* centred in the key (live) */
    }

    /* (no "A Type": the keys say it, and with the PC's keys last used the kit names A "Enter",
     * which joins here). To-do 481: the keypad's own buttons and keys, not the menus' (LB / RB move the cursor, not
     * LT / RT; the keys: Backspace, Ctrl+V, the arrows, not X, Y, PgUp PgDn); key names as the kit's ("Enter",
     * "Esc": English, Ctrl+V as each language writes it). */
    static const int buttons[4] = { GP_BTN_X, GP_BTN_Y, GP_BTN_BUMPERS, GP_BTN_B };
    const char *words[4] = { gp_tr(N_("Backspace")), gp_tr(N_("Paste")), gp_tr(N_("Move cursor")),
                             gp_tr(N_("Back")) };
    const char *keys[4] = { "Backspace", gp_tr(N_("Ctrl+V")), NULL, NULL };
    gp_prompts_keys(keys, 4);
    gp_prompts_fit(880.0f);             /* inside the panel (-470..470): German, French and Italian ran past it */
    gp_prompts(buttons, words, 4);
    return 1;
}

extern "C" int online_keypad_open(void)
{
    memset(&s_kp, 0, sizeof s_kp);
    s_kp.pad_last = -1;                 /* to-do 481: the overlay's last input decides at first */
    AcquireSRWLockExclusive(&s_kp_lock);
    s_kp_typed[0] = 0;
    ReleaseSRWLockExclusive(&s_kp_lock);
    InterlockedExchange(&s_kp_join, 0);
    if (!game_page_open(kp_page, NULL, "room code keypad"))
        return 0;
    InterlockedExchange(&s_kp_up, 1);
    fprintf(stderr, "[ONLINE] keypad up\n");
    return 1;
}

extern "C" int online_keypad_up(void)
{
    if (s_kp_up && !game_page_up())
        InterlockedExchange(&s_kp_up, 0);   /* closed another way (F2, a load) */
    return s_kp_up != 0;
}

extern "C" int online_keypad_type(const char *text)
{
    int n = 0;
    AcquireSRWLockExclusive(&s_kp_lock);
    size_t len = strlen(s_kp_typed);
    for (; text && *text && len + 1 < sizeof s_kp_typed; text++)
        if (online_menus_code_char((unsigned char)*text)) {
            s_kp_typed[len++] = *text;
            n++;
        }
    s_kp_typed[len] = 0;
    ReleaseSRWLockExclusive(&s_kp_lock);
    return n;
}

extern "C" int online_keypad_enter(void)
{
    InterlockedExchange(&s_kp_join, 1);
    return 1;
}

extern "C" int online_overlay_wanted(void)
{
    char code[ROOM_CODE_MAX_LEN];
    return auto_balance_lobby_note() >= 0 || online_menus_lobby_code(code, sizeof code, NULL) != ONLINE_LOBBY_NONE
           || online_menus_join_reply(code, sizeof code, NULL);
}

extern "C" void online_overlay_frame(void *dev, unsigned w, unsigned h)
{
    LobbyLine l;
    if (auto_balance_lobby_note() >= 0)
        game_page_passive(dev, w, h, draw_balance_note, NULL);
    l.copied = 0;
    l.join = 0;
    l.host = online_menus_hosting();
    l.reply = ONLINE_REPLY_NONE;
    l.pub = ONLINE_PUBLIC_NONE;
    l.pub_why[0] = 0;
    l.what = online_menus_lobby_code(l.code, sizeof l.code, &l.copied);
    if (l.what == ONLINE_LOBBY_NONE) {
        if (!online_menus_join_reply(l.code, sizeof l.code, &l.copied))
            return;
        l.join = 1;
    } else {
        l.reply = online_menus_lobby_reply();
        l.pub = online_menus_public_status(l.pub_why, sizeof l.pub_why);
    }
    if (online_menus_streamer())        /* to-do 486: shown as stars; Copy / Paste Reply take the real one */
        online_menus_hide_code(l.code, l.code, sizeof l.code);
    game_page_passive(dev, w, h, draw_line, &l);
}
