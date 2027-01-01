/*
 * The 1.0.0 menus' game-style page kit (to-dos 320 first-time setup, 321
 * Advanced, 322 the save list; docs/menus-1.0.0.md,
 * docs/research/menus-1.0.0/a-page-kit.md section 6): pages drawn by the
 * overlay in the look of the game's own menus (its font from game_font.c,
 * the letters' pulse and drift, its button pictures and backdrop).
 *
 * The overlay shows a page as its menu kind MENU_GAME: while one is up the
 * pad, keys and mouse are the page's (the game's pad is blocked, the game
 * keeps running underneath), and B / Esc belong to the page, not the menu.
 * A feature (setup, Advanced, save list) opens its page with
 * game_page_open(); its builder runs once per overlay frame inside the ImGui
 * frame and draws with the kit's widgets. Everything new is behind
 * settings_preview (on since 0.9.0).
 */
#ifndef GAME_PAGE_H
#define GAME_PAGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* A page's builder: overlay (executor) thread, inside the ImGui frame, once a
 * frame while the page is up; w and h are the picture's size. Return 0 to
 * close the page (and with it the menu). */
typedef int (*GamePageFn)(void *user, unsigned w, unsigned h);

/* Any thread: show `fn` as a game-style page. `name` is for the log. Nonzero
 * when asked; 0 when another menu of ours is up (nothing happens). */
int  game_page_open(GamePageFn fn, void *user, const char *name);
/* The same from a menu of ours that gives way to it (the Back + Start list's
 * Outfits row, to-do 59): overlay thread, inside that menu's frame. Also from
 * inside a page's builder (to-do 354: the Back + Start list is a page itself):
 * the next frames show `fn` in its place. */
int  game_page_open_over(GamePageFn fn, void *user, const char *name);
/* Overlay thread: a page's builder is running (game_page_open_over switches). */
int  game_page_building(void);
/* Any thread: a page drew an on-screen keyboard within the last moment (to-do
 * 355: a key that types is typing there, not a key of ours). */
int  game_page_typing(void);
/* Any thread: a game page is up (or asked for). */
int  game_page_up(void);
/* Any thread: that page (its builder) is the one up (or asked for). */
int  game_page_is(GamePageFn fn);
/* Any thread: close the page that is up (as if its builder returned 0). */
void game_page_close(void);

/* The kit's own demo page (every widget on one page, for look tests and
 * shots through the command pipe): the console's `gamepage demo` (--debug). */
int  game_page_demo(void);

/* ---- The kit's widgets: inside a builder only (overlay thread) ------------
 * Positions are the game's page units: x right, y up, 0 in the middle of the
 * picture, scaled as the main menu's page (about 0.81 px a unit at 720 lines). */

/* The game's fonts by the page's language: PAGE = what the game's own menu pages
 * draw with, the title fonts (FrontendTitle, the gold titles' fat-face italic;
 * FrontendTitleJapanese: the 298 box's Japanese is that size, look gate
 * 2026-12-02), so PAGE and TITLE draw alike (0 = PAGE: a zeroed GpText is
 * valid); TEXT = ConkerFont / ConkerFontJapanese (the in-game words: plain, for
 * long lines). A character a font lacks comes from the next (title, then text,
 * then a Windows font). */
enum { GP_FONT_PAGE = 0, GP_FONT_TITLE = 1, GP_FONT_TEXT = 2 };
enum { GP_ALIGN_LEFT = 0, GP_ALIGN_CENTRE = 1, GP_ALIGN_RIGHT = 2 };

/* How a text looks (the game's text draw and glow wrapper; game_page.cpp). */
typedef struct {
    int   font;                 /* GP_FONT_* */
    float size;                 /* the game's size x its style's [+0x28] (298's lines 43.2) */
    float r, g, b, a;           /* colour 0..1; a times the page's fade */
    int   glow;                 /* 0 none, 1 pulse (alpha), 2 drift, 3 both */
    float strength;             /* the glow wrapper's (298's lines 0.9, its rows 0.5) */
    float shadow;               /* drop shadow alpha (the page style's 0.9), 0 none */
    float z;                    /* page units towards the eye (bigger, and its shadow
                                   moves with the depth as the game's) */
    float halo;                 /* 0..1: the screen glow round the letters */
    int   align;                /* GP_ALIGN_*: about x */
    float wide;                 /* the letters' width, times the font's own; 0 = 1 */
} GpText;

/* One line at (x, y) as a text element of the game's page has it (y = a little
 * above the letters' tops: the page style moves the pen 24 x size / 30 left and
 * up from there). Returns its width. */
float gp_text(float x, float y, const char *utf8, const GpText *t);
float gp_text_width(const char *utf8, const GpText *t);
/* The game's own multiplayer lettering (to-dos 465, 510, 430): its boards and HUD print ConkerFont, wider than the
 * story's bubbles, white or a player's colour, titles in amber (255, 175, 0) a quarter wider still (mp_board_draw
 * 0x0022AD60). gp_mp_text draws it with the letters' middle at `mid` and its edge (or middle) at x exactly. */
enum { GP_MP_WHITE = 0, GP_MP_TITLE = 1 };
GpText gp_mp_style(float size, int look, float a, int align);
float gp_mp_text(float x, float mid, const char *utf8, const GpText *t);
/* Wrapped to `width` (Latin at spaces, Japanese between characters); returns the height. */
float gp_text_wrapped(float x, float y, float width, const char *utf8, const GpText *t,
                      float line_gap);
/* To-do 354: the lines gp_text_wrapped makes of it at `width` (nothing drawn). */
int   gp_text_lines(float width, const char *utf8, const GpText *t);
/* The game's dark soft-edged backdrop, a square of half size `half` (Options: 720);
 * _rect stretched (a list page: GP_LIST_BACK_W x GP_LIST_BACK_H). The strongest
 * backdrop drawn in a frame is how far the game's own page beneath gives way. */
void  gp_backdrop(float half, float alpha);
void  gp_backdrop_rect(float half_w, float half_h, float alpha);
/* To-do 355 (the cheat menu in the top right corner): the same picture as a box, dark over
 * x0..x1, y0..y1 (page units of the whole picture, y up) and fading out over `fade` round
 * it, the corners rounded as the picture's (its edges and corners kept, the middle
 * stretched). Not moved by gp_page_column. */
void  gp_backdrop_box(float x0, float y0, float x1, float y1, float fade, float alpha);
/* To-do 320 (the setup's pages on the left, Berri's dance clear on the right): from
 * here to the end of this frame the page is a column: x = 0 is `centre` (page units
 * of the whole picture), everything drawn is `scale` times its size about there (1 =
 * as always), and the kit's fit widths (gp_question's and gp_choice's lines and
 * answers, a list's title, description and rows, which close up across) are
 * `width` (page units of the whole picture) instead of the picture's. Mouse hits
 * follow. Called again in a frame it replaces the last; each frame starts without. */
void  gp_page_column(float centre, float width, float scale);
/* To-do 355 (the cheat menu on main menu Options, clear of the fire imp): from here to the end of
 * this frame the page is drawn `dy` page units (of the whole picture) higher; mouse hits follow.
 * gp_backdrop_box is not moved (its box is the caller's, in the whole picture's units). */
void  gp_page_lift(float dy);
/* Half the page's width in its units: the column's (gp_page_column) or the picture's. */
float gp_half_width(void);
/* Half the whole picture's width in page units (547 at 4:3, 729 at 16:9, 957 at 21:9). */
float gp_picture_half_width(void);
#define GP_LIST_BACK_W 1300.0f
#define GP_LIST_BACK_H 1020.0f
/* The page's language ("" English, "de", "fr", "es", "it", "ja": the Text language)
 * and an English text in it (lang\<code>.txt). */
const char *gp_lang(void);
const char *gp_tr(const char *en);

/* This frame's presses (GP_IN_*): pad, the menus' keys (W / S / A / D and the
 * arrows move, E / Space / Enter choose, Q / Esc / Backspace / B back), right click. */
enum { GP_IN_LEFT = 1, GP_IN_RIGHT = 2, GP_IN_UP = 4, GP_IN_DOWN = 8, GP_IN_CHOOSE = 16,
       GP_IN_BACK = 32,
       GP_IN_REPEAT = 64 };     /* the up / down is a held key's repeat, not its press (lists
                                   stop at their ends then, rather than wrap) */
int   gp_input(void);
/* A game sound (played on the game's next frame; several a frame are kept). The
 * menus' own (RECOMP_CUE_LOG=1, 2026-12-02): menu_pause_horiz / _vert / _select
 * (the front end's lists play _vert down and _horiz sideways; the pause menu plays
 * _select for A and for B, so GP_CUE_BACK is it: a board page's B plays none),
 * xlive_menu_nooption (can't; heard on the main menu, not checked in a level). */
enum { GP_CUE_MOVE = 0xD14, GP_CUE_DOWN = 0xD16, GP_CUE_CHOOSE = 0xD16,
       GP_CUE_HORIZ = 0xD14, GP_CUE_VERT = 0xD16, GP_CUE_SELECT = 0xD15,
       GP_CUE_CANT = 0xAD4, GP_CUE_BACK = 0xD15 };
void  gp_sound(int cue);

/* The Yes / No question in the look of to-do 298's box: two lines ("\n"
 * between) and the two answers, Yes left and No right, placed by their widths
 * (any words), centred as a pair; the cursor on No first (gp_question_open) or
 * on Yes (gp_question_open_at(q, 1)); no answer in its first 0.25 s (to-do
 * 272). Fades in and out over 0.25 s. gp_question returns GP_ANSWER_NONE while
 * it is up or fading out, then the answer. */
enum { GP_ANSWER_NONE = 0, GP_ANSWER_YES, GP_ANSWER_NO, GP_ANSWER_BACK };
typedef struct {
    double opened_at, answered_at;
    int    yes;                 /* the cursor: 1 Yes */
    int    answer;
    float  alpha;
    float  level[2];            /* No, Yes: how lit (0..1) */
    float  last_mx, last_my;
    int    quiet_no;            /* set after open: no move sound when the cursor lands on No
                                   (the caller plays its own: the setup's frog, to-do 320) */
} GpQuestion;
void  gp_question_open(GpQuestion *q);         /* any thread; the cursor on No */
void  gp_question_open_at(GpQuestion *q, int yes_first);   /* any thread */
int   gp_question(GpQuestion *q, const char *text, const char *yes, const char *no);

/* To-do 320 (the setup's Gameplay Experience: Updated / Original / Custom, and its
 * last page's one answer): gp_question's look with 1 .. GP_CHOICE_MAX answers in a
 * row, left to right as given, placed by their widths and centred as a group;
 * left / right and the mouse move the cursor (no wrap), A / a click chooses, B /
 * Esc / a right click backs. A row that would shrink under 0.8 of its size (a
 * narrow column) stands as a column of answers instead, the lines moved up (up /
 * down move then too). Fades in and out as gp_question; gp_choice returns
 * GP_CHOICE_NONE while it is up or fading out, then the answer's index or
 * GP_CHOICE_BACK. `alpha` is the page's fade and `bottom` the last answer's y
 * (for the caller's own lines under them). */
#define GP_CHOICE_MAX 4
enum { GP_CHOICE_NONE = -1, GP_CHOICE_BACK = -2 };
typedef struct {
    double opened_at, answered_at;
    int    cursor;                  /* the answer with the cursor */
    int    answer;
    float  alpha;
    float  level[GP_CHOICE_MAX];    /* how lit (0..1) */
    float  last_mx, last_my;
    float  bottom;                  /* the lowest answer's y (page units) this frame */
    float  lift;                    /* how far the lines moved up this frame (stacked) */
    int    quiet;                   /* set after open: bit k = no move sound when the cursor
                                       lands on answer k (the setup's frog on "Bug off") */
} GpChoice;
void  gp_choice_open(GpChoice *c, int cursor);  /* any thread */
int   gp_choice(GpChoice *c, const char *text, const char *const *answers, int n);

/* ---- Lists: tabs, rows, the description line, prompts (game_page_list.cpp) --
 * Immediate mode, inside a builder: gp_list_begin, a gp_list_row per row (all
 * of them: the list scrolls itself), gp_list_end draws it all and hands back
 * this frame's event. Texts are shown as given: translate them first (gp_tr).
 * Input: up / down move (pad, W / S, arrows, the mouse over a row, the wheel
 * scrolls), left / right change (A / D, arrows, a click on a chevron or the bar,
 * a drag on the bar), A / E / Space / Enter / a click choose, B / Esc / Q /
 * Backspace / a right click back, LT / RT / Page Up / Page Down / a click on a
 * tab's title switch tabs; up / down held repeat (stopping at the list's ends).
 * Sounds: the game's menu cues (GP_CUE_*). */
enum { GP_ROW_ACTION = 0,       /* a line that does something on A (a save, New Game) */
       GP_ROW_CHOICE,           /* a value between chevrons, left / right */
       GP_ROW_TOGGLE,           /* the game's on / off pair: "Off \ On", the value lit */
       GP_ROW_SLIDER,           /* a bar and its value */
       GP_ROW_HEADING,          /* a heading: not a stop for the cursor */
       GP_ROW_NOTE,             /* a dim line of text: not a stop */
       GP_ROW_TEXT };           /* to-dos 341 / 342: the label left and `value` right, no chevrons;
                                   a stop, A gives GP_EV_CHOOSE (a name, a leaderboard line) */
typedef struct {
    int   kind;                 /* GP_ROW_* */
    const char *label;
    const char *value;          /* CHOICE: the value shown; TOGGLE: NULL = "Off" / "On" */
    const char *value_off;      /* TOGGLE: the two words (NULL: gp_tr("Off") / gp_tr("On")) */
    int   on;                   /* TOGGLE: 1 On */
    float frac;                 /* SLIDER: where the bar is, 0..1 */
    const char *desc;           /* the description line while it has the cursor (or NULL) */
    int   greyed;               /* dim, can't be changed (the "can't" sound); desc says why */
    int   indent;               /* under a parent row */
    int   id;                   /* the caller's, handed back in events */
    int   inert;                /* TEXT: a line to read, not a stop (a leaderboard's lines) */
    int   wide;                 /* CHOICE: the value (and its left chevron) takes the room a
                                   short label leaves (to-do 59: Outfits' one row in its
                                   narrow column, "Vampire Hunter" and longer translations) */
    int   swatch;               /* TEXT: 1 = a splotch of rgb in the value's place (to-do 545) */
    float rgb[3];
} GpRow;

enum { GP_EV_NONE = 0, GP_EV_LEFT, GP_EV_RIGHT, GP_EV_CHOOSE, GP_EV_SET, GP_EV_BACK, GP_EV_TAB };
typedef struct {
    int   kind;                 /* GP_EV_*: LEFT / RIGHT / CHOOSE / SET on a row; BACK; TAB */
    int   row, id;              /* the row's index this frame and its id */
    float frac;                 /* GP_EV_SET: the slider's new place (dragged, clicked) */
    int   tab;                  /* GP_EV_TAB: the tab asked for (the list switches itself) */
} GpEvent;

#define GP_LIST_MAX 256
typedef struct {
    int    cursor;              /* the row with the cursor (an index of this frame's rows) */
    int    tab;                 /* the tab shown */
    int    max_rows;            /* set after gp_list_open: at most this many rows shown (0 = as
                                   many as fit; to-do 355's short list in the top right corner) */
    /* To-do 354 (the Back + Start list's box, the user 2026-12-05: "use the old text size, with
     * the new menu area/space being taken up" and "center the descriptions"): set before
     * gp_list_end (gp_list_open clears them), 0 = as always. */
    float  row_pitch;           /* the rows' spacing, page units of the column (42) */
    float  desc_h;              /* the room under the title for the description (84; 110 in a
                                   narrow column) */
    int    desc_centre;         /* 1: the description's lines centred */
    int    flat;                /* 1: the lit row isn't drawn nearer (it slid towards the middle of the picture; the Jukebox's box) */
    float  rows_w;              /* gp_list_end: the widest action row's label, unlit, page units of
                                   the column (to-do 354: a box drawn to fit next frame) */
    float  bottom;              /* gp_list_end: the lowest shown row's lower edge this frame
                                   (page units; for a backdrop drawn to fit next frame) */
    float  scroll;              /* the first row shown (eased towards scroll_to) */
    float  scroll_to;
    double opened_at;
    float  alpha;
    float  lit[GP_LIST_MAX];    /* each row's lit level (0..1) */
    float  last_mx, last_my;
    int    drag;                /* a slider row being dragged + 1, 0 none */
    int    pad_last;            /* the prompts show the pad's pictures (else key names) */
} GpList;

void  gp_list_open(GpList *l);  /* any thread: the cursor on the first row that takes it */
/* title: the page's (gold, NULL = none); tabs: their titles (NULL / 0 = none). */
void  gp_list_begin(GpList *l, const char *title, const char *const *tabs, int ntabs);
void  gp_list_row(GpList *l, const GpRow *r);
GpEvent gp_list_end(GpList *l);

/* Button prompts along the bottom of the page: the pad's pictures when the pad
 * was used last, else the key names; words translated by the caller. */
enum { GP_BTN_A, GP_BTN_B, GP_BTN_X, GP_BTN_Y, GP_BTN_TABS, GP_BTN_LEFTRIGHT, GP_BTN_LB_F,   /* LB / the F key */
       GP_BTN_BUMPERS };        /* to-do 481: LB and RB (a box, no picture) / the Left and Right arrow keys */
void  gp_prompts(const int *buttons, const char *const *words, int n);
/* To-do 481 (the room code keypad, whose keys are not the menus'): this frame's key names for the next gp_prompts'
 * prompts while the keys are shown, one per prompt in its order (NULL = the kit's own); at most 8. */
void  gp_prompts_keys(const char *const *keys, int n);
/* To-do 367: the prompt clicked this frame (GP_BTN_*, as last drawn), -1 none: for a page drawn by hand. */
int   gp_prompt_clicked(void);
/* To-do 367: this frame's prompts centred at x (page units; 0 = the page's middle, as each frame starts). */
void  gp_prompts_x(float x);
/* To-do 367: this frame's prompt words at full strength (on a dark plate, not the kit's own backdrop). */
void  gp_prompts_bright(void);
/* To-do 367: the rest of this frame's letters as wide as on a 16:9 picture, whatever the picture's shape. The game's
 * own letters are a third wider at 4:3 and narrower on ultrawide screens, and the kit follows them; a table of many
 * columns drawn by hand can't (4:3: the columns ran into each other). */
void  gp_letters_169(void);
/* To-do 367: a page drawn by hand (no list or keyboard) calls this each frame so its prompts follow the pad or the
 * keys; *pad_last starts at -1 and is the caller's to keep. */
void  gp_input_kind(int *pad_last);
/* To-do 377: a key's or button's name in the prompts' small box ("LB", "Ctrl+C"), centred at (x, y)
 * page units, alpha a; draw 0 only measures. Its width. */
float gp_keycap(const char *name, float x, float y, float a, int draw);
/* To-do 355: this frame's prompts (the lists' and the keyboard's too) at y, page units of
 * the column; 0 = along the page's bottom (each frame starts so). Placed so in a column,
 * they shrink to fit its width. */
void  gp_prompts_y(float y);
/* To-do 354: this frame's prompts shrink to fit `w` (page units of the column), 0 = as always. */
void  gp_prompts_fit(float w);
/* To-do 354: this frame's prompts at `k` of their size, `gap` between them (page units of the
 * column at full size; 54); 0 = as always. */
void  gp_prompts_size(float k, float gap);

/* ---- An on-screen keyboard (game_page_list.cpp; to-do 342, the boss rush's name) --
 * The page's gold title, the text being typed with its caret, and a grid of keys in
 * the page font: the letters (Shift switches capitals), digits, - _ . !, then Shift,
 * Space, Delete and Done. The d-pad, the left stick, the arrows and the mouse move;
 * A or a click types the key under the cursor; B deletes the last letter (backs out
 * when there is none); Y is Done. A real keyboard types straight in (printable ASCII;
 * W / A / S / D are letters here), Backspace deletes, Enter is Done, Esc backs out.
 * gp_keyboard returns GP_KEYS_NONE while it is up, then GP_KEYS_DONE (the text in
 * k->text, spaces at its ends trimmed) or GP_KEYS_BACK (k->text as it was opened). */
#define GP_KEYS_MAX 24
#define GP_KEYS_N   44                  /* the grid's keys: 40 + Shift, Space, Delete, Done */
enum { GP_KEYS_NONE = 0, GP_KEYS_DONE, GP_KEYS_BACK };
/* To-do 355 (the Enter Cheat keyboard): the layouts. NAME is the boss rush's (above); ABC is
 * letters only: A-Z (typed as capitals) in rows of 9, Delete and Done, the letters gold, the
 * key with the cursor white (the user's pick over a QWERTY one, 2026-12-05). */
enum { GP_KEYS_NAME = 0, GP_KEYS_ABC };
typedef struct {
    char   text[GP_KEYS_MAX + 1];
    char   was[GP_KEYS_MAX + 1];        /* the text at open (Back puts it back) */
    int    max;                         /* letters at most (1 .. GP_KEYS_MAX) */
    int    cursor;                      /* the key with the cursor */
    int    caps;                        /* 1: capitals */
    double opened_at;
    float  lit[GP_KEYS_N];
    float  last_mx, last_my;
    int    pad_last;                    /* the prompts show the pad's pictures */
    int    layout;                      /* GP_KEYS_*: set after gp_keyboard_open (0 = the name's) */
    char   note[96];                    /* a line above the letters (the caller's: "Wrong code"), "" none */
    int    note_bad;                    /* 1: the note in red */
    int    mask;                        /* 1: the letters shown as stars (streamer mode); set each frame */
} GpKeyboard;
void  gp_keyboard_open(GpKeyboard *k, const char *text, int max);   /* any thread */
int   gp_keyboard(GpKeyboard *k, const char *title);
/* The next gp_keyboard's keys spaced to fit within +-half_width page units of the middle, when they are wider (the
 * Servers page's password keyboard in the Join page's pane at 4:3, 2026-12-17); 0 or more than they need: as they are.
 * Game thread, once a frame before gp_keyboard. */
void  gp_keyboard_fit(float half_width);

/* ---- To-do 356: a picture of the game's, plain fills (game_page_list.cpp) ---
 * gp_cache_picture: a loose texture the carve made (<save>\assets\<rel>, e.g.
 * "aid\recomp\ctrl\controlS.rba"; never shipped), decoded once and kept, drawn
 * with (x0, y0) its top left and (x1, y1) its bottom right in page units (y up),
 * u0..u1 / v0..v1 of it, times the colour; 0 = not there (not carved yet).
 * gp_fill: a rectangle in page units, alpha a_top at its top to a_bottom at its
 * bottom (scan lines, a band). Inside a builder. */
int   gp_cache_picture(const char *rel, float x0, float y0, float x1, float y1, float u0,
                       float v0, float u1, float v1, float r, float g, float b, float a);
/* To-do 545: gp_cache_picture with the multiplayer HUD's blue shown as `to` (hud_colour_map); the picture is made
 * again when `to` changes. */
int   gp_cache_picture_tint(const char *rel, float x0, float y0, float x1, float y1, float u0,
                            float v0, float u1, float v1, const float to[3], float a);
void  gp_fill(float x0, float y0, float x1, float y1, float r, float g, float b, float a_top,
              float a_bottom);

/* ---- An options list (game_page_list.cpp): F2's rows (options.h) ----------
 * One per page; the Advanced menu's categories and the setup's lists. Each tab
 * picks its rows: an F2 tab (all its rows, its headings as heading rows), one
 * of its headings, or a list of keys. Rows are collected again after every
 * change (greying, parents, presets follow at once); a change is
 * options_set(key, value) (saved and applied as F2's). */
#define GP_OPT_PRESET_KEY "(preset)"    /* in a key list: the Quality preset's row (it has no key) */
typedef struct {
    const char *title;          /* English (N_): the tab's title, translated with gp_tr */
    const char *f2_tab;         /* F2's tab ("Graphics") ... */
    const char *section;        /* ... only under this heading ("Water"), NULL = all of it */
    const char *keys;           /* or these keys, in this order ("fog|screen_haze|water"); "#Water" =
                                   that F2 heading (of f2_tab when given) as a heading row */
    const char *skip;           /* rows left out ("mp_tag_scale|mp_full_anim": shown on another
                                   page; to-do 370), NULL = none */
} GpOptTab;

typedef struct {
    const char *title;          /* the page's title (English, N_), NULL = none */
    const GpOptTab *tabs;
    int   ntabs;
    /* A value of a choice left out (the setup: Cutscene blur without Original): 1 = out. */
    int  (*hide_value)(const char *key, const char *value, void *user);
    /* After a change (side effects: Underwater Shimmer on also sets poo_fix = 1). */
    void (*changed)(const char *key, const char *value, void *user);
    void *user;
    /* To-do 320 (the setup's lists): an action row after the rows (English, N_; NULL =
     * none): A / Enter / a click on it makes gp_options return GP_EV_CHOOSE. */
    const char *done;
    /* To-do 545: A on a colour's row (OPT_COLOUR): the caller shows its screen. NULL = the row does nothing. */
    void (*open)(const char *key, void *user);
} GpOptSpec;

typedef struct {
    GpList list;
    int    dirty;               /* collect the rows again before the next frame */
    void  *impl;                /* the kit's (rows copied from options_rows) */
} GpOptions;

void  gp_options_open(GpOptions *o);           /* any thread */
/* A frame of the page: GP_EV_BACK when B / Esc was pressed (the caller closes or
 * goes up), GP_EV_CHOOSE when the spec's `done` row was chosen, else GP_EV_NONE
 * (changes are applied here). */
int   gp_options(GpOptions *o, const GpOptSpec *spec);
void  gp_options_close(GpOptions *o);          /* frees what it keeps (overlay thread) */

/* To-do 66 (multiplayer branch): draw with the kit over the game while no page is up (fn as a
 * builder: inside the ImGui frame, overlay thread; no input taken); page units to pixels inside it
 * (gp_to_px, below). */
void game_page_passive(void *dev, unsigned w, unsigned h, GamePageFn fn, void *user);

/* To-do 192 (the Weapon Selector's wheel): the kit's widgets outside a page, for another
 * feature's HUD (overlay thread, inside the ImGui frame, while no game page is up):
 * between gp_hud_begin (0 = can't draw now) and gp_hud_end, gp_text, gp_backdrop_box ...
 * draw on the background list (behind our menus), the picture's page units as a page's.
 * The draw list (an ImDrawList *) for the HUD's own shapes, page units to pixels, and the
 * pixels in a page unit. */
int   gp_hud_begin(void *dev, unsigned w, unsigned h);
void  gp_hud_end(void);
void *gp_draw_list(void);
void  gp_to_px(float x, float y, float *px, float *py);
float gp_px_per_unit(void);

/* ---- overlay.cpp only ---------------------------------------------------- */
/* One frame of the page that is up: dev = the ID3D11Device. 0: close. */
int  game_page_frame(void *dev, unsigned w, unsigned h);
/* To-do 341: each overlay frame while no game page is up: the kit's HUD (the boss
 * rush's timer at the bottom right, the page font on a black box). */
void game_page_hud(void *dev, unsigned w, unsigned h);
/* The menu closed (any reason: the page's 0, F2, a load...). */
void game_page_closed(void);
/* In overlay.cpp: open MENU_GAME unless another menu of ours is up. */
int  overlay_open_game_page(void);
/* In overlay.cpp: MENU_GAME is the menu that is up or asked for. */
int  overlay_game_page_up(void);
/* In overlay.cpp: close MENU_GAME if it is up. */
void overlay_close_game_page(void);
/* In overlay.cpp: MENU_GAME in place of the menu of ours that is up. */
void overlay_switch_game_page(void);

#ifdef __cplusplus
}
#endif

#endif /* GAME_PAGE_H */
