/*
 * Controls in the Advanced menu (to-do 356; the user's design of 2026-12-05,
 * docs/game-style-menus.md section 10, their answers and the plan in section
 * 11). The Advanced menu's Controls category (main menu Options and the story
 * pause, not the multiplayer front end) opens Singleplayer, Multiplayer, Other
 * and Controller Options, each a page with two tabs in F3's order:
 *
 *  - Singleplayer: Keyboard (Scheme, Slingshot Aim, the mouse, a key per
 *    action with F3's Swimming and Bat headings) | Controller (Scheme,
 *    Slingshot Aim, slot 1's button per action for the scheme).
 *  - Multiplayer: Keyboard (the user's list, in its order and words, with
 *    Interact, Grenade and Prone: their answer 6; both sensitivities: answer 8)
 *    | Controller (each multiplayer profile's scheme, Invert Y Look and
 *    Vibration, saved into the profile: mp_profiles.c).
 *  - Other: Photo Mode | Shortcuts (photo_mode's table, as F3's two tabs).
 *  - Controller Options: Slots (each slot's controller, the keyboard's slot,
 *    Control when out of focus; A on a slot: its rumble, sticks and gyro) |
 *    Chords.
 *
 * The same settings.ini values as F3, changed as F3 changes them: a key or a
 * button is taken by F3's own capture (overlay.cpp overlay_capture_*: every
 * key, mouse button, the wheel; slot 1's buttons), shown in a game-style box
 * instead of F3's window; a key pressed here replaces the row's keys (answer
 * 14), a button another action has swaps with it (F3's set_pad_bind). Drawn
 * with the page kit (game_page.h) inside the Advanced menu's page.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "imgui.h"

#include "aim_assist.h"
#include "cheats.h"
#include "chords.h"
#include "controls.h"
#include "controls_menu.h"
#include "game_page.h"
#include "mp_profiles.h"
#include "options.h"
#include "pad_binds.h"
#include "settings.h"
#include "ui_text.h"

extern "C" {
void overlay_capture_key(int set, int i);
int  overlay_capture_key_poll(int *first, char *msg, size_t size);
void overlay_capture_key_end(void);
void overlay_set_key(int set, int i, long long keys);
void overlay_capture_button(int action);
long overlay_capture_button_poll(char *msg, size_t size);
void overlay_capture_button_end(void);
int  overlay_set_pad_bind(int action, int modern, unsigned button, char *msg, size_t size);
void overlay_capture_chord(int fn);
int  overlay_capture_chord_poll(char *msg, size_t size);
void overlay_capture_chord_end(void);
void overlay_port_source_name(int src, int port, char *out, size_t size);
}

/* ── The parts and their tabs (the user's words) ──────────────────────────── */

enum { S_SINGLE, S_MULTI, S_OTHER, S_PADS, S_COUNT };

static const char *const s_part[S_COUNT] = {
    N_("Singleplayer"), N_("Multiplayer"), N_("Other"), N_("Controller Options"),
};
static const char *const s_part_desc[S_COUNT] = {
    N_("Your keys and controller buttons for the story, Classic or Modern."),
    N_("Your keys for multiplayer, and each multiplayer profile's controller scheme."),
    N_("The photo mode keys, and the keys that open our menus and extras."),
    N_("Which controller is which player, each controller's rumble, sticks and gyro, and the "
       "controller chords."),
};
static const char *const s_part_tabs[S_COUNT][2] = {
    { N_("Keyboard"), N_("Controller") },
    { N_("Keyboard"), N_("Controller") },
    { N_("Photo Mode"), N_("Shortcuts") },
    { N_("Slots"), N_("Chords") },
};

/* The game's own scheme names, in the order of its text (game-style-menus.md 11.2). */
static const char *const s_schemes[4] = {
    N_("Emily"), N_("Victoria"), N_("Samantha"), N_("Elspeth"),
};

/* The Multiplayer keyboard tab: the user's list of 2026-12-05 in its order ("" = the
 * gap between its groups), with Interact, Throw Grenade and Prone (answer 6; Claude's
 * places: Prone after Crouch/Prone, Interact after Reload; Throw Grenade after Open
 * Hand, the user's after their look the same night). */
static const char *const s_mp_list[] = {
    "", "mp_move_forward", "mp_move_back", "mp_move_left", "mp_move_right", "mp_walk", "mp_jump",
    "mp_crouch", "mp_prone", "mp_fire", "mp_zoom", "mp_reload", "mp_interact", "mp_weapon_mode",
    "mp_ability", "mp_ability_wheel",
    "", "mp_weapon1", "mp_weapon2", "mp_weapon3", "mp_weapon4", "mp_weapon5", "mp_grenade",
    "", "mp_weapon", "mp_weapon_next", "mp_weapon_prev",
    "mp_voice_team", "mp_voice_world", "mp_chat", "mp_scoreboard",
};

/* What some multiplayer rows do (the rest say their controller button). */
static const char *mp_row_desc(const char *key)
{
    if (!strcmp(key, "mp_crouch"))
        return N_("A tap crouches. The Long Ranger with the Widowmaker out: held, he lies down "
                  "(kneels when already lying).");
    if (!strcmp(key, "mp_prone"))
        return N_("The Long Ranger with the Widowmaker out lies down at once (kneels when "
                  "already lying).");
    if (!strcmp(key, "mp_interact"))
        return N_("Terminals and the like (the controller's {A}, as Reload).");
    if (!strcmp(key, "mp_ability"))
        return N_("A tap uses the class's ability. On the same key as Ability Wheel (Hold), "
                  "holding it opens the wheel.");
    if (!strcmp(key, "mp_ability_wheel"))
        return N_("Held: the ability wheel, the mouse picks. On its own key the Abilities key "
                  "only taps.");
    if (!strcmp(key, "mp_grenade"))
        return N_("A tap throws the class's grenade and goes back to the weapon before; held, "
                  "pick the kind it throws (the weapon stays in hand).");
    if (!strcmp(key, "mp_weapon"))
        return N_("A tap: the next weapon. Held: the weapon wheel, the mouse picks.");
    if (!strcmp(key, "mp_voice_team"))
        return N_("Voice chat with your team. In Free for All and Gun Game: with the players near you. In the "
                  "lobby: with everyone.");
    if (!strcmp(key, "mp_voice_world"))
        return N_("Voice chat with everyone. In Free for All and Gun Game: with the players near you.");
    if (!strcmp(key, "mp_chat"))
        return N_("Opens the text chat box, in the lobby and in a match. In a match Enter opens it too.");
    if (!strcmp(key, "mp_scoreboard"))
        return N_("Held: the pause menu's scoreboard in the middle of the screen. The match goes on and every control "
                  "keeps working.");
    return NULL;
}

/* ── Rows ─────────────────────────────────────────────────────────────────── */

enum { A_NONE, A_KEY, A_PAD, A_CHOICE, A_TOGGLE, A_SLIDER, A_RESET, A_SLOT, A_KB, A_CHORD,
       A_CALIB, A_PROF, A_SCHEME, A_LOOK, A_VIB, A_AIM_KEYS, A_AIM_PAD };
enum { R_STORY, R_MP, R_PAD, R_PHOTO, R_SHORTCUTS, R_CHORDS };

struct CRow {
    int kind = GP_ROW_NOTE, act = A_NONE, greyed = 0, indent = 0, on = 0;
    std::string label, value, desc;
    int set = -1, idx = -1;
    std::string key;
    std::vector<std::string> values, names;   /* a choice: settings values, English names */
    float lo = 0.0f, hi = 1.0f, frac = 0.0f;
};

static std::vector<CRow> s_rows;

static const float GOLD[3] = { 0.866f, 0.735f, 0.452f };
static const float PALE[3] = { 0.7098f, 0.7569f, 0.5922f };
static const float WHITE[3] = { 1.0f, 1.0f, 1.0f };
static const float ORANGE[3] = { 1.0f, 0.75f, 0.3f };

/* ── State (overlay thread) ───────────────────────────────────────────────── */

enum { V_LIST, V_SUB, V_SLOT };
enum { BOX_NONE, BOX_KEY, BOX_BUTTON, BOX_CHORD, BOX_RESET };

static int s_view = V_LIST, s_sub, s_slot;
static GpList s_list, s_page;
static int s_tab[S_COUNT];
static int s_box, s_box_set, s_box_idx, s_box_fn, s_box_reset;
static std::string s_box_what;
static GpQuestion s_q;
static std::string s_flash, s_flash_key;     /* a line in a row's description for a while */
static double s_flash_at = -100.0;
static std::string s_drag_key, s_drag_value;
static double s_drag_saved;
static MpProfile s_prof[MP_PROFILES_MAX];
static int s_nprof, s_prof_cur;
static std::string s_prof_last;              /* the folder picked last (this run) */

static const char *tr(const char *en)
{
    return gp_tr(en);
}

static std::string fmt1(const char *f, const char *a)
{
    char b[600];
    snprintf(b, sizeof b, f, a);
    return b;
}

static bool same_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y)
            return false;
    }
    return *a == *b;
}

static void flash(const std::string &key, const std::string &text)
{
    s_flash_key = key;
    s_flash = text;
    s_flash_at = ImGui::GetTime();
}

/* The row's description with this row's recent message first. */
static std::string with_flash(const std::string &key, const std::string &desc)
{
    if (!s_flash.empty() && key == s_flash_key && ImGui::GetTime() - s_flash_at < 8.0)
        return desc.empty() ? s_flash : s_flash + "\n" + desc;
    return desc;
}

/* A settings.ini value changed as F3 changes it (saved, then the controls applied). */
static void save_ctl(const char *key, const char *value)
{
    if (!strcmp(key, "control_out_of_focus")) {
        options_set(key, value);        /* F2's way (the pads in the background) */
    } else if (!settings_set(key, value)) {
        fprintf(stderr, "[CONTROLS] could not save %s = %s\n", key, value);
        return;
    }
    controls_apply();
    controls_apply_gyro();
    fprintf(stderr, "[CONTROLS] %s = %s\n", key, value);
}

static CRow &add(int kind, const std::string &label)
{
    s_rows.emplace_back();
    CRow &r = s_rows.back();
    r.kind = kind;
    r.label = label;
    return r;
}

static void heading(const char *en)
{
    add(GP_ROW_HEADING, tr(en));
}

static void gap(void)
{
    add(GP_ROW_NOTE, "");
}

static CRow &choice_row(const char *label_en, const char *key, const char *const *values,
                        const char *const *names, int n, const char *desc_en)
{
    CRow &r = add(GP_ROW_CHOICE, tr(label_en));
    const char *v = settings_get(key);
    int k = 0;
    r.act = A_CHOICE;
    r.key = key;
    for (int i = 0; i < n; i++) {
        r.values.push_back(values[i]);
        r.names.push_back(names[i]);
        if (same_ci(v, values[i]))
            k = i;
    }
    r.value = tr(names[k]);
    r.desc = with_flash(key, desc_en ? tr(desc_en) : "");
    return r;
}

static bool is_on(const char *key)
{
    const char *v = settings_get(key);
    return *v && strcmp(v, "0") != 0;
}

static CRow &toggle_row(const char *label_en, const char *key, const char *desc_en)
{
    CRow &r = add(GP_ROW_TOGGLE, tr(label_en));
    r.act = A_TOGGLE;
    r.key = key;
    r.on = is_on(key);
    r.desc = with_flash(key, desc_en ? tr(desc_en) : "");
    return r;
}

static CRow &slider_row(const char *label_en, const char *key, float lo, float hi,
                        const char *desc_en)
{
    CRow &r = add(GP_ROW_SLIDER, tr(label_en));
    const float v = s_drag_key == key ? (float)atof(s_drag_value.c_str())
                                      : (float)atof(settings_get(key));
    char b[32];
    r.act = A_SLIDER;
    r.key = key;
    r.lo = lo;
    r.hi = hi;
    r.frac = hi > lo ? (v - lo) / (hi - lo) : 0.0f;
    r.frac = r.frac < 0.0f ? 0.0f : r.frac > 1.0f ? 1.0f : r.frac;
    snprintf(b, sizeof b, "%.0f %%", v);
    r.value = b;
    r.desc = desc_en ? tr(desc_en) : "";
    return r;
}

/* ── Keys: F3's rules (overlay.cpp keys_table) ────────────────────────────── */

static bool same_section(const char *a, const char *b)
{
    return a == b || (a && b && !strcmp(a, b));
}

static bool photo_hidden(int i)
{
    return (i == PHOTO_MENU && !cheats_menu_ok())
        || ((i == PHOTO_NOCLIP || i == PHOTO_MARK || i == PHOTO_FREECAM_SWAP) && !settings_debug())
        || (i == PHOTO_BULLET && !cheat_unlocked(CHEAT_BULLET))
        || (i == PHOTO_BAT && !cheat_unlocked(CHEAT_BAT));
}

static bool not_in_photo(int i)
{
    return i == PHOTO_BULLET || i == PHOTO_BAT || i == PHOTO_OUTFIT;
}

static bool shortcut_row(int i)
{
    return i >= PHOTO_REPORT && i <= PHOTO_MARK;
}

static const char *row_label(int set, int i)
{
    if (set == CONTROLS_PHOTO && i == PHOTO_MENU && !settings_debug())
        return N_("Cheat menu");
    return controls_action(set, i)->label;
}

static const char *game_button(int set, int i)
{
    return set == CONTROLS_PHOTO ? controls_button(set, i) : controls_action(set, i)->button;
}

static bool shares_key(ControlKeys a, ControlKeys b)
{
    for (int j = 0; j < CONTROLS_MAX_KEYS; j++)
        if (controls_keys_has(b, controls_keys_get(a, j)))
            return true;
    return false;
}

/* "Also used for: ..." lines: another action of the same table and place with one of
 * its keys that presses another button (F3's orange keys). */
static std::string clashes(int set, int i)
{
    const ControlAction *a = controls_action(set, i);
    const ControlKeys keys = controls_keys(set, i);
    const int n = controls_count(set);
    std::string out;
    char b[300];

    for (int j = 0; j < n && keys; j++) {
        if (j == i || (set == CONTROLS_PHOTO && photo_hidden(j)) || controls_apart(a->key, controls_action(set, j)->key))
            continue;
        const bool place = same_section(controls_action(set, j)->section, a->section)
            || (set == CONTROLS_PHOTO && (i <= PHOTO_ANYWHERE_LAST || j <= PHOTO_ANYWHERE_LAST)
                && !(not_in_photo(i) && j > PHOTO_ANYWHERE_LAST)
                && !(not_in_photo(j) && i > PHOTO_ANYWHERE_LAST));
        if (!place)
            continue;
        if (!strcmp(game_button(set, j), game_button(set, i)) && strcmp(game_button(set, i), "none"))
            continue;
        if (!shares_key(keys, controls_keys(set, j)))
            continue;
        snprintf(b, sizeof b, tr(N_("Also used for: %s")), tr(row_label(set, j)));
        out += (out.empty() ? "" : "\n") + std::string(b);
    }
    return out;
}

static int find_row(int set, const char *key)
{
    for (int i = 0; i < controls_count(set); i++)
        if (!strcmp(controls_action(set, i)->key, key))
            return i;
    return -1;
}

/* The keys' scheme (story_scheme) and the controller's (story_pad_scheme): each has
 * its own (to-do 369, the user 2026-12-05). */
static bool story_modern(void)
{
    return !strcmp(settings_get("story_scheme"), "modern");
}

static bool pad_modern(void)
{
    return !strcmp(settings_get("story_pad_scheme"), "modern");
}

/* Row i of single player's whole table when it is the controller's scheme's (or both
 * schemes'): its action, else NULL; *more = 0 past the table's end. */
static const ControlAction *pad_row(int i, int *more)
{
    int scheme = 0;
    const ControlAction *a = controls_table_row(CONTROLS_STORY, i, &scheme);
    *more = a != NULL;
    if (!a || (scheme && scheme != (pad_modern() ? CONTROLS_MODERN : CONTROLS_CLASSIC)))
        return NULL;
    return a;
}

/* The controller scheme's row for a controller action (its settings key), "" when none. */
static std::string pad_row_key(int pa)
{
    int more = 1;
    for (int i = 0; more; i++) {
        const ControlAction *a = pad_row(i, &more);
        if (a && controls_table_pad(CONTROLS_STORY, i) == pa)
            return a->key;
    }
    return "";
}

static unsigned saved_bind(int action, bool modern)
{
    const char *key = pad_binds_key(action, modern);
    unsigned b = key ? pad_binds_parse(settings_get(key)) : 0u;
    return b == ~0u ? 0u : b;
}

static std::string button_name(unsigned b)
{
    return b ? tr(pad_binds_button_label(b)) : tr(N_("None"));
}

/* A key row: its keys (all of them while F3 gave it more than one), what the
 * controller does for it, clashes. */
static void key_row(int set, int i, const char *desc_en)
{
    const ControlAction *a = controls_action(set, i);
    CRow &r = add(GP_ROW_TEXT, tr(row_label(set, i)));
    const ControlKeys keys = controls_keys(set, i);
    std::string desc = desc_en ? tr(desc_en) : "";

    r.act = A_KEY;
    r.set = set;
    r.idx = i;
    r.key = a->key;
    r.value = keys ? controls_keys_label(keys) : "-";
    /* the controller's button for it, as F3's brackets (none for swimming and the bat):
     * in the controller's own scheme (to-do 369; none when it has no such action) */
    if (!desc_en) {
        std::string btn;
        const int pa = set == CONTROLS_STORY ? controls_pad_action(set, i) : -1;
        if (pa >= 0) {
            if (pad_binds_key(pa, pad_modern()))
                btn = button_name(saved_bind(pa, pad_modern()));
        } else if (!a->section || set != CONTROLS_STORY)
            btn = tr(set == CONTROLS_PHOTO ? controls_button(set, i) : a->button);
        if (!btn.empty() && btn != "none")
            desc = fmt1(tr(N_("Controller: %s")), btn.c_str());
    }
    const std::string c = clashes(set, i);
    if (!c.empty())
        desc = c + (desc.empty() ? "" : "\n") + desc;
    r.desc = with_flash(a->key, desc);
}

/* ── The pages' rows ──────────────────────────────────────────────────────── */

static const char *const SCHEME_V[] = { "classic", "modern" };
static const char *const SCHEME_N[] = { N_("Classic"), N_("Modern") };
static const char *const SLING_V[] = { "hold", "toggle" };
static const char *const SLING_N[] = { N_("Hold"), N_("Toggle") };

/* The tab's own Scheme (to-do 369: the keyboard's on the Keyboard tab, the controller's on
 * the Controller tab) and, in Modern, Slingshot Aim (one setting: Modern's on either). */
static void scheme_rows(bool pad)
{
    const char *key = pad ? "story_pad_scheme" : "story_scheme";
    CRow &r = choice_row(N_("Scheme"), key, SCHEME_V, SCHEME_N, 2, NULL);
    r.desc = with_flash(key, std::string(tr(N_("Classic: the game's own controls. Modern: aim "
                                                "with a held trigger or key, the weapon put "
                                                "away when let go.")))
                             + "\n" + tr(pad ? N_("For the controller; the keyboard has its own "
                                                  "on the Keyboard tab.")
                                             : N_("For the keyboard and mouse; the controller "
                                                  "has its own on the Controller tab.")));
    if (pad) {                          /* to-do 495 (approved 2026-12-21): the controller only, for now */
        choice_row(N_("Crouch"), "story_crouch_mode", SLING_V, SLING_N, 2,
                   N_("Hold: crouched while the button is held. Toggle: a press crouches, the next stands "
                      "(in Classic it lets go when a weapon comes out)."));
        if (pad_modern())
            choice_row(N_("Aim"), "story_aim_mode", SLING_V, SLING_N, 2,
                       N_("Hold: aimed while the button is held. Toggle: a press aims, the next stops."));
    }
}

static void reset_row(int which, const char *set_en)
{
    CRow &r = add(GP_ROW_ACTION, which == R_PAD ? tr(N_("Reset the controller buttons"))
                                 : which == R_CHORDS ? tr(N_("Reset all chords"))
                                 : fmt1(tr(N_("Reset all %s controls")), tr(set_en)));
    r.act = A_RESET;
    r.idx = which;
}

static void single_keyboard(void)
{
    const char *section = NULL;
    scheme_rows(false);
    heading(N_("Mouse (looking around)"));
    slider_row(N_("Sensitivity left and right"), "story_mouse_x", 10.0f, 400.0f, NULL);
    slider_row(N_("Sensitivity up and down"), "story_mouse_y", 10.0f, 400.0f, NULL);
    toggle_row(N_("Invert up and down"), "story_invert_y", NULL);
    heading(N_("Keys"));
    for (int i = 0; i < controls_count(CONTROLS_STORY); i++) {
        const ControlAction *a = controls_action(CONTROLS_STORY, i);
        if (!same_section(a->section, section)) {
            section = a->section;
            if (section)
                heading(section);
        }
        key_row(CONTROLS_STORY, i, NULL);
    }
    gap();
    reset_row(R_STORY, N_("single player"));
}

static void single_controller(void)
{
    const bool modern = pad_modern();
    const char *section = NULL;
    int more = 1;
    scheme_rows(true);
    heading(N_("Buttons"));
    /* the controller scheme's rows (to-do 369: the keyboard's may be the other one) */
    for (int i = 0; more; i++) {
        const ControlAction *a = pad_row(i, &more);
        if (!a)
            continue;
        const int pa = controls_table_pad(CONTROLS_STORY, i);
        if (!same_section(a->section, section)) {
            section = a->section;
            if (section)
                heading(section);
        }
        CRow &r = add(GP_ROW_TEXT, tr(a->label));
        r.key = a->key;
        if (pa < 0) {
            r.value = tr(a->button);
            r.greyed = 1;
            r.desc = tr(N_("The controller's own: not rebindable"));
            continue;
        }
        r.act = A_PAD;
        r.idx = pa;
        r.value = button_name(saved_bind(pa, modern));
        r.desc = with_flash(a->key, tr(N_("{A}: press its new button on slot 1's controller.")));
    }
    gap();
    reset_row(R_PAD, NULL);
}

/* To-do 378: the Keyboard tab's profile (which one its Aim Assist is for) and that profile's keyboard-and-mouse value
 * (the user 2026-12-06: "Add a Profile row" above Aim Assist, as the Controller tab's). */
static void multi_keyboard_profile(void)
{
    const bool have = s_nprof > 0;
    const MpProfile *p = have ? &s_prof[s_prof_cur] : NULL;
    const char *none = N_("Make a profile in the multiplayer menu first.");

    CRow &pr = add(GP_ROW_CHOICE, tr(N_("Profile")));
    pr.act = A_PROF;
    pr.value = p ? p->name : "-";
    pr.greyed = !have;
    pr.desc = with_flash("profile", tr(have ? N_("Which multiplayer profile Aim Assist below is for. A change is "
                                                 "saved into the profile.") : none));
    CRow &aa = add(GP_ROW_TOGGLE, tr(N_("Aim Assist")));
    aa.act = A_AIM_KEYS;
    aa.on = p && p->aim_keys;
    aa.greyed = !have;
    aa.desc = with_flash("aim_assist", tr(have ? N_("With the keyboard and mouse in multiplayer: while you move, "
                                                    "the aim is pulled toward an enemy near the crosshair. In System "
                                                    "Link and online games only if the host allows it.") : none));
    gap();
}

static void multi_keyboard(void)
{
    static const char *const ZOOM_V[] = { "toggle", "hold" };
    static const char *const ZOOM_N[] = { N_("Toggle"), N_("Hold") };
    multi_keyboard_profile();
    CRow &z = choice_row(N_("Zoom"), "mp_zoom_mode", ZOOM_V, ZOOM_N, 2, NULL);
    z.desc = with_flash("mp_zoom_mode",
                        tr(!strcmp(settings_get("mp_zoom_mode"), "hold")
                           ? "Hold (zoomed in while the key is held)"
                           : "Toggle (press to zoom in, press again to zoom out)"));
    slider_row(N_("Sensitivity left and right"), "mp_mouse_x", 10.0f, 400.0f, NULL);
    slider_row(N_("Sensitivity up and down"), "mp_mouse_y", 10.0f, 400.0f, NULL);
    toggle_row(N_("Invert Aim"), "mp_invert_y",
               N_("Moving the mouse forward looks down. The controller's is Invert Y Look on "
                  "the Controller tab."));
    for (const char *k : s_mp_list) {
        if (!*k) {
            gap();
            continue;
        }
        const int i = find_row(CONTROLS_MP, k);
        if (i >= 0)
            key_row(CONTROLS_MP, i, mp_row_desc(k));
    }
    gap();
    reset_row(R_MP, N_("multiplayer"));
}

static void prof_load(void)
{
    std::string keep = s_nprof && s_prof_cur < s_nprof ? s_prof[s_prof_cur].folder : s_prof_last;
    s_nprof = mp_profiles_list(s_prof, MP_PROFILES_MAX);
    s_prof_cur = 0;
    for (int i = 0; i < s_nprof; i++)
        if (keep == s_prof[i].folder)
            s_prof_cur = i;
}

/* The multiplayer profile page's controller picture (the user: "re-use the controller
 * art from the multiplayer profile options"; _work\c356\model\README.md): the game's own
 * flat picture (the glow and the lines painted in), the move / look icons on the sticks
 * by the scheme, drawn as its hologram (scan lines, a band going down, flicker) with the
 * labels at the lines' ends in the scheme's words (the game's: the same places for every
 * scheme, only Jump, Reload and Zoom move). Made on the player's PC by the carve
 * (caff_cache.c "ctrlpic"); without it, no picture. */
#define PIC_H    224.0f                 /* page units tall (246 before to-do 378's fifth row) */
#define PIC_TOP  136.0f                 /* its top: under the description */
#define PIC_DESC (84.0f + PIC_H + 10.0f)    /* the list's room under the title */
#define PIC_PITCH 36.0f                 /* the five rows under it a little closer (all shown) */
#define PIC_LABEL 22.0f                 /* the labels' size, and their least spacing */

struct PicLabel {
    float ty;                           /* the line's end, texels from the top (of 256) */
    int right;
    const char *words[4];               /* Emily, Victoria, Samantha, Elspeth */
};
static const PicLabel s_pic_labels[] = {
    { 1.5f, 0, { N_("Weapon Mode"), N_("Weapon Mode"), N_("Weapon Mode"), N_("Weapon Mode") } },
    { 85.5f, 0, { N_("Jump"), N_("Reload"), N_("Zoom"), N_("Zoom") } },
    { 117.5f, 0, { N_("Xbox Live"), N_("Xbox Live"), N_("Xbox Live"), N_("Xbox Live") } },
    { 135.0f, 0, { N_("Pause/Options"), N_("Pause/Options"), N_("Pause/Options"),
                   N_("Pause/Options") } },
    { 1.5f, 1, { N_("Fire"), N_("Fire"), N_("Fire"), N_("Fire") } },
    { 39.5f, 1, { N_("Abilities"), N_("Abilities"), N_("Abilities"), N_("Abilities") } },
    { 63.5f, 1, { N_("Cycle Equipped"), N_("Cycle Equipped"), N_("Cycle Equipped"),
                  N_("Cycle Equipped") } },
    { 85.5f, 1, { N_("Posture"), N_("Posture"), N_("Posture"), N_("Posture") } },
    { 107.5f, 1, { N_("Reload"), N_("Jump"), N_("Reload"), N_("Jump") } },
    { 154.5f, 1, { N_("Vote"), N_("Vote"), N_("Vote"), N_("Vote") } },
    { 195.5f, 1, { N_("Radio Mode"), N_("Radio Mode"), N_("Radio Mode"), N_("Radio Mode") } },
    { 231.5f, 1, { N_("Zoom"), N_("Zoom"), N_("Jump"), N_("Reload") } },
};

static void pic_icon(const char *rel, float x0, float y0, float w, float h, float tx, float ty,
                     float a)
{
    /* centred on the stick + 4 texels, 57.6 x 76.8 texels; a black shadow under it first */
    const float cx = x0 + (tx + 4.0f) / 256.0f * w, cy = y0 - (ty + 4.0f) / 256.0f * h;
    const float hw = 28.8f / 256.0f * w, hh = 38.4f / 256.0f * h;
    gp_cache_picture(rel, cx - hw + 1.5f, cy + hh - 1.5f, cx + hw + 1.5f, cy - hh - 1.5f, 0, 0, 1, 1,
                     0.0f, 0.0f, 0.0f, 0.5f * a);
    gp_cache_picture(rel, cx - hw, cy + hh, cx + hw, cy - hh, 0, 0, 1, 1, 1.0f, 1.0f, 1.0f, a);
}

static void draw_controller_picture(int scheme)
{
    /* the game's quad is 1.467 wide for 1 tall at 4:3 and stretched with a wider picture */
    const float h = PIC_H, w = h * 1.467f * gp_picture_half_width() / 547.0f;
    const float x0 = -0.5f * w, x1 = 0.5f * w, y0 = PIC_TOP, y1 = PIC_TOP - h;
    const double t = ImGui::GetTime();
    const float a = 0.86f + 0.06f * (float)(rand() % 11) / 10.0f;     /* the flicker */

    if (!gp_cache_picture("aid\\recomp\\ctrl\\controlS.rba", x0, y0, x1, y1, 0, 0, 1, 1,
                          1.0f, 1.0f, 1.0f, a))
        return;
    const bool swap = scheme >= 2;      /* Samantha, Elspeth: move on the right stick */
    pic_icon("aid\\recomp\\ctrl\\move.rba", x0, y0, w, h, swap ? 158.0f : 65.0f,
             swap ? 132.0f : 85.0f, a);
    pic_icon("aid\\recomp\\ctrl\\look.rba", x0, y0, w, h, swap ? 65.0f : 158.0f,
             swap ? 85.0f : 132.0f, a);
    /* the band going down (0.33 of the picture a second): the picture again, brighter there */
    const float v = (float)fmod(t * 0.33, 1.4) - 0.2f, bv0 = v - 0.08f, bv1 = v + 0.08f;
    const float c0 = bv0 < 0.0f ? 0.0f : bv0, c1 = bv1 > 1.0f ? 1.0f : bv1;
    if (c1 > c0)
        gp_cache_picture("aid\\recomp\\ctrl\\controlS.rba", x0, y0 - c0 * h, x1, y0 - c1 * h, 0, c0,
                         1, c1, 1.0f, 1.0f, 1.0f, 0.35f * a);
    /* 128 scan lines */
    for (int i = 0; i < 128; i++) {
        const float ya = y0 - ((float)i + 0.5f) / 128.0f * h, yb = y0 - ((float)i + 1.0f) / 128.0f * h;
        gp_fill(x0, ya, x1, yb, 0.0f, 0.0f, 0.0f, 0.22f, 0.22f);
    }
    /* the labels at the lines' ends, moved down where one would run into the one above
     * (as the game's own steps do: Pause/Options under Xbox Live) */
    float last[2] = { 1.0e9f, 1.0e9f };
    for (const PicLabel &l : s_pic_labels) {
        GpText t = {};
        t.font = GP_FONT_TEXT;
        t.size = PIC_LABEL;
        t.r = 0.66f;
        t.g = 0.84f;
        t.b = 1.0f;
        t.a = 1.0f;
        t.shadow = 0.9f;
        t.align = l.right ? GP_ALIGN_LEFT : GP_ALIGN_RIGHT;
        float yc = y0 - l.ty / 256.0f * h;
        if (yc > last[l.right] - PIC_LABEL)
            yc = last[l.right] - PIC_LABEL;
        last[l.right] = yc;
        gp_text(l.right ? x1 + 10.0f : x0 - 10.0f, yc + 0.62f * t.size, tr(l.words[scheme & 3]), &t);
    }
}

static void multi_controller(void)
{
    const bool have = s_nprof > 0;
    const MpProfile *p = have ? &s_prof[s_prof_cur] : NULL;
    const char *none = N_("Make a profile in the multiplayer menu first.");

    CRow &pr = add(GP_ROW_CHOICE, tr(N_("Profile")));
    pr.act = A_PROF;
    pr.value = p ? p->name : "-";
    pr.greyed = !have;
    pr.desc = with_flash("profile", tr(have ? N_("Which multiplayer profile these are for. A change "
                                                 "is saved into the profile, as its own Controller "
                                                 "Options page saves it.") : none));
    CRow &sc = add(GP_ROW_CHOICE, tr(N_("Scheme")));
    sc.act = A_SCHEME;
    sc.value = p ? tr(s_schemes[p->scheme]) : "-";
    sc.greyed = !have;
    sc.desc = tr(have ? N_("The controller layout this profile uses in multiplayer. The keyboard "
                           "and mouse keep their own keys whatever it is.") : none);
    CRow &lk = add(GP_ROW_TOGGLE, tr(N_("Invert Y Look")));
    lk.act = A_LOOK;
    lk.on = p && p->invert;
    lk.greyed = !have;
    lk.desc = tr(have ? N_("Pushing the controller's stick forward looks down (the mouse has "
                           "Invert Aim on the Keyboard tab).") : none);
    CRow &aa = add(GP_ROW_TOGGLE, tr(N_("Aim Assist")));      /* to-do 378 */
    aa.act = A_AIM_PAD;
    aa.on = p && p->aim_pad;
    aa.greyed = !have;
    aa.desc = with_flash("aim_assist", tr(have ? N_("With a controller in multiplayer: the aim slows over an enemy "
                                                    "near the crosshair and, while you move, is pulled toward it. In "
                                                    "System Link and online games only if the host allows it.")
                                               : none));
    CRow &vb = add(GP_ROW_TOGGLE, tr(N_("Vibration")));
    vb.act = A_VIB;
    vb.on = p && p->vibration;
    vb.greyed = !have;
    vb.desc = tr(have ? N_("The controller rumbles in multiplayer with this profile.") : none);
}

static void other_tab(int shortcuts)
{
    for (int i = 0; i < controls_count(CONTROLS_PHOTO); i++)
        if (!photo_hidden(i) && shortcut_row(i) == (shortcuts != 0))
            key_row(CONTROLS_PHOTO, i, NULL);
    gap();
    reset_row(shortcuts ? R_SHORTCUTS : R_PHOTO, shortcuts ? N_("shortcut") : N_("photo mode"));
}

static const char *const SLOT_V[] = { "none", "any", "1", "2", "3", "4", "ps1", "ps2", "ps3", "ps4" };
static const int SLOT_SRC[] = { -1, -2, 0, 1, 2, 3, 4, 5, 6, 7 };
#define SLOT_N 10

static void pads_slots(void)
{
    char name[200], key[32];
    for (int p = 0; p < 4; p++) {
        snprintf(key, sizeof key, tr(N_("Slot %d")), p + 1);
        CRow &r = add(GP_ROW_CHOICE, key);
        overlay_port_source_name(controls_port_source(p), p, name, sizeof name);
        r.act = A_SLOT;
        r.idx = p;
        r.value = name;
        snprintf(key, sizeof key, "controller_slot%d", p + 1);
        r.desc = with_flash(key, tr(N_("Left / right: this player's controller. A: its rumble, "
                                    "sticks and gyro.")));
    }
    CRow &kb = add(GP_ROW_CHOICE, tr(N_("Use keyboard and mouse")));
    kb.act = A_KB;
    if (is_on("keyboard_mouse")) {
        snprintf(name, sizeof name, tr(N_("Slot %d")), controls_keyboard_port() + 1);
        kb.value = name;
    } else {
        kb.value = tr(N_("Off"));
    }
    kb.desc = tr(N_("The mouse turns the camera directly only on slot 1; on another slot it works "
                 "as that player's right stick."));
    toggle_row(N_("Control when out of focus"), "control_out_of_focus",
               N_("Controllers keep playing the game while another window is in front. Off: they "
                  "do nothing until the game window is in front again (the keyboard always "
                  "waits)."));
    /* F3's Menus tab's one setting (the user 2026-12-25). */
    toggle_row(N_("Mouse in menus"), "menu_mouse",
               N_("The mouse in the game's menus: the pointer shows when the "
                  "mouse moves; on the main menu the arrows at the sides (or a "
                  "drag) turn, a click in the middle opens; right click goes "
                  "back, the wheel moves up and down."));
    /* The user 2026-12-25: which button pictures the prompts show (prompt_set.c reads it). */
    static const char *const PROMPT_V[] = { "auto", "xbox", "playstation", "switch", "generic",
                                            "keyboard" };
    static const char *const PROMPT_N[] = { N_("Automatic"), "Xbox", "PlayStation", "Switch",
                                            N_("Generic"), N_("Keyboard") };
    choice_row(N_("Button Prompts"), "button_prompts", PROMPT_V, PROMPT_N, 6,
               N_("Which buttons and keys the game's prompts show. Automatic follows the "
                  "controller or keyboard you used last; the Generic buttons are for the Steam "
                  "Deck and controllers that are not Xbox, PlayStation or Switch ones."));
}

static void pads_chords(void)
{
    for (int g = 0; g < CHORD_GROUPS; g++) {
        int shown = 0;
        for (int fn = 0; fn < CHORD_FNS; fn++)
            shown += chords_fn_group(fn) == g && chords_fn_shown(fn);
        if (!shown)
            continue;
        heading(chords_group_name(g));
        for (int fn = 0; fn < CHORD_FNS; fn++) {
            if (chords_fn_group(fn) != g || !chords_fn_shown(fn))
                continue;
            CRow &r = add(GP_ROW_CHOICE, tr(chords_fn_label(fn)));
            r.act = A_CHORD;
            r.idx = fn;
            r.value = tr(chords_fn_chord_label(fn));
            r.desc = with_flash(chords_fn_key(fn), tr(chords_fn_tip(fn)));
        }
    }
    gap();
    reset_row(R_CHORDS, NULL);
}

static void slot_page_rows(int p)
{
    char rk[16], sk[24], dk[24], cs[24], gs[16], gm[16], gx[24], gy[24], gi[24];
    float yaw = 0.0f, pitch = 0.0f;
    const int gyro = controls_gyro_rate(p, &yaw, &pitch);
    const bool has = (gyro & CONTROLS_GYRO_HAS) != 0;
    const char *no_gyro = N_("This controller has no gyro. PlayStation controllers (DualShock 4, "
                             "DualSense) and Switch controllers have one: these settings are used "
                             "when one is in this slot.");

    snprintf(rk, sizeof rk, "rumble%d", p + 1);
    snprintf(sk, sizeof sk, "rumble_strength%d", p + 1);
    snprintf(dk, sizeof dk, "stick_dead_zone%d", p + 1);
    snprintf(cs, sizeof cs, "mp_camera_speed%d", p + 1);
    snprintf(gs, sizeof gs, "gyro_story%d", p + 1);
    snprintf(gm, sizeof gm, "gyro_mp%d", p + 1);
    snprintf(gx, sizeof gx, "gyro_speed_x%d", p + 1);
    snprintf(gy, sizeof gy, "gyro_speed_y%d", p + 1);
    snprintf(gi, sizeof gi, "gyro_invert_y%d", p + 1);

    heading(N_("Rumble"));
    toggle_row(N_("Rumble"), rk, N_("This controller rumbles (when the game's own Vibration "
                                    "option is on too); off: never"));
    CRow &st = slider_row(N_("Rumble strength"), sk, 0.0f, 200.0f, NULL);
    st.indent = 1;
    st.greyed = !is_on(rk);
    {   /* To-do 499 (approved 2026-12-21): off by default. */
        static char lk[4][16];
        snprintf(lk[p & 3], sizeof lk[0], "pad_light%d", p + 1);
        toggle_row(N_("Light bar"), lk[p & 3], N_("A PlayStation controller's light shows Conker's energy in the story "
                                                  "(orange, yellow, then red) and your team's colour in a match; off: its own colour"));
        if (p == 0)                     /* to-do 500 (approved 2026-12-21): off by default */
            toggle_row(N_("Adaptive triggers"), "adaptive_triggers1",
                       N_("A DualSense's right trigger pushes back as the story's weapon asks: the slingshot's pull, "
                          "the shotgun's, crossbow's and bazooka's stop, the SMG's buzz"));
    }
    heading(N_("Sticks"));
    slider_row(N_("Stick dead zone"), dk, 0.0f, 40.0f,
               N_("How far a stick tilts before it moves anything: lower responds sooner, "
                  "higher helps a stick that drifts (14 % is the game's own)."));
    if (p == 0)
        slider_row(N_("Single player camera speed"), "story_camera_speed1", 25.0f, 300.0f, NULL);
    if (p == 0)                         /* to-do 498 (approved 2026-12-21): off by default */
        toggle_row(N_("Flick Stick"), "flick_stick1",
                   N_("Single player's normal camera: the right stick pushed to its edge turns the camera at once to "
                      "where it points (up = ahead, down = behind); turning the stick round turns the camera with "
                      "it. While aiming it aims as before. The gyro aims all the time then, without the left "
                      "trigger"));
    slider_row(N_("Multiplayer camera speed"), cs, 25.0f, 300.0f, NULL);
    heading(N_("Gyro aiming"));
    const size_t first = s_rows.size();
    toggle_row(N_("Aim with the gyro in single player"), gs,
               N_("Turning the controller aims while a weapon is out and the left trigger is "
                  "held"));
    toggle_row(N_("Aim with the gyro in multiplayer"), gm, N_("Turning the controller aims all "
                                                             "match long"));
    slider_row(N_("Gyro speed left / right"), gx, 25.0f, 1000.0f, NULL);
    slider_row(N_("Gyro speed up / down"), gy, 25.0f, 1000.0f, NULL);
    toggle_row(N_("Invert gyro up / down"), gi, N_("Tilting the controller up aims down"));
    toggle_row(N_("Correct gyro drift automatically"), "gyro_auto_calibrate",
               N_("While a controller is held still, its gyro's slow drift is measured and taken "
                  "off (every controller). Off: only the Calibrate button does it."));
    CRow &cal = add(GP_ROW_TEXT, tr(N_("Calibrate")));
    cal.act = A_CALIB;
    cal.idx = p;
    cal.greyed = !has;
    if (has) {
        char b[96];
        if (gyro & CONTROLS_GYRO_CALIBRATING)
            snprintf(b, sizeof b, "%s", tr(N_("Calibrating: keep it still...")));
        else if (gyro & CONTROLS_GYRO_STILL)
            snprintf(b, sizeof b, "%s", tr(N_("Held still")));
        else
            snprintf(b, sizeof b, "%.0f\xC2\xB0/s %s, %.0f\xC2\xB0/s %s", fabsf(yaw),
                     yaw < 0.0f ? tr(N_("left")) : tr(N_("right")), fabsf(pitch),
                     pitch < 0.0f ? tr(N_("down")) : tr(N_("up")));
        cal.value = b;
    }
    cal.desc = tr(N_("Lay the controller down, still, and press: its gyro is measured for 2 seconds"));
    if (!has)
        for (size_t k = first; k < s_rows.size(); k++)
            s_rows[k].desc = tr(no_gyro) + std::string("\n") + s_rows[k].desc;
}

/* ── Changes ──────────────────────────────────────────────────────────────── */

static void reset_now(int which)
{
    if (which == R_PAD) {
        const bool modern = pad_modern();
        for (int a = 0; a < PADB_ACTIONS; a++)
            if (pad_binds_key(a, modern))
                settings_set(pad_binds_key(a, modern), settings_default(pad_binds_key(a, modern)));
    } else if (which == R_CHORDS) {
        for (int fn = 0; fn < CHORD_FNS; fn++)
            settings_set(chords_fn_key(fn), settings_default(chords_fn_key(fn)));
        chords_apply();
    } else if (which == R_PHOTO || which == R_SHORTCUTS) {
        for (int i = 0; i < controls_count(CONTROLS_PHOTO); i++)
            if (shortcut_row(i) == (which == R_SHORTCUTS)) {
                const char *k = controls_action(CONTROLS_PHOTO, i)->key;
                settings_set(k, settings_default(k));
            }
    } else {
        const int set = which == R_MP ? CONTROLS_MP : CONTROLS_STORY;
        const char *pre = which == R_MP ? "mp" : "story";
        static const char *const mouse[] = { "_mouse_x", "_mouse_y", "_invert_y" };
        const ControlAction *a;
        int scheme;
        char k[48];
        for (int i = 0; (a = controls_table_row(set, i, &scheme)); i++)
            settings_set(a->key, settings_default(a->key));
        for (const char *m : mouse) {
            snprintf(k, sizeof k, "%s%s", pre, m);
            settings_set(k, settings_default(k));
        }
        if (which == R_MP)          /* the tab's Zoom row too (Claude's call) */
            settings_set("mp_zoom_mode", settings_default("mp_zoom_mode"));
    }
    controls_apply();
    fprintf(stderr, "[CONTROLS] reset %d\n", which);
}

static const char *reset_question(int which, std::string &buf)
{
    if (which == R_PAD) {
        buf = fmt1(tr(N_("Put every %s controller button back to its default?")),
                   tr(pad_modern() ? "Modern" : "Classic"));
    } else if (which == R_CHORDS) {
        buf = tr(N_("Put every chord back to its default?"));
    } else {
        const char *set = which == R_MP ? "multiplayer" : which == R_STORY ? "single player"
                        : which == R_PHOTO ? "photo mode" : "shortcut";
        buf = fmt1(tr(which == R_PHOTO || which == R_SHORTCUTS
                      ? "Put every %s key back to the defaults?"
                      : "Put every %s key and the mouse back to the defaults?"), tr(set));
    }
    return buf.c_str();
}

static void choice_step(const CRow &r, int dir)
{
    const int n = (int)r.values.size();
    int k = 0;
    for (int i = 0; i < n; i++)
        if (same_ci(settings_get(r.key.c_str()), r.values[(size_t)i].c_str()))
            k = i;
    k = (k + n + dir) % n;
    save_ctl(r.key.c_str(), r.values[(size_t)k].c_str());
}

static void slot_step(int p, int dir)
{
    const int cur = controls_port_source(p);
    int at = 0;
    for (int i = 0; i < SLOT_N; i++)
        if (SLOT_SRC[i] == cur)
            at = i;
    for (int step = 1; step <= SLOT_N; step++) {
        const int i = (at + SLOT_N + dir * step) % SLOT_N;
        if (SLOT_SRC[i] >= 0 && !controls_pad_connected(SLOT_SRC[i]))
            continue;                   /* only connected controllers, as F3's list */
        char key[32];
        if (SLOT_SRC[i] != -1)
            for (int q = 0; q < 4; q++)
                if (q != p && controls_port_source(q) == SLOT_SRC[i]) {
                    snprintf(key, sizeof key, "controller_slot%d", q + 1);
                    settings_set(key, "none");      /* one slot's at a time (F3) */
                }
        snprintf(key, sizeof key, "controller_slot%d", p + 1);
        save_ctl(key, SLOT_V[i]);
        return;
    }
}

static void kb_step(int dir)
{
    const int cur = is_on("keyboard_mouse") ? controls_keyboard_port() + 1 : 0;
    const int to = (cur + 5 + dir) % 5;
    if (!to) {
        save_ctl("keyboard_mouse", "0");
    } else {
        char v[4];
        snprintf(v, sizeof v, "%d", to);
        settings_set("keyboard_slot", v);
        save_ctl("keyboard_mouse", "1");
    }
}

static void set_chord(int fn, int c)
{
    settings_set(chords_fn_key(fn), c >= 0 ? chords_name(c) : "none");
    chords_apply();
    fprintf(stderr, "[CONTROLS] chord %s = %s\n", chords_fn_key(fn), c >= 0 ? chords_name(c) : "none");
}

static void chord_step(int fn, int dir)
{
    const int n = chords_count(), cur = chords_fn_chord(fn);
    const int lo = chords_fn_required(fn) ? 0 : -1;
    int c = cur;
    for (int k = 0; k <= n; k++) {
        c += dir;
        if (c >= n)
            c = lo;
        if (c < lo)
            c = n - 1;
        if (c < 0 || chords_taken_by(fn, c) < 0) {
            set_chord(fn, c);
            return;
        }
    }
}

static void prof_write(void)
{
    char err[200];
    if (s_nprof <= 0)
        return;
    if (mp_profiles_write(&s_prof[s_prof_cur], err, sizeof err))
        flash("profile", err);
    prof_load();
}

static void on_event(const GpEvent &e, GpList *l)
{
    if (e.kind < GP_EV_LEFT || e.kind > GP_EV_SET || e.id < 0 || e.id >= (int)s_rows.size())
        return;
    const CRow &r = s_rows[(size_t)e.id];
    const int dir = e.kind == GP_EV_LEFT ? -1 : 1;
    switch (r.act) {
    case A_KEY:
        if (e.kind == GP_EV_CHOOSE) {
            s_box = BOX_KEY;
            s_box_set = r.set;
            s_box_idx = r.idx;
            s_box_what = r.label;
            overlay_capture_key(r.set, r.idx);
        }
        break;
    case A_PAD:
        if (e.kind == GP_EV_CHOOSE) {
            s_box = BOX_BUTTON;
            s_box_idx = r.idx;
            s_box_what = r.label;
            overlay_capture_button(r.idx);
        }
        break;
    case A_CHOICE:
        choice_step(r, e.kind == GP_EV_CHOOSE ? 1 : dir);
        break;
    case A_TOGGLE: {
        const bool to = e.kind == GP_EV_CHOOSE ? !r.on : e.kind == GP_EV_RIGHT;
        if (to != (r.on != 0))
            save_ctl(r.key.c_str(), to ? "1" : "0");
        break;
    }
    case A_SLIDER: {
        float step = (r.hi - r.lo) / 20.0f;
        step = step < 1.0f ? 1.0f : roundf(step);
        const float now = r.lo + r.frac * (r.hi - r.lo);
        float v = e.kind == GP_EV_SET ? r.lo + e.frac * (r.hi - r.lo) : now + dir * step;
        char b[32];
        v = v < r.lo ? r.lo : v > r.hi ? r.hi : v;
        snprintf(b, sizeof b, "%.0f", v);
        if (e.kind == GP_EV_SET) {      /* dragged: saved every 0.15 s and when let go */
            s_drag_key = r.key;
            s_drag_value = b;
            if (ImGui::GetTime() - s_drag_saved > 0.15) {
                s_drag_saved = ImGui::GetTime();
                save_ctl(r.key.c_str(), b);
            }
        } else if (e.kind != GP_EV_CHOOSE) {
            save_ctl(r.key.c_str(), b);
        }
        break;
    }
    case A_RESET:
        if (e.kind == GP_EV_CHOOSE) {
            s_box = BOX_RESET;
            s_box_reset = r.idx;
            gp_question_open(&s_q);
        }
        break;
    case A_SLOT:
        if (e.kind == GP_EV_CHOOSE) {
            s_slot = r.idx;
            s_view = V_SLOT;
            gp_list_open(&s_page);
            fprintf(stderr, "[CONTROLS] slot %d's options\n", r.idx + 1);
        } else {
            slot_step(r.idx, dir);
        }
        break;
    case A_KB:
        kb_step(e.kind == GP_EV_CHOOSE ? 1 : dir);
        break;
    case A_CHORD:
        if (e.kind == GP_EV_CHOOSE) {
            s_box = BOX_CHORD;
            s_box_fn = r.idx;
            s_box_what = r.label;
            overlay_capture_chord(r.idx);
        } else {
            chord_step(r.idx, dir);
        }
        break;
    case A_CALIB:
        if (e.kind == GP_EV_CHOOSE) {
            controls_gyro_calibrate(r.idx);
            fprintf(stderr, "[CONTROLS] slot %d gyro calibrate\n", r.idx + 1);
        }
        break;
    case A_PROF:
        if (s_nprof > 0) {
            s_prof_cur = (s_prof_cur + s_nprof + (e.kind == GP_EV_CHOOSE ? 1 : dir)) % s_nprof;
            s_prof_last = s_prof[s_prof_cur].folder;
        }
        break;
    case A_SCHEME:
        if (s_nprof > 0) {
            MpProfile &p = s_prof[s_prof_cur];
            p.scheme = (p.scheme + 4 + (e.kind == GP_EV_CHOOSE ? 1 : dir)) % 4;
            prof_write();
        }
        break;
    case A_LOOK:
    case A_VIB:
        if (s_nprof > 0) {
            MpProfile &p = s_prof[s_prof_cur];
            int &v = r.act == A_LOOK ? p.invert : p.vibration;
            const int to = e.kind == GP_EV_CHOOSE ? !v : e.kind == GP_EV_RIGHT;
            if (to != v) {
                v = to;
                prof_write();
            }
        }
        break;
    case A_AIM_KEYS:                    /* to-do 378: our file beside the profile (mp_profiles.c) */
    case A_AIM_PAD:
        if (s_nprof > 0) {
            MpProfile &p = s_prof[s_prof_cur];
            int &v = r.act == A_AIM_KEYS ? p.aim_keys : p.aim_pad;
            const int to = e.kind == GP_EV_CHOOSE ? !v : e.kind == GP_EV_RIGHT;
            if (to != v) {
                char err[200];
                v = to;
                if (mp_profiles_aim_write(p.folder, p.aim_keys, p.aim_pad, err, sizeof err))
                    flash("aim_assist", err);
                aim_assist_profiles_changed();
                prof_load();
            }
        }
        break;
    }
    (void)l;
}

/* ── The boxes ("Press a key for Jump"), in place of the list while up ────── */

static void line(float y, const std::string &s, int font, float size, const float rgb[3],
                 float width)
{
    GpText t = {};
    t.font = font;
    t.size = size;
    t.r = rgb[0];
    t.g = rgb[1];
    t.b = rgb[2];
    t.a = 1.0f;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_CENTRE;
    if (font != GP_FONT_TEXT) {
        t.halo = 1.0f;
        t.glow = 1;
        t.strength = 0.5f;
    }
    gp_text_wrapped(0.0f, y, width, s.c_str(), &t, 1.0f);
}

static void box_draw(const char *title, const char *ask, const std::string &now,
                     const char *help, const std::string &msg)
{
    GpText t = {};
    t.font = GP_FONT_TITLE;
    t.size = 64.0f;
    t.r = GOLD[0];
    t.g = GOLD[1];
    t.b = GOLD[2];
    t.a = 1.0f;
    t.glow = 3;
    t.strength = 0.9f;
    t.shadow = 0.9f;
    t.halo = 1.0f;
    t.align = GP_ALIGN_CENTRE;
    gp_text(0.0f, 372.0f, title, &t);
    line(200.0f, ask, GP_FONT_TEXT, 30.0f, PALE, 1000.0f);
    line(140.0f, s_box_what, GP_FONT_PAGE, 56.0f, WHITE, 1100.0f);
    line(40.0f, now, GP_FONT_TEXT, 30.0f, PALE, 1000.0f);
    line(-40.0f, help, GP_FONT_TEXT, 24.0f, PALE, 1000.0f);
    if (!msg.empty())
        line(-160.0f, msg, GP_FONT_TEXT, 26.0f, ORANGE, 1000.0f);
}

static int delete_key(void)
{
    static int k = -1;
    if (k < 0)
        k = controls_parse_key("delete");
    return k;
}

/* 1 while a box is up (the list not drawn under it). */
static int box_frame(const char *title)
{
    char msg[256] = "";
    switch (s_box) {
    case BOX_KEY: {
        int first = 0;
        const int got = overlay_capture_key_poll(&first, msg, sizeof msg);
        const ControlKeys keys = controls_keys(s_box_set, s_box_idx);
        const bool pad_back = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
        const bool pad_none = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false);
        std::string m = msg;
        if (first) {
            char b[200];
            snprintf(b, sizeof b, tr(N_("Holding %s: press another key for a combo, or let go")),
                     controls_key_label(first));
            m = b;
        }
        box_draw(title, tr(N_("Press a key or a mouse button for:")),
                 fmt1(tr(N_("Keys now: %s")), keys ? controls_keys_label(keys) : tr(N_("none"))),
                 tr(N_("Esc or the controller's {B}: no change. Delete or the controller's {Y}: no key.")),
                 m);
        if (got == -2 || pad_back) {
            gp_sound(GP_CUE_BACK);
        } else if (pad_none || (got >= 0 && got == delete_key())) {
            overlay_set_key(s_box_set, s_box_idx, 0);
            gp_sound(GP_CUE_SELECT);
        } else if (got >= 0) {
            overlay_set_key(s_box_set, s_box_idx, (long long)got);
            gp_sound(GP_CUE_SELECT);
        } else {
            return 1;
        }
        overlay_capture_key_end();
        s_box = BOX_NONE;
        return 1;
    }
    case BOX_BUTTON: {
        const bool modern = pad_modern();
        const long got = overlay_capture_button_poll(msg, sizeof msg);
        const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape, false)
                      || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        const bool del = ImGui::IsKeyPressed(ImGuiKey_Delete, false);
        box_draw(title, tr(N_("On slot 1's controller, press the button for:")),
                 fmt1(tr(N_("Button now: %s")), button_name(saved_bind(s_box_idx, modern)).c_str()),
                 tr(N_("Back or Esc: no change. Delete: no button. A button another action has "
                    "swaps with it.")), msg);
        bool done = false;
        if (got < 0 || esc) {
            gp_sound(GP_CUE_BACK);
            done = true;
        } else if (del && !pad_binds_required(s_box_idx)) {
            overlay_set_pad_bind(s_box_idx, modern, 0u, msg, sizeof msg);
            done = true;
        } else if (got > 0) {
            done = overlay_set_pad_bind(s_box_idx, modern, (unsigned)got, msg, sizeof msg) != 0;
            gp_sound(done ? GP_CUE_SELECT : GP_CUE_CANT);
        }
        if (done) {
            /* what happened to another action (a swap): on this row's description (the
             * controller scheme's row: the Controller tab's) */
            if (msg[0])
                flash(pad_row_key(s_box_idx), msg);
            overlay_capture_button_end();
            s_box = BOX_NONE;
        }
        return 1;
    }
    case BOX_CHORD: {
        const int fn = s_box_fn;
        const int got = overlay_capture_chord_poll(msg, sizeof msg);
        const bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape, false)
                      || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        const bool del = ImGui::IsKeyPressed(ImGuiKey_Delete, false);
        static std::string s_chord_note;
        if (!msg[0] && !s_chord_note.empty())
            snprintf(msg, sizeof msg, "%s", s_chord_note.c_str());
        box_draw(title, tr(N_("On slot 1's controller, hold two buttons together for:")),
                 fmt1(tr(N_("Chord now: %s")), tr(chords_fn_chord_label(fn))),
                 tr(N_("Hold one button and press the other. {B} alone or Esc: no change. Delete: no "
                    "chord.")), msg);
        bool done = false;
        if (got == -2 || esc) {
            gp_sound(GP_CUE_BACK);
            done = true;
        } else if (del && !chords_fn_required(fn)) {
            set_chord(fn, -1);
            done = true;
        } else if (got >= 0) {
            const int o = chords_taken_by(fn, got);
            if (got == chords_fn_chord(fn)) {
                done = true;
            } else if (o >= 0) {
                char b[256];
                snprintf(b, sizeof b, tr(N_("%s is %s's: pick another")), tr(chords_label(got)),
                         tr(chords_fn_label(o)));
                s_chord_note = b;
                gp_sound(GP_CUE_CANT);
            } else {
                set_chord(fn, got);
                gp_sound(GP_CUE_SELECT);
                done = true;
            }
        }
        if (done) {
            s_chord_note.clear();
            overlay_capture_chord_end();
            s_box = BOX_NONE;
        }
        return 1;
    }
    case BOX_RESET: {
        std::string q;
        const int a = gp_question(&s_q, reset_question(s_box_reset, q), tr(N_("Yes")), tr(N_("No")));
        if (a == GP_ANSWER_YES)
            reset_now(s_box_reset);
        if (a != GP_ANSWER_NONE)
            s_box = BOX_NONE;
        return 1;
    }
    }
    return 0;
}

/* ── The page ─────────────────────────────────────────────────────────────── */

static void push_rows(GpList *l)
{
    for (size_t i = 0; i < s_rows.size(); i++) {
        const CRow &c = s_rows[i];
        GpRow r = {};
        r.kind = c.kind;
        r.label = c.label.c_str();
        r.value = c.value.c_str();
        r.desc = c.desc.empty() ? NULL : c.desc.c_str();
        r.on = c.on;
        r.frac = c.frac;
        r.greyed = c.greyed;
        r.indent = c.indent;
        r.id = (int)i;
        gp_list_row(l, &r);
    }
}

static void open_part(int part)
{
    s_sub = part;
    s_view = V_SUB;
    gp_list_open(&s_page);
    s_page.tab = s_tab[part];
    if (part == S_MULTI)
        prof_load();
    fprintf(stderr, "[CONTROLS] %s opened (tab %d)\n", s_part[part], s_page.tab);
}

static void build_part(void)
{
    s_rows.clear();
    switch (s_sub * 2 + s_page.tab) {
    case S_SINGLE * 2:
        single_keyboard();
        break;
    case S_SINGLE * 2 + 1:
        single_controller();
        break;
    case S_MULTI * 2:
        multi_keyboard();
        break;
    case S_MULTI * 2 + 1:
        multi_controller();
        break;
    case S_OTHER * 2:
        other_tab(0);
        break;
    case S_OTHER * 2 + 1:
        other_tab(1);
        break;
    case S_PADS * 2:
        pads_slots();
        break;
    default:
        pads_chords();
        break;
    }
}

static int s_mp_only;                   /* to-do 375: Multiplayer and Controller Options only */

static bool part_shown(int i)
{
    return !s_mp_only || i == S_MULTI || i == S_PADS;
}

extern "C" void controls_menu_mp_only(int on)
{
    s_mp_only = on != 0;
}

extern "C" const char *controls_menu_part(int i)
{
    for (int k = 0; k < S_COUNT; k++)   /* the i-th part shown */
        if (part_shown(k) && i-- == 0)
            return s_part[k];
    return NULL;
}

extern "C" void controls_menu_open(void)
{
    s_view = V_LIST;
    s_box = BOX_NONE;
    gp_list_open(&s_list);
    s_rows.clear();
    fprintf(stderr, "[CONTROLS] opened\n");
}

extern "C" int controls_menu_page(void)
{
    GpEvent e;

    if (s_view == V_LIST) {
        gp_list_begin(&s_list, tr(N_("Controls")), NULL, 0);
        for (int i = 0; i < S_COUNT; i++) {
            if (!part_shown(i))
                continue;
            GpRow r = {};
            r.kind = GP_ROW_ACTION;
            r.label = tr(s_part[i]);
            r.desc = tr(s_part_desc[i]);
            r.id = i;
            gp_list_row(&s_list, &r);
        }
        e = gp_list_end(&s_list);
        if (e.kind == GP_EV_BACK) {
            fprintf(stderr, "[CONTROLS] closed\n");
            return 0;
        }
        if (e.kind == GP_EV_CHOOSE && e.id >= 0 && e.id < S_COUNT)
            open_part(e.id);
        return 1;
    }

    if (s_view == V_SLOT) {
        char title[96];
        snprintf(title, sizeof title, tr(N_("Slot %d controller")), s_slot + 1);
        if (box_frame(title))
            return 1;
        s_rows.clear();
        slot_page_rows(s_slot);
        gp_list_begin(&s_page, title, NULL, 0);
        push_rows(&s_page);
        e = gp_list_end(&s_page);
        if (!s_drag_key.empty() && !s_page.drag) {
            save_ctl(s_drag_key.c_str(), s_drag_value.c_str());
            s_drag_key.clear();
        }
        if (e.kind == GP_EV_BACK) {
            const int slot = s_slot;
            open_part(S_PADS);
            s_page.cursor = slot;       /* back on its Slot row */
            return 1;
        }
        on_event(e, &s_page);
        return 1;
    }

    if (box_frame(tr(s_part[s_sub])))
        return 1;
    build_part();
    const char *tabs[2] = { tr(s_part_tabs[s_sub][0]), tr(s_part_tabs[s_sub][1]) };
    const bool pic = s_sub == S_MULTI && s_page.tab == 1;
    gp_list_begin(&s_page, tr(s_part[s_sub]), tabs, 2);
    push_rows(&s_page);
    s_page.desc_h = pic ? PIC_DESC : 0.0f;      /* the rows under the picture */
    s_page.row_pitch = pic ? PIC_PITCH : 0.0f;
    if (pic)
        draw_controller_picture(s_nprof ? s_prof[s_prof_cur].scheme : 0);
    e = gp_list_end(&s_page);
    if (!s_drag_key.empty() && !s_page.drag) {
        save_ctl(s_drag_key.c_str(), s_drag_value.c_str());
        s_drag_key.clear();
    }
    if (e.kind == GP_EV_BACK) {
        s_tab[s_sub] = s_page.tab;
        s_view = V_LIST;
        s_list.alpha = 0.0f;
        fprintf(stderr, "[CONTROLS] back from %s\n", s_part[s_sub]);
        return 1;
    }
    if (e.kind == GP_EV_TAB) {
        s_tab[s_sub] = e.tab;
        if (s_sub == S_MULTI)           /* both tabs have a Profile row (to-do 378: the Keyboard tab's) */
            prof_load();
        return 1;
    }
    on_event(e, &s_page);
    return 1;
}
