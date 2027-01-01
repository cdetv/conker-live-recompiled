/*
 * Settings shared by F2 and the 1.0.0 menus' game-style pages (to-dos 320-322;
 * docs/research/menus-1.0.0/a-page-kit.md section 4): one way to change an
 * option so the two never drift apart.
 */
#ifndef OPTIONS_H
#define OPTIONS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Save `value` for `key` in settings.ini and apply it to the running game as
 * F2's row does (overlay.cpp options_apply), unless the environment decides
 * it. Overlay thread (the game pages' builders run there). 0: not saved. */
int options_set(const char *key, const char *value);

/* F2's rows, as the game-style pages show them. Not a second table: F2's own
 * tab code is run in a scratch ImGui context and its row helpers record each
 * row, as --dump-settings does for the launcher's Settings tab, so the pages
 * can never drift from F2. Without the --debug rows (those stay F2's). */
enum {
    OPT_TAB,        /* F2's tab: label "Display" ... */
    OPT_SECTION,    /* a heading */
    OPT_CHECK,      /* on / off: "0" / "1" */
    OPT_CHOICE,     /* one of values[] */
    OPT_SLIDER,     /* lo..hi, shown with fmt */
    OPT_GROUP,      /* a heading with a box that sets group_keys at once */
    OPT_NOTE,       /* a line of text */
    OPT_LINE,       /* a plain line */
    OPT_PRESETS,    /* the Quality preset buttons (settings_preset_*) */
    OPT_COLOUR      /* a colour (six hex digits), picked on a screen of its own (to-do 545) */
};

typedef struct OptRow {
    int kind;
    const char *label;          /* F2's English text (N_): translated by the page */
    const char *key;            /* settings.ini key; NULL for headings, notes, groups */
    const char *tip;            /* F2's tip = the page's description; NULL = none */
    const char *tab;            /* the F2 tab it is on */
    const char *section;        /* the heading over it; NULL = none */
    const char *needs;          /* the dump's "needs" name, or NULL */
    const char *const *needs_on;    /* the values `needs` must have (a choice) */
    int needs_on_n;
    const char *parent;         /* shown only while this key is on ... */
    const char *parent_value;   /* ... or has one of these ("bat|pan") */
    int greyed;                 /* greyed out in F2 now */
    int next_start;             /* takes effect when the game is started again */
    /* OPT_CHOICE */
    int count;
    const char *const *values;
    const char *const *names;   /* English (N_) */
    unsigned off;               /* bit i: values[i] can't be picked now */
    const char *off_tip;
    /* OPT_SLIDER */
    float lo, hi;
    const char *neutral;        /* the original value (F2's reset) */
    const char *fmt;            /* printf format of the value ("%.0f %%") */
    const char *mute;           /* a sound channel's mute key, or NULL */
    /* 0 = automatic (HDR's Paper White / Peak): shown as auto_fmt with auto_v (F2's
     * "%.0f nits (Windows)" with Windows' value), the bar at auto_v; NULL = none */
    const char *auto_fmt;       /* English (N_) */
    float auto_v;
    /* OPT_GROUP */
    int group_n;
    const char *const *group_keys;
    const char *const *group_on;
    const char *const *group_off;
} OptRow;

/* F2's rows now (values, greying and off bits as they are this moment), in
 * F2's order, tabs and headings included; *rows stays valid until the next
 * call. Overlay thread, inside or outside an ImGui frame. Cheap enough per
 * page open or per change, not meant for every frame. */
int options_rows(const OptRow **rows);
/* The row of `key` from the last options_rows, or NULL. */
const OptRow *options_find(const char *key);

#ifdef __cplusplus
}
#endif

#endif /* OPTIONS_H */
