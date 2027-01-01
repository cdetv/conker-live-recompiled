/* The server browser's pages (to-do 367; the user's design 2026-12-05, approved: "When creating a server, there
 * should be a "Name" field, "Password" field and a "Public" checkbox ... They are used to set your server name,
 * and password if desired. Above the current Join/Host buttons, there should be a "Servers" browser that brings
 * you to the server browser. This list all of the publicly listed servers. It shows their Name, Map, Game Mode,
 * Player Count, a Bots field that is either marked if bots are enabled or empty if no bots are enabled, and a
 * Pass. field that has a checkbox if the server has a password on it. At the top right of the server list, it
 * should have a count of the total active players"; Name and Password greyed out until Public is ticked).
 *
 * Game-style pages (game_page.h): while one is up the pad, keys and mouse are its own. The Servers page lists
 * what lobby_client.c fetched (every `refresh` s while open, Y / R asks again); A (or a click) on a row asks the
 * lobby for that game's room code, with a password box first when Pass. is ticked, and hands both to the Online
 * menu's Join (online_menus_go_join): the game then joins as with a typed room code underneath, the page still up
 * ("Joining ..."), and the host's game checks the password. A refusal (a wrong password: the user 2026-12-05, "it
 * shows a wrong password pop up with an "Ok" button to close it, and it returns you to the server browser") is a
 * pop-up with OK on the page, the game put back on the Online menu; a join under way closes the page; no answer
 * from the host in 3 s closes it too (the Join page's reply code is the way on then). Configure Game's Server part
 * (online_menus.c, to-do 367 round 3; the Host Game page of the first build went, the user 2026-12-13) opens the
 * Server Name keyboard (letters the lobby takes; saved as server_name) and the Password keyboard (this run only,
 * never written to disk or sent anywhere) here. Overlay thread, inside the ImGui frame. */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imgui.h"

#include "game_modes.h"             /* gm_set_name (to-do 438) */
#include "game_page.h"
#include "lobby_client.h"
#include "net_ping.h"
#include "online_menus.h"
#include "options.h"
#include "server_browser.h"
#include "settings.h"
#include "ui_text.h"

static const float GOLD[3] = { 0.866f, 0.735f, 0.452f };   /* the board titles' (the kit's) */
static const float DIM[3] = { 0.80f, 0.88f, 0.95f };

static ImU32 rgba(float r, float g, float b, float a)
{
    return IM_COL32((int)(r * 255.0f), (int)(g * 255.0f), (int)(b * 255.0f), (int)(a * 255.0f));
}

/* Darker than the kit's backdrop alone: the Online menu's own words showed through it (first look 2026-12-05). */
static void veil(void)
{
    const ImVec2 sz = ImGui::GetIO().DisplaySize;
    ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), sz, IM_COL32(0, 0, 0, 120));
}

static void rect_px(float x0, float y0, float x1, float y1, ImVec2 *a, ImVec2 *b)
{
    gp_to_px(x0, y0, &a->x, &a->y);
    gp_to_px(x1, y1, &b->x, &b->y);
}

/* A tick (page units: its centre, half its size). */
static void draw_tick(float cx, float cy, float s, ImU32 c)
{
    ImVec2 p[3];
    gp_to_px(cx - 0.9f * s, cy + 0.05f * s, &p[0].x, &p[0].y);
    gp_to_px(cx - 0.3f * s, cy - 0.6f * s, &p[1].x, &p[1].y);
    gp_to_px(cx + 0.9f * s, cy + 0.8f * s, &p[2].x, &p[2].y);
    const float w = fabsf(p[2].x - p[0].x) * 0.16f;
    ImGui::GetForegroundDrawList()->AddPolyline(p, 3, c, 0, w < 2.0f ? 2.0f : w);
}

/* A line that shrinks to `maxw` (page units) when it would run longer: to 70 % of its size at most, then cut with
 * "..." (round 4: a long server name shrank to a few pixels in the first shots). */
static float s_fit_least = 0.7f;        /* (a 4:3 picture's narrow columns: smaller letters before a cut) */

#define PEN(size) (0.8f * (size))       /* the kit draws a word this far left of its place (a centred one half that) */

static void fit_text(float x, float y, const char *s, const GpText *base, float maxw)
{
    GpText t = *base;
    const float w = gp_text_width(s, &t);
    if (w > maxw && w > 0.0f)
        t.size *= maxw / w >= s_fit_least ? maxw / w : s_fit_least;
    /* ... and here in the middle of it; a shrunk word starts where a full one does (its own offset is smaller) */
    x += t.align == GP_ALIGN_CENTRE ? 0.5f * PEN(t.size) : t.align == GP_ALIGN_LEFT ? PEN(t.size) - PEN(base->size) : 0.0f;
    if (w > maxw && w > 0.0f) {
        if (maxw / w < s_fit_least) {
            char cut[96];
            size_t n = strlen(s);
            snprintf(cut, sizeof cut, "%s", s);
            if (n > sizeof cut - 4)
                n = sizeof cut - 4;
            for (; n > 1; n--) {
                while (n > 1 && ((unsigned char)s[n] & 0xC0) == 0x80)
                    n--;                /* whole UTF-8 characters */
                memcpy(cut, s, n);
                memcpy(cut + n, "...", 4);
                if (gp_text_width(cut, &t) <= maxw)
                    break;
            }
            gp_text(x, y, cut, &t);
            return;
        }
    }
    gp_text(x, y, s, &t);
}

/* ---- typed text from the console (tests: the keyboard that is up) ------------------------------------- */

static SRWLOCK s_typed_lock = SRWLOCK_INIT;
static char s_typed[64];
static volatile LONG s_typed_enter;
static volatile LONG s_keys_up;         /* a keyboard of ours drew in the last moment (GetTickCount) */

static void keys_take_typed(GpKeyboard *k)
{
    char typed[64];
    AcquireSRWLockExclusive(&s_typed_lock);
    memcpy(typed, s_typed, sizeof typed);
    s_typed[0] = 0;
    ReleaseSRWLockExclusive(&s_typed_lock);
    size_t len = strlen(k->text);
    for (const char *c = typed; *c && (int)len < k->max; c++)
        if (*c >= 0x20 && *c < 0x7F)
            k->text[len++] = *c;
    k->text[len] = 0;
}

/* A keyboard frame with the console's typing: GP_KEYS_*. */
static int keys_frame(GpKeyboard *k, const char *title)
{
    InterlockedExchange(&s_keys_up, (LONG)GetTickCount());
    keys_take_typed(k);
    if (InterlockedExchange(&s_typed_enter, 0))
        return GP_KEYS_DONE;
    return gp_keyboard(k, title);
}

/* ---- the name and the password ---------------------------------------------------------------------- */

#define NAME_MAX 24

/* The lobby's rule (server/lobby/src/index.js NAME_RE): A-Z a-z 0-9 space _ . ' & ( ) ! ? # , : + -, a letter or a
 * digit in it, no space at the ends or two in a row, 24 at most. 1 = something is left. */
static int clean_name(const char *in, char *out, size_t n)
{
    static const char ok[] = " _.'&()!?#,:+-";
    size_t k = 0;
    int alnum = 0;
    for (; *in && k + 1 < n && k < NAME_MAX; in++) {
        const char c = *in;
        const int an = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!an && !strchr(ok, c))
            continue;
        if (c == ' ' && (k == 0 || out[k - 1] == ' '))
            continue;
        out[k++] = c;
        alnum |= an;
    }
    while (k && out[k - 1] == ' ')
        k--;
    out[k] = 0;
    return alnum;
}

static void clean_password(const char *in, char *out, size_t n)
{
    size_t k = 0;
    while (*in == ' ')
        in++;
    for (; *in && k + 1 < n && k < GP_KEYS_MAX; in++)
        if (*in >= 0x20 && *in < 0x7F)
            out[k++] = *in;
    while (k && out[k - 1] == ' ')
        k--;
    out[k] = 0;
}

/* ---- Configure Game's Server Name keyboard (to-do 367 round 3: the Host Game page's fields moved into Configure
 * Game's Server part, the user 2026-12-13: "Remove the page") ---------------------------------------------------- */

static GpKeyboard s_nm_keys;
static volatile LONG s_nm_fresh;

static int name_page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_nm_fresh, 0)) {
        char now[32];
        online_menus_host_name(now, sizeof now);
        gp_keyboard_open(&s_nm_keys, now, NAME_MAX);
    }
    veil();
    gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);
    s_nm_keys.mask = online_menus_streamer_name();
    const int k = keys_frame(&s_nm_keys, gp_tr(N_("Server Name")));
    if (k == GP_KEYS_DONE) {
        char nm[32];
        if (!s_nm_keys.text[0]) {
            online_menus_name_typed("");    /* empty: the list shows "Public Game" */
            return 0;
        }
        if (clean_name(s_nm_keys.text, nm, sizeof nm)) {
            online_menus_name_typed(nm);
            return 0;
        }
        snprintf(s_nm_keys.note, sizeof s_nm_keys.note, "%s", gp_tr(N_("The name needs a letter or a digit")));
        s_nm_keys.note_bad = 1;
        gp_sound(GP_CUE_CANT);
    }
    return k == GP_KEYS_BACK ? 0 : 1;
}

/* ---- the Servers page -------------------------------------------------------------------------------- */

#define SV_ROWS     11                  /* rows shown at once */
#define SV_ROW_H    46.0f
#define SV_HEAD_Y   322.0f              /* the line under the column titles */
#define SV_HEAD_T   347.0f              /* the column titles */
#define SV_ROW0     306.0f              /* the first row's top */
#define SV_TOP      372.0f              /* the panel's top */
#define SV_TITLE_Y  420.0f
#define SV_TEXT     26.0f
#define SV_NOTE_MS  4000u
#define SV_REST_MS  1000u               /* the cursor rests this long on a row: its host is asked for the real ping */

enum { SV_LIST, SV_PASSWORD, SV_CODE, SV_CONNECT, SV_POPUP, SV_FILTERS, SV_QUICK };

extern "C" const char *net_xnet_version(void);

/* Round 4 (the user 2026-12-12: "add a couple columns (Ping, Game Version ...)", "Servers on different versions are
 * greyed out, add ability to toggle off servers on different versions"; Claude's extras, the user: "go with your
 * suggestion": Status, Region, sort by a column, filters): the sort (LT / RT, a column title's click) and the
 * filters (X), kept in settings.ini. */
enum { SC_NAME, SC_MAP, SC_MODE, SC_PLAYERS, SC_PING, SC_VERSION, SC_STATUS, SC_REGION, SC_COUNT };
static const char *const k_sort_key[SC_COUNT] = { "name", "map", "mode", "players", "ping", "version", "status",
                                                  "region" };
enum { HIDE_FULL, HIDE_EMPTY, HIDE_PASSWORD, HIDE_VERSIONS, HIDE_COUNT };
static const char *const k_hide_key[HIDE_COUNT] = { "servers_hide_full", "servers_hide_empty",
                                                    "servers_hide_password", "servers_hide_versions" };
static int s_sort = -1, s_sort_desc;    /* -1: the list's own order */
static int s_hide[HIDE_COUNT];

static void sort_load(void)
{
    const char *v = settings_get("servers_sort");
    s_sort = -1;
    s_sort_desc = 0;
    for (int c = 0; v && c < SC_COUNT; c++) {
        const size_t n = strlen(k_sort_key[c]);
        if (!strncmp(v, k_sort_key[c], n) && (v[n] == '+' || v[n] == '-')) {
            s_sort = c;
            s_sort_desc = v[n] == '-';
        }
    }
    for (int k = 0; k < HIDE_COUNT; k++) {
        const char *h = settings_get(k_hide_key[k]);
        s_hide[k] = h && *h == '1';
    }
}

static void sort_save(void)
{
    char v[24] = "";
    if (s_sort >= 0)
        snprintf(v, sizeof v, "%s%c", k_sort_key[s_sort], s_sort_desc ? '-' : '+');
    settings_set("servers_sort", v);
}

/* A column's first direction: the most players first, the rest A to Z / the lowest first. */
static void sort_pick(int c, int flip)
{
    if (flip && c == s_sort)
        s_sort_desc = !s_sort_desc;
    else {
        s_sort = c;
        s_sort_desc = c == SC_PLAYERS;
    }
    sort_save();
    fprintf(stderr, "[SERVERS] sort: %s\n", s_sort < 0 ? "the list's order" : k_sort_key[s_sort]);
    fflush(stderr);
}

static int other_version(const LobbyGame *g)
{
    const char *own = net_xnet_version();
    return g->version[0] && own && strcmp(g->version, own) != 0;
}

static int sort_cmp(const void *pa, const void *pb)
{
    const LobbyGame *a = (const LobbyGame *)pa, *b = (const LobbyGame *)pb;
    int d = 0;
    switch (s_sort) {
    case SC_NAME: d = _stricmp(a->name[0] ? a->name : a->map, b->name[0] ? b->name : b->map); break;
    case SC_MAP: d = _stricmp(a->map, b->map); break;
    case SC_MODE: d = _stricmp(a->mode, b->mode); break;
    case SC_PLAYERS: d = a->players - b->players; break;
    case SC_PING:                       /* unknown last either way */
        if ((a->ping < 0) != (b->ping < 0))
            return a->ping < 0 ? 1 : -1;
        d = a->ping - b->ping;
        break;
    case SC_VERSION: d = strcmp(a->version, b->version); break;
    case SC_STATUS: d = a->state != b->state ? a->state - b->state : a->left - b->left; break;
    case SC_REGION: d = strcmp(a->region, b->region); break;
    default: break;
    }
    if (s_sort_desc)
        d = -d;
    return d ? d : strcmp(a->id, b->id);    /* steady across refreshes */
}

/* ---- favourites and recently played (to-do 367; the user 2026-12-12, "go with your suggestion", and the rundown of
 * 2026-12-15): a star (LB / F, a click on it) keeps a server at the top of the list; the servers played last get a small
 * clock. Both by the server's own tag from the lobby (LobbyGame.srv, the same whenever it is hosted), kept in
 * settings.ini as a list of tags. ------------------------------------------------------------------------------- */

#define TAGS_MAX 18                     /* 13 letters each: a settings.ini value holds 259 */

typedef struct {
    const char *key;
    char tag[TAGS_MAX][16];
    int n;
} Tags;
static Tags s_fav = { "servers_favourites" }, s_recent = { "servers_recent" };

static void tags_load(Tags *t)
{
    const char *v = settings_get(t->key);
    t->n = 0;
    while (v && *v && t->n < TAGS_MAX) {
        const size_t n = strcspn(v, ",");
        if (n && n < sizeof t->tag[0]) {
            memcpy(t->tag[t->n], v, n);
            t->tag[t->n++][n] = 0;
        }
        v += n + (v[n] == ',');
    }
}

static void tags_save(const Tags *t)
{
    char v[TAGS_MAX * 16] = "";
    for (int i = 0; i < t->n; i++) {
        if (i)
            strcat_s(v, sizeof v, ",");
        strcat_s(v, sizeof v, t->tag[i]);
    }
    settings_set(t->key, v);
}

static int tags_find(const Tags *t, const char *tag)
{
    for (int i = 0; tag[0] && i < t->n; i++)
        if (!strcmp(t->tag[i], tag))
            return i;
    return -1;
}

static void tags_drop(Tags *t, int i)
{
    memmove(t->tag[i], t->tag[i + 1], sizeof t->tag[0] * (size_t)(t->n - 1 - i));
    t->n--;
}

/* In front; the oldest one goes when it is full. */
static void tags_add(Tags *t, const char *tag)
{
    const int at = tags_find(t, tag);
    if (!tag[0])
        return;
    if (at >= 0)
        tags_drop(t, at);
    if (t->n == TAGS_MAX)
        t->n--;
    memmove(t->tag[1], t->tag[0], sizeof t->tag[0] * (size_t)t->n);
    strcpy_s(t->tag[0], sizeof t->tag[0], tag);
    t->n++;
    tags_save(t);
}

static void star_toggle(const LobbyGame *g)
{
    const int at = tags_find(&s_fav, g->srv);
    if (!g->srv[0]) {                   /* listed without a tag (no such host since 1.1.0) */
        gp_sound(GP_CUE_CANT);
        return;
    }
    if (at >= 0) {
        tags_drop(&s_fav, at);
        tags_save(&s_fav);
    } else
        tags_add(&s_fav, g->srv);
    gp_sound(GP_CUE_SELECT);
    fprintf(stderr, "[SERVERS] %s: %s (%d favourites)\n", g->name, at >= 0 ? "no favourite any more" : "a favourite",
            s_fav.n);
    fflush(stderr);
}

/* Five points, page units: the fill, or the outline alone. */
static void draw_star(float cx, float cy, float s, ImU32 c, bool fill)
{
    ImVec2 p[10];
    for (int i = 0; i < 10; i++) {
        const float r = i % 2 ? 0.42f * s : s, a = 3.14159265f * (0.5f - 0.2f * (float)i);  /* (clockwise) */
        gp_to_px(cx + r * cosf(a), cy + r * sinf(a), &p[i].x, &p[i].y);
    }
    if (fill)
        ImGui::GetForegroundDrawList()->AddConcavePolyFilled(p, 10, c);
    else
        ImGui::GetForegroundDrawList()->AddPolyline(p, 10, c, ImDrawFlags_Closed, 1.5f);
}

/* A small clock: played lately. */
static void draw_clock(float cx, float cy, float s, ImU32 c)
{
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    ImVec2 m, e, h, k;
    gp_to_px(cx, cy, &m.x, &m.y);
    gp_to_px(cx + s, cy, &e.x, &e.y);
    gp_to_px(cx, cy + 0.65f * s, &h.x, &h.y);
    gp_to_px(cx + 0.5f * s, cy, &k.x, &k.y);
    dl->AddCircle(m, e.x - m.x, c, 0, 1.5f);
    dl->AddLine(m, h, c, 1.5f);
    dl->AddLine(m, k, c, 1.5f);
}

#define SV_NO_ANSWER_MS 3000u           /* no answer from the host in this long: the Join page takes over */
#define SV_JOIN_MOST_MS 12000u          /* the host answered but no join started in this long: the same */

static struct {
    int view;
    int sel, top;
    char sel_id[16];
    LobbyGame games[LOBBY_GAMES_MAX];
    int count, total, state;
    char why[64];
    LobbyGame pick;
    char pw[GP_KEYS_MAX + 1];
    GpKeyboard keys;
    char note[128];
    DWORD note_at;
    double opened;
    float last_mx, last_my;
    int pad_last;                       /* the prompts: the pad's pictures (1) or the keys' names */
    DWORD connect_at;                   /* SV_CONNECT: when the join was handed to the Online menu */
    GpChoice popup;                     /* SV_POPUP: the refusal and its OK */
    char popup_text[128];
    int hidden;                         /* games the filters left out */
    int fsel;                           /* SV_FILTERS: the cursor */
    char lit_id[16];                    /* the row the cursor rests on and since when (its real ping) */
    DWORD lit_at;
    int quick;                          /* Quick Match: QK_*, 0 = the Servers page as always */
    DWORD quick_at;                     /* ... since when its step runs */
    char quick_tried[8][16];            /* ... the games that did not take us */
    int quick_ntried;
} s_sv;
/* Quick Match's steps: the list, the first few games' real pings, a join, a refused join cleared away. */
enum { QK_NONE, QK_LIST, QK_PINGS, QK_JOIN, QK_NEXT };
static volatile LONG s_sv_fresh, s_sv_watching, s_sv_pick = -1;
static volatile LONG s_sv_join;         /* round 4: opened on the game's Join page */
static volatile LONG s_sv_quick;        /* to-do 240: opened by Quick Match */
static SRWLOCK s_sv_lock = SRWLOCK_INIT;    /* the console's `servers` reads the rows */
static LobbyGame s_sv_shown[LOBBY_GAMES_MAX];
static int s_sv_shown_n, s_sv_shown_total, s_sv_shown_state;

static void sv_note(const char *s)
{
    snprintf(s_sv.note, sizeof s_sv.note, "%s", s);
    s_sv.note_at = GetTickCount();
}

/* The game being joined, for "Joining %s...": its name (as stars with streamer mode's Hide Server Name), else the map. */
static const char *joining_name(void)
{
    static char stars[sizeof s_sv.pick.name];
    if (!s_sv.pick.name[0])
        return s_sv.pick.map;
    if (!online_menus_streamer_name())
        return s_sv.pick.name;
    memset(stars, '*', strlen(s_sv.pick.name));
    stars[strlen(s_sv.pick.name)] = 0;
    return stars;
}

static const char *mode_words(const char *mode)
{
    if (!strcmp(mode, "Team Deathmatch"))
        return gp_tr(N_("Team Deathmatch"));
    if (!strcmp(mode, "Objectives"))
        return gp_tr(N_("Objectives"));
    if (!strcmp(mode, "Free for All"))
        return gp_tr(N_("Free for All"));  /* to-do 427 */
    if (!strcmp(mode, "Infection"))
        return gp_tr(N_("Infection"));     /* to-do 439 */
    if (!strcmp(mode, "Juggernaut"))
        return gp_tr(N_("Juggernaut"));    /* to-do 523 */
    if (!strcmp(mode, "Attack and Defend"))
        return gp_tr(N_("Attack and Defend"));
    /* To-do 438: "Free for All (Snipers)" on the server: "Snipers: Free for All" here. Drawn at once, one row at a time, on
     * the overlay thread alone: one buffer does. */
    const char *par = strstr(mode, " (");
    for (int i = 1; par && i < GM_SETS; i++) {
        const char *set = gm_set_name(i);
        const size_t n = strlen(set);
        if (!strncmp(par + 2, set, n) && !strcmp(par + 2 + n, ")")) {
            static char both[128];
            char base[40];
            snprintf(base, sizeof base, "%.*s", (int)(par - mode), mode);
            /* the set first: the column cuts a long text at its end ("Team Deathmatch (Au...", seen 2026-12-26) */
            snprintf(both, sizeof both, "%s: %s", gp_tr(set), mode_words(base));
            return both;
        }
    }
    return mode;
}

static void sv_start_join(const LobbyGame *g, const char *pw)
{
    s_sv.pick = *g;
    strcpy_s(s_sv.pw, sizeof s_sv.pw, pw ? pw : "");
    lobby_join_ask(g->id);
    s_sv.view = SV_CODE;
    fprintf(stderr, "[SERVERS] picked a game (%d/%d players%s): asking for its room code\n", g->players, g->max,
            g->password ? ", a password typed" : "");
    fflush(stderr);
}

static void sv_pick(int i)
{
    if (i < 0 || i >= s_sv.count) {
        gp_sound(GP_CUE_CANT);
        return;
    }
    const LobbyGame *g = &s_sv.games[i];
    if (other_version(g)) {             /* round 4: greyed, not joinable */
        sv_note(gp_tr(N_("That game runs another version")));
        gp_sound(GP_CUE_CANT);
        return;
    }
    if (g->max > 0 && g->players >= g->max) {
        sv_note(gp_tr(N_("That game is full")));
        gp_sound(GP_CUE_CANT);
        return;
    }
    gp_sound(GP_CUE_CHOOSE);
    if (g->password) {
        s_sv.pick = *g;
        gp_keyboard_open(&s_sv.keys, "", GP_KEYS_MAX);
        s_sv.view = SV_PASSWORD;
        return;
    }
    sv_start_join(g, "");
}

/* ---- Quick Match (to-do 240) ---------------------------------------------------------------------------------
 * The user 2026-12-06: "I want it to be used to instantly join a public match"; 2026-12-15: "the game with the highest
 * population should generally be preferred, but if the most populated servers ping is high move to the next most
 * populated server with a reasonable ping. it should prefer the highest population while being reasonable about ping.
 * If there are no better options available at the time join the best available server." Claude's numbers, agreed the
 * same day: the fullest game under 100 ms, then the fullest under 150 ms, then the lowest ping. Players count, not
 * bots; only games this player can join at once (the same version, a free place, no password). The first few are
 * measured before the pick; a game that does not take us is left out and the next one tried; none at all: the
 * Servers page with a line saying so. */
#define QK_LIST_MS   10000u             /* the lobby's list waited for at most this long */
#define QK_PINGS_MS  2500u              /* ... the real pings */
#define QK_MEASURED  3
#define QK_CLEAR_MS  500u               /* a refused join put away under the page before the next */
#define QK_GOOD_MS   100
#define QK_FAIR_MS   150

/* 0 good, 1 fair (an unknown ping too), 2 high, 3 did not answer its ping (likely not reachable). */
static int quick_tier(const LobbyGame *g)
{
    if (net_ping_get(g->id, NULL) == NET_PING_NO_ANSWER)
        return 3;
    return g->ping < 0 ? 1 : g->ping < QK_GOOD_MS ? 0 : g->ping < QK_FAIR_MS ? 1 : 2;
}

static int quick_cmp(const void *pa, const void *pb)
{
    const LobbyGame *a = (const LobbyGame *)pa, *b = (const LobbyGame *)pb;
    const int ta = quick_tier(a), tb = quick_tier(b);
    const int na = a->ping < 0 ? 9999 : a->ping, nb = b->ping < 0 ? 9999 : b->ping;
    if (ta != tb)
        return ta - tb;
    if (ta < 2 && a->players != b->players)
        return b->players - a->players;
    return na != nb ? na - nb : b->players != a->players ? b->players - a->players : strcmp(a->id, b->id);
}

/* The games Quick Match may join, the best first. */
static int quick_games(LobbyGame *out, int max)
{
    static LobbyGame all[LOBBY_GAMES_MAX];
    int count = 0, n = 0;
    lobby_list_get(all, LOBBY_GAMES_MAX, &count, NULL, NULL, NULL, 0);
    for (int i = 0; i < count && n < max; i++) {
        const LobbyGame *g = &all[i];
        bool tried = false;
        int ms = 0;
        for (int k = 0; k < s_sv.quick_ntried; k++)
            tried |= !strcmp(s_sv.quick_tried[k], g->id);
        if (tried || other_version(g) || g->password || (g->max > 0 && g->players >= g->max))
            continue;
        out[n] = *g;
        if (net_ping_get(g->id, &ms) == NET_PING_OK)
            out[n].ping = ms;
        n++;
    }
    if (n > 1)
        qsort(out, (size_t)n, sizeof out[0], quick_cmp);
    return n;
}

static void quick_step(int step)
{
    s_sv.quick = step;
    s_sv.quick_at = GetTickCount();
}

/* Nothing (more) to join: the Servers page, with a line. */
static void quick_over(const char *line)
{
    s_sv.quick = QK_NONE;
    s_sv.view = SV_LIST;
    s_sv.opened = ImGui::GetTime() - 0.1;
    sv_note(line);
    gp_sound(GP_CUE_CANT);
    fprintf(stderr, "[QUICK] no game to join (%d tried): the Servers page\n", s_sv.quick_ntried);
    fflush(stderr);
}

/* The game under way did not take us. */
static void quick_failed(const char *why)
{
    fprintf(stderr, "[QUICK] %s: %s, the next one\n", s_sv.pick.name[0] ? s_sv.pick.name : s_sv.pick.map, why);
    fflush(stderr);
    if (s_sv.quick_ntried < (int)(sizeof s_sv.quick_tried / sizeof s_sv.quick_tried[0]))
        strcpy_s(s_sv.quick_tried[s_sv.quick_ntried++], sizeof s_sv.quick_tried[0], s_sv.pick.id);
    if (s_sv.view == SV_CONNECT) {
        if (s_sv_join)
            online_menus_join_stop();
        else
            online_menus_join_back();
    }
    lobby_join_cancel();
    s_sv.view = SV_QUICK;
    quick_step(QK_NEXT);
}

/* Each frame of view SV_QUICK. */
static void quick_frame(void)
{
    static LobbyGame g[LOBBY_GAMES_MAX];
    const DWORD since = GetTickCount() - s_sv.quick_at;
    if (s_sv.quick == QK_LIST) {
        unsigned age = 0;
        lobby_list_get(g, LOBBY_GAMES_MAX, NULL, NULL, &age, NULL, 0);
        if (s_sv.state == LOBBY_OK && (age <= since || age < 3000u)) {  /* not the list of the last visit */
            const int n = quick_games(g, LOBBY_GAMES_MAX);
            if (!n) {
                quick_over(s_sv.count + s_sv.hidden ? gp_tr(N_("No open game to join right now"))
                                                    : gp_tr(N_("No public games right now")));
                return;
            }
            quick_step(QK_PINGS);
        } else if (s_sv.state == LOBBY_UNSUPPORTED || since > QK_LIST_MS)
            quick_over(gp_tr(N_("Could not reach the server list")));
        return;
    }
    if (s_sv.quick == QK_PINGS || s_sv.quick == QK_NEXT) {
        const int n = quick_games(g, LOBBY_GAMES_MAX);
        int waiting = 0;
        if (!n || s_sv.quick_ntried >= (int)(sizeof s_sv.quick_tried / sizeof s_sv.quick_tried[0])) {
            quick_over(gp_tr(N_("No open game to join right now")));
            return;
        }
        for (int i = 0; s_sv.quick == QK_PINGS && i < n && i < QK_MEASURED; i++) {
            char code[32];
            const int st = net_ping_get(g[i].id, NULL);
            if (st == NET_PING_OK || st == NET_PING_NO_ANSWER)
                continue;
            if (st == NET_PING_BUSY)
                waiting++;
            else {
                const int lb = lobby_code_for(g[i].id, code, sizeof code);
                if (lb == LOBBY_OK)
                    net_ping_ask(g[i].id, code);
                waiting += lb == LOBBY_OK || lb == LOBBY_BUSY;
            }
        }
        if (s_sv.quick == QK_PINGS ? waiting && since < QK_PINGS_MS : since < QK_CLEAR_MS)
            return;
        for (int i = 0; i < n && i < 5; i++)
            fprintf(stderr, "[QUICK] %d: %s, %d/%d players, %d ms%s\n", i + 1, g[i].name, g[i].players, g[i].max,
                    g[i].ping, net_ping_get(g[i].id, NULL) == NET_PING_OK ? " (measured)"
                    : net_ping_get(g[i].id, NULL) == NET_PING_NO_ANSWER ? " (no answer)" : " (estimated)");
        quick_step(QK_JOIN);
        sv_start_join(&g[0], "");
    }
}

static float s_gl, s_gr;                /* the pane's glass this frame: its left and right edge, page units */

/* Round 4, X: the filters over the list (A / a click turns one on or off, kept in settings.ini; B or X closes). */
static void filters_panel(ImDrawList *dl, double now)
{
    const char *names[HIDE_COUNT] = { gp_tr(N_("Hide full games")), gp_tr(N_("Hide empty games")),
                                      gp_tr(N_("Hide games with a password")), gp_tr(N_("Hide other versions")) };
    const float row_h = 62.0f, top0 = 170.0f;
    ImGuiIO &io = ImGui::GetIO();
    int toggle = -1;
    const int clicked = gp_prompt_clicked();
    const int in = gp_input() | (clicked == GP_BTN_A ? GP_IN_CHOOSE : clicked == GP_BTN_B ? GP_IN_BACK : 0);
    const float mid_x = s_sv_join ? 0.5f * (s_gl + s_gr) : 0.0f;    /* on the pane, inside its glass */
    const float half = s_sv_join && 0.5f * (s_gr - s_gl) - 18.0f < 430.0f ? 0.5f * (s_gr - s_gl) - 18.0f : 430.0f;
    if ((in & GP_IN_BACK) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) || ImGui::IsKeyPressed(ImGuiKey_X, false)) {
        s_sv.view = SV_LIST;
        s_sv.opened = now - 0.1;        /* no list input from this press */
        gp_sound(GP_CUE_BACK);
        return;
    }
    if (in & (GP_IN_UP | GP_IN_DOWN)) {
        s_sv.fsel = (s_sv.fsel + ((in & GP_IN_DOWN) ? 1 : HIDE_COUNT - 1)) % HIDE_COUNT;
        gp_sound(GP_CUE_MOVE);
    }
    if (in & (GP_IN_CHOOSE | GP_IN_LEFT | GP_IN_RIGHT))
        toggle = s_sv.fsel;

    ImVec2 a, b;
    rect_px(mid_x - half, 260.0f, mid_x + half, top0 - row_h * HIDE_COUNT - 30.0f, &a, &b);
    dl->AddRectFilled(a, b, rgba(0.02f, 0.04f, 0.08f, 0.96f), 14.0f);
    dl->AddRect(a, b, rgba(GOLD[0], GOLD[1], GOLD[2], 0.8f), 14.0f, 0, 2.0f);
    GpText t = {};
    t.font = GP_FONT_TITLE;
    t.size = 34.0f;
    t.r = GOLD[0]; t.g = GOLD[1]; t.b = GOLD[2]; t.a = 1.0f;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_CENTRE;
    gp_text(mid_x + 0.5f * PEN(t.size), 230.0f, gp_tr(N_("Filters")), &t);
    GpText rt = t;
    rt.font = GP_FONT_TEXT;
    rt.size = 28.0f;
    rt.align = GP_ALIGN_LEFT;
    for (int k = 0; k < HIDE_COUNT; k++) {
        const float top = top0 - row_h * (float)k, mid = top - 0.5f * row_h;
        ImVec2 ra, rb;
        rect_px(mid_x - half + 30.0f, top, mid_x + half - 30.0f, top - row_h + 6.0f, &ra, &rb);
        const bool over = io.MousePos.x >= ra.x && io.MousePos.x <= rb.x && io.MousePos.y >= ra.y && io.MousePos.y <= rb.y;
        if (over && ImGui::IsMouseClicked(0)) {
            s_sv.fsel = k;
            toggle = k;
        }
        const bool lit = s_sv.fsel == k;
        if (lit) {
            dl->AddRectFilled(ra, rb, rgba(0.16f, 0.32f, 0.48f, 0.85f), 8.0f);
            dl->AddRect(ra, rb, rgba(1.0f, 0.86f, 0.45f, 1.0f), 8.0f, 0, 2.5f);
        }
        const ImU32 mark = lit ? rgba(1.0f, 0.86f, 0.45f, 1.0f) : rgba(DIM[0], DIM[1], DIM[2], 1.0f);
        ImVec2 ba, bb;
        rect_px(mid_x - half + 60.0f, mid + 21.0f, mid_x - half + 90.0f, mid - 9.0f, &ba, &bb);
        dl->AddRect(ba, bb, mark, 3.0f, 0, 2.0f);
        if (s_hide[k])
            draw_tick(mid_x - half + 75.0f, mid + 6.0f, 10.0f, mark);
        rt.r = lit ? 1.0f : DIM[0];
        rt.g = lit ? 1.0f : DIM[1];
        rt.b = lit ? 1.0f : DIM[2];
        fit_text(mid_x - half + 130.0f, top - 28.0f, names[k], &rt, 2.0f * half - 180.0f);
    }
    if (toggle >= 0) {
        s_hide[toggle] = !s_hide[toggle];
        settings_set(k_hide_key[toggle], s_hide[toggle] ? "1" : "0");
        gp_sound(GP_CUE_SELECT);
        fprintf(stderr, "[SERVERS] filter %s: %s\n", k_hide_key[toggle], s_hide[toggle] ? "on" : "off");
        fflush(stderr);
    }
    static const int buttons[2] = { GP_BTN_A, GP_BTN_B };
    const char *words[2] = { gp_tr(N_("Change")), gp_tr(N_("Back")) };
    gp_prompts(buttons, words, 2);
}

static int list_page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    ImGuiIO &io = ImGui::GetIO();
    const double now = ImGui::GetTime();
    if (InterlockedExchange(&s_sv_fresh, 0)) {
        memset(&s_sv, 0, sizeof s_sv);
        s_sv.opened = now;
        s_sv.pad_last = -1;
        s_sv.last_mx = io.MousePos.x;
        s_sv.last_my = io.MousePos.y;
        InterlockedExchange(&s_sv_watching, 1);
        lobby_list_watch(1);
        sort_load();
        tags_load(&s_fav);
        tags_load(&s_recent);
        if (InterlockedExchange(&s_sv_quick, 0)) {
            lobby_list_refresh();
            s_sv.view = SV_QUICK;
            quick_step(QK_LIST);
        }
        if (!s_sv_join)
            gp_sound(GP_CUE_CHOOSE);    /* on the Join page the game's own Join made its sound */
    }
    const bool live = now - s_sv.opened >= 0.25;    /* not the A that opened it */
    bool eaten = false;                 /* this frame's B gave a join up: not the page's too */
    const bool on_join = s_sv_join != 0;
    if (on_join)
        gp_letters_169();               /* the table needs the same letters at every picture shape */

    /* The list as fetched, the filters' games left out, sorted; the cursor stays on its game across a refresh. */
    s_sv.state = lobby_list_get(s_sv.games, LOBBY_GAMES_MAX, &s_sv.count, &s_sv.total, NULL, s_sv.why,
                                sizeof s_sv.why);
    {
        int n = 0;
        for (int i = 0; i < s_sv.count; i++) {
            const LobbyGame *g = &s_sv.games[i];
            if ((s_hide[HIDE_FULL] && g->max > 0 && g->players >= g->max) || (s_hide[HIDE_EMPTY] && g->players <= 0)
                || (s_hide[HIDE_PASSWORD] && g->password) || (s_hide[HIDE_VERSIONS] && other_version(g)))
                continue;
            if (n != i)
                s_sv.games[n] = *g;
            s_sv.games[n].measured = net_ping_get(g->id, &s_sv.games[n].ping) == NET_PING_OK;
            n++;
        }
        s_sv.hidden = s_sv.count - n;
        s_sv.count = n;
        if (s_sort >= 0 && n > 1)
            qsort(s_sv.games, (size_t)n, sizeof s_sv.games[0], sort_cmp);
        if (s_fav.n && n > 1) {         /* the favourites first, each part in the order above */
            static LobbyGame tmp[LOBBY_GAMES_MAX];
            int k = 0;
            memcpy(tmp, s_sv.games, sizeof tmp[0] * (size_t)n);
            for (int part = 0; part < 2; part++)
                for (int i = 0; i < n; i++)
                    if ((tags_find(&s_fav, tmp[i].srv) < 0) == (part != 0))
                        s_sv.games[k++] = tmp[i];
        }
    }
    if (s_sv.sel_id[0]) {
        for (int i = 0; i < s_sv.count; i++)
            if (!strcmp(s_sv.games[i].id, s_sv.sel_id))
                s_sv.sel = i;
    }
    if (s_sv.sel >= s_sv.count)
        s_sv.sel = s_sv.count ? s_sv.count - 1 : 0;
    if (s_sv.count)
        strcpy_s(s_sv.sel_id, sizeof s_sv.sel_id, s_sv.games[s_sv.sel].id);
    AcquireSRWLockExclusive(&s_sv_lock);
    memcpy(s_sv_shown, s_sv.games, sizeof(LobbyGame) * (size_t)s_sv.count);
    s_sv_shown_n = s_sv.count;
    s_sv_shown_total = s_sv.total;
    s_sv_shown_state = s_sv.state;
    ReleaseSRWLockExclusive(&s_sv_lock);

    /* The real ping of the row the cursor has rested on for a second (its host is asked, so not every row passed):
     * the room code first, remembered by the lobby client. Other versions can't be joined: never asked. */
    if (strcmp(s_sv.lit_id, s_sv.sel_id)) {
        strcpy_s(s_sv.lit_id, sizeof s_sv.lit_id, s_sv.sel_id);
        s_sv.lit_at = GetTickCount();
    }
    if (s_sv.view == SV_LIST && s_sv.count && GetTickCount() - s_sv.lit_at >= SV_REST_MS) {
        const LobbyGame *g = &s_sv.games[s_sv.sel];
        char code[32];
        if (!other_version(g) && net_ping_get(g->id, NULL) == NET_PING_NONE
            && lobby_code_for(g->id, code, sizeof code) == LOBBY_OK)
            net_ping_ask(g->id, code);
    }

    if (!on_join) {                     /* on the Join page its pane is the backdrop (round 4) */
        veil();
        gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);
    }
    gp_input_kind(&s_sv.pad_last);      /* the prompts follow the pad (the user 2026-12-05: keyboard keys shown) */

    if (s_sv.view == SV_PASSWORD) {
        if (on_join) {                  /* the keyboard is wider than the pane: the kit's backdrop under it */
            gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);
            /* and its keys inside the pane's glass (at 4:3 the grid's ends stood outside it; the user 2026-12-17: "Go
             * ahead and fixe the 4:3 keyboard"): the glass's edges as the list has them (s_gl / s_gr, the last frame's) */
            const float gw = s_gl < 0.0f && s_gr > 0.0f ? (-s_gl < s_gr ? -s_gl : s_gr) - 24.0f : 0.0f;
            gp_keyboard_fit(gw);
        }
        s_sv.keys.mask = online_menus_streamer();
        const int k = keys_frame(&s_sv.keys, gp_tr(N_("Password")));
        if (k == GP_KEYS_DONE) {
            char pw[GP_KEYS_MAX + 1];
            clean_password(s_sv.keys.text, pw, sizeof pw);
            sv_start_join(&s_sv.pick, pw);
        } else if (k == GP_KEYS_BACK)
            s_sv.view = SV_LIST;
        return 1;
    }

    if (s_sv.view == SV_QUICK)
        quick_frame();

    /* The pick: the room code from the lobby, then the Online menu's Join joins it underneath. */
    if (s_sv.view == SV_CODE) {
        char code[32];
        const int st = lobby_join_result(code, sizeof code);
        if (st == LOBBY_OK) {
            online_menus_go_join(code, s_sv.pw);
            lobby_join_cancel();
            s_sv.view = SV_CONNECT;
            s_sv.connect_at = GetTickCount();
        } else if (st != LOBBY_BUSY && s_sv.quick) {
            quick_failed(st == LOBBY_GONE ? "no longer listed" : "no room code");
        } else if (st == LOBBY_GONE) {
            sv_note(gp_tr(N_("That game is no longer listed")));
            lobby_list_refresh();
            s_sv.view = SV_LIST;
        } else if (st != LOBBY_BUSY) {
            sv_note(gp_tr(N_("Could not get that game's room code")));
            s_sv.view = SV_LIST;
        }
        if (s_sv.view == SV_CODE && (gp_input() & GP_IN_BACK)) {
            s_sv.quick = QK_NONE;
            eaten = true;
            lobby_join_cancel();
            s_sv.view = SV_LIST;
            gp_sound(GP_CUE_BACK);
        }
    }
    if (s_sv.view == SV_CONNECT) {
        unsigned ms = 0;
        const int jp = online_menus_join_progress(&ms);
        const DWORD since = GetTickCount() - s_sv.connect_at;
        const char *why = jp == ONLINE_JP_PW_WRONG ? gp_tr(N_("Wrong password"))
                        : jp == ONLINE_JP_PW_NEEDED ? gp_tr(N_("That game has a password"))
                        : jp == ONLINE_JP_VERSION ? gp_tr(N_("That game runs another version"))
                        : jp == ONLINE_JP_ROOM ? gp_tr(N_("That game has another room code"))
                        : jp == ONLINE_JP_NOT_FOUND ? gp_tr(N_("No game found at that code")) : NULL;
        if (s_sv.quick && (why || (jp != ONLINE_JP_JOINING && (since > SV_JOIN_MOST_MS
                           || (jp == ONLINE_JP_LOOKING && since > 500u && ms > SV_NO_ANSWER_MS))))) {
            quick_failed(why ? why : "no answer");
        } else if (why) {
            snprintf(s_sv.popup_text, sizeof s_sv.popup_text, "%s", why);
            gp_choice_open(&s_sv.popup, 0);
            s_sv.view = SV_POPUP;
            gp_sound(GP_CUE_CANT);
            fprintf(stderr, "[SERVERS] the join was refused (%d): the pop-up\n", jp);
            fflush(stderr);
        } else if (jp == ONLINE_JP_JOINING || jp == ONLINE_JP_NONE
                   || (jp == ONLINE_JP_LOOKING && since > 500u && ms > SV_NO_ANSWER_MS)
                   || since > SV_JOIN_MOST_MS) {
            /* the game's join under way (or no answer: the Join page's reply code is the way on) */
            fprintf(stderr, "[SERVERS] the page closes: %s\n", jp == ONLINE_JP_JOINING ? "joining"
                    : jp == ONLINE_JP_LOOKING ? "no answer from the host yet (the Join page goes on)" : "the Join page goes on");
            fflush(stderr);
            if (jp == ONLINE_JP_JOINING)
                tags_add(&s_recent, s_sv.pick.srv);
            lobby_list_watch(0);
            InterlockedExchange(&s_sv_watching, 0);
            return 0;
        } else if (gp_input() & GP_IN_BACK) {
            s_sv.quick = QK_NONE;       /* Quick Match given up too: the list */
            eaten = true;
            if (on_join)
                online_menus_join_stop();   /* the game stays on its Join page under the list */
            else
                online_menus_join_back();
            s_sv.view = SV_LIST;
            gp_sound(GP_CUE_BACK);
            fprintf(stderr, "[SERVERS] the join given up (B)\n");
            fflush(stderr);
        }
    }

    /* Input. */
    const int count = s_sv.count;
    const int clicked = live ? gp_prompt_clicked() : -1;    /* a prompt clicked does what its button does */
    if (live && !eaten && (s_sv.view == SV_LIST || s_sv.view == SV_QUICK)) {
        const LONG asked = InterlockedExchange(&s_sv_pick, -1);
        int in = gp_input();
        if (clicked == GP_BTN_A)
            in |= GP_IN_CHOOSE;
        if (clicked == GP_BTN_B)
            in |= GP_IN_BACK;
        if (in & GP_IN_BACK) {
            gp_sound(GP_CUE_BACK);
            fprintf(stderr, "[SERVERS] %s: back\n", s_sv.view == SV_QUICK ? "Quick Match" : "the Servers page");
            fflush(stderr);
            if (on_join)
                online_menus_join_back();   /* the Join page's own B: the Online menu, the cursor on Servers */
            lobby_list_watch(0);
            InterlockedExchange(&s_sv_watching, 0);
            return 0;
        }
        if (s_sv.view == SV_QUICK)      /* only B while it looks for a game */
            goto input_done;
        if (clicked == GP_BTN_X || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false)
            || ImGui::IsKeyPressed(ImGuiKey_X, false)) {
            s_sv.view = SV_FILTERS;     /* X: the filters */
            s_sv.fsel = 0;
            gp_sound(GP_CUE_CHOOSE);
            return 1;
        }
        {                               /* LT / RT (Page Up / Down): the sort column, the list's own order between */
            const int step = (clicked == GP_BTN_TABS || ImGui::IsKeyPressed(ImGuiKey_GamepadR2, false)
                              || ImGui::IsKeyPressed(ImGuiKey_PageDown, false))
                           ? 1 : (ImGui::IsKeyPressed(ImGuiKey_GamepadL2, false) || ImGui::IsKeyPressed(ImGuiKey_PageUp, false))
                           ? -1 : 0;
            if (step) {
                const int to = (s_sort + 1 + step + SC_COUNT + 1) % (SC_COUNT + 1) - 1;
                if (to < 0) {
                    s_sort = -1;
                    s_sort_desc = 0;
                    sort_save();
                } else
                    sort_pick(to, 0);
                gp_sound(GP_CUE_MOVE);
            }
        }
        if (count && (in & (GP_IN_UP | GP_IN_DOWN))) {
            int to = s_sv.sel + ((in & GP_IN_DOWN) ? 1 : -1);
            if (in & GP_IN_REPEAT)
                to = to < 0 ? 0 : to >= count ? count - 1 : to;
            else
                to = (to + count) % count;
            if (to != s_sv.sel) {
                s_sv.sel = to;
                gp_sound(GP_CUE_MOVE);
            }
        }
        if (count && (clicked == GP_BTN_LB_F || ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)
                      || ImGui::IsKeyPressed(ImGuiKey_F, false)))
            star_toggle(&s_sv.games[s_sv.sel]);     /* LB / F: a favourite (it goes to the top, the cursor with it) */
        if (clicked == GP_BTN_Y || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)
            || ImGui::IsKeyPressed(ImGuiKey_Y, false) || ImGui::IsKeyPressed(ImGuiKey_R, false)
            || ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
            lobby_list_refresh();
            gp_sound(GP_CUE_SELECT);
        }
        if (asked >= 0) {
            s_sv.sel = (int)asked;
            sv_pick((int)asked);
        } else if (in & GP_IN_CHOOSE)
            sv_pick(s_sv.sel);
        if (io.MouseWheel != 0.0f && count > SV_ROWS) {
            s_sv.top -= (int)io.MouseWheel;
            s_sv.top = s_sv.top < 0 ? 0 : s_sv.top > count - SV_ROWS ? count - SV_ROWS : s_sv.top;
        }
        if (count)
            strcpy_s(s_sv.sel_id, sizeof s_sv.sel_id, s_sv.games[s_sv.sel < count ? s_sv.sel : 0].id);
    }
input_done:
    /* Keep the cursor's row in view. */
    if (s_sv.sel < s_sv.top)
        s_sv.top = s_sv.sel;
    if (s_sv.sel >= s_sv.top + SV_ROWS)
        s_sv.top = s_sv.sel - SV_ROWS + 1;
    if (s_sv.top > count - SV_ROWS)
        s_sv.top = count - SV_ROWS;
    if (s_sv.top < 0)
        s_sv.top = 0;

    /* The page: title, the total top right, a dark panel with the columns and rows, the prompts. */
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    /* Round 4, on the Join page: inside the pane's glass, the title on its top plate, the prompts on its bottom
     * plate. Measured from a 16:9 shot (2026-12-14, `_work\sb4\shots\s01*`): the glass x -472..486, y 310..-303
     * page units, the top plate y 390..310, the bottom plate y -303..-374 (centred near x +40). The pane is 3D, so
     * it keeps these page units at every aspect (both axes scale with the height). */
    const float hw = gp_picture_half_width();
    const float half = hw - 50.0f < 660.0f ? hw - 50.0f : 660.0f;
    /* The glass's edges follow the picture's width (4:3 and 16:9 shots: left -362 / -472, right 384 / 486 at
     * half-widths 547 / 729): a straight line through both, 16 units in. */
    /* (the right edge goes out faster past 16:9: 647 at 957, a 21:9 shot 2026-12-14) */
    const float gl = -31.6f - 0.604f * hw, gr = hw <= 729.0f ? 77.6f + 0.560f * hw : 485.8f + 0.706f * (hw - 729.0f);
    const bool narrow = on_join && gr - gl < 830.0f;    /* a 4:3 picture: no Region, a match's time alone in Status */
    const float x0 = on_join ? gl + 16.0f : -half, x1 = on_join ? gr - (narrow ? 25.0f : 16.0f) : half, W = x1 - x0;
    const float mid_x = on_join ? 0.5f * (gl + gr) : 0.0f;
    s_gl = gl;
    s_gr = gr;
    s_fit_least = narrow ? 0.56f : 0.62f;
    /* (titles 12 units under the glass's top: room for the sort arrow off the top plate's edge) */
    const float head_t = on_join ? 278.0f : SV_HEAD_T, head_y = on_join ? 254.0f : SV_HEAD_Y;
    const float row0 = on_join ? 248.0f : SV_ROW0;
    const float bottom = row0 - SV_ROW_H * SV_ROWS - 14.0f;
    if (on_join) {                      /* the glass a little darker under the words, no edge */
        ImVec2 a, b;
        rect_px(gl + 4.0f, 304.0f, gr - 4.0f, -298.0f, &a, &b);
        dl->AddRectFilled(a, b, rgba(0.02f, 0.04f, 0.08f, 0.40f), 6.0f);
    } else {
        ImVec2 a, b;
        rect_px(x0 - 14.0f, SV_TOP, x1 + 14.0f, bottom, &a, &b);
        dl->AddRectFilled(a, b, rgba(0.02f, 0.04f, 0.08f, 0.90f), 14.0f);
        dl->AddRect(a, b, rgba(GOLD[0], GOLD[1], GOLD[2], 0.55f), 14.0f, 0, 2.0f);
    }
    GpText t = {};
    t.font = GP_FONT_TITLE;
    t.size = on_join ? 34.0f : 40.0f;
    t.r = GOLD[0]; t.g = GOLD[1]; t.b = GOLD[2]; t.a = 1.0f;
    t.shadow = 0.9f;
    t.align = on_join ? GP_ALIGN_CENTRE : GP_ALIGN_LEFT;
    gp_text(on_join ? mid_x + 0.5f * PEN(t.size) : x0, on_join ? 350.0f : SV_TITLE_Y,
            s_sv.quick ? gp_tr(N_("Quick Match")) : gp_tr(N_("Servers")), &t);
    if (!s_sv.quick && (s_sv.state == LOBBY_OK || s_sv.count)) {
        char tot[96];
        GpText tt = t;
        tt.size = on_join ? 21.0f : 26.0f;
        tt.align = GP_ALIGN_RIGHT;
        snprintf(tot, sizeof tot, gp_tr(N_("Active players: %d")), s_sv.total);
        gp_text(on_join ? (narrow ? gr - 12.0f : gr + 10.0f) : x1, on_join ? 342.0f : SV_TITLE_Y - 12.0f, tot, &tt);
    }
    if (on_join) {                      /* on the bottom plate, inside its rims */
        gp_prompts_y(-346.0f);
        gp_prompts_x(0.5f * (gl + gr));
        gp_prompts_fit(gr - gl - 44.0f);
        gp_prompts_bright();
    }
    if (s_sv.quick) {                   /* Quick Match: one line on the glass, B */
        char line[96];
        GpText qt = t;
        qt.font = GP_FONT_PAGE;
        qt.size = 32.0f;
        qt.align = GP_ALIGN_CENTRE;
        qt.r = DIM[0]; qt.g = DIM[1]; qt.b = DIM[2];
        if (s_sv.view == SV_QUICK)
            snprintf(line, sizeof line, "%s", gp_tr(N_("Looking for games...")));
        else
            snprintf(line, sizeof line, gp_tr(N_("Joining %s...")), joining_name());
        fit_text(0.5f * (x0 + x1), 40.0f, line, &qt, W - 40.0f);
        static const int qb[1] = { GP_BTN_B };
        const char *qw[1] = { gp_tr(N_("Back")) };
        gp_prompts(qb, qw, 1);
        return 1;
    }

    /* Columns (round 4): Name, Map, Game Mode (left-aligned); Players, Ping, Version, Status, Region, Bots, Pass.
     * (centred). A column title's click sorts by it (again: the other way); the sorted one has an arrow. Centred
     * columns' widths stop short of their neighbours (titles ran together in the first shots). */
    /* The star's (or the clock's) place is before the name. */
    const float cx_star = x0 + 11.0f, cx_name = x0 + 46.0f;
    const float cx_map = x0 + (narrow ? 0.245f : 0.217f) * W, cx_mode = x0 + (narrow ? 0.405f : 0.362f) * W;
    const float cc_players = x0 + (narrow ? 0.590f : 0.532f) * W, cc_ping = x0 + (narrow ? 0.667f : 0.602f) * W;
    const float cc_version = x0 + (narrow ? 0.745f : 0.677f) * W, cc_status = x0 + (narrow ? 0.833f : 0.772f) * W;
    const float cc_region = x0 + 0.859f * W, cc_bots = x0 + (narrow ? 0.909f : 0.919f) * W;
    const float cc_pass = x0 + (narrow ? 0.966f : 0.970f) * W;
    const float w_name = cx_map - cx_name - 12.0f, w_map = cx_mode - cx_map - 12.0f;
    const float w_mode = cc_players - (narrow ? 0.040f : 0.036f) * W + PEN(23.0f) - cx_mode - 8.0f;
    const float w_players = (narrow ? 0.080f : 0.070f) * W, w_num = 0.062f * W;
    const float w_ver = 0.077f * W, w_status = (narrow ? 0.080f : 0.104f) * W;
    const float w_tiny = (narrow ? 0.053f : 0.048f) * W, w_region = 0.060f * W;
    const ImVec2 m = io.MousePos;
    const bool moved = m.x != s_sv.last_mx || m.y != s_sv.last_my;
    s_sv.last_mx = m.x;
    s_sv.last_my = m.y;
    GpText ht = t;
    ht.font = GP_FONT_PAGE;
    ht.size = on_join ? 21.0f : 24.0f;
    struct Head { int sc; float x; float w; int centred; const char *word; };
    const Head heads[] = {
        { SC_NAME, cx_name, w_name, 0, gp_tr(N_("Name")) },
        { SC_MAP, cx_map, w_map, 0, gp_tr(N_("Map")) },
        { SC_MODE, cx_mode, w_mode, 0, gp_tr(N_("Game Mode")) },
        { SC_PLAYERS, cc_players, w_players, 1, gp_tr(N_("Players")) },
        { SC_PING, cc_ping, w_num, 1, gp_tr(N_("Ping")) },
        { SC_VERSION, cc_version, w_ver, 1, gp_tr(N_("Version")) },
        { SC_STATUS, cc_status, w_status, 1, gp_tr(N_("Status")) },
        { SC_REGION, cc_region, w_region, 1, gp_tr(N_("Region")) },
        { -1, cc_bots, w_tiny, 1, gp_tr(N_("Bots")) },
        { -1, cc_pass, w_tiny, 1, gp_tr(N_("Pass.")) },
    };
    for (const Head &hd : heads) {
        if (narrow && hd.sc == SC_REGION)
            continue;
        const bool sorted = hd.sc >= 0 && hd.sc == s_sort;
        ht.r = sorted ? 1.0f : GOLD[0];
        ht.g = sorted ? 1.0f : GOLD[1];
        ht.b = sorted ? 1.0f : GOLD[2];
        ht.align = hd.centred ? GP_ALIGN_CENTRE : GP_ALIGN_LEFT;
        fit_text(hd.x, head_t, hd.word, &ht, hd.w);
        if (sorted) {                   /* the arrow over the title (the game's font has none) */
            const float ax = hd.centred ? hd.x : hd.x + 12.0f, ay = head_t + (on_join ? 17.0f : 21.0f), s = on_join ? 4.5f : 6.0f;
            ImVec2 p[3];
            gp_to_px(ax - s, s_sort_desc ? ay + s : ay - s * 0.6f, &p[0].x, &p[0].y);
            gp_to_px(ax + s, s_sort_desc ? ay + s : ay - s * 0.6f, &p[1].x, &p[1].y);
            gp_to_px(ax, s_sort_desc ? ay - s * 0.6f : ay + s, &p[2].x, &p[2].y);
            dl->AddTriangleFilled(p[0], p[1], p[2], rgba(1.0f, 0.86f, 0.45f, 1.0f));
        }
        if (hd.sc >= 0 && live && s_sv.view == SV_LIST && ImGui::IsMouseClicked(0)) {
            ImVec2 a, b;
            const float l = hd.centred ? hd.x - 0.5f * hd.w : hd.x - 6.0f, r = hd.centred ? hd.x + 0.5f * hd.w : hd.x + hd.w;
            rect_px(l, head_t + 18.0f, r, head_y + 2.0f, &a, &b);
            if (m.x >= a.x && m.x <= b.x && m.y >= a.y && m.y <= b.y) {
                sort_pick(hd.sc, 1);
                gp_sound(GP_CUE_MOVE);
            }
        }
    }
    {
        ImVec2 a, b;
        rect_px(x0, head_y + 2.0f, x1, head_y, &a, &b);
        dl->AddRectFilled(a, b, rgba(GOLD[0], GOLD[1], GOLD[2], 0.45f));
    }
    GpText rt = ht;
    rt.font = GP_FONT_TEXT;
    rt.size = on_join ? 23.0f : SV_TEXT;
    rt.align = GP_ALIGN_LEFT;
    /* Not under the Filters panel or the pop-up: the kit's words draw over our boxes (first shots 2026-12-14). */
    const bool rows_shown = s_sv.view != SV_FILTERS && s_sv.view != SV_POPUP;
    for (int k = 0; rows_shown && k < SV_ROWS && s_sv.top + k < count; k++) {
        const int i = s_sv.top + k;
        const LobbyGame *g = &s_sv.games[i];
        const float top = row0 - SV_ROW_H * (float)k, mid = top - 0.5f * SV_ROW_H;
        ImVec2 a, b;
        rect_px(x0 - 6.0f, top, x1 + 6.0f, top - SV_ROW_H + 4.0f, &a, &b);
        const bool over = m.x >= a.x && m.x <= b.x && m.y >= a.y && m.y <= b.y;
        if (live && s_sv.view == SV_LIST && over && moved && s_sv.sel != i) {
            s_sv.sel = i;
            strcpy_s(s_sv.sel_id, sizeof s_sv.sel_id, g->id);
            gp_sound(GP_CUE_MOVE);
        }
        if (live && s_sv.view == SV_LIST && over && ImGui::IsMouseClicked(0)) {
            s_sv.sel = i;
            strcpy_s(s_sv.sel_id, sizeof s_sv.sel_id, g->id);
            ImVec2 sa, sb;
            rect_px(x0 - 6.0f, top, cx_name - 4.0f, top - SV_ROW_H + 4.0f, &sa, &sb);
            if (m.x <= sb.x)
                star_toggle(g);         /* on the star's place: a favourite, no join */
            else
                sv_pick(i);
        }
        const bool lit = s_sv.sel == i;
        if (lit) {
            dl->AddRectFilled(a, b, rgba(0.16f, 0.32f, 0.48f, 0.85f), 8.0f);
            dl->AddRect(a, b, rgba(1.0f, 0.86f, 0.45f, 1.0f), 8.0f, 0, 2.5f);
        } else if (k % 2) {
            dl->AddRectFilled(a, b, rgba(0.05f, 0.09f, 0.15f, 0.55f), 8.0f);
        }
        const bool grey = other_version(g) != 0;    /* round 4: another version, greyed (A refused) */
        rt.r = grey ? 0.50f : lit ? 1.0f : DIM[0];
        rt.g = grey ? 0.52f : lit ? 1.0f : DIM[1];
        rt.b = grey ? 0.55f : lit ? 1.0f : DIM[2];
        const float ty = top - (on_join ? 24.0f : 26.0f);   /* the words' middle on the box's (seen on screen) */
        rt.align = GP_ALIGN_LEFT;
        if (tags_find(&s_fav, g->srv) >= 0)
            draw_star(cx_star, mid + 1.0f, 10.5f, rgba(1.0f, 0.80f, 0.30f, grey ? 0.5f : 1.0f), true);
        else if (tags_find(&s_recent, g->srv) >= 0 && !(over && m.x <= b.x && s_sv.view == SV_LIST && lit && !s_sv.pad_last))
            draw_clock(cx_star, mid + 1.0f, 8.0f, rgba(DIM[0], DIM[1], DIM[2], grey ? 0.4f : 0.75f));
        else if (over && lit && !s_sv.pad_last && g->srv[0])
            draw_star(cx_star, mid + 1.0f, 10.5f, rgba(1.0f, 0.80f, 0.30f, 0.7f), false);   /* the mouse: click it */
        fit_text(cx_name, ty, g->name[0] ? g->name : g->map, &rt, w_name);
        fit_text(cx_map, ty, g->map, &rt, w_map);
        fit_text(cx_mode, ty, mode_words(g->mode), &rt, w_mode);
        char pl[24], ping[16], st[48];
        snprintf(pl, sizeof pl, "%d/%d", g->players, g->max);
        rt.align = GP_ALIGN_CENTRE;
        fit_text(cc_players, ty, pl, &rt, w_players);
        if (g->ping >= 0)
            snprintf(ping, sizeof ping, "%d", g->ping);
        else
            strcpy_s(ping, sizeof ping, "-");
        {                               /* the lobby's estimate from the two places: paler than a measured one */
            GpText pt = rt;
            if (!g->measured)
                pt.a = 0.62f;
            fit_text(cc_ping, ty, ping, &pt, w_num);
        }
        fit_text(cc_version, ty, g->version[0] ? g->version : "-", &rt, w_ver);
        if (narrow && g->state == LOBBY_STATE_MATCH && g->left >= 0)
            snprintf(st, sizeof st, "%d:%02d", g->left / 60, g->left % 60);
        else if (g->state == LOBBY_STATE_MATCH && g->left >= 0)
            snprintf(st, sizeof st, "%s %d:%02d", gp_tr(N_("In match")), g->left / 60, g->left % 60);
        else
            snprintf(st, sizeof st, "%s", g->state == LOBBY_STATE_MATCH ? gp_tr(N_("In match"))
                     : g->state == LOBBY_STATE_LOBBY ? narrow ? gp_tr(N_("Lobby")) : gp_tr(N_("In lobby")) : "-");
        fit_text(cc_status, ty, st, &rt, w_status);
        if (!narrow)
            fit_text(cc_region, ty, g->region[0] ? g->region : "-", &rt, w_region);
        const ImU32 mark = grey ? rgba(0.50f, 0.52f, 0.55f, 1.0f)
                         : lit ? rgba(1.0f, 0.86f, 0.45f, 1.0f) : rgba(DIM[0], DIM[1], DIM[2], 1.0f);
        if (g->bots)                    /* Bots: a tick when the game has bots on, empty without */
            draw_tick(cc_bots, mid, 11.0f, mark);
        if (g->password) {              /* Pass.: a ticked box when the game has a password */
            ImVec2 ba, bb;
            rect_px(cc_pass - 13.0f, mid + 13.0f, cc_pass + 13.0f, mid - 13.0f, &ba, &bb);
            dl->AddRect(ba, bb, mark, 3.0f, 0, 2.0f);
            draw_tick(cc_pass, mid, 8.5f, mark);
        }
    }
    if (count > SV_ROWS) {              /* more below / above: a thin bar at the right */
        ImVec2 a, b;
        const float span = SV_ROW_H * SV_ROWS, y0 = row0 - span * (float)s_sv.top / (float)count;
        rect_px(x1 + 4.0f, y0, x1 + 9.0f, y0 - span * (float)SV_ROWS / (float)count, &a, &b);
        dl->AddRectFilled(a, b, rgba(GOLD[0], GOLD[1], GOLD[2], 0.7f), 2.0f);
    }

    /* A line in the middle when there are no rows; notes under the panel. */
    GpText st = rt;
    st.font = GP_FONT_PAGE;
    st.size = 28.0f;
    st.align = GP_ALIGN_CENTRE;
    st.r = DIM[0]; st.g = DIM[1]; st.b = DIM[2];
    if (!count) {
        const char *line = s_sv.state == LOBBY_UNSUPPORTED ? gp_tr(N_("The server browser needs libcurl, which this PC doesn't have."))
                         : s_sv.state == LOBBY_ERROR ? gp_tr(N_("Could not reach the server list"))
                         : s_sv.hidden ? gp_tr(N_("Every game is hidden by the filters (X)"))
                         : s_sv.state == LOBBY_OK ? gp_tr(N_("No public games right now"))
                         : gp_tr(N_("Looking for games..."));
        fit_text(mid_x, 120.0f, line, &st, W - 40.0f);
    } else if (s_sv.state == LOBBY_ERROR) {
        st.size = 22.0f;
        st.r = 1.0f; st.g = 0.58f; st.b = 0.30f;
        fit_text(mid_x, bottom - 10.0f, gp_tr(N_("Could not reach the server list")), &st, W);
    }
    if (s_sv.view == SV_CODE || s_sv.view == SV_CONNECT) {
        char line[96];
        st.size = 26.0f;
        st.r = 0.95f; st.g = 0.95f; st.b = 0.95f;
        if (s_sv.view == SV_CODE)
            snprintf(line, sizeof line, "%s", gp_tr(N_("Getting the game's room code...")));
        else
            snprintf(line, sizeof line, gp_tr(N_("Joining %s...")), joining_name());
        fit_text(mid_x, bottom - 10.0f, line, &st, W);
    } else if (s_sv.note[0] && GetTickCount() - s_sv.note_at < SV_NOTE_MS) {
        st.size = 24.0f;
        st.r = 1.0f; st.g = 0.58f; st.b = 0.30f;
        fit_text(mid_x, bottom - 10.0f, s_sv.note, &st, W);
    }

    if (s_sv.view == SV_POPUP) {
        /* the refusal over the list: a dark box, the line and OK (A, a click; B too) */
        static const char *answers[1];
        ImVec2 a, b;
        answers[0] = gp_tr(N_("OK"));
        rect_px(-420.0f, 140.0f, 420.0f, -245.0f, &a, &b);     /* the line and OK inside (seen on screen) */
        dl->AddRectFilled(a, b, rgba(0.02f, 0.04f, 0.08f, 0.96f), 14.0f);
        dl->AddRect(a, b, rgba(GOLD[0], GOLD[1], GOLD[2], 0.8f), 14.0f, 0, 2.0f);
        if (gp_choice(&s_sv.popup, s_sv.popup_text, answers, 1) != GP_CHOICE_NONE) {
            if (on_join)
                online_menus_join_stop();   /* round 4: the game stays on its Join page under the list */
            else
                online_menus_join_back();   /* the game back on the Online menu, the cursor on Servers */
            lobby_list_refresh();
            s_sv.view = SV_LIST;
            s_sv.opened = now - 0.1;    /* no input this frame and the next few (the OK's A) */
            fprintf(stderr, "[SERVERS] the pop-up's OK: back to the list\n");
            fflush(stderr);
        }
        return 1;
    }
    if (s_sv.view == SV_CONNECT) {
        static const int back[1] = { GP_BTN_B };
        const char *bw[1] = { gp_tr(N_("Back")) };
        gp_prompts(back, bw, 1);
        return 1;
    }
    if (s_sv.view == SV_FILTERS) {
        filters_panel(dl, now);
        return 1;
    }
    static const int buttons[6] = { GP_BTN_A, GP_BTN_LB_F, GP_BTN_X, GP_BTN_Y, GP_BTN_TABS, GP_BTN_B };
    const char *words[6] = { gp_tr(N_("Join")), gp_tr(N_("Favourite")), gp_tr(N_("Filters")), gp_tr(N_("Refresh")),
                             gp_tr(N_("Sort")), gp_tr(N_("Back")) };
    if (narrow && count) {              /* a 4:3 picture: no Refresh (the list renews itself), the words bigger */
        static const int few[5] = { GP_BTN_A, GP_BTN_LB_F, GP_BTN_X, GP_BTN_TABS, GP_BTN_B };
        const char *fw[5] = { words[0], words[1], words[2], words[4], words[5] };
        gp_prompts(few, fw, 5);
    } else
        gp_prompts(count ? buttons : buttons + 2, count ? words : words + 2, count ? 6 : 4);
    return 1;
}

/* ---- X Configure's password keyboard (to-do 367: the row's A, or On with no password yet) ------------------- */

static GpKeyboard s_pw_keys;
static volatile LONG s_pw_fresh;

static int pw_page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_pw_fresh, 0)) {
        char now[GP_KEYS_MAX + 1];
        online_menus_host_password(now, sizeof now);
        gp_keyboard_open(&s_pw_keys, now, GP_KEYS_MAX);
    }
    veil();
    gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);
    s_pw_keys.mask = online_menus_streamer();
    const int k = keys_frame(&s_pw_keys, gp_tr(N_("Password")));
    if (k == GP_KEYS_DONE) {
        char pw[GP_KEYS_MAX + 1];
        clean_password(s_pw_keys.text, pw, sizeof pw);
        online_menus_password_typed(pw);
        return 0;
    }
    return k == GP_KEYS_BACK ? 0 : 1;
}

/* ---- Configure Game's preset name keyboard (to-do 512: Presets > Save Current Settings) ---------------------- */

static GpKeyboard s_ps_keys;
static volatile LONG s_ps_fresh;

static int preset_page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_ps_fresh, 0)) {
        char now[32];
        online_menus_preset_name(now, sizeof now);
        gp_keyboard_open(&s_ps_keys, now, NAME_MAX);
    }
    veil();
    gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);
    const int k = keys_frame(&s_ps_keys, gp_tr(N_("Preset Name")));
    if (k == GP_KEYS_DONE) {
        if (online_menus_preset_typed(s_ps_keys.text))
            return 0;
        snprintf(s_ps_keys.note, sizeof s_ps_keys.note, "%s", gp_tr(N_("The name needs a letter or a digit")));
        s_ps_keys.note_bad = 1;
        gp_sound(GP_CUE_CANT);
    }
    return k == GP_KEYS_BACK ? 0 : 1;
}

extern "C" int server_browser_open_preset(void)
{
    InterlockedExchange(&s_ps_fresh, 1);
    if (!game_page_open(preset_page, NULL, "preset name")) {
        InterlockedExchange(&s_ps_fresh, 0);
        return 0;
    }
    return 1;
}

/* ---- opening, the console ------------------------------------------------------------------------- */

static int open_list(int on_join, int quick)
{
    InterlockedExchange(&s_sv_join, on_join);
    InterlockedExchange(&s_sv_quick, quick);
    InterlockedExchange(&s_sv_fresh, 1);
    InterlockedExchange(&s_sv_pick, -1);
    if (!game_page_open(list_page, NULL, "servers")) {
        InterlockedExchange(&s_sv_fresh, 0);
        InterlockedExchange(&s_sv_join, 0);
        return 0;
    }
    fprintf(stderr, "[SERVERS] %s (lobby %s%s)\n", quick ? "Quick Match" : "the Servers page",
            lobby_supported() ? "on" : "not on this system", on_join ? ", on the Join page" : "");
    fflush(stderr);
    return 1;
}

extern "C" int server_browser_open_list(int quick)
{
    return open_list(0, quick);
}

extern "C" int server_browser_open_list_join(int quick)
{
    return open_list(1, quick);
}

extern "C" int server_browser_on_join(void)
{
    return s_sv_join && game_page_is(list_page);
}

extern "C" int server_browser_open_name(void)
{
    InterlockedExchange(&s_nm_fresh, 1);
    if (!game_page_open(name_page, NULL, "server name")) {
        InterlockedExchange(&s_nm_fresh, 0);
        return 0;
    }
    return 1;
}

extern "C" int server_browser_open_password(void)
{
    InterlockedExchange(&s_pw_fresh, 1);
    if (!game_page_open(pw_page, NULL, "password")) {
        InterlockedExchange(&s_pw_fresh, 0);
        return 0;
    }
    return 1;
}

extern "C" int server_browser_up(void)
{
    return game_page_is(list_page) || game_page_is(name_page) || game_page_is(pw_page) || game_page_is(preset_page);
}

extern "C" int server_browser_type(const char *text)
{
    int n = 0;
    if (!server_browser_up() || GetTickCount() - (DWORD)s_keys_up > 500u)
        return -1;
    AcquireSRWLockExclusive(&s_typed_lock);
    size_t len = strlen(s_typed);
    for (; text && *text && len + 1 < sizeof s_typed; text++, n++)
        s_typed[len++] = *text;
    s_typed[len] = 0;
    ReleaseSRWLockExclusive(&s_typed_lock);
    return n;
}

extern "C" int server_browser_enter(void)
{
    if (!server_browser_up() || GetTickCount() - (DWORD)s_keys_up > 500u)
        return 0;
    InterlockedExchange(&s_typed_enter, 1);
    return 1;
}

extern "C" int server_browser_info(char *out, size_t n)
{
    size_t k = 0;
    if (!n)
        return 0;
    out[0] = 0;
    AcquireSRWLockExclusive(&s_sv_lock);
    if (!game_page_is(list_page))
        k += (size_t)snprintf(out + k, n - k, "The Servers page is not up.");
    else {
        k += (size_t)snprintf(out + k, n - k, "Servers: %d game(s), %d active player(s), list %s", s_sv_shown_n,
                              s_sv_shown_total, s_sv_shown_state == LOBBY_OK ? "ok" : s_sv_shown_state == LOBBY_BUSY
                              ? "loading" : s_sv_shown_state == LOBBY_ERROR ? "no answer" : "-");
        for (int i = 0; i < s_sv_shown_n && k + 1 < n; i++) {
            const LobbyGame *g = &s_sv_shown[i];
            k += (size_t)snprintf(out + k, n - k, "\n%d: %s | %s | %s | %d/%d | bots %s | pass %s | ping %d%s | %s | %s"
                                  " | %s %d s%s%s", i, g->name, g->map, g->mode, g->players, g->max, g->bots ? "yes" : "no",
                                  g->password ? "yes" : "no", g->ping, g->measured ? " measured" : "",
                                  g->version[0] ? g->version : "-",
                                  g->region[0] ? g->region : "-", g->state == LOBBY_STATE_MATCH ? "match"
                                  : g->state == LOBBY_STATE_LOBBY ? "lobby" : "-", g->left,
                                  tags_find(&s_fav, g->srv) >= 0 ? " | favourite" : "",
                                  tags_find(&s_recent, g->srv) >= 0 ? " | played" : "");
            if (k >= n)
                k = n - 1;
        }
    }
    ReleaseSRWLockExclusive(&s_sv_lock);
    return 1;
}

extern "C" int server_browser_pick(int row)
{
    if (!game_page_is(list_page) || row < 0)
        return 0;
    InterlockedExchange(&s_sv_pick, row);
    return 1;
}

extern "C" void server_browser_tick(void)
{
    if (s_sv_watching && !game_page_is(list_page)) {    /* closed another way (F2, a load) */
        InterlockedExchange(&s_sv_watching, 0);
        lobby_list_watch(0);
    }
}
