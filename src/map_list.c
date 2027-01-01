/*
 * The map list's heading and the slide between the original maps and ours (to-do 444, SPEC 10.13).
 *
 * The user 2026-12-25: "When selecting maps, on the map list at the top of the list, show the word "Original" for the original map list
 * with a right arrow next to it. When this arrow is clicked/right is pressed, it should smoothly shift over to the "Berri" map list."
 *
 * The game draws a list's rows into a 256 x 256 texture (0x0020C870; -128..128, y down) and wraps it round the glass, so what is moved
 * sideways there runs round the glass. The heading is a text of ours in the same texture, with the "<" and ">" of the game's own "< Emily >"
 * row. When the side changes both lists are drawn for SLIDE_S: the new one's rows by the game, each moved by row_begin, the old one's by us,
 * from what was kept of them in their last frame. The list itself (which rows, the cursor) is custom_maps.c's.
 */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "game_modes.h"                 /* gm_tr */
#include "map_list.h"
#include "ui_text.h"

extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);

#define TEXT_X      0x00807650u         /* the text about to be drawn: x, y, x again */
#define TEXT_X2     0x00807658u
#define TEXT_Y      0x00807654u
#define TEXT_END    0x008076A4u         /* where its line ends: a centred text stands between the two */
#define TEXT_SX     0x0080765Cu         /* its scales */
#define TEXT_SY     0x00807660u
#define TEXT_RGBA   0x00807664u
#define LIST_ID     0x006BD4BCu         /* the list on the glass */
#define LIST_IN     0x006BD4CCu         /* 0..1, how far it has come in (the game's own slide between two menus) */
#define SCROLL_Y    0x00849918u         /* a list with more rows than fit: where row 0 is, on its way to its place */
#define SCROLL_V    0x00849920u
#define CENTRE      0x00849910u
#define PITCH       0x006BD4C4u
#define COUNT       0x007768D4u
#define FITS        0x006BD4C8u

#define SLIDE_S     s_look[3]
#define WIDTH       256.0f              /* one glass */
#define HEAD_Y      s_look[0]
#define HEAD_SX     s_look[1]
#define HEAD_SY     s_look[2]
#define ARROW       1.5f                /* the arrow beside the word: so much larger */
#define GAP         9.0f
#define ROW_GONE    (-92.0f)            /* rows this high would lie under the heading: faded out from ROW_FADE up */
#define ROW_FADE    (-72.0f)
#define COL_HEAD    0xFF00AFFFu         /* a, b, g, r: the panels' orange */
#define COL_LIT     0xFFA0E6FFu

#define ROWS        12
#define LETTERS     64
/* The heading's y and scales, the slide in seconds, how far the "Configure" line goes up to make room for it (the glass is 2900 high). Tests:
 * RECOMP_MAPLIST_LOOK=<those five, ':' between>. */
static float s_look[5] = { -106.0f, 0.62f, 0.95f, 0.38f, 230.0f };

typedef struct { uint16_t t[LETTERS]; float y, sx, sy; uint32_t rgba; } Row;
typedef struct { Row r[ROWS]; int n; } Rows;

static uint32_t s_id = 0xFFFFFFFFu;     /* the map list's menu id */
static DWORD s_ran;
static int s_side, s_both;
static Rows s_kept[2], s_now;           /* each side's rows as last drawn, the frame's */
static int s_on, s_first, s_snap;       /* inside its draw; no row yet; the scroll goes to its place at once */
static int s_dir;                       /* the slide: 1 to the right-hand list, -1 back, 0 none */
static float s_p = 1.0f, s_shift;       /* how far it is; what the frame's rows are moved by */
static float s_box[4];
static int s_box_ok;
static uint32_t s_page;                 /* guest: the two headings, then a row's text */
static volatile LONG s_lit;

void conker_MapListHeadLit(int on) { InterlockedExchange(&s_lit, on != 0); }

static double now_s(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)f.QuadPart;
}

static float ease(float t) { return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t); }

static void wide(uint32_t at, const char *p)    /* UTF-8 as the game's wide text */
{
    int i;
    for (i = 0; i < LETTERS - 1 && *p; i++) {
        uint32_t c = (unsigned char)*p++;
        int more = c >= 0xF0u ? 3 : c >= 0xE0u ? 2 : c >= 0xC0u ? 1 : 0;
        for (c &= more == 3 ? 0x07u : more == 2 ? 0x0Fu : more ? 0x1Fu : 0x7Fu; more && (*p & 0xC0) == 0x80; more--)
            c = c << 6 | ((unsigned char)*p++ & 0x3Fu);
        MEM16(at + 2u * (uint32_t)i) = (uint16_t)c;
    }
    MEM16(at + 2u * (uint32_t)i) = 0;
}

void map_list_run(uint32_t id, int side, int both)
{
    const DWORD now = GetTickCount();
    if (now - s_ran > 500u || id != s_id) {             /* the list has just opened: nothing slides */
        s_dir = 0;
        s_p = 1.0f;
        s_kept[0].n = s_kept[1].n = 0;
        s_side = side;
        s_snap = 0;
    } else if (side != s_side) {
        s_p = s_dir ? 1.0f - s_p : 0.0f;                /* turned round half way: from where they are */
        s_side = side;
        s_dir = side ? 1 : -1;
        s_snap = 1;
    }
    s_id = id;
    s_ran = now;
    s_both = both;
}

int map_list_sliding(void) { return s_on && s_dir != 0; }

static int up(void) { return s_both && MEM32(LIST_ID) == s_id && GetTickCount() - s_ran <= 250u; }

float map_list_hint_up(void) { return up() ? s_look[4] : 0.0f; }

int map_list_draw_begin(void)
{
    static double last;
    const double now = now_s(), dt = now - last;

    last = now;
    s_on = 0;
    s_box_ok = 0;
    if (!up())
        return 0;
    if (!s_page) {
        const char *e = getenv("RECOMP_MAPLIST_LOOK");
        if (!(s_page = xbox_ContiguousAlloc(4096, 4096)))
            return 0;
        if (e)
            sscanf(e, "%f:%f:%f:%f:%f", &s_look[0], &s_look[1], &s_look[2], &s_look[3], &s_look[4]);
    }
    s_on = s_first = 1;
    s_now.n = 0;
    if (s_dir) {                        /* by the clock, the same at every frame rate; a long frame (a load) is no jump */
        s_p += (float)(dt > 0.05 ? 0.05 : dt) / SLIDE_S;
        if (s_p >= 1.0f) {
            s_p = 1.0f;
            s_dir = 0;
        }
    }
    s_shift = s_dir ? (float)s_dir * WIDTH * (1.0f - ease(s_p)) : 0.0f;
    if (s_snap) {                       /* the other list's place up and down was another: this one doesn't roll there */
        s_snap = 0;
        if ((int)MEM32(COUNT) > (int)MEM32(FITS)) {
            MEMF(SCROLL_Y) = -MEMF(PITCH) * (1.25f * (float)(int)MEM32(CENTRE) + 0.5f);
            MEMF(SCROLL_V) = 0.0f;
        }
    }
    return 1;
}

void map_list_draw_end(void)
{
    if (s_on && !s_first)
        s_kept[s_side] = s_now;
    s_on = 0;
}

static uint32_t faded(uint32_t rgba, float a)
{
    return (rgba & 0x00FFFFFFu) | (uint32_t)((float)(rgba >> 24) * (a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a) + 0.5f) << 24;
}

static float row_shown(float y) { return (y - ROW_GONE) / (ROW_FADE - ROW_GONE); }

/* "Original >", "< Berri": the word and its arrow, larger, as one in the middle. */
static void heading(int side, float dx, float box[4])
{
    static float word[2][4], arrow[2][4];               /* measured once a side: drawn see-through in the middle, y 0 */
    static char said[96];
    const char *const t = side ? "Berri" : gm_tr(N_("Original"));
    const uint32_t at = s_page + 0x100u * (uint32_t)side, ar = at + 0x80u;
    const uint32_t c = faded(s_lit && box ? COL_LIT : COL_HEAD, MEMF(LIST_IN));
    float w, a, x, y, wx, ax, b[4];
    if (!side && strcmp(said, t)) {                     /* another language */
        snprintf(said, sizeof said, "%s", t);
        word[0][2] = word[0][0] = 0.0f;
    }
    wide(at, t);
    wide(ar, side ? "<" : ">");
    if (!(word[side][2] > word[side][0])) {
        conker_GlassText(at, 0.0f, 0.0f, HEAD_SX, HEAD_SY, 0u, word[side]);
        conker_GlassText(ar, 0.0f, 0.0f, HEAD_SX * ARROW, HEAD_SY * ARROW, 0u, arrow[side]);
    }
    w = word[side][2] - word[side][0];
    a = arrow[side][2] - arrow[side][0];
    x = -0.5f * (w + GAP + a);                          /* the pair's left end */
    wx = side ? x + a + GAP : x;
    ax = side ? x : x + w + GAP;
    y = HEAD_Y + 0.5f * (word[side][1] + word[side][3]) - 0.5f * (arrow[side][1] + arrow[side][3]);
    conker_GlassText(at, dx + wx - word[side][0], HEAD_Y, HEAD_SX, HEAD_SY, c, box);
    conker_GlassText(ar, dx + ax - arrow[side][0], y, HEAD_SX * ARROW, HEAD_SY * ARROW, c, b);
    if (box) {                                          /* a click on either */
        if (b[0] < box[0]) box[0] = b[0];
        if (b[1] < box[1]) box[1] = b[1];
        if (b[2] > box[2]) box[2] = b[2];
        if (b[3] > box[3]) box[3] = b[3];
    }
}

/* Before the frame's first row: the heading, and in a slide the list that goes. */
static void ours(void)
{
    const Rows *k = &s_kept[!s_side];
    int i;
    heading(s_side, s_shift, s_box);
    s_box_ok = !s_dir && s_box[2] > s_box[0];
    if (!s_dir)
        return;
    heading(!s_side, s_shift - (float)s_dir * WIDTH, NULL);
    for (i = 0; i < k->n; i++) {
        const uint32_t at = s_page + 0x200u;
        memcpy((void *)XBOX_PTR(at), k->r[i].t, sizeof k->r[i].t);
        conker_GlassText(at, s_shift - (float)s_dir * WIDTH, k->r[i].y, k->r[i].sx, k->r[i].sy, faded(k->r[i].rgba, row_shown(k->r[i].y)), NULL);
    }
}

static uint32_t s_rgba;                 /* the row's own colour and line's end, back after it */
static float s_end;

void map_list_row_begin(uint32_t text, int first_line)
{
    float y;
    if (!s_on)
        return;
    if (s_first) {
        s_first = 0;
        ours();
    }
    y = MEMF(TEXT_Y);
    s_rgba = MEM32(TEXT_RGBA);
    if (first_line && s_now.n < ROWS && row_shown(y) > 0.0f && y < 140.0f) {
        Row *r = &s_now.r[s_now.n++];
        memcpy(r->t, (const void *)XBOX_PTR(text), sizeof r->t);
        r->t[LETTERS - 1] = 0;
        r->y = y;
        r->sx = MEMF(TEXT_SX);
        r->sy = MEMF(TEXT_SY);
        r->rgba = s_rgba;
    }
    MEMF(TEXT_X) += s_shift;
    MEMF(TEXT_X2) += s_shift;
    s_end = MEMF(TEXT_END);
    MEMF(TEXT_END) = s_end + s_shift;
    MEM32(TEXT_RGBA) = faded(s_rgba, row_shown(y));
}

void map_list_row_end(void)
{
    if (s_on) {
        MEM32(TEXT_RGBA) = s_rgba;
        MEMF(TEXT_END) = s_end;
    }
}

int map_list_head_dir(float box[4])
{
    if (!s_box_ok)
        return 0;
    memcpy(box, s_box, sizeof s_box);
    return s_side ? -1 : 1;
}
