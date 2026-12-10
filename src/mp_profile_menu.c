/* "Profile" in the multiplayer Welcome menu (to-do 374; mp_profile_menu.h).
 *
 * The user (2026-12-05 night): "Currently, when you click profile options, it brings you to a profile list. Clicking
 * on a profile brings up a menu with the options Rename, Delete, Controller Options, Rename DumBots, Avatars, and
 * Extras. Can you make it so this option instead says "Profile" and brings you to the active profile's "Rename,
 * Delete, Controller Options, Rename DumBots, Avatars, and Extras" menu. Change the order to "Controller Options,
 * Avatars, Extras, Rename, Rename DumBots, Delete,". Add "Change Profile" to the top that opens the original profile
 * list and allows you to change/create profiles." Claude's defaults (accepted): with no profile yet, Profile opens
 * the list; after Change Profile and Select, the new profile's page; Back from Profile goes to the Welcome menu;
 * deleting the active profile goes to the list (the game's own way).
 *
 * The game (Ghidra, 2026-12-06): Welcome (state 0, `mp_welcome_menu`) lists {text index, handler} items; Profiles is
 * text 0x2FD, its handler 0x00236330 sets state 0x13 (the list `0x00238600` -> `0x00237D00`: moving onto a profile
 * loads it for player 1 through 0x00237A80, which also sets [0x00849C14] = its name; A -> 0x29, a profile's Select /
 * Profile Options). Profile Options is state 0x25 (`0x002371C0`): its rows are the table 0x0075E6A8 of {key, handler,
 * next state (-1 = the handler only)} drawn by 0x00240570 (the menus' table list; cursor [0x008757FC]); its Back
 * sets 0x13 and calls 0x00236BA0 (a message box, state 0x26). Select (0x29's first row) goes to Welcome (state 0) and
 * makes that profile player 1's ([0x00862CD0], the name at +8).
 *
 * Ours: while Welcome is drawn the text table's 0x2FD points at "Profile" (only then: the list's own title may use
 * it); Welcome -> 0x13 with a profile loaded becomes 0x25 for it ([0x00849C14] = its name); Profile Options draws our
 * table (the user's order, Change Profile = {our key, no handler, 0x13}); Back from a Profile page reached so lands on
 * the list as before, where our B is pressed once more (the game's way to Welcome); Change Profile then Select goes
 * to the new profile's Profile Options; Change Profile then Back (the user 2026-12-06) goes back to the Profile page of
 * the profile it came from (the list loads the profile under its cursor, so that one is loaded again first). Change
 * Profile asks the game's "Do you want to save your changes?" first (the user 2026-12-06: "Yes, ask first"): its A is
 * the page's own Back, remembered as a Change Profile.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "aim_assist.h"
#include "mp_profile_menu.h"
#include "ui_text.h"

#define TEXT_TABLE    0x00849800u
#define MP_STATE      0x00849B84u
#define MENU_BITS     0x00776238u
#define BIT_A         0x10u
#define BIT_B         0x20u
#define GAME_LANGUAGE 0x007FA1DCu       /* 0/1 English, 2 ja, 3 de, 4 fr, 5 es, 6 it */
#define ST_WELCOME    0x00u
#define ST_LIST       0x13u
#define ST_OPTIONS    0x25u             /* Profile Options */
#define ST_MESSAGE    0x26u
#define ST_PROFILE    0x29u             /* a profile's Select / Profile Options */
#define TXT_PROFILES  0x2FDu            /* Welcome's "Profiles" */
#define PLAYER1_PROF  0x00862CD0u
#define OPT_NAME      0x00849C14u       /* Profile Options' band: the profile's name */
#define PANEL_PROF    0x00849934u       /* the side panels' profile (0x00208AA0 step 0xE; 0 = empty panels) */
#define OPT_CURSOR    0x008757FCu       /* Profile Options' cursor (byte) */
#define OPT_TABLE     0x0075E6A8u
#define RET_OPT_LIST  0x00237205u       /* 0x002371C0's call of 0x00240570 returns here */
#define BACK_MS       4000u

/* The game's Profile Options rows: {key, handler, next state}. */
#define K_RENAME      0x005FADA8u
#define K_DELETE      0x005FAD74u
#define K_CONTROLLER  0x005FAD38u
#define K_RENAME_BOTS 0x005FAD0Cu
#define K_AVATARS     0x005FACE4u
#define K_EXTRAS      0x005FACC4u

enum { W_PROFILE, W_CHANGE_PROFILE, W_AIM_ASSIST, W_COUNT };
static const char *const k_words[W_COUNT] = {
    N_("Profile"),                      /* the Welcome menu's item (to-do 374) */
    N_("Change Profile"),               /* Profile Options' new first row */
    N_("Aim Assist"),                   /* Controller Options' fourth row (to-do 378) */
};

#define WORD_UNITS 64u
#define OFF_TABLE  0u                   /* 8 rows x 12 bytes */
#define OFF_KEY    96u                  /* Change Profile's key (a wide string no game text has) */
#define OFF_WORDS  160u
#define BLOCK      (OFF_WORDS + 2u * WORD_UNITS * W_COUNT)

static uint32_t s_block;
static int s_word_lang[W_COUNT];
static uint32_t s_prev = 0xFFFFFFFFu;   /* the state before the game's body */
static uint32_t s_bits;                 /* this frame's A / B, before the body */
static uint32_t s_swapped;              /* the text table's 0x2FD entry while ours is in (0 = not in) */
static int s_flow;                      /* FLOW_* */
static int s_back_owed;
static DWORD s_back_at;
static int s_list_back;                 /* B taken from the list reached by Change Profile: back to the page */
static int s_change;                    /* this frame's A on Change Profile, turned into the page's Back */
static int s_flow_was;                  /* s_flow before the page's question */
static int s_table_ours;                /* Profile Options shows our table (Change Profile is row 0) */
static uint16_t s_orig[40];             /* the active profile's name when Change Profile was chosen */

#define LIST_CURSOR   0x008757F0u       /* the profile list's cursor (int) */
#define LIST_RELOAD   0x00849C11u       /* byte: the list loads the profile under its cursor on its next frame */
#define NAMES_BEGIN   0x00870E8Cu       /* the profiles' names: a vector of wide string pointers */
#define NAMES_END     0x00870E90u
enum { FLOW_NONE, FLOW_DIRECT, FLOW_CHANGING };

static int on(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("RECOMP_PROFILE_MENU");
        v = !(e && *e == '0');
        fprintf(stderr, "[PROFILE] the Welcome menu's %s\n",
                v ? "Profile (the active profile's page)" : "Profiles (the game's, RECOMP_PROFILE_MENU=0)");
    }
    return v;
}

static int guest_ok(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u;
}

extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */
extern void sub_00208AA0(void);         /* the panes (cdecl what) */

/* The panes' step `what` (0xC: open, as Welcome's Profiles handler does). */
static void panes(uint32_t what)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, edi = g_edi, esp = g_esp;
    g_esp -= 4;
    MEM32(g_esp) = what;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_00208AA0();
    g_eax = eax;
    g_ecx = ecx;
    g_edx = edx;
    g_edi = edi;
    g_esp = esp;
}

static uint32_t block(void)
{
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, esp = g_esp;
    if (s_block)
        return s_block;
    g_esp -= 4;
    MEM32(g_esp) = BLOCK;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address */
    sub_0024EDF0();
    s_block = guest_ok(g_eax) ? g_eax : 0;
    g_eax = eax;
    g_ecx = ecx;
    g_edx = edx;
    g_esp = esp;
    if (s_block) {
        static const char key[] = "RECOMP_CHANGE_PROFILE";
        uint32_t i;
        memset((void *)XBOX_PTR(s_block), 0, BLOCK);
        for (i = 0; key[i]; i++)
            MEM16(s_block + OFF_KEY + 2u * i) = (uint16_t)key[i];
    }
    fprintf(stderr, "[PROFILE] our block %08X\n", s_block);
    return s_block;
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

static uint32_t word(int w)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    uint32_t lang = MEM32(GAME_LANGUAGE), at;
    if (w < 0 || w >= W_COUNT || !block())
        return 0;
    at = s_block + OFF_WORDS + 2u * WORD_UNITS * (uint32_t)w;
    if (s_word_lang[w] != (int)lang + 1) {
        put_wide(at, ui_text_in(lang < 7 ? codes[lang] : "", k_words[w]), WORD_UNITS);
        s_word_lang[w] = (int)lang + 1;
    }
    return at;
}

/* Player 1's loaded profile and its name (0 none). */
static uint32_t active_name(void)
{
    const uint32_t prof = MEM32(PLAYER1_PROF);
    uint32_t name;
    if (!guest_ok(prof))
        return 0;
    name = MEM32(prof + 8u);
    return guest_ok(name) && MEM16(name) ? name : 0;
}

/* Straight to Profile Options for player 1's profile (the state the list's A and the profile's Profile Options
 * row would have reached). */
static int to_profile_options(const char *why)
{
    const uint32_t name = active_name();
    if (!name)
        return 0;
    MEM32(OPT_NAME) = name;
    MEM32(PANEL_PROF) = MEM32(PLAYER1_PROF);    /* the side panels show it (the list's load does this) */
    MEM32(MP_STATE) = ST_OPTIONS;
    MEM8(OPT_CURSOR) = 0;
    s_flow = FLOW_DIRECT;
    fprintf(stderr, "[PROFILE] %s: Profile Options of the active profile\n", why);
    fflush(stderr);
    return 1;
}

static int wide_eq(uint32_t a, const uint16_t *b, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (MEM16(a + 2u * (uint32_t)i) != b[i])
            return 0;
        if (!b[i])
            return 1;
    }
    return 0;
}

/* Change Profile was chosen: the active profile's name, for a Back from the list. */
static void remember_original(void)
{
    const uint32_t name = active_name();
    int i;
    s_orig[0] = 0;
    for (i = 0; name && i + 1 < (int)(sizeof s_orig / sizeof s_orig[0]); i++)
        if (!(s_orig[i] = MEM16(name + 2u * (uint32_t)i)))
            break;
    s_orig[sizeof s_orig / sizeof s_orig[0] - 1] = 0;
}

/* Back from Change Profile's list: the list loads the profile under its cursor as player 1's (entering it loads the
 * first one, moving loads each), so its cursor goes back onto the profile Change Profile came from and the list
 * loads that one again in this frame's body, the game's own way (its reload byte). A Back is a cancel. */
static void restore_original(void)
{
    const uint32_t a = MEM32(NAMES_BEGIN), e = MEM32(NAMES_END);
    uint32_t i, n;
    if (!s_orig[0] || !guest_ok(a) || e < a)
        return;
    n = (e - a) >> 2;
    for (i = 0; i < n && i < 64u; i++) {
        const uint32_t s = MEM32(a + 4u * i);
        if (guest_ok(s) && wide_eq(s, s_orig, (int)(sizeof s_orig / sizeof s_orig[0]))) {
            const uint32_t now_name = active_name();
            if (MEM32(LIST_CURSOR) != i || !now_name
                || !wide_eq(now_name, s_orig, (int)(sizeof s_orig / sizeof s_orig[0]))) {
                MEM32(LIST_CURSOR) = i;
                MEM8(LIST_RELOAD) = 1;
                fprintf(stderr, "[PROFILE] Back from the list: profile %u (the one Change Profile came from) again\n", i);
            }
            return;
        }
    }
}

void mp_profile_menu_before(void)
{
    const uint32_t state = MEM32(MP_STATE), t = MEM32(TEXT_TABLE);
    s_prev = state;
    s_bits = MEM32(MENU_BITS) & (BIT_A | BIT_B);
    if (!on())
        return;
    if (state == ST_WELCOME && guest_ok(t) && word(W_PROFILE)) {
        s_swapped = MEM32(t + 4u * TXT_PROFILES);
        MEM32(t + 4u * TXT_PROFILES) = word(W_PROFILE);
    }
    /* The user (2026-12-06): Change Profile asks first ("Yes, ask first", to Claude's question whether it should ask
     * "save your changes?" as the page's own Back does): A on its row becomes the page's own Back this frame (the
     * game's state 0x13, its question 0x26, its panes), remembered as a Change Profile so the list stays up after
     * the answer. The page refuses a Back within its 0.5 s guard: then nothing happens, as with the pad's B. */
    s_change = 0;
    if (state == ST_OPTIONS && s_table_ours && (MEM32(MENU_BITS) & BIT_A) && MEM8(OPT_CURSOR) == 0) {
        MEM32(MENU_BITS) = (MEM32(MENU_BITS) & ~BIT_A) | BIT_B;
        s_change = 1;
    }
    /* The user (2026-12-06, after their look): "When you select profile, then change profile, and go back, it spits
     * you back to the main menu instead of the profile menu. Can we make it return you to the profile menu instead":
     * the list's B is taken from it (it would go to Welcome) and the Profile page opens again after its frame. */
    s_list_back = 0;
    if (state == ST_LIST && s_flow == FLOW_CHANGING && !s_back_owed && (MEM32(MENU_BITS) & BIT_B)
        && active_name()) {
        MEM32(MENU_BITS) &= ~BIT_B;
        s_list_back = 1;
        restore_original();
    }
    if (s_back_owed && state == ST_LIST) {
        if (!s_back_at)
            s_back_at = GetTickCount();     /* (the game's "save your changes?" question came first) */
        if (GetTickCount() - s_back_at > BACK_MS) {
            fprintf(stderr, "[PROFILE] the list's Back did not reach Welcome in %u ms: left on the list\n", BACK_MS);
            s_back_owed = 0;
            s_flow = FLOW_NONE;
        } else {
            MEM32(MENU_BITS) |= BIT_B;  /* the list's Back: Welcome, the game's way */
        }
    }
}

void mp_profile_menu_after(void)
{
    const uint32_t now = MEM32(MP_STATE), t = MEM32(TEXT_TABLE);
    if (s_swapped) {
        if (guest_ok(t))
            MEM32(t + 4u * TXT_PROFILES) = s_swapped;
        s_swapped = 0;
    }
    if (!on())
        return;
    if (s_list_back) {
        s_list_back = 0;
        if (now == ST_LIST && to_profile_options("Change Profile, then Back"))
            return;
    }
    if (now == s_prev)
        return;
    if (now == ST_WELCOME) {
        if (s_back_owed)
            fprintf(stderr, "[PROFILE] Back from the Profile page: the Welcome menu\n");
        s_back_owed = 0;
        if (s_prev == ST_PROFILE && s_flow == FLOW_CHANGING) {
            if (to_profile_options("Change Profile, then Select"))
                panes(0xCu);            /* Welcome's frame is skipped: its Profiles item's panes opening */
            return;
        }
        s_flow = FLOW_NONE;
        return;
    }
    if (s_prev == ST_WELCOME && now == ST_LIST) {
        if (!to_profile_options("Welcome's Profile"))
            fprintf(stderr, "[PROFILE] Welcome's Profile with no profile yet: the list\n");
        return;
    }
    if (s_prev == ST_OPTIONS && (now == ST_LIST || now == ST_MESSAGE)) {
        s_flow_was = s_flow;            /* (for a question answered by going back to the page) */
        if (s_change || (!(s_bits & BIT_B) && now == ST_LIST)) {     /* (Delete's own question: not ours) */
            s_flow = FLOW_CHANGING;     /* Change Profile (asked first: the game's question, then the list) */
            remember_original();
            fprintf(stderr, "[PROFILE] Change Profile: %s\n", now == ST_MESSAGE ? "the game's question first" : "the list");
        } else if (s_flow == FLOW_DIRECT) { /* Back from the Profile page: on to Welcome once the list is up */
            s_back_owed = 1;
            s_back_at = 0;
        }
        fflush(stderr);
        return;
    }
    if (s_prev == ST_MESSAGE && now == ST_OPTIONS) {
        /* the question left back onto the page (if it can be): as before it was asked */
        s_flow = s_flow_was;
        s_back_owed = 0;
        fprintf(stderr, "[PROFILE] the question went back to the Profile page\n");
        return;
    }
    if (s_prev == ST_PROFILE && now == ST_OPTIONS)
        s_flow = FLOW_NONE;             /* the list's own way into Profile Options: its own Back */
}

uint32_t mp_profile_menu_table(uint32_t ret, uint32_t table)
{
    static const uint32_t rows[7][3] = {
        { 0u, 0u, ST_LIST },            /* Change Profile (our key, below) */
        { K_CONTROLLER, 0x00237190u, 0x14u },
        { K_AVATARS, 0x0023C490u, 0xFFFFFFFFu },
        { K_EXTRAS, 0u, 0x28u },
        { K_RENAME, 0x00236F90u, 0xFFFFFFFFu },
        { K_RENAME_BOTS, 0u, 0x19u },
        { K_DELETE, 0x00237070u, 0xFFFFFFFFu },
    };
    static int checked, ok;
    uint32_t i, b;
    if (ret != RET_OPT_LIST || table != OPT_TABLE || !on() || !(b = block()))
        return 0;
    if (!checked) {
        /* the game's table as read in Ghidra (2026-12-06): every key and handler where it was */
        checked = 1;
        ok = MEM32(OPT_TABLE) == K_RENAME && MEM32(OPT_TABLE + 12u) == K_DELETE
             && MEM32(OPT_TABLE + 24u) == K_CONTROLLER && MEM32(OPT_TABLE + 36u) == K_RENAME_BOTS
             && MEM32(OPT_TABLE + 48u) == K_AVATARS && MEM32(OPT_TABLE + 60u) == K_EXTRAS
             && MEM32(OPT_TABLE + 72u) == 0u;
        fprintf(stderr, "[PROFILE] Profile Options' rows %s\n",
                ok ? "in the user's order, Change Profile on top" : "not as expected: the game's");
    }
    s_table_ours = ok;
    if (!ok)
        return 0;
    for (i = 0; i < 7; i++) {
        MEM32(b + OFF_TABLE + 12u * i) = i ? rows[i][0] : b + OFF_KEY;
        MEM32(b + OFF_TABLE + 12u * i + 4u) = rows[i][1];
        MEM32(b + OFF_TABLE + 12u * i + 8u) = rows[i][2];
    }
    MEM32(b + OFF_TABLE + 84u) = 0;     /* the end */
    MEM32(b + OFF_TABLE + 88u) = 0;
    MEM32(b + OFF_TABLE + 92u) = 0;
    return b + OFF_TABLE;
}

uint32_t mp_profile_menu_text(uint32_t key)
{
    if (!s_block || key != s_block + OFF_KEY)
        return 0;
    return word(W_CHANGE_PROFILE);
}

/* ---- Controller Options' Aim Assist row (to-do 378) ---------------------------------------------------------
 *
 * The user (2026-12-06), asked whether the profile's own Controller Options page (the "< Emily >" page with Invert
 * Y Look and Vibration) gets it too: "Yes, add it there too" (the controller's value: the page is the controller's).
 * The page is the options engine 0x0026AE10's state 0x23, 0x00273FF0 (the front end's state 0x14 runs it): rows
 * scheme / Invert Y Look / Vibration on the profile [0x00862CD0 + 4 x [0x00862D13]], its cursor [0x00862D11] (s8)
 * wrapped mod 3; this frame's input [0x00862D10]: 1 down, 2 up, 0x10 left, 0x20 right (either flips a checkbox
 * row), 4 A / 8 B leave and save. Each row is a 0x18C-byte descriptor on its stack (16 made), handed to the list
 * 0x0020C570 (eax 0x26; [esp+4] the descriptors, +8 the count 3, +0xC the cursor; returns to 0x002742E8): +0 the
 * text (0x40 wide characters), +0x101 a checkbox, +0x102 ticked. Ours: a fourth row, Aim Assist, a copy of
 * Vibration's with our words and the profile's controller value; our own cursor on it (the game's stays on
 * Vibration, its left / right taken), the game's own steps and sounds onto and off it. */
#define CO_ROW      0x00862D11u
#define CO_IN       0x00862D10u
#define CO_PLAYER   0x00862D13u
#define CO_RET      0x002742E8u
#define CO_LIST_ID  0x26u
#define CO_DESC     0x18Cu

static int s_co_row3;                   /* the cursor is on our row */
static int s_co_move;                   /* this frame, after the page: 1 onto our row, -1 off it */
static DWORD s_co_seen;                 /* when the page last ran */

extern void sub_002431E0(void);         /* the menus' sounds (eax = which) */

static void co_sound(uint32_t which)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, esp = g_esp;
    g_eax = which;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address, popped by the callee */
    sub_002431E0();
    g_eax = eax;
    g_ecx = ecx;
    g_edx = edx;
    g_esp = esp;
}

void mp_profile_ctrl_before(void)
{
    const uint8_t in = MEM8(CO_IN);
    const int row = (int8_t)MEM8(CO_ROW);
    s_co_move = 0;
    if (GetTickCount() - s_co_seen > 500u)
        s_co_row3 = 0;                  /* the page opened again: the game's own cursor */
    if (!s_co_row3) {
        /* down from Vibration (the game: to the scheme), up from the scheme (the game: to Vibration): ours */
        if ((row == 2 && (in & 1u)) || (row <= 0 && (in & 2u) && !(in & 1u)))
            s_co_move = 1;
        return;
    }
    if (in & 1u) {                      /* down from ours: the scheme row (the game's 2 -> 0 and its sound) */
        MEM8(CO_ROW) = 2;
        s_co_move = -1;
    } else if (in & 2u) {               /* up from ours: Vibration (the game's 0 -> 2) */
        MEM8(CO_ROW) = 0;
        s_co_move = -1;
    } else {
        MEM8(CO_ROW) = 2;
        if (in & 0x30u) {               /* left / right: ours, not the game's Vibration */
            const int p = (int)MEM8(CO_PLAYER);
            int saved = 0;
            const int v = aim_assist_player_value(p, 0, &saved);
            MEM8(CO_IN) = (uint8_t)(in & ~0x30u);
            if (saved && aim_assist_player_set(p, 0, !v) >= 0) {
                co_sound(5u);           /* the page's own flip sound */
                fprintf(stderr, "[PROFILE] Controller Options: Aim Assist %s (player %d's profile)\n",
                        v ? "off" : "on", p + 1);
            }
        }
    }
}

void mp_profile_ctrl_after(void)
{
    s_co_seen = GetTickCount();
    if (s_co_move > 0) {
        s_co_row3 = 1;
        MEM8(CO_ROW) = 2;
    } else if (s_co_move < 0) {
        s_co_row3 = 0;
    }
    s_co_move = 0;
}

void mp_profile_ctrl_list(void)
{
    static int logged;
    uint32_t descs, d3, w, i;
    int p, saved = 0, v;
    if (MEM32(g_esp) != CO_RET || g_eax != CO_LIST_ID || MEM32(g_esp + 8u) != 3u)
        return;
    descs = MEM32(g_esp + 4u);
    if (!guest_ok(descs) || !(w = word(W_AIM_ASSIST)))
        return;
    d3 = descs + 3u * CO_DESC;
    memcpy((void *)XBOX_PTR(d3), (const void *)XBOX_PTR(descs + 2u * CO_DESC), CO_DESC);
    for (i = 0; i + 1u < 0x40u && MEM16(w + 2u * i); i++)
        MEM16(d3 + 2u * i) = MEM16(w + 2u * i);
    MEM16(d3 + 2u * i) = 0;
    p = (int)MEM8(CO_PLAYER);
    v = aim_assist_player_value(p, 0, &saved);
    MEM8(d3 + 0x101u) = 1;
    MEM8(d3 + 0x102u) = (uint8_t)(v != 0);
    MEM32(g_esp + 8u) = 4u;
    if (s_co_row3)
        MEM32(g_esp + 0xCu) = 3u;
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[PROFILE] Controller Options: our Aim Assist row (player %d's profile, %s)\n", p + 1,
                v ? "on" : "off");
    }
}
