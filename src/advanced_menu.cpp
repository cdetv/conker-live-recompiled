/*
 * The Advanced menu (to-do 321; docs/menus-1.0.0.md sections 1-3, 7, 8): F2's
 * settings in the game's own menus (main menu Options, the single player pause
 * screen), drawn with the game-style page kit (game_page.h, gp_options).
 *
 * The first page lists the categories (the user's: Display, Graphics, Sound,
 * Fixes, Extras); each opens its page of F2's own rows (options_rows), with
 * tabs switched by the bumpers, Page Up / Page Down or a click on a tab's
 * title: Display = Screen (Screen + HDR, its sliders too: answer 12) and User
 * Interface (HUD, Speech bubbles, Language, On screen: A2); Graphics = a tab
 * per F2 heading; Sound and Fixes one page each (Fixes with its headings);
 * Extras = Extras (Main menu with Menu Layout and Pub Crawl, Melee, and the
 * Weapon Selector's heading once that cheat is unlocked) and Unload
 * Reloaded (the group's switch and rows). Controls (to-do 356, after Sound: the
 * user's design of 2026-12-05) is its own pages, controls_menu.cpp. Multiplayer
 * (to-do 370, after Controls; the user 2026-12-05) is F2's three multiplayer
 * rows (Kill list size, Name tag size, Distant players), left out of Display and
 * Graphics here ("Move them there"; F2 keeps them where they are). Left out,
 * as asked: Texture Packs (A3), the Speaker test (12) and every --debug row
 * (options_rows has none of them). B goes back a page; on the first page it
 * closes the menu. The pages follow the Text language (answer 9: gp_tr).
 *
 * No table of rows here: each tab names F2 headings, and the rows under them
 * are read from F2 when a category opens, so a row added to F2 under one of
 * them shows here too. A tab made of several headings is handed to the kit as
 * a key list ("#Heading" marks where each heading starts: the kit shows none
 * yet, see gp_options' opt_pick).
 *
 * Its ways in are the game's own, built in recomp_manual.c (section "The
 * Advanced menu's two ways in"). Behind settings_preview (on since 0.9.0).
 */
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "advanced_menu.h"
#include "controls_menu.h"
#include "game_page.h"
#include "hud_colour.h"
#include "jukebox.h"
#include "options.h"
#include "settings.h"
#include "ui_text.h"

/* ── The categories (the user's words, docs/menus-1.0.0.md 1) ─────────── */

enum { CAT_DISPLAY, CAT_GRAPHICS, CAT_SOUND, CAT_CONTROLS, CAT_MULTIPLAYER, CAT_FIXES,
       CAT_EXTRAS, CAT_JUKEBOX, CAT_COUNT };

static const char *const s_cat_title[CAT_COUNT] = {
    N_("Display"), N_("Graphics"), N_("Sound"), N_("Controls"), N_("Multiplayer"), N_("Fixes"),
    N_("Extras"), N_("Jukebox"),        /* to-do 518: its own page, jukebox_menu.c */
};

/* To-do 370: F2's multiplayer rows (Display > HUD's two, Graphics' Distant players), in
 * the user's order; only on the Multiplayer page (the other tabs skip them). */
#define MP_KEYS "mp_hud_colour|mp_killfeed_scale|mp_tag_scale|mp_name_filter|mp_hide_hud|score_line|mp_hide_crosshair|mp_full_anim|mp_detail" \
                "|host_takeover|streamer_mode|streamer_hide_name"

/* To-dos 375 / 376: the multiplayer Options set (advanced_menu_open_mp): its categories, and
 * the rows left out of them (the user's list, then Claude's, accepted 2026-12-05 night); the
 * speech bubbles are a whole heading, left out of User Interface's headings below. */
static int s_mp_set;
#define MP_SET_SKIP MP_KEYS "|hide_hud|pause_screen|speedrun_timer|speedrun_cutscenes|livesplit|cutscenes_43" \
                    "|cutscene_blur|poo_fix|cutscene_volume|pause_silence|pause_on_focus_loss|air_meter"
#define UI_SECTIONS_MP "HUD|Language|On screen"

static bool cat_shown(int c)
{
    return !s_mp_set || (c != CAT_FIXES && c != CAT_EXTRAS && c != CAT_JUKEBOX);
}

/* A tab: its title (English, N_), F2's tab and the F2 headings it shows ('|'
 * between; NULL = all of F2's tab). */
struct TabDef {
    const char *title, *f2_tab, *sections;
};

static const TabDef s_display_tabs[] = {
    { N_("Screen"), "Display", "Screen|HDR" },
    { N_("User Interface"), "Display", "HUD|Speech bubbles|Language|On screen" },
};
static const TabDef s_sound_tabs[] = { { N_("Sound"), "Sound", NULL } };
static const TabDef s_fixes_tabs[] = { { N_("Fixes"), "Fixes", NULL } };
static const TabDef s_extras_tabs[] = {
    { N_("Extras"), "Extras", "Main menu|Melee|Challenge|Weapon Selector" },  /* the last once its cheat is unlocked (F2 has it then) */
    { N_("Unload Reloaded"), "Extras", "Unload Reloaded" },
};
/* Graphics: one tab per heading of F2's Graphics tab, read from F2 (cat_build). */

#define ADV_TABS_MAX 12

/* ── State (overlay thread, except s_fresh) ───────────────────────────── */

static volatile int s_fresh;            /* set by advanced_menu_open: start on the first page */
static int s_view = -1;                 /* -1 the categories, else the category open */
static GpList s_list;                   /* the first page */
static GpOptions s_opt;                 /* the category's page */
static int s_opt_live;                  /* s_opt holds rows (gp_options_close owed) */
static int s_tab[CAT_COUNT];            /* the tab each category was left on (this run) */
static std::string s_desc[CAT_COUNT];   /* the first page's descriptions, translated */

/* The open category's tabs: GpOptTab points into these strings. */
static std::string s_tab_title[ADV_TABS_MAX], s_tab_f2[ADV_TABS_MAX], s_tab_sec[ADV_TABS_MAX],
                   s_tab_keys[ADV_TABS_MAX];
static GpOptTab s_tabs[ADV_TABS_MAX];
static int s_ntabs;

static bool in_list(const char *s, const char *list)
{
    if (!s || !list)
        return false;
    const size_t n = strlen(s);
    for (const char *p = list; *p;) {
        const char *e = strchr(p, '|');
        const size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len == n && !strncmp(p, s, n))
            return true;
        if (!e)
            break;
        p = e + 1;
    }
    return false;
}

static bool same(const char *a, const char *b)
{
    return a && b && !strcmp(a, b);
}

/* A tab of several headings as the kit's key list: F2's rows under them in F2's
 * order, "#Heading" before each heading's rows (not the tab's own name). */
static std::string keys_of(const OptRow *rows, int n, const TabDef &d)
{
    std::string out;
    for (int i = 0; i < n; i++) {
        const OptRow &r = rows[i];
        if (!same(r.tab, d.f2_tab))
            continue;
        if (r.kind == OPT_SECTION) {
            if (in_list(r.label, d.sections) && !same(r.label, d.title))
                out += (out.empty() ? "#" : "|#") + std::string(r.label);
            continue;
        }
        if (!r.key || !*r.key || !in_list(r.section, d.sections))
            continue;
        if (r.kind != OPT_CHECK && r.kind != OPT_CHOICE && r.kind != OPT_SLIDER)
            continue;
        out += (out.empty() ? "" : "|") + std::string(r.key);
    }
    return out;
}

/* Category c's tabs, from F2's rows now. */
static void cat_build(int c)
{
    const OptRow *rows = NULL;
    const int n = options_rows(&rows);
    std::vector<TabDef> defs;
    std::vector<std::string> heads;     /* Graphics: copies of F2's headings */

    switch (c) {
    case CAT_DISPLAY:
        defs.assign(s_display_tabs, s_display_tabs + 2);
        break;
    case CAT_GRAPHICS:
        for (int i = 0; i < n; i++)
            if (rows[i].kind == OPT_SECTION && same(rows[i].tab, "Graphics") && rows[i].label)
                heads.push_back(rows[i].label);
        break;
    case CAT_SOUND:
        defs.assign(s_sound_tabs, s_sound_tabs + 1);
        break;
    case CAT_FIXES:
        defs.assign(s_fixes_tabs, s_fixes_tabs + 1);
        break;
    case CAT_MULTIPLAYER:
        break;                          /* its one tab of keys, below */
    default:
        defs.assign(s_extras_tabs, s_extras_tabs + 2);
        break;
    }
    s_ntabs = 0;
    if (c == CAT_MULTIPLAYER) {
        s_ntabs = 1;
        s_tab_title[0] = s_cat_title[c];
        s_tab_f2[0] = "Display";
        s_tab_sec[0].clear();
        s_tab_keys[0] = MP_KEYS;
    }
    if (c == CAT_GRAPHICS) {
        for (const std::string &h : heads) {
            if (s_ntabs >= ADV_TABS_MAX)
                break;
            const int k = s_ntabs++;
            s_tab_title[k] = h;
            s_tab_f2[k] = "Graphics";
            s_tab_sec[k] = h;
            s_tab_keys[k].clear();
        }
    }
    for (TabDef d : defs) {
        if (s_ntabs >= ADV_TABS_MAX)
            break;
        if (s_mp_set && c == CAT_DISPLAY && d.sections && strstr(d.sections, "Speech bubbles"))
            d.sections = UI_SECTIONS_MP;        /* to-do 375: no speech bubble options */
        const int k = s_ntabs++;
        s_tab_title[k] = d.title;
        s_tab_f2[k] = d.f2_tab;
        s_tab_sec[k] = d.sections ? d.sections : "";
        s_tab_keys[k] = d.sections && strchr(d.sections, '|') ? keys_of(rows, n, d) : "";
    }
    for (int k = 0; k < s_ntabs; k++) {
        s_tabs[k].title = s_tab_title[k].c_str();
        s_tabs[k].f2_tab = s_tab_f2[k].c_str();
        s_tabs[k].section = s_tab_sec[k].empty() ? NULL : s_tab_sec[k].c_str();
        s_tabs[k].keys = s_tab_keys[k].empty() ? NULL : s_tab_keys[k].c_str();
        s_tabs[k].skip = c == CAT_MULTIPLAYER ? NULL : s_mp_set ? MP_SET_SKIP : MP_KEYS;   /* to-dos 370, 375 */
        fprintf(stderr, "[ADVANCED] %s tab %d \"%s\": %s%s\n", s_cat_title[c], k,
                s_tabs[k].title, s_tabs[k].keys ? "keys " : "F2 ",
                s_tabs[k].keys ? s_tabs[k].keys : s_tabs[k].section ? s_tabs[k].section : "(all)");
    }
}

/* The first page's descriptions: what each category holds, in F2's own words (its
 * tabs, or F2's headings, or for Sound its first rows). Again on each return to
 * the first page: the Text language can change in Display. */
static void cats_describe(void)
{
    const OptRow *rows = NULL;
    const int n = options_rows(&rows);
    for (int c = 0; c < CAT_COUNT; c++) {
        std::string d;
        int parts = 0;
        const auto add = [&](const char *en) {
            if (en && *en) {
                d += (d.empty() ? "" : " / ") + std::string(gp_tr(en));
                parts++;
            }
        };
        if (c == CAT_DISPLAY) {
            add(s_display_tabs[0].title);
            add("HDR");
            add("HUD");
            if (!s_mp_set)
                add("Speech bubbles");  /* (left out of the multiplayer set, to-do 375) */
            add("Language");
            add("On screen");
        } else if (c == CAT_EXTRAS) {
            add("Main menu");
            add("Melee");
            add(s_extras_tabs[1].title);
        } else if (c == CAT_JUKEBOX) {
            add(N_("The story's music, to play whenever you like"));
        } else if (c == CAT_CONTROLS) {
            controls_menu_mp_only(s_mp_set);
            for (int i = 0; controls_menu_part(i); i++)
                add(controls_menu_part(i));
        } else if (c == CAT_MULTIPLAYER) {
            /* F2's own names of its rows, in the page's order */
            for (const char *k : { "mp_hud_colour", "mp_killfeed_scale", "mp_tag_scale", "mp_name_filter", "mp_full_anim", "mp_detail",
                                   "host_takeover", "streamer_mode" })
                for (int i = 0; i < n; i++)
                    if (rows[i].key && !strcmp(rows[i].key, k)) {
                        add(rows[i].label);
                        break;
                    }
        } else {
            const char *tab = c == CAT_GRAPHICS ? "Graphics" : c == CAT_SOUND ? "Sound" : "Fixes";
            const bool heads = c != CAT_SOUND;
            for (int i = 0; i < n && parts < 7; i++) {
                const OptRow &r = rows[i];
                if (!same(r.tab, tab))
                    continue;
                if (heads ? r.kind == OPT_SECTION
                          : (r.kind == OPT_SLIDER || r.kind == OPT_CHOICE || r.kind == OPT_CHECK))
                    add(r.label);
                if (!heads && parts >= 4) {
                    d += " ...";
                    break;
                }
            }
        }
        s_desc[c] = d;
    }
}

static void cat_open(int c)
{
    if (c == CAT_CONTROLS) {            /* to-do 356: its own pages */
        controls_menu_mp_only(s_mp_set);    /* to-do 375: Multiplayer and Controller Options */
        controls_menu_open();
        s_view = c;
        fprintf(stderr, "[ADVANCED] %s opened\n", s_cat_title[c]);
        return;
    }
    if (c == CAT_JUKEBOX) {             /* to-do 518: its own page */
        jukebox_menu_start();
        s_view = c;
        fprintf(stderr, "[ADVANCED] %s opened\n", s_cat_title[c]);
        return;
    }
    if (s_opt_live)
        gp_options_close(&s_opt);
    gp_options_open(&s_opt);
    s_opt_live = 1;
    cat_build(c);
    s_opt.list.tab = s_tab[c] < s_ntabs ? s_tab[c] : 0;
    s_view = c;
    fprintf(stderr, "[ADVANCED] %s opened (tab %d)\n", s_cat_title[c], s_opt.list.tab);
}

static void opt_changed(const char *key, const char *value, void *user)
{
    (void)user;
    fprintf(stderr, "[ADVANCED] %s = %s\n", key, value);
}

/* ── The page ─────────────────────────────────────────────────────────── */

static int s_only_cat = -1;             /* to-do 375: one category alone (its Back closes the menu) */

static int s_hud_colour;                /* to-do 545: the HUD Colour screen over the Multiplayer page */

static void opt_open(const char *key, void *user)
{
    (void)user;
    if (!strcmp(key, HUD_COLOUR_KEY)) {
        hud_colour_menu_start();
        s_hud_colour = 1;
        fprintf(stderr, "[ADVANCED] HUD Colour opened\n");
    }
}

static int adv_page(void *user, unsigned w, unsigned h)
{
    (void)user;
    (void)w;
    (void)h;
    if (s_fresh) {
        s_fresh = 0;
        s_hud_colour = 0;
        if (s_opt_live)
            gp_options_close(&s_opt);
        s_opt_live = 0;
        s_view = -1;
        gp_list_open(&s_list);
        cats_describe();
        if (s_only_cat >= 0 && s_only_cat < CAT_COUNT)
            cat_open(s_only_cat);
    }
    if (s_only_cat >= 0 && s_view < 0) {
        fprintf(stderr, "[ADVANCED] %s alone: closed\n", s_cat_title[s_only_cat]);
        return 0;                       /* backed out of the one category */
    }
    if (s_view == CAT_JUKEBOX) {        /* draws its own backdrop */
        if (!jukebox_menu_page()) {
            fprintf(stderr, "[ADVANCED] back from %s\n", s_cat_title[s_view]);
            s_view = -1;
            s_list.alpha = 0.0f;
            cats_describe();
        }
        return 1;
    }
    if (s_hud_colour && s_view >= 0) {  /* draws its own backdrop */
        if (!hud_colour_menu_page()) {
            s_hud_colour = 0;
            s_opt.list.alpha = 0.0f;
        }
        return 1;
    }
    gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);

    if (s_view < 0) {
        gp_list_begin(&s_list, gp_tr(s_mp_set ? "Options" : "Advanced"), NULL, 0);
        for (int c = 0; c < CAT_COUNT; c++) {
            if (!cat_shown(c))
                continue;               /* to-do 375: the multiplayer set */
            GpRow r = {};
            r.kind = GP_ROW_ACTION;
            r.label = gp_tr(s_cat_title[c]);
            r.desc = s_desc[c].c_str();
            r.id = c;
            gp_list_row(&s_list, &r);
        }
        const GpEvent e = gp_list_end(&s_list);
        if (e.kind == GP_EV_BACK) {
            fprintf(stderr, "[ADVANCED] closed\n");
            return 0;
        }
        if (e.kind == GP_EV_CHOOSE && e.id >= 0 && e.id < CAT_COUNT)
            cat_open(e.id);
        return 1;
    }

    if (s_view == CAT_CONTROLS) {
        if (!controls_menu_page()) {
            fprintf(stderr, "[ADVANCED] back from %s\n", s_cat_title[s_view]);
            s_view = -1;
            s_list.alpha = 0.0f;
            cats_describe();
        }
        return 1;
    }

    GpOptSpec spec = {};
    spec.title = s_cat_title[s_view];
    spec.tabs = s_tabs;
    spec.ntabs = s_ntabs;
    spec.changed = opt_changed;
    spec.open = opt_open;
    if (gp_options(&s_opt, &spec) == GP_EV_BACK) {
        s_tab[s_view] = s_opt.list.tab;
        fprintf(stderr, "[ADVANCED] back from %s\n", s_cat_title[s_view]);
        s_view = -1;
        s_list.alpha = 0.0f;            /* the first page fades in again */
        cats_describe();
    }
    return 1;
}

/* ── C side ───────────────────────────────────────────────────────────── */

extern "C" int advanced_menu_ok(void)
{
    return settings_preview();
}

extern "C" int advanced_menu_open_mp_cat(int cat, const char *from)
{
    if (!advanced_menu_ok() || game_page_up() || cat < 0 || cat >= CAT_COUNT || !cat_shown(cat))
        return 0;
    s_mp_set = 1;
    s_only_cat = cat;
    s_fresh = 1;
    if (!game_page_open(adv_page, NULL, "options (multiplayer, one category)")) {
        s_fresh = 0;
        s_only_cat = -1;
        return 0;
    }
    fprintf(stderr, "[ADVANCED] the multiplayer set's %s opened from %s\n", s_cat_title[cat], from ? from : "?");
    return 1;
}

extern "C" int advanced_menu_open_mp(const char *from)
{
    if (!advanced_menu_ok() || game_page_up())
        return 0;
    s_mp_set = 1;
    s_only_cat = -1;
    s_fresh = 1;
    if (!game_page_open(adv_page, NULL, "options (multiplayer)")) {
        s_fresh = 0;
        return 0;
    }
    fprintf(stderr, "[ADVANCED] the multiplayer set opened from %s\n", from ? from : "?");
    return 1;
}

extern "C" int advanced_menu_open(const char *from)
{
    if (!advanced_menu_ok() || game_page_up())
        return 0;
    s_mp_set = 0;
    s_only_cat = -1;
    s_fresh = 1;
    if (!game_page_open(adv_page, NULL, "advanced")) {
        s_fresh = 0;
        return 0;
    }
    fprintf(stderr, "[ADVANCED] opened from %s\n", from ? from : "?");
    return 1;
}

extern "C" int advanced_menu_word16(int game_lang, uint16_t *out, int max)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    const char *s = ui_text_in(game_lang >= 0 && game_lang < 7 ? codes[game_lang] : "",
                               N_("Advanced"));
    const unsigned char *p = (const unsigned char *)s;
    int n = 0;

    while (*p && n < max) {
        unsigned c = *p++, more = 0;
        if (c >= 0xF0) {
            c &= 0x07;
            more = 3;
        } else if (c >= 0xE0) {
            c &= 0x0F;
            more = 2;
        } else if (c >= 0xC0) {
            c &= 0x1F;
            more = 1;
        }
        for (; more && (*p & 0xC0) == 0x80; more--)
            c = (c << 6) | (*p++ & 0x3Fu);
        if (c > 0xFFFF) {               /* (none of ours; a pair if it ever is) */
            if (n + 2 > max)
                break;
            c -= 0x10000;
            out[n++] = (uint16_t)(0xD800 + (c >> 10));
            out[n++] = (uint16_t)(0xDC00 + (c & 0x3FF));
        } else {
            out[n++] = (uint16_t)c;
        }
    }
    return n;
}
