/**
 * Options in the multiplayer Welcome menu (to-do 375; docs/game-style-menus.md
 * 15-16; mp_options_menu.c, mp_options_rows.cpp): "Options" under Profile opens
 * a category list in the game's own cylinder list (Display, Graphics, Sound,
 * Controls, Multiplayer); Multiplayer and Sound are pages of the game's own
 * Configure rows (pickers, checkboxes) made from F2's rows; Display, Graphics
 * and Controls open the Advanced menu's multiplayer set's pages for now (the
 * plan's later steps build Display and Graphics in the game's lists too;
 * Controls stays our pages). RECOMP_MP_OPTIONS=0: no Options item.
 */
#ifndef CONKER_MP_OPTIONS_MENU_H
#define CONKER_MP_OPTIONS_MENU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the game side (mp_options_menu.c, game thread) ----------------------- */

/* The multiplayer menus' dispatcher wrapper (sub_00235450), before and after the game's body. */
void mp_options_menu_before(void);
void mp_options_menu_after(void);
/* The text look-up wrapper: our words for our keys (the categories, the rows' labels), 0 = not ours. */
uint32_t mp_options_menu_text(uint32_t key);
/* 1 while one of our pages of the game's rows is up: no triggers' pictures beside its values (the user 2026-12-06). */
int mp_options_menu_plain_pickers(void);
/* To-do 545, any thread: the row of the list shown now that is the HUD's colour, -1 none. */
int mp_options_menu_colour_row(void);
/* The picker's draw (sub_00233F80, ecx = the picker, the row's item): our pickers' values as words. */
void mp_options_menu_picker_drawn(uint32_t self, uint32_t item);

/* ---- F2's rows for a page (mp_options_rows.cpp) ---------------------------- */

#define MPO_ROWS 40
#define MPO_VALS 16
enum { MPO_CAT_DISPLAY, MPO_CAT_GRAPHICS, MPO_CAT_SOUND, MPO_CAT_CONTROLS, MPO_CAT_MULTIPLAYER, MPO_CAT_COUNT };

typedef struct {
    int kind;                       /* OPT_CHECK, OPT_CHOICE, OPT_SLIDER, OPT_COLOUR (options.h) */
    char key[48];
    char label[96];                 /* F2's English (the game side translates it in the game's language) */
    int count;                      /* CHOICE: values; SLIDER: positions (steps + 1) */
    char value[MPO_VALS][24];       /* CHOICE: the values */
    char name[MPO_VALS][48];        /* CHOICE: their names (English) */
    float lo, step;                 /* SLIDER: position i = lo + i x step */
    char fmt[24];                   /* SLIDER: F2's format ("%.0f %%") */
    int cur;                        /* the value now: CHECK 0 / 1, CHOICE its index, SLIDER its position */
    int greyed;
    int mute;                       /* CHECK: a volume's Mute; label = the volume's ("Mute %s") */
} MpoRow;

#define MPO_SUBS 16
typedef struct {
    int cat;                        /* the page these rows are for (-1 none yet) */
    int sub;                        /* Display / Graphics: the F2 heading's index among subs (else 0) */
    unsigned gen;                   /* bumped at each new snapshot */
    int nsub;                       /* Display / Graphics: F2's headings with rows (English) */
    char subs[MPO_SUBS][48];
    int n;
    MpoRow row[MPO_ROWS];
} MpoPage;

/* Game thread: the page wanted (MPO_CAT_*, -1 none; sub: Display / Graphics' heading); a copy of its rows when it
 * differs from have_gen (1 = copied). */
void mpo_want(int cat, int sub);
int mpo_copy(MpoPage *out, unsigned have_gen);
/* Game thread: a row changed: saved and applied by the overlay thread as F2 does (options_set). */
void mpo_set(const char *key, const char *value);
/* Overlay thread, each frame (overlay.cpp): the wanted page's rows read from F2, the changes applied. */
void mp_options_overlay_tick(void);
/* Any thread: the category's title (English, N_) and the Advanced menu's multiplayer set opened on one category
 * (Display, Graphics, Controls) alone: its Back closes it (advanced_menu.cpp). */
const char *mpo_cat_title(int cat);

#ifdef __cplusplus
}
#endif

#endif
