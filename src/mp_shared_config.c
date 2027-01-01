/* mp_shared_config.c: one X config for every map (to-do 324; branch mp2-systemlink; SPEC 10.7).
 *
 * The original keeps the map list's Configure (X) settings per map, in two places:
 *  1. The profile's map records: [profile +0x10] an array of [profile +0x18] records of 0x2E bytes, the 26-byte
 *     block of Configure rows, then the map's level name at +0x1A. mp_map_record_find 0x00352A50 (ecx = profile,
 *     eax = map index) finds one by that name. Read by mp_settings_load 0x00292990 (into the block in use
 *     0x00862C84), the Configure pages 0x00290F60 / 0x00291CF0 (which edit the record itself), the map list and
 *     its details panel 0x00220290; written by mp_match_start 0x0025B170 (the block in use), Configure's exit
 *     (+0x15 = 2, "saved"), Reset to Default 0x00290DF0 (the map's own defaults, mp_settings_defaults 0x002928E0).
 *  2. Dumbots' bot setups: a list [0x008629D0]..[0x008629D4] of 0x2DC-byte entries keyed (Dumbots context
 *     [0x00776BE0], map index). dumbots_setup_load 0x0023B4B0 (eax = map) finds or makes one and copies it into
 *     the working copy 0x008626F8; dumbots_setup_save 0x0023B5D0 ([esp+4] = map) copies the working copy back.
 *     Payload (an entry's +8): +0x295 bots, +0x296.. Dumbot Configure options, +0x29C most bots (the map's most
 *     players - 1), team lists = vectors {+4 begin, +8 end, +0xC capacity end} at +0x2A4 / +0x2B4 holding class
 *     kinds (1 Demolisher, 2 Grunt, 3 Poisoner, 4 Sharp Shooter, 5 Sky Jockey, 6 Sneaker; the Team Generator
 *     0x0023D970 offers a kind only where the map record has it, flags +0x3B..+0x40).
 *
 * Here:
 *  1. Every map keeps its own record, and each lookup keeps them in step: what changed in the record handed out
 *     last (against what it held when handed out) goes into the shared block, which is then written into every
 *     map's record. Not shared: Max# Players (byte 0: each map gets the wanted number up to its own most;
 *     T.M.S. Spamono holds 12, the rest 16) and the ban of a class a map lacks (+9..+0xE: its row is hidden
 *     there, and its default, 1 on Beach Dead, would ban Sky Jockeys on every map). At a profile's first lookup
 *     the shared block comes from its records: all alike = them; all but one alike = that one (changed after the
 *     last lookup before the save); else (per-map settings from before) Beach Dead's when it was ever saved
 *     (+0x15), else the first map's that was, else Beach Dead's.
 *  2. Dumbots loads and saves every map's setup under map 0's key. After a load the working copy is fitted to
 *     the map: kinds it lacks become Grunts, bots past its most are dropped (the game's own removal, 0x0023B320:
 *     the longer team's last); a custom map's most is its own "players" line. A save on a map that needed fitting puts the shared teams back when they were not
 *     changed there (another setting was), and always keeps the shared entry's most.
 *
 * RECOMP_MP_SHARED_CONFIG=0 = per map (original); RECOMP_MPCFG_LOG=1 = [MPCFG] lines for what changed. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "mp_shared_config.h"
#include "custom_maps.h"                /* to-do 444 */

#define BLK        0x1A                 /* the Configure rows' block */
#define REC_SIZE   0x2Eu
#define MAPS_MAX   32
#define MOST_ANY   16                   /* the most players any map holds */
#define BOTS_WORK  0x008626F8u          /* Dumbots' working copy */
#define BOTS_LIST  0x008629D0u          /* begin, end of the setups list */
#define BOTS_ENTRY 0x2DCu
#define KINDS_MAX  32                   /* bots per team list we keep a copy of */

static int s_on = -1, s_log;

static int env_on(const char *name, int def)
{
    const char *e = getenv(name);
    return e && *e ? *e != '0' : def;
}

int mpcfg_on(void)
{
    if (s_on < 0) {
        s_on = env_on("RECOMP_MP_SHARED_CONFIG", 1);
        s_log = env_on("RECOMP_MPCFG_LOG", 0);
        fprintf(stderr, "[MPCFG] one X config for every map: %s\n", s_on ? "on" : "off (per map, original)");
    }
    return s_on;
}

/* ---- the maps ---- */

static int map_count(void)
{
    const int32_t n = (int32_t)MEM32(0x00777EC0u);
    return n < 0 ? 0 : n > MAPS_MAX ? MAPS_MAX : (int)n;
}

/* To-do 444: a custom map (an index past the game's eight) has its rules' map's settings and bots: that index. */
static uint32_t map_record(int i)
{
    return MEM32(0x00776F28u + 0x28u * (uint32_t)i);
}

/* The most players map i holds (its record +0x11). */
static int map_most(int i)
{
    const uint32_t r = map_record(i);
    const int m = r ? (int)(int8_t)MEM8(r + 0x11u) : MOST_ANY;
    return m < 2 ? 2 : m > MOST_ANY ? MOST_ANY : m;
}

/* Class kind k (1..6) on map i (the Team Generator's own test). */
static int map_has_kind(int i, int k)
{
    static const uint8_t flag[7] = {0, 0x3C, 0x3B, 0x3D, 0x3E, 0x3F, 0x40};
    const uint32_t r = map_record(i);
    return k < 1 || k > 6 || !r || MEM8(r + flag[k]) != 0;
}

/* Block byte b is shared on map i: all but Max# Players (byte 0) and the ban of a class the map lacks
 * (+9 snipers, +0xA demolishers, +0xB poisoners, +0xC grunts, +0xD sky jockeys, +0xE sneakers: the Advanced
 * page's own tests, mp_configure_advanced 0x00291CF0). */
static int byte_shared(int i, int b)
{
    static const uint8_t kind[6] = {4, 1, 3, 2, 5, 6};
    if (b == 0)
        return 0;
    if (b >= 9 && b <= 14)
        return map_has_kind(i, kind[b - 9]);
    return 1;
}

/* ---- 1. the profile's map records ---- */

/* Map i's record in the profile (mp_map_record_find's own match: the level's name), 0 = none. */
static uint32_t rec_of(uint32_t prof, int i)
{
    const uint32_t arr = MEM32(prof + 0x10u), lvl = MEM32(0x00776F20u + 0x28u * (uint32_t)i);
    const int32_t cnt = (int32_t)MEM32(prof + 0x18u);
    const uint32_t name = lvl < 0x100u ? MEM32(0x0069CF90u + 4u * lvl) : 0;
    if (!arr || cnt <= 0 || cnt > 64 || !name)
        return 0;
    const char *want = (const char *)XBOX_PTR(name);
    if (strnlen(want, 20) >= 20)
        return 0;
    for (int k = 0; k < cnt; k++) {
        const uint32_t r = arr + REC_SIZE * (uint32_t)k;
        if (!strncmp((const char *)XBOX_PTR(r + BLK), want, 20))
            return r;
    }
    return 0;
}

static void blk_read(uint32_t r, uint8_t *out)
{
    for (int b = 0; b < BLK; b++)
        out[b] = MEM8(r + (uint32_t)b);
}

static uint32_t s_prof;                 /* the profile the state below belongs to (0 = none yet) */
static uint8_t s_blk[BLK];              /* the shared block (byte 0 unused: s_want) */
static int s_want = MOST_ANY;           /* Max# Players wanted; a map gets min(this, its most) */
static uint32_t s_last;                 /* the record handed out last (0 = none) */
static int s_last_map;
static uint8_t s_snap[BLK];             /* what s_last held when handed out */

static int alike(int i, int j, uint8_t v[][BLK])
{
    for (int b = 1; b < BLK; b++)
        if (byte_shared(i, b) && byte_shared(j, b) && v[i][b] != v[j][b])
            return 0;
    return 1;
}

/* The shared block from the profile's records (its first lookup). 0 = no records. */
static int mpcfg_take(uint32_t prof)
{
    const int n = map_count();
    uint32_t r[MAPS_MAX];
    uint8_t v[MAPS_MAX][BLK];
    int agree[MAPS_MAX], have = 0, best = -1, src = -1;
    const char *why;
    for (int i = 0; i < n; i++) {
        r[i] = rec_of(prof, i);
        if (r[i]) {
            blk_read(r[i], v[i]);
            have++;
        }
    }
    if (!have)
        return 0;
    for (int i = 0; i < n; i++) {
        agree[i] = 0;
        if (!r[i])
            continue;
        for (int j = 0; j < n; j++)
            if (r[j] && alike(i, j, v))
                agree[i]++;
        if (best < 0 || agree[i] > agree[best])
            best = i;
    }
    if (agree[best] == have) {
        src = best;
        why = "all alike";
    } else if (agree[best] == have - 1) {
        for (int i = 0; i < n; i++)
            if (r[i] && !alike(i, best, v))
                src = i;
        why = "the one changed last";
    } else {
        if (r[0] && v[0][0x15])
            src = 0;
        for (int i = 0; src < 0 && i < n; i++)
            if (r[i] && v[i][0x15])
                src = i;
        if (src < 0)
            src = r[0] ? 0 : best;
        why = "per map before (first saved map)";
    }
    memcpy(s_blk, v[src], BLK);
    /* A class the source map lacks: its ban from a map that has the class (the agreeing ones first). */
    for (int b = 9; b <= 14; b++) {
        if (byte_shared(src, b))
            continue;
        int from = -1;
        for (int j = 0; j < n && from < 0; j++)
            if (r[j] && byte_shared(j, b) && alike(j, best, v))
                from = j;
        for (int j = 0; j < n && from < 0; j++)
            if (r[j] && byte_shared(j, b))
                from = j;
        if (from >= 0)
            s_blk[b] = v[from][b];
    }
    /* Max# Players: at its map's most, the others may want more. */
    s_want = v[src][0];
    if (s_want >= map_most(src)) {
        s_want = MOST_ANY;
        for (int j = 0; j < n; j++)
            if (r[j] && map_most(j) > map_most(src)) {
                s_want = v[j][0] < map_most(j) ? v[j][0] : MOST_ANY;
                break;
            }
    }
    if (s_want < 2)
        s_want = MOST_ANY;
    fprintf(stderr, "[MPCFG] profile %08X: %d map records, the shared settings from map %d (%s), players %d\n",
            prof, have, src, why, s_want);
    return 1;
}

/* What changed in the record handed out last goes into the shared block. */
static void mpcfg_capture(uint32_t prof)
{
    uint8_t cur[BLK];
    if (!s_last || s_last != rec_of(prof, s_last_map))
        return;
    blk_read(s_last, cur);
    for (int b = 0; b < BLK; b++) {
        if (cur[b] == s_snap[b])
            continue;
        if (b == 0) {
            if (cur[0] < 2)
                continue;
            s_want = cur[0] >= map_most(s_last_map) ? MOST_ANY : cur[0];
        } else if (byte_shared(s_last_map, b)) {
            s_blk[b] = cur[b];
        } else {
            continue;
        }
        if (s_log)
            fprintf(stderr, "[MPCFG] map %d: +0x%02X %u -> %u (for every map)\n", s_last_map, b, s_snap[b],
                    cur[b]);
    }
}

/* The shared block into every map's record. */
static void mpcfg_spread(uint32_t prof)
{
    const int n = map_count();
    for (int i = 0; i < n; i++) {
        const uint32_t r = rec_of(prof, i);
        if (!r)
            continue;
        const int most = map_most(i), w = s_want < most ? s_want : most;
        if (MEM8(r) != (uint8_t)w)
            MEM8(r) = (uint8_t)w;
        for (int b = 1; b < BLK; b++)
            if (byte_shared(i, b) && MEM8(r + (uint32_t)b) != s_blk[b])
                MEM8(r + (uint32_t)b) = s_blk[b];
    }
}

void mpcfg_record_seen(uint32_t prof, int32_t map, uint32_t rec, uint32_t caller)
{
    map = cmap_map_donor(map);
    if (!mpcfg_on() || !prof || map < 0 || map >= map_count() || rec != rec_of(prof, map))
        return;
    if (prof != s_prof) {
        s_last = 0;
        if (!mpcfg_take(prof))
            return;
        s_prof = prof;
    } else {
        mpcfg_capture(prof);
    }
    mpcfg_spread(prof);
    s_last = rec;
    s_last_map = map;
    blk_read(rec, s_snap);
    (void)caller;
}

int mpcfg_block_read(uint32_t prof, int map, uint8_t out[26])
{
    uint32_t rec;
    map = cmap_map_donor(map);          /* a custom map's settings: presets could not be saved or loaded there (2026-12-31) */
    rec = prof && map >= 0 && map < map_count() ? rec_of(prof, map) : 0u;
    if (!rec)
        return 0;
    mpcfg_record_seen(prof, map, rec, 0u);
    blk_read(rec, out);
    for (int b = 1; b < BLK; b++)
        if (mpcfg_on() && prof == s_prof && !byte_shared(map, b))
            out[b] = s_blk[b];          /* a class this map lacks: the other maps' choice */
    return 1;
}

int mpcfg_block_write(uint32_t prof, int map, const uint8_t in[26], uint32_t mask)
{
    uint32_t rec;
    map = cmap_map_donor(map);
    rec = prof && map >= 0 && map < map_count() ? rec_of(prof, map) : 0u;
    if (!rec)
        return 0;
    mpcfg_record_seen(prof, map, rec, 0u);      /* what the rows changed until now is taken first */
    for (int b = 1; b < BLK; b++) {
        if (!(mask >> b & 1u))
            continue;
        if (mpcfg_on() && prof == s_prof)
            s_blk[b] = in[b];
        if (byte_shared(map, b))
            MEM8(rec + (uint32_t)b) = in[b];
    }
    if (mpcfg_on() && prof == s_prof) {
        mpcfg_spread(prof);
        blk_read(rec, s_snap);          /* ours, not a row's change */
    }
    return 1;
}

/* ---- 2. Dumbots' bot setups ---- */

uint32_t mpcfg_bots_key(int32_t map)
{
    map = cmap_map_donor(map);
    return mpcfg_on() && map >= 0 && map < map_count() ? 0u : (uint32_t)map;
}

static uint32_t team_vec(uint32_t p, int t)
{
    return p + (t ? 0x2B4u : 0x2A4u);
}

static int team_len(uint32_t p, int t)
{
    const uint32_t v = team_vec(p, t), b = MEM32(v + 4u), e = MEM32(v + 8u);
    return b && e >= b ? (int)((e - b) / 4u) : 0;
}

static int s_fit_map = -1;              /* the map the working copy was fitted to at its last load, -1 = none */
static int s_fit_n[2], s_fit_to_n[2];   /* the shared teams before the fitting, and after */
static uint32_t s_fit_from[2][KINDS_MAX], s_fit_to[2][KINDS_MAX];
static uint8_t s_fit_bots;              /* the shared +0x295 (bots) and +0x29C (most bots) */
static uint32_t s_fit_most;
static uint32_t s_save_entry;           /* the shared entry while a save on a fitted map runs */
static int s_save_same;                 /* that save's teams are as fitted (not changed on that map) */

static void team_copy(uint32_t p, uint32_t out[2][KINDS_MAX], int n[2])
{
    for (int t = 0; t < 2; t++) {
        const uint32_t b = MEM32(team_vec(p, t) + 4u);
        n[t] = team_len(p, t);
        for (int k = 0; k < n[t] && k < KINDS_MAX; k++)
            out[t][k] = MEM32(b + 4u * (uint32_t)k);
    }
}

void mpcfg_bots_loaded(int32_t map)
{
    static int32_t s_load_map = -2, s_load_own;     /* the map list reloads every frame: log a map's fitting once */
    const int own = cmap_map_players(map);          /* a custom map's own "Most players", bots too (until 2026-12-30 its rules' map's: always 15 bots) */
    map = cmap_map_donor(map);
    const uint32_t p = BOTS_WORK;
    const int first = map != s_load_map || own != s_load_own;
    s_load_map = map;
    s_load_own = own;
    s_fit_map = -1;
    if (!mpcfg_on() || !MEM32(0x00776BE0u) || map < 0 || map >= map_count())
        return;
    if (team_len(p, 0) > KINDS_MAX || team_len(p, 1) > KINDS_MAX)
        return;
    team_copy(p, s_fit_from, s_fit_n);
    s_fit_bots = MEM8(p + 0x295u);
    s_fit_most = MEM32(p + 0x29Cu);

    int swapped = 0, cut = 0, n[2] = {s_fit_n[0], s_fit_n[1]};
    const int most = (own ? own : map_most(map)) - 1;
    int stand_in = 2;                   /* a Grunt (every map has them), else the first kind the map has */
    for (int k = 1; k <= 6 && !map_has_kind(map, stand_in); k++)
        if (map_has_kind(map, k))
            stand_in = k;
    for (int t = 0; t < 2; t++) {
        const uint32_t b = MEM32(team_vec(p, t) + 4u);
        for (int k = 0; k < n[t]; k++) {
            const uint32_t a = b + 4u * (uint32_t)k, kind = MEM32(a);
            if (kind >= 1 && kind <= 6 && !map_has_kind(map, (int)kind)) {
                MEM32(a) = (uint32_t)stand_in;
                swapped++;
            }
        }
    }
    while (n[0] + n[1] > most) {
        int t = n[1] < n[0] ? 0 : 1;
        if (!n[t])
            t ^= 1;
        MEM32(team_vec(p, t) + 8u) -= 4u;
        n[t]--;
        cut++;
    }
    if (cut)
        MEM8(p + 0x295u) = (uint8_t)(n[0] + n[1] > 15 ? 15 : n[0] + n[1]);
    const int most_moved = (int32_t)MEM32(p + 0x29Cu) != most;
    if (most_moved)
        MEM32(p + 0x29Cu) = (uint32_t)most;   /* the Team Generator adds up to this */
    if (!swapped && !cut && !most_moved)
        return;                         /* fits as it is */
    team_copy(p, s_fit_to, s_fit_to_n);
    s_fit_map = map;
    if (s_log && first)
        fprintf(stderr, "[MPCFG] bots for map %d: %d + %d -> %d + %d (%d dropped, %d made %d), most %d\n", map,
                s_fit_n[0], s_fit_n[1], n[0], n[1], cut, swapped, stand_in, most);
}

static uint32_t bots_entry(uint32_t ctx, uint32_t key)
{
    const uint32_t b = MEM32(BOTS_LIST), e = MEM32(BOTS_LIST + 4u);
    if (!b || e < b || (e - b) / BOTS_ENTRY > 64u)
        return 0;
    for (uint32_t a = b; a + BOTS_ENTRY <= e; a += BOTS_ENTRY)
        if (MEM32(a) == ctx && MEM32(a + 4u) == key)
            return a;
    return 0;
}

void mpcfg_bots_save_begin(int32_t map)
{
    map = cmap_map_donor(map);
    uint32_t now[2][KINDS_MAX];
    int n[2];
    s_save_entry = 0;
    if (!mpcfg_on() || s_fit_map < 0 || map != s_fit_map)
        return;
    s_save_entry = bots_entry(MEM32(0x00776BE0u), mpcfg_bots_key(map));
    team_copy(BOTS_WORK, now, n);
    s_save_same = n[0] == s_fit_to_n[0] && n[1] == s_fit_to_n[1] &&
                  !memcmp(now[0], s_fit_to[0], 4u * (size_t)n[0]) &&
                  !memcmp(now[1], s_fit_to[1], 4u * (size_t)n[1]);
}

void mpcfg_bots_save_end(int32_t map)
{
    map = cmap_map_donor(map);
    const uint32_t entry = s_save_entry;
    int put_back = 0;
    s_save_entry = 0;
    if (!entry)
        return;
    const uint32_t p = entry + 8u;
    if (s_save_same) {
        /* Teams not changed on this map: the shared teams back. The save shrank or rewrote them in their own
         * buffers (the vector assign 0x002274D0 keeps a buffer that is big enough), so they fit there. */
        put_back = 1;
        for (int t = 0; t < 2; t++) {
            const uint32_t v = team_vec(p, t), b = MEM32(v + 4u), cap = MEM32(v + 12u);
            if (!s_fit_n[t])
                continue;
            if (!b || b + 4u * (uint32_t)s_fit_n[t] > cap) {
                put_back = 0;
                fprintf(stderr, "[MPCFG] bots for map %d: team %d could not be put back (no room)\n", map, t);
                continue;
            }
            for (int k = 0; k < s_fit_n[t]; k++)
                MEM32(b + 4u * (uint32_t)k) = s_fit_from[t][k];
            MEM32(v + 8u) = b + 4u * (uint32_t)s_fit_n[t];
        }
        if (put_back)
            MEM8(p + 0x295u) = s_fit_bots;
    }
    MEM32(p + 0x29Cu) = s_fit_most;     /* the shared entry keeps the bigger maps' most */
    if (s_log)
        fprintf(stderr, "[MPCFG] bots saved on map %d: %s\n", map,
                put_back ? "the shared teams kept (teams not changed here)"
                         : s_save_same ? "teams as fitted (put back failed)" : "this map's teams for every map");
}
