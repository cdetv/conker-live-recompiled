/* Options in the multiplayer Welcome menu (to-do 375; mp_options_menu.h). Step 1 of the plan (2026-12-06 night): the
 * entry, the category list, Multiplayer and Sound in the game's own lists; Display, Graphics (later steps) and
 * Controls (staying ours) open our pages of the multiplayer set.
 *
 * The user (2026-12-05 night): "On that multiplayer main menu, add "Options" under profiles, that contains the same
 * options as our advanced options, containing display options, graphics options, sound options, controls
 * (multiplayer and Controller Options only), and Multiplayer (containing our Kill List Size, Name Tag Size, and
 * Distant Player Models settings). I would like these menus to use the systems used by multiplayer menu menu as its
 * main form of navigation." (the left-out rows: mp_options_rows.cpp, advanced_menu.cpp MP_SET_SKIP)
 *
 * The game's pieces (Ghidra 2026-12-06; mp_profile_menu.c for the Welcome menu):
 *  - Welcome's item tables {text index, handler, 0} (0x0075E760, and 0x0075E718 with downloaded content) lose Xbox
 *    Live (and System Link) once (recomp_manual.c sub_00236030_enter), which leaves a free slot at each end: Options
 *    goes there, text index 0xC9 (Xbox Live's, unused once cut; pointed at "Options" only while Welcome is drawn),
 *    handler Profiles' own 0x00236330 (state 0x13 with the panes opening): after the dispatcher a 0 -> 0x13 with the
 *    Welcome cursor [0x008757FD] on Options becomes our state ST_CATS.
 *  - The category list: 0x00240570 (the table list of {key, handler, next state}, as Profile Options), our keys.
 *  - A page: the Configure screen's machinery (mp_configure_menu 0x00290F60): a vector {?, begin, end, cap} of rows
 *    {object, key, "may change" callback, flags} filled by 0x00244870 (esi = the vector, ecx = the row), drawn and
 *    driven by 0x00245E80(&vector, record, &cursor, the menu bits, 0x1F); objects: a picker (vtable 0x005FA124: +8
 *    the value byte, +0xC min, +0xD max, +0xE step, +0xF wrap, +0x10, +0x14) and a checkbox (0x005FA138: +8 the
 *    byte), ours in our block with a reference count that never reaches 0; the callback 0x001E32A0 (mov al,1; ret).
 *    The picker's draw (0x00233F80, wrapped) writes the number: ours write the value's words.
 *  - Back: 0x002423B0 (edi = the next state, bl 0: the game's 0.5 s menu guard; 0 also runs 0x002966D0).
 * Our states 0x30 (the categories) and 0x31 (a page): the dispatcher's switch has no case for them (nothing runs)
 * and its common end runs as for any state; ours runs after it.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "advanced_menu.h"
#include "game_page.h"
#include "hud_colour.h"
#include "mp_options_menu.h"
#include "options.h"
#include "ui_text.h"

#define TEXT_TABLE    0x00849800u
#define MP_STATE      0x00849B84u
#define MENU_BITS     0x00776238u
#define BIT_A         0x10u
#define BIT_B         0x20u
#define GAME_LANGUAGE 0x007FA1DCu
#define MENU_FADE     0x00776220u       /* float: 1.0 while the menus run */
#define MENU_HOLD     0x0075A168u       /* byte: the dispatcher skips the states while set */
#define ST_WELCOME    0x00u
#define ST_LIST       0x13u
#define ST_CATS       0x30u             /* ours: the categories */
#define ST_PAGE       0x31u             /* ours: a category's page (or a heading's, Display / Graphics) */
#define ST_SUBS       0x32u             /* ours: Display / Graphics' headings */
#define CB_NEVER      0x0037DE00u       /* xor al,al; ret (the picker's own A): a greyed row */
#define WELCOME_CURSOR 0x008757FDu
#define TXT_SPARE     0xC9u             /* Xbox Live's text index (cut from Welcome) */
#define H_PROFILES    0x00236330u       /* Welcome's Profiles handler */
#define BAND          0x0084C318u       /* the band's text (64 wide characters) */
#define BAND_OLD      0x0084C6B0u
#define BAND_REFRESH  0x00849930u
#define CB_ALWAYS     0x001E32A0u
#define VT_PICKER     0x005FA124u
#define VT_CHECKBOX   0x005FA138u
#define VT_BUTTON     0x005FA188u       /* the game's button row (+8 its A callback; online_menus.c) */
#define REFS          0x10000000u
#define EMPTY_TEXT    0x005F59F0u       /* L"" (the table lists' third argument) */
#define TRIG_LT       0x4000u           /* a pad record's presses (+8 of [[0x008470FC + 4p] + 8]): LT, RT */
#define TRIG_RT       0x8000u

/* Our block (the game's allocator). */
#define WORD_UNITS    64u
#define N_WORDS       (1 + MPO_CAT_COUNT + MPO_ROWS * 2 + MPO_SUBS)
#define OFF_VEC       0u                /* the rows' vector (16) */
#define OFF_ROW       16u               /* the row being pushed (16) */
#define OFF_CURSORS   32u               /* the categories' cursor (byte), the page's (int), the headings' (byte) */
#define OFF_TABLE     48u               /* the categories' table: 6 x 12 */
#define OFF_SUBTAB    128u              /* the headings' table: (MPO_SUBS + 1) x 12 */
#define OFF_VALUES    336u              /* a byte per row */
#define OFF_OBJS      (OFF_VALUES + 48u)                      /* 0x20 per row */
#define OFF_KEYS      (OFF_OBJS + 0x20u * MPO_ROWS)           /* 24 wide characters per key */
#define N_KEYS        (MPO_CAT_COUNT + MPO_ROWS + MPO_SUBS)
#define OFF_WORDS     (OFF_KEYS + 48u * N_KEYS)
#define BLOCK         (OFF_WORDS + 2u * WORD_UNITS * N_WORDS)

enum { W_OPTIONS = 0, W_CAT0 = 1, W_ROW0 = 1 + MPO_CAT_COUNT, W_VAL0 = 1 + MPO_CAT_COUNT + MPO_ROWS,
       W_SUB0 = 1 + MPO_CAT_COUNT + 2 * MPO_ROWS };

static uint32_t s_block;
static uint32_t s_prev = 0xFFFFFFFFu;
static int s_back;                      /* B this frame (read before the body: its end clears it) */
static uint32_t s_swapped;              /* the text table's 0xC9 entry while ours is in */
static int s_item = -1;                 /* Options' index in the Welcome list drawn now */
static int s_cat = -1;                  /* the page open */
static int s_sub;                       /* Display / Graphics: the heading open */
static MpoPage s_subs_pg;               /* Display / Graphics: the headings (a copy) */

static int has_subs(int cat)
{
    return cat == MPO_CAT_DISPLAY || cat == MPO_CAT_GRAPHICS;
}
static int s_kit;                       /* the page is one of ours (a kit page), opened */
static MpoPage s_pg;                    /* the rows (a copy) */
static uint8_t s_shown[MPO_ROWS];       /* each row's value as we last set or read it */
static int s_pending[MPO_ROWS];         /* changed, not in a snapshot yet */
static int s_lang = -1;                 /* the language the words were written in */
static volatile LONG s_colour_row = -1; /* to-do 545: the HUD Colour row of the page drawn now ... */
static volatile LONG s_colour_at;       /* ... and when (GetTickCount) */

int mp_options_menu_colour_row(void)
{
    const LONG r = s_colour_row;
    return r >= 0 && GetTickCount() - (DWORD)s_colour_at < 200u ? (int)r : -1;
}

static int on(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("RECOMP_MP_OPTIONS");
        v = !(e && *e == '0');
        fprintf(stderr, "[MPOPTIONS] the Welcome menu's Options %s\n", v ? "on" : "off (RECOMP_MP_OPTIONS=0)");
    }
    return v && advanced_menu_ok();
}

static int guest_ok(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u;
}

typedef struct { uint32_t eax, ecx, edx, ebx, esi, edi, ebp, esp; } Regs;
static void regs_save(Regs *r)
{
    r->eax = g_eax; r->ecx = g_ecx; r->edx = g_edx; r->ebx = g_ebx;
    r->esi = g_esi; r->edi = g_edi; r->ebp = g_ebp; r->esp = g_esp;
}
static void regs_restore(const Regs *r)
{
    g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx;
    g_esi = r->esi; g_edi = r->edi; g_ebp = r->ebp; g_esp = r->esp;
}
static void push(uint32_t v)
{
    g_esp -= 4;
    MEM32(g_esp) = v;
}

extern void sub_0024EDF0(void);         /* malloc (cdecl size) */
extern void sub_00240570(void);         /* the table list (wrapped: mp_profile_menu.c) */
extern void sub_00244870(void);         /* a Configure row into the vector */
extern void sub_00245E80(void);         /* the Configure list's draw and input */
extern void sub_002423B0(void);         /* a state change with the menus' guard */
extern void sub_00208AA0(void);         /* the panes */

static uint32_t block(void)
{
    Regs r;
    uint32_t i, k;
    if (s_block)
        return s_block;
    regs_save(&r);
    push(BLOCK);
    push(0);
    sub_0024EDF0();
    s_block = guest_ok(g_eax) ? g_eax : 0;
    regs_restore(&r);
    if (!s_block)
        return 0;
    memset((void *)XBOX_PTR(s_block), 0, BLOCK);
    for (k = 0; k < N_KEYS; k++) {      /* L"RECOMP_MPO_nn": keys no game text has */
        char key[24];
        snprintf(key, sizeof key, "RECOMP_MPO_%02u", k);
        for (i = 0; key[i]; i++)
            MEM16(s_block + OFF_KEYS + 48u * k + 2u * i) = (uint16_t)key[i];
    }
    fprintf(stderr, "[MPOPTIONS] our block %08X (%u bytes)\n", s_block, BLOCK);
    return s_block;
}

static uint32_t key_at(uint32_t k)
{
    return s_block + OFF_KEYS + 48u * k;
}

static void put_wide(uint32_t dst, const char *s, uint32_t max)
{
    const unsigned char *p = (const unsigned char *)s;
    uint32_t n = 0;
    while (*p && n + 1 < max) {
        unsigned c = *p++, more = 0;
        if (c >= 0xF0) { c &= 0x07; more = 3; }
        else if (c >= 0xE0) { c &= 0x0F; more = 2; }
        else if (c >= 0xC0) { c &= 0x1F; more = 1; }
        for (; more && (*p & 0xC0) == 0x80; more--)
            c = (c << 6) | (*p++ & 0x3Fu);
        MEM16(dst + 2u * n++) = (uint16_t)(c > 0xFFFF ? '?' : c);
    }
    MEM16(dst + 2u * n) = 0;
}

static const char *lang_code(void)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    const uint32_t lang = MEM32(GAME_LANGUAGE);
    return lang < 7 ? codes[lang] : "";
}

static uint32_t word_at(int w)
{
    return s_block + OFF_WORDS + 2u * WORD_UNITS * (uint32_t)w;
}

/* Word w = en in the game's language. */
static uint32_t word_set(int w, const char *en)
{
    const uint32_t at = word_at(w);
    put_wide(at, ui_text_in(lang_code(), en), WORD_UNITS);
    return at;
}

/* A row's label; a Mute row's is "Mute %s" with its volume's name, without the name's explanation in brackets. */
static void row_label(int i, const MpoRow *m)
{
    char name[160], b[256], *p;
    if (!m->mute) {
        word_set(W_ROW0 + i, m->label);
        return;
    }
    snprintf(name, sizeof name, "%s", ui_text_in(lang_code(), m->label));
    p = strstr(name, " (");
    if (!p)
        p = strchr(name, '(');
    if (!p)
        p = strstr(name, "\xEF\xBC\x88");  /* a full-width ( */
    if (p && p != name)
        *p = 0;
    snprintf(b, sizeof b, ui_text_in(lang_code(), N_("Mute %s")), name);
    put_wide(word_at(W_ROW0 + i), b, WORD_UNITS);
}

/* The band (the strip's text): the game's way (the old text kept for its slide). */
static void band(uint32_t text)
{
    uint32_t i;
    for (i = 0; i < 64u; i++)
        if (MEM16(BAND + 2u * i) != MEM16(text + 2u * i) || !MEM16(text + 2u * i))
            break;
    if (MEM16(BAND + 2u * i) == MEM16(text + 2u * i))
        return;                         /* the same */
    for (i = 0; i < 64u; i++)
        MEM16(BAND_OLD + 2u * i) = MEM16(BAND + 2u * i);
    MEM8(BAND_REFRESH) = 1;
    for (i = 0; i + 1u < 64u && MEM16(text + 2u * i); i++)
        MEM16(BAND + 2u * i) = MEM16(text + 2u * i);
    MEM16(BAND + 2u * i) = 0;
}

/* A state change the game's way (its 0.5 s guard): 1 = done. */
static int go(uint32_t state)
{
    Regs r;
    uint32_t ok;
    regs_save(&r);
    g_edi = state;
    g_ebx = 0;
    push(0);
    sub_002423B0();
    ok = g_eax & 0xFFu;
    regs_restore(&r);
    return ok != 0;
}

static void panes(uint32_t what)
{
    Regs r;
    regs_save(&r);
    push(what);
    push(0);
    sub_00208AA0();
    regs_restore(&r);
}

/* ---- the Welcome item ------------------------------------------------------------------------- */

/* Options at the end of Welcome's item tables (once each, where the cut left room). */
static void welcome_item(void)
{
    static const struct { uint32_t table, slots; } t[2] = { { 0x0075E718u, 6u }, { 0x0075E760u, 5u } };
    static int done[2];
    int i;
    for (i = 0; i < 2; i++) {
        uint32_t n = 0, a = t[i].table;
        if (done[i])
            continue;
        while (n < t[i].slots && MEM32(a + 12u * n))
            n++;
        if (n == 0 || MEM32(a) == 0xC9u) /* Xbox Live still there (its text is ours to borrow only when cut) */
            continue;
        done[i] = 1;
        if (n + 2u > t[i].slots) {
            fprintf(stderr, "[MPOPTIONS] Welcome table %08X is full: no Options there\n", a);
            continue;
        }
        MEM32(a + 12u * n) = TXT_SPARE;
        MEM32(a + 12u * n + 4u) = H_PROFILES;
        MEM32(a + 12u * n + 8u) = 0;
        MEM32(a + 12u * (n + 1u)) = 0;
        MEM32(a + 12u * (n + 1u) + 4u) = 0;
        MEM32(a + 12u * (n + 1u) + 8u) = 0;
        fprintf(stderr, "[MPOPTIONS] Options added to Welcome table %08X as item %u\n", a, n);
    }
}

/* Options' index in the table Welcome draws now (-1 none): mp_welcome_menu's choice, 0x0075E718 while there is
 * downloaded content (the list [0x0084D44C, 0x0084D450) not empty), else 0x0075E760 (0x0075E700, Profiles alone,
 * has no Options). */
static int options_index(void)
{
    const uint32_t a = MEM32(0x0084D44Cu), e = MEM32(0x0084D450u);
    const uint32_t table = a && (e - a) >> 2 ? 0x0075E718u : 0x0075E760u;
    int n;
    for (n = 0; n < 6 && MEM32(table + 12u * (uint32_t)n); n++)
        if (MEM32(table + 12u * (uint32_t)n) == TXT_SPARE && MEM32(table + 12u * (uint32_t)n + 4u) == H_PROFILES)
            return n;
    return -1;
}

/* ---- the categories --------------------------------------------------------------------------- */

static void cats_frame(void)
{
    static const int order[MPO_CAT_COUNT] = { MPO_CAT_DISPLAY, MPO_CAT_GRAPHICS, MPO_CAT_SOUND, MPO_CAT_CONTROLS,
                                              MPO_CAT_MULTIPLAYER };
    const uint32_t b = s_block, tab = b + OFF_TABLE, cur = b + OFF_CURSORS;
    Regs r;
    int i;
    for (i = 0; i < MPO_CAT_COUNT; i++) {
        MEM32(tab + 12u * (uint32_t)i) = key_at((uint32_t)i);
        MEM32(tab + 12u * (uint32_t)i + 4u) = 0;
        MEM32(tab + 12u * (uint32_t)i + 8u) = has_subs(order[i]) ? ST_SUBS : ST_PAGE;
        word_set(W_CAT0 + i, mpo_cat_title(order[i]));
    }
    MEM32(tab + 12u * MPO_CAT_COUNT) = 0;
    band(word_set(W_OPTIONS, "Options"));
    regs_save(&r);
    push(0);                            /* the table list's arguments, last first */
    push(0x11u);
    push(EMPTY_TEXT);
    push(cur);
    push(tab);
    push(0);
    sub_00240570();
    regs_restore(&r);
    if (MEM32(MP_STATE) == ST_PAGE || MEM32(MP_STATE) == ST_SUBS) {
        s_cat = (int)(int8_t)MEM8(cur);
        if (s_cat < 0 || s_cat >= MPO_CAT_COUNT)
            s_cat = 0;
        s_kit = 0;
        s_sub = 0;
        memset(&s_pg, 0, sizeof s_pg);
        s_pg.cat = -1;
        memset(&s_subs_pg, 0, sizeof s_subs_pg);
        s_subs_pg.cat = -1;
        memset(s_pending, 0, sizeof s_pending);
        MEM32(b + OFF_CURSORS + 4u) = 0;
        MEM8(b + OFF_CURSORS + 8u) = 0;
        fprintf(stderr, "[MPOPTIONS] %s chosen\n", mpo_cat_title(s_cat));
        return;
    }
    if (s_back && go(ST_WELCOME)) {
        panes(0xDu);                    /* the panes close, as the profile list's Back */
        fprintf(stderr, "[MPOPTIONS] back to Welcome\n");
    }
}

/* ---- Display / Graphics: F2's headings, in the game's own list -------------------------------- */

static void subs_frame(void)
{
    const uint32_t b = s_block, tab = b + OFF_SUBTAB, cur = b + OFF_CURSORS + 8u;
    MpoPage pg;
    Regs r;
    int i;
    mpo_want(s_cat, -1);                /* the headings only */
    if (mpo_copy(&pg, s_subs_pg.gen))
        s_subs_pg = pg;
    band(word_set(W_CAT0 + s_cat, mpo_cat_title(s_cat)));
    if (s_subs_pg.cat != s_cat || s_subs_pg.nsub <= 0) {
        if (s_back && go(ST_CATS))
            mpo_want(-1, 0);
        return;                         /* not read yet (the overlay's next frame) */
    }
    for (i = 0; i < s_subs_pg.nsub; i++) {
        MEM32(tab + 12u * (uint32_t)i) = key_at((uint32_t)(MPO_CAT_COUNT + MPO_ROWS + i));
        MEM32(tab + 12u * (uint32_t)i + 4u) = 0;
        MEM32(tab + 12u * (uint32_t)i + 8u) = ST_PAGE;
        word_set(W_SUB0 + i, s_subs_pg.subs[i]);
    }
    MEM32(tab + 12u * (uint32_t)s_subs_pg.nsub) = 0;
    regs_save(&r);
    push(0);
    push(0x11u);
    push(EMPTY_TEXT);
    push(cur);
    push(tab);
    push(0);
    sub_00240570();
    regs_restore(&r);
    if (MEM32(MP_STATE) == ST_PAGE) {
        s_sub = (int)(int8_t)MEM8(cur);
        if (s_sub < 0 || s_sub >= s_subs_pg.nsub)
            s_sub = 0;
        memset(&s_pg, 0, sizeof s_pg);
        s_pg.cat = -1;
        memset(s_pending, 0, sizeof s_pending);
        MEM32(b + OFF_CURSORS + 4u) = 0;
        fprintf(stderr, "[MPOPTIONS] %s > %s chosen\n", mpo_cat_title(s_cat), s_subs_pg.subs[s_sub]);
        return;
    }
    if (s_back && go(ST_CATS)) {
        mpo_want(-1, 0);
        fprintf(stderr, "[MPOPTIONS] back from %s\n", mpo_cat_title(s_cat));
    }
}

/* ---- a page of the game's own rows ------------------------------------------------------------ */

static void value_words(int i, const MpoRow *m, int idx)
{
    char b[64];
    if (m->kind == OPT_CHOICE) {
        word_set(W_VAL0 + i, m->name[idx < m->count ? idx : 0]);
        return;
    }
    snprintf(b, sizeof b, m->fmt, (double)(m->lo + (float)idx * m->step));
    put_wide(word_at(W_VAL0 + i), b, WORD_UNITS);
}

static void page_rows_frame(void)
{
    const uint32_t b = s_block, vec = b + OFF_VEC, row = b + OFF_ROW, cur = b + OFF_CURSORS + 4u;
    MpoPage pg;
    Regs r;
    int i, colour = -1, lang_changed = (int)MEM32(GAME_LANGUAGE) != s_lang;
    uint32_t bits = MEM32(MENU_BITS);
    const int sub = has_subs(s_cat) ? s_sub : 0;
    const uint32_t up = has_subs(s_cat) ? ST_SUBS : ST_CATS;    /* where Back goes */
    mpo_want(s_cat, sub);
    if (mpo_copy(&pg, s_pg.gen)) {
        s_pg = pg;
        for (i = 0; i < s_pg.n; i++) {
            s_pending[i] = 0;
            s_shown[i] = (uint8_t)s_pg.row[i].cur;
            MEM8(b + OFF_VALUES + (uint32_t)i) = s_shown[i];
        }
        lang_changed = 1;
    }
    if (has_subs(s_cat) && sub < s_subs_pg.nsub)
        band(word_at(W_SUB0 + sub));    /* the heading's name (written by the headings' list) */
    else
        band(word_set(W_CAT0 + s_cat, mpo_cat_title(s_cat)));
    if (s_pg.cat != s_cat || s_pg.sub != sub || s_pg.n <= 0) {
        if (s_back && go(up))
            mpo_want(up == ST_CATS ? -1 : s_cat, up == ST_CATS ? 0 : -1);
        return;                         /* the rows not read yet (the overlay's next frame) */
    }
    if (lang_changed) {
        s_lang = (int)MEM32(GAME_LANGUAGE);
        for (i = 0; i < s_pg.n; i++)
            row_label(i, &s_pg.row[i]);
    }
    MEM32(vec + 8u) = MEM32(vec + 4u);  /* the vector emptied (its storage kept), then this frame's rows */
    for (i = 0; i < s_pg.n; i++) {
        const MpoRow *m = &s_pg.row[i];
        const uint32_t obj = b + OFF_OBJS + 0x20u * (uint32_t)i, val = b + OFF_VALUES + (uint32_t)i;
        if (m->kind == OPT_CHECK) {
            MEM32(obj) = VT_CHECKBOX;
            if (MEM32(obj + 4u) < REFS)
                MEM32(obj + 4u) = REFS;
            MEM32(obj + 8u) = val;
            MEM8(obj + 0xCu) = 0;
        } else if (m->kind == OPT_COLOUR) {
            MEM32(obj) = VT_BUTTON;
            if (MEM32(obj + 4u) < REFS)
                MEM32(obj + 4u) = REFS;
            MEM32(obj + 8u) = CB_ALWAYS;        /* never called: A is taken below */
            MEM8(obj + 0xCu) = 0;
            colour = i;
        } else {
            MEM32(obj) = VT_PICKER;
            if (MEM32(obj + 4u) < REFS)
                MEM32(obj + 4u) = REFS;
            MEM32(obj + 8u) = val;
            MEM8(obj + 0xCu) = 0;
            MEM8(obj + 0xDu) = (uint8_t)(m->count > 0 ? m->count - 1 : 0);
            MEM8(obj + 0xEu) = 1;
            MEM8(obj + 0xFu) = 0;
            MEM8(obj + 0x10u) = 0;
            MEM32(obj + 0x14u) = 0;
            value_words(i, m, MEM8(val));
        }
        MEM32(row) = obj;
        MEM32(row + 4u) = key_at((uint32_t)(MPO_CAT_COUNT + i));
        MEM32(row + 8u) = m->greyed ? CB_NEVER : CB_ALWAYS;   /* F2 greys it now: the game greys it too */
        MEM32(row + 0xCu) = m->kind == OPT_COLOUR ? 0xFu : 3u;
        regs_save(&r);
        g_esi = vec;
        g_ecx = row;
        push(0);
        sub_00244870();
        regs_restore(&r);
    }
    if ((int)MEM32(cur) >= s_pg.n)
        MEM32(cur) = 0;
    InterlockedExchange(&s_colour_at, (LONG)GetTickCount());
    InterlockedExchange(&s_colour_row, colour);
    if (colour >= 0 && (int)MEM32(cur) == colour && (bits & BIT_A)) {
        bits &= ~BIT_A;
        if (!game_page_up())
            hud_colour_menu_open(0, "the multiplayer Options");
    }
    {
        /* The user (2026-12-06, after their look): "Can we remove the triggers from the Multiplayer options menu?
         * These settings should be changes wth left and right on the controller, not the triggers": the list's
         * engine also steps a picker on the first two pads' LT / RT (their records' presses 0x4000 / 0x8000), so
         * those are out for its call (left / right, the menu bits 4 / 8, stay); the triggers' pictures beside the
         * values are not drawn on our pages (mp_options_menu_plain_pickers). */
        uint32_t rec[2] = { 0, 0 }, keep[2] = { 0, 0 };
        int k;
        for (k = 0; k < 2; k++) {
            const uint32_t pad = MEM32(0x008470FCu + 4u * (uint32_t)k);
            if (guest_ok(pad) && guest_ok(MEM32(pad + 8u))) {
                rec[k] = MEM32(pad + 8u) + 8u;
                keep[k] = MEM32(rec[k]) & (TRIG_LT | TRIG_RT);
                MEM32(rec[k]) &= ~(TRIG_LT | TRIG_RT);
            }
        }
        regs_save(&r);
        push(0x1Fu);
        push(bits);
        push(cur);
        push(0);                        /* the map record (the rows' callbacks ignore it) */
        push(vec);
        push(0);
        sub_00245E80();
        regs_restore(&r);
        for (k = 0; k < 2; k++)
            if (rec[k])
                MEM32(rec[k]) |= keep[k];
    }
    for (i = 0; i < s_pg.n; i++) {      /* changed by left / right / A: to F2 */
        const MpoRow *m = &s_pg.row[i];
        const uint8_t v = MEM8(b + OFF_VALUES + (uint32_t)i);
        char out[32];
        if (v == s_shown[i] || m->kind == OPT_COLOUR)
            continue;
        s_shown[i] = v;
        s_pending[i] = 1;
        if (m->kind == OPT_CHECK)
            snprintf(out, sizeof out, "%d", v ? 1 : 0);
        else if (m->kind == OPT_CHOICE)
            snprintf(out, sizeof out, "%s", m->value[v < m->count ? v : 0]);
        else
            snprintf(out, sizeof out, "%g", (double)(m->lo + (float)v * m->step));
        mpo_set(m->key, out);
        value_words(i, m, v);
    }
    if (s_back && go(up)) {
        mpo_want(up == ST_CATS ? -1 : s_cat, up == ST_CATS ? 0 : -1);
        fprintf(stderr, "[MPOPTIONS] back from %s\n", mpo_cat_title(s_cat));
    }
}

/* Controls: our pages of the multiplayer set (the category alone); back to the list when closed. */
static void page_kit_frame(void)
{
    if (!s_kit) {
        if (game_page_up())
            return;
        if (!advanced_menu_open_mp_cat(s_cat, "the multiplayer Options")) {
            go(ST_CATS);
            return;
        }
        s_kit = 1;
        return;
    }
    if (game_page_up())
        return;
    if (go(ST_CATS)) {
        s_kit = 0;
        fprintf(stderr, "[MPOPTIONS] back from %s (our page)\n", mpo_cat_title(s_cat));
    }
}

/* ---- the dispatcher's hooks ------------------------------------------------------------------- */

void mp_options_menu_before(void)
{
    const uint32_t state = MEM32(MP_STATE), t = MEM32(TEXT_TABLE);
    s_prev = state;
    s_back = (MEM32(MENU_BITS) & BIT_B) != 0;
    if (!on())
        return;
    if (state == ST_WELCOME && block()) {
        welcome_item();
        s_item = options_index();
        if (s_item >= 0 && guest_ok(t)) {
            s_swapped = MEM32(t + 4u * TXT_SPARE);
            MEM32(t + 4u * TXT_SPARE) = word_set(W_OPTIONS, "Options");
        }
    }
}

void mp_options_menu_after(void)
{
    const uint32_t t = MEM32(TEXT_TABLE);
    uint32_t now;
    if (s_swapped) {
        if (guest_ok(t))
            MEM32(t + 4u * TXT_SPARE) = s_swapped;
        s_swapped = 0;
    }
    if (!on() || !s_block)
        return;
    now = MEM32(MP_STATE);
    if (s_prev == ST_WELCOME && now == ST_LIST && s_item >= 0 && (int)MEM8(WELCOME_CURSOR) == s_item) {
        MEM32(MP_STATE) = ST_CATS;      /* Profiles' handler's way in (its panes), then our list */
        fprintf(stderr, "[MPOPTIONS] Welcome's Options\n");
        fflush(stderr);
        return;
    }
    if (now != ST_CATS && now != ST_PAGE && now != ST_SUBS)
        return;
    if (MEMF(MENU_FADE) < 1.0f || MEM8(MENU_HOLD))
        return;                         /* as the dispatcher: no state runs then */
    if (now == ST_CATS)
        cats_frame();
    else if (now == ST_SUBS)
        subs_frame();
    else if (s_cat == MPO_CAT_CONTROLS)
        page_kit_frame();               /* Controls stays our pages (the plan) */
    else
        page_rows_frame();
}

/* 1 while one of our pages of the game's rows is up: its pickers are drawn without the triggers' pictures (the
 * list's draw wrapper, recomp_manual.c sub_0020C870). */
int mp_options_menu_plain_pickers(void)
{
    return s_block && MEM32(MP_STATE) == ST_PAGE && s_cat != MPO_CAT_CONTROLS && on();
}

uint32_t mp_options_menu_text(uint32_t key)
{
    uint32_t k;
    if (!s_block || key < key_at(0) || key >= key_at(N_KEYS) || (key - key_at(0)) % 48u)
        return 0;
    k = (key - key_at(0)) / 48u;
    if (k < MPO_CAT_COUNT)
        return word_at(W_CAT0 + (int)k);
    if (k < MPO_CAT_COUNT + MPO_ROWS)
        return word_at(W_ROW0 + (int)(k - MPO_CAT_COUNT));
    return word_at(W_SUB0 + (int)(k - MPO_CAT_COUNT - MPO_ROWS));
}

void mp_options_menu_picker_drawn(uint32_t self, uint32_t item)
{
    uint32_t i, w;
    if (!s_block || self < s_block + OFF_OBJS || self >= s_block + OFF_OBJS + 0x20u * MPO_ROWS || !guest_ok(item))
        return;
    i = (self - (s_block + OFF_OBJS)) / 0x20u;
    w = word_at(W_VAL0 + (int)i);
    {
        uint32_t k;
        for (k = 0; k + 1u < 0x40u && MEM16(w + 2u * k); k++)
            MEM16(item + 0x80u + 2u * k) = MEM16(w + 2u * k);
        MEM16(item + 0x80u + 2u * k) = 0;
    }
}
