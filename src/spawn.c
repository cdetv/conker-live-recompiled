/**
 * The spawn menu (to-do 61, docs/research/plans-after-1.2.0/061-spawn-menu.md;
 * SPEC 10.3). See spawn_menu.h.
 *
 * The user's answers (2026-12-25): "What the level already holds, then your
 * favourites everywhere"; "Characters only"; 8 at once, "Add a debug setting so
 * users can change this if they want". --debug only until they give it a code
 * word and a sound.
 *
 * How the game spawns (Ghidra, conker-notes): characters_level_init 0x002B52E0
 * makes one block of spawn records at each level load (and after a death), 0x54
 * bytes each: the players, then the level's own table [0x00742128 + level * 4] up
 * to the record with x = 0x7FFF. Every frame 0x002B2530 spawns each record whose
 * "not at start" byte +0x0A is 0 and that isn't out yet. So a parked record
 * (+0x0A = 1) woken later is all a spawn needs, and the levels hold dozens of
 * parked ones themselves.
 *
 * Ours: for that one call the level's table is a copy with N parked records of
 * ours on the end. The game counts, sizes, copies and frees everything itself.
 * There is a SECOND table side by side with the first, [0x00742258 + level * 4]:
 * one {points, count} pair for each of the level's records (its path: 8 bytes a
 * point, s16 x y z and a u16; point 0 is its home, whose u16 x 8 is how far from
 * it he notices the player). 0x002B56B0 reads as many pairs as there are records
 * and only the end mark's pair (0, -1) stands behind them, so a longer first table
 * alone makes it copy from rubbish: it gets empty pairs of ours too.
 *
 * A spawn is a copy of the level's own record of that type (its kind +0x0C, its AI
 * fields, its energy +0x1C), at our place, with a copy of its path moved along
 * (many movement codes read [0x0084A1A0 + record * 4] without asking whether there
 * is one, and the original's is not to be written to). Flags +0x08: 0x20 kept or set
 * (taken away: parked again and free), 1 off (it would come back by itself), 2 and 4
 * off (only near a player), 8 off (only while the spot is off the picture).
 *
 * Threads: everything that touches the game runs on the game thread; the page (the
 * overlay's thread) and the console (the executor) only put an ask in a short list.
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <windows.h>    /* native Linux: src/compat/posix's (LONG, SRW locks) */
#endif
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "debug_tools.h"
#include "settings.h"
#include "spawn_menu.h"
#include "ui_text.h"
#include "warp.h"

#define LEVEL       0x007FA1F8u     /* the level; 0x1D = the main menu's */
#define MULTI       0x007819D5u
#define SCENE_RUN   0x0076F0E0u     /* 1 while a scene plays */
#define TABLE_RECS  0x00742128u     /* + level * 4: the level's spawn records */
#define TABLE_PATHS 0x00742258u     /* + level * 4: {points, count} for each of them */
#define TABLE_N     0x4Bu           /* levels in them */
#define RECS        0x0084A1ACu     /* -> the live records */
#define SPAWNED     0x0084A1B0u     /* -> a byte a record: 0 = not out, else its character + 1 (bit 7 aside) */
#define COOLDOWN    0x0084A1B4u     /* -> a u16 a record */
#define PATHS       0x0084A1A0u     /* -> a pointer a record: its path's points */
#define PATH_N      0x0084A1A8u     /* -> a byte a record: how many */
#define PLAYERS_N   0x007FAA9Cu     /* u8: the players' records, first in the block */
#define RECS_N      0x007FAA9Du     /* u8: all records */
#define REASON      0x007FAA98u     /* why the last record was not spawned */
#define CHARS       0x0084A5F8u     /* -> the characters, 0 = the player */
#define TYPE_NAMES  0x006A58F0u     /* + type * 4: the game's name */
#define TYPES_N     0x205u

#define REC         0x54u
#define R_FLAGS     0x08u           /* u16 */
#define R_PARKED    0x0Au
#define R_KIND      0x0Cu
#define R_TYPE      0x10u
#define R_POS       0x14u           /* s16 x, y, z */
#define R_YAW       0x1Au           /* u8, 256 a turn; 0 = +x */
#define R_ID        0x38u           /* u8: the character's number of its own */
#define R_OWNED     0x50u           /* a pointer the level change frees: 0 in ours */
#define CHAR_SIZE   0x6D0u
#define C_ENERGY    0x3AEu

/* The byte RECS_N counts all records, |MP_ extras (0 in every story level seen) included. */
#define RECS_CAP    200u
#define POINTS_MOST 128u            /* of a path copied (the levels' longest are shorter) */

extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);
extern int conker_model_status(const char *path);                   /* recomp_manual.c */
extern int conker_CamWallRay(const float from[3], float to[3]);     /* recomp_manual.c */
extern void sub_002F50C0(void);     /* char_free(char, 0, 1), cdecl */

/* ---- the list ------------------------------------------------------------------ */

/* What each does was watched in the game (docs/research/r5-big-cheats-checks.md 61 and 243). A row with listed = 0 has not
 * been: only the console has it (`spawn try`, `spawn <name>`). Step 5 of the plan: spawned once in its own level, watched for
 * a minute, `flag list` before and after its death; then its `what` and a 1. Types that take themselves away (BeeHiveGun,
 * Worm, ArmouredClang), need a script or own a story flag stay out. */
#define W_STAYS  N_("Stays where it is put.")
#define W_ROAMS  N_("Wanders about.")
#define W_LEAVES N_("Goes off by itself.")
#define W_FIGHTS N_("Fights Conker.")

static const struct {
    uint16_t type;
    uint8_t kind;           /* the kind of record wanted (+0x0C) when the level has several; 0 = any */
    uint8_t listed;
    uint16_t ahead;         /* this far in front of Conker */
    const char *name, *what;
} s_list[] = {
    { 7,   7,  1, 160, N_("Queen Bee"),           W_ROAMS },
    { 68,  2,  1, 120, N_("Beetle"),              W_STAYS },
    { 139, 2,  1, 140, N_("Scarecrow"),           W_STAYS },
    { 120, 2,  1, 120, N_("Grub"),                W_STAYS },
    { 415, 2,  1, 120, N_("Bee"),                 W_STAYS },
    { 5,   11, 1, 120, N_("Wasp"),                W_LEAVES },
    { 75,  2,  1, 350, N_("Terminator Haystack"), W_FIGHTS },
    { 94,  2,  1, 250, N_("Alien"),               W_FIGHTS },
    /* not watched yet */
    { 121, 2,  0, 200, N_("Cow"),                 W_STAYS },
    { 90,  2,  0, 200, N_("Tediz soldier"),       W_FIGHTS },
    { 88,  2,  0, 160, N_("Squirrel soldier"),    W_STAYS },
    { 141, 2,  0, 200, N_("Tediz surgeon"),       W_FIGHTS },
    { 159, 2,  0, 200, N_("Zombie"),              W_FIGHTS },
    { 404, 2,  0, 200, N_("Evil doll"),           W_FIGHTS },
    { 22,  2,  0, 200, N_("Caveman"),             W_FIGHTS },
    { 165, 2,  0, 200, N_("Raptor chick"),        W_ROAMS },
    { 41,  2,  0, 160, N_("Gobling"),             W_ROAMS },
    { 58,  2,  0, 200, N_("Fire imp"),            W_FIGHTS },
    { 59,  2,  0, 200, N_("Weasel guard"),        W_STAYS },
    { 16,  2,  0, 250, N_("Rock monster"),        W_STAYS },
    { 156, 2,  0, 160, N_("Villager"),            W_STAYS },
};
#define LIST_N ((int)(sizeof s_list / sizeof s_list[0]))

int spawn_count(void)
{
    return LIST_N;
}

const char *spawn_name(int i)
{
    return i >= 0 && i < LIST_N ? s_list[i].name : NULL;
}

const char *spawn_what(int i)
{
    return i >= 0 && i < LIST_N ? s_list[i].what : NULL;
}

int spawn_listed(int i)
{
    return i >= 0 && i < LIST_N && s_list[i].listed;
}

/* ---- shared ---------------------------------------------------------------------- */

enum { ASK_SPAWN, ASK_PLACE, ASK_CLEAR };
typedef struct {
    int what, type, row, has_at;
    float at[3];
} Ask;
#define ASKS_MOST 40

static SRWLOCK s_lock = SRWLOCK_INIT;
static Ask s_ask[ASKS_MOST];                /* under s_lock */
static int s_asks;
static char s_said[200];                    /* the last result, under s_lock */

static volatile LONG s_max = -1;
static volatile LONG s_ready;               /* spares in the level now */
static volatile LONG s_used;
static volatile LONG s_here_n;              /* s_here is right for this level */
static volatile LONG s_here[LIST_N];

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u && !(va & 3u);
}

static void said(const char *fmt, ...)
{
    char line[200];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    AcquireSRWLockExclusive(&s_lock);
    memcpy(s_said, line, sizeof s_said);
    ReleaseSRWLockExclusive(&s_lock);
    fprintf(stderr, "[SPAWN] %s\n", line);
    fflush(stderr);
}

int spawn_max(void)
{
    if (s_max < 0) {
        const char *v = settings_live("spawn_max");
        int n = v && *v ? atoi(v) : 8;
        n = n < 1 ? 1 : n > SPAWN_MOST ? SPAWN_MOST : n;
        InterlockedExchange(&s_max, n);
    }
    return (int)s_max;
}

void spawn_set_max(int n)
{
    char v[8];

    n = n < 1 ? 1 : n > SPAWN_MOST ? SPAWN_MOST : n;
    InterlockedExchange(&s_max, n);
    snprintf(v, sizeof v, "%d", n);
    settings_set("spawn_max", v);
}

static int allowed(void)
{
    static int env = -1;

    if (env < 0) {
        const char *e = getenv("RECOMP_SPAWN");
        env = !(e && *e == '0');
    }
    return env && settings_debug();
}

/* ---- the level's records (game thread) --------------------------------------------- */

static uint32_t s_block;        /* guest memory of ours: the two longer tables, then the spares' paths */
#define BLOCK_RECS   0u
#define BLOCK_PAIRS  ((RECS_CAP + 1u) * REC)
#define BLOCK_POINTS ((BLOCK_PAIRS + (RECS_CAP + 1u) * 8u + 15u) & ~15u)
#define BLOCK_SIZE   (BLOCK_POINTS + SPAWN_MOST * POINTS_MOST * 8u)

static uint32_t s_lent;         /* the level + 1 whose tables are ours during the call */
static uint32_t s_was_recs, s_was_pairs;
static uint32_t s_own, s_spares;        /* the level's own records, ours after them */
static uint32_t s_first;        /* the first spare's number; 0 = none in this level */
static uint32_t s_last;         /* the spare spawned last, + 1 */
static uint32_t s_seen[SPAWN_MOST];     /* its character + 1 once out: for the log */
static ULONGLONG s_since[SPAWN_MOST];   /* when it was asked for, 0 = free */

void spawn_level_begin(uint32_t level)
{
    uint32_t recs, pairs, n = 0, i;

    s_lent = 0;
    s_own = s_spares = s_first = s_last = 0;
    memset(s_seen, 0, sizeof s_seen);
    memset(s_since, 0, sizeof s_since);
    InterlockedExchange(&s_ready, 0);
    InterlockedExchange(&s_used, 0);
    InterlockedExchange(&s_here_n, 0);
    if (!allowed() || level >= TABLE_N || level == 0x1Du || level == 0x46u || level == 0x48u || MEM8(MULTI))
        return;
    recs = MEM32(TABLE_RECS + level * 4u);
    pairs = MEM32(TABLE_PATHS + level * 4u);
    if (!va_ok(recs))
        return;
    while (n < RECS_CAP && MEM16(recs + n * REC + R_POS) != 0x7FFFu)
        n++;
    s_spares = (uint32_t)spawn_max();
    if (!n || n + 5u + s_spares > RECS_CAP) {
        fprintf(stderr, "[SPAWN] level 0x%02X: %u records of its own, no room for spares\n", level, n);
        s_spares = 0;
        return;
    }
    if (!s_block && !(s_block = xbox_ContiguousAlloc(BLOCK_SIZE, 4096))) {
        s_spares = 0;
        return;
    }
    memcpy((void *)XBOX_PTR(s_block + BLOCK_RECS), (const void *)XBOX_PTR(recs), n * REC);
    /* The end mark after ours, as the level has it. */
    memcpy((void *)XBOX_PTR(s_block + BLOCK_RECS + (n + s_spares) * REC), (const void *)XBOX_PTR(recs + n * REC), REC);
    for (i = 0; i < s_spares; i++) {
        /* Parked, the type and kind of the level's first record (whatever reads the types finds one it knows). The number of
         * its own stays 0: the game gives every such record the next free one, after the level's own. */
        const uint32_t r = s_block + BLOCK_RECS + (n + i) * REC;
        memset((void *)XBOX_PTR(r), 0, REC);
        MEM16(r + R_FLAGS) = 0x20;
        MEM8(r + R_PARKED) = 1;
        MEM32(r + R_KIND) = MEM32(recs + R_KIND);
        MEM32(r + R_TYPE) = MEM32(recs + R_TYPE);
        MEM8(r + 0x1Cu) = 1;
    }
    if (va_ok(pairs)) {
        const uint32_t p = s_block + BLOCK_PAIRS;
        memcpy((void *)XBOX_PTR(p), (const void *)XBOX_PTR(pairs), n * 8u);
        memset((void *)XBOX_PTR(p + n * 8u), 0, (s_spares + 1u) * 8u);
        MEM32(p + (n + s_spares) * 8u + 4u) = 0xFFFFFFFFu;
    }
    s_was_recs = recs;
    s_was_pairs = pairs;
    MEM32(TABLE_RECS + level * 4u) = s_block + BLOCK_RECS;
    if (va_ok(pairs))
        MEM32(TABLE_PATHS + level * 4u) = s_block + BLOCK_PAIRS;
    s_own = n;
    s_lent = level + 1u;
}

void spawn_level_end(void)
{
    const uint32_t level = s_lent - 1u, recs = MEM32(RECS);

    if (!s_lent)
        return;
    MEM32(TABLE_RECS + level * 4u) = s_was_recs;
    MEM32(TABLE_PATHS + level * 4u) = s_was_pairs;
    s_lent = 0;
    s_first = MEM8(PLAYERS_N) + s_own;
    if (!va_ok(recs) || s_first + s_spares > MEM8(RECS_N) || MEM8(recs + s_first * REC + R_PARKED) != 1u) {
        fprintf(stderr, "[SPAWN] level 0x%02X: our spares are not where they should be (first %u, records %u): off here\n",
                level, s_first, MEM8(RECS_N));
        s_first = s_spares = 0;
        return;
    }
    InterlockedExchange(&s_ready, (LONG)s_spares);
    fprintf(stderr, "[SPAWN] level 0x%02X: %u spare records from number %u (the level's own: %u)\n", level, s_spares,
            s_first, s_own);
}

/* ---- the game thread's work ----------------------------------------------------------- */

static int model_usable(uint32_t type)
{
    const uint32_t name = type < TYPES_N ? MEM32(TYPE_NAMES + type * 4u) : 0;
    char path[200];
    int st;

    if (name < 0x00010000u || name >= 0x84000000u)
        return 0;
    snprintf(path, sizeof path, "aid\\bfdmodel\\characters\\%s\\default.rbm", (const char *)XBOX_PTR(name));
    st = conker_model_status(path);
    return st == 0 || st == 0x3E4 || st == 0x3E5;   /* else the game halts on its missing-data screen */
}

/* The level's own record of that type (its number), the wanted kind first; 0 = none. */
static uint32_t template_of(uint32_t type, uint32_t kind)
{
    const uint32_t recs = MEM32(RECS);
    uint32_t any = 0, i;

    for (i = s_first - s_own; i < s_first; i++) {
        if (MEM32(recs + i * REC + R_TYPE) != type)
            continue;
        if (!kind || MEM32(recs + i * REC + R_KIND) == kind)
            return i;
        if (!any)
            any = i;
    }
    return any;
}

/* A spare's character, 0 = not out. */
static uint32_t char_of(uint32_t rec)
{
    const uint32_t chars = MEM32(CHARS), n = MEM8(MEM32(SPAWNED) + rec) & 0x7Fu;
    const uint32_t c = chars + (n - 1u) * CHAR_SIZE;

    return n && va_ok(chars) && MEM8(c + 0x64u) && MEM8(c + 0x253u) == rec ? c : 0;
}

static int spare_busy(uint32_t rec)
{
    return MEM8(MEM32(RECS) + rec * REC + R_PARKED) != 1u || (MEM8(MEM32(SPAWNED) + rec) & 0x7Fu);
}

static int16_t s16_of(float v)
{
    return (int16_t)(v < -32000.0f ? -32000.0f : v > 32000.0f ? 32000.0f : v);
}

/* The path of the record copied from, moved to where ours stands (tpl's place -> at): in our own block. A record without one
 * keeps none, as the original. */
static void path_copy(uint32_t rec, uint32_t tpl, const float at[3])
{
    const uint32_t paths = MEM32(PATHS), counts = MEM32(PATH_N), recs = MEM32(RECS);
    const uint32_t from = MEM32(paths + tpl * 4u), to = s_block + BLOCK_POINTS + (rec - s_first) * POINTS_MOST * 8u;
    uint32_t n = MEM8(counts + tpl), i, k;

    if (!va_ok(from) || !n) {
        MEM32(paths + rec * 4u) = 0;
        MEM8(counts + rec) = 0;
        return;
    }
    if (n > POINTS_MOST)
        n = POINTS_MOST;
    for (i = 0; i < n; i++) {
        for (k = 0; k < 3; k++)
            MEM16(to + i * 8u + k * 2u) = (uint16_t)s16_of((float)(int16_t)MEM16(from + i * 8u + k * 2u) + at[k]
                                                           - (float)(int16_t)MEM16(recs + tpl * REC + R_POS + k * 2u));
        MEM16(to + i * 8u + 6u) = MEM16(from + i * 8u + 6u);
    }
    MEM32(paths + rec * 4u) = to;
    MEM8(counts + rec) = (uint8_t)n;
}

/* In front of Conker (his front is (sin, cos) of +0x114 in x, z), short of a wall. */
static void ahead_of(uint32_t c, float dist, float at[3])
{
    const float a = MEMF(c + 0x114u) * 0.017453293f;
    float from[3], to[3];

    from[0] = MEMF(c + 0x78u);
    from[1] = MEMF(c + 0x7Cu) + 60.0f;
    from[2] = MEMF(c + 0x80u);
    to[0] = from[0] + sinf(a) * dist;
    to[1] = from[1];
    to[2] = from[2] + cosf(a) * dist;
    if (conker_CamWallRay(from, to)) {
        const float dx = to[0] - from[0], dz = to[2] - from[2], d = sqrtf(dx * dx + dz * dz);
        const float k = d > 90.0f ? (d - 40.0f) / d : d > 1.0f ? 0.5f : 0.0f;
        to[0] = from[0] + dx * k;
        to[2] = from[2] + dz * k;
    }
    at[0] = to[0];
    at[1] = MEMF(c + 0x7Cu);
    at[2] = to[2];
}

static const char *type_name(uint32_t type)
{
    const uint32_t name = type < TYPES_N ? MEM32(TYPE_NAMES + type * 4u) : 0;
    return name >= 0x00010000u && name < 0x84000000u ? (const char *)XBOX_PTR(name) : "?";
}

static void do_spawn(uint32_t c, const Ask *a)
{
    const uint32_t recs = MEM32(RECS);
    const uint32_t type = (uint32_t)a->type;
    uint32_t tpl, rec, r;
    float at[3];
    uint8_t id;

    for (rec = s_first; rec < s_first + s_spares && spare_busy(rec); rec++)
        ;
    if (rec == s_first + s_spares) {
        said("no room: %u stand here already (clear first)", s_spares);
        return;
    }
    tpl = template_of(type, a->row >= 0 ? s_list[a->row].kind : 0);
    if (!tpl) {
        said("%s (type %u): not in this level", type_name(type), type);
        return;
    }
    if (!model_usable(type)) {
        said("%s (type %u): the level has a record of it but not its model now", type_name(type), type);
        return;
    }
    if (a->has_at)
        memcpy(at, a->at, sizeof at);
    else
        ahead_of(c, a->row >= 0 ? (float)s_list[a->row].ahead : 200.0f, at);

    r = recs + rec * REC;
    id = MEM8(r + R_ID);
    memcpy((void *)XBOX_PTR(r + 0x0Bu), (const void *)XBOX_PTR(recs + tpl * REC + 0x0Bu), REC - 0x0Bu);
    MEM32(r) = MEM32(recs + tpl * REC);     /* its name's text */
    MEM32(r + 4u) = 0;                      /* the scripts' handle: they look characters up by it */
    MEM16(r + R_FLAGS) = (uint16_t)((MEM16(recs + tpl * REC + R_FLAGS) & ~0x0Fu) | 0x20u);
    MEM8(r + R_ID) = id;
    MEM32(r + R_OWNED) = 0;
    for (int k = 0; k < 3; k++)
        MEM16(r + R_POS + (uint32_t)k * 2u) = (uint16_t)s16_of(at[k]);
    /* It looks at Conker: his heading (0 = +x) half a turn round. */
    MEM8(r + R_YAW) = (uint8_t)((MEM16(c + 0x170u) >> 8) + 0x80u);
    path_copy(rec, tpl, at);
    MEM8(MEM32(SPAWNED) + rec) = 0;
    MEM16(MEM32(COOLDOWN) + rec * 2u) = 0;
    MEM8(r + R_PARKED) = 0;                 /* last: the game spawns it at its next character step */
    s_last = rec + 1u;
    s_since[rec - s_first] = GetTickCount64();
    s_seen[rec - s_first] = 0;
    said("%s (type %u, kind %u, energy %u, path %u) at %.0f %.0f %.0f: record %u, from the level's %u", type_name(type),
         type, MEM32(r + R_KIND), MEM8(r + 0x1Cu), MEM8(MEM32(PATH_N) + rec), at[0], at[1], at[2], rec, tpl);
}

/* As a level script's DESTROY (0x00360B50): char_free(character, 0, 1), before world_update, never after the draw queued its
 * model. It parks the record itself (flag 0x20). */
static void take_away(uint32_t rec)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp;
    const uint32_t c = char_of(rec);

    MEM8(MEM32(RECS) + rec * REC + R_PARKED) = 1;
    if (c) {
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
    MEM8(MEM32(RECS) + rec * REC + R_PARKED) = 1;
    MEM8(MEM32(SPAWNED) + rec) = 0;
    s_since[rec - s_first] = 0;
    s_seen[rec - s_first] = 0;
}

static void do_place(uint32_t c, const Ask *a)
{
    const uint32_t rec = s_last ? s_last - 1u : 0, who = rec ? char_of(rec) : 0;
    const uint32_t r = MEM32(RECS) + rec * REC;
    float at[3], d[3];
    uint32_t p, n, i, k;

    if (!who) {
        said("place: nothing spawned to move");
        return;
    }
    at[0] = a->has_at ? a->at[0] : MEMF(c + 0x78u);
    at[1] = a->has_at ? a->at[1] : MEMF(c + 0x7Cu);
    at[2] = a->has_at ? a->at[2] : MEMF(c + 0x80u);
    for (k = 0; k < 3; k++) {
        d[k] = at[k] - (float)(int16_t)MEM16(r + R_POS + k * 2u);
        MEM16(r + R_POS + k * 2u) = (uint16_t)s16_of(at[k]);
        MEMF(who + 0x78u + k * 4u) = MEMF(who + 0x84u + k * 4u) = at[k];
        MEMF(who + 0x30u + k * 4u) = at[k];         /* his matrix's, as noclip moves Conker */
        MEMF(who + 0x6BCu + k * 4u) = at[k];        /* where he was spawned */
    }
    MEMF(who + 0x3B8u) = at[1];                     /* what a fall is measured from */
    p = MEM32(MEM32(PATHS) + rec * 4u);
    n = MEM8(MEM32(PATH_N) + rec);
    if (va_ok(p) && p >= s_block && p < s_block + BLOCK_SIZE)
        for (i = 0; i < n; i++)
            for (k = 0; k < 3; k++)
                MEM16(p + i * 8u + k * 2u) = (uint16_t)s16_of((float)(int16_t)MEM16(p + i * 8u + k * 2u) + d[k]);
    said("%s moved to %.0f %.0f %.0f", type_name(MEM32(r + R_TYPE)), at[0], at[1], at[2]);
}

static void do_clear(void)
{
    int n = 0;

    for (uint32_t rec = s_first; rec < s_first + s_spares; rec++)
        if (spare_busy(rec)) {
            take_away(rec);
            n++;
        }
    s_last = 0;
    said("cleared: %d", n);
}

/* What became of each: out, gone by itself, or why it doesn't come (once each). */
static void watch(void)
{
    const ULONGLONG now = GetTickCount64();
    int used = 0;

    for (uint32_t i = 0; i < s_spares; i++) {
        const uint32_t rec = s_first + i, c = char_of(rec);
        if (spare_busy(rec))
            used++;
        if (!s_since[i])
            continue;
        if (c && !s_seen[i]) {
            s_seen[i] = (c - MEM32(CHARS)) / CHAR_SIZE + 1u;
            fprintf(stderr, "[SPAWN] record %u is out: character %u, energy %u\n", rec, s_seen[i] - 1u, MEM16(c + C_ENERGY));
        } else if (!c && s_seen[i]) {
            fprintf(stderr, "[SPAWN] record %u (%s) is gone by itself after %.1f s\n", rec,
                    type_name(MEM32(MEM32(RECS) + rec * REC + R_TYPE)), (double)(now - s_since[i]) / 1000.0);
            MEM8(MEM32(RECS) + rec * REC + R_PARKED) = 1;   /* never again by itself */
            MEM8(MEM32(SPAWNED) + rec) = 0;
            s_since[i] = 0;
            s_seen[i] = 0;
        }
    }
    InterlockedExchange(&s_used, used);
}

/* The page's rows: which of the list the level holds. A few lookups a type, twice a second. */
static void here_update(void)
{
    static ULONGLONG next;
    const ULONGLONG now = GetTickCount64();

    if (s_here_n && now < next)
        return;
    next = now + 500u;
    for (int i = 0; i < LIST_N; i++)
        InterlockedExchange(&s_here[i], template_of(s_list[i].type, 0) && model_usable(s_list[i].type));
    InterlockedExchange(&s_here_n, 1);
}

static const char *not_now(void)
{
    if (MEM8(MULTI))
        return N_("Story only.");
    if (MEM32(LEVEL) == 0x1Du || conker_OnMainMenu() || conker_LevelLoading())
        return N_("Only in a level of the story.");
    if (!s_ready)
        return N_("Ready after the next load.");
    if (MEM8(SCENE_RUN) == 1)
        return N_("Not while a cutscene plays.");
    return NULL;
}

const char *spawn_why_not(void)
{
    return not_now();
}

void spawn_frame_start(void)
{
    Ask todo[ASKS_MOST];
    uint32_t c;
    int n;

    if (!s_first && !s_asks)
        return;                             /* nothing of ours in this level, nothing asked */
    AcquireSRWLockExclusive(&s_lock);
    n = s_asks;
    memcpy(todo, s_ask, (size_t)n * sizeof todo[0]);
    s_asks = 0;
    ReleaseSRWLockExclusive(&s_lock);
    c = MEM32(CHARS);
    if (not_now() || !va_ok(c) || !va_ok(MEM32(RECS)) || !MEM32(SPAWNED) || !MEM32(PATHS) || !MEM16(c + C_ENERGY)) {
        if (n)
            said("not now: %s", not_now() ? not_now() : "Conker is dying");
        return;
    }
    for (int i = 0; i < n; i++) {
        if (todo[i].what == ASK_SPAWN)
            do_spawn(c, &todo[i]);
        else if (todo[i].what == ASK_PLACE)
            do_place(c, &todo[i]);
        else
            do_clear();
    }
    watch();
    here_update();
}

/* ---- any thread ------------------------------------------------------------------------ */

static int ask(int what, int type, int row, const float *at)
{
    int ok = 0;

    AcquireSRWLockExclusive(&s_lock);
    if (s_asks < ASKS_MOST) {
        Ask *a = &s_ask[s_asks++];
        memset(a, 0, sizeof *a);
        a->what = what;
        a->type = type;
        a->row = row;
        a->has_at = at != NULL;
        if (at)
            memcpy(a->at, at, sizeof a->at);
        ok = 1;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

int spawn_ask(int row, const float *at)
{
    return row >= 0 && row < LIST_N && ask(ASK_SPAWN, s_list[row].type, row, at);
}

int spawn_ask_type(int type, const float *at)
{
    int row = -1;

    for (int i = 0; i < LIST_N; i++)
        if (s_list[i].type == type)
            row = i;
    return ask(ASK_SPAWN, type, row, at);
}

int spawn_ask_place(const float *at)
{
    return ask(ASK_PLACE, 0, -1, at);
}

int spawn_ask_clear(void)
{
    return ask(ASK_CLEAR, 0, -1, NULL);
}

int spawn_here(int i)
{
    return i >= 0 && i < LIST_N && s_ready && s_here_n && s_here[i];
}

int spawn_used(void)
{
    return (int)s_used;
}

int spawn_room(void)
{
    return (int)s_ready;
}

/* The same letters, spaces and case aside. */
static int same(const char *a, const char *b)
{
    for (;; a++, b++) {
        while (*a == ' ')
            a++;
        while (*b == ' ')
            b++;
        if (((*a >= 'A' && *a <= 'Z') ? *a + 32 : *a) != ((*b >= 'A' && *b <= 'Z') ? *b + 32 : *b))
            return 0;
        if (!*a)
            return 1;
    }
}

int spawn_find(const char *name)
{
    char *end;
    const long n = strtol(name, &end, 10);

    for (int i = 0; i < LIST_N; i++)
        if ((end != name && !*end) ? n == s_list[i].type
                                   : same(name, s_list[i].name) || same(name, type_name(s_list[i].type)))
            return i;
    return -1;
}

int spawn_find_type(const char *name)
{
    char *end;
    const long n = strtol(name, &end, 10);

    if (end != name && !*end)
        return n > 0 && n < (long)TYPES_N ? (int)n : -1;
    for (int t = 1; t < (int)TYPES_N; t++)          /* not 0: Conker */
        if (same(name, type_name((uint32_t)t)))
            return t;
    return -1;
}

void spawn_state(char *out, int size)
{
    const char *no = not_now();
    char last[200];

    AcquireSRWLockShared(&s_lock);
    memcpy(last, s_said, sizeof last);
    ReleaseSRWLockShared(&s_lock);
    snprintf(out, (size_t)size, "%s; %d of %d out; at once from the next load: %d; last: %s", no ? no : "ready",
             spawn_used(), spawn_room(), spawn_max(), last[0] ? last : "nothing yet");
}
