/* The Outfits menu (to-do 59 step 3, docs/outfits.md; the user 2026-12-04: "an
 * outfits menu, acivated via a button in the start+back menu or by pressing O").
 *
 * A game-style page (game_page.h) in a column on the left, so Conker stays in
 * sight in the middle of the picture while the pick changes him (the game runs
 * on under it, as under our other menus). One row for now: Outfit, its value
 * between chevrons, left / right (or A) to the next unlocked one: Story (the
 * game's own, the default), Everyday (his own clothes; "Default" until the user
 * renamed it, 2026-12-05), then each outfit unlocked (outfit.c's
 * unlocks: worn in the story, or a save already past it). A dim line under it
 * while some are still locked. The pick is saved at once and is one for every
 * save. Step 4: an Accessories row at the bottom (once one is unlocked) opens
 * the Accessories page on the same game page: Hats, Cigar, Gas Mask, Sunglasses
 * (outfit_acc.c), B back to the outfits. Step 5 (mix and match, decisions
 * 21-24): Head, Body and Legs rows under Outfit, each Story or an unlocked
 * outfit; Outfit shows Custom while they differ, and a pick there puts all
 * three back to it. W-1 (the user 2026-12-07): the Vault suit last on the Outfit row once
 * the game is beaten (outfit_suit.c); picked, the Head / Body / Legs rows and Accessories hide.
 *
 * Ways in: the O key (overlay.cpp's window hook, F3 > Shortcuts outfit_key)
 * and the Back + Start list's Outfits row, which gives way to this page. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "outfit.h"
#include "game_page.h"
#include "ui_text.h"

static volatile LONG s_fresh;           /* opened: the first frame sets up */
static GpList s_list, s_acc_list;
static int s_sub;                       /* 1 = the Accessories page (step 4), on the same game page */
static int s_acc_row = -1;              /* the Accessories row's index in the Outfits list */

enum { ROW_OUTFIT = 1, ROW_LOCKED, ROW_ACC, ROW_HATS, ROW_CIGAR, ROW_GASMASK, ROW_SUNGLASSES, ROW_ACC_LOCKED,
       ROW_PART };                      /* step 5: ROW_PART + OUTFIT_PART_* (Head, Body, Legs) */

/* The column (page units of the whole picture; the kit's, as setup_pages.c's):
 * from the left edge to a little left of Conker, who stands in the middle. */
#define COL_MARGIN    40.0f             /* from the picture's left edge */
#define CONKER_HALF   125.0f            /* his body left of the middle */
#define CONKER_GAP    30.0f
#define COL_MIN       420.0f
#define COL_MAX       760.0f
#define LIST_FULL_W   850.0f            /* the list at full size from this width */
#define BACK_SOLID    200.0f            /* the backdrop dark to this far inside the column's right edge */
#define BACK_OUT      90.0f             /* and gone this far beyond it */

static volatile LONG s_col_px, s_width_px;   /* the column's right edge, the picture's width (pixels) */

int outfit_menu_col_px(int *width)
{
    if (width)
        *width = (int)s_width_px;
    return outfit_menu_up() ? (int)s_col_px : 0;
}

static void column(unsigned w)
{
    const float H = gp_picture_half_width();
    const float left = -H + COL_MARGIN, right = -CONKER_HALF - CONKER_GAP;
    float width = right - left, centre, scale = 1.0f, hw, cb;

    if (width > COL_MAX)
        width = COL_MAX;
    if (width < COL_MIN)
        width = COL_MIN;                /* a narrow picture: the column reaches over him a little */
    centre = left + 0.5f * width;
    if (width < LIST_FULL_W)
        scale = width / LIST_FULL_W < 0.8f ? 0.8f : width / LIST_FULL_W;
    /* The game's backdrop (dark to 0.4375 of its half width, gone at 0.875): dark to
     * BACK_SOLID inside the column's right edge, gone BACK_OUT beyond it. */
    hw = (BACK_SOLID + BACK_OUT) / (0.875f - 0.4375f);
    cb = centre + 0.5f * width + BACK_OUT - 0.875f * hw;
    gp_page_column(cb, 0.0f, 1.0f);
    gp_backdrop_rect(hw, GP_LIST_BACK_H, 1.0f);
    gp_page_column(centre, width, scale);
    if (H > 0.0f) {
        InterlockedExchange(&s_col_px, (LONG)((1.0f + (centre + 0.5f * width) / H) * 0.5f * (float)w));
        InterlockedExchange(&s_width_px, (LONG)w);
    }
}

/* The line under the list for the value shown. */
static const char *desc_of(int o)
{
    switch (o) {
    case OUTFIT_DEFAULT:
        return gp_tr(N_("His own clothes, everywhere."));
    case OUTFIT_HUNTER:
        return gp_tr(N_("The Vampire Hunter from Spooky, everywhere."));
    case OUTFIT_SOLDIER:
        return gp_tr(N_("The Soldier from It's War, everywhere."));
    case OUTFIT_THE_ONE:
        return gp_tr(N_("The One from the Heist, everywhere."));
    case OUTFIT_CUSTOM:
        return gp_tr(N_("His head, body and legs come from different outfits."));
    case OUTFIT_SUIT:
        return gp_tr(N_("The Vault suit from the Heist's last fight, everywhere. B punches; context pads don't work in it."));
    default:
        return gp_tr(N_("The outfit the story gives him in each chapter."));
    }
}

/* Step 5: the line under a part's row (Story: as the Outfit row's). */
static const char *part_desc(int part, int o)
{
    if (o == OUTFIT_GAME)
        return desc_of(OUTFIT_GAME);
    switch (part) {
    case OUTFIT_PART_HEAD:
        return gp_tr(N_("The head from any outfit."));
    case OUTFIT_PART_BODY:
        return gp_tr(N_("The top half and hands from any outfit; a long coat comes with it."));
    default:
        return gp_tr(N_("The legs and feet from any outfit."));
    }
}

/* Left / right from `at` in the list (at -1, Custom on the Outfit row: right = the first). */
static int step_pick(const int *pick, int n, int at, int left)
{
    if (at < 0)
        return pick[left ? n - 1 : 0];
    return pick[(at + (left ? n - 1 : 1)) % n];
}

/* ---- The Accessories page (step 4, docs/outfits.md 1b and decisions 13-19) ----------------
 * A Hats row (None, then each unlocked hat) and the Cigar, Gas Mask and Sunglasses rows, each
 * once unlocked; B back to the Outfits page. The camera stays on him. */
static const int s_toggles[3][2] = {
    { ACC_CIGAR, ROW_CIGAR }, { ACC_GASMASK, ROW_GASMASK }, { ACC_SUNGLASSES, ROW_SUNGLASSES },
};

static const char *toggle_desc(int a)
{
    switch (a) {
    case ACC_CIGAR:
        return outfit_acc_drawn() == OUTFIT_SOLDIER ? gp_tr(N_("The Soldier's own cigar."))
                                                : gp_tr(N_("A lit cigar. Not with the gas mask."));
    case ACC_GASMASK:
        return gp_tr(N_("Not with the cigar or the sunglasses."));
    default:
        return gp_tr(N_("Not with the gas mask."));
    }
}

int outfit_acc_hat_list(int *hats)
{
    int n = 0;

    hats[n++] = -1;
    for (int a = 0; a < ACC_COUNT; a++)
        if (outfit_acc_is_hat(a) && (outfit_acc_unlocked(a) || a == outfit_acc_hat()))
            hats[n++] = a;
    return n;
}

int outfit_pick_list(int *pick, int suit)
{
    const int cur = outfit_get();
    int n = 0;

    pick[n++] = OUTFIT_GAME;
    for (int o = OUTFIT_DEFAULT; o < OUTFIT_COUNT; o++) {
        int shown = outfit_unlocked(o) || o == cur;     /* a pick from settings.ini stays shown */
        for (int p = 0; p < OUTFIT_PART_COUNT; p++)
            shown |= outfit_get_part(p) == o;
        if (shown)
            pick[n++] = o;
    }
    if (suit && (outfit_unlocked(OUTFIT_SUIT) || cur == OUTFIT_SUIT))   /* W-1: once the game is beaten */
        pick[n++] = OUTFIT_SUIT;
    return n;
}

static int acc_page(unsigned w)
{
    int hats[ACC_COUNT + 1], nh, at = 0, locked = 0;
    const int hat = outfit_acc_hat(), fit = outfit_acc_hats_fit();
    GpRow r;
    GpEvent e;

    nh = outfit_acc_hat_list(hats);
    for (int a = 0; a < ACC_COUNT; a++)
        locked |= !outfit_acc_unlocked(a);
    for (int i = 0; i < nh; i++)
        if (hats[i] == hat)
            at = i;

    column(w);
    gp_list_begin(&s_acc_list, gp_tr(N_("Accessories")), NULL, 0);
    if (nh > 1) {
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_CHOICE;
        r.label = gp_tr(N_("Hats"));
        r.value = gp_tr(outfit_acc_title(hats[at]));
        r.desc = fit ? gp_tr(N_("One hat at a time.")) : gp_tr(N_("This outfit wears its own headgear."));
        r.greyed = !fit;
        r.id = ROW_HATS;
        r.wide = 1;                     /* "Miner's Helmet" and longer translations */
        gp_list_row(&s_acc_list, &r);
    }
    for (int k = 0; k < 3; k++) {
        if (!outfit_acc_unlocked(s_toggles[k][0]))
            continue;
        memset(&r, 0, sizeof r);
        r.label = gp_tr(outfit_acc_title(s_toggles[k][0]));
        r.id = s_toggles[k][1];
        if (s_toggles[k][0] == ACC_SUNGLASSES) {
            /* Off / 1 / 2 (decision 29): 1 is The One's head with his goggles, 2 our pair. */
            static const char *const s_glass_value[3] = { NULL, "1", "2" };
            const int g = outfit_acc_glasses();
            r.kind = GP_ROW_CHOICE;
            r.value = g ? s_glass_value[g] : gp_tr("Off");
            r.desc = g == 1 ? gp_tr(N_("The One's head with his goggles. Not with the gas mask."))
                   : g == 2 ? gp_tr(N_("Sunglasses over his eyes. Not with the gas mask."))
                   : toggle_desc(ACC_SUNGLASSES);
            gp_list_row(&s_acc_list, &r);
            continue;
        }
        r.kind = GP_ROW_TOGGLE;
        r.on = outfit_acc_on(s_toggles[k][0]);
        r.desc = toggle_desc(s_toggles[k][0]);
        gp_list_row(&s_acc_list, &r);
    }
    if (locked) {
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_NOTE;
        r.label = "";
        r.id = -1;
        gp_list_row(&s_acc_list, &r);
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_NOTE;
        r.label = gp_tr(N_("More accessories join as the story puts them on Conker."));
        r.id = ROW_ACC_LOCKED;
        gp_list_row(&s_acc_list, &r);
    }
    e = gp_list_end(&s_acc_list);

    if (e.kind == GP_EV_BACK) {
        s_sub = 0;
        gp_list_open(&s_list);
        if (s_acc_row >= 0)
            s_list.cursor = s_acc_row;  /* back on the Accessories row */
        fprintf(stderr, "[OUTFITS] accessories: back to the outfits\n");
        return 1;
    }
    if (e.id == ROW_HATS && (e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT || e.kind == GP_EV_CHOOSE)) {
        if (!fit || nh < 2)
            gp_sound(GP_CUE_CANT);
        else
            outfit_acc_set_hat(hats[(at + (e.kind == GP_EV_LEFT ? nh - 1 : 1)) % nh]);
    }
    for (int k = 0; k < 3; k++) {
        const int a = s_toggles[k][0];
        if (e.id != s_toggles[k][1] || (e.kind != GP_EV_LEFT && e.kind != GP_EV_RIGHT && e.kind != GP_EV_CHOOSE))
            continue;
        if (a == ACC_SUNGLASSES) {      /* Off -> 1 -> 2 -> Off (left the other way) */
            outfit_acc_set_glasses((outfit_acc_glasses() + (e.kind == GP_EV_LEFT ? 2 : 1)) % 3);
            continue;
        }
        {
            const int to = e.kind == GP_EV_CHOOSE ? !outfit_acc_on(a) : e.kind == GP_EV_RIGHT;
            if (to != outfit_acc_on(a))
                outfit_acc_set(a, to);
        }
    }
    return 1;
}

static int page(void *user, unsigned w, unsigned h)
{
    int pick[OUTFIT_COUNT + 2], n, at = -1;
    const int cur = outfit_get(), suit = cur == OUTFIT_SUIT;
    GpRow r;
    GpEvent e;

    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_fresh, 0)) {
        const int got = outfit_unlocks_from_saves();    /* a save made since the start */
        gp_list_open(&s_list);
        s_sub = 0;
        fprintf(stderr, "[OUTFITS] page up (%d unlocked from the saves now); the pick: %s\n", got,
                outfit_title(cur));
    }
    if (!outfit_menu_ok())
        return 0;                       /* a multiplayer match began under it */
    if (s_sub)
        return acc_page(w);
    n = outfit_pick_list(pick, 1);
    for (int i = 0; i < n; i++)
        if (pick[i] == cur)
            at = i;                     /* -1: Custom (step 5), not one of the picks */

    column(w);
    gp_list_begin(&s_list, gp_tr(N_("Outfits")), NULL, 0);
    memset(&r, 0, sizeof r);
    r.kind = GP_ROW_CHOICE;
    r.label = gp_tr(N_("Outfit"));
    r.value = gp_tr(outfit_title(at >= 0 ? pick[at] : OUTFIT_CUSTOM));
    r.desc = desc_of(at >= 0 ? pick[at] : OUTFIT_CUSTOM);
    r.id = ROW_OUTFIT;
    r.wide = 1;                         /* "Vampire Hunter" (and longer words) at full size */
    gp_list_row(&s_list, &r);
    /* Step 5 (1b, decisions 21-24): Head, Body and Legs, each Story or any unlocked outfit. Not
     * with the Vault suit (W-1, the user: "hide those section and accessories when selected"). */
    for (int p = 0; p < OUTFIT_PART_COUNT && !suit; p++) {
        const int v = outfit_get_part(p);
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_CHOICE;
        r.label = gp_tr(outfit_part_title(p));
        r.value = gp_tr(outfit_title(v));
        r.desc = part_desc(p, v);
        r.id = ROW_PART + p;
        r.wide = 1;
        gp_list_row(&s_list, &r);
    }
    s_acc_row = -1;
    if (outfit_acc_any_unlocked() && !suit) {   /* step 4: at the bottom (1b), once one is unlocked */
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_NOTE;
        r.label = "";
        r.id = -1;
        gp_list_row(&s_list, &r);
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_ACTION;
        r.label = gp_tr(N_("Accessories"));
        r.desc = gp_tr(N_("Hats, the cigar, the gas mask and the sunglasses."));
        r.id = ROW_ACC;
        gp_list_row(&s_list, &r);
        s_acc_row = 1 + OUTFIT_PART_COUNT + 1;  /* Outfit, Head, Body, Legs, the gap, Accessories */
    }
    if (n < OUTFIT_COUNT + 2) {         /* Story, the four outfits and the Vault suit */
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_NOTE;           /* a blank line first (the kit's gap, as the setup's Continue) */
        r.label = "";
        r.id = -1;
        gp_list_row(&s_list, &r);
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_NOTE;
        r.label = gp_tr(N_("More outfits join as the story puts Conker in them."));
        r.id = ROW_LOCKED;
        gp_list_row(&s_list, &r);
    }
    e = gp_list_end(&s_list);

    if (e.kind == GP_EV_BACK) {
        fprintf(stderr, "[OUTFITS] closed (B / Esc)\n");
        outfit_cam_want(0);             /* the camera glides back */
        return 0;
    }
    if (e.id == ROW_ACC && e.kind == GP_EV_CHOOSE) {
        s_sub = 1;
        gp_list_open(&s_acc_list);
        fprintf(stderr, "[OUTFITS] accessories page\n");
        return 1;
    }
    if (e.id == ROW_OUTFIT && (e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT || e.kind == GP_EV_CHOOSE)) {
        if (n < 2)
            gp_sound(GP_CUE_CANT);
        else                            /* a whole outfit or Story: every part back to it (decision 24) */
            outfit_pick(step_pick(pick, n, at, e.kind == GP_EV_LEFT));
    }
    if (e.id >= ROW_PART && e.id < ROW_PART + OUTFIT_PART_COUNT
        && (e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT || e.kind == GP_EV_CHOOSE)) {
        const int p = e.id - ROW_PART, v = outfit_get_part(p);
        const int pn = n - (n && pick[n - 1] == OUTFIT_SUIT);  /* the suit has no parts (W-1) */
        int pat = -1;
        for (int i = 0; i < pn; i++)
            if (pick[i] == v)
                pat = i;
        if (pn < 2)
            gp_sound(GP_CUE_CANT);
        else
            outfit_pick_part(p, step_pick(pick, pn, pat, e.kind == GP_EV_LEFT));
    }
    return 1;
}

int outfit_menu_up(void)
{
    return game_page_is(page);
}

/* Step 3b (docs/outfits.md 1b, Claude's defaults): only when he stands on the ground in
 * single player play (the camera then goes round to his front), or on the main menu's
 * boards (no Conker on screen: no camera); elsewhere the game's "can't" sound. */
static int open_how(const char *from)
{
    const char *why = NULL;
    const int how = outfit_cam_ready(&why);
    if (!how) {
        gp_sound(GP_CUE_CANT);
        fprintf(stderr, "[OUTFITS] not opened from %s: %s\n", from ? from : "?", why ? why : "?");
    }
    return how;
}

int outfit_menu_open(const char *from)
{
    int how;
    if (!outfit_menu_ok() || game_page_up() || !(how = open_how(from)))
        return 0;
    InterlockedExchange(&s_fresh, 1);
    if (!game_page_open(page, NULL, "outfits")) {
        InterlockedExchange(&s_fresh, 0);
        return 0;
    }
    outfit_cam_want(how == 2);
    fprintf(stderr, "[OUTFITS] opened from %s (%s)\n", from ? from : "?", how == 2 ? "the camera on him" : "no camera");
    return 1;
}

int outfit_menu_open_over(const char *from)
{
    int how;
    /* from a menu of ours, or (to-do 354) from the Back + Start list's own page */
    if (!outfit_menu_ok() || (game_page_up() && !game_page_building()) || !(how = open_how(from)))
        return 0;
    InterlockedExchange(&s_fresh, 1);
    if (!game_page_open_over(page, NULL, "outfits")) {
        InterlockedExchange(&s_fresh, 0);
        return 0;
    }
    outfit_cam_want(how == 2);
    fprintf(stderr, "[OUTFITS] opened from %s (%s)\n", from ? from : "?", how == 2 ? "the camera on him" : "no camera");
    return 1;
}
