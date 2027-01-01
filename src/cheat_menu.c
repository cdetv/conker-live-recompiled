/* The cheat menu in the game's style (to-do 355, docs/game-style-menus.md; SPEC 10.3).
 *
 * The user's words (2026-12-05): "Have it appear in the top right corner of the screen.
 * The top of the menu can be the description area describing the highlighted item.
 * Descriptions are written in the more normal font you have been using in our other
 * menus. The cheats are listed underneath the description area. Replace the keyboard with
 * an Enter Cheat button at the top of the list. When the enter keyboard button is opened,
 * it should open an in game keyboard, created with the same style."
 *
 * The user's look (2026-12-05): "I actually wanted this on the top left corner. Thats on
 * me. Also make the cheat menus keyboard alphabetical since our boss rush keyboard is
 * already alphabetical".
 *
 * A game-style page (game_page.h) in a column at the top left: the game's dark backdrop
 * as a box in the corner, the gold "Cheats" title, the description line of the row with
 * the cursor (the plain text font), then Enter Cheat and an Off \ On row per unlocked
 * cheat (A or left / right switches one; a short list that scrolls itself). Enter Cheat
 * opens the letters-only keyboard (gp_keyboard, the boss rush's code: answer 6; A-Z in
 * rows, the user's pick of answer 4) in the same column: a right code goes back to the
 * list with the cursor on its cheat, a wrong one stays with "Wrong code" above the
 * letters, the master code goes back saying "All cheats unlocked." (answer 3);
 * cheats_enter_code plays the codes' sounds and asks for the fire imp's reaction as
 * before. On main menu Options he stands below the middle right, clear of the column.
 *
 * Ways in: F8 (once unlocked; overlay.cpp's window hook), the Back + Start list's Cheats
 * row (gives way to this page), main menu Options' Cheats row and the pause screen's X
 * (recomp_manual.c, through overlay_open_cheats), the Debug menu's Cheats button. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "cheats.h"
#include "cheat_menu.h"
#include "game_page.h"
#include "spawn_menu.h"
#include "ui_text.h"

static volatile LONG s_fresh;           /* opened: the first frame sets up */
static GpList s_list;
static GpKeyboard s_kb;
static int s_keys;                      /* the Enter Cheat keyboard is up */
static int s_spawning;                  /* the Spawn page is up (to-do 61) */
static volatile LONG s_open_spawn;      /* opened straight at it */
static GpList s_slist;
static char s_snote[96];                /* what the last pick did, in place of the description until the cursor moves */
static int s_snote_at;
static int s_goto = -1;                 /* the next frame's cursor: this cheat's row (a right code) */
static int s_all;                       /* the master code: Enter Cheat's line says so until the cursor moves */

enum { ROW_ENTER = 1, ROW_NONE, ROW_CHEAT = 100 };

#define CODE_MAX      21                /* letters: the longest code word (cheats.c TYPED_MAX) */

/* The column (page units of the whole picture): at the left edge, the list at 0.64 of its size
 * (0.8 until the user's look, 2026-12-05: "Both the menus are just a little bit too big. Could
 * we make each one slightly smaller, maybe 80% its current size?"; the width with it, so the
 * rows sit in it as before).
 * Main menu Options (the camera on the fireplace) needs nothing of its own: the fire imp stands
 * below the middle right of the picture, clear of a column on the left (answer 5; until the move
 * to the left the column there was drawn smaller and higher to end above him). */
#define COL_MARGIN    36.0f             /* from the picture's left edge */
#define COL_WIDTH     420.0f          /* 496 until the user, 2026-12-05: "still a little too wide" */
#define COL_SCALE     0.64f
#define LIST_ROWS     7                 /* rows shown at once (the list scrolls) */
#define BACK_FADE     64.0f             /* the backdrop box's soft edge */
#define PROMPT_GAP    46.0f             /* the prompts this far under the last row (column units) */
#define KEYS_BOTTOM   (-146.0f)         /* the keyboard's lowest row (Delete / Done; game_page_list.cpp) */
/* Smaller about the picture's middle, the column's top came down (the user, 2026-12-05: "Your
 * new cheats menu size leaves a big empty space at the top"; lifted 60 to the title's place at
 * 0.8, then "Theres still a lot of empty space at the top of the cheats menu"): lifted so the
 * title stands just under the picture's top (page units of the whole picture; the title's y is
 * GL_TITLE_Y 372 x 0.64 = 238 + this, the top about 410). */
#define COL_LIFT      154.0f          /* 130 left the title ~42 px under the top at 720p; the user,
                                           2026-12-05: "about half the gap it currently has" */

static float s_col_left, s_col_w;       /* this frame's column: its left edge and width, page units */

static void column(void)
{
    const float H = gp_picture_half_width();
    float width = COL_WIDTH;
    if (width > 2.0f * H - 2.0f * COL_MARGIN)
        width = 2.0f * H - 2.0f * COL_MARGIN;
    s_col_left = -H + COL_MARGIN;
    s_col_w = width;
    gp_page_column(s_col_left + 0.5f * width, width, COL_SCALE);
    gp_page_lift(COL_LIFT);
}

/* The game's backdrop as a box in the corner, from above the top down to `bottom` (page
 * units of the whole picture, before the lift) and past the left edge. */
static void backdrop(float bottom)
{
    const float H = gp_picture_half_width();
    gp_backdrop_box(-H - 2.0f * BACK_FADE, bottom + COL_LIFT, s_col_left + s_col_w + 8.0f,
                    460.0f + 2.0f * BACK_FADE, BACK_FADE, 1.0f);
}

static int keyboard_frame(void)
{
    int res;

    column();
    backdrop((KEYS_BOTTOM - 70.0f - PROMPT_GAP) * COL_SCALE - 20.0f);
    gp_prompts_y(KEYS_BOTTOM - 70.0f);
    res = gp_keyboard(&s_kb, gp_tr(N_("Enter Cheat")));
    if (res == GP_KEYS_BACK || (res == GP_KEYS_DONE && !s_kb.text[0])) {
        s_keys = 0;
        gp_list_open(&s_list);
        s_list.max_rows = LIST_ROWS;
        s_list.cursor = 0;              /* back on Enter Cheat */
        fprintf(stderr, "[CHEATS] menu: the keyboard closed (%s)\n", res == GP_KEYS_BACK ? "back" : "nothing typed");
        return 1;
    }
    if (res == GP_KEYS_DONE) {
        const int got = cheats_enter_code(s_kb.text);
        if (got == CHEAT_CODE_WRONG) {
            fprintf(stderr, "[CHEATS] menu: a wrong code (%u letters)\n", (unsigned)strlen(s_kb.text));
            s_kb.text[0] = 0;
            snprintf(s_kb.note, sizeof s_kb.note, "%s", gp_tr(N_("Wrong code")));
            s_kb.note_bad = 1;
            return 1;
        }
        s_keys = 0;
        gp_list_open(&s_list);
        s_list.max_rows = LIST_ROWS;
        if (got == CHEAT_CODE_ALL) {
            s_all = 1;
            s_list.cursor = 0;
            fprintf(stderr, "[CHEATS] menu: the master code\n");
        } else {
            s_goto = got;
            fprintf(stderr, "[CHEATS] menu: the code of %s\n", cheat_name(got));
        }
    }
    return 1;
}

/* The Spawn page (to-do 61, spawn.c; the plan's step 4): the characters this level holds, A puts one in front of Conker (the
 * page stays, for several), then Clear and how many at once (the user 2026-12-25: "Add a debug setting so users can change
 * this if they want"), and greyed what other levels have. A pick is only asked for here; the game puts it in at its next
 * step: from the pause screen, once the pause ends. Overlay thread. */
enum { SROW_CLEAR = 1, SROW_MAX, SROW_CHAR = 100 };

static void spawn_open(void)
{
    s_spawning = 1;
    s_snote[0] = 0;
    gp_list_open(&s_slist);
    s_slist.max_rows = LIST_ROWS;
    fprintf(stderr, "[SPAWN] the page is up\n");
}

static int spawn_frame(void)
{
    const char *no = spawn_why_not();
    const int used = spawn_used(), room = spawn_room();
    char clear[64], most[8];
    GpRow r;
    GpEvent e;

    if (no) {                           /* the level went away under it */
        s_spawning = 0;
        s_goto = CHEAT_SPAWN;
        return 1;
    }
    column();
    gp_list_begin(&s_slist, gp_tr(N_("Spawn")), NULL, 0);
    for (int here = 1; here >= 0; here--) {
        for (int i = 0; i < spawn_count(); i++) {
            if (!spawn_listed(i) || spawn_here(i) != here)
                continue;
            memset(&r, 0, sizeof r);
            r.kind = GP_ROW_ACTION;
            r.label = gp_tr(spawn_name(i));
            r.desc = s_snote[0] ? s_snote : gp_tr(here ? spawn_what(i) : N_("Not in this level."));
            r.greyed = !here;
            r.id = SROW_CHAR + i;
            gp_list_row(&s_slist, &r);
        }
        if (!here)
            break;
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_ACTION;
        snprintf(clear, sizeof clear, gp_tr(N_("Clear spawned (%d)")), used);
        r.label = clear;
        r.desc = s_snote[0] ? s_snote : gp_tr(N_("Takes away every character you spawned."));
        r.greyed = !used;
        r.id = SROW_CLEAR;
        gp_list_row(&s_slist, &r);
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_CHOICE;
        r.label = gp_tr(N_("At once"));
        snprintf(most, sizeof most, "%d", spawn_max());
        r.value = most;
        r.desc = gp_tr(N_("How many can be in the level together. From the next load."));
        r.id = SROW_MAX;
        gp_list_row(&s_slist, &r);
    }
    backdrop(s_slist.bottom - (PROMPT_GAP + 40.0f) * COL_SCALE);
    gp_prompts_y(s_slist.bottom / COL_SCALE - PROMPT_GAP);
    s_slist.desc_centre = 1;
    e = gp_list_end(&s_slist);
    if (s_slist.cursor != s_snote_at)
        s_snote[0] = 0;

    if (e.kind == GP_EV_BACK) {
        s_spawning = 0;
        s_goto = CHEAT_SPAWN;           /* back on its row */
        fprintf(stderr, "[SPAWN] the page: back\n");
    } else if (e.id == SROW_MAX && (e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT || e.kind == GP_EV_CHOOSE)) {
        spawn_set_max(spawn_max() + (e.kind == GP_EV_LEFT ? -1 : 1));
    } else if (e.id == SROW_CLEAR && e.kind == GP_EV_CHOOSE && used) {
        spawn_ask_clear();
    } else if (e.id >= SROW_CHAR && e.kind == GP_EV_CHOOSE && spawn_here(e.id - SROW_CHAR)) {
        /* (a click on a greyed action row comes as a choice too) */
        s_snote_at = s_slist.cursor;
        if (used >= room) {
            snprintf(s_snote, sizeof s_snote, "%s", gp_tr(N_("No room: clear first.")));
            gp_sound(GP_CUE_CANT);
        } else {
            s_snote[0] = 0;
            spawn_ask(e.id - SROW_CHAR, NULL);
        }
    }
    return 1;
}

static int page(void *user, unsigned w, unsigned h)
{
    GpRow r;
    GpEvent e;
    int at = 0, n = 0;

    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_fresh, 0)) {
        gp_list_open(&s_list);
        s_list.max_rows = LIST_ROWS;
        s_keys = 0;
        s_goto = -1;
        s_all = 0;
        s_spawning = 0;
        fprintf(stderr, "[CHEATS] menu up (the game-style page)\n");
        if (InterlockedExchange(&s_open_spawn, 0) && cheat_unlocked(CHEAT_SPAWN) && !spawn_why_not())
            spawn_open();
    }
    if (!cheats_menu_ok())
        return 0;                       /* a reset under it (the Debug menu) */
    if (s_keys)
        return keyboard_frame();
    if (s_spawning)
        return spawn_frame();

    column();
    gp_list_begin(&s_list, gp_tr(N_("Cheats")), NULL, 0);
    memset(&r, 0, sizeof r);
    r.kind = GP_ROW_ACTION;
    r.label = gp_tr(N_("Enter Cheat"));
    r.desc = s_all ? gp_tr(N_("All cheats unlocked."))
                   : gp_tr(N_("Type a code to unlock a cheat. Story only. They stay on until turned off, "
                              "for every save slot."));
    r.id = ROW_ENTER;
    gp_list_row(&s_list, &r);
    for (int i = 0; i < CHEAT_COUNT; i++) {
        if (!cheat_unlocked(i))
            continue;
        n++;
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_TOGGLE;
        r.label = gp_tr(cheat_name(i));
        r.desc = gp_tr(cheat_help(i));
        r.on = cheat_is_set(i);
        r.id = ROW_CHEAT + i;
        if (i == CHEAT_SPAWN) {         /* to-do 61: opens its page */
            r.kind = GP_ROW_ACTION;
            r.greyed = spawn_why_not() != NULL;
            if (r.greyed)
                r.desc = gp_tr(spawn_why_not());
        }
        if (i == s_goto)
            at = n;                     /* Enter Cheat is row 0 */
        gp_list_row(&s_list, &r);
    }
    if (!n) {
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_NOTE;
        r.label = gp_tr(N_("No cheats unlocked yet."));
        r.id = ROW_NONE;
        gp_list_row(&s_list, &r);
    }
    if (s_goto >= 0) {
        if (at)
            s_list.cursor = at;
        s_goto = -1;
    }
    backdrop(s_list.bottom - (PROMPT_GAP + 40.0f) * COL_SCALE);
    gp_prompts_y(s_list.bottom / COL_SCALE - PROMPT_GAP);
    s_list.desc_centre = 1;             /* the user 2026-12-05: "center the descriptions" */
    e = gp_list_end(&s_list);
    if (s_list.cursor != 0)
        s_all = 0;

    if (e.kind == GP_EV_BACK) {
        fprintf(stderr, "[CHEATS] menu closed (B / Esc)\n");
        return 0;
    }
    if (e.id == ROW_ENTER && e.kind == GP_EV_CHOOSE) {
        s_keys = 1;
        s_all = 0;
        gp_keyboard_open(&s_kb, "", CODE_MAX);
        s_kb.layout = GP_KEYS_ABC;
        fprintf(stderr, "[CHEATS] menu: Enter Cheat\n");
        return 1;
    }
    if (e.id == ROW_CHEAT + CHEAT_SPAWN) {
        if (e.kind == GP_EV_CHOOSE && !spawn_why_not())
            spawn_open();
        return 1;
    }
    if (e.id >= ROW_CHEAT && e.id < ROW_CHEAT + CHEAT_COUNT
        && (e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT || e.kind == GP_EV_CHOOSE)) {
        const int i = e.id - ROW_CHEAT;
        const int to = e.kind == GP_EV_CHOOSE ? !cheat_is_set(i) : e.kind == GP_EV_RIGHT;
        if (to != cheat_is_set(i)) {
            cheat_set(i, to);
            fprintf(stderr, "[CHEATS] menu: %s %s\n", cheat_name(i), to ? "on" : "off");
        }
    }
    return 1;
}

int cheat_menu_up(void)
{
    return game_page_is(page);
}

int cheat_menu_open(const char *from)
{
    if (!cheats_menu_ok() || game_page_up())
        return 0;
    InterlockedExchange(&s_fresh, 1);
    if (!game_page_open(page, NULL, "cheats")) {
        InterlockedExchange(&s_fresh, 0);
        return 0;
    }
    fprintf(stderr, "[CHEATS] menu opened from %s\n", from ? from : "?");
    return 1;
}

int cheat_menu_open_spawn(const char *from)
{
    InterlockedExchange(&s_open_spawn, 1);
    if (cheat_menu_open(from))
        return 1;
    InterlockedExchange(&s_open_spawn, 0);
    return 0;
}

int cheat_menu_open_over(const char *from)
{
    if (!cheats_menu_ok() || (game_page_up() && !game_page_building()))
        return 0;
    InterlockedExchange(&s_fresh, 1);
    if (!game_page_open_over(page, NULL, "cheats")) {
        InterlockedExchange(&s_fresh, 0);
        return 0;
    }
    fprintf(stderr, "[CHEATS] menu opened from %s\n", from ? from : "?");
    return 1;
}

void cheat_menu_close(void)
{
    if (cheat_menu_up())
        game_page_close();
}
