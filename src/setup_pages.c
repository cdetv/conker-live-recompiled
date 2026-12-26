/*
 * The first-time setup's preset pages (to-do 320; docs/menus-1.0.0.md sections
 * 1, 4 and 7), behind first_setup.c's "Yeah, alright". See setup_pages.h.
 *
 * The pages, in order (B goes back one; on the first back to the question):
 *  1. Gameplay Experience: "How would you like your gameplay experience to
 *     be?" with Updated / Original / Custom in a row in the look of the first
 *     question (gp_choice), the description of the one with the cursor below
 *     them (the user's words, section 1). Updated / Original =
 *     first_setup_apply (the preset and the always-on keys, saved at once; the
 *     start-only ones live while the boot is held). Custom = the always-on
 *     keys, then:
 *  2. Custom: one scrollable list of first_setup_custom_rows' keys through
 *     gp_options (F2's rows), from the player's current values (answer F7),
 *     each row's description at the top while it has the cursor; a change is
 *     saved at once (options_set) and, while the boot is held, a start-only key
 *     takes effect for this start (first_setup_live_key). "Continue" at the
 *     list's end.
 *  3. "Would you like to customize your gameplay look?" Yes / No (gp_choice,
 *     the cursor on Yes as the first question's). No = the graphics as they
 *     were before the setup (a look list visited and then left with B is put
 *     back).
 *  4. Gameplay Look: one scrollable list (answer F6) of first_setup_look_rows'
 *     keys: Cutscene blur offers only the values its row names (Off / Updated /
 *     Cinematic, answer F3: GpOptSpec.hide_value); Underwater Shimmer turned on
 *     also turns Poo Tint on (poo_fix = 1: GpOptSpec.changed); Water Detail and
 *     Ripples greyed with Original water, as in F2 (their rows' own "needs").
 *  4b. The context pads (to-do 464; the user 2026-12-24: an extra download,
 *     offered here and in the launcher, full colour first): "Download the new
 *     context pads?" Full colour / 256 colours / No thanks, each with its
 *     line and size below; then the download's progress with Cancel, and Try
 *     again / Skip when it fails (pads_download.c). Left out when the pads
 *     are installed or GitHub gave no download by the time the page is due.
 *  5. The last page: done, the Set Up Wizard line (section 1: the player is
 *     told at the end that the setup can run again), one answer; it ends the
 *     setup (first_setup.c setup_end: the end sound, the vignette, then a
 *     normal start by the new settings).
 * Every page, the first question too, sits in a column on the left with the
 * game's backdrop fading out before Berri's dance on the right, at any picture
 * shape (setup_column; the user, 2026-12-02), and follows the Text language
 * (gp_tr). The Yes / No pages are gp_choice (gp_question's look) so their answers
 * can stand one under the other where the column is narrow (4:3). [SETUP] lines
 * in the log.
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "setup_pages.h"
#include "first_setup.h"
#include "game_page.h"
#include "options.h"
#include "settings.h"
#include "ui_text.h"
#include "pads_download.h"

enum { SP_EXPERIENCE = 0, SP_CUSTOM, SP_LOOK_ASK, SP_LOOK, SP_LAST, SP_PADS_ASK, SP_PADS_GET, SP_PADS_WAIT };
static const char *const k_page_name[] = {
    "Gameplay Experience", "Custom", "the look question", "Gameplay Look", "the last page",
    "the context pads question", "the context pads' download", "the wait for the context pads' list",
};

enum { EXP_UPDATED = 0, EXP_ORIGINAL, EXP_CUSTOM, EXP_COUNT };
static const char *const k_exp_name[EXP_COUNT] = {
    N_("Updated"), N_("Original"), N_("Custom"),
};
static const char *const k_exp_desc[EXP_COUNT] = {
    N_("Alters the game for a modern and new gameplay experience."),
    N_("Plays exactly as the original."),
    N_("Tweak your gameplay experience to your desires."),
};

/* ── State (overlay thread) ─────────────────────────────────────────────── */

static int s_page;                      /* SP_* */
static int s_open;                      /* the page's widget is open (0: open it this frame) */
static int s_experience = -1;           /* EXP_*, -1 not chosen yet */
static int s_look = -1;                 /* 1 Yes (the look list), 0 No, -1 not answered */
static int s_custom_changes, s_look_changes;

static GpChoice s_choice;               /* Gameplay Experience, the look question, the last page */
static unsigned s_w, s_h;               /* the picture (setup_column) */
static GpOptions s_custom, s_lookl;
static int s_custom_live, s_look_live;  /* gp_options_close owed */

static char s_custom_keys[640], s_look_keys[640];
static char s_summary[160];

/* The look's values before the setup touched them (put back on No). */
#define LOOK_SNAP_MAX 64                /* the look rows, poo_fix and the Quality preset's keys */
static struct {
    char key[32], value[48];
} s_snap[LOOK_SNAP_MAX];
static int s_nsnap = -1;                /* -1: not taken */

/* ── The column (setup_pages.h setup_column) ────────────────────────────── */

/* Page units (the kit's: about 0.88 px a unit across at 720 lines, at any shape). */
#define COL_MARGIN    40.0f             /* from the picture's left edge */
#define BERRI_HALF    125.0f            /* her body left of her spot (~110 px at 720 lines) */
#define BERRI_GAP     30.0f             /* between the column and her */
#define COL_MIN       300.0f
#define COL_MAX       900.0f            /* a question page's widest column (21:9) */
#define COL_MAX_LIST  1050.0f
#define LIST_FULL_W   850.0f            /* a list at full size from this width; narrower:
                                           its letters down to 0.8, then it closes up */
#define BACK_SOLID    200.0f            /* the backdrop: dark to this far inside the
                                           column's right edge ... */
#define BACK_OUT      90.0f             /* ... and gone this far beyond it */

static float s_col_right = 1e9f;        /* the column's right edge, the last frame (setup_column_right) */

float setup_column_right(void)
{
    return s_col_right;
}

void setup_column(unsigned w, unsigned h, int list, float alpha)
{
    const float H = gp_picture_half_width();
    const float aspect = h ? (float)w / (float)h : 16.0f / 9.0f;
    const float berri = (2.0f * first_setup_berri_at(aspect) - 1.0f) * H;
    const float left = -H + COL_MARGIN, right = berri - BERRI_HALF - BERRI_GAP;
    const float cap = list ? COL_MAX_LIST : COL_MAX;
    float width = right - left, centre, scale = 1.0f, hw, cb;

    if (width > cap)
        width = cap;                    /* a wide picture: the column between the edge and her */
    if (width < COL_MIN)
        width = COL_MIN;
    centre = 0.5f * (left + right);
    if (list && width < LIST_FULL_W)
        scale = width / LIST_FULL_W < 0.8f ? 0.8f : width / LIST_FULL_W;
    /* The game's backdrop (dark to 0.4375 of its half width, gone at 0.875): dark to
     * BACK_SOLID inside the column's right edge, gone BACK_OUT beyond it, and dark
     * out past the picture's left edge. */
    hw = (BACK_SOLID + BACK_OUT) / (0.875f - 0.4375f);
    cb = centre + 0.5f * width + BACK_OUT - 0.875f * hw;
    gp_page_column(cb, 0.0f, 1.0f);
    gp_backdrop_rect(hw, list ? GP_LIST_BACK_H : 720.0f, alpha);
    gp_page_column(centre, width, scale);
    s_col_right = centre + 0.5f * width;
}

/* ── Helpers ────────────────────────────────────────────────────────────── */

/* The kit's key list: "fog|screen_haze|..." (plain C: the native Linux build too). */
static void keys_of(const FirstSetupRow *rows, int n, char *out, size_t size)
{
    size_t at = 0;
    int i;
    out[0] = 0;
    for (i = 0; i < n && at < size; i++) {
        const int k = snprintf(out + at, size - at, "%s%s", i ? "|" : "", rows[i].key);
        if (k < 0)
            break;
        at += (size_t)k;
    }
}

/* A word of a space-separated list. */
static int word_in(const char *w, const char *list)
{
    const size_t n = strlen(w);
    const char *p = list;
    while (p && *p) {
        const char *e = strchr(p, ' ');
        const size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len == n && !strncmp(p, w, n))     /* the options' values are lower case */
            return 1;
        p = e ? e + 1 : NULL;
    }
    return 0;
}

static void go(int page)
{
    fprintf(stderr, "[SETUP] page: %s\n", k_page_name[page]);
    s_page = page;
    s_open = 0;
}

/* A list page left earlier, shown again (B from the page after it): its cursor and
 * scroll as they were, its values read again, faded in, armed again. */
static void list_again(GpOptions *o)
{
    o->dirty = 1;
    o->list.alpha = 0.0f;
    o->list.opened_at = -1.0;
}

static void list_fresh(GpOptions *o, int *live)
{
    if (*live)
        gp_options_close(o);
    gp_options_open(o);
    *live = 1;
}

/* The lines under the answers, in the look of the first question's "Bug off"
 * hint (first_setup.c page_question), a little lower: clear of the lit answer's
 * shadow. */
static void hint_wide(const char *text, float alpha, float y, float wide)
{
    const float wmax = 1.9f * gp_half_width() * wide;
    GpText t;
    memset(&t, 0, sizeof t);
    t.font = GP_FONT_TEXT;
    t.size = 26.0f;
    t.r = 0.906f;                       /* the 298 box's line colour */
    t.g = 0.906f;
    t.b = 0.737f;
    t.a = alpha * 0.9f;
    t.glow = 1;
    t.strength = 0.5f;
    t.halo = 1.0f;
    t.align = GP_ALIGN_CENTRE;
    gp_text_wrapped(0.0f, y, wmax < 1120.0f * wide ? wmax : 1120.0f * wide, text, &t, 1.0f);
}

static void hint(const char *text, float alpha, float y)
{
    hint_wide(text, alpha, y, 1.0f);
}

static void look_snapshot(void)
{
    const FirstSetupRow *rows = NULL;
    const int n = first_setup_look_rows(&rows);
    int i;
    if (s_nsnap >= 0)
        return;
    s_nsnap = 0;
    for (i = 0; i <= n + settings_preset_key_count() && s_nsnap < LOOK_SNAP_MAX; i++) {
        /* the rows, Shimmer's side effect, then everything the Quality preset sets */
        const char *key = i < n ? rows[i].key : i == n ? "poo_fix" : settings_preset_key(i - n - 1);
        const char *v;
        if (!strcmp(key, GP_OPT_PRESET_KEY))
            continue;                   /* no key of its own */
        v = settings_get(key);
        snprintf(s_snap[s_nsnap].key, sizeof s_snap[s_nsnap].key, "%s", key);
        snprintf(s_snap[s_nsnap].value, sizeof s_snap[s_nsnap].value, "%s", v ? v : "");
        s_nsnap++;
    }
}

/* No after a visit to the look list: its values as they were. */
static void look_restore(void)
{
    int i, put = 0;
    for (i = 0; i < s_nsnap; i++) {
        const char *v = settings_get(s_snap[i].key);
        if (!s_snap[i].value[0] || (v && !strcmp(v, s_snap[i].value)))
            continue;
        if (!options_set(s_snap[i].key, s_snap[i].value))
            fprintf(stderr, "[SETUP] look: %s = %s not saved\n", s_snap[i].key, s_snap[i].value);
        put++;
    }
    if (put)
        fprintf(stderr, "[SETUP] look: No, %d value(s) put back as before the setup\n", put);
    s_look_changes = 0;
}

/* ── The lists' hooks ───────────────────────────────────────────────────── */

static void custom_changed(const char *key, const char *value, void *user)
{
    (void)user;
    fprintf(stderr, "[SETUP] Custom: %s = %s\n", key, value);
    first_setup_live_key(key, value);
    s_custom_changes++;
}

/* Only the values a look row names (Cutscene blur: Off / Updated / Cinematic). */
static int look_hide(const char *key, const char *value, void *user)
{
    const FirstSetupRow *rows = NULL;
    const int n = first_setup_look_rows(&rows);
    int i;
    (void)user;
    for (i = 0; i < n; i++)
        if (rows[i].values && !strcmp(rows[i].key, key))
            return !word_in(value, rows[i].values);
    return 0;
}

static void look_changed(const char *key, const char *value, void *user)
{
    (void)user;
    fprintf(stderr, "[SETUP] look: %s = %s\n", key, value);
    s_look_changes++;
    /* Underwater Shimmer on: Poo Tint with it (the user, section 1) */
    if (!strcmp(key, "underwater_overlay") && strcmp(value, "0")) {
        const char *p = settings_get("poo_fix");
        if (!p || strcmp(p, "1")) {
            const int ok = options_set("poo_fix", "1");
            fprintf(stderr, "[SETUP] look: Underwater Shimmer on, so poo_fix = 1%s\n",
                    ok ? "" : " (not saved)");
        }
    }
}

/* ── The pages ──────────────────────────────────────────────────────────── */

static int page_experience(void)
{
    const char *ans[EXP_COUNT];
    int a, k;

    if (!s_open) {
        gp_choice_open(&s_choice, s_experience >= 0 ? s_experience : EXP_UPDATED);
        s_open = 1;
    }
    setup_column(s_w, s_h, 0, s_choice.alpha);
    for (k = 0; k < EXP_COUNT; k++)
        ans[k] = gp_tr(k_exp_name[k]);
    a = gp_choice(&s_choice, gp_tr(N_("How would you like your\ngameplay experience to be?")),
                  ans, EXP_COUNT);
    if (s_choice.cursor >= 0 && s_choice.cursor < EXP_COUNT)
        hint(gp_tr(k_exp_desc[s_choice.cursor]), s_choice.alpha, s_choice.bottom - 110.0f);
    if (a == GP_CHOICE_BACK) {
        fprintf(stderr, "[SETUP] page: back to the first question\n");
        s_open = 0;
        return SETUP_PAGES_BACK;
    }
    if (a < 0)
        return SETUP_PAGES_UP;
    s_experience = a;
    if (a == EXP_CUSTOM) {
        if (!first_setup_apply_always())
            fprintf(stderr, "[SETUP] Custom: the always-on keys not all saved\n");
        fprintf(stderr, "[SETUP] Custom: the always-on keys set; the list from the current values\n");
        s_custom_changes = 0;
        list_fresh(&s_custom, &s_custom_live);
        go(SP_CUSTOM);
    } else {
        first_setup_apply(a == EXP_UPDATED ? FIRST_SETUP_UPDATED : FIRST_SETUP_ORIGINAL);
        go(SP_LOOK_ASK);
    }
    return SETUP_PAGES_UP;
}

static int page_custom(void)
{
    GpOptTab tab;
    GpOptSpec spec;
    int r;

    memset(&tab, 0, sizeof tab);
    tab.title = N_("Custom");
    tab.keys = s_custom_keys;
    memset(&spec, 0, sizeof spec);
    spec.title = N_("Custom");
    spec.tabs = &tab;
    spec.ntabs = 1;
    spec.changed = custom_changed;
    spec.done = N_("Continue");
    setup_column(s_w, s_h, 1, s_custom.list.alpha);
    r = gp_options(&s_custom, &spec);
    if (r == GP_EV_BACK)
        go(SP_EXPERIENCE);
    else if (r == GP_EV_CHOOSE)
        go(SP_LOOK_ASK);
    return SETUP_PAGES_UP;
}

static void go_pads_or_last(void);

static int page_look_ask(void)
{
    const char *ans[2];
    int a;

    if (!s_open) {
        gp_choice_open(&s_choice, s_look == 0);     /* the cursor on Yes, or on No if that was it */
        s_open = 1;
    }
    setup_column(s_w, s_h, 0, s_choice.alpha);
    ans[0] = gp_tr(N_("Yes"));
    ans[1] = gp_tr(N_("No"));
    a = gp_choice(&s_choice, gp_tr(N_("Would you like to customize\nyour gameplay look?")), ans, 2);
    if (a == 0) {
        look_snapshot();
        if (s_look != 1 || !s_look_live) {
            list_fresh(&s_lookl, &s_look_live);
            s_look_changes = 0;
        } else {
            list_again(&s_lookl);
        }
        s_look = 1;
        go(SP_LOOK);
    } else if (a == 1) {
        if (s_nsnap >= 0)
            look_restore();
        s_look = 0;
        fprintf(stderr, "[SETUP] look: No, the graphics untouched\n");
        go_pads_or_last();
    } else if (a == GP_CHOICE_BACK) {
        if (s_experience == EXP_CUSTOM && s_custom_live) {
            list_again(&s_custom);
            go(SP_CUSTOM);
        } else {
            go(SP_EXPERIENCE);
        }
    }
    return SETUP_PAGES_UP;
}

/* ── The context pads (pads_download.c) ─────────────────────────────────── */

static int s_pads_asked;                /* the question was shown: B on the last page goes back to it */
static int s_pads_small;                /* the answer: 1 = 256 colours */
static int s_pads_state = -1;           /* the download page's state, the last frame */
static time_t s_pads_wait;              /* when the wait for the list began */

/* After the look: the pads' question when there is something to offer, else the last page. */
static void go_pads_or_last(void)
{
    const int st = pads_download_state();

    if (st == PADS_DL_FINDING && !pads_download_installed()) {
        /* A player quicker than the list (a slow line, or no connection, which takes its seconds to say so):
         * the empty column for a moment instead of a page left out by chance. */
        s_pads_wait = time(NULL);
        go(SP_PADS_WAIT);
        return;
    }
    s_pads_asked = !pads_download_installed() && (st == PADS_DL_FOUND || st == PADS_DL_FAILED);
    if (!s_pads_asked)
        fprintf(stderr, "[SETUP] the context pads: not offered (%s)\n", pads_download_installed() ? "installed"
                : st == PADS_DL_FINDING ? "GitHub has not answered in time" : "no download found");
    if (st == PADS_DL_FAILED)
        pads_download_again();
    go(s_pads_asked ? SP_PADS_ASK : SP_LAST);
}

#define PADS_WAIT_S 8                   /* the list's answer waited for at most this long */

static int page_pads_wait(void)
{
    setup_column(s_w, s_h, 0, 1.0f);
    if (pads_download_state() != PADS_DL_FINDING)
        go_pads_or_last();
    else if (time(NULL) - s_pads_wait > PADS_WAIT_S) {
        fprintf(stderr, "[SETUP] the context pads: not offered (GitHub has not answered in time)\n");
        s_pads_asked = 0;
        go(SP_LAST);
    }
    return SETUP_PAGES_UP;
}

/* B on the pads' question or the last page: the look list, or its question. */
static void back_to_look(void);

static int page_pads_ask(void)
{
    const char *ans[3];
    const long long small = pads_download_size(1);
    const int n = small > 0 ? 3 : 2, no = n - 1;
    char line[320];
    int a;

    if (!s_open) {
        gp_choice_open(&s_choice, s_pads_small && small > 0);   /* full colour first (the user) */
        s_open = 1;
    }
    setup_column(s_w, s_h, 0, s_choice.alpha);
    ans[0] = gp_tr(N_("Full colour"));
    ans[1] = gp_tr(N_("256 colours"));
    ans[no] = gp_tr(N_("No thanks"));
    a = gp_choice(&s_choice, gp_tr(N_("Download the new\ncontext pads?")), ans, n);
    if (s_choice.cursor == no)
        snprintf(line, sizeof line, "%s", gp_tr(N_("The game keeps its own B pads. You can get the context pads "
                                                   "later on the launcher's FILES tab.")));
    else if (s_choice.cursor == 0)
        snprintf(line, sizeof line, gp_tr(N_("The context pads show the key or button you set for the context "
                                             "action, in place of the B. %d MB.")),
                 (int)((pads_download_size(0) + 500000) / 1000000));
    else
        snprintf(line, sizeof line, gp_tr(N_("The same pads in 256 colours: a smaller download, with slightly "
                                             "rougher shading. %d MB.")), (int)((small + 500000) / 1000000));
    /* Three answers put this line down at Berri's feet, where its right end ran under her shoe (the user
     * 2026-12-25: "Fix berris foot"): narrower, so it ends left of her, and a little higher for a third line. */
    hint_wide(line, s_choice.alpha, s_choice.bottom - 122.0f, 0.8f);
    if (a == GP_CHOICE_BACK) {
        back_to_look();
    } else if (a == no) {
        fprintf(stderr, "[SETUP] the context pads: No thanks\n");
        go(SP_LAST);
    } else if (a >= 0) {
        s_pads_small = a == 1;
        fprintf(stderr, "[SETUP] the context pads: %s\n", s_pads_small ? "256 colours" : "full colour");
        pads_download_start(s_pads_small);
        s_pads_state = -1;
        go(SP_PADS_GET);
    }
    return SETUP_PAGES_UP;
}

static int page_pads_get(void)
{
    const int st = pads_download_state();
    const char *ans[2];
    char text[200];
    long long done, total;
    int a;

    if (st != s_pads_state) {           /* another state: its own answers, faded in again */
        s_pads_state = st;
        s_open = 0;
    }
    if (st == PADS_DL_DONE) {
        fprintf(stderr, "[SETUP] the context pads: installed\n");
        go(SP_LAST);
        return SETUP_PAGES_UP;
    }
    if (st == PADS_DL_FAILED && !strcmp(pads_download_error(), "cancelled")) {
        pads_download_again();
        go(SP_PADS_ASK);
        return SETUP_PAGES_UP;
    }
    if (!s_open) {
        gp_choice_open(&s_choice, 0);
        s_open = 1;
    }
    setup_column(s_w, s_h, 0, s_choice.alpha);
    if (st == PADS_DL_FAILED) {
        ans[0] = gp_tr(N_("Try again"));
        ans[1] = gp_tr(N_("Skip"));
        a = gp_choice(&s_choice, gp_tr(N_("The download\ndidn't work.")), ans, 2);
        hint(gp_tr(N_("You can get the context pads later on the launcher's FILES tab.")), s_choice.alpha,
             s_choice.bottom - 110.0f);
        if (a == 0) {
            pads_download_again();
            pads_download_start(s_pads_small);
        } else if (a == 1 || a == GP_CHOICE_BACK) {
            fprintf(stderr, "[SETUP] the context pads: skipped after a failed download\n");
            pads_download_again();
            go(SP_LAST);
        }
        return SETUP_PAGES_UP;
    }
    pads_download_progress(&done, &total);
    snprintf(text, sizeof text, gp_tr(N_("Downloading the context pads\n%d of %d MB")),
             (int)(done / 1000000), (int)((total + 500000) / 1000000));
    ans[0] = gp_tr(N_("Cancel"));
    a = gp_choice(&s_choice, text, ans, 1);
    if (a == 0 || a == GP_CHOICE_BACK) {
        fprintf(stderr, "[SETUP] the context pads: the download cancelled\n");
        pads_download_cancel();         /* the worker ends it: back to the question then */
    }
    return SETUP_PAGES_UP;
}

static int page_look(void)
{
    GpOptTab tab;
    GpOptSpec spec;
    int r;

    memset(&tab, 0, sizeof tab);
    tab.title = N_("Gameplay Look");
    tab.keys = s_look_keys;
    memset(&spec, 0, sizeof spec);
    spec.title = N_("Gameplay Look");
    spec.tabs = &tab;
    spec.ntabs = 1;
    spec.hide_value = look_hide;
    spec.changed = look_changed;
    spec.done = N_("Continue");
    setup_column(s_w, s_h, 1, s_lookl.list.alpha);
    r = gp_options(&s_lookl, &spec);
    if (r == GP_EV_BACK)
        go(SP_LOOK_ASK);
    else if (r == GP_EV_CHOOSE)
        go_pads_or_last();
    return SETUP_PAGES_UP;
}

static void back_to_look(void)
{
    if (s_look == 1 && s_look_live) {
        list_again(&s_lookl);
        go(SP_LOOK);
    } else {
        go(SP_LOOK_ASK);
    }
}

static void lists_free(void)
{
    if (s_custom_live)
        gp_options_close(&s_custom);
    if (s_look_live)
        gp_options_close(&s_lookl);
    s_custom_live = s_look_live = 0;
}

static int page_last(void)
{
    const char *ans[1];
    int a;

    if (!s_open) {
        gp_choice_open(&s_choice, 0);
        s_open = 1;
    }
    setup_column(s_w, s_h, 0, s_choice.alpha);
    ans[0] = gp_tr(N_("Let's go"));
    a = gp_choice(&s_choice, gp_tr(N_("All sorted! Your game\nis set up and ready.")), ans, 1);
    hint(gp_tr(N_("You can run this setup again any time: tick Set Up Wizard in the "
                  "launcher's Settings tab")), s_choice.alpha, s_choice.bottom - 110.0f);
    if (a == GP_CHOICE_BACK) {
        if (s_pads_asked && !pads_download_installed())
            go(SP_PADS_ASK);
        else
            back_to_look();
        return SETUP_PAGES_UP;
    }
    if (a != 0)
        return SETUP_PAGES_UP;
    snprintf(s_summary, sizeof s_summary, "%s%s, %s",
              s_experience == EXP_UPDATED ? "Updated" : s_experience == EXP_ORIGINAL ? "Original"
              : "Custom", s_experience == EXP_CUSTOM ? (s_custom_changes ? " (changed)" : " (as it was)")
              : "", s_look == 1 ? (s_look_changes ? "the look changed" : "the look as it was")
              : "the look untouched");
    fprintf(stderr, "[SETUP] the last page: %s\n", s_summary);
    lists_free();
    s_open = 0;
    return SETUP_PAGES_DONE;
}

/* ── C side ─────────────────────────────────────────────────────────────── */

void setup_pages_reset(void)
{
    s_experience = -1;
    s_look = -1;
    s_nsnap = -1;
    s_custom_changes = s_look_changes = 0;
}

void setup_pages_start(void)
{
    const FirstSetupRow *rows = NULL;
    int n;

    lists_free();
    n = first_setup_custom_rows(&rows);
    keys_of(rows, n, s_custom_keys, sizeof s_custom_keys);
    n = first_setup_look_rows(&rows);
    keys_of(rows, n, s_look_keys, sizeof s_look_keys);
    snprintf(s_summary, sizeof s_summary, "%s", "the pages");
    s_pads_asked = 0;
    if (!pads_download_installed())
        pads_download_find();           /* which release has the context pads: known by the time their page is due */
    go(SP_EXPERIENCE);
}

int setup_pages_frame(unsigned w, unsigned h)
{
    s_w = w;
    s_h = h;
    switch (s_page) {
    case SP_CUSTOM:
        return page_custom();
    case SP_LOOK_ASK:
        return page_look_ask();
    case SP_LOOK:
        return page_look();
    case SP_LAST:
        return page_last();
    case SP_PADS_ASK:
        return page_pads_ask();
    case SP_PADS_GET:
        return page_pads_get();
    case SP_PADS_WAIT:
        return page_pads_wait();
    default:
        return page_experience();
    }
}

const char *setup_pages_summary(void)
{
    return s_summary;
}
