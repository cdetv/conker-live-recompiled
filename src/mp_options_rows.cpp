/*
 * Options in the multiplayer Welcome menu (to-do 375; mp_options_menu.h): F2's rows for the game side's pages.
 * options_rows and options_set run on the overlay thread only, so the game thread asks for a category's rows
 * (mpo_want) and queues its changes (mpo_set); each overlay frame (mp_options_overlay_tick) reads the rows from
 * F2 into a snapshot (labels and names translated, F2's values, greying) and applies the changes as F2 does.
 * The rows: Multiplayer = F2's multiplayer rows; Sound = F2's Sound tab without Cutscene volume and Silence sound
 * while paused (the user's / Claude's left-out rows), a Mute checkbox under each volume that has one in F2; Graphics >
 * Quality starts with the Quality preset (the user 2026-12-25).
 */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "mp_options_menu.h"
#include "options.h"
#include "settings.h"
#include "ui_text.h"

#define PRESET_KEY "(preset)"           /* the Quality preset row's stand-in for a settings key */

static SRWLOCK s_lock = SRWLOCK_INIT;
static int s_want = -1;                 /* the page the game side wants */
static int s_want_sub;
static int s_have = -1;                 /* the snapshot's */
static int s_have_sub = -1;
static bool s_dirty;                    /* a change applied: read the rows again */
static MpoPage s_page = { -1, 0, 0, 0, {}, 0, {} };
static std::vector<std::pair<std::string, std::string>> s_sets;

static const char *const CAT_TITLE[MPO_CAT_COUNT] = {
    N_("Display"), N_("Graphics"), N_("Sound"), N_("Controls"), N_("Multiplayer"),
};

extern "C" const char *mpo_cat_title(int cat)
{
    return cat >= 0 && cat < MPO_CAT_COUNT ? CAT_TITLE[cat] : "";
}

extern "C" void mpo_want(int cat, int sub)
{
    AcquireSRWLockExclusive(&s_lock);
    s_want = cat;
    s_want_sub = sub;
    ReleaseSRWLockExclusive(&s_lock);
}

extern "C" int mpo_copy(MpoPage *out, unsigned have_gen)
{
    int ok = 0;
    AcquireSRWLockShared(&s_lock);
    if (s_page.cat == s_want && s_page.sub == s_want_sub && s_page.cat >= 0 && s_page.gen != have_gen) {
        *out = s_page;
        ok = 1;
    }
    ReleaseSRWLockShared(&s_lock);
    return ok;
}

extern "C" void mpo_set(const char *key, const char *value)
{
    AcquireSRWLockExclusive(&s_lock);
    s_sets.emplace_back(key, value);
    ReleaseSRWLockExclusive(&s_lock);
}

/* The multiplayer set's left-out rows (the user's list, then Claude's, accepted; advanced_menu.cpp MP_SET_SKIP),
 * and the three multiplayer rows outside Multiplayer. */
static bool left_out(int cat, const char *key)
{
    static const char *const out[] = { "hide_hud", "air_meter", "pause_screen", "speedrun_timer",
                                       "speedrun_cutscenes", "livesplit",
                                       "cutscenes_43", "cutscene_blur", "poo_fix", "cutscene_volume",
                                       "pause_silence", "pause_on_focus_loss", "mp_hud_colour", "mp_killfeed_scale", "mp_tag_scale", "mp_hide_hud",
                                       "score_line", "mp_hide_crosshair", "mp_full_anim",
                                       "mp_detail", "mp_name_filter", "host_takeover", "streamer_mode",
                                       "streamer_hide_name" };
    if (!key || cat == MPO_CAT_MULTIPLAYER)
        return false;
    for (const char *k : out)
        if (!strcmp(k, key))
            return true;
    return false;
}

/* A row of F2's shown on our pages: a value row, not left out, its parent on (F2's rule). */
static bool row_shown(int cat, const OptRow &r)
{
    if (!r.key || !*r.key || left_out(cat, r.key))
        return false;
    if (r.kind != OPT_CHECK && r.kind != OPT_CHOICE && r.kind != OPT_SLIDER && r.kind != OPT_COLOUR)
        return false;
    if (r.parent && *r.parent) {
        const char *pv = settings_get(r.parent);
        if (!pv || !*pv || !strcmp(pv, "0"))
            return false;
    }
    return true;
}

static bool same(const char *a, const char *b)
{
    return a && b && !strcmp(a, b);
}

static void copy_str(char *dst, size_t n, const char *s)
{
    snprintf(dst, n, "%s", s ? s : "");
}

/* A slider's step: about twenty positions over its range, a round number. */
static float slider_step(float lo, float hi)
{
    const float span = hi - lo, raw = span / 20.0f;
    static const float nice[] = { 0.01f, 0.02f, 0.05f, 0.1f, 0.2f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 20.0f,
                                  25.0f, 50.0f, 100.0f, 200.0f, 250.0f, 500.0f };
    for (float s : nice)
        if (s >= raw)
            return s;
    return raw > 0.0f ? raw : 1.0f;
}

static void fill_row(MpoRow &m, const OptRow &r)
{
    memset(&m, 0, sizeof m);
    m.kind = r.kind;
    copy_str(m.key, sizeof m.key, r.key);
    copy_str(m.label, sizeof m.label, r.label);     /* English: the game side translates (its language) */
    m.greyed = r.greyed;
    const char *v = settings_get(r.key);
    if (r.kind == OPT_COLOUR)           /* to-do 545: a button; its splotch is the overlay's (menu_mouse.cpp) */
        return;
    if (r.kind == OPT_CHECK) {
        m.count = 2;
        m.cur = v && *v && strcmp(v, "0") ? 1 : 0;
    } else if (r.kind == OPT_CHOICE) {
        m.count = r.count < MPO_VALS ? r.count : MPO_VALS;
        for (int i = 0; i < m.count; i++) {
            copy_str(m.value[i], sizeof m.value[i], r.values[i]);
            copy_str(m.name[i], sizeof m.name[i], r.names && r.names[i] ? r.names[i] : r.values[i]);
            if (v && !strcmp(v, r.values[i]))
                m.cur = i;
        }
    } else {
        const float step = slider_step(r.lo, r.hi), f = v ? (float)atof(v) : r.lo;
        m.lo = r.lo;
        m.step = step;
        m.count = (int)floorf((r.hi - r.lo) / step + 0.5f) + 1;
        if (m.count > 255)
            m.count = 255;
        m.cur = (int)floorf((f - r.lo) / step + 0.5f);
        m.cur = m.cur < 0 ? 0 : m.cur >= m.count ? m.count - 1 : m.cur;
        copy_str(m.fmt, sizeof m.fmt, r.fmt && *r.fmt ? r.fmt : "%.0f");
    }
}

/* The Mute checkbox under a volume (F2's box beside its name); the game side puts the name in "Mute %s". */
static void fill_mute(MpoRow &m, const OptRow &r)
{
    memset(&m, 0, sizeof m);
    m.kind = OPT_CHECK;
    m.mute = 1;
    copy_str(m.key, sizeof m.key, r.mute);
    copy_str(m.label, sizeof m.label, r.label);
    m.greyed = r.greyed;
    m.count = 2;
    m.cur = strcmp(settings_get(r.mute), "0") ? 1 : 0;
}

/* The Quality preset (F2's buttons, no key of its own): a picker of the presets, "Custom" before them only while
 * none of them matches (the game's pickers stop at their ends: right goes to Low, as on the Advanced menu). */
static void fill_presets(MpoRow &m, const OptRow &r)
{
    const int cur = settings_preset_current();
    memset(&m, 0, sizeof m);
    m.kind = OPT_CHOICE;
    copy_str(m.key, sizeof m.key, PRESET_KEY);
    copy_str(m.label, sizeof m.label, r.label);
    m.greyed = r.greyed;
    if (cur < 0) {
        copy_str(m.value[0], sizeof m.value[0], "-1");
        copy_str(m.name[0], sizeof m.name[0], settings_preset_name(-1));
        m.count = 1;
    }
    m.cur = cur < 0 ? 0 : cur;
    for (int p = 0; p < SETTINGS_PRESETS && m.count < MPO_VALS; p++, m.count++) {
        snprintf(m.value[m.count], sizeof m.value[0], "%d", p);
        copy_str(m.name[m.count], sizeof m.name[0], settings_preset_name(p));
    }
}

static void preset_set(int p)
{
    if (p < 0 || p >= SETTINGS_PRESETS)
        return;                         /* "Custom": nothing to set */
    for (int k = 0; k < settings_preset_key_count(); k++)
        options_set(settings_preset_key(k), settings_preset_value(p, k));
    fprintf(stderr, "[MPOPTIONS] quality preset %s\n", settings_preset_name(p));
}

static void build(int cat, int sub)
{
    const OptRow *rows = NULL;
    const int n = options_rows(&rows);
    MpoPage pg = {};
    pg.cat = cat;
    pg.sub = sub;
    if (cat == MPO_CAT_DISPLAY || cat == MPO_CAT_GRAPHICS) {
        /* F2's headings of its tab that keep a row (Display's speech bubbles all left out), then the asked one's rows */
        const char *tab = cat == MPO_CAT_DISPLAY ? "Display" : "Graphics";
        for (int i = 0; i < n && pg.nsub < MPO_SUBS; i++) {
            const OptRow &h = rows[i];
            if (h.kind != OPT_SECTION || !same(h.tab, tab) || !h.label)
                continue;
            if (cat == MPO_CAT_DISPLAY && same(h.label, "Speech bubbles"))
                continue;
            bool any = false;
            for (int j = 0; j < n && !any; j++)
                any = same(rows[j].tab, tab) && same(rows[j].section, h.label) && row_shown(cat, rows[j]);
            if (any)
                copy_str(pg.subs[pg.nsub++], sizeof pg.subs[0], h.label);
        }
        if (sub >= 0 && sub < pg.nsub)
            for (int i = 0; i < n && pg.n < MPO_ROWS; i++)
                if (!same(rows[i].tab, tab) || !same(rows[i].section, pg.subs[sub]))
                    continue;
                else if (rows[i].kind == OPT_PRESETS)
                    fill_presets(pg.row[pg.n++], rows[i]);
                else if (row_shown(cat, rows[i]))
                    fill_row(pg.row[pg.n++], rows[i]);
    } else if (cat == MPO_CAT_MULTIPLAYER) {
        for (const char *k : { "mp_hud_colour", "mp_killfeed_scale", "mp_tag_scale", "mp_name_filter", "mp_hide_hud", "score_line", "mp_hide_crosshair",
                               "mp_full_anim", "mp_detail", "host_takeover", "streamer_mode", "streamer_hide_name" })
            for (int i = 0; i < n; i++)
                if (rows[i].key && !strcmp(rows[i].key, k) && pg.n < MPO_ROWS && row_shown(cat, rows[i])) {
                    fill_row(pg.row[pg.n++], rows[i]);
                    break;
                }
    } else if (cat == MPO_CAT_SOUND) {
        for (int i = 0; i < n && pg.n < MPO_ROWS; i++)
            if (same(rows[i].tab, "Sound") && row_shown(cat, rows[i])) {
                fill_row(pg.row[pg.n++], rows[i]);
                if (rows[i].mute && *rows[i].mute && pg.n < MPO_ROWS)
                    fill_mute(pg.row[pg.n++], rows[i]);
            }
    }
    AcquireSRWLockExclusive(&s_lock);
    pg.gen = s_page.gen + 1;
    s_page = pg;
    s_have = cat;
    s_have_sub = sub;
    ReleaseSRWLockExclusive(&s_lock);
    fprintf(stderr, "[MPOPTIONS] %s (sub %d of %d): %d rows from F2\n", mpo_cat_title(cat), sub, pg.nsub, pg.n);
}

extern "C" void mp_options_overlay_tick(void)
{
    std::vector<std::pair<std::string, std::string>> sets;
    int want, want_sub;
    AcquireSRWLockExclusive(&s_lock);
    want = s_want;
    want_sub = s_want_sub;
    sets.swap(s_sets);
    ReleaseSRWLockExclusive(&s_lock);
    for (const auto &kv : sets) {
        if (kv.first == PRESET_KEY)
            preset_set(atoi(kv.second.c_str()));
        else if (options_set(kv.first.c_str(), kv.second.c_str()))
            fprintf(stderr, "[MPOPTIONS] %s = %s\n", kv.first.c_str(), kv.second.c_str());
        s_dirty = true;
    }
    if (want < 0) {
        s_have = -1;
        return;
    }
    if (want == MPO_CAT_MULTIPLAYER) {  /* to-do 486: Streamer mode switched in F2 while this page is up */
        static std::string was;
        const std::string now = std::string(settings_get("streamer_mode")) + settings_get("streamer_hide_name");
        s_dirty |= now != was;
        was = now;
    }
    if (want != MPO_CAT_CONTROLS) {
        if (want != s_have || want_sub != s_have_sub || s_dirty) {
            s_dirty = false;
            build(want, want_sub);
        }
    }
}
