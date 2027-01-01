/**
 * The speedrun timer (to-do 154, SPEC 10.1): game time without loads, from a
 * new game: the total and the current chapter's part, shown by the overlay
 * (F2 Display "Speedrun Timer"). Counted on the game thread once a frame in
 * the story's levels (not the main menu, multiplayer, our freezes); the time a
 * load takes is left out (the load wrappers call speedrun_skip). A new game =
 * a story game started with no progress bit set; a saved game picked up goes
 * on from where the timer was (or starts at 0 if none ran this session, so a
 * chapter can be timed from the Chapters list as well).
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"
#include "speedrun.h"
#include "edit_save.h"
#include "photo_mode.h"
#include "livesplit.h"                /* to-do 506 */
#include "settings.h"
#include "warp.h"

#define LEVEL     0x007FA1F8u
#define MULTI     0x007819D5u
#define PROGRESS  0x0084B290u       /* -> the progress bits */
#define PARTS     0x0074CD44u       /* per chapter: -> {u16 cash, u16 checkpoint bit} */
#define NPARTS    0x0074CD68u       /* per chapter: its part count (u8) */
#define CUTSCENE  0x0076F0E0u       /* u8: 1 while a cutscene plays (2 as one ends) */
#define FE_STATE  0x00776574u       /* the front end's state: 3 = the main menu, 0 in a game */

static volatile LONG s_running, s_skip;
static double s_total, s_part, s_last;    /* ms */
static volatile LONG s_chapter = -1, s_partno = -1;
static SRWLOCK s_lock = SRWLOCK_INIT;

/* Chapter personal bests (to-do 507, approved 2026-12-21): each chapter part's best time, kept in
 * <save dir>\speedrun_bests.ini (lines "cutscenes<0|1>.<chapter>.<part> = <ms>"), apart for Time cutscenes on and off
 * (not comparable). Only a run from a new game records (s_fresh): a game picked up mid-way, or from the Chapters list,
 * has every part's bit set and its parts would read as done at once. The overlay shows the gap to the best while a
 * part runs and, for 5 s after a split, that split's gap (conker_SpeedrunBest). Delete the file to start over. */
#define BEST_PARTS 32
static double s_best[2][ES_CHAPTERS][BEST_PARTS];   /* ms, 0 = none */
static int s_best_loaded, s_fresh;
static int s_menu_seen;                 /* to-do 507: see speedrun_frame */
static double s_split_delta, s_split_at;            /* the last split's gap (ms) and when (now_ms) */
static int s_split_kind;                            /* 0 none, 1 against a best, 2 the first time, 3 a new best */

static void lock(void)
{
    AcquireSRWLockExclusive(&s_lock);
}

static void unlock(void)
{
    ReleaseSRWLockExclusive(&s_lock);
}

static double now_ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

/* The latest part whose checkpoint bit is set, as the slot screen counts it
 * (0x0035DE70). 0 when no progress is readable. */
static int current_part(int *chapter, int *part)
{
    uint32_t bits = MEM32(PROGRESS);
    int found = 0;

    if (!va_ok(bits))
        return 0;
    for (int c = 0; c < ES_CHAPTERS; c++) {
        uint32_t list = MEM32(PARTS + (uint32_t)c * 4u);
        int n = MEM8(NPARTS + (uint32_t)c);
        if (!va_ok(list))
            continue;
        for (int p = 0; p < n; p++) {
            unsigned bit = MEM16(list + (uint32_t)p * 4u + 2u);
            if (MEM8(bits + (bit >> 3)) & (1u << (bit & 7u))) {
                *chapter = c;
                *part = p;
                found = 1;
            }
        }
    }
    return found;
}

static void bests_path(char *out, size_t n)
{
    snprintf(out, n, "%s\\speedrun_bests.ini", settings_save_dir());
}

static void bests_load(void)
{
    char path[MAX_PATH], line[128];
    FILE *f = NULL;
    s_best_loaded = 1;
    bests_path(path, sizeof path);
    if (fopen_s(&f, path, "r") || !f)
        return;
    while (fgets(line, sizeof line, f)) {
        int cat, c, p;
        double ms;
        if (sscanf(line, "cutscenes%d.%d.%d = %lf", &cat, &c, &p, &ms) == 4 && cat >= 0 && cat < 2 && c >= 0
            && c < ES_CHAPTERS && p >= 0 && p < BEST_PARTS && ms > 0.0)
            s_best[cat][c][p] = ms;
    }
    fclose(f);
}

static void bests_save(void)
{
    char path[MAX_PATH];
    FILE *f = NULL;
    bests_path(path, sizeof path);
    if (fopen_s(&f, path, "w") || !f) {
        fprintf(stderr, "[SPEEDRUN] could not write %s\n", path);
        return;
    }
    fprintf(f, "# The speedrun timer's best time per chapter part (ms), for runs from a new game: cutscenes1 = Time "
            "cutscenes on, cutscenes0 = off. Delete this file to start over.\n");
    for (int cat = 0; cat < 2; cat++)
        for (int c = 0; c < ES_CHAPTERS; c++)
            for (int p = 0; p < BEST_PARTS; p++)
                if (s_best[cat][c][p] > 0.0)
                    fprintf(f, "cutscenes%d.%d.%d = %.0f\n", cat, c, p, s_best[cat][c][p]);
    fclose(f);
}

static int no_progress(void)
{
    uint32_t bits = MEM32(PROGRESS);
    if (!va_ok(bits))
        return 0;
    for (int i = 0; i < (ES_BITS + 7) / 8; i++)
        if (MEM8(bits + (uint32_t)i))
            return 0;
    return 1;
}

static int s_seen_c = -1, s_seen_p = -1;     /* see speedrun_frame */

void speedrun_game_start(int level)
{
    if (level >= 0x4B || level == 0x1D) /* multiplayer, the main menu's level */
        return;
    lock();
    if (no_progress() || !s_running) {
        s_total = s_part = 0.0;
        s_chapter = s_partno = -1;
        fprintf(stderr, "[SPEEDRUN] %s at level 0x%02X: the timer starts at 0\n",
                no_progress() ? "new game" : "a game", level);
        s_fresh = no_progress();        /* to-do 507: only a run from a new game records bests */
        s_menu_seen = 0;
        s_seen_c = s_seen_p = -1;
        s_split_kind = 0;
        if (no_progress())
            livesplit_new_game();       /* to-do 506: a run from a new game */
    } else if (s_fresh) {
        /* A game with progress while a run from a new game goes on: the run's own save picked up again (save,
         * quit and continue) lands where the run was; anything else (another slot, a Chapters-list save) would
         * record its jump as a part done: no bests for this run from here (to-do 507). */
        int c, p;
        if (!current_part(&c, &p)) {
            c = 0;                      /* no part set yet (the field's cp 0): Hungover 1, as speedrun_frame takes it */
            p = 0;
        }
        if ((c != s_chapter || p != s_partno) && (c != s_seen_c || p != s_seen_p)) {
            s_fresh = 0;
            fprintf(stderr, "[SPEEDRUN] a game with progress at level 0x%02X, not where the run was: "
                    "no personal bests for the rest of this run\n", level);
        }
    }
    s_running = 1;
    s_skip = 1;
    unlock();
}

void speedrun_skip(void)
{
    InterlockedExchange(&s_skip, 1);
}

/* One Life (to-do 508): the progress is about to be an earlier one. The part it lands in is no part done: as a
 * game loaded from the menu (speedrun_frame). */
void speedrun_went_back(void)
{
    lock();
    s_menu_seen = 1;
    unlock();
}

/* Time cutscenes (F2, under Speedrun Timer; user 2026-11-09): 1 = cutscenes
 * count (default), 0 = the timer stops while one plays. */
static volatile LONG s_cutscenes = -1;

void speedrun_set_cutscenes(int on)
{
    InterlockedExchange(&s_cutscenes, on != 0);
}

/* Why this frame is not counted, or NULL when it is. The main menu is the
 * front end's level 0x1D in front-end state 3: New Game's opening plays a scene
 * in that level too (Berri's room, state 0), and that is the game's (user
 * 2026-11-09: the timer stopped there; the scene byte reads 2, not 1, while a
 * scene is being skipped, so "no scene playing" was not enough). */
static const char *not_counted(void)
{
    const int scene = MEM8(CUTSCENE) == 1;

    if (s_cutscenes < 0) {
        const char *v = settings_get("speedrun_cutscenes");
        InterlockedExchange(&s_cutscenes, !(v && v[0] == '0'));
    }
    if (MEM8(MULTI))
        return "multiplayer";
    if (MEM32(LEVEL) == 0x1Du && MEM32(FE_STATE) == 3u)
        return "the main menu";
    if (conker_PubWalkMode())           /* to-do 296: the Pub Menu's walk is the menu */
        return "the main menu";
    if (scene && !s_cutscenes)
        return "a cutscene (Time cutscenes off)";
    if (photo_frozen())
        return "photo mode / pause";
    return NULL;
}

/* To-do 507: the main menu was up since the last counted frame in a level. The first part change after it is a
 * game loaded (another slot, a Chapters-list save, New Game), seen on the first counted frame after the menu's pick,
 * before the game's start (speedrun_game_start): no split and no best from it, and a run from a new game records no
 * bests from there unless it is picked up where it was (no change). s_menu_seen is declared at the top.
 * s_seen_c / s_seen_p: the part the game stood at before the menu, counted or not: a checkpoint passed while the timer
 * stood still (Time cutscenes off, in a scene), then a quit and Continue, is the run's own part done, a split as any
 * other (it was taken for a game loaded; 2026-12-22). */

void speedrun_frame(void)
{
    static const char *last_why = "";
    const char *why;
    double t = now_ms(), dt;
    int c, p;

    if (!s_running)
        return;
    lock();
    dt = t - s_last;
    s_last = t;
    if ((MEM32(LEVEL) == 0x1Du && MEM32(FE_STATE) == 3u) || conker_PubWalkMode())
        s_menu_seen = 1;
    else if (!s_menu_seen && MEM32(LEVEL) != 0x1Du) {
        s_seen_c = s_seen_p = 0;
        if (!current_part(&s_seen_c, &s_seen_p))
            s_seen_c = s_seen_p = 0;
    }
    why = not_counted();
    if (why != last_why) {
        fprintf(stderr, "[SPEEDRUN] %s at %.2f s\n", why ? why : "counting",
                s_total / 1000.0);
        last_why = why;
    }
    if (InterlockedExchange(&s_skip, 0) || dt < 0.0 || dt > 1000.0 || why) {
        unlock();
        return;
    }
    s_total += dt;
    s_part += dt;
    livesplit_time(s_total);            /* to-do 506 (ten a second at most) */
    if (!current_part(&c, &p)) {
        c = 0;                          /* a new game before its first checkpoint */
        p = 0;
    }
    if (s_menu_seen && s_chapter >= 0 && (c != s_chapter || p != s_partno) && (c != s_seen_c || p != s_seen_p)) {
        fprintf(stderr, "[SPEEDRUN] a game loaded from the main menu at %s %d: no split%s\n",
                edit_save_chapter_name(c), p + 1, s_fresh ? ", and no personal bests for the rest of this run" : "");
        s_fresh = 0;
        s_chapter = c;
        s_partno = p;
        s_part = 0.0;
        s_menu_seen = 0;
        unlock();
        return;
    }
    if (MEM32(LEVEL) != 0x1Du)
        s_menu_seen = 0;                /* in a level with no jump: the run's own game went on */
    if (c != s_chapter || p != s_partno) {
        if (s_chapter >= 0) {
            fprintf(stderr, "[SPEEDRUN] %s %d done in %.2f s (total %.2f s)\n",
                    edit_save_chapter_name(s_chapter), s_partno + 1,
                    s_part / 1000.0, s_total / 1000.0);
            livesplit_split(s_total);   /* to-do 506 */
            if (s_fresh && s_chapter < ES_CHAPTERS && s_partno < BEST_PARTS && s_part > 0.0) {   /* to-do 507 */
                double *b;
                if (!s_best_loaded)
                    bests_load();
                b = &s_best[s_cutscenes ? 1 : 0][s_chapter][s_partno];
                s_split_kind = *b > 0.0 ? (s_part < *b ? 3 : 1) : 2;
                s_split_delta = *b > 0.0 ? s_part - *b : 0.0;
                s_split_at = t;
                if (*b <= 0.0 || s_part < *b) {
                    fprintf(stderr, "[SPEEDRUN] %s %d: a new best, %.2f s (was %.2f s)\n",
                            edit_save_chapter_name(s_chapter), s_partno + 1, s_part / 1000.0, *b / 1000.0);
                    *b = s_part;
                    bests_save();
                }
            }
        }
        s_chapter = c;
        s_partno = p;
        s_part = 0.0;
    }
    unlock();
}

int conker_SpeedrunBest(double *best_ms, double *split_delta_ms, int *split_kind)
{
    int known = 0;
    lock();
    *best_ms = 0.0;
    *split_delta_ms = s_split_delta;
    *split_kind = s_split_kind && now_ms() - s_split_at < 5000.0 ? s_split_kind : 0;
    if (s_fresh && s_running && s_chapter >= 0 && s_chapter < ES_CHAPTERS && s_partno >= 0 && s_partno < BEST_PARTS) {
        if (!s_best_loaded)
            bests_load();
        *best_ms = s_best[s_cutscenes ? 1 : 0][s_chapter][s_partno];
        known = *best_ms > 0.0;
    }
    unlock();
    return known;
}

int conker_Speedrun(double *total_ms, double *part_ms, int *chapter, int *part)
{
    lock();
    *total_ms = s_total;
    *part_ms = s_part;
    *chapter = s_chapter;
    *part = s_partno;
    unlock();
    return s_running != 0;
}
