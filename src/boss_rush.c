/*
 * The boss rush (to-do 243; docs/research/r5-big-cheats-checks.md "Second
 * round", docs/menus-1.0.0.md): the eight bosses back to back, each in its own
 * level, started from the Boss Rush board of Menu Layout Updated (to-do 322).
 * See boss_rush.h.
 *
 * How (the research's facts, r5 "Second round"):
 *  - each fight starts with the warp's own code (conker_WarpToCheckpointQuiet ->
 *    warp_frame: the player's options read first, to-do 327; the progress wiped,
 *    then debug_start_checkpoint 0x0009EEE0: the progress before the checkpoint,
 *    the save slot [0x0084B118] cleared, so nothing is ever saved);
 *  - the warp leaves out our warp spot (it held him in the air above the fight
 *    and let him fall: 3 energy at the bull); instead the Grim Reaper's hand
 *    lowers him onto the fight's spot, the game's own respawn scene (HAND_*
 *    below), started by us at the level start's end (or after a scene that
 *    opens the level), never skipped; never through the game's own respawn
 *    path (its "died" flag [0x007FCB47] up while a level's tasks start makes
 *    them start as after a death: the War boss skipped its opening); the
 *    scene's start keeps the "skipped" flag of the scene before it (SKIPPED,
 *    to-do 331: the Poo's song);
 *  - the win = the checkpoint's own progress bit [[0x0084B290] + cp / 8] bit
 *    cp & 7 turning on (0 at all eight starts; Heinrich also
 *    EndGameCutscene's, 199);
 *  - Conker's energy char+0x3AE (u16, full 6) is written after the load and
 *    while the opening scene plays (it stays through the scene and its skip);
 *    the first boss gets full energy, every next one what he had at the win;
 *  - a death (player_died 0x002CCD90, or a reload without the win bit) ends the
 *    rush: the game's death is left out, the pause menu's Quit 0x001F73C0 takes
 *    him back to the main menu and the start page opens there saying so;
 *  - Cutscenes off (settings.ini boss_rush_cutscenes = 0, the default): every
 *    scene during the rush is skipped by the game's own skip (can_skip says yes)
 *    and the next boss's warp is asked as soon as the bit turns on; on: the scenes
 *    play (skippable) and the warp waits until the win scene is over.
 * Everything runs on the game thread (boss_rush_frame, from cheats_frame); the
 * page (overlay thread) and the console only ask.
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <windows.h>    /* native Linux: src/compat/posix's (LONG, SRW locks, GetLocalTime) */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "settings.h"
#include "options.h"
#include "game_page.h"
#include "ui_text.h"
#include "warp.h"
#include "debug_tools.h"
#include "boss_rush.h"
#include "challenge.h"            /* chocolates_hide (to-do 508) */

#define LEVEL        0x007FA1F8u    /* the level, 0x1D = the main menu's */
#define LEVEL_ASKED  0x007FA1F4u    /* the level a load is for */
#define FE_STATE     0x00776574u    /* the front end: 3 = the boards */
#define CHARS        0x0084A5F8u    /* -> character 0, the player */
#define C_ENERGY     0x3AEu         /* u16, full = 6 (the console's set energy) */
#define PROGRESS     0x0084B290u    /* -> the live progress bits */
#define SCENE_RUN    0x0076F0E0u    /* 1 while a scene plays (slot 0) */
#define STAT_LIVES   (0x008761F0u + 8u)
#define FULL_ENERGY  6

extern void sub_001F73C0(void);     /* the pause menu's Quit: the main menu loads */
extern void sub_0004EC10(void);     /* cutscene_start(level, scene, slot, 0, 0) */
extern void sub_002F50C0(void);     /* char_remove(char, 0, 1), cdecl: the scripts' DESTROY */
#define CHAR_SIZE    0x6D0u         /* the character records from [CHARS] */
#define CHAR_RECS    0x0084A1ACu    /* -> the spawn records, 0x54 each (index: the u8 at char +0x253, 0xFE / 0xFF none) */
void conker_PlayCue(int cue);       /* recomp_manual.c: next frame */

/* The Grim Reaper's hand (the user 2026-12-02: "at the start of each fight, you are placed in the level by the
 * same grim reaper hand that drops you when respawning"): the game's own respawn scene, level 0x25 (the
 * singleplayer package, loaded in every story level) scene 1, which the level start plays after a death
 * (0x002CE3B0: the anchor below from the checkpoint's respawn spawn, the level put at 0x25 for the call). Its
 * keys are moved onto the anchor (0x00054120 inside cutscene_start), so the hand lowers Conker onto it. */
#define HAND_LEVEL   0x25u
#define HAND_SCENE   1u
#define HAND_X       0x0076E87Cu    /* s16 x, y, z */
#define HAND_ANGLE   0x0076E878u    /* f32 degrees: a spawn's yaw byte x 1.40625 + 90 */
#define HAND_SET     0x0076E868u    /* 1 = the anchor is set */
/* 1 = the last scene was skipped: set by skip_now 0x0004FDC0, cleared by every scene start
 * (cutscene_start -> 0x0004E9E0); only the level scripts read it (ASK cutscene <n> #4,
 * 0x00366210; 0x001FE930). The Poo's script restarts his song after a skipped opening only
 * while it is 1 (to-do 331). */
#define SKIPPED      0x007655E8u

static const struct {
    int cp;                         /* the fight's checkpoint (warp cp) */
    const char *name;               /* the user's name (log only) */
    int16_t x, y, z;                /* where the hand puts him down (on the floor) */
    float angle;                    /* the anchor's angle (HAND_ANGLE) */
    int16_t also;                   /* another progress bit that also counts as the win, 0 none */
    uint8_t here;                   /* 1: after a scene that opens the level, the hand puts him
                                       down where the scene left him (the fight's own start) */
    uint8_t nohand;                 /* 1: no hand: the fight goes on from the one before, he starts
                                       where the warp and its opening scene leave him */
    const char *gone;               /* characters of this type are removed at the arrival, NULL none */
} s_boss[BOSS_RUSH_BOSSES] = {
    /* By the prune juice trough (the user 2026-12-02: the paddock's middle "makes it so you can get attacked
     * almost instantly"; their `pos` there), facing the paddock's middle. */
    { 133, "Bugger Lugs", 1283, 133, -1547, 320.0f, 0, 0, 0 },
    { 65, "Haybot phase 1", -310, 0, -250, 168.75f, 0, 0, 0 },      /* the checkpoint's spawn 0 */
    /* No hand (to-do 337, the user 2026-12-03: "Remove skeleton hand from part 2 of hayboss fight since its a
     * continuation of the previous fight"). */
    { 67, "Haybot phase 2", 366, 29, -116, 289.7f, 0, 1, 1 },       /* spawn 0 (its own respawn spot) */
    { 123, "the Great Mighty Poo", -1128, 347, 910, 0.0f, 0, 0, 0 }, /* where the warp spot put him */
    /* The warp spot, on the floor (in the arena; its opening scenes leave him at the room's entrance,
     * -1341 190 1349, and the warp spot took him on to here: the fight the user played). */
    /* No Clang (to-do 338, the user 2026-12-03: "At the start of the big big guy fight, there is a clank goblin.
     * Remove him, he damages you as you spawn."). */
    { 135, "the Big Big Guy", -11, 510, -1742, 0.0f, 0, 0, 0, "Clang" },
    { 114, "Buga the Knut", 815, -34, -2960, 22.5f, 0, 1, 0 },      /* spawn 0 (its own respawn spot) */
    /* On the walkway at the arena's edge, facing the arena (to-do 339, the user 2026-12-03: "change the warboss
     * spawn point to 3792 1167 -10 ... At its current spot you get attacked right away"; was the warp spot,
     * 121 992 -35, in the arena, where the mech attacked at once and its opening scenes never came). Walking
     * in (to about x 1000) starts the opening scenes 7-9 itself, then the fight (war_walk2, 2026-12-03). */
    { 162, "Reagan and Poppet", 3792, 1167, -10, 270.0f, 0, 0, 0 },
    /* The user 2026-12-02: "Add Heinrich the alien as the final boss. He is a boss so he should be included..".
     * Fight The Alien, End Arena (0x40), spawn 1 (its own respawn spot). Beating him goes into the ending: his
     * checkpoint's bit or EndGameCutscene's (199), whichever comes (VERIFY on a real win: his energy at 0 does
     * nothing, he is thrown out of the airlock). */
    { 182, "Heinrich the alien", 1134, 247, -51, 275.6f, 199, 1, 0 },
};

enum { BR_OFF, BR_ASK, BR_WARP, BR_ARRIVED, BR_FIGHT, BR_WON, BR_QUIT, BR_MENU };
static const char *const s_step[] = { "off", "asking the warp", "warp asked (loading)",
                                      "arrived (opening)", "fight", "won", "going back",
                                      "back on the menu" };
enum { RES_NONE, RES_DIED, RES_DONE, RES_STOPPED };

static volatile LONG s_ask_from;    /* a rush asked from boss n (1-8), 0 none */
static volatile LONG s_stop_ask;
static volatile LONG s_state;       /* BR_* */
static volatile LONG s_boss_i;      /* the boss being fought, 0-6 */
static volatile LONG s_carry = FULL_ENERGY;
static int s_first, s_cuts, s_tries, s_frames, s_level, s_quit_called;
static volatile LONG s_result;
static ULONGLONG s_t, s_quiet, s_status_t, s_fight_t;
/* The level loads (boss_rush_level_loaded): a load runs whole inside one game
 * frame (0x002AADC0, the loading screen's steps drawn in it), so between two of
 * our frames; its count tells a warp's or a reload's load from none. */
static unsigned s_loads, s_loads_mark, s_last_loaded = 0xFFFFFFFFu;

static volatile LONG s_page_result; /* what the page says above its rows (RES_*) */
static volatile LONG s_page_boss;   /* ... at which boss */
static volatile LONG s_page_fresh;
static volatile LONG s_page_ms;     /* a finished rush's time (RES_DONE), -1 none */
static volatile LONG s_page_rank;   /* ... its place on its leaderboard, 0 not on it */
static volatile LONG s_page_diff;   /* ... its difficulty */

/* ---- difficulties (to-do 340, the user 2026-12-03) ---------------------------------
 * "These effect the chocolate spawns around the map ... Easy has the normal chocolate respawn
 * rates (if chocolates do not normally respawn make them respawn at the games normal respawn
 * rate), medium makes it so the chocolates do not respawn, hard removes all chocolate spawns
 * around map, and One-Shot makes so if you get hit once you die and the run ends" (One Shot:
 * no chocolate either, the user's answer). A chocolate is a level object (0x150 bytes from
 * [OBJS], [OBJ_COUNT] of them) whose behaviour (+0x88) is CHOC_FN (0x000707F0): picked up (a
 * character within 80 who takes the health), +0x8C's high 16 bits = seconds until it comes
 * back (0 = never: +0xC2 = 1), counted down in +0xE0 (ticks), hidden meanwhile (+0x9F 0x20,
 * +0xC4 | 4). The boss arenas' chocolates come back after 30 s (0x001E0000) or never (the
 * Poo's nine, one of Haybot 1's); conker-notes 2026-12-03 "chocolate". Applied at each
 * arrival (chocs_apply). One Shot: Conker's energy is 1 the whole rush (any hit kills him;
 * a death ends the rush). */
#define OBJS        0x008471B8u     /* -> the level's objects */
#define OBJ_COUNT   0x0076FD10u
#define OBJ_SIZE    0x150u
#define CHOC_FN     0x000707F0u     /* the chocolate's behaviour */
#define CHOC_BACK   0x001E0000u     /* "the game's normal respawn rate": 30 s */
#define TICKS       0x007FA20Cu     /* the game's ticks this frame */
#define TICKS_PER_S 0x007F9F5Cu     /* f32 */
enum { DIFF_EASY, DIFF_MEDIUM, DIFF_HARD, DIFF_ONESHOT, DIFF_N };
static const char *const s_diff_key[DIFF_N] = { "easy", "medium", "hard", "oneshot" };
static const char *const s_diff_name[DIFF_N] = { N_("Easy"), N_("Medium"), N_("Hard"),
                                                 N_("One Shot") };
static int s_diff;                  /* the rush's (latched at its start) */

/* ---- the timer and the leaderboard (to-dos 341, 342) -------------------------------
 * The user 2026-12-03: "Add a timer at the bottom right corner that tracks your time and adds it
 * to a leaderboard at the end ... This timer does not count during cutscenes if active"; their
 * answers: full clears only (all eight from boss 1), one list per difficulty. The time is the
 * game's own (its ticks this frame / ticks a second) in the fights only: not in loads, scenes
 * (the hand too), the pause menu (no ticks) or between fights. The board: the top 10 a
 * difficulty in boss_rush_times.txt in the save folder, a line each: difficulty, ms, date,
 * cutscenes 0/1, the name (the rest of the line). */
#define BOARD_N     10
#define NAME_MAX    12
typedef struct {
    LONG ms;
    int  cuts;
    char date[11];
    char name[NAME_MAX + 1];
} BoardLine;
static BoardLine s_board[DIFF_N][BOARD_N];
static int s_board_n[DIFF_N];
static SRWLOCK s_board_lock = SRWLOCK_INIT;
static double s_time_s;             /* the run's time so far (game thread) */
static volatile LONG s_time_ms;     /* the same for the HUD (any thread) */
static volatile LONG s_time_on;     /* the HUD shows it */

static int open_page(int result, int boss);

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static int log_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_BOSSRUSH_LOG");
        on = e && *e && *e != '0';
    }
    return on;
}

/* RECOMP_BOSSRUSH_FROM=<n>: a rush asked without a number starts at boss n. */
static int env_from(void)
{
    const char *e = getenv("RECOMP_BOSSRUSH_FROM");
    const int n = e ? atoi(e) : 0;
    return n >= 1 && n <= BOSS_RUSH_BOSSES ? n : 1;
}

static int cutscenes_on(void)
{
    const char *v = settings_get("boss_rush_cutscenes");
    return v && *v == '1';
}

static int diff_setting(void)
{
    const char *v = settings_get("boss_rush_difficulty");
    for (int d = 0; v && d < DIFF_N; d++)
        if (!strcmp(v, s_diff_key[d]))
            return d;
    return DIFF_EASY;
}

/* The fight's chocolates as the rush's difficulty wants them (to-do 340): Easy gives those that
 * never come back the normal 30 s, Medium makes none come back, Hard and One Shot put every one
 * into the game's own "picked up, coming back" state with a countdown that never ends (hidden,
 * no health from it). Once at each arrival, after the load made the level's objects. */
static void chocs_apply(void)
{
    const uint32_t objs = MEM32(OBJS);
    const int n = (int)MEM32(OBJ_COUNT);
    int seen = 0, changed = 0;

    if (!va_ok(objs) || n <= 0 || n > 4096)
        return;
    if (s_diff >= DIFF_HARD)            /* shared with the story's No Chocolate (challenge.c) */
        changed = chocolates_hide(&seen);
    for (int i = 0; s_diff < DIFF_HARD && i < n; i++) {
        const uint32_t o = objs + (uint32_t)i * OBJ_SIZE;
        if (MEM32(o + 0x88u) != CHOC_FN)
            continue;
        seen++;
        if (s_diff == DIFF_EASY && !(MEM32(o + 0x8Cu) >> 16)) {
            MEM32(o + 0x8Cu) = CHOC_BACK | (MEM32(o + 0x8Cu) & 0xFFFFu);
            changed++;
        } else if (s_diff == DIFF_MEDIUM && MEM32(o + 0x8Cu)) {
            MEM32(o + 0x8Cu) = 0;
            changed++;
        }
    }
    fprintf(stderr, "[BOSSRUSH] boss %d/%d: %d chocolate(s), %d changed for %s\n", (int)s_boss_i + 1,
            BOSS_RUSH_BOSSES, seen, changed, s_diff_key[s_diff]);
}

/* m:ss.cc (h:mm:ss.cc from an hour). */
static void time_text(LONG ms, char *buf, size_t n)
{
    const LONG cs = ms / 10, s = cs / 100, m = s / 60;
    if (m >= 60)
        snprintf(buf, n, "%ld:%02ld:%02ld.%02ld", (long)(m / 60), (long)(m % 60), (long)(s % 60),
                 (long)(cs % 100));
    else
        snprintf(buf, n, "%ld:%02ld.%02ld", (long)m, (long)(s % 60), (long)(cs % 100));
}

static void board_path(char *buf, size_t n)
{
    snprintf(buf, n, "%s\\boss_rush_times.txt", settings_save_dir());
}

/* boss_rush_times.txt into s_board (any thread; under the lock). */
static void board_load_locked(void)
{
    char path[MAX_PATH], line[256];
    FILE *f;

    memset(s_board_n, 0, sizeof s_board_n);
    board_path(path, sizeof path);
    if (fopen_s(&f, path, "r") || !f)
        return;
    while (fgets(line, sizeof line, f)) {
        char key[16] = "", date[16] = "", *name;
        long ms = 0;
        int cuts = 0, used = 0, d;
        if (sscanf_s(line, "%15s %ld %15s %d %n", key, (unsigned)sizeof key, &ms, date,
                     (unsigned)sizeof date, &cuts, &used) < 4 || ms <= 0)
            continue;
        for (d = 0; d < DIFF_N && strcmp(key, s_diff_key[d]); d++)
            ;
        if (d == DIFF_N || s_board_n[d] >= BOARD_N)
            continue;
        name = line + used;
        name[strcspn(name, "\r\n")] = 0;
        BoardLine *b = &s_board[d][s_board_n[d]++];
        b->ms = ms;
        b->cuts = cuts;
        strncpy_s(b->date, sizeof b->date, date, _TRUNCATE);
        strncpy_s(b->name, sizeof b->name, name, _TRUNCATE);
    }
    fclose(f);
}

static void board_save_locked(void)
{
    char path[MAX_PATH];
    FILE *f;

    board_path(path, sizeof path);
    if (fopen_s(&f, path, "w") || !f) {
        fprintf(stderr, "[BOSSRUSH] the leaderboard: %s can't be written\n", path);
        return;
    }
    for (int d = 0; d < DIFF_N; d++)
        for (int i = 0; i < s_board_n[d]; i++)
            fprintf(f, "%s %ld %s %d %s\n", s_diff_key[d], (long)s_board[d][i].ms,
                    s_board[d][i].date, s_board[d][i].cuts, s_board[d][i].name);
    fclose(f);
}

/* A full clear's time onto its difficulty's list: its place (1-10), 0 when it isn't on it. */
static int board_add(int d, LONG ms, int cuts)
{
    const char *nm = settings_get("boss_rush_name");
    SYSTEMTIME st;
    int at;

    GetLocalTime(&st);
    AcquireSRWLockExclusive(&s_board_lock);
    board_load_locked();
    for (at = 0; at < s_board_n[d] && s_board[d][at].ms <= ms; at++)
        ;
    if (at < BOARD_N) {
        const int last = s_board_n[d] < BOARD_N ? s_board_n[d] : BOARD_N - 1;
        memmove(&s_board[d][at + 1], &s_board[d][at], (size_t)(last - at) * sizeof s_board[d][0]);
        if (s_board_n[d] < BOARD_N)
            s_board_n[d]++;
        BoardLine *b = &s_board[d][at];
        b->ms = ms;
        b->cuts = cuts;
        snprintf(b->date, sizeof b->date, "%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
        strncpy_s(b->name, sizeof b->name, nm && *nm ? nm : "Conker", _TRUNCATE);
        board_save_locked();
    }
    ReleaseSRWLockExclusive(&s_board_lock);
    return at < BOARD_N ? at + 1 : 0;
}

/* The HUD's: minutes and seconds only (the user 2026-12-03, watching a run: "that timer is way too
 * spastic ... Can we remove the sub-second part of the timer so its just minutes and seconds? The
 * score bored can include the full time"); h:mm:ss from an hour. */
int boss_rush_timer_text(char *buf, size_t n)
{
    LONG s, m;

    if (!s_time_on)
        return 0;
    s = s_time_ms / 1000;
    m = s / 60;
    if (m >= 60)
        snprintf(buf, n, "%ld:%02ld:%02ld", (long)(m / 60), (long)(m % 60), (long)(s % 60));
    else
        snprintf(buf, n, "%ld:%02ld", (long)m, (long)(s % 60));
    return 1;
}

void boss_rush_level_loaded(uint32_t level)
{
    s_loads++;
    s_last_loaded = level;
}

/* A load since the mark. */
static int loaded_since_mark(void)
{
    return s_loads != s_loads_mark;
}

static uint32_t player(void)
{
    const uint32_t c = MEM32(CHARS);
    return va_ok(c) && MEM32(LEVEL) != 0x1Du ? c : 0u;
}

static int energy(void)
{
    const uint32_t c = player();
    return c ? (int)MEM16(c + C_ENERGY) : -1;
}

static int bit_on(int cp)
{
    const uint32_t b = MEM32(PROGRESS);
    return va_ok(b) && (MEM8(b + (uint32_t)cp / 8u) >> (cp & 7)) & 1;
}

/* The boss being fought is beaten: its checkpoint's bit (or the other bit that counts). */
static int won_now(void)
{
    const int i = (int)s_boss_i;
    return bit_on(s_boss[i].cp) || (s_boss[i].also && bit_on(s_boss[i].also));
}

static int scene_on(void)
{
    return MEM8(SCENE_RUN) == 1;
}

static void status(const char *what)
{
    const int i = (int)s_boss_i;
    fprintf(stderr, "[BOSSRUSH] boss %d/%d %s (cp %d): %s; step %s, energy %d (carried %ld), "
            "bit %d, lives %d, level 0x%02X\n", i + 1, BOSS_RUSH_BOSSES, s_boss[i].name,
            s_boss[i].cp, what, s_step[s_state], energy(), (long)s_carry, bit_on(s_boss[i].cp),
            (int)(int8_t)MEM8(STAT_LIVES), MEM32(LEVEL));
}

/* ---- the Grim Reaper's hand ------------------------------------------------------ */

enum { HAND_NONE, HAND_WANTED, HAND_PLAYING, HAND_OVER };
static volatile LONG s_hand;
static int s_hand_seen;             /* its scene seen running */
static ULONGLONG s_hand_t;

/* The scene's anchor on the boss's spot (RECOMP_BOSSRUSH_HAND: x:y:z:angle for every
 * boss, tests), and the step: the hand plays. */
static void hand_anchor(const char *when, int here)
{
    const int i = (int)s_boss_i;
    const char *e = getenv("RECOMP_BOSSRUSH_HAND");
    const uint32_t c = player();
    int x = s_boss[i].x, y = s_boss[i].y, z = s_boss[i].z;
    float angle = s_boss[i].angle;

    if (here && c) {                    /* where the level's opening scene left him, facing so */
        x = (int)MEMF(c + 0x78u);
        y = (int)MEMF(c + 0x7Cu);
        z = (int)MEMF(c + 0x80u);
        angle = MEMF(c + 0x114u);
    }
    if (e && sscanf(e, "%d:%d:%d:%f", &x, &y, &z, &angle) != 4) {
        x = s_boss[i].x; y = s_boss[i].y; z = s_boss[i].z;
        angle = s_boss[i].angle;
    }
    MEM16(HAND_X) = (uint16_t)(int16_t)x;
    MEM16(HAND_X + 2u) = (uint16_t)(int16_t)y;
    MEM16(HAND_X + 4u) = (uint16_t)(int16_t)z;
    MEMF(HAND_ANGLE) = angle;
    MEM8(HAND_SET) = 1;
    s_hand_seen = 0;
    s_hand_t = GetTickCount64();
    InterlockedExchange(&s_hand, HAND_PLAYING);
    fprintf(stderr, "[BOSSRUSH] boss %d/%d %s: the Grim Reaper's hand (%s) at %d %d %d, angle %.1f%s\n",
            i + 1, BOSS_RUSH_BOSSES, s_boss[i].name, when, x, y, z, (double)angle,
            e ? " (RECOMP_BOSSRUSH_HAND)" : "");
}

/* cutscene_start(HAND_LEVEL, HAND_SCENE, slot 0) ourselves, as 0x002CE3B0 does it (the
 * level put at 0x25 for the call; 0x007655EA before, 0x007655E9 after, as there), for
 * every fight. The scene start clears the "skipped" flag (SKIPPED), so it is put back
 * after: the level's scripts see the opening scene skipped (Cutscenes off) as without the
 * hand. Without that the Poo's script, which waits through the hand, found it 0 and never
 * restarted his song: no music, no singing, a soft-lock (to-do 331). */
static void hand_start(const char *when, int here)
{
    const uint8_t skipped = MEM8(SKIPPED);
    const uint32_t lv = MEM32(LEVEL);
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp;

    hand_anchor(when, here);
    MEM32(LEVEL) = HAND_LEVEL;
    MEM8(0x007655EAu) = 1;
    g_esp -= 20;
    MEM32(g_esp) = HAND_LEVEL;
    MEM32(g_esp + 4u) = HAND_SCENE;
    MEM32(g_esp + 8u) = 0;              /* slot 0 */
    MEM32(g_esp + 12u) = 0;
    MEM32(g_esp + 16u) = 0;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address, popped by the callee */
    sub_0004EC10();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp;
    MEM32(LEVEL) = lv;
    MEM8(0x007655E9u) = 1;
    MEM8(SKIPPED) = skipped;
}

/* The level start's last steps (its call of 0x0012B1D0): the hand, unless a scene
 * opened the level (the level's tasks start it in the level start: then after it,
 * BR_ARRIVED). Not the game's own respawn path (the "died" flag [0x007FCB47] and the
 * respawn checkpoint before the load, as adf538a7 did for six of the bosses): the flag
 * is up while the level's tasks start, so they start as after a death (the War boss's
 * skipped its opening); one hand path for all eight. */
void boss_rush_level_started(void)
{
    if (s_state != BR_WARP || s_hand != HAND_WANTED || (int)MEM32(LEVEL) != s_level)
        return;
    if (scene_on()) {
        fprintf(stderr, "[BOSSRUSH] boss %d/%d: a scene opens the level; the hand after it\n",
                (int)s_boss_i + 1, BOSS_RUSH_BOSSES);
        return;
    }
    hand_start("the level start", 0);
}

static void go_ask(ULONGLONG now)
{
    const char *e = getenv("RECOMP_BOSSRUSH_HAND");

    s_tries = 0;
    s_t = now;
    InterlockedExchange(&s_hand, (e && !strcmp(e, "off")) || s_boss[s_boss_i].nohand   /* tests: no hand */
                                 ? HAND_NONE : HAND_WANTED);
    InterlockedExchange(&s_state, BR_ASK);
}

/* The rush is over (died, all done, stopped): back to the main menu. */
static void end_rush(int res, const char *why, ULONGLONG now)
{
    const LONG ms = (LONG)(s_time_s * 1000.0 + 0.5);

    InterlockedExchange(&s_result, res);
    s_quit_called = 0;
    s_t = now;
    InterlockedExchange(&s_state, BR_QUIT);
    InterlockedExchange(&s_time_on, 0);
    InterlockedExchange(&s_page_ms, res == RES_DONE ? ms : -1);
    InterlockedExchange(&s_page_diff, s_diff);
    InterlockedExchange(&s_page_rank, 0);
    status(why);
    if (res == RES_DONE) {
        char t[24];
        time_text(ms, t, sizeof t);
        if (s_first == 1)                   /* full clears only (the user's answer) */
            InterlockedExchange(&s_page_rank, board_add(s_diff, ms, s_cuts));
        fprintf(stderr, "[BOSSRUSH] the time: %s (%s%s), leaderboard place %ld\n", t, s_diff_key[s_diff],
                s_first == 1 ? "" : ", not a full clear: not on the board", (long)s_page_rank);
    }
}

/* Stopped with no message (the pause menu's Quit, a failure). */
static void rush_off(const char *why)
{
    status(why);
    InterlockedExchange(&s_hand, HAND_NONE);
    InterlockedExchange(&s_time_on, 0);
    InterlockedExchange(&s_state, BR_OFF);
}

static void next_boss(ULONGLONG now)
{
    if (s_boss_i + 1 >= BOSS_RUSH_BOSSES) {
        /* The achievement's event (docs/achievements.md): a rush from boss 1 won here. */
        end_rush(RES_DONE, s_first == 1 ? "finished: all eight bosses beaten (from boss 1)"
                                        : "finished: the last boss beaten (a rush started later)",
                 now);
        return;
    }
    InterlockedIncrement(&s_boss_i);
    go_ask(now);
    status("hand-over: the next boss");
}

static void begin(int from, ULONGLONG now)
{
    s_first = from;
    s_cuts = cutscenes_on();
    s_diff = diff_setting();
    s_time_s = 0.0;
    InterlockedExchange(&s_time_ms, 0);
    InterlockedExchange(&s_time_on, 0);
    InterlockedExchange(&s_boss_i, from - 1);
    InterlockedExchange(&s_carry, s_diff == DIFF_ONESHOT ? 1 : FULL_ENERGY);
    InterlockedExchange(&s_result, RES_NONE);
    go_ask(now);
    fprintf(stderr, "[BOSSRUSH] start at boss %d (%s), cutscenes %s, %s, energy %ld\n", from,
            s_boss[from - 1].name, s_cuts ? "on (played, skippable)" : "off (skipped)",
            s_diff_key[s_diff], (long)s_carry);
}

static int s_fight_e = FULL_ENERGY;     /* his energy in the fight's last frame before a load */
static ULONGLONG s_grace_t;             /* a load came without the bit: since then */

static void won(ULONGLONG now, const char *how)
{
    const int cp = s_boss[s_boss_i].cp;
    const int e = s_fight_e < 1 ? 1 : s_fight_e;

    InterlockedExchange(&s_carry, e);
    s_loads_mark = s_loads;
    s_t = s_quiet = now;
    s_grace_t = 0;
    InterlockedExchange(&s_state, BR_WON);
    fprintf(stderr, "[BOSSRUSH] boss %d/%d %s beaten after %.1f s (%s): bit %d %s, energy %d "
            "carried\n", (int)s_boss_i + 1, BOSS_RUSH_BOSSES, s_boss[s_boss_i].name,
            (double)(now - s_fight_t) / 1000.0, how, cp, bit_on(cp) ? "on" : "off", e);
}

/* While he is in the fight's level (opening or fight): the win, a load that
 * isn't ours, the main menu. 1 = the step changed. */
static int fight_watch(ULONGLONG now)
{
    if (!loaded_since_mark() && !conker_LevelLoading() && energy() >= 0)
        s_fight_e = energy();
    if (won_now()) {
        won(now, s_grace_t ? "the bit after a load" : "the bit");
        return 1;
    }
    if (loaded_since_mark() || conker_LevelLoading()) {
        if (s_last_loaded == 0x1Du || MEM32(LEVEL) == 0x1Du
            || (conker_LevelLoading() && MEM32(LEVEL_ASKED) == 0x1Du)) {
            rush_off("stopped: the pause menu's Quit (nothing saved)");
            return 1;
        }
        if (conker_LevelLoading())
            return 0;                   /* (its end shows here next) */
        /* A load in the fight that isn't the menu's. A death doesn't load (player_died
         * is left out, a scripted kill respawns in place); a win's end scene may
         * (on to the next part) and its bit may come with the next part's start:
         * 3 s for the bit, then the same level again = a reload (a death), another
         * level = the fight was left the way its win leaves it. */
        if (!s_grace_t) {
            s_grace_t = now;
            status("a level load in the fight: waiting for the bit");
            return 0;
        }
        if (now - s_grace_t < 3000u)
            return 0;
        s_grace_t = 0;
        if ((int)MEM32(LEVEL) == s_level) {
            end_rush(RES_DIED, "the fight's level loaded again without the bit: counted as a "
                     "death", now);
        } else {
            won(now, "the fight's level left without the bit (VERIFY)");
        }
        return 1;
    }
    return 0;
}

/* RECOMP_BOSSRUSH_LOG: every change of his energy (and the scene byte) in a fight's
 * first 20 s, with the time since arrival. */
static void energy_log(ULONGLONG now)
{
    static int last_e = -2, last_s = -1;
    const int e = energy(), sc = MEM8(SCENE_RUN);

    if (!log_on() || now - s_fight_t > 20000u)
        return;
    if (e != last_e || sc != last_s)
        fprintf(stderr, "[BOSSRUSH]   +%.2f s: energy %d, scene byte %d\n",
                (double)(now - s_fight_t) / 1000.0, e, sc);
    last_e = e;
    last_s = sc;
}

/* The pause menu's Quit, as the cutscene viewer calls it (a return address pushed,
 * popped by the callee; the registers kept). */
static void quit_to_menu(void)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp;

    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_001F73C0();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp;
}

/* To-do 338: the boss's `gone` characters (the Big Big Guy's Clang) removed at the arrival as a
 * level script's DESTROY does it (0x00360B50: the spawn record's +0xA = 1, so it isn't spawned
 * again; char_remove 0x002F50C0(char, 0, 1)). From boss_rush_frame_start, at the frame's start
 * before world_update (as Bat mode's swap: never after the draw queued its model). Once the scene
 * that opened the level is over (the hand may play: there is no Clang in it), for 3 s, so one put
 * there a moment later goes too; never later in the fight. */
static int s_gone_done;
static ULONGLONG s_gone_t;

static void gone_remove(uint32_t c)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp;
    const uint32_t recs = MEM32(CHAR_RECS);

    /* His own record's number (char_free 0x002F50C0 reads the same byte). Until 1.1.1 this was char +0x60, his place in
     * the character array: another character's record was marked "don't spawn again". */
    const uint32_t rec = MEM8(c + 0x253u);

    if (va_ok(recs) && rec < 0xFEu) {
        MEM8(recs + rec * 0x54u + 0xAu) = 1;
        fprintf(stderr, "[BOSSRUSH] spawn record %u marked as gone (his place in the array: %u)\n", rec,
                MEM16(c + 0x60u));
    }
    g_esp -= 12;
    MEM32(g_esp) = c;
    MEM32(g_esp + 4u) = 0;
    MEM32(g_esp + 8u) = 1;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address, popped by the callee */
    sub_002F50C0();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp;
}

void boss_rush_frame_start(void)
{
    const int i = (int)s_boss_i;
    const ULONGLONG now = GetTickCount64();
    ConkerChar list[40];
    int n;

    if ((s_state != BR_ARRIVED && s_state != BR_FIGHT) || !s_boss[i].gone || s_gone_done
        || conker_LevelLoading() || s_frames < 2 || (scene_on() && s_hand != HAND_PLAYING))
        return;
    if (!s_gone_t)
        s_gone_t = now;
    n = conker_CharsNear(list, 40);
    for (int k = 0; k < n; k++) {
        const uint32_t base = MEM32(CHARS), c = base + (uint32_t)list[k].index * CHAR_SIZE;
        if (_stricmp(list[k].name, s_boss[i].gone) || !va_ok(base) || !MEM8(c + 0x64u))
            continue;
        fprintf(stderr, "[BOSSRUSH] boss %d/%d %s: %s (character %d, %.0f away, energy %d) removed\n",
                i + 1, BOSS_RUSH_BOSSES, s_boss[i].name, list[k].name, list[k].index,
                (double)list[k].dist, list[k].energy);
        gone_remove(c);
    }
    if (now - s_gone_t >= 3000u)
        s_gone_done = 1;
}

void boss_rush_frame(void)
{
    const ULONGLONG now = GetTickCount64();
    const LONG ask = InterlockedExchange(&s_ask_from, 0);
    uint32_t c;

    if (ask > 0 && s_state == BR_OFF)
        begin((int)ask, now);
    if (InterlockedExchange(&s_stop_ask, 0) && s_state != BR_OFF && s_state < BR_QUIT)
        end_rush(RES_STOPPED, "stopped (console): back to the main menu", now);

    switch (s_state) {
    case BR_OFF:
        return;

    case BR_ASK: {
        const int cp = s_boss[s_boss_i].cp;
        const char *no = conker_WarpRefused();
        if (no || conker_LevelLoading()) {
            if (now - s_t > 120000u)
                rush_off("stopped: the warp was refused for 2 minutes");
            return;
        }
        s_level = conker_WarpCheckpoint(cp, NULL, 0);
        s_loads_mark = s_loads;
        conker_WarpToCheckpointQuiet(cp);   /* warp_frame starts it later this frame */
        s_t = now;
        s_tries++;
        InterlockedExchange(&s_state, BR_WARP);
        status("warp asked");
        return;
    }

    case BR_WARP:
        /* The warp's load runs inside a later game frame. */
        if (!loaded_since_mark() || conker_LevelLoading()) {
            if (now - s_t > 30000u) {
                if (s_tries < 3) {
                    s_t = now;
                    InterlockedExchange(&s_state, BR_ASK);
                    status("no load 30 s after the warp: asked again");
                } else {
                    rush_off("stopped: the warp didn't load");
                }
            }
            return;
        }
        if (MEM32(LEVEL) == 0x1Du) {
            rush_off("stopped: the main menu loaded instead");
            return;
        }
        if (!(c = player()))
            return;
        if ((int)MEM32(LEVEL) != s_level)
            status("arrived in another level than the checkpoint's");
        {
            const int was = (int)MEM16(c + C_ENERGY);
            MEM16(c + C_ENERGY) = (uint16_t)s_carry;
            s_frames = 0;
            s_gone_done = 0;
            s_gone_t = 0;
            s_fight_t = now;
            s_fight_e = (int)s_carry;
            s_grace_t = 0;
            s_loads_mark = s_loads;
            InterlockedExchange(&s_state, BR_ARRIVED);
            fprintf(stderr, "[BOSSRUSH] boss %d/%d %s: arrived (level 0x%02X), energy %d -> %ld, "
                    "bit %d at arrival\n", (int)s_boss_i + 1, BOSS_RUSH_BOSSES,
                    s_boss[s_boss_i].name, MEM32(LEVEL), was, (long)s_carry,
                    bit_on(s_boss[s_boss_i].cp));
            chocs_apply();                  /* to-do 340 */
        }
        return;

    case BR_ARRIVED:
        if (fight_watch(now))
            return;
        energy_log(now);
        /* The energy through the opening (the level's own setup, the scenes, the hand). */
        c = player();
        if (c && (s_frames < 10 || scene_on()))
            MEM16(c + C_ENERGY) = (uint16_t)s_carry;
        ++s_frames;
        /* The hand: started at the level start, or after the scene that opened the level. */
        if (s_hand == HAND_WANTED && !scene_on() && !conker_LevelLoading() && s_frames >= 2)
            hand_start(s_boss[s_boss_i].here ? "after the opening scene, where it left him"
                                             : "after the opening scene", s_boss[s_boss_i].here);
        if (s_hand == HAND_PLAYING) {
            if (scene_on()) {
                s_hand_seen = 1;
                return;
            }
            if (!s_hand_seen && now - s_hand_t < 3000u)
                return;
            InterlockedExchange(&s_hand, HAND_OVER);
            status(s_hand_seen ? "the hand put him down" : "the hand's scene never ran");
            if (c) {
                const uint32_t cam = MEM32(0x008470DCu), ctl = va_ok(cam) ? MEM32(cam + 4u) : 0u;
                /* The camera behind him, as after a death (there the respawn spawn's own
                 * camera spot is behind it; ours keep the checkpoint spawn's): the camera's
                 * own swing behind him (0x0003D360, as its centre button starts it: +0x730 = 1,
                 * +0x734 = 3 s of frames; it eases the yaw to his facing - 180). */
                if (va_ok(cam)) {
                    MEM8(cam + 0x730u) = 1;
                    MEM32(cam + 0x734u) = (uint32_t)(int)(3.0f * MEMF(0x007F9F5Cu));  /* f32 frames a s */
                    MEMF(cam + 0x72Cu) = 0.0f;
                }
                fprintf(stderr, "[BOSSRUSH]   at %.0f %.0f %.0f, facing %.1f (+0x170 %d), camera yaw %.1f\n",
                        (double)MEMF(c + 0x78u), (double)MEMF(c + 0x7Cu), (double)MEMF(c + 0x80u),
                        (double)MEMF(c + 0x114u), (int)(int16_t)MEM16(c + 0x170u),
                        va_ok(ctl) ? (double)MEMF(ctl + 0x5Cu) : -999.0);
            }
        }
        if (s_frames >= 10 && !scene_on()) {
            s_status_t = now;
            InterlockedExchange(&s_state, BR_FIGHT);
            InterlockedExchange(&s_time_on, 1);     /* to-do 341: the timer shows from here on */
            status("the fight is on");
        }
        return;

    case BR_FIGHT:
        /* To-do 341: the fight's game time (its ticks), never in a scene or a load. */
        if (!scene_on() && !conker_LevelLoading() && MEMF(TICKS_PER_S) > 1.0f) {
            const int32_t ticks = (int32_t)MEM32(TICKS);
            if (ticks > 0 && ticks < 600)
                s_time_s += (double)ticks / (double)MEMF(TICKS_PER_S);
            InterlockedExchange(&s_time_ms, (LONG)(s_time_s * 1000.0));
        }
        /* To-do 340, One Shot: one piece of health the whole fight (any hit ends the rush). */
        if (s_diff == DIFF_ONESHOT && (c = player()) && MEM16(c + C_ENERGY) > 1u
            && MEM16(c + C_ENERGY) <= FULL_ENERGY)
            MEM16(c + C_ENERGY) = 1;
        if (fight_watch(now))
            return;
        energy_log(now);
        if (log_on() && now - s_status_t >= 2000u) {
            s_status_t = now;
            status("status");
        }
        return;

    case BR_WON:
        if (!s_cuts) {
            next_boss(now);
            return;
        }
        /* Cutscenes on: the win scene plays; its load (on to the next part) or a
         * second with no scene and no load = over. */
        if (conker_LevelLoading()) {
            s_quiet = now;
            return;
        }
        if (loaded_since_mark()) {      /* the next part's level: no scene of it */
            status("the win scene is over (it loaded the next part)");
            next_boss(now);
            return;
        }
        if (scene_on()) {
            s_quiet = now;
            return;
        }
        if (now - s_quiet >= 1000u) {
            status("the win scene is over");
            next_boss(now);
        }
        return;

    case BR_QUIT:
        if (MEM32(LEVEL) == 0x1Du && !conker_LevelLoading()) {
            s_t = now;
            InterlockedExchange(&s_state, BR_MENU);
            return;
        }
        if (conker_LevelLoading()) {
            if (now - s_t > 300000u)
                rush_off("stopped: no way back to the main menu (a load over 5 minutes)");
            return;
        }
        if (!s_quit_called || now - s_t > 5000u) {
            if (s_quit_called >= 3) {
                rush_off("stopped: the Quit to the main menu didn't start");
                return;
            }
            quit_to_menu();
            s_quit_called++;
            s_t = now;
            status("quit to the main menu");
        }
        return;

    case BR_MENU:
        if (MEM32(LEVEL) != 0x1Du || conker_LevelLoading()) {
            s_t = now;
            return;
        }
        if (s_result == RES_STOPPED) {
            rush_off("back on the main menu");
            return;
        }
        if ((MEM32(FE_STATE) == 3u || conker_PubWalk()) && !game_page_up()) {
            rush_off(open_page((int)s_result, s_result == RES_DONE ? s_first : (int)s_boss_i + 1)
                     ? "back on the main menu: the page says so"
                     : "back on the main menu (the page didn't open)");
            return;
        }
        if (now - s_t > 60000u)
            rush_off("back on the main menu (no boards to show the page over)");
        return;
    }
}

int boss_rush_skip_scene(void)
{
    const LONG st = s_state;
    return st >= BR_ASK && st <= BR_WON && !s_cuts && s_hand != HAND_PLAYING && MEM32(LEVEL) != 0x1Du;
}

int boss_rush_player_died(void)
{
    const ULONGLONG now = GetTickCount64();

    switch (s_state) {
    case BR_OFF:
        return 0;
    case BR_ARRIVED:
    case BR_FIGHT:
        if (won_now()) {                        /* the win, the same frame */
            fight_watch(now);
            return 1;
        }
        end_rush(RES_DIED, "Conker died: the rush ends (the game's death left out)", now);
        return 1;
    case BR_WON:
        /* The boss is beaten: no reload, the next one now. */
        status("Conker died after the win: the hand-over now");
        next_boss(now);
        return 1;
    default:
        return 1;                       /* on the way somewhere: no reload in between */
    }
}

/* ---- asking (any thread) ---------------------------------------------------- */

int boss_rush_running(void)
{
    return s_state != BR_OFF || s_ask_from != 0;
}

static int start_rush(int from, char *msg, size_t n)
{
    if (!settings_preview()) {
        snprintf(msg, n, "The new menus are off (settings_preview)");
        return 0;
    }
    if (boss_rush_running()) {
        snprintf(msg, n, "A rush is running already (bossrush stop)");
        return 0;
    }
    if (MEM8(0x007819D5u)) {
        snprintf(msg, n, "Not in a multiplayer match");
        return 0;
    }
    if (from < 1 || from > BOSS_RUSH_BOSSES)
        from = env_from();
    InterlockedExchange(&s_ask_from, from);
    snprintf(msg, n, "Boss rush from boss %d (%s), cutscenes %s; nothing is saved", from,
             s_boss[from - 1].name, cutscenes_on() ? "on" : "off");
    return 1;
}

int boss_rush_command(const char *line, char *msg, size_t n)
{
    char word[16] = "";
    int num = 0;
    const int got = sscanf(line ? line : "", "%15s %d", word, &num);

    if (got < 1 || !strcmp(word, "state")) {
        const LONG st = s_state;
        if (st == BR_OFF && !s_ask_from)
            snprintf(msg, n, "No rush running; cutscenes %s; Boss Rush board %s",
                     cutscenes_on() ? "on" : "off", settings_preview() ? "on" : "off");
        else
            snprintf(msg, n, "Boss %ld/%d %s (cp %d): %s; energy %d (carried %ld); cutscenes %s",
                     (long)s_boss_i + 1, BOSS_RUSH_BOSSES, s_boss[s_boss_i].name,
                     s_boss[s_boss_i].cp, s_step[st], energy(), (long)s_carry,
                     s_cuts ? "on" : "off");
        return 0;
    }
    if (!strcmp(word, "start")) {
        if (got == 2 && (num < 1 || num > BOSS_RUSH_BOSSES)) {
            snprintf(msg, n, "The bosses are 1 to %d", BOSS_RUSH_BOSSES);
            return 1;
        }
        return !start_rush(got == 2 ? num : 0, msg, n);
    }
    if (!strcmp(word, "stop")) {
        if (!boss_rush_running()) {
            snprintf(msg, n, "No rush running");
            return 1;
        }
        InterlockedExchange(&s_stop_ask, 1);
        snprintf(msg, n, "Stopping: back to the main menu, nothing saved");
        return 0;
    }
    snprintf(msg, n, "usage: bossrush [start [<1-%d>] | stop | state]", BOSS_RUSH_BOSSES);
    return 1;
}

/* ---- the start page (overlay thread) ------------------------------------------ */

/* Rows: the result line (after a rush), Name, Difficulty, Cutscenes, Leaderboard, Start. Name opens
 * the on-screen keyboard (to-do 342), Leaderboard the lists (to-do 341: a tab a difficulty). */
enum { ROW_NOTE = 1, ROW_NAME, ROW_DIFF, ROW_CUTS, ROW_BOARD, ROW_START, ROW_ENTRY };
enum { VIEW_ROWS, VIEW_NAME, VIEW_BOARD };
static GpList s_list, s_blist;
static GpKeyboard s_keys;
static int s_view;
static BoardLine s_shown[DIFF_N][BOARD_N];  /* the leaderboard as the view opened it */
static int s_shown_n[DIFF_N];

static const char *name_now(void)
{
    const char *v = settings_get("boss_rush_name");
    return v && *v ? v : "Conker";
}

static void board_view_open(void)
{
    AcquireSRWLockExclusive(&s_board_lock);
    board_load_locked();
    memcpy(s_shown, s_board, sizeof s_shown);
    memcpy(s_shown_n, s_board_n, sizeof s_shown_n);
    ReleaseSRWLockExclusive(&s_board_lock);
    gp_list_open(&s_blist);
    s_blist.tab = diff_setting();
    s_view = VIEW_BOARD;
}

/* The leaderboard: one tab a difficulty, its top 10 (place and name left, the time right, the date
 * and Cutscenes as the line's description). B back to the rows. */
static int board_view(void)
{
    const char *tabs[DIFF_N];
    char label[BOARD_N][64], value[BOARD_N][24], desc[BOARD_N][64], none[160];
    GpRow r;
    GpEvent e;
    int d;

    for (d = 0; d < DIFF_N; d++)
        tabs[d] = gp_tr(s_diff_name[d]);
    d = s_blist.tab < 0 || s_blist.tab >= DIFF_N ? 0 : s_blist.tab;
    gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);
    gp_list_begin(&s_blist, gp_tr(N_("Leaderboard")), tabs, DIFF_N);
    if (!s_shown_n[d]) {
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_NOTE;
        snprintf(none, sizeof none, gp_tr(N_("No times yet: beat all eight bosses on %s.")),
                 gp_tr(s_diff_name[d]));
        r.label = none;
        gp_list_row(&s_blist, &r);
    }
    for (int i = 0; i < s_shown_n[d]; i++) {
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_TEXT;
        snprintf(label[i], sizeof label[i], "%d.  %s", i + 1, s_shown[d][i].name);
        time_text(s_shown[d][i].ms, value[i], sizeof value[i]);
        snprintf(desc[i], sizeof desc[i], "%s    %s: %s", s_shown[d][i].date, gp_tr(N_("Cutscenes")),
                 gp_tr(s_shown[d][i].cuts ? "On" : "Off"));
        r.label = label[i];
        r.value = value[i];
        r.desc = desc[i];
        r.id = ROW_ENTRY;
        r.inert = 1;
        gp_list_row(&s_blist, &r);
    }
    e = gp_list_end(&s_blist);
    if (e.kind == GP_EV_BACK)
        s_view = VIEW_ROWS;
    return 1;
}

static int rush_page(void *user, unsigned w, unsigned h)
{
    char note[256], name[64];
    const char *desc_cuts = gp_tr(N_("Off: every scene in the rush is skipped and the next "
                                     "boss follows at once. On: they play (skippable)."));
    const char *desc_start = gp_tr(N_("The eight bosses back to back, Conker's health "
                                      "carried over. A death ends the rush; nothing is "
                                      "saved."));
    const char *desc_name = gp_tr(N_("The name the leaderboard puts with your time."));
    const char *desc_board = gp_tr(N_("The best times of rushes that beat all eight bosses, "
                                      "a list for each difficulty."));
    const char *desc_diff[DIFF_N] = {
        gp_tr(N_("Chocolate you pick up comes back after a while, everywhere.")),
        gp_tr(N_("Chocolate you pick up doesn't come back.")),
        gp_tr(N_("No chocolate anywhere.")),
        gp_tr(N_("No chocolate, and one hit ends the rush.")),
    };
    const LONG res = s_page_result;
    const int diff = diff_setting();
    GpRow r;
    GpEvent e;

    (void)user;
    (void)w;
    (void)h;
    if (InterlockedExchange(&s_page_fresh, 0)) {
        gp_list_open(&s_list);
        s_list.cursor = res == RES_DIED || res == RES_DONE ? 5 : 4;   /* on Start */
        s_view = VIEW_ROWS;
    }
    if (s_view == VIEW_BOARD)
        return board_view();
    gp_backdrop_rect(GP_LIST_BACK_W, GP_LIST_BACK_H, 1.0f);
    if (s_view == VIEW_NAME) {
        const int k = gp_keyboard(&s_keys, gp_tr(N_("Your name")));
        if (k == GP_KEYS_DONE) {
            options_set("boss_rush_name", s_keys.text);
            fprintf(stderr, "[BOSSRUSH] the start page: name \"%s\"\n", s_keys.text);
        }
        if (k != GP_KEYS_NONE)
            s_view = VIEW_ROWS;
        return 1;
    }
    gp_list_begin(&s_list, gp_tr(N_("Boss Rush")), NULL, 0);
    if (res == RES_DIED || res == RES_DONE) {
        char t[24];
        memset(&r, 0, sizeof r);
        r.kind = GP_ROW_NOTE;
        time_text(s_page_ms < 0 ? 0 : s_page_ms, t, sizeof t);
        if (res == RES_DIED)
            snprintf(note, sizeof note, gp_tr(N_("Conker died at boss %d of 8: the rush is over.")),
                     (int)s_page_boss);
        else if (s_page_boss > 1)      /* a rush started later (RECOMP_BOSSRUSH_FROM, console) */
            snprintf(note, sizeof note, gp_tr(N_("Bosses %d to 8 beaten!")), (int)s_page_boss);
        else if (s_page_rank > 0)
            snprintf(note, sizeof note, gp_tr(N_("All eight bosses beaten in %s: number %d on %s!")),
                     t, (int)s_page_rank, gp_tr(s_diff_name[s_page_diff]));
        else
            snprintf(note, sizeof note, gp_tr(N_("All eight bosses beaten in %s!")), t);
        r.label = note;
        r.id = ROW_NOTE;
        gp_list_row(&s_list, &r);
    }
    memset(&r, 0, sizeof r);
    r.kind = GP_ROW_TEXT;
    r.label = gp_tr(N_("Name"));
    snprintf(name, sizeof name, "%s", name_now());
    r.value = name;
    r.desc = desc_name;
    r.id = ROW_NAME;
    gp_list_row(&s_list, &r);
    memset(&r, 0, sizeof r);
    r.kind = GP_ROW_CHOICE;
    r.label = gp_tr(N_("Difficulty"));
    r.value = gp_tr(s_diff_name[diff]);
    r.desc = desc_diff[diff];
    r.id = ROW_DIFF;
    gp_list_row(&s_list, &r);
    memset(&r, 0, sizeof r);
    r.kind = GP_ROW_TOGGLE;
    r.label = gp_tr(N_("Cutscenes"));
    r.on = cutscenes_on();
    r.desc = desc_cuts;
    r.id = ROW_CUTS;
    gp_list_row(&s_list, &r);
    memset(&r, 0, sizeof r);
    r.kind = GP_ROW_ACTION;
    r.label = gp_tr(N_("Leaderboard"));
    r.desc = desc_board;
    r.id = ROW_BOARD;
    gp_list_row(&s_list, &r);
    memset(&r, 0, sizeof r);
    r.kind = GP_ROW_ACTION;
    r.label = gp_tr(N_("Start"));
    r.desc = desc_start;
    r.id = ROW_START;
    gp_list_row(&s_list, &r);
    e = gp_list_end(&s_list);

    if (e.kind == GP_EV_BACK) {
        fprintf(stderr, "[BOSSRUSH] the start page: back\n");
        return 0;
    }
    if (e.id == ROW_NAME && e.kind == GP_EV_CHOOSE) {
        const char *v = settings_get("boss_rush_name");
        gp_keyboard_open(&s_keys, v ? v : "", NAME_MAX);
        s_view = VIEW_NAME;
    }
    if (e.id == ROW_DIFF && (e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT
                             || e.kind == GP_EV_CHOOSE)) {
        const int to = (diff + (e.kind == GP_EV_LEFT ? DIFF_N - 1 : 1)) % DIFF_N;
        options_set("boss_rush_difficulty", s_diff_key[to]);
        fprintf(stderr, "[BOSSRUSH] the start page: difficulty %s\n", s_diff_key[to]);
    }
    if (e.id == ROW_CUTS && (e.kind == GP_EV_LEFT || e.kind == GP_EV_RIGHT
                             || e.kind == GP_EV_CHOOSE)) {
        const int to = e.kind == GP_EV_CHOOSE ? !cutscenes_on() : e.kind == GP_EV_RIGHT;
        if (to != cutscenes_on()) {
            options_set("boss_rush_cutscenes", to ? "1" : "0");
            fprintf(stderr, "[BOSSRUSH] the start page: cutscenes %s\n", to ? "on" : "off");
        }
    }
    if (e.id == ROW_BOARD && e.kind == GP_EV_CHOOSE)
        board_view_open();
    if (e.id == ROW_START && e.kind == GP_EV_CHOOSE) {
        char msg[160];
        const int ok = start_rush(0, msg, sizeof msg);
        fprintf(stderr, "[BOSSRUSH] the start page: Start: %s\n", msg);
        if (ok)
            return 0;
        gp_sound(GP_CUE_CANT);
    }
    return 1;
}

static int open_page(int result, int boss)
{
    if (game_page_up())
        return 0;
    InterlockedExchange(&s_page_result, result);
    InterlockedExchange(&s_page_boss, boss);
    InterlockedExchange(&s_page_fresh, 1);
    if (!game_page_open(rush_page, NULL, "boss rush")) {
        InterlockedExchange(&s_page_fresh, 0);
        return 0;
    }
    return 1;
}

int boss_rush_open_page(void)
{
    return open_page(RES_NONE, 0);
}
