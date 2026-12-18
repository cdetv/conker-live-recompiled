/* The console's `spawns` (--debug; to-do 474, the user 2026-12-17: "We need to go through each spawn one by one / give
 * me commands to do so, a lot are buggy/ broken. ... I would prefer having a debug command to check each spawn manually
 * vs you doing it so I can just give you a list of broken spawn. No clip would help too").
 *
 * On a multiplayer map (a local match): every spot a player may spawn at, one after the other: our own of Free for All /
 * Gun Game (game_modes.c's spots, `ffaspots`' numbers) and then the map's own spawn points ([0x0084A220], closed ones
 * too). The player is put there as a spawn puts them (place and facing) with noclip on, and a panel names the spot: its
 * number, its kind, the ground under it. The arrow keys or the D-pad step (left / right), mark it as broken
 * (down) and go back to it (up); Page Up / Page Down or `spawns map <n>` load another map (an empty Free for All match).
 * The marks go to spawn_marks.txt in the save folder at once, so the list is there for the fixes. */
#include <windows.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "spawn_tour.h"
#include "game_modes.h"
#include "net_rules.h"
#include "settings.h"
#include "warp.h"

#define LEVEL        0x007FA1F8u
#define LOADING      0x007819D6u        /* a level request under way */
#define MP_FLAG      0x007819D5u        /* u8: a multiplayer match */
#define SESSION      0x00863D08u        /* 3 = in a match */
#define CHARS        0x0084A5F8u        /* player 1 is the first character */
#define PAUSED       0x007FA275u        /* u8: the pause menu is up (its D-pad and arrow keys) */
#define MP_MENUS     0x46u              /* the multiplayer menus' level */
#define MAP_LEVEL0   0x4Bu              /* map 0's level; the eight follow each other */
#define NMAPS        8
#define MAX_SPOTS    144
#define MAX_MARKS    512
#define PLACE_FRAMES 10                 /* as tp: the player's next step undoes a single write */
#define MENUS_MS     1000u              /* the multiplayer menus' Welcome page up before the first map is asked for */
#define LOAD_MS      60000u
#define GROUND_NEAR  30.0f              /* the wall test's ray is thick: standing on a floor reads about -12 */
#define GROUND_FAR   150.0f

extern int conker_CamWallRay(const float from[3], float to[3]);      /* recomp_manual.c */

static const char *const map_names[NMAPS] = {
    "Beach Dead", "Fortress Deux", "Castle von Tedistein", "A Bridge Too Narrow",
    "Three Towers", "Doon", "T.M.S. Spamono", "The Ditch",
};

typedef struct {
    int ours, idx;                      /* ours: the spot's number in game_modes.c; else the map's record */
    float p[3], heading;
    uint8_t yaw;
    int side;                           /* the map's own: 0 SHC, 1 Tediz, 2 both, 3 closed */
    char name[33];
} Entry;

typedef struct {
    uint32_t level;
    int ours, idx;
    float p[3];
    char name[33], note[80];
} Mark;

/* Everything below is the game thread's, but for s_view, s_spot / s_n and s_mark / s_nmark (read by the console and the
 * overlay under the lock) and the asks. */
static volatile LONG s_lock;
static Entry s_spot[MAX_SPOTS];
static int s_n;
static Mark s_mark[MAX_MARKS];
static int s_nmark, s_marks_read;
static SpawnTourView s_view;
static volatile LONG s_view_up, s_on;

static volatile LONG s_ask = -1, s_ask_n;       /* the console's and the keys' last ask */
static char s_ask_note[80];

enum { ST_OFF, ST_MENUS, ST_LOAD, ST_ON };
static int s_state, s_cur, s_map, s_left, s_want, s_measure;
static int s_turn = -1;                         /* `spawns turn`: that yaw byte instead of the spot's, till the next step */
static int s_load_seen;                         /* the level request was seen under way */
static uint32_t s_level;
static DWORD s_t, s_spots_t;
static int s_no_ground;                         /* none within 3000 under the spot */
static float s_ground;                          /* how far under it the ground is */
static int s_wet;                               /* the spot is under water */

static void lock(void)
{
    while (InterlockedCompareExchange(&s_lock, 1, 0) != 0)
        Sleep(0);
}

static void unlock(void)
{
    InterlockedExchange(&s_lock, 0);
}

static int ptr_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static const char *map_of(uint32_t level)
{
    return level >= MAP_LEVEL0 && level < MAP_LEVEL0 + NMAPS ? map_names[level - MAP_LEVEL0] : "?";
}

/* ---- the marks (spawn_marks.txt) ---------------------------------------------------------------- */

static void marks_path(char *path, size_t size)
{
    snprintf(path, size, "%s\\spawn_marks.txt", settings_save_dir());
}

static char *next_field(char **at)
{
    char *s = *at, *e;
    if (!s)
        return "";
    e = strchr(s, '|');
    if (e)
        *e++ = 0;
    *at = e;
    while (*s == ' ')
        s++;
    for (e = s + strlen(s); e > s && (e[-1] == ' ' || e[-1] == '\n' || e[-1] == '\r'); e--)
        e[-1] = 0;
    return s;
}

static void marks_read(void)
{
    char path[MAX_PATH], line[320];
    FILE *f;
    if (s_marks_read)
        return;
    s_marks_read = 1;
    marks_path(path, sizeof path);
    if (fopen_s(&f, path, "r") || !f)
        return;
    lock();
    while (s_nmark < MAX_MARKS && fgets(line, sizeof line, f)) {
        Mark *m = &s_mark[s_nmark];
        char *at = line, *kind;
        int i;
        if (line[0] == ';' || line[0] == '\n')
            continue;
        kind = next_field(&at);
        for (i = 0; i < NMAPS && strcmp(kind, map_names[i]); i++)
            ;
        if (i == NMAPS)
            continue;
        memset(m, 0, sizeof *m);
        m->level = MAP_LEVEL0 + (uint32_t)i;
        kind = next_field(&at);
        m->ours = !strncmp(kind, "ours", 4);
        if (sscanf_s(kind, m->ours ? "ours %d" : "map %d", &m->idx) != 1
            || sscanf_s(next_field(&at), "%f %f %f", &m->p[0], &m->p[1], &m->p[2]) != 3)
            continue;
        strncpy_s(m->name, sizeof m->name, next_field(&at), _TRUNCATE);
        strncpy_s(m->note, sizeof m->note, next_field(&at), _TRUNCATE);
        s_nmark++;
    }
    unlock();
    fclose(f);
}

static void mark_line(const Mark *m, char *out, size_t size)
{
    snprintf(out, size, "%s | %s %d | %.0f %.0f %.0f | %s | %s", map_of(m->level), m->ours ? "ours" : "map", m->idx,
             m->p[0], m->p[1], m->p[2], m->name, m->note);
}

static void marks_write(void)
{
    char path[MAX_PATH], line[320];
    FILE *f;
    int i;
    marks_path(path, sizeof path);
    if (fopen_s(&f, path, "w") || !f) {
        fprintf(stderr, "[SPAWNS] could not write %s\n", path);
        return;
    }
    fputs("; Spawn spots marked as broken (console: spawns): map | ours / map and its number | x y z | name | note\n", f);
    for (i = 0; i < s_nmark; i++) {
        mark_line(&s_mark[i], line, sizeof line);
        fprintf(f, "%s\n", line);
    }
    fclose(f);
}

static int mark_of(uint32_t level, const Entry *e)
{
    int i;
    for (i = 0; i < s_nmark; i++)
        if (s_mark[i].level == level && s_mark[i].ours == e->ours && s_mark[i].idx == e->idx
            && fabsf(s_mark[i].p[0] - e->p[0]) < 3.0f && fabsf(s_mark[i].p[2] - e->p[2]) < 3.0f)
            return i;
    return -1;
}

/* Marks the current spot; marked already: the new note, or with none the mark goes. */
static void mark_toggle(const char *note)
{
    const Entry *e = &s_spot[s_cur];
    char line[320];
    int i = mark_of(s_level, e);
    lock();
    if (i >= 0 && !note[0]) {
        s_mark[i] = s_mark[--s_nmark];
        i = -1;
    } else {
        if (i < 0 && s_nmark < MAX_MARKS) {
            i = s_nmark++;
            memset(&s_mark[i], 0, sizeof s_mark[i]);
            s_mark[i].level = s_level;
            s_mark[i].ours = e->ours;
            s_mark[i].idx = e->idx;
            memcpy(s_mark[i].p, e->p, sizeof e->p);
            strncpy_s(s_mark[i].name, sizeof s_mark[i].name, e->name, _TRUNCATE);
        }
        if (i >= 0 && note[0])
            strncpy_s(s_mark[i].note, sizeof s_mark[i].note, note, _TRUNCATE);
    }
    unlock();
    if (i >= 0) {
        mark_line(&s_mark[i], line, sizeof line);
        fprintf(stderr, "[SPAWNS] marked broken: spot %d: %s\n", s_cur + 1, line);
    } else
        fprintf(stderr, "[SPAWNS] spot %d of %s: the mark taken off\n", s_cur + 1, map_of(s_level));
    marks_write();
}

/* ---- the list ------------------------------------------------------------------------------------ */

/* The map's spots, made again every second: our own come in with the bots' routes, and the game opens and closes its
 * points during a match. */
static void list_make(void)
{
    static Entry made[MAX_SPOTS];
    int n = 0, i, k;
    for (i = 0; n < MAX_SPOTS && i < gm_spot_count(); i++) {
        Entry *e = &made[n];
        memset(e, 0, sizeof *e);
        e->ours = 1;
        e->idx = i;
        if (!gm_spot_get(i, &e->p[0], &e->p[1], &e->p[2], &e->heading))
            break;
        e->yaw = gm_spot_yaw(i);
        strcpy_s(e->name, sizeof e->name, "ours");
        n++;
    }
    for (i = 0; n < MAX_SPOTS && i < gm_point_count(); i++) {
        Entry *e = &made[n];
        memset(e, 0, sizeof *e);
        e->idx = i;
        if (!gm_point_get(i, e->p, &e->heading, &e->yaw, &e->side, e->name, sizeof e->name))
            break;
        for (k = 0; e->name[k]; k++)
            if (!isprint((unsigned char)e->name[k]) || e->name[k] == '|')
                e->name[k] = '?';
        n++;
    }
    lock();
    memcpy(s_spot, made, sizeof made[0] * (size_t)n);
    s_n = n;
    unlock();
    s_spots_t = GetTickCount();
}

static const char *side_name(int side)
{
    return side == 0 ? "the SHC side's" : side == 1 ? "the Tediz side's" : side == 2 ? "both sides'"
           : "closed now (nobody spawns here)";
}

static void entry_kind(const Entry *e, char *out, size_t size)
{
    if (e->ours)
        snprintf(out, size, "Ours (Free for All / Gun Game), number %d", e->idx);
    else
        snprintf(out, size, "The map's own, number %d: %s, %s", e->idx, e->name[0] ? e->name : "no name",
                 side_name(e->side));
}

/* ---- the player -------------------------------------------------------------------------------- */

static uint32_t player(void)
{
    const uint32_t c = MEM32(CHARS);
    return ptr_ok(c) && ptr_ok(MEM32(c + 0x568u)) ? c : 0;
}

static int alive(void)
{
    const uint32_t c = player();
    return c && MEM32(MEM32(c + 0x568u) + 0x204u) == 0u && (int16_t)MEM16(c + 0x3AEu) > 0;
}

/* A local match on a map is up and its player there. */
static int in_match(void)
{
    const uint32_t lv = MEM32(LEVEL);
    return MEM8(MP_FLAG) && MEM32(SESSION) == 3u && !MEM8(LOADING) && lv >= MAP_LEVEL0 && lv < MAP_LEVEL0 + NMAPS
           && !net_rules_networked() && player();
}

static void place_start(void)
{
    s_want = 1;
    s_no_ground = 0;
    s_ground = 0.0f;
    s_wet = 0;
}

/* What is under the spot, once the player stands there (the camera's wall test: it misses a lift's floor, T.M.S. Spamono's
 * airlock). */
static void measure(void)
{
    const Entry *e = &s_spot[s_cur];
    const uint32_t c = player();
    float from[3], to[3];
    char kind[128];
    from[0] = e->p[0]; from[1] = e->p[1] + 40.0f; from[2] = e->p[2];
    to[0] = e->p[0]; to[1] = e->p[1] - 3000.0f; to[2] = e->p[2];
    s_no_ground = !conker_CamWallRay(from, to);
    s_ground = s_no_ground ? 0.0f : e->p[1] - to[1];
    s_wet = c && MEMF(c + 0x228u) > e->p[1] + 60.0f && MEMF(c + 0x228u) < 9000.0f;
    entry_kind(e, kind, sizeof kind);
    fprintf(stderr, "[SPAWNS] spot %d of %d on %s: %s: %.0f %.0f %.0f facing %.0f, %s %.0f below%s\n", s_cur + 1,
            s_n, map_of(s_level), kind, e->p[0], e->p[1], e->p[2], e->heading, s_no_ground ? "NO GROUND" : "ground",
            s_ground, s_wet ? ", under water" : "");
}

static void place_frame(void)
{
    if (s_want && alive()) {
        s_want = 0;
        s_left = PLACE_FRAMES;
        s_measure = 1;
        conker_SetNoclip(1);
    }
    if (s_left <= 0 || !alive())
        return;
    s_left--;
    gm_place_player(s_spot[s_cur].p, s_turn >= 0 ? (uint8_t)s_turn : s_spot[s_cur].yaw);
    conker_NoclipStill();
    if (!s_left && s_measure) {
        s_measure = 0;
        measure();
    }
}

/* ---- the panel ----------------------------------------------------------------------------------- */

static void view_make(void)
{
    SpawnTourView v;
    memset(&v, 0, sizeof v);
    if (s_state == ST_MENUS || s_state == ST_LOAD) {
        v.loading = 1;
        snprintf(v.title, sizeof v.title, "Spawn spots: loading %s...", map_names[s_map]);
    } else {
        const Entry *e = &s_spot[s_cur];
        const int m = mark_of(s_level, e);
        snprintf(v.title, sizeof v.title, "Spot %d of %d   %s", s_cur + 1, s_n, map_of(s_level));
        entry_kind(e, v.kind, sizeof v.kind);
        if (!alive())
            snprintf(v.where, sizeof v.where, "You are dead: respawn first, then you are put there");
        else
            snprintf(v.where, sizeof v.where, "%.0f %.0f %.0f, facing %.0f (you look %.0f)%s", e->p[0], e->p[1],
                     e->p[2], e->heading, gm_player_looks(), s_wet ? ", under water" : "");
        if (!s_want && !s_measure) {
            if (s_no_ground)
                strcat_s(v.where, sizeof v.where, ", no ground seen below it");
            else if (s_ground > GROUND_NEAR)
                snprintf(v.where + strlen(v.where), sizeof v.where - strlen(v.where), ", ground %.0f below it", s_ground);
            v.bad = s_no_ground || s_ground > GROUND_FAR;
        }
        if (m >= 0) {
            v.marked = 1;
            snprintf(v.note, sizeof v.note, "MARKED BROKEN%s%s", s_mark[m].note[0] ? ": " : "", s_mark[m].note);
        }
        snprintf(v.keys, sizeof v.keys, "Arrow keys or D-pad: Left / Right previous / next spot, Down mark as broken, "
                 "Up back to the spot\nPage Up / Page Down: another map.  Noclip is %s (Z or RB + A)",
                 conker_Noclip() ? "ON" : "OFF");
    }
    lock();
    s_view = v;
    unlock();
    InterlockedExchange(&s_view_up, 1);
}

int spawn_tour_view(SpawnTourView *v)
{
    if (!s_view_up)
        return 0;
    lock();
    *v = s_view;
    unlock();
    return 1;
}

/* ---- asks ---------------------------------------------------------------------------------------- */

int spawn_tour_on(void)
{
    return s_on != 0;
}

const char *spawn_tour_refused(int what, int n)
{
    if (!g_xbox_mem_offset)
        return "The game is not up yet";
    if (net_rules_networked())
        return "Not in a System Link or online game";
    if (what == TOUR_MAP) {
        const uint32_t lv = MEM32(LEVEL);
        if (n < 0 || n >= NMAPS)
            return "spawns map <0-7>";
        if (lv != 0x1Du && lv != MP_MENUS && !MEM8(MP_FLAG))
            return "Go to the main menu first";
        return NULL;
    }
    if (what == TOUR_STOP)
        return s_on ? NULL : "Not stepping through spawn spots";
    if (what == TOUR_MARK && s_state != ST_ON)
        return "Type spawns first";
    if (!in_match())
        return "Not on a multiplayer map (spawns map <0-7> loads one: 0 Beach Dead, 1 Fortress Deux, 2 Castle von "
               "Tedistein, 3 A Bridge Too Narrow, 4 Three Towers, 5 Doon, 6 T.M.S. Spamono, 7 The Ditch)";
    if (what == TOUR_TURN && (n < 0 || n >= 360))
        return "The heading is 0-359 degrees";
    if (what == TOUR_GO && (n < 0 || n >= s_n))
        return s_n ? "No spot of that number (spawns list)" : "Type spawns first";
    return NULL;
}

void spawn_tour_ask(int what, int n, const char *note)
{
    lock();
    strncpy_s(s_ask_note, sizeof s_ask_note, note ? note : "", _TRUNCATE);
    s_ask_n = n;
    s_ask = what;
    unlock();
}

int spawn_tour_list(int i, char *out, size_t size)
{
    char kind[128];
    int ok = 0, m;
    if (!g_xbox_mem_offset)
        return 0;
    lock();
    if (i >= 0 && i < s_n) {
        entry_kind(&s_spot[i], kind, sizeof kind);
        m = mark_of(s_level, &s_spot[i]);
        snprintf(out, size, "%d%s  %s: %.0f %.0f %.0f", i + 1, m >= 0 ? " BROKEN" : "", kind, s_spot[i].p[0],
                 s_spot[i].p[1], s_spot[i].p[2]);
        ok = 1;
    }
    unlock();
    return ok;
}

int spawn_tour_marks(int i, char *out, size_t size)
{
    int ok = 0;
    marks_read();
    lock();
    if (i >= 0 && i < s_nmark) {
        mark_line(&s_mark[i], out, size);
        ok = 1;
    }
    unlock();
    return ok;
}

int spawn_tour_key(int vk)
{
    int what, n = 0;
    if (!s_on || MEM8(PAUSED))
        return 0;
    switch (vk) {
    case VK_LEFT:  what = TOUR_PREV; break;
    case VK_RIGHT: what = TOUR_NEXT; break;
    case VK_UP:    what = TOUR_BACK; break;
    case VK_DOWN:  what = TOUR_MARK; break;
    case VK_PRIOR: what = TOUR_MAP_STEP; n = -1; break;
    case VK_NEXT:  what = TOUR_MAP_STEP; n = 1; break;
    default:       return 0;
    }
    spawn_tour_ask(what, n, NULL);
    return 1;
}

void spawn_tour_pad(unsigned short *buttons)
{
    static unsigned was;
    const unsigned dpad = 0x000Fu;      /* up 1, down 2, left 4, right 8 */
    const unsigned now = *buttons & dpad, hit = now & ~was;
    if (!s_on || MEM8(PAUSED)) {
        was = now;                      /* held since before: nothing until let go */
        return;
    }
    was = now;
    *buttons = (unsigned short)(*buttons & ~dpad);
    if (hit)
        spawn_tour_ask(hit & 8u ? TOUR_NEXT : hit & 4u ? TOUR_PREV : hit & 1u ? TOUR_BACK : TOUR_MARK, 0, NULL);
}

/* ---- the frame ----------------------------------------------------------------------------------- */

static void tour_stop(const char *why)
{
    fprintf(stderr, "[SPAWNS] off: %s\n", why);
    s_state = ST_OFF;
    s_want = s_left = s_measure = 0;
    conker_MpEnterAsk(0);
    InterlockedExchange(&s_on, 0);
    InterlockedExchange(&s_view_up, 0);
    conker_SetNoclip(0);
}

static void map_start(int map)
{
    s_map = map;
    s_t = GetTickCount();
    s_want = s_left = s_measure = s_load_seen = 0;
    gm_tour_mode(1);                    /* an empty Free for All match, whatever the Gamemode row says */
    if (MEM8(MP_FLAG) || MEM32(LEVEL) == MP_MENUS) {
        s_state = ST_LOAD;
        conker_MpEmptyMatch(map);
    } else {
        s_state = ST_MENUS;
        conker_MpEnterAsk(1);
    }
    InterlockedExchange(&s_on, 1);
    fprintf(stderr, "[SPAWNS] %s asked for\n", map_names[map]);
}

static void tour_begin(void)
{
    s_state = ST_ON;
    s_level = MEM32(LEVEL);
    s_map = (int)(s_level - MAP_LEVEL0);
    s_cur = 0;
    s_turn = -1;
    list_make();
    InterlockedExchange(&s_on, 1);
    fprintf(stderr, "[SPAWNS] %s: %d spots (%d ours, %d the map's own)\n", map_of(s_level), s_n, gm_spot_count(),
            gm_point_count());
    if (s_n)
        place_start();
}

static void do_ask(int what, int n, const char *note)
{
    if (spawn_tour_refused(what == TOUR_MAP_STEP ? TOUR_MAP : what, what == TOUR_MAP_STEP ? 0 : n))
        return;
    if (s_state == ST_MENUS || s_state == ST_LOAD) {
        if (what == TOUR_STOP)
            tour_stop("asked");
        return;                         /* a map is on its way: one at a time */
    }
    switch (what) {
    case TOUR_STOP:
        tour_stop("asked");
        return;
    case TOUR_MAP:
        map_start(n);
        return;
    case TOUR_MAP_STEP:
        map_start((s_map + n + NMAPS) % NMAPS);
        return;
    case TOUR_START:
        tour_begin();
        return;
    default:
        break;
    }
    if (s_state != ST_ON)
        tour_begin();
    if (!s_n)
        return;
    s_turn = -1;
    switch (what) {
    case TOUR_TURN: s_turn = gm_heading_yaw((float)n); break;
    case TOUR_NEXT: s_cur = (s_cur + 1) % s_n; break;
    case TOUR_PREV: s_cur = (s_cur + s_n - 1) % s_n; break;
    case TOUR_GO:   s_cur = n < s_n ? n : s_n - 1; break;
    case TOUR_MARK: mark_toggle(note); return;
    default:        break;              /* back to it */
    }
    place_start();
}

void spawn_tour_frame(void)
{
    const DWORD now = GetTickCount();
    char note[80];
    int what, n;

    if (!g_xbox_mem_offset)
        return;
    lock();
    what = (int)s_ask;
    n = (int)s_ask_n;
    memcpy(note, s_ask_note, sizeof note);
    s_ask = -1;
    unlock();
    if (what >= 0) {
        marks_read();
        do_ask(what, n, note);
    }
    switch (s_state) {
    case ST_OFF:
        if (gm_tour_mode(-1) && MEM32(SESSION) != 3u && !MEM8(LOADING))
            gm_tour_mode(0);            /* that match is left: the Gamemode row's pick counts again */
        return;
    case ST_MENUS:
        if (!conker_MpWelcomeUp()) {
            s_spots_t = now;
            if (now - s_t > LOAD_MS) {
                tour_stop("the multiplayer menus' Welcome page never came up");
                return;
            }
            break;
        }
        if (now - s_spots_t >= MENUS_MS) {      /* the menus up for a moment */
            s_state = ST_LOAD;
            s_load_seen = 0;
            s_t = now;
            conker_MpEmptyMatch(s_map);
        }
        break;
    case ST_LOAD:
        if (MEM8(LOADING))
            s_load_seen = 1;
        if (now - s_t > LOAD_MS) {
            tour_stop("the map never came up");
            return;
        }
        if ((s_load_seen || now - s_t > 1500u) && in_match() && MEM32(LEVEL) == MAP_LEVEL0 + (uint32_t)s_map) {
            /* From the player's first frame: the match's own start spot may be one in the air or over lava (the user
             * 2026-12-18: "You might not have time to activate noclip at some spots"). Dead already: the tour begins all
             * the same, its panel says to respawn. Ours come in with the bots' routes, a moment after that frame. */
            if (alive())
                conker_SetNoclip(1);
            if (gm_spot_count() > 0 || now - s_t > 20000u)
                tour_begin();
        }
        break;
    case ST_ON:
        if (!in_match() || MEM32(LEVEL) != s_level) {
            tour_stop("the match is over");
            return;
        }
        if (now - s_spots_t > 1000u) {
            list_make();
            if (s_cur >= s_n)
                s_cur = s_n ? s_n - 1 : 0;
        }
        if (!s_n)
            break;
        place_frame();
        break;
    default:
        break;
    }
    view_make();
}
