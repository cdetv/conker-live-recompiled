/*
 * Custom multiplayer maps (to-do 444): a story level's world as a map of the game's own multiplayer.
 *
 * A custom map is a text file (in maps\mp.berri or addons\maps\multi beside the program: src/map_files.c): a story level for its world, the original
 * multiplayer map whose rules it uses (the "donor" below), and where the spawns, flags, capture points, walls and the
 * bots' routes go. The match keeps the donor's level number, so the game runs it as that map; only the world comes from
 * the story level. In order below: the world swap, what a map's text adds at a load (locators, a task script's points,
 * story objects, deadly water, invisible walls), the map list and the rows in the game's map table, guards for the
 * game's bot code, and the story world's sky and lighting. The bot graph, made from the level's collision, is
 * custom_maps_nav.c.
 *
 * Off unless a custom map is picked. Its two level packages are the slimmed copies of src/caff_slim.c.
 */
#include <windows.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "map_files.h"
#include "map_picture.h"
#include "map_look.h"
#include "game_modes.h"
#include "ui_text.h"
#include "ladders.h"
#include "dive.h"
#include "caff_slim.h"
#include "asset_cut.h"
#include "berri_asset.h"
#include "custom_maps.h"
#include "story_kits.h"
#include "map_doors.h"
#include "map_list.h"
#include "custom_maps_int.h"
#include "swim_bots.h"

extern int caff_assets_has(const char *rel);    /* caff_redirect.c */

#define MAP_TABLE 0x00776F20u           /* 0x28 a map: +0 level, +8 -> info record */

#define WORLD_LEVELS 0x53                /* the levels a custom map can stand on: the story's, then the eight multiplayer maps from 0x4B on */
static int s_level = -1;                /* the level whose world is in, -1 none */
#define PART_MAX 48
static struct { char name[48]; int on, goal; } s_part[PART_MAX];      /* the "part" lines (parts_switch), and "goalpart": from that goal on */
static int s_npart;
static int part_line(const char *kw, const char *line);
static int goal_line(const char *kw, const char *line);
static void goals_reset(void);
static void cm_trim(char *s);
static void live_reset(void);
static void live_keep(const char *line, int lb);
static void live_base(int i, int rec, int n, uint32_t dst, int part);
static void live_frame(void);
static void parts_switch(void);
static int same_name(uint32_t at, const char *name);

/* ── A story level's world under the donor's rules ────────────────────────────────────────────────────────────────
 * The match keeps the donor's level number L (0x4B + map), so the game stays in multiplayer mode everywhere
 * ([0x007819D5] = level >= 0x4B, level_change_setup 0x002A95B0) and takes the donor's task script, text and settings by
 * its name ([0x0069CF90 + 4 L]). Only the world comes from the story level: level_resource_name 0x00064070 (the level
 * package, model, zones, lights, object list) answers the story level's name for L, and the donor's package is
 * registered beside it (package_list_add 0x002AA660) for its task, flag models and icons. The donor's surface is skipped
 * (it describes the donor's ground) and its bot graph is replaced by ours (custom_maps_nav.c). The sky and the lighting
 * setup, which would be the donor's too, are swapped at the end of this file. */
int cm_wm_on;                     /* a story world under the donor's rules */
uint32_t cm_wm_level;             /* L: the donor's level number */
static uint32_t s_wm_world;             /* the story level's name (guest pointer), e.g. "Windmill" */
static uint32_t s_wm_donor;             /* the donor's name (guest pointer), e.g. "MPFortress" */

static void own_lights(void);

/* level_resource_name's wrapper (recomp_manual.c): the story level's name for L, else 0. */
uint32_t cmap_level_name(uint32_t level)
{
    if (!cm_wm_on || level != cm_wm_level)
        return 0;
    if (MEM32(g_esp) == 0x000745D6u)    /* level_db_setup 0x000745B0: about to load the world, the collision and the lights */
        own_lights();
    return s_wm_world;
}

/* package_list_add's wrapper, after the level's own entry ("Level" = 0x0060100C, name):
 * the donor's name when that entry was the story world's, else 0. */
uint32_t cmap_donor_package(uint32_t folder, uint32_t name)
{
    if (!cm_wm_on || folder != 0x0060100Cu || name != s_wm_world || MEM32(0x007FA1F4u) != cm_wm_level || s_wm_world == s_wm_donor)
        return 0;
    fprintf(stderr, "[CMAP] level 0x%02X: package Level\\%s, then the donor's Level\\%s\n", cm_wm_level,
            (const char *)XBOX_PTR(s_wm_world), (const char *)XBOX_PTR(s_wm_donor));
    return s_wm_donor;
}

/* level_surface_load's wrapper: 1 = skip the donor's surface for this call (the name is
 * cleared around it: the game's own "no surface" branch, as on story levels). */
int cmap_surface_off(void)
{
    return cm_wm_on && MEM32(0x007FA1F4u) == cm_wm_level;
}

uint32_t cmap_donor_level(void)
{
    return cm_wm_on ? cm_wm_level : 0;
}

/* 1 = the match under way plays on a story level's world; which: cmap_story_level (6 = the Windmill, 0 = BullPaddock, -1 none). */
int cmap_custom_world(void)
{
    return cm_wm_on && s_level >= 0;
}

int cmap_story_level(void)
{
    return cmap_custom_world() ? s_level : -1;
}

/* 1, 2 = Level\<level> is the world's, the rules' package of the story-world match under way: its slimmed copy is wanted
 * (caff_redirect.c, at the package's open). */
int cmap_match_package(const char *level)
{
    if (s_wm_world == s_wm_donor)       /* Fortress Deux under its own rules: the one package, whole, as in its own match */
        return 0;
    return !cm_wm_on ? 0 : !_stricmp(level, (const char *)XBOX_PTR(s_wm_world)) ? (cm_wm_level == 0x51u ? 3 : cm_wm_level == 0x52u ? 4 : cm_wm_level == 0x4Du ? 5 : cm_wm_level == 0x4Fu ? 6 : 1) : !_stricmp(level, (const char *)XBOX_PTR(s_wm_donor)) ? 2 : 0;
}

static void cm_level_loading(int level);
static void text_read(void);

static void world_end(int level)
{
    if (cm_wm_on && (uint32_t)level != cm_wm_level) {
        fprintf(stderr, "[CMAP] level 0x%02X: the %s world under %s's rules ends\n", level,
                (const char *)XBOX_PTR(s_wm_world), (const char *)XBOX_PTR(s_wm_donor));
        cm_wm_on = 0;
        s_level = -1;
    }
}

/* The level `world` (a story level, or since 2026-12-27 one of the eight multiplayer ones, 0x4B to 0x52: a new map can start from them)
 * under the rules of the multiplayer level `rules`, from the next load on (0 = no such names). */
int cmap_world_set(int world, uint32_t rules)
{
    const uint32_t w = world >= 0 && world < WORLD_LEVELS ? MEM32(0x0069CF90u + 4u * (uint32_t)world) : 0;
    const uint32_t d = rules < 0x60u ? MEM32(0x0069CF90u + 4u * rules) : 0;
    cm_wm_on = 0;
    s_level = -1;
    if (!w || !va_ok(w) || !d || !va_ok(d))
        return 0;
    cm_wm_on = 1;
    s_level = world;
    cm_wm_level = rules;
    s_wm_world = w;
    s_wm_donor = d;
    return 1;
}

/* From the start of every level load (sub_002AADC0): the world swap's end, then the map's text (its spawns, water,
 * walls, routes) for this load. */
void cmap_level_loading(int level)
{
    world_end(level);
    text_read();
}

/* From the level change's entry (sub_002AA0C0_enter, recomp_manual.c), before it registers the level's packages
 * (0x002AABB0, then the load 0x002AADC0): a custom map picked in the map list puts its world in here (cm_level_loading).
 * The load's start is too late: the story world's package is never registered then, the load asks for
 * aid\level\Windmill\default.rbm on the disc and the game halts. */
void cmap_level_change(int level)
{
    world_end(level);
    cm_level_loading(level);
}

/* ── A level made bigger ("scale <k>": mini players) ────────────────────────────────────────────────────────────────
 * The user's idea of a "Rat Map" (the main menu's pub): the players look tiny because the level is k times as big. Players, weapons
 * and pieces of other levels keep their size, and everything the map's text places is in the units of the finished, big level.
 * Every level has a scale of its own ([0x0076FE14] -> its resource, +0x24; nine levels use one), which level_db_setup 0x000745B0
 * puts into the matrix 0x0076FE20. Nothing reads either before objects_level_init 0x0006B6C0, so we multiply both at that call's
 * entry: drawing, collision, every ray, the locators, spawns, push spheres and portals follow by themselves. In world units and so
 * multiplied here one by one: the zones (candle flames, sounds, kill zones), the things the zones file places, the light objects,
 * the story's own objects (levelbits_load), and in map_look.c the fog and the characters' light map. The resource is loaded anew
 * for every match, so once a load is enough. */
static float s_big = 1.0f;

float cmap_big(void)
{
    return cm_wm_on ? s_big : 1.0f;
}

/* ── The level's own lights ─────────────────────────────────────────────────────────────────────────────────────────────
 * The light objects light what isn't part of the level: players, weapons, pieces of other levels. level_db_setup 0x000745B0 asks the name
 * table [0x0069CF90 + 4 L] for their file, not level_resource_name, so a match on a story world had the rules map's (Fortress Deux's 62):
 * in the pub nothing of them is near and the players were black. For that call the table has the world's name (the user's yes, 2026-12-21).
 * Four levels have no lights file (looked for in all 61 packages) and the game halts without one: they keep the rules map's. */
static uint32_t s_name_was;             /* the rules map's name while the table has the world's, else 0 */

static void own_lights(void)
{
    static const char *const without[] = { "BootCutscene", "FrontendTable", "GenericCutscenes", "Training" };
    const uint32_t at = 0x0069CF90u + 4u * cm_wm_level;
    int i;
    for (i = 0; i < (int)(sizeof without / sizeof without[0]); i++)
        if (!_stricmp((const char *)XBOX_PTR(s_wm_world), without[i]))
            return;
    if (s_name_was)
        return;
    s_name_was = MEM32(at);
    MEM32(at) = s_wm_world;
}

static void own_lights_done(void)
{
    const uint32_t l = MEM32(0x008471F0u);
    if (!s_name_was)
        return;
    MEM32(0x0069CF90u + 4u * cm_wm_level) = s_name_was;
    s_name_was = 0;
    fprintf(stderr, "[CMAP] lights: the level's own, %u points, %u spots\n", va_ok(l) ? MEM32(l + 0xB0u) : 0u, va_ok(l) ? MEM32(l + 0xB8u) : 0u);
}

static void big_s16(uint32_t at, int n)
{
    int i;
    for (i = 0; i < n; i++)
        MEM16(at + 2u * (uint32_t)i) = (uint16_t)(int16_t)lrintf(fmaxf(-32767.0f, fminf(32767.0f, (float)(int16_t)MEM16(at + 2u * (uint32_t)i) * s_big)));
}

/* A list of light objects: place +0, reach +0x24, +0x28 how it fades (1 with the distance, 2 with its square). */
static void big_light_list(uint32_t list, uint32_t n, uint32_t size)
{
    uint32_t i, k;
    for (i = 0; va_ok(list) && i < n && i < 1024u; i++) {
        const uint32_t p = list + i * size;
        for (k = 0; k < 3u; k++)
            MEMF(p + 4u * k) *= s_big;
        MEMF(p + 0x24u) *= MEM32(p + 0x28u) == 2u ? s_big * s_big : s_big;
    }
}

static void big_level(void)
{
    const uint32_t res = MEM32(0x0076FE14u), l = MEM32(0x008471F0u);
    if (cmap_big() == 1.0f || !va_ok(res))
        return;
    MEMF(res + 0x24u) *= s_big;
    MEMF(0x0076FE20u) *= s_big;
    MEMF(0x0076FE34u) *= s_big;
    MEMF(0x0076FE48u) *= s_big;
    if (va_ok(l)) {
        big_light_list(MEM32(l + 0xB4u), MEM32(l + 0xB0u), 0x34u);
        big_light_list(MEM32(l + 0xBCu), MEM32(l + 0xB8u), 0x38u);
    }
    fprintf(stderr, "[CMAP] the level is %.2f times as big: its scale %.2f now\n", (double)s_big, (double)MEMF(res + 0x24u));
}

/* From sub_003C9480_enter: the level's zones are about to be set up (records of 0x78 bytes: +0 x y z, half width, height, half depth). */
static int s_nwarp;                     /* the map's own warps (below) */
static int s_nzone;                     /* ... and its ladders behind them, as they stand in the zones' list */

void cmap_zones(uint32_t rec, uint32_t n)
{
    uint32_t i;
    if (!cm_wm_on || MEM32(0x007FA1F4u) != cm_wm_level || !va_ok(rec))
        return;
    map_look_zones(rec, n);
    if (cmap_big() == 1.0f)
        return;
    for (i = (uint32_t)s_nzone; i < n && i < 4096u; i++)     /* (the map's own warps and ladders stand first, in the big level's units already) */
        big_s16(rec + i * 0x78u, 6);
}

/* From sub_0006C860's wrapper: the zones file's things stand in a list of n records ([0x008471E0], 0x48 bytes: +0 x y z, +0x20 scales). */
void cmap_placed(uint32_t n)
{
    const uint32_t list = MEM32(0x008471E0u);
    uint32_t i, k;
    if (cmap_big() == 1.0f || MEM32(0x007FA1F4u) != cm_wm_level || !va_ok(list))
        return;
    for (i = 0; i < n && i < 1024u; i++) {
        big_s16(list + i * 0x48u, 3);
        for (k = 0; k < 3u; k++)
            MEMF(list + i * 0x48u + 0x20u + 4u * k) *= s_big;
    }
}

/* ── New locators ("locadd <name> <x> <y> <z> [yaw [tilt]]") ─────────────────────────────────────────────────────────────
 * The spawns, their cameras and the flags are named places in the level's model. Ours go in before the game's readers
 * (mp_spawn_table_build 0x002B7A80, mp_objects_from_locators 0x002B6B60): the model's name list [[0x0076FE00] + 0x10]
 * (+0 count, +4 -> 12-byte entries {full name, 0, object}) gets a new array in our block with the old entries and ours;
 * each new object (0x2C bytes) holds the place in model units (world / level scale) twice and its angles in radians: the
 * yaw at +0x24, the tilt at +0x20 (+0x28 the lean; mp_spawn_camera_lookup 0x002B7740 -> 0x003ECE40 reads all three for
 * a respawn camera, Verified 2026-12-20). Both in degrees in the line. Names must be unique (a lookup takes the first). */
#define LOC_ADD_MAX 256
typedef struct {
    char name[48];
    float p[3], yaw, tilt;
    /* a vehicle terminal's own words behind the numbers (the user 2026-12-29): "place <x y z> <heading>" = where its vehicle comes up and which way
     * it drives off, "offers rhog toad ..." or "offers none" = which it has (0xFFFF: as the map's "vehicles" line says) */
    float place[4];
    uint8_t has_place;
    uint16_t offers;
} LocAdd;
static LocAdd s_locs[LOC_ADD_MAX];
static int s_nlocs;
static uint16_t vehicle_bits(const char *words);
static void mule_prepare(void);
static int s_bases, s_base_wait;        /* the map has bases besides the first; frames since the load */
uint32_t cm_blk_used;
static uint32_t s_blk;      /* our guest block for names, entries and objects */
#define BLK_BYTES (512u * 1024u)

uint32_t cm_blk_alloc(uint32_t n)
{
    uint32_t a = (cm_blk_used + 15u) & ~15u;
    if (!s_blk)
        s_blk = xbox_ContiguousAlloc(BLK_BYTES, 4096);
    if (!s_blk || a + n > BLK_BYTES)
        return 0;
    cm_blk_used = a + n;
    memset((void *)XBOX_PTR(s_blk + a), 0, n);
    return s_blk + a;
}

float cm_nav_spacing;                   /* the "navgen" line: the bot graph's node spacing, <= 0 = none made */
/* The "drown" lines (drown_frame): a box x0 z0 x1 z1 surface floor (none = all the way down), or a water piece's name (its triangles). */
float cm_drown[DROWN_MAX][6];
char cm_drown_name[DROWN_MAX][48];
static uint8_t s_drown_swim[DROWN_MAX];  /* "drown <name> swim": players swim in it, bots keep out of it as of the deadly kind */
static float s_drown_air[DROWN_MAX][2];  /* ... "air=<seconds>" (0 = it never runs out) and "drain=<seconds>", -1 = the usual */
int cm_ndrown;
/* The "navid" lines. The donor's task gives its bots jobs by node id (game message 74, e.g. Fortress Deux's "take the
 * flag to node 410" = its capture point); a generated graph has no such ids. Each line puts a node at a place (first,
 * before the sampler's) with the donor's id; every other node's id is its index + 1000, so no donor id finds one by
 * chance. */
int cm_nnavid, cm_navid_id[NAVID_MAX];
float cm_navid_p[NAVID_MAX][3];
/* The "navroute" files: routes a player walked, "x y z [drop]" a line. The bot graph gets nodes along each, before the
 * sampler's: about every 250 units and where the walk bends, on the reached floor at the place, shared with another
 * route's node close by. They are linked in order without the straight-walk test (a player walked it); a run of drop
 * points that falls far or steeply becomes a one-way link (nav_routes). */
int cm_nroute;
char cm_route_path[NAVROUTE_MAX][MAP_PATH_CAP];
static void water_forget(void);
static void levelbits_reset(void);
static int levelbit_line(const char *kw, const char *line);
static void taskpoints_reset(void);
static void taskpoints_frame(void);
static int wall_line(const char *line);

int cm_text_level = -1;                  /* the "level" line of the text read for this load, -1 none */
static int s_nwall;                     /* its invisible walls ("tri" lines) */
#define FFASPOT_MAX 16
static float s_ffaspot[FFASPOT_MAX][4]; /* "ffaspot <x> <y> <z> <heading>": where Free for All and Gun Game start players, */
static int s_nffaspot;                  /* the heading in degrees, 0 = +z, 90 = +x (game_modes.c works its own out without) */

/* What the map tells its bots: places a side's guards walk about at instead of its flag, points its patrols go between instead of the twelve of ours. */
#define BOTJOB_MAX 64
static struct { float p[3]; uint8_t patrol, sides; } s_botjob[BOTJOB_MAX];
static int s_nbotjob;

/* Forget the last map text's lines. */
static int s_respawn;                   /* "respawn <seconds>": how long the dead wait, 0 = the game's 3 */

int cmap_respawn_ticks(void)
{
    return cmap_armed() ? 60 * s_respawn : 0;
}

void cmap_text_reset(void)
{
    cm_text_level = -1;
    s_big = 1.0f;
    s_nzone = 0;
    s_nwall = 0;
    s_nffaspot = 0;
    s_nbotjob = 0;
    s_nwarp = 0;
    s_respawn = 0;
    s_nlocs = 0;
    s_bases = s_base_wait = 0;
    cm_nav_spacing = -1.0f;
    cm_nnavid = 0;
    cm_nroute = 0;
    cm_ndrown = 0;
    water_forget();
    taskpoints_reset();
    levelbits_reset();
    goals_reset();
    ladders_reset();
    s_npart = 0;
    map_look_reset();
}

/* ── Warps ("warp <x y z> <half wide> <high> <half deep> <yaw> <exit x y z> <exit facing>") ───────────────────────────────
 * The game's own: a zone of action 26 (its bottom's middle, its box, turned) sends whoever walks into it, bots too, to a locator (Three
 * Towers' stairs, The Ditch's; 0x003C41C0, 0x002E5450). Ours stand in the database levelbits_load hands the level's load, whose zones come
 * before the level file's own. The exit's place in the locators' list is one byte in the zone, so ours stand at 1 and up, in front of the
 * level's (17 story levels have more than 254). One way each. */
#define WARP_MAX 32
static float s_warp[WARP_MAX][11];

static int warp_line(const char *line)
{
    float *w = s_warp[s_nwarp];
    if (s_nwarp >= WARP_MAX || sscanf(line, "%*s %f %f %f %f %f %f %f %f %f %f %f", w, w + 1, w + 2, w + 3, w + 4, w + 5, w + 6, w + 7, w + 8, w + 9, w + 10) != 11)
        return 0;
    s_nwarp++;
    return 1;
}

static void warp_zone(uint32_t z, int i)
{
    const float *w = s_warp[i];
    char name[32];
    int k;
    for (k = 0; k < 6; k++)
        MEM16(z + 2u * (uint32_t)k) = (uint16_t)(int16_t)lrintf(w[k]);
    MEMF(z + 0x10u) = w[6];
    MEM8(z + 0x15u) = (uint8_t)(26 << 2 | 2);   /* action 26, a box */
    MEM8(z + 0x17u) = (uint8_t)(i + 2);         /* the locator's number + 1: the game's search by name never runs */
    snprintf(name, sizeof name, "berriwarp_%02d", i + 1);
    strcpy((char *)XBOX_PTR(z + 0x38u), name);
}

/* A locator's entry (its full name, its object) in guest memory; 0 = no room. */
static int locator_put(uint32_t e, const char *name, const float *p, float yaw, float tilt, float sc)
{
    char full[128];
    uint32_t s, o, k;
    const int len = snprintf(full, sizeof full, "|locators|map|%s|%sShape", name, name);
    s = cm_blk_alloc((uint32_t)len + 1u);
    o = cm_blk_alloc(0x2Cu);
    if (!s || !o)
        return 0;
    memcpy((void *)XBOX_PTR(s), full, (size_t)len + 1u);
    for (k = 0; k < 3; k++) {
        MEMF(o + k * 4u) = p[k] / sc;
        MEMF(o + 0x0Cu + k * 4u) = p[k] / sc;
    }
    MEM32(o + 0x1Cu) = 0xFFFFFFFFu;
    MEMF(o + 0x24u) = yaw * 3.14159265f / 180.0f;
    MEMF(o + 0x20u) = tilt * 3.14159265f / 180.0f;
    MEM32(e) = s;
    MEM32(e + 4u) = 0;
    MEM32(e + 8u) = o;
    return 1;
}

/* ── A task script's fixed points ("taskpoint <x> <y> <z> <nx> <ny> <nz>", "towerpoint" likewise) ────────────────
 * Some multiplayer task scripts carry places of their own. After the load the loaded script is searched for them and the
 * numbers replaced, so the donor's rules use the new level's places.
 * taskpoint: immediates in the bytecode, such as Fortress Deux's two capture points (-3559, 1009, 9330) and
 * (3228, 1009, -9617) (ASK msg 104) or Spamono's goals: three PUSH-immediate instructions, z, y, x, opword 0x8019 then
 * an s16 each (Verified in MPFortress's package).
 * towerpoint: The Ditch's tower places, 12 int32 words in the task's data (task +0x177A, 2-aligned), x0..x3, y0..y3,
 * z0..z3, so a tower's x, y, z sit 16 apart. */
int16_t cm_tp[TP_MAX][6];
static uint8_t s_tp_kind[TP_MAX];       /* 0 = a taskpoint, 1 = a towerpoint */
int cm_ntp;
static int s_tp_done, s_tp_tries, s_tp_in_load, s_tp_task_done, s_tp_task_tries;

static void taskpoints_reset(void)
{
    cm_ntp = s_tp_done = s_tp_tries = s_tp_task_done = s_tp_task_tries = 0;
}

/* Every point of the map's text found in [a0, end) replaced; how many. */
static int taskpoints_patch(uint32_t a0, uint32_t end, const char *where)
{
    uint32_t a;
    int k, found = 0;
    for (k = 0; k < cm_ntp; k++) {
        const uint16_t want[6] = { 0x8019, (uint16_t)cm_tp[k][2], 0x8019, (uint16_t)cm_tp[k][1], 0x8019, (uint16_t)cm_tp[k][0] };
        if (s_tp_kind[k]) {             /* a towerpoint: x at a, y at a + 16, z at a + 32 (int32) */
            for (a = a0; a + 36u < end; a += 2u) {
                if ((int32_t)MEM32(a) != cm_tp[k][0] || (int32_t)MEM32(a + 16u) != cm_tp[k][1]
                    || (int32_t)MEM32(a + 32u) != cm_tp[k][2])
                    continue;
                MEM32(a) = (uint32_t)(int32_t)cm_tp[k][3];
                MEM32(a + 16u) = (uint32_t)(int32_t)cm_tp[k][4];
                MEM32(a + 32u) = (uint32_t)(int32_t)cm_tp[k][5];
                fprintf(stderr, "[CMAP] towerpoint %d %d %d -> %d %d %d (at 0x%08X, %s)\n", cm_tp[k][0], cm_tp[k][1],
                        cm_tp[k][2], cm_tp[k][3], cm_tp[k][4], cm_tp[k][5], a, where);
                found++;
            }
            continue;
        }
        for (a = a0; a + 12u < end; a += 2u) {
            const uint16_t *h = (const uint16_t *)XBOX_PTR(a);
            if (h[0] != 0x8019 || memcmp(h, want, 12))
                continue;
            MEM16(a + 2u) = (uint16_t)cm_tp[k][5];
            MEM16(a + 6u) = (uint16_t)cm_tp[k][4];
            MEM16(a + 10u) = (uint16_t)cm_tp[k][3];
            fprintf(stderr, "[CMAP] taskpoint %d %d %d -> %d %d %d (at 0x%08X, %s)\n", cm_tp[k][0], cm_tp[k][1], cm_tp[k][2],
                    cm_tp[k][3], cm_tp[k][4], cm_tp[k][5], a, where);
            found++;
        }
    }
    return found;
}

static void taskpoints_frame(void)
{
    if (!cm_ntp)
        return;
    if (!s_tp_done) {
        /* From the objects hook (inside level_init: the packages are in, the task hasn't started), else a frame:
         * the package's own copy. */
        if (s_tp_in_load || ((int)MEM32(0x007FA1F8u) == cm_text_level && !MEM8(0x007819D6u))) {
            if (taskpoints_patch(0x00010000u, 0x04000000u, "package"))
                s_tp_done = 1;
            else if (++s_tp_tries > 600) {
                s_tp_done = 1;
                fprintf(stderr, "[CMAP] taskpoint: the package's points were not found\n");
            }
        }
    }
    /* The running task is a copy of its own (the task list [0x00801904], next +0x34, block size +0x08, code from +0x7C;
     * console_task.c), made after that: with the package alone, Fortress Deux's capture still measured the original
     * point. Patched there too, once it exists. */
    if (!s_tp_task_done && !s_tp_in_load && (int)MEM32(0x007FA1F8u) == cm_text_level) {
        uint32_t at = MEM32(0x00801904u);
        int n = 0, found = 0;
        while (at && va_ok(at) && n++ < 300) {
            uint32_t size = MEM32(at + 8u);
            if (size > 0x7Cu && size < 0x10000u)
                found += taskpoints_patch(at + 0x7Cu, at + size, "running task");
            at = MEM32(at + 0x34u);
        }
        if (found)
            s_tp_task_done = 1;
        else if (++s_tp_task_tries > 1800) {
            s_tp_task_done = 1;
            fprintf(stderr, "[CMAP] taskpoint: no running task holds the points\n");
        }
    }
}

/* One line of a map's text (kw its first word, path its file): 1 = one of the words known here. */
int cmap_line(const char *kw, const char *line, const char *path)
{
    if (!strcmp(kw, "level")) {         /* the multiplayer level whose rules the map has (hex) */
        unsigned v;
        if (sscanf(line, "%*s %x", &v) == 1)
            cm_text_level = (int)v;
        return 1;
    }
    if (!strcmp(kw, "scale")) {
        if (sscanf(line, "%*s %f", &s_big) != 1 || !(s_big >= 0.1f && s_big <= 20.0f))
            s_big = 1.0f;
        return 1;
    }
    if (!strcmp(kw, "tri"))
        return wall_line(line);
    if (!strcmp(kw, "ladder"))
        return ladders_line(line);
    if (!strcmp(kw, "botguard") || !strcmp(kw, "botpatrol")) {      /* botguard|botpatrol shc|tediz|both <x> <y> <z> */
        char side[8] = "";
        float p[3];
        if (sscanf(line, "%*s %7s %f %f %f", side, &p[0], &p[1], &p[2]) != 4)
            return 0;
        if (s_nbotjob < BOTJOB_MAX) {
            memcpy(s_botjob[s_nbotjob].p, p, sizeof p);
            s_botjob[s_nbotjob].patrol = kw[3] == 'p';
            s_botjob[s_nbotjob++].sides = (uint8_t)(!strcmp(side, "shc") ? 1 : !strcmp(side, "tediz") ? 2 : 3);
        }
        return 1;
    }
    if (!strcmp(kw, "respawn")) {
        const int v = atoi(line + strcspn(line, " \t") );
        s_respawn = v < 3 ? 0 : v > 30 ? 30 : v;        /* (under 3: another machine still has the body lying there) */
        return 1;
    }
    if (!strcmp(kw, "warp"))
        return warp_line(line);
    if (!strcmp(kw, "ffaspot")) {
        float *q = s_ffaspot[s_nffaspot];
        if (s_nffaspot < FFASPOT_MAX && sscanf(line, "%*s %f %f %f %f", &q[0], &q[1], &q[2], &q[3]) == 4)
            s_nffaspot++;
        return 1;
    }
    if (!strcmp(kw, "mapname") || !strcmp(kw, "author") || !strcmp(kw, "about") || !strcmp(kw, "players")
        || !strcmp(kw, "world") || !strcmp(kw, "nosets") || !strcmp(kw, "picture") || !strcmp(kw, "modes") || !strcmp(kw, "rules")
        || !strcmp(kw, "basename") || !strcmp(kw, "vehicles") || !strcmp(kw, "classes"))
        return 1;                       /* a custom map's header, for the map list (cm_read) */
    if (!strcmp(kw, "draw") || !strcmp(kw, "hide") || !strcmp(kw, "hits") || !strcmp(kw, "nohits") || !strcmp(kw, "m")
        || !strcmp(kw, "clip") || !strcmp(kw, "caps") || !strcmp(kw, "asset"))
        return 1;                       /* changes of the world itself: map_pieces.c reads them (load_custom_map) */
    if (!strcmp(kw, "taskpoint") || !strcmp(kw, "towerpoint")) {
        int v[6];
        if (cm_ntp < TP_MAX && sscanf(line, "%*s %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
            int k;
            for (k = 0; k < 6; k++)
                cm_tp[cm_ntp][k] = (int16_t)v[k];
            s_tp_kind[cm_ntp] = kw[1] == 'o';    /* towerpoint = places in the task's data */
            cm_ntp++;
        }
        return 1;
    }
    if (levelbit_line(kw, line) || part_line(kw, line) || goal_line(kw, line) || map_look_line(kw, line))
        return 1;
    if (!strcmp(kw, "drown")) {         /* drown <x0> <z0> <x1> <z1> <surface y> [floor y] | drown <name> */
        float *d = cm_drown[cm_ndrown];
        char *nm = cm_drown_name[cm_ndrown];
        if (cm_ndrown >= DROWN_MAX)
            return 1;
        nm[0] = 0;
        s_drown_swim[cm_ndrown] = 0;
        d[5] = -1e9f;
        if (sscanf(line, "%*s %f %f %f %f %f %f", &d[0], &d[1], &d[2], &d[3], &d[4], &d[5]) >= 5) {
            float t;
            if (d[0] > d[2]) { t = d[0]; d[0] = d[2]; d[2] = t; }
            if (d[1] > d[3]) { t = d[1]; d[1] = d[3]; d[3] = t; }
            cm_ndrown++;
        } else if (sscanf(line, "%*s %47s", nm) == 1 && !isdigit((unsigned char)nm[0]) && nm[0] != '-') {
            const char *a = strstr(line, " air="), *b = strstr(line, " drain=");
            s_drown_swim[cm_ndrown] = strstr(line, " swim") != NULL;
            s_drown_air[cm_ndrown][0] = a ? (float)atof(a + 5) : -1.0f;
            s_drown_air[cm_ndrown][1] = b ? (float)atof(b + 7) : -1.0f;
            nm[strcspn(nm, "@")] = 0;   /* (another level's water: the model's name counts) */
            cm_ndrown++;
        } else {
            nm[0] = 0;
            fprintf(stderr, "[CMAP] can't read: %s", line);
        }
        return 1;
    }
    if (!strcmp(kw, "navgen")) {        /* navgen [spacing]: a bot graph from the collision at every load */
        cm_nav_spacing = 500.0f;
        sscanf(line, "%*s %f", &cm_nav_spacing);
        if (cm_nav_spacing < 150.0f)
            cm_nav_spacing = 150.0f;
        return 1;
    }
    if (!strcmp(kw, "navroute")) {      /* navroute <file>: a walked route */
        char f[200];
        const char *rp = path;          /* next to the map's own file */
        if (cm_nroute < NAVROUTE_MAX && sscanf(line, "%*s %199s", f) == 1) {
            const char *cut = rp ? strrchr(rp, '/') : NULL;
            const char *cut2 = rp ? strrchr(rp, '\\') : NULL;
            if (cut2 && (!cut || cut2 > cut))
                cut = cut2;
            if (cut && !strchr(f, ':'))
                snprintf(cm_route_path[cm_nroute], sizeof cm_route_path[0], "%.*s/%s", (int)(cut - rp), rp, f);
            else
                snprintf(cm_route_path[cm_nroute], sizeof cm_route_path[0], "%s", f);
            cm_nroute++;
        }
        return 1;
    }
    if (!strcmp(kw, "navid")) {         /* navid <id> <x> <y> <z>: a node there with the donor's id */
        if (cm_nnavid < NAVID_MAX && sscanf(line, "%*s %d %f %f %f", &cm_navid_id[cm_nnavid], &cm_navid_p[cm_nnavid][0],
                                            &cm_navid_p[cm_nnavid][1], &cm_navid_p[cm_nnavid][2]) == 4)
            cm_nnavid++;
        return 1;
    }
    if (!strcmp(kw, "locadd")) {
        LocAdd *l = &s_locs[s_nlocs];
        if (s_nlocs >= LOC_ADD_MAX)
            return 1;
        l->yaw = l->tilt = 0.0f;
        l->has_place = 0;
        l->offers = 0xFFFFu;
        if (sscanf(line, "%*s %47s %f %f %f %f %f", l->name, &l->p[0], &l->p[1], &l->p[2], &l->yaw, &l->tilt) >= 4) {
            const char *w = strstr(line, " place "), *of = strstr(line, " offers ");
            s_nlocs++;
            if (of)
                l->offers = vehicle_bits(of + 8);
            if (w && sscanf(w + 7, "%f %f %f %f", &l->place[0], &l->place[1], &l->place[2], &l->place[3]) == 4) {
                l->has_place = 1;
                if (!strncmp(l->name, "MP_TERMINAL_VEHICLE_DISPLAY", 27) && s_nlocs < LOC_ADD_MAX) {   /* the game looks for a place with this name once */
                    LocAdd *q = &s_locs[s_nlocs++];
                    memset(q, 0, sizeof *q);
                    snprintf(q->name, sizeof q->name, "MP_TERMINAL_VEHICLE_POINT%s", l->name + 27);
                    memcpy(q->p, l->place, sizeof q->p);
                    q->yaw = fmodf(l->place[3] + 180.0f, 360.0f);
                    q->offers = 0xFFFFu;
                }
            }
        } else
            fprintf(stderr, "[CMAP] can't read: %s", line);
        return 1;
    }
    return 0;
}

/* ── A story level's built-in objects in a match ("levelbit <name> [x y z [yaw [scale [tilt lean]]]] [still]") ────────────────
 * Boards, barbed wire, doors, signs: the XBE's table per story level [0x0069D0E8 + 4 x level] (0x48-byte records ended
 * by +0x10 = -1: +0 s16 x y z, +6 s16 rotation about x, y, z, +0x0C kind (1, 2 = a model by name), +0x10 the model's name,
 * +0x20 scale, +0x34 a byte, 1 = starts hidden). objects_level_init 0x0006B6C0 (Verified, decompile) reads that table
 * only below level 0x4B, then the chapter database's records ([0x008471EC] +4 count, +8 records; zero in a match), and
 * makes kind 1 / 2 records the same way from either. So a match on a story world gets copies of the records the map's
 * text names (found by the model name's last part, moved and turned when it says, shown from the start) through a
 * database of its own, set at that call's entry (cmap_objects) and taken back on the next frame, before anything that
 * unloads it. */
#define LB_MAX 96
typedef struct {
    char name[96];
    char from[32];                      /* "<name>@<Level>": a thing of another level, cut out of its package (story_kits.c); "" = this level's */
    int moved, still, tilted;
    float p[3], yaw, scale, tilt, lean;
    int gate, after;                    /* Attack and Defend: there until that goal has fallen; from then on */
    int part;                           /* a "levelpart": name is its model's path below aid\bfdmodel */
    float solid;                        /* ... how big what is solid of it is, 0 = as the picture */
    char without[32];                   /* ... the one of its named parts that is left out, "" = all are there */
    MapDoor door;                       /* it moves out of the way ("opens ..."), how 0 = no */
    float deck[5];                      /* ... a flat floor over it, x0 y z0 x1 z1 in its model's units, all 0 = none */
} LevelBit;
static LevelBit s_lb[LB_MAX];
static int16_t s_lline[2 * LB_MAX];     /* the same, with the line of a "levelbit" too */
static int16_t s_lpart[2 * LB_MAX];     /* our records in order: the "levelpart" line each is of, -1 a "levelbit" */
static int s_nlpart, s_lpart_due;       /* how many; 1 = their objects are still to be switched (levelparts_switch) */
static int s_nlb;
static uint32_t s_lb_db;
static int s_lb_wait;                   /* one of ours has its model in a loose file: waited for while the objects are made */

int conker_AssetKnown(const char *path);        /* recomp_manual.c: 1 = a loaded package has that file */

/* Does the record r stand at that place of the map? */
static int lb_at(uint32_t r, const float *p)
{
    int c;
    for (c = 0; c < 3; c++)
        if (fabsf((float)(int16_t)MEM16(r + 2u * (uint32_t)c) * cmap_big() - p[c]) > 1.0f)
            return 0;
    return 1;
}

/* ── What the story or a multiplayer map's own script puts into its level apart from the lists above ("levelpart <model> <x y z>
 * [yaw [scale [tilt lean]]] [solid <k>] [without <part>] [deck <x0 y z0 x1 z1>]"; the user 2026-12-27) ─────────────────────────────────────────────────────────────
 * BankEntrance's bridge (a character), DogFish's pier and InsideSafe's blast doors (the chapter database's objects), Beach Dead's
 * barricade, bridge and gate (its script's targets): a model with its own collision in the level's package, which nothing loads in a custom
 * match. A record of our own does, as a story object without a behaviour: it stands still, and the bots' graph counts it as ground.
 * The model's path is below aid\bfdmodel. solid <k>: what is solid of it is made for another size than the picture (Beach Dead's three
 * by half): then it stands there twice, once to be seen without being solid (+0x32's 0x20 becomes
 * the object's +0x9F, which the wall test looks at; 0x40 there is a water surface: not solid either, but drawn with the water, without the
 * lights a character's model needs, which made the bank's bridge blue and black until 2026-12-28), once k times as big, solid and not drawn (levelparts_switch).
 * without <part>: some hold two states of the thing, both on (BankEntrance's bridge: _part_intact and, hanging down, _part_broken). An
 * object has its own copy of what "part" switches in the level: the picture's bits in its instance (+0x64, +0xC), the collision's states
 * (+0x140). They exist once the game has made its objects (levelparts_switch).
 * deck: what is solid of the rope bridge's planks hangs on its bones as well, and an object has none (one fell through): a flat floor over
 * them, two triangles in the level's own collision as the "tri" lines are. The part itself is not solid then: the plank ends that are
 * would stop whoever steps down onto it. */
static void levelpart_deck(const LevelBit *b);

int cmap_models_wait(void) { return s_lb_wait; }

/* The number of the level a thing comes from. */
static int level_called(const char *name)
{
    int i;
    for (i = 0; i < 0x5A; i++) {
        const uint32_t p = MEM32(0x0069CF90u + 4u * (uint32_t)i);
        if (i != 0x15 && va_ok(p) && !_stricmp((const char *)XBOX_PTR(p), name))
            return i;
    }
    return -1;
}

/* Is its model to be had: in a loaded package, or cut out of its own level's? A model that isn't there halts the game for good. */
static int lb_model(const LevelBit *b, const char *path)
{
    if (conker_AssetKnown(path))
        return 1;
    if (!b->from[0] || !story_kit_model(b->from, path + 4))
        return 0;
    s_lb_wait = 1;
    return 1;
}

/* What a thing does by itself, without its level's script or its neighbours in the story's list (the editor's start_stands, by the same list): spins, waves,
 * bobbing, clocks, webs, swing doors. All else of another level stands still. */
static int lb_alive(uint32_t what)
{
    static const uint8_t own[] = { 4, 14, 19, 21, 25, 34, 41, 46, 47, 53, 54, 57, 65, 73, 75, 80, 81, 84, 86, 88 };
    int i;
    for (i = 0; i < (int)sizeof own; i++)
        if (what == own[i])
            return 1;
    return 0;
}

static int levelpart_load(const LevelBit *b, uint32_t dst)
{
    const float solid = b->solid > 0.0f && fabsf(b->solid - b->scale) > 0.001f ? b->solid : 0.0f;
    const uint32_t name = cm_blk_alloc((uint32_t)strlen(b->name) + 1u);
    char path[160];
    const int apart = !b->door.how && b->deck[0] == b->deck[3];        /* what is solid of it is a piece of its own, which holds who stands on it (berri_asset_part) */
    int k, c, n = solid > 0.0f && !apart ? 2 : 1;
    snprintf(path, sizeof path, "aid\\bfdmodel\\%s\\default.rbm", b->name);
    if (!name || !lb_model(b, path)) {
        fprintf(stderr, "[CMAP] levelpart %s: its model isn't in this level's package: left out\n", b->name);
        return 0;
    }
    strcpy((char *)XBOX_PTR(name), b->name);
    levelpart_deck(b);
    for (k = 0; k < n; k++, dst += 0x48u) {
        const float size = (k ? solid : b->scale) * cmap_big();
        memset((void *)XBOX_PTR(dst), 0, 0x48);
        for (c = 0; c < 3; c++) {
            MEM16(dst + 2u * (uint32_t)c) = (uint16_t)(int16_t)lrintf(b->p[c]);
            MEMF(dst + 0x20u + 4u * (uint32_t)c) = size;
        }
        MEM16(dst + 6u) = (uint16_t)(int16_t)lrintf(b->tilt);
        MEM16(dst + 8u) = (uint16_t)(int16_t)lrintf(b->yaw);
        MEM16(dst + 10u) = (uint16_t)(int16_t)lrintf(b->lean);
        MEM32(dst + 0x0Cu) = 1u;
        MEM32(dst + 0x10u) = name;
        MEM8(dst + 0x32u) = (uint8_t)((n == 2 && !k) || b->deck[0] != b->deck[3] || apart ? 0x21u : 1u);
    }
    fprintf(stderr, "[CMAP] levelpart %s at %.0f %.0f %.0f, turned %.0f, size %g%s\n", b->name, b->p[0], b->p[1], b->p[2], b->yaw, b->scale,
            n == 2 || apart ? ", its solid side apart" : "");
    return n;
}

static void levelbits_load(int level)
{
    uint32_t t, db, recs;
    int i, n = 0;
    if ((!s_nlb && !s_nwarp && !ladders_count()) || !cm_wm_on || (uint32_t)level != cm_wm_level || s_level < 0)
        return;
    t = s_level < 0x4B ? MEM32(0x0069D0E8u + 4u * (uint32_t)s_level) : 0;   /* (the multiplayer maps have no such list) */
    if (s_level == 0x4A && (!va_ok(t) || MEM32(t + 0x10u) == 0xFFFFFFFFu))
        t = MEM32(0x0069D0E8u + 4u * 0x39u);    /* BankEntranceAtNight has no list of its own, but the day's models */
    doors_reset();
    recs = cm_blk_alloc((uint32_t)(2 * s_nlb + 1) * 0x48u);
    db = cm_blk_alloc(0x48u);
    if (!recs || !db || MEM32(0x008471ECu)) {
        fprintf(stderr, "[CMAP] levelbit: no room in level 0x%02X, or a database already\n", s_level);
        return;
    }
    for (i = 0; i < s_nlb; i++) {
        uint32_t k, src = 0, dst = recs + (uint32_t)n * 0x48u;
        if (s_lb[i].part) {
            const int more = levelpart_load(&s_lb[i], dst);
            if (more > 0)
                live_base(i, n, more, dst, 1);
            for (k = 0; (int)k < more; k++)
                doors_add(n + (int)k, &s_lb[i].door);
            for (k = 0; (int)k < more; k++)
                s_lline[n] = s_lpart[n] = (int16_t)i, n++;
            continue;
        }
        const int lv = s_lb[i].from[0] ? level_called(s_lb[i].from) : -1;
        const uint32_t own = t;
        if (s_lb[i].from[0])            /* that level's list */
            t = lv >= 0 && lv < 0x4B ? MEM32(0x0069D0E8u + 4u * (uint32_t)lv) : 0;
        for (k = 0; va_ok(t) && k < 512u; k++) {
            uint32_t r = t + k * 0x48u, nm = MEM32(r + 0x10u);
            const char *s, *b;
            if (nm == 0xFFFFFFFFu)
                break;
            if (nm < 0x10000u || !va_ok(nm))
                continue;
            s = (const char *)XBOX_PTR(nm);
            b = strrchr(s, '\\');
            if (_stricmp(b ? b + 1 : s, s_lb[i].name))
                continue;
            if (!src)
                src = r;
            if (!s_lb[i].moved)
                break;
            if (!s_lb[i].from[0] && lb_at(r, s_lb[i].p)) {  /* several of a name (U-Bend's blades): one put where another of them stands is that one, */
                src = r;                /* with its own size and what it does */
                break;
            }
        }
        t = own;
        if (!src) {
            fprintf(stderr, "[CMAP] levelbit %s: not in level 0x%02X's objects\n", s_lb[i].name, s_lb[i].from[0] ? lv : s_level);
            continue;
        }
        if (MEM32(src + 0x0Cu) == 1u || MEM32(src + 0x0Cu) == 2u) {     /* a model that isn't there halts the game for good */
            char path[160];
            snprintf(path, sizeof path, "aid\\bfdmodel\\%s\\default.rbm", (const char *)XBOX_PTR(MEM32(src + 0x10u)));
            if (!lb_model(&s_lb[i], path)) {
                fprintf(stderr, "[CMAP] levelbit %s: its model isn't in this level's package (%s): left out\n", s_lb[i].name, path);
                continue;
            }
        }
        memcpy((void *)XBOX_PTR(dst), (const void *)XBOX_PTR(src), 0x48);
        if (cmap_big() != 1.0f) {       /* as big as in its level: 1 stays 1 */
            uint32_t c;
            big_s16(dst, 3);
            for (c = 0; c < 3u; c++)
                MEMF(dst + 0x20u + 4u * c) *= s_big;
            if (MEMF(dst + 0x40u) > 1.0f)       /* how far it is drawn, 0 = always */
                MEMF(dst + 0x40u) *= s_big;
        }
        live_base(i, n, 1, dst, 0);
        doors_add(n, &s_lb[i].door);
        if (s_lb[i].moved) {
            MEM16(dst) = (uint16_t)(int16_t)lrintf(s_lb[i].p[0]);
            MEM16(dst + 2u) = (uint16_t)(int16_t)lrintf(s_lb[i].p[1]);
            MEM16(dst + 4u) = (uint16_t)(int16_t)lrintf(s_lb[i].p[2]);
            if (s_lb[i].yaw == s_lb[i].yaw)
                MEM16(dst + 8u) = (uint16_t)(int16_t)lrintf(s_lb[i].yaw);
            if (s_lb[i].tilted) {           /* degrees as +8: +6 the turn about x, +0xA about z (the editor's and */
                MEM16(dst + 6u) = (uint16_t)(int16_t)lrintf(s_lb[i].tilt);     /* the game's alike, seen 2026-12-20) */
                MEM16(dst + 10u) = (uint16_t)(int16_t)lrintf(s_lb[i].lean);
            }
            if (s_lb[i].scale > 0.0f) {     /* +0x20..+0x28: the record's scale (1 1 1 in the Windmill's) */
                MEMF(dst + 0x20u) *= s_lb[i].scale;
                MEMF(dst + 0x24u) *= s_lb[i].scale;
                MEMF(dst + 0x28u) *= s_lb[i].scale;
            }
        }
        MEM8(dst + 0x34u) = 0;          /* shown from the start */
        if (s_lb[i].still || (s_lb[i].from[0] && !lb_alive(MEM32(src + 0x14u))))              /* +0x14: the object's behaviour, an index into the table at 0x0058C1F0 */
            MEM32(dst + 0x14u) = 0;     /* (0x24 each, +0 its update; 0x50 = "Door swing"); 0 = none: it stays put */
        fprintf(stderr, "[CMAP] levelbit %s at %d %d %d (rotation %d %d %d)%s\n", s_lb[i].name, (int16_t)MEM16(dst),
                (int16_t)MEM16(dst + 2u), (int16_t)MEM16(dst + 4u), (int16_t)MEM16(dst + 6u), (int16_t)MEM16(dst + 8u),
                (int16_t)MEM16(dst + 10u), s_lb[i].still ? ", still" : "");
        s_lline[n] = (int16_t)i;
        s_lpart[n++] = -1;
    }
    s_nlpart = n;
    s_lpart_due = n > 0;
    s_nzone = 0;
    if (s_nwarp || ladders_count()) {
        const int nl = ladders_loaded(s_nwarp);
        const uint32_t z = cm_blk_alloc((uint32_t)(s_nwarp + nl + 1) * 0x78u);
        for (i = 0; z && i < s_nwarp; i++)
            warp_zone(z + (uint32_t)i * 0x78u, i);
        for (i = 0; z && i < nl; i++)
            ladders_zone(z + (uint32_t)(s_nwarp + i) * 0x78u, i);
        s_nzone = z ? s_nwarp + nl : 0;
        MEM32(db + 0x1Cu) = (uint32_t)s_nzone;
        MEM32(db + 0x20u) = z;
        fprintf(stderr, "[CMAP] warps: %d of the map's own\n", z ? s_nwarp : 0);
    }
    if (!n && !s_nzone)
        return;
    MEM32(db + 4u) = (uint32_t)n;
    MEM32(db + 8u) = recs;
    MEM32(0x008471ECu) = db;
    s_lb_db = db;
}

/* The object our record r became, 0 = there is none (yet): the level's own list first, then the database's in order. */
static uint32_t levelpart_object(int r)
{
    const uint32_t base = MEM32(0x008471B8u), k = MEM16(0x0076FD0Au) + (uint32_t)r;
    return s_nlpart && va_ok(base) && k < MEM32(0x0076FD10u) ? base + k * 0x150u : 0;
}

static void levelparts_switch(void)
{
    int r;
    if (!s_lpart_due || !cm_wm_on || !levelpart_object(s_nlpart - 1))
        return;
    s_lpart_due = 0;
    doors_swing_range(0, s_nlpart);
    for (r = 0; r < s_nlpart; r++) {
        const uint32_t ob = levelpart_object(r);
        const char *name = s_lpart[r] >= 0 ? s_lb[s_lpart[r]].without : "";
        uint32_t ld, body, list, inst, col, hits, state, k;
        if (r && s_lpart[r] >= 0 && s_lpart[r] == s_lpart[r - 1])
            MEM8(ob + 0xEEu) = 0;       /* the solid copy: how see-through it is, 0 = not drawn */
        if (!name[0] || !va_ok(ld = MEM32(ob + 0x60u)) || !va_ok(ld = MEM32(ld + 0x24u)))
            continue;
        body = MEM32(ld + 8u);
        list = va_ok(body) ? MEM32(body + 0x14u) : 0;
        inst = MEM32(ob + 0x64u);
        for (k = 0; va_ok(list) && va_ok(inst) && k < MEM32(list) && k < 256u; k++) {
            const uint32_t e = MEM32(list + 4u) + k * 0x14u, bit = MEM32(e + 8u);
            if (same_name(MEM32(e + 4u), name))
                MEM8(MEM32(inst + 0xCu) + (bit >> 3)) &= (uint8_t)~(0x80u >> (bit & 7u));
        }
        ld = MEM32(ld + 0x18u);
        col = va_ok(ld) ? MEM32(ld + 0x14u) : 0;
        hits = va_ok(col) ? MEM32(col + 0x10u) : 0;
        state = MEM32(ob + 0x140u);
        for (k = 0; va_ok(hits) && va_ok(state) && k < MEM32(hits) && k < 256u; k++) {
            const uint32_t rec = MEM32(MEM32(hits + 0xCu) + k * 12u + 8u), node = va_ok(rec) ? MEM32(rec + 8u) : 0;
            if (va_ok(node) && same_name(MEM32(rec), name))
                MEM32(state + MEM32(node + 0x14u)) = 0;
        }
    }
}

/* A bridge that is a character (BankEntrance's) hangs on bones. Their matrices belong to a character's skeleton, handed on
 * in [0x0081BD80]; a story object has none, and the game would take whatever character was drawn last (nothing to be seen, or a crash).
 * 1 = the instance that is being drawn is one of our parts': skin_build_bone_palette 0x003EF5B0 gets the resting pose. */
int cmap_part_resting(uint32_t inst)
{
    int r;
    if (!s_nlpart || !cm_wm_on || !inst)
        return 0;
    for (r = 0; r < s_nlpart; r++) {
        const uint32_t ob = s_lpart[r] >= 0 ? levelpart_object(r) : 0;
        if (ob && MEM32(ob + 0x64u) == inst)
            return 1;
    }
    return 0;
}

static void levelbits_reset(void)
{
    doors_reset();
    s_lb_wait = 0;
    s_nlpart = s_lpart_due = 0;
    s_nlb = 0;
}

/* levelbit <name> [x y z [yaw [scale [tilt lean]]]] [still]: the yaw in degrees (the record's +8, s16; seen: 90 turns a
 * copy a quarter), the scale a factor on the record's own, tilt and lean (+6, +0xA) the turns about x and z (the user
 * 2026-12-20: "Can we change "Faces" to be rotation"). "still" takes the object's behaviour away: a door that swings open
 * when pushed in the story stays shut. */
/* 1 = read, 0 = not such a line or not to be read. */
static int levelbit_parse(LevelBit *b, const char *kw, const char *line)
{
    char buf[256];
    char *w;
    const int part = !strcmp(kw, "levelpart");
    int got;
    if (!part && strcmp(kw, "levelbit"))
        return 0;
    memset(b, 0, sizeof *b);
    strncpy(buf, line, sizeof buf - 1);
    buf[sizeof buf - 1] = 0;
    door_words(buf, &b->door);
    if ((w = strstr(buf, " still")) != NULL && (w[6] == 0 || isspace((unsigned char)w[6]))) {
        b->still = 1;
        *w = 0;
    }
    if ((w = strstr(buf, " gate ")) != NULL && atoi(w + 6) > 0) {       /* Attack and Defend: there until that goal has fallen */
        b->gate = atoi(w + 6);
        *w = 0;
    }
    if ((w = strstr(buf, " after ")) != NULL && atoi(w + 7) > 0) {      /* ... there from then on */
        b->after = atoi(w + 7);
        *w = 0;
    }
    b->part = part;
    if (part && (w = strstr(buf, " deck ")) != NULL) {
        if (sscanf(w + 6, "%f %f %f %f %f", &b->deck[0], &b->deck[1], &b->deck[2], &b->deck[3], &b->deck[4]) != 5)
            memset(b->deck, 0, sizeof b->deck);
        *w = 0;
    }
    if (part && (w = strstr(buf, " without ")) != NULL) {
        sscanf(w + 9, "%31s", b->without);
        *w = 0;
    }
    if (part && (w = strstr(buf, " solid ")) != NULL) {
        b->solid = (float)atof(w + 7);
        *w = 0;
    }
    got = sscanf(buf, "%*s %95s %f %f %f %f %f %f %f", b->name, &b->p[0], &b->p[1], &b->p[2], &b->yaw, &b->scale, &b->tilt,
                 &b->lean);
    b->tilted = got >= 8;
    if (got < 1)
        return 0;
    if ((w = strchr(b->name, '@')) != NULL) {
        *w++ = 0;
        if (strlen(w) < sizeof b->from && !strpbrk(w, "\\/:.*?"))
            strcpy(b->from, w);
    }
    if (part && (got < 4 || strstr(b->name, ".."))) {
        fprintf(stderr, "[CMAP] can't read: %s", line);
        return 0;
    }
    b->moved = got >= 4;
    if (got < 5)
        b->yaw = part ? 0.0f : NAN;
    if (got < 6)
        b->scale = part ? 1.0f : 0.0f;
    return 1;
}

int cmap_object_record(const char *line, int world, uint32_t dst, uint32_t name, MapDoor *door)
{
    char kw[16] = "", path[180];
    LevelBit b;
    uint32_t t, k, src = 0;
    int c;
    if (sscanf(line, "%15s", kw) != 1 || !levelbit_parse(&b, kw, line) || !b.moved)
        return 0;
    memset((void *)XBOX_PTR(dst), 0, 0x48);
    if (b.part)
        snprintf(path, sizeof path, "%s", b.name);
    else {
        const int lv = b.from[0] ? level_called(b.from) : world;
        t = lv >= 0 && lv < 0x4B ? MEM32(0x0069D0E8u + 4u * (uint32_t)lv) : 0;
        for (k = 0; va_ok(t) && k < 512u && !src; k++) {
            const uint32_t r = t + k * 0x48u, nm = MEM32(r + 0x10u);
            const char *s, *e;
            if (nm == 0xFFFFFFFFu)
                break;
            if (!va_ok(nm) || (MEM32(r + 0x0Cu) != 1u && MEM32(r + 0x0Cu) != 2u))
                continue;
            s = (const char *)XBOX_PTR(nm);
            e = strrchr(s, '\\');
            if (!_stricmp(e ? e + 1 : s, b.name))
                src = r;
        }
        if (!src) {
            fprintf(stderr, "[STORY] %s: no such thing in %s\n", b.name, b.from[0] ? b.from : "this level");
            return 0;
        }
        memcpy((void *)XBOX_PTR(dst), (const void *)XBOX_PTR(src), 0x48);
        snprintf(path, sizeof path, "%s", (const char *)XBOX_PTR(MEM32(src + 0x10u)));
    }
    {
        char full[220];
        snprintf(full, sizeof full, "aid\\bfdmodel\\%s\\default.rbm", path);
        if (strlen(path) >= 128 || !lb_model(&b, full)) {
            fprintf(stderr, "[STORY] %s: its model can't be had: left out\n", path);
            return 0;
        }
    }
    s_lb_wait = 0;                      /* (the story waits by itself) */
    *door = b.door;
    strcpy((char *)XBOX_PTR(name), path);
    MEM32(dst + 0x10u) = name;
    if (b.part) {
        MEM32(dst + 0x0Cu) = 1u;
        MEM8(dst + 0x32u) = !b.door.how && b.deck[0] == b.deck[3] ? 0x21u : 1u;       /* (a map of one's own: what is solid of it is a piece, load_recipe) */
    }
    for (c = 0; c < 3; c++) {
        MEM16(dst + 2u * (uint32_t)c) = (uint16_t)(int16_t)lrintf(b.p[c]);
        MEMF(dst + 0x20u + 4u * (uint32_t)c) = (src ? MEMF(src + 0x20u + 4u * (uint32_t)c) : 1.0f) * (b.scale > 0.0f ? b.scale : 1.0f);
    }
    if (b.yaw == b.yaw)
        MEM16(dst + 8u) = (uint16_t)(int16_t)lrintf(b.yaw);
    if (b.tilted) {
        MEM16(dst + 6u) = (uint16_t)(int16_t)lrintf(b.tilt);
        MEM16(dst + 10u) = (uint16_t)(int16_t)lrintf(b.lean);
    }
    MEM8(dst + 0x34u) = 0;
    if (b.still || !lb_alive(MEM32(dst + 0x14u)))
        MEM32(dst + 0x14u) = 0;
    fprintf(stderr, "[STORY] object %s at %.0f %.0f %.0f%s\n", path, b.p[0], b.p[1], b.p[2], MEM32(dst + 0x14u) ? "" : ", still");
    return 1;
}

static int levelbit_line(const char *kw, const char *line)
{
    if (strcmp(kw, "levelbit") && strcmp(kw, "levelpart"))
        return 0;
    if (s_nlb < LB_MAX && levelbit_parse(&s_lb[s_nlb], kw, line))
        s_nlb++;
    return 1;
}

static void levelbits_frame(void)
{
    s_lb_wait = 0;                      /* (the objects are made by now) */
    if (s_lb_db) {
        if (MEM32(0x008471ECu) == s_lb_db)
            MEM32(0x008471ECu) = 0;
        s_lb_db = 0;
    }
}

/* ── Water that drowns ("drown <x0> <z0> <x1> <z1> <surface y>" or "drown <name>") ────────────────────────────────
 * A story world's water in a match (the Windmill's lake: the story object WINDMILL_WATER_HOLE, made by levelbit) is
 * drawn, but the game tells a player nothing about it: the floor probe 0x00065CB0 skips its upward look when
 * [0x007819D5] (multiplayer) is set and the caller doesn't ask for it, and a player's water line (+0x228) stays -10000
 * even falling onto the water (Verified). Nor has a class a swim animation (the only one is Conker's conkpaddle). The
 * user (2026-12-08): "make it so the player dies (drowns) if they land in the water". So, every frame of a custom map's
 * match: a character with a player's block (+0x568) and energy (+0x3AE) more than 30 under the surface dies through the
 * kill zone's handler 0x002DE9A0 (EAX = the character; zone action 1 sub 4, the story's BIG_PIT / DEATH; in multiplayer
 * it hits the character with kind 0x72 through 0x002F0470: the match's own death and respawn).
 *
 * The surface is a box's, or with a name the water's real outline. A story level's water piece (rivers, pools, the
 * lake) is a model with no ndStaticPushBuffer: its triangles are in its ndPushBuffers, one draw each. On the first frame
 * after a load, the live objects whose model has that name (object +0x60 -> its resource record: +0x10 -> the name,
 * +0x24 -> a load record, +0x18 -> the model entry E = 0x00640000 ...; Verified in memory) give their triangles, moved
 * by each object's matrix (+0x20, 4x4 row vectors, translation at +0x50). A player inside one in x / z and more than 30
 * under its surface there dies. */
extern void sub_002DE9A0(void);
int xbox_GuestReadable(uint32_t va, uint32_t n);

WaterTri *cm_wt;
static int s_nwt, s_wt_cap;
int cm_wt_first[DROWN_MAX], cm_wt_n[DROWN_MAX];   /* each "drown <name>" line's triangles */
static float s_wt_box[DROWN_MAX][4];                    /* and their x / z bounds */
int cm_water_state;               /* 0 = read at the next frame in the match, 1 = read (or given up) */
static int s_water_tries;

static void water_forget(void)
{
    s_nwt = 0;
    cm_water_state = 0;
    s_water_tries = 0;
    memset(cm_wt_n, 0, sizeof cm_wt_n);
}

static int gread(uint32_t a, uint32_t n)
{
    return a >= 0x00010000u && xbox_GuestReadable(a, n);
}

static void water_add(int k, const float *m, const float p[3][3])
{
    WaterTri *t;
    int j;
    if (s_nwt == s_wt_cap) {
        int cap = s_wt_cap ? s_wt_cap * 2 : 4096;
        WaterTri *n = (WaterTri *)realloc(cm_wt, (size_t)cap * sizeof *n);
        if (!n)
            return;
        cm_wt = n;
        s_wt_cap = cap;
    }
    t = &cm_wt[s_nwt++];
    for (j = 0; j < 3; j++) {           /* row vectors: v' = x row0 + y row1 + z row2 + row3 */
        float *o = j == 0 ? t->a : j == 1 ? t->b : t->c;
        o[0] = p[j][0] * m[0] + p[j][1] * m[4] + p[j][2] * m[8] + m[12];
        o[1] = p[j][0] * m[1] + p[j][1] * m[5] + p[j][2] * m[9] + m[13];
        o[2] = p[j][0] * m[2] + p[j][1] * m[6] + p[j][2] * m[10] + m[14];
    }
    t->x0 = fminf(t->a[0], fminf(t->b[0], t->c[0]));
    t->x1 = fmaxf(t->a[0], fmaxf(t->b[0], t->c[0]));
    t->z0 = fminf(t->a[2], fminf(t->b[2], t->c[2]));
    t->z1 = fmaxf(t->a[2], fmaxf(t->b[2], t->c[2]));
    (void)k;
}

/* One draw's index list (6 strip, 7 fan, 5 list) as triangles of the vertex buffer; degenerate ones skipped. */
static void water_draw(int k, const float *m, int prim, const uint32_t *idx, int n, uint32_t pos, uint32_t stride,
                       uint32_t nv, float scale)
{
    int i;
    for (i = 0; i + 2 < n; i += prim == 5 ? 3 : 1) {
        uint32_t t[3];
        float p[3][3];
        int j;
        if (prim == 6) {
            t[0] = idx[i + (i & 1)]; t[1] = idx[i + 1 - (i & 1)]; t[2] = idx[i + 2];
        } else if (prim == 7) {
            if (i + 2 >= n)
                break;
            t[0] = idx[0]; t[1] = idx[i + 1]; t[2] = idx[i + 2];
        } else if (prim == 5) {
            t[0] = idx[i]; t[1] = idx[i + 1]; t[2] = idx[i + 2];
        } else {
            return;
        }
        if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2] || t[0] >= nv || t[1] >= nv || t[2] >= nv)
            continue;
        for (j = 0; j < 3; j++) {
            const uint32_t v = pos + t[j] * stride;
            if (stride == 12) {
                p[j][0] = MEMF(v) * scale; p[j][1] = MEMF(v + 4u) * scale; p[j][2] = MEMF(v + 8u) * scale;
            } else {
                p[j][0] = (int16_t)MEM16(v) * scale;
                p[j][1] = (int16_t)MEM16(v + 2u) * scale;
                p[j][2] = (int16_t)MEM16(v + 4u) * scale;
            }
        }
        water_add(k, m, p);
    }
}

/* A model entry's water triangles into line k's list: draws read, or -1 = not a water piece (a static push buffer,
 * or nothing readable). */
static int water_model(int k, uint32_t e, const float *m)
{
    uint32_t stack[256], seen[512], sg, o;
    int nst = 0, nseen = 0, draws = 0, i;
    uint32_t *idx = NULL;
    if (!gread(e, 0x14u) || MEM32(e) != 0x00640000u || !gread(sg = MEM32(e + 0x10u), 0x54u))
        return -1;
    stack[nst++] = MEM32(sg + 0x50u);
    while (nst) {                       /* first: no ndStaticPushBuffer anywhere (else it isn't a water piece) */
        o = stack[--nst];
        if (!o || !gread(o, 0x50u))
            continue;
        for (i = 0; i < nseen && seen[i] != o; i++)
            ;
        if (i < nseen || nseen == 512)
            continue;
        seen[nseen++] = o;
        if (MEM16(o + 4u) == 0x14u)
            return -1;
        if (nst + 2 <= 256) {           /* depth first: the child, then the sibling (swapped in ndBGPushBuffer) */
            const int bg = MEM16(o + 4u) == 4u;
            stack[nst++] = MEM32(o + (bg ? 0x14u : 0x18u));
            stack[nst++] = MEM32(o + (bg ? 0x18u : 0x14u));
        }
    }
    for (i = 0; i < nseen; i++) {       /* each ndPushBuffer: one draw over its parent vertex buffer */
        uint32_t vb = MEM32(seen[i] + 0x1Cu), rows, setup, nch, pos = 0, stride = 0, size = 0, cl, clsize, ch;
        float scale;
        int up = 0, n = 0, prim = 0;
        o = seen[i];
        if (MEM16(o + 4u) != 3u)
            continue;
        while (vb && gread(vb, 0x40u) && MEM16(vb + 4u) != 1u && MEM16(vb + 4u) != 0x10u && up++ < 16)
            vb = MEM32(vb + 0x1Cu);
        if (!vb || !gread(vb, 0x40u) || (MEM16(vb + 4u) != 1u && MEM16(vb + 4u) != 0x10u))
            continue;
        rows = MEM32(vb + 0x30u);
        setup = MEM32(vb + 0x38u);
        nch = MEM32(vb + 0x3Cu);
        if (nch > 32u || !gread(rows, nch * 0x1Cu) || !gread(setup, 1u) || !gread(setup + 192u + 4u * MEM8(setup), 4u))
            continue;
        scale = MEMF(setup + 192u + 4u * MEM8(setup));
        for (ch = 0; ch < nch; ch++) {
            const uint32_t r = rows + ch * 0x1Cu, nm = MEM32(r + 4u);
            if (gread(nm, 11u) && !memcmp((const void *)XBOX_PTR(nm), "v:position", 11)) {
                stride = MEM32(r);
                pos = MEM32(r + 0x14u);
                size = MEM32(r + 0x18u);
            }
        }
        if ((stride != 6u && stride != 12u) || !gread(pos, size))
            continue;
        cl = MEM32(o + 0x38u);
        clsize = MEM32(o + 0x3Cu);
        free(idx);
        idx = NULL;
        if (cl && clsize) {             /* an NV2A command list: begin (0x17FC), indices (0x1800 / 0x1808), end */
            uint32_t a = cl, end = cl + clsize;
            if (clsize > 0x100000u || !gread(cl, clsize) || !(idx = (uint32_t *)malloc(clsize * 2u)))
                continue;
            while (a + 4u <= end) {
                const uint32_t h = MEM32(a), meth = h & 0xFFFFu, nw = (h >> 18) & 0x7FFu;
                uint32_t j;
                if (a + 4u + 4u * nw > end)
                    break;
                if (meth == 0x17FCu && nw) {
                    const int v = (int)(MEM32(a + 4u) & 0xFu);
                    if (v) {
                        prim = v;
                        n = 0;
                    } else if (prim) {
                        water_draw(k, m, prim, idx, n, pos, stride, size / stride, scale);
                        draws++;
                        prim = 0;
                    }
                } else if (meth == 0x1800u && prim) {
                    for (j = 0; j < nw; j++) {
                        const uint32_t w = MEM32(a + 4u + 4u * j);
                        idx[n++] = w & 0xFFFFu;
                        idx[n++] = w >> 16;
                    }
                } else if (meth == 0x1808u && prim) {
                    for (j = 0; j < nw; j++)
                        idx[n++] = MEM32(a + 4u + 4u * j);
                }
                a += 4u + 4u * nw;
            }
        } else {                        /* an index record: {count, -> u16 indices, primitive} */
            const uint32_t rec = MEM32(o + 0x48u);
            uint32_t cnt, ia, j;
            if (!gread(rec, 12u) || (cnt = MEM32(rec)) > 0x40000u || !gread(ia = MEM32(rec + 4u), cnt * 2u)
                || !(idx = (uint32_t *)malloc((cnt + 1u) * 4u)))
                continue;
            for (j = 0; j < cnt; j++)
                idx[j] = MEM16(ia + 2u * j);
            water_draw(k, m, (int)MEM32(rec + 8u), idx, (int)cnt, pos, stride, size / stride, scale);
            draws++;
        }
    }
    free(idx);
    return draws ? draws : -1;
}

/* The named pieces' triangles from the live objects, on the first frames of a match after a load. */
void cm_water_load(void)
{
    const uint32_t base = MEM32(0x008471B8u), cnt = MEM32(0x0076FD10u);
    const int last = s_water_tries >= 600;
    int k, missing = 0, bad_any = 0;
    s_nwt = 0;
    for (k = 0; k < cm_ndrown; k++) {
        uint32_t i;
        int objs = 0, draws = 0, bad = 0;
        cm_wt_first[k] = s_nwt;
        cm_wt_n[k] = 0;
        if (!cm_drown_name[k][0])
            continue;
        for (i = 0; base && cnt < 4096u && i < cnt; i++) {
            const uint32_t ob = base + i * 0x150u;
            uint32_t rec, nm, ld, e;
            const char *s, *end, *st;
            size_t len = strlen(cm_drown_name[k]);
            int d;
            if (!gread(ob, 0x150u) || !gread(rec = MEM32(ob + 0x60u), 0x28u) || !gread(nm = MEM32(rec + 0x10u), 8u))
                continue;
            s = (const char *)XBOX_PTR(nm);     /* "aid\bfdmodel\levelbits\World1\<name>\default.rbm" */
            end = strrchr(s, '\\');
            if (!end || end - s < (ptrdiff_t)len + 1)
                continue;
            st = end - len;
            if (st[-1] != '\\' || _strnicmp(st, cm_drown_name[k], len))
                continue;
            if (!gread(ld = MEM32(rec + 0x24u), 0x1Cu) || !gread(e = MEM32(ld + 0x18u), 0x14u)) {
                bad++;
                continue;
            }
            d = water_model(k, e, (const float *)XBOX_PTR(ob + 0x20u));
            if (d < 0) {
                bad++;
                continue;
            }
            objs++;
            draws += d;
        }
        cm_wt_n[k] = s_nwt - cm_wt_first[k];
        if (cm_wt_n[k]) {
            float *b = s_wt_box[k], y0 = 1e9f, y1 = -1e9f;
            int t;
            b[0] = b[1] = 1e9f;
            b[2] = b[3] = -1e9f;
            for (t = cm_wt_first[k]; t < s_nwt; t++) {
                const WaterTri *w = &cm_wt[t];
                b[0] = fminf(b[0], w->x0); b[1] = fminf(b[1], w->z0);
                b[2] = fmaxf(b[2], w->x1); b[3] = fmaxf(b[3], w->z1);
                y0 = fminf(y0, fminf(w->a[1], fminf(w->b[1], w->c[1])));
                y1 = fmaxf(y1, fmaxf(w->a[1], fmaxf(w->b[1], w->c[1])));
            }
            fprintf(stderr, "[CMAP] drown %s: %d object(s), %d draw(s), %d triangles, x %.0f..%.0f y %.0f..%.0f "
                    "z %.0f..%.0f\n", cm_drown_name[k], objs, draws, cm_wt_n[k], b[0], b[2], y0, y1, b[1], b[3]);
        } else {
            missing++;
            bad_any |= bad;
            if (last || bad)
                fprintf(stderr, "[CMAP] drown %s: %s\n", cm_drown_name[k],
                        bad ? "its model has a static push buffer or can't be read: not a water piece"
                            : "no object with that model in this level (after 600 frames)");
        }
    }
    s_water_tries++;
    if (!missing || bad_any || last)    /* a name not there yet: again next frame, 600 frames at most */
        cm_water_state = 1;
}

/* The water surface over a point x y z in line k's triangles: the nearest one above it when several lie over x / z
 * (a river's waterfall face over the pool at its foot: someone wading in the pool is under the face too), else 0. */
static int water_surface(int k, float x, float y0, float z, float *y)
{
    const float *b = s_wt_box[k];
    int t, found = 0;
    if (x < b[0] || x > b[2] || z < b[1] || z > b[3])
        return 0;
    for (t = cm_wt_first[k]; t < cm_wt_first[k] + cm_wt_n[k]; t++) {
        const WaterTri *w = &cm_wt[t];
        float d, l1, l2, l3, h;
        if (x < w->x0 || x > w->x1 || z < w->z0 || z > w->z1)
            continue;
        d = (w->b[2] - w->c[2]) * (w->a[0] - w->c[0]) + (w->c[0] - w->b[0]) * (w->a[2] - w->c[2]);
        if (fabsf(d) < 1e-6f)
            continue;
        l1 = ((w->b[2] - w->c[2]) * (x - w->c[0]) + (w->c[0] - w->b[0]) * (z - w->c[2])) / d;
        l2 = ((w->c[2] - w->a[2]) * (x - w->c[0]) + (w->a[0] - w->c[0]) * (z - w->c[2])) / d;
        l3 = 1.0f - l1 - l2;
        if (l1 < -1e-4f || l2 < -1e-4f || l3 < -1e-4f)
            continue;
        h = l1 * w->a[1] + l2 * w->b[1] + l3 * w->c[1];
        if (h <= y0)
            continue;
        if (!found || h < *y)
            *y = h;
        found = 1;
    }
    return found;
}

/* A character of the match who swims in water that is marked "To swim in" (his own in-water byte +0x1B5, so a tunnel under a lake stays
 * dry): the surface over him. For dive.c. */
int cmap_swim_top(uint32_t c, float *top)
{
    int k;
    if (!cm_ndrown || !cm_wm_on || MEM32(0x007FA1F8u) != cm_wm_level || !MEM8(0x007819D5u) || !cm_water_state || !MEM8(c + 0x1B5u) || !MEM16(c + 0x3AEu))
        return 0;
    for (k = 0; k < cm_ndrown; k++)
        if (s_drown_swim[k] && water_surface(k, MEMF(c + 0x78u), MEMF(c + 0x7Cu), MEMF(c + 0x80u), top))
            return 1;
    return 0;
}

int cm_drown_swim(int k) { return s_drown_swim[k]; }

/* The air and the drain of the water he swims in, -1 = the usual. For dive.c. */
void cmap_swim_air(uint32_t c, float air[2])
{
    float top;
    int k;
    air[0] = air[1] = -1.0f;
    for (k = 0; k < cm_ndrown; k++)
        if (s_drown_swim[k] && water_surface(k, MEMF(c + 0x78u), MEMF(c + 0x7Cu), MEMF(c + 0x80u), &top)) {
            memcpy(air, s_drown_air[k], sizeof s_drown_air[k]);
            return;
        }
}

/* The character is run by this copy (0x00281B00; always in a local game). */
extern void sub_00281B00(void);
static int drown_ours(uint32_t c)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_esp = g_esp;
    int yes;
    if (MEM32(0x00863D04u) == 1u)
        return 1;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address */
    g_eax = c;
    sub_00281B00();
    yes = (g_eax & 0xFFu) != 0;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_esp = r_esp;
    return yes;
}

/* That character drowns: the game's own death in water, for the copy that runs him. */
extern void conker_TestKills(int on);
void cmap_drown(uint32_t c)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx, r_esi = g_esi, r_edi = g_edi, r_ebp = g_ebp, r_esp = g_esp;
    uint32_t ctl;
    if (!drown_ours(c))
        return;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address */
    g_eax = c;
    conker_TestKills(1);                /* ("No incoming damage" of the editor's Test: water stays deadly, in a vehicle too) */
    sub_002DE9A0();
    conker_TestKills(0);
    ctl = MEM32(c + 0x568u);            /* (this death has no wait of its own: the map's holds for it too) */
    if (cmap_respawn_ticks() && va_ok(ctl) && MEM32(ctl + 0x204u) == 2u && (int16_t)MEM16(ctl + 0x212u) < 1)
        MEM16(ctl + 0x212u) = (uint16_t)cmap_respawn_ticks();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp;
}

/* A Steed's step now and then ends without a place (NaN in its whole matrix, seen 2026-12-30 with a bot in it, the moment it came down on a rock of
 * BarnOutside; the cause isn't found): who sat in it was nowhere for the rest of the match, his picture black. He dies instead, where he was last,
 * and comes back. */
static int no_number(uint32_t at) { return (MEM32(at) & 0x7F800000u) == 0x7F800000u; }
static void nowhere_frame(void)
{
    static uint32_t last[16][0x24];             /* each player's matrix and place, the last good ones */
    static uint8_t have[16];
    const uint32_t base = MEM32(0x0084A5F8u);
    uint32_t i, k;
    if (!cm_wm_on || MEM32(0x007FA1F8u) != cm_wm_level || !MEM8(0x007819D5u) || !va_ok(base))
        return;
    for (i = 0; i < 16u; i++) {
        const uint32_t c = base + i * 0x6D0u;
        if (!MEM8(c + 0x64u) || !MEM32(c + 0x568u)) {
            have[i] = 0;
            continue;
        }
        if (!no_number(c + 0x78u) && !no_number(c + 0x7Cu) && !no_number(c + 0x80u)) {
            for (k = 0; k < 0x24u; k++)
                last[i][k] = MEM32(c + 4u * k);
            have[i] = 1;
            continue;
        }
        if (!drown_ours(c))
            continue;
        for (k = 0; have[i] && k < 0x24u; k++)
            if (k < 0x10u || k >= 0x1Bu)        /* (between them its name and its kind) */
                MEM32(c + 4u * k) = last[i][k];
        if (!MEM16(c + 0x3AEu))
            continue;
        fprintf(stderr, "[CMAP] player %u is nowhere (no number for his place): he dies and comes back\n", i);
        cmap_drown(c);
    }
}

static void drown_frame(void)
{
    uint32_t base, i;
    static int told;
    if (!cm_ndrown || !cm_wm_on || MEM32(0x007FA1F8u) != cm_wm_level || !MEM8(0x007819D5u))
        return;
    if (!cm_water_state)
        cm_water_load();
    base = MEM32(0x0084A5F8u);
    if (!va_ok(base))
        return;
    for (i = 0; i < 0x81u; i++) {
        const uint32_t c = base + i * 0x6D0u;
        float x, y, z;
        int k;
        if (!MEM8(c + 0x64u) || !MEM32(c + 0x568u) || !MEM16(c + 0x3AEu))
            continue;
        x = MEMF(c + 0x78u);
        y = MEMF(c + 0x7Cu);
        z = MEMF(c + 0x80u);
        for (k = 0; k < cm_ndrown; k++) {
            const float *d = cm_drown[k];
            float top;
            if (cm_drown_name[k][0]) {
                if (!water_surface(k, x, y, z, &top))
                    continue;
                /* into water to swim in from high up: he shot through it to the bed (400 above it and more) and was hurt there. The water stops him. */
                if (s_drown_swim[k] && i < 16u && MEM8(0x00849894u + i) != 0xFDu && y > top - 300.0f && MEMF(c + 0xD0u) < -14.0f) {
                    MEMF(c + 0xD0u) = -14.0f;
                    MEMF(c + 0x3B8u) = y;       /* (where the fall began) */
                }
                if (y > top - 30.0f)
                    continue;
            } else {
                if (x < d[0] || x > d[2] || z < d[1] || z > d[3] || y > d[4] - 30.0f || y < d[5])
                    continue;
                top = d[4];
            }
            if (s_drown_swim[k]) {      /* a bot that got into it and finds no way out: five seconds, then as if it were deadly */
                static ULONGLONG since[16], seen[16];
                const ULONGLONG now = GetTickCount64();
                const int swims = MEM8(c + 0x1B5u) != 0;
                if (i >= 16u || MEM8(0x00849894u + i) != 0xFDu)
                    break;
                if (!swims && (y < top - 200.0f || y > top - 62.0f))        /* on dry ground under a lake that lies higher up (BarnOutside: 3,600 over the pond), or he can stand there */
                    continue;
                if (swim_bot_lives(i)) {        /* he swims for a bank (swim_bots.c) */
                    since[i] = 0;
                    break;
                }
                if (!since[i] || now - since[i] > (swims ? 7000u : 15500u) || (!swims && now - seen[i] > 1000u))
                    since[i] = now;
                seen[i] = now;
                if (now - since[i] < (swims ? 5000u : 15000u))         /* (who only wades along the shore dips in and out) */
                    break;
                since[i] = 0;
            }
            if (!drown_ours(c))
                break;                  /* another copy's player or bot: that copy decides its death */
            if (told++ < 40)
                fprintf(stderr, "[CMAP] drown: character %u (energy %u) at %.0f %.0f %.0f, %.0f under the water (%s)\n",
                        i, MEM16(c + 0x3AEu), x, y, z, top - y, cm_drown_name[k][0] ? cm_drown_name[k] : "box");
            cmap_drown(c);
            break;
        }
    }
}

/* From the objects hook (inside the level's set-up, before the game reads its locators). */
void cmap_objects(int level)
{
    uint32_t body = MEM32(0x0076FE00u), t = body ? MEM32(body + 0x10u) : 0, n, old, arr;
    float sc;
    int i, own;

    own_lights_done();
    if (level != cm_text_level)
        return;
    big_level();                        /* first: whatever comes next reads the level's scale */
    sc = cmap_level_scale();
    cm_blk_used = 0;
    water_forget();                     /* "drown <name>": the new level's water, read on its first frame */
    s_tp_in_load = 1;                   /* the task's fixed points, before the task starts */
    taskpoints_frame();
    s_tp_in_load = 0;
    parts_switch();
    levelbits_load(level);
    own = cm_wm_on && s_level >= 0x4B;
    if (cm_wm_level == 0x4Du) {         /* Castle Von's script ties two cogs to each cable car (0x0039CE30); without them it reads character 255 and the */
        int cogs = 0;                   /* camera's place is no number any more: no cars then */
        for (i = 0; i < s_nlocs; i++)
            cogs += strstr(s_locs[i].name, "COG_TYPE") != NULL;
        for (i = 0; i < s_nlocs && cogs < 4; i++)
            if (!strncmp(s_locs[i].name, "MP_VEHICLE_CABLECAR_", 20))
                s_locs[i--] = s_locs[--s_nlocs];
    }
    mule_prepare();
    if (!s_nlocs && !own && !s_nwarp)
        return;
    if (!t || !va_ok(t) || (n = MEM32(t)) > 8192u) {
        fprintf(stderr, "[CMAP] locadd: no locator list in this level\n");
        return;
    }
    old = MEM32(t + 4u);
    arr = cm_blk_alloc((n + (uint32_t)(s_nlocs + s_nwarp)) * 12u);
    if (!arr)
        return;
    memcpy((void *)XBOX_PTR(arr), (const void *)XBOX_PTR(old), n * 12u);
    if (s_nwarp && n) {                 /* the warps' exits: 1 and up, the level's own behind them */
        memmove((void *)XBOX_PTR(arr + (1u + (uint32_t)s_nwarp) * 12u), (const void *)XBOX_PTR(arr + 12u), (n - 1u) * 12u);
        for (i = 0; i < s_nwarp; i++) {
            char name[40];
            snprintf(name, sizeof name, "WARPTOPOINT_berriwarp_%02d", i + 1);
            if (!locator_put(arr + (1u + (uint32_t)i) * 12u, name, s_warp[i] + 7, s_warp[i][10], 0, sc))
                return;
        }
        n += (uint32_t)s_nwarp;
    }
    if (own) {      /* a multiplayer map as the world: its own markers (flags, doors, targets, spawns) belong to its own rules; the rules */
        uint32_t k, gone = 0;           /* map's script halts at the first it has no model for. The map's text brings those it wants. */
        for (k = 0; k < n; k++) {
            const uint32_t nm = MEM32(arr + k * 12u);
            const char *s = va_ok(nm) ? (const char *)XBOX_PTR(nm) : "", *m = strstr(s, "|MP_");
            uint32_t c;
            if (!m || !(c = cm_blk_alloc((uint32_t)strlen(s) + 1u)))
                continue;
            strcpy((char *)XBOX_PTR(c), s);
            for (m = strstr(s, "|MP_"); m; m = strstr(m + 1, "|MP_"))
                MEM8(c + (uint32_t)(m - s) + 1u) = 'X';
            MEM32(arr + k * 12u) = c;
            gone++;
        }
        fprintf(stderr, "[CMAP] the level's own %u multiplayer markers taken out\n", gone);
    }
    for (i = 0; i < s_nlocs; i++) {
        const LocAdd *l = &s_locs[i];
        if (!locator_put(arr + (n + (uint32_t)i) * 12u, l->name, l->p, l->yaw, l->tilt, sc))
            break;
    }
    MEM32(t) = n + (uint32_t)i;
    MEM32(t + 4u) = arr;
    fprintf(stderr, "[CMAP] locadd: %d locators added to the level's %u (scale %.2f)\n", i, n, sc);
}

/* ── Invisible walls ("tri <x y z> <x y z> <x y z> <surface>") ────────────────────────────────────────────────────
 * A closed-off exit needs a wall the boards on it don't have. The level's collision ([[0x0076FE14] + 0x10] -> a scene
 * node of kind 6, the mesh: +0x18 its parts, +0x1C -> them, 0x4C bytes each: +0 vertices (s16 x y z w), +5 the shift of
 * their fixed point, +0x10 triangles (u16 corner x 3, u16 surface), +0x14 their count, +0x18 a tree, +0x1C on two boxes)
 * gets one more part with ours, once the level's data is in place (the first frames after the load). One triangle holds
 * from one side, so a wall has both windings. The bot graph is made during the load: it takes them from here
 * (cmap_tris). */
#define WALL_MAX 1024
static float s_wall[WALL_MAX][9];
static uint16_t s_wall_surf[WALL_MAX];
static int s_walls_due;                 /* to add in this level */
static uint32_t s_wait_res;             /* the level resource at the load's end: the new one isn't there yet */

static int wall_line(const char *line)
{
    float *t = s_wall[s_nwall];
    unsigned surf;
    if (s_nwall < WALL_MAX
        && sscanf(line, "%*s %f %f %f %f %f %f %f %f %f %u", &t[0], &t[1], &t[2], &t[3], &t[4], &t[5], &t[6], &t[7], &t[8],
                  &surf) == 10)
        s_wall_surf[s_nwall++] = (uint16_t)surf;
    return 1;
}

/* A corner of a part's model in the level: its size, then the turns about z, x and y as the game's objects have them, then its place. */
static void part_point(const LevelBit *b, float x, float y, float z, float *o)
{
    const float d = 3.14159265f / 180.0f, size = b->scale * cmap_big();
    const float cz = cosf(b->lean * d), sz = sinf(b->lean * d), cx = cosf(b->tilt * d), sx = sinf(b->tilt * d), cy = cosf(b->yaw * d), sy = sinf(b->yaw * d);
    const float x1 = (x * cz - y * sz) * size, y1 = (x * sz + y * cz) * size, z1 = z * size;
    const float y2 = y1 * cx - z1 * sx, z2 = y1 * sx + z1 * cx;
    o[0] = x1 * cy + z2 * sy + b->p[0];
    o[1] = y2 + b->p[1];
    o[2] = z2 * cy - x1 * sy + b->p[2];
}

/* A wall for some: these numbers in a "tri" line stand for kinds of ground of our own, put behind the level's (a kind's first word are its flags;
 * open_fields.c): the game's own force fields are made so. Low byte 0x15 = a field. */
#define SURF_ONLY_SHC   65001u          /* the SHC walk through, the Tediz don't, shots neither */
#define SURF_ONLY_TEDIZ 65002u
#define SURF_SHOTS      65003u          /* nobody walks through, shots do */
static const uint32_t k_surf_flags[3] = { 0x00180015u, 0x00140015u, 0x000C0000u };

static int team_walls_open(void)        /* without teams, and in Infection, such walls are open, as the game's own fields are there */
{
    return gm_mode_in_play() >= GM_FFA && gm_mode_in_play() != GM_ATTACK;
}

static uint16_t surf_ours(uint16_t s)
{
    const uint32_t res = MEM32(0x0076FE14u), obj = va_ok(res) ? MEM32(res + 0x10u) : 0, k = s - SURF_ONLY_SHC;
    static uint32_t made_for, first;
    uint32_t tab, n, stride, to, i;
    if (!va_ok(obj) || !va_ok(tab = MEM32(obj + 4u)))
        return 0;
    if (made_for != tab) {              /* once a load: the table again with three more at its end */
        stride = MEM16(obj + 8u);
        n = MEM16(obj + 0xAu);
        if (stride < 4u || stride > 64u || n < 1u || n > 4096u || !(to = cm_blk_alloc((n + 3u) * stride)))
            return 0;
        memcpy((void *)XBOX_PTR(to), (const void *)XBOX_PTR(tab), n * stride);
        for (i = 0; i < 3u; i++) {
            memcpy((void *)XBOX_PTR(to + (n + i) * stride), (const void *)XBOX_PTR(tab), stride);
            MEM32(to + (n + i) * stride) = i < 2u && team_walls_open() ? 0u : k_surf_flags[i];
        }
        MEM32(obj + 4u) = made_for = to;
        MEM16(obj + 0xAu) = (uint16_t)(n + 3u);
        first = n;
        fprintf(stderr, "[CMAP] walls for one side: %u kinds of ground, three of ours from %u on\n", n, first);
    }
    return (uint16_t)(first + k);
}

int cm_team_wall(int k, float mid[3], float dir[3], int *team)
{
    int i, c;
    if (team_walls_open())
        return 0;
    for (i = 0; i + 3 < s_nwall; i++) {         /* (an upright wall is four of them: the bottom's two ends are the first two corners of the first) */
        const float *t = s_wall[i];
        float l;
        if ((s_wall_surf[i] != SURF_ONLY_SHC && s_wall_surf[i] != SURF_ONLY_TEDIZ) || (i && s_wall_surf[i - 1] == s_wall_surf[i] && !memcmp(s_wall[i - 1], t, 12)))
            continue;
        if (k--)
            continue;
        for (c = 0; c < 3; c++)
            mid[c] = (t[c] + t[3 + c]) * 0.5f;
        dir[0] = t[5] - t[2];
        dir[1] = 0.0f;
        dir[2] = t[0] - t[3];
        l = sqrtf(dir[0] * dir[0] + dir[2] * dir[2]);
        if (l < 1.0f)
            return 0;
        dir[0] /= l;
        dir[2] /= l;
        *team = s_wall_surf[i] == SURF_ONLY_TEDIZ;
        return 1;
    }
    return 0;
}

#define SURF_PLAIN 0xFFFEu              /* for walls_add: what most of this level's level ground is made of (the numbers differ in every level) */
static uint16_t surf_plain(void)
{
    static float area[1024];
    uint32_t part[CMAP_PARTS_MAX], i;
    const int cnt = cmap_level_parts(part, CMAP_PARTS_MAX);
    int j, best = 0;
    memset(area, 0, sizeof area);
    for (j = 0; j < cnt; j++) {
        const uint32_t vtx = MEM32(part[j]), tri = MEM32(part[j] + 0x10u), n = MEM32(part[j] + 0x14u);
        for (i = 0; va_ok(vtx) && va_ok(tri) && n < 2000000u && i < n; i++) {
            const uint32_t t = tri + i * 8u, a = vtx + MEM16(t) * 8u, b = vtx + MEM16(t + 2u) * 8u, c = vtx + MEM16(t + 4u) * 8u, sf = MEM16(t + 6u);
            const float ux = (float)((int16_t)MEM16(b) - (int16_t)MEM16(a)), uy = (float)((int16_t)MEM16(b + 2u) - (int16_t)MEM16(a + 2u)), uz = (float)((int16_t)MEM16(b + 4u) - (int16_t)MEM16(a + 4u));
            const float vx = (float)((int16_t)MEM16(c) - (int16_t)MEM16(a)), vy = (float)((int16_t)MEM16(c + 2u) - (int16_t)MEM16(a + 2u)), vz = (float)((int16_t)MEM16(c + 4u) - (int16_t)MEM16(a + 4u));
            const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            if (sf < 1024u && fabsf(ny) > 0.85f * sqrtf(nx * nx + ny * ny + nz * nz))
                area[sf] += fabsf(ny);
        }
    }
    for (j = 1; j < 1024; j++)
        if (area[j] > area[best])
            best = j;
    return (uint16_t)best;
}

static void levelpart_deck(const LevelBit *b)
{
    static const uint8_t tri[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
    const float *d = b->deck;
    float c[4][3];
    int i, k, back;
    if ((d[0] == d[3] || d[2] == d[4]) || s_nwall + 4 > WALL_MAX)
        return;
    part_point(b, d[0], d[1], d[2], c[0]);
    part_point(b, d[0], d[1], d[4], c[1]);
    part_point(b, d[3], d[1], d[4], c[2]);
    part_point(b, d[3], d[1], d[2], c[3]);
    for (back = 0; back < 2; back++)            /* (both sides, as the editor's walls) */
        for (i = 0; i < 2; i++, s_nwall++) {
            for (k = 0; k < 3; k++)
                memcpy(s_wall[s_nwall] + 3 * k, c[tri[i][back ? 2 - k : k]], 12);
            s_wall_surf[s_nwall] = SURF_PLAIN;
        }
    s_walls_due = 1;
}

void cmap_walls(void (*cb)(void *, const float *), void *ctx)
{
    int i;
    for (i = 0; i < s_nwall; i++)
        if (!team_walls_open() || (s_wall_surf[i] != SURF_ONLY_SHC && s_wall_surf[i] != SURF_ONLY_TEDIZ))
            cb(ctx, s_wall[i]);
}

/* ── Parts of the level that switch ("part <name> on|off") ─────────────────────────────────────────────────────────────────
 * Some levels have parts with a name (_PART_LASER_DOOR_1, Doon's first gate), all of them on after the load, each state of a thing on
 * top of the others; the map's own script switches them (message 51, 0x00367D8A), and a custom map has only its rules' script. As that
 * message does: the picture's bit in the world's instance ([0x0076FE08] + 0xC; which one: the model's list of parts [[0x0076FE00] + 0x14],
 * +0 count, +4 -> 0x14 bytes each: the full name, the name, the bit) and the collision's switch of that name (0x00066D60: the list
 * [[res + 0x10] + 0x10], +0 count, +0xC -> 12 bytes each, +8 -> { name, name, node }; the node's state is at [0x0076FE0C] + node[+0x14]). */
static int part_line(const char *kw, const char *line)
{
    char on[8] = "";
    int n = 0;
    if (!strcmp(kw, "goalpart")) {      /* goalpart <goal> <name> on|off: so once that goal has fallen, the other way before */
        if (s_npart < PART_MAX && sscanf(line, "%*s %d %47s %7s", &n, s_part[s_npart].name, on) == 3 && n > 0 && (!strcmp(on, "on") || !strcmp(on, "off"))) {
            s_part[s_npart].goal = n;
            s_part[s_npart++].on = !strcmp(on, "on");
        } else
            fprintf(stderr, "[CMAP] can't read: %s", line);
        return 1;
    }
    if (strcmp(kw, "part"))
        return 0;
    if (s_npart < PART_MAX)
        s_part[s_npart].goal = 0;
    if (s_npart < PART_MAX && sscanf(line, "%*s %47s %7s", s_part[s_npart].name, on) == 2 && (!strcmp(on, "on") || !strcmp(on, "off")))
        s_part[s_npart++].on = !strcmp(on, "on");
    else
        fprintf(stderr, "[CMAP] can't read: %s", line);
    return 1;
}

static int same_name(uint32_t at, const char *name)
{
    return va_ok(at) && !strcmp((const char *)XBOX_PTR(at), name);
}

static void parts_set(int stage)        /* -1: at the load, those of a goal as after it (the bots' ground is made then) */
{
    const uint32_t body = MEM32(0x0076FE00u), list = va_ok(body) ? MEM32(body + 0x14u) : 0, inst = MEM32(0x0076FE08u);
    const uint32_t bits = va_ok(inst) ? MEM32(inst + 0xCu) : 0, res = MEM32(0x0076FE14u), obj = va_ok(res) ? MEM32(res + 0x10u) : 0;
    const uint32_t hits = va_ok(obj) ? MEM32(obj + 0x10u) : 0, state = MEM32(0x0076FE0Cu);
    uint32_t k;
    int i, seen = 0, solid = 0;
    for (i = 0; i < s_npart; i++) {
        const int on = stage >= 0 && s_part[i].goal > stage ? !s_part[i].on : s_part[i].on;
        int found = 0;
        if (stage >= 0 && !s_part[i].goal)
            continue;
        for (k = 0; va_ok(list) && va_ok(bits) && k < MEM32(list) && k < 256u; k++) {
            const uint32_t e = MEM32(list + 4u) + k * 0x14u, bit = MEM32(e + 8u), m = 0x80u >> (bit & 7u);
            if (!same_name(MEM32(e + 4u), s_part[i].name))
                continue;
            MEM8(bits + (bit >> 3)) = (uint8_t)(on ? MEM8(bits + (bit >> 3)) | m : MEM8(bits + (bit >> 3)) & ~m);
            seen++;
            found = 1;
        }
        for (k = 0; va_ok(hits) && va_ok(state) && k < MEM32(hits) && k < 256u; k++) {
            const uint32_t r = MEM32(MEM32(hits + 0xCu) + k * 12u + 8u), node = va_ok(r) ? MEM32(r + 8u) : 0;
            if (!va_ok(node) || !same_name(MEM32(r), s_part[i].name))
                continue;
            MEM32(state + MEM32(node + 0x14u)) = (uint32_t)on;
            solid++;
            found = 1;
        }
        if (!found && stage < 0)
            fprintf(stderr, "[CMAP] part %s: this level has none of that name\n", s_part[i].name);
    }
    if (s_npart && stage < 0)
        fprintf(stderr, "[CMAP] parts: %d lines, %d pictures and %d solid parts switched\n", s_npart, seen, solid);
}

static void parts_switch(void)
{
    parts_set(-1);
}

void cmap_parts_now(void) { parts_switch(); }

/* ── Attack and Defend's goals and gates (attack.c) ─────────────────────────────────────────────────────────────────────────
 * attackers shc|tediz
 * goal <n> hack|blow <x y z> [radius [seconds [name]]]
 * goalpart <n> <part of the level> on|off, and " gate <n>" / " after <n>" at the end of a levelpart or levelbit line. */
static CmapGoal s_goal[8];
static int s_ngoal, s_attackers, s_gates_at;
static struct { uint8_t held, solid, seen, flag; } s_gate_was[2 * LB_MAX];

static int goal_line(const char *kw, const char *line)
{
    char how[8] = "";
    CmapGoal g;
    int n = 0, got, at = 0;
    if (!strcmp(kw, "attackers")) {
        s_attackers = strstr(line, "tediz") != NULL;
        return 1;
    }
    if (strcmp(kw, "goal"))
        return 0;
    memset(&g, 0, sizeof g);
    g.r = 250.0f;
    g.secs = 8.0f;
    got = sscanf(line, "%*s %d %7s %f %f %f %f %f %n", &n, how, &g.p[0], &g.p[1], &g.p[2], &g.r, &g.secs, &at);
    if (got < 5 || n < 1 || n > 8) {
        fprintf(stderr, "[CMAP] can't read: %s", line);
        return 1;
    }
    g.blow = !strcmp(how, "blow");
    g.r = g.r < 50.0f ? 50.0f : g.r > 2000.0f ? 2000.0f : g.r;
    g.secs = g.secs < 1.0f ? 1.0f : g.secs > 120.0f ? 120.0f : g.secs;
    if (got >= 7 && at > 0) {
        snprintf(g.name, sizeof g.name, "%s", line + at);
        cm_trim(g.name);
    }
    s_goal[n - 1] = g;
    if (n > s_ngoal)
        s_ngoal = n;
    return 1;
}

static void goals_reset(void)
{
    memset(s_goal, 0, sizeof s_goal);
    memset(s_gate_was, 0, sizeof s_gate_was);
    s_ngoal = s_attackers = 0;
    s_gates_at = -1;
}

int cmap_goals(const CmapGoal **g)
{
    if (g)
        *g = s_goal;
    return s_ngoal;
}

int cmap_attackers(void)
{
    return s_attackers;
}

/* The gates as they are after `stage` goals. An object that isn't there: neither test hits it (+0x9F = 0x20) and it isn't drawn (+0xC4 bit 2, its countdown
 * +0xE0 endless: as challenge.c hides the chocolates; +0xEE its see-through number). */
void cmap_gates(int stage)
{
    int r;
    if (!cmap_armed())
        return;
    if (stage != s_gates_at) {
        s_gates_at = stage;
        parts_set(stage);
    }
    berri_asset_gates(stage);
    if (!s_nlpart || !levelpart_object(s_nlpart - 1))
        return;
    for (r = 0; r < s_nlpart; r++) {
        const LevelBit *b = &s_lb[s_lline[r]];
        const uint32_t ob = levelpart_object(r);
        const int there = (!b->gate || stage < b->gate) && (!b->after || stage >= b->after);
        if ((!b->gate && !b->after) || !ob)
            continue;
        if (!there) {
            if (!s_gate_was[r].held) {
                s_gate_was[r].held = 1;
                s_gate_was[r].solid = MEM8(ob + 0x9Fu);
                s_gate_was[r].seen = MEM8(ob + 0xEEu);
                s_gate_was[r].flag = MEM8(ob + 0xC4u);
                fprintf(stderr, "[CMAP] gate: %s is gone\n", b->name);
            }
            MEM8(ob + 0x9Fu) = 0x20;
            MEM8(ob + 0xC4u) |= 4u;
            MEM32(ob + 0xE0u) = 0x40000000u;
            MEM8(ob + 0xEEu) = 0;
        } else if (s_gate_was[r].held) {
            s_gate_was[r].held = 0;
            MEM8(ob + 0x9Fu) = s_gate_was[r].solid;
            MEM8(ob + 0xC4u) = s_gate_was[r].flag;
            MEM32(ob + 0xE0u) = 0;
            MEM8(ob + 0xEEu) = s_gate_was[r].seen;
            fprintf(stderr, "[CMAP] gate: %s stands there\n", b->name);
        }
    }
}

/* Attack and Defend: a team's normal spawns are where it starts (their groups' own names are given back to their teams every frame by the rules' script);
 * places of the mode's own from the start leave them out. */
static void goals_spawns(void)
{
    static const char *const base[2] = { "MP_SPAWN_FORTBASESHC", "MP_SPAWN_FORTBASET" };
    int own[2] = { 0, 0 }, i, s;
    for (i = 0; i < s_nlocs; i++)
        for (s = 0; s < 2; s++)
            own[s] |= !strncmp(s_locs[i].name, s == s_attackers ? "MP_SPAWN_ATK0" : "MP_SPAWN_DEF0", 13);
    for (i = 0; i < s_nlocs; i++)
        if (!strncmp(s_locs[i].name, "MP_SPAWN_FORTSUB", 16) || (!strncmp(s_locs[i].name, "MP_SPAWN_BASE", 13) && isdigit((unsigned char)s_locs[i].name[13])))   /* (more bases: the goals say where to come back) */
            s_locs[i--] = s_locs[--s_nlocs];
    for (i = 0; i < s_nlocs; i++)
        for (s = 0; s < 2; s++) {
            const size_t n = strlen(base[s]);
            char t[48];
            if (strncmp(s_locs[i].name, base[s], n) || (!s && 0))
                continue;
            if (own[s]) {
                s_locs[i--] = s_locs[--s_nlocs];
                break;
            }
            snprintf(t, sizeof t, "%s%s", s == s_attackers ? "MP_SPAWN_ATK0" : "MP_SPAWN_DEF0", s_locs[i].name + n);
            memcpy(s_locs[i].name, t, sizeof t);
            break;
        }
}

/* More than one base a team (the user 2026-12-29: "Can we bump this up to be more than 2? 2 is pretty restrictive"): groups BASE2 to BASE8 + SHC / T;
 * the files of before call the second FORTSUB<SHC|T>. A match starts at a random open group of the side, so the side is cut out of these names: such a group
 * begins shut (mp_spawn_table_build 0x002B7A80), and bases_frame opens it once everybody has started. Until now the second was kept shut by Fortress Deux's
 * own script alone: under One Flag's, Tower Hold's and the other maps' rules half a team started there. One digit: the respawn camera is found by the group's
 * name anywhere in a locator's (0x002B7740), and the pane's list holds 16. */
static void bases_names(void)
{
    int i;
    for (i = 0; i < s_nlocs; i++) {
        char *n = s_locs[i].name, t[64], *e;
        if (!strncmp(n, "MP_SPAWN_FORTSUB", 16)) {
            snprintf(t, sizeof t, "MP_SPAWN_BASE2%s", n + 16);
            snprintf(n, sizeof s_locs[i].name, "%s", t);
        }
        if (strncmp(n, "MP_SPAWN_BASE", 13) || n[13] < '2' || n[13] > '8')
            continue;
        s_bases = 1;
        if (!strstr(n, "_CAMERA") && ((e = strstr(n, "_SHC")) != NULL || (e = strstr(n, "_TEDIZ")) != NULL))
            *e = 0;
    }
}

/* Infection's own start (the Berri Editor's "Infection start", the user 2026-12-30): places named MP_SPAWN_INFECT<...>_SHC. Everybody starts as SHC there,
 * so in that mode they take the place, and the name, of the SHC's first base: the rules' script, the bots and the way back after a class change then find
 * them as any map's. In every other mode they are nothing. */
static void infection_start(void)
{
    static const char own[] = "MP_SPAWN_INFECT", base[] = "MP_SPAWN_FORTBASESHC";
    const size_t no = sizeof own - 1, nb = sizeof base - 1;
    const int on = gm_mode_in_play() == GM_INF;
    int i, n = 0;
    for (i = 0; i < s_nlocs; i++)
        n += !strncmp(s_locs[i].name, own, no);
    if (!n)
        return;
    for (i = 0; i < s_nlocs; i++)
        if (on ? !strncmp(s_locs[i].name, base, nb) && !strstr(s_locs[i].name, "_CAMERA") : !strncmp(s_locs[i].name, own, no))
            s_locs[i--] = s_locs[--s_nlocs];
    if (!on)
        return;
    for (i = 0; i < s_nlocs; i++)
        if (!strncmp(s_locs[i].name, own, no)) {
            char t[sizeof s_locs[0].name + sizeof base];
            snprintf(t, sizeof t, "%s%s", base, s_locs[i].name + no);
            snprintf(s_locs[i].name, sizeof s_locs[i].name, "%s", t);
        }
    fprintf(stderr, "[CMAP] Infection's own start: %d place%s instead of the SHC's\n", n, n == 1 ? "" : "s");
}

static void bases_frame(void)
{
    const uint32_t tab = MEM32(0x0084A220u), names = MEM32(0x0084A224u);
    const int n = (int)MEM32(0x007FAAACu);
    int k, opened = 0;
    if (!s_bases || !cmap_armed() || !va_ok(tab) || !va_ok(names) || MEM32(0x00863D08u) != 3u || ++s_base_wait < 60)
        return;
    for (k = 0; k < n && k < 127; k++) {        /* (a place's number is a signed byte) */
        const char *g = (const char *)XBOX_PTR(names + 0x20u * (uint32_t)k);
        const uint32_t at = tab + 0x18u * (uint32_t)k + 0x17u;
        if (!strncmp(g, "BASE", 4) && g[4] >= '2' && g[4] <= '8' && (g[5] == 'T' || g[5] == 'S')) {
            MEM8(at) = (uint8_t)((MEM8(at) & 0xFCu) | (g[5] == 'T'));
            opened++;
        }
    }
    if (s_base_wait == 60)
        fprintf(stderr, "[CMAP] the other bases are open now: %d places\n", opened);
}

static int part_off(uint32_t node)      /* that switch of the collision is off by the map's text: its ground is not there */
{
    const uint32_t state = MEM32(0x0076FE0Cu);
    return s_npart && va_ok(state) && MEM32(state + MEM32(node + 0x14u)) == 0;
}

/* The meshes (kind 6) under node n, in the order the game's queries (0x003D6560) walk them. */
typedef struct { uint32_t mesh; int switched; } LevelMesh;
#define LEVEL_MESHES 64
static int mesh_walk(uint32_t n, int switched, LevelMesh *m, int k, int level)     /* level: the level's own, whose switches "part" sets */
{
    for (; n && k < LEVEL_MESHES; n = MEM32(n + 0xCu)) {
        const uint32_t kind = MEM32(n + 0x10u);
        if (kind == 6u) {
            m[k].mesh = n;
            m[k++].switched = switched;
        } else if (MEM32(n + 4u) && !(level && kind == 13u && part_off(n)))
            k = mesh_walk(MEM32(n + 4u), switched || kind == 13u, m, k, level);
    }
    return k;
}

static uint32_t mesh_node(uint32_t n)
{
    LevelMesh m[LEVEL_MESHES];
    return mesh_walk(n, 0, m, 0, 0) ? m[0].mesh : 0;
}

static int level_meshes(LevelMesh *m)
{
    const uint32_t res = MEM32(0x0076FE14u), obj = res ? MEM32(res + 0x10u) : 0;
    return obj ? mesh_walk(MEM32(obj), 0, m, 0, 1) : 0;
}

/* The mesh that takes what we add. Most levels have one. HauntedHouse has 12, some others 2 to 17: all but one of them
 * hang under a switch (a node of kind 13, on after the load; the game turns one off by its name, 0x00066D60, and its
 * ground is gone with it, ours too if it stood there). So: the one without a switch, which every query walks. */
uint32_t cmap_level_mesh(void)
{
    LevelMesh m[LEVEL_MESHES];
    const int n = level_meshes(m);
    int i;
    for (i = 0; i < n; i++)
        if (!m[i].switched)
            return m[i].mesh;
    return n ? m[0].mesh : 0;
}

static uint32_t s_own_parts;            /* how many of that mesh's parts are the level's own (ours come behind), 0 = all */
void cmap_parts_adding(uint32_t have)
{
    if (!s_own_parts)
        s_own_parts = have;
}

/* The parts of the level's own collision, all meshes, without what we added: their entries (0x4C bytes each). */
int cmap_level_parts(uint32_t *e, int max)
{
    LevelMesh m[LEVEL_MESHES];
    const int n = level_meshes(m);
    const uint32_t ours = cmap_level_mesh();
    int i, k = 0;
    for (i = 0; i < n; i++) {
        const uint32_t arr = MEM32(m[i].mesh + 0x1Cu);
        uint32_t j, cnt = MEM32(m[i].mesh + 0x18u);
        if (m[i].mesh == ours && s_own_parts && cnt > s_own_parts)
            cnt = s_own_parts;
        for (j = 0; j < cnt && k < max; j++)
            e[k++] = arr + j * 0x4Cu;
    }
    return k;
}

/* Ground that kills whoever touches it: a triangle's surface number (+6) is a row of the collision's surface table (its header's +4, +8 the
 * row's size, +0xA how many), the row's low five bits its kind, 8 = lava, goo (nine story levels have some). */
int cmap_deadly_tris(void (*cb)(void *, const float *), void *ctx)
{
    const uint32_t res = MEM32(0x0076FE14u), obj = res ? MEM32(res + 0x10u) : 0;
    uint32_t part[CMAP_PARTS_MAX], list, size, rows, i, t, k, c;
    const int cnt = obj ? cmap_level_parts(part, CMAP_PARTS_MAX) : 0;
    int j, n = 0;
    if (!cnt || !va_ok(list = MEM32(obj + 4u)) || (size = MEM16(obj + 8u)) < 4u)
        return 0;
    rows = MEM16(obj + 0xAu);
    for (j = 0; j < cnt; j++) {
        const uint32_t vtx = MEM32(part[j]), tri = MEM32(part[j] + 0x10u), nt = MEM32(part[j] + 0x14u);
        const float s = cmap_level_scale() / (float)(1 << MEM8(part[j] + 5u));
        if (!va_ok(vtx) || !va_ok(tri) || nt > 2000000u)
            continue;
        for (i = 0; i < nt; i++) {
            const uint32_t sf = MEM16((t = tri + i * 8u) + 6u);
            float q[9];
            if (sf >= rows || (MEM32(list + sf * size) & 0x1Fu) != 8u)
                continue;
            for (k = 0; k < 3; k++)
                for (c = 0; c < 3; c++)
                    q[k * 3 + c] = (float)(int16_t)MEM16(vtx + MEM16(t + k * 2u) * 8u + c * 2u) * s;
            cb(ctx, q);
            n++;
        }
    }
    return n;
}

/* ── What stands in the way for good: the story's objects that never move ─────────────────────────────────────────────
 * A shut door, boards, barbed wire: each live object's model has a collision of the same build as the level's, at its
 * model entry's +0x14 (the entry: object +0x60 -> its resource record, +0x24 -> a load record, +0x18), and the wall test
 * 0x002A0F00 asks it with the object's matrix (+0x20) while +0xC2 is 0 and +0x9F has neither 0x20 nor 0x40 (Verified in
 * memory, 2026-12-20). The bots' graph is made from triangles, so a door counted only where the map had an invisible wall
 * behind it. +0x88 = the object's behaviour: 0 = it never moves; a swing door ("still" takes that away), the windmill's
 * blades and the water have one and are left out (bots do go through swing doors). RECOMP_CMAP_SOLID=0: none, as before. */
static void solid_mesh(uint32_t mesh, const float *m, void (*cb)(void *, const float *), void *ctx)
{
    const uint32_t cnt = MEM32(mesh + 0x18u), arr = MEM32(mesh + 0x1Cu);
    uint32_t j, i;
    for (j = 0; j < cnt && j < 64u; j++) {
        const uint32_t e = arr + j * 0x4Cu;
        uint32_t vtx, tri, n;
        float s;
        if (!gread(e, 0x4Cu))
            return;
        vtx = MEM32(e);
        tri = MEM32(e + 0x10u);
        n = MEM32(e + 0x14u);
        s = 1.0f / (float)(1 << MEM8(e + 5u));
        if (n > 20000u || !gread(tri, n * 8u))
            continue;
        for (i = 0; i < n; i++) {
            float q[9];
            int k, c, ok = 1;
            for (k = 0; k < 3; k++) {
                const uint32_t v = vtx + MEM16(tri + i * 8u + (uint32_t)k * 2u) * 8u;
                float p[3];
                if (!gread(v, 6u)) {
                    ok = 0;
                    break;
                }
                for (c = 0; c < 3; c++)
                    p[c] = (float)(int16_t)MEM16(v + (uint32_t)c * 2u) * s;
                for (c = 0; c < 3; c++)
                    q[k * 3 + c] = p[0] * m[c] + p[1] * m[4 + c] + p[2] * m[8 + c] + m[12 + c];
            }
            if (ok)
                cb(ctx, q);
        }
    }
}

/* Every mesh of one of our level parts, but those of a state that is switched off. */
static void solid_meshes(uint32_t n, uint32_t state, const float *m, void (*cb)(void *, const float *), void *ctx, int deep)
{
    for (; n && gread(n, 0x20u) && deep < 24; n = MEM32(n + 0xCu)) {
        const uint32_t kind = MEM32(n + 0x10u);
        if (kind == 6u)
            solid_mesh(n, m, cb, ctx);
        else if (MEM32(n + 4u) && !(kind == 13u && va_ok(state) && MEM32(state + MEM32(n + 0x14u)) == 0))
            solid_meshes(MEM32(n + 4u), state, m, cb, ctx, deep + 1);
    }
}

static void middle_tri(void *ctx, const float *q)
{
    float *b = (float *)ctx;            /* lo, hi */
    int k;
    for (k = 0; k < 9; k++) {
        b[k % 3] = fminf(b[k % 3], q[k]);
        b[3 + k % 3] = fmaxf(b[3 + k % 3], q[k]);
    }
}
int cmap_object_middle(uint32_t ob, float mid[3], float *half)      /* half: half its height, or NULL */
{
    float m[16], b[6] = { 1e9f, 1e9f, 1e9f, -1e9f, -1e9f, -1e9f };
    uint32_t rec, ld, e, col;
    int k;
    if (!gread(ob, 0x150u) || !gread(rec = MEM32(ob + 0x60u), 0x28u) || !gread(ld = MEM32(rec + 0x24u), 0x1Cu) || !gread(e = MEM32(ld + 0x18u), 0x18u)
        || !gread(col = MEM32(e + 0x14u), 4u) || !gread(MEM32(col), 0x20u))
        return 0;
    for (k = 0; k < 16; k++)
        m[k] = MEMF(ob + 0x20u + 4u * (uint32_t)k);
    if (m[15] != 1.0f)
        return 0;
    solid_meshes(MEM32(col), MEM32(ob + 0x140u), m, middle_tri, b, 0);
    for (k = 0; k < 3; k++)
        mid[k] = (b[k] + b[3 + k]) * 0.5f;
    if (half)
        *half = b[0] <= b[3] ? (b[4] - b[1]) * 0.5f : 0.0f;
    return b[0] <= b[3];
}

/* Attack and Defend: the solid part of whatever is there until that goal has fallen: named parts of the level, objects, pieces. */
int cmap_gate_tris(int goal, void (*cb)(void *, const float *), void *ctx)
{
    const uint32_t res = MEM32(0x0076FE14u), obj = va_ok(res) ? MEM32(res + 0x10u) : 0, hits = va_ok(obj) ? MEM32(obj + 0x10u) : 0;
    float m[16];
    uint32_t k;
    int i, r, c, n = 0;
    for (i = 0; i < s_npart; i++) {
        if (s_part[i].goal != goal || s_part[i].on)
            continue;
        for (k = 0; va_ok(hits) && k < MEM32(hits) && k < 256u; k++) {
            const uint32_t rec = MEM32(MEM32(hits + 0xCu) + k * 12u + 8u), node = va_ok(rec) ? MEM32(rec + 8u) : 0;
            if (!va_ok(node) || !same_name(MEM32(rec), s_part[i].name))
                continue;
            for (c = 0; c < 16; c++)
                m[c] = c % 5 ? 0.0f : c == 15 ? 1.0f : cmap_level_scale();
            solid_meshes(MEM32(node + 4u), 0, m, cb, ctx, 0);
            n++;
        }
    }
    for (r = 0; r < s_nlpart; r++) {
        const LevelBit *b = &s_lb[s_lline[r]];
        const uint32_t ob = levelpart_object(r);
        uint32_t rec, ld, e, col;
        if ((b->gate != goal && !(b->door.how == DOOR_GOAL && (int)b->door.n == goal)) || !ob || !gread(rec = MEM32(ob + 0x60u), 0x28u) || !gread(ld = MEM32(rec + 0x24u), 0x1Cu)
            || !gread(e = MEM32(ld + 0x18u), 0x18u) || !gread(col = MEM32(e + 0x14u), 4u) || !gread(MEM32(col), 0x20u))
            continue;
        for (c = 0; c < 16; c++)
            m[c] = MEMF(ob + 0x20u + 4u * (uint32_t)c);
        if (m[15] != 1.0f)
            continue;
        solid_meshes(MEM32(col), MEM32(ob + 0x140u), m, cb, ctx, 0);
        n++;
    }
    return n + berri_asset_gate_tris(goal, cb, ctx);
}

int cmap_solid_objects(void (*cb)(void *, const float *), void *ctx)
{
    const uint32_t base = MEM32(0x008471B8u), cnt = MEM32(0x0076FD10u);
    const char *env = getenv("RECOMP_CMAP_SOLID");
    uint32_t i;
    int n = 0;
    if (env && *env == '0')
        return 0;
    levelparts_switch();
    for (i = 0; base && cnt < 4096u && i < cnt; i++) {
        const uint32_t ob = base + i * 0x150u;
        uint32_t rec, ld, e, col, mesh;
        float m[16];
        int k;
        if (!gread(ob, 0x150u) || MEM32(ob + 0x88u) || MEM8(ob + 0xC2u) || (MEM8(ob + 0x9Fu) & 0x60u)
            || !gread(rec = MEM32(ob + 0x60u), 0x28u) || !gread(ld = MEM32(rec + 0x24u), 0x1Cu)
            || !gread(e = MEM32(ld + 0x18u), 0x18u) || !gread(col = MEM32(e + 0x14u), 4u) || !gread(MEM32(col), 0x20u)
            || !(mesh = mesh_node(MEM32(col))) || !gread(mesh, 0x20u))
            continue;
        for (k = 0; k < 16; k++)
            m[k] = MEMF(ob + 0x20u + 4u * (uint32_t)k);
        if (m[15] != 1.0f)
            continue;                   /* (its matrix isn't made yet) */
        k = (int)i - (int)MEM16(0x0076FD0Au);
        if (k >= 0 && k < s_nlpart && (s_lb[s_lline[k]].gate || s_lb[s_lline[k]].door.how))
            continue;                   /* a gate will be gone, a door open: the bots' ground goes through it */
        if (s_nlpart && k >= 0 && k < s_nlpart && s_lpart[k] >= 0)
            solid_meshes(MEM32(col), MEM32(ob + 0x140u), m, cb, ctx, 0);
        else
            solid_mesh(mesh, m, cb, ctx);
        n++;
    }
    return n;
}

/* The level's own scale (the level resource's +0x24 on the diagonal of the matrix at 0x0076FE20): world = collision
 * vertex / 2^shift x this. */
float cmap_level_scale(void)
{
    const float v = MEMF(0x0076FE20u);
    return v > 0.01f && v < 100.0f ? v : 1.0f;
}

static void walls_add(uint32_t mesh)
{
    const uint32_t cnt = MEM32(mesh + 0x18u), old = MEM32(mesh + 0x1Cu), n = (uint32_t)s_nwall;
    const float unit = 1.0f / (float)(1 << MEM8(old + 5u)), inv = 1.0f / (unit * cmap_level_scale());
    const uint32_t vs = cm_blk_alloc(n * 24u), ts = cm_blk_alloc(n * 8u), ls = cm_blk_alloc(n * 2u), leaf = cm_blk_alloc(12u);
    const uint32_t arr = cm_blk_alloc((cnt + 1u) * 0x4Cu), e = arr + cnt * 0x4Cu;
    float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
    uint32_t i, k, c;
    if (!vs || !ts || !ls || !leaf || !arr) {
        fprintf(stderr, "[CMAP] walls: no room\n");
        return;
    }
    for (i = 0; i < n; i++) {
        for (k = 0; k < 3; k++)
            for (c = 0; c < 3; c++) {
                const long r = lroundf(s_wall[i][k * 3 + c] * inv);
                const int16_t v = (int16_t)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
                const float b = (float)v * unit;        /* the boxes are in the collision's own units */
                MEM16(vs + (i * 3u + k) * 8u + c * 2u) = (uint16_t)v;
                lo[c] = fminf(lo[c], b);
                hi[c] = fmaxf(hi[c], b);
            }
        MEM16(ts + i * 8u) = (uint16_t)(i * 3u);
        MEM16(ts + i * 8u + 2u) = (uint16_t)(i * 3u + 1u);
        MEM16(ts + i * 8u + 4u) = (uint16_t)(i * 3u + 2u);
        MEM16(ts + i * 8u + 6u) = s_wall_surf[i] == SURF_PLAIN ? surf_plain() : s_wall_surf[i] >= SURF_ONLY_SHC && s_wall_surf[i] <= SURF_SHOTS ? surf_ours(s_wall_surf[i]) : s_wall_surf[i];
        MEM16(ls + i * 2u) = (uint16_t)i;
    }
    MEM16(leaf) = 1;                    /* the tree: one leaf with all of them */
    MEM16(leaf + 2u) = (uint16_t)n;
    MEM32(leaf + 4u) = ls;
    memcpy((void *)XBOX_PTR(arr), (const void *)XBOX_PTR(old), cnt * 0x4Cu);
    memcpy((void *)XBOX_PTR(e), (const void *)XBOX_PTR(old), 0x4Cu);
    MEM32(e) = vs;
    MEM32(e + 0x10u) = ts;
    MEM32(e + 0x14u) = n;
    MEM32(e + 0x18u) = leaf;
    for (k = 0; k < 3; k++) {
        MEMF(e + 0x1Cu + k * 4u) = lo[k] - 1.0f;
        MEMF(e + 0x28u + k * 4u) = hi[k] + 1.0f;
        MEMF(e + 0x34u + k * 4u) = lo[k] - 1.0f;
        MEMF(e + 0x40u + k * 4u) = hi[k] + 1.0f;
    }
    cmap_parts_adding(cnt);
    MEM32(mesh + 0x1Cu) = arr;
    MEM32(mesh + 0x18u) = cnt + 1u;
    fprintf(stderr, "[CMAP] walls: %u triangles added to the level's collision\n", n);
}

/* From the end of the level load: the level's data isn't in place yet ([0x0076FE14] still leads to the one before). */
void cmap_level_loaded(void)
{
    s_wait_res = MEM32(0x0076FE14u);
    s_walls_due = s_nwall > 0;
    s_own_parts = 0;
}

static void walls_frame(void)
{
    const uint32_t res = MEM32(0x0076FE14u);
    uint32_t mesh;
    if (!s_walls_due || (int)MEM32(0x007FA1F8u) != cm_text_level || !res || res == s_wait_res || !MEM32(0x0076FE00u))
        return;
    s_walls_due = 0;
    if ((mesh = cmap_level_mesh()) != 0)
        walls_add(mesh);
}

/* Every frame, on the game thread. */
int cm_cable_car(int k, float a[3], float b[3])
{
    int i, j;
    for (i = 0; i < s_nlocs; i++) {
        char end[40];
        if (strncmp(s_locs[i].name, "MP_VEHICLE_CABLECAR_", 20) || k--)
            continue;
        snprintf(end, sizeof end, "MP_CABLECAR_END_%s", s_locs[i].name + 20);
        for (j = 0; j < s_nlocs; j++)
            if (!strcmp(s_locs[j].name, end)) {
                memcpy(a, s_locs[i].p, 12);
                memcpy(b, s_locs[j].p, 12);
                return 1;
            }
        return 0;
    }
    return 0;
}

/* Cable cars (Castle Von Tedistein's; a character of type 0x35 made from "MP_VEHICLE_CABLECAR_<n>"): each runs by itself between its two ends
 * once somebody says go, block +0xF68. The original's script does (message 156, 0x0039D5C0); under Fortress Deux's rules nobody. */
static void cable_cars_go(void)
{
    const uint32_t chars = MEM32(0x0084A5F8u), type = MEM32(0x0084A5FCu);
    uint32_t i;
    static int said;
    if (!cmap_armed() || cm_wm_level == 0x4Du || !va_ok(chars) || !va_ok(type))
        return;
    for (i = 16; i < 0x80u; i++) {
        uint32_t v;
        if (MEM8(type + i) != 0x35u || !va_ok(v = MEM32(chars + i * 0x6D0u + 0x570u)))
            continue;
        if (MEM32(v + 0xF74u) && !MEM8(v + 0xF68u)) {      /* (its round, by which its step divides, is read) */
            MEM8(v + 0xF69u) = 0;
            MEM8(v + 0xF68u) = 1;
            if (said++ < 8)
                fprintf(stderr, "[CMAP] cable car (character %u) runs, a round of %u ms\n", i, MEM32(v + 0xF74u));
        }
    }
}

static void terminals_frame(void);

void cmap_frame(void)
{
    cable_cars_go();
    terminals_frame();
    bases_frame();
    levelbits_frame();
    levelparts_switch();
    if (cm_wm_on && MEM32(0x007FA1F8u) == cm_wm_level && MEM8(0x007819D5u))
        doors_frame(NULL);
    walls_frame();
    taskpoints_frame();
    nowhere_frame();
    drown_frame();
    ladders_remote();
    divers_remote();
    cmap_nav_frame();
    live_frame();
}

/* ── Custom maps in the game's own map list ───────────────────────────────────────────────────────────────────────
 * The user (2026-12-12): "you need to hit right/left to move between the default map list and custom map list on the map
 * menu. Moving right goes to custom maps, left back to the default/vanilla maps." In every map list of the game
 * (Dumbots, and the host's for System Link and online: one function, mp_map_list_run 0x0023FAD0).
 *
 * A custom map is a map file with a "mapname" line, wherever src/map_files.c finds one: maps\mp.berri, addons\maps\multi,
 * the developer switch RECOMP_CUSTOM_MAPS.
 * Its header words (read here, skipped by cmap_line): mapname <name>, author <text>, about <text>, players <n>,
 * picture <file>.png (map_picture.c) or a folder, world <story level name> (none = the donor's own world), nosets (the donor's vehicle / object sets
 * left out: the story world needs their memory), modes <ctf tdm ffa gg> (the modes the Gamemode row offers on it; no line =
 * all four). The donor is the file's "level" line, 0x4B + the original map.
 *
 * How (2026-12-19): the game's map table 0x00776F20 has room for 100 maps and uses 8. Each custom map gets a row of its
 * own after them (index 8, 9, ...): the donor's level, so the game stays in multiplayer with its task, text and
 * settings; a copy of the donor's info record with our name and player count; and an id of its own. "Which map" is then
 * the game's own index [0x0077627C] everywhere: the lobby, the match's start (mp_match_setup 0x002408C0 reads the row),
 * a rematch, the host's map change and a host leaving. The host sends the id to the joiners in the game's own receipted
 * messages, and a copy without that map gets the game's "haven't got the level" message instead of another world. The
 * table's count stays 8 (Quick Match, Precompile Shaders and the console go through the eight); only the two lookups of
 * an id see ours too (cmap_lookup_begin / _end).
 *
 * The list: the game's runs on with the donor as its hovered map (its cursor [0x008757CC] set to the donor, up / down
 * taken from the menu bits [0x00776238]), so X Configure and the Dumbot setup are the donor's and apply to the match;
 * the names drawn are ours (0x0020C570's wrapper) and after it the index is our row's. */
#define CM_MAX        16
#define CM_BITS       0x00776238u       /* menu presses: 1 up, 2 down, 4 left, 8 right, 0x10 A */
#define CM_CURSOR     0x008757CCu       /* the map list's cursor (s8) */
#define CM_PICKED     0x00849C25u       /* the list's pick made (A) */
#define CM_LIST_RET   0x0023FE1Du       /* 0x0020C570 called from mp_map_list_run */
#define CM_INDEX      0x0077627Cu       /* s8: the map (lobby, match); ours are CM_ROW0 + */
#define CM_COUNT      0x00777EC0u       /* the table's rows in use: 8 */
#define CM_ROW0       8u
#define CM_REC        0x100u            /* bytes of an info record copied (fields to +0x6C are known) */
#define CM_DESC       0x18Cu            /* a list row: +0 the text (0x40 wide characters), +0x100 0 */

typedef struct {
    char path[MAP_PATH_CAP];            /* the map file (map_files.h) */
    int modes;                          /* a bit for each of k_cm_mode */
    char name[64], author[64], about[192], world[32];
    char mode[48];                      /* its "mode <name>" section, "" = a map file without sections */
    char picture[40];                   /* its picture's folder below MPlevelpictures (the asset cache's), "" = the donor's */
    int donor;                          /* the file's "level" line (0x4B + map) */
    int players, nosets;
    int8_t r_lives, r_time, r_radar;    /* its "rules" line: -1 = the host decides */
    uint16_t vehicles;                  /* its "vehicles" line: a bit for each type its terminals offer, 0xFFFF = all */
    int8_t cls[6];                      /* its "classes" line, by k_cm_class: how many a side, 0 = not on this map, -1 = as many as like */
    char base_name[2][8][32];           /* its "basename" lines: a side, base 1 to 8 */
    int rules, base;                    /* a hidden row: this map (s_cm[base]) under another original's rules, CMAP_ONEFLAG / _TOWER; else 0 */
} CustomMap;
#define CM_ALL (CM_MAX * 5)             /* the maps shown, then their hidden rows (the table's index is a signed byte) */
static CustomMap s_cm[CM_ALL];
#define CM_VEHICLES 6
static const struct { const char *word; int type; } k_cm_vehicle[CM_VEHICLES] = { { "rhog", 3 }, { "toad", 4 }, { "dragon", 10 }, { "tankus", 2 }, { "steed", 1 }, { "mule", 5 } };
#define CM_CLASSES 5
static const struct { const char *word; uint32_t rec, kind; } k_cm_class[CM_CLASSES] = {     /* where the map's record has its limit, the class table's kind */
    { "demolisher=", 0x3C, 1 }, { "thermophile=", 0x3D, 3 }, { "longranger=", 0x3E, 4 }, { "skyjockey=", 0x3F, 5 }, { "sneeker=", 0x40, 6 },
};
static int s_ncm, s_ncm_shown;
static int s_rules_want;                /* the Gamemode row's pick while the mode is Map: 0 the map's own rules, CMAP_ONEFLAG, CMAP_TOWER */
static int s_cm_on;                     /* the list shows the custom maps */
static int s_cm_cur;                    /* their cursor */
static int s_cm_vanilla_cur = -1;       /* the game's cursor when we switched over (back to it on left) */
static int s_cm_armed = -1;             /* the custom map playing now (its text is read), -1 none */
/* nosets: the vehicle / object sets' flags, our record's +0x30..+0x3A, 0 for the load. Not +0x3B..+0x40, the six classes
 * (until 2026-12-19): the host answers a late joiner's class pick by them, and a match started again from a match (the
 * pause's Restart) unloaded the class packages in mid-change, which the game's asset table doesn't survive (rings in its
 * chains, a freeze at the next change). */
#define CM_NSETS 0x0Bu
static uint8_t s_cm_sets[CM_NSETS];     /* them before */
static uint32_t s_cm_sets_rec;          /* that record (to put back), 0 none */
static int s_cm_was_picked, s_cm_in_list;
static int s_cm_rows;                   /* how many rows of ours the table holds */
static uint32_t s_cm_mem;               /* guest block: CM_MAX info records, then each map's strings */
static DWORD s_cm_seen;

static void cm_trim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = 0;
}

/* Can a custom map load Level\<name> (its slimmed copy is in the asset cache, or a developer folder serves one)? */
int cmap_dev_packages;

static int package_ready(const char *level, int rules)   /* rules: 1 = as the rules; CMAP_ONEFLAG, CMAP_TOWER = a world under them */
{
    char rel[128];
    if (rules > 1)
        snprintf(rel, sizeof rel, CAFF_WORLD_PATH, caff_slim_as[rules - CMAP_ONEFLAG][0], level);
    else
        snprintf(rel, sizeof rel, rules ? CAFF_RULES_PATH : CAFF_SLIM_PATH, level);
    return cmap_dev_packages || caff_assets_has(rel);
}

static void cm_add(const CustomMap *m, const char *path)
{
    const uint32_t donor = m->donor >= 0x4B && m->donor <= 0x52 ? MEM32(0x0069CF90u + 4u * (uint32_t)m->donor) : 0;
    if (s_ncm >= CM_MAX || !m->name[0] || !va_ok(donor))
        return;
    /* A story world and its rules only load together slimmed (the game halts when its 32 MB heap is full): without
     * the slimmed copies (the asset cache couldn't be made) the map isn't listed. */
    if (m->world[0] && (!package_ready(m->world, 0) || !package_ready((const char *)XBOX_PTR(donor), 0))) {
        fprintf(stderr, "[CMAP] custom map \"%s\" left out: no slimmed Level\\%s / Level\\%s in the asset cache\n",
                m->name, m->world, (const char *)XBOX_PTR(donor));
        return;
    }
    s_cm[s_ncm] = *m;
    snprintf(s_cm[s_ncm].path, sizeof s_cm[s_ncm].path, "%s", path);
    s_ncm++;
}

/* The modes a map's file can name; the place in this list = the bit in "modes" and the Gamemode row's value (game_modes.c, k_gm_row).
 * by: a line of before that mode which names that one means this one too (cmap_in_mode), -1 none. "jug" and not "juggernaut": the games
 * until 2026-12-28 looked for "gg" anywhere in the line. */
static const struct { const char *word; int gm, by; } k_cm_mode[] = {
    { "ctf", GM_MAP, -1 }, { "tdm", GM_TDM, -1 }, { "ffa", GM_FFA, -1 }, { "gg", GM_GG, -1 }, { "inf", GM_INF, 1 }, { "jug", GM_JUG, 2 },
    { "oneflag", GM_MAP, -1 }, { "tower", GM_MAP, -1 }, { "pads", GM_MAP, -1 }, { "threetowers", GM_MAP, -1 }, { "attack", GM_ATTACK, -1 },     /* the Map mode under Spamono's, The Ditch's rules: a hidden row (cm_rules_rows) */
};
static const struct { int row, level; const char *package; } k_cm_rules[] = {
    { CMAP_ONEFLAG, 0x51, "MPNoztromo" }, { CMAP_TOWER, 0x52, "MPDuel" }, { CMAP_PADS, 0x4D, "MPCable" }, { CMAP_THREE, 0x4F, "MPArtifact" },
};
#define CM_MODES       ((int)(sizeof k_cm_mode / sizeof k_cm_mode[0]))
#define CM_MODES_PLAIN 63               /* a map without a "modes" line: all that need nothing but spawns, flags and spots */

/* "ctf,tdm -inf" up to end: the bits, *no those with a minus. */
static int cm_mode_bits(const char *p, const char *end, int *no)
{
    int bits = 0, k;
    *no = 0;
    while (p < end) {
        size_t n;
        int minus;
        if (strchr(", \t\r\n", *p)) {
            p++;
            continue;
        }
        minus = *p == '-';
        p += minus;
        n = strcspn(p, ", \t\r\n");
        if (n > (size_t)(end - p))
            n = (size_t)(end - p);
        for (k = 0; k < CM_MODES; k++)
            if (n == strlen(k_cm_mode[k].word) && !_strnicmp(p, k_cm_mode[k].word, n)) {
                if (minus)
                    *no |= 1 << k;
                else
                    bits |= 1 << k;
            }
        p += n;
    }
    return bits;
}

/* A map file's header (mapname, author, about, picture, players, world, nosets, level) makes one custom map; with
 * "mode <name>" sections (one map, several modes) each section is one, its own level / players / about over the
 * header's, named "<map>: <mode>". */
static void cm_read(const char *path)
{
    CustomMap head, m, *cur = &head;
    char line[512];
    int n = 0, sections = 0;
    MapText f;
    if (s_ncm >= CM_MAX || !map_text_open(&f, path))
        return;
    memset(&head, 0, sizeof head);
    head.donor = -1;
    int cores = 0, goals = 0;
    head.modes = CM_MODES_PLAIN;
    head.r_lives = head.r_time = head.r_radar = -1;
    head.vehicles = 0xFFFFu;
    memset(head.cls, -1, sizeof head.cls);
    m = head;
    while (map_text_gets(line, sizeof line, &f) && n++ < 2000) {
        char kw[16], *rest;
        if (sscanf(line, "%15s", kw) != 1 || kw[0] == '#')
            continue;
        rest = line + strspn(line, " \t");
        rest += strlen(kw);
        rest += strspn(rest, " \t");
        cm_trim(rest);
        cores |= (strstr(line, "MP_TARGET_TYPE2_SHC") ? 1 : 0) | (strstr(line, "MP_TARGET_TYPE1_TED") ? 2 : 0);
        goals += !strcmp(kw, "goal") || (!strcmp(kw, "in") && strstr(line, " goal ") != NULL);
        if (!strcmp(kw, "mode")) {
            if (sections)
                cm_add(&m, path);
            sections++;
            m = head;
            snprintf(m.mode, sizeof m.mode, "%s", rest);
            snprintf(m.name, sizeof m.name, "%s: %s", head.name, rest);
            cur = &m;
        } else if (!strcmp(kw, "mapname") && cur == &head)
            snprintf(head.name, sizeof head.name, "%s", rest);
        else if (!strcmp(kw, "author"))
            snprintf(cur->author, sizeof cur->author, "%s", rest);
        else if (!strcmp(kw, "about"))
            snprintf(cur->about, sizeof cur->about, "%s", rest);
        else if (!strcmp(kw, "picture")) {      /* a PNG beside the map's text, or a folder of the game's / the asset cache */
            const size_t l = strlen(rest);
            char made[11];
            if (l > 4 && !_stricmp(rest + l - 4, ".png"))
                snprintf(cur->picture, sizeof cur->picture, "%s", map_picture_folder(path, rest, made) ? made : "");
            else
                snprintf(cur->picture, sizeof cur->picture, "%s", rest);
        }
        else if (!strcmp(kw, "world"))
            snprintf(cur->world, sizeof cur->world, "%s", rest);
        else if (!strcmp(kw, "players"))
            cur->players = atoi(rest);
        else if (!strcmp(kw, "modes")) {
            int no;
            cur->modes = cm_mode_bits(rest, rest + strlen(rest), &no);
            if (!cur->modes)
                cur->modes = CM_MODES_PLAIN;
        } else if (!strcmp(kw, "rules")) {      /* rules lives=<0-20> time=<1-99> radar=<0|1>, any of them */
            const char *q;
            if ((q = strstr(rest, "lives=")) != NULL)
                cur->r_lives = (int8_t)(atoi(q + 6) < 0 ? 0 : atoi(q + 6) > 20 ? 20 : atoi(q + 6));
            if ((q = strstr(rest, "time=")) != NULL && atoi(q + 5) > 0)
                cur->r_time = (int8_t)(atoi(q + 5) > 99 ? 99 : atoi(q + 5));
            if ((q = strstr(rest, "radar=")) != NULL)
                cur->r_radar = atoi(q + 6) != 0;
        } else if (!strcmp(kw, "basename")) {   /* basename shc|tediz 1..8 <text>: what the respawn pane calls it */
            char side[8] = "";
            int no = 0, at = 0;
            if (sscanf(rest, "%7s %d %n", side, &no, &at) >= 2 && at && no >= 1 && no <= 8)
                snprintf(cur->base_name[!strcmp(side, "tediz")][no - 1], sizeof cur->base_name[0][0], "%s", rest + at);
        } else if (!strcmp(kw, "vehicles")) {   /* vehicles rhog toad dragon tankus steed mule | none: what its terminals offer (no line: all but the mule) */
            int k;
            for (cur->vehicles = 0, k = 0; k < CM_VEHICLES; k++)
                if (strstr(rest, k_cm_vehicle[k].word))
                    cur->vehicles |= (uint16_t)(1u << k_cm_vehicle[k].type);
        } else if (!strcmp(kw, "classes")) {    /* classes demolisher=<n> ...: how many a side, 0 = none on this map */
            int k;
            for (k = 0; k < CM_CLASSES; k++) {
                const char *q = strstr(rest, k_cm_class[k].word);
                if (q)
                    cur->cls[k] = (int8_t)(atoi(q + strlen(k_cm_class[k].word)) < 0 ? 0 : atoi(q + strlen(k_cm_class[k].word)) > 16 ? 16 : atoi(q + strlen(k_cm_class[k].word)));
            }
        } else if (!strcmp(kw, "nosets"))
            cur->nosets = 1;
        else if (!strcmp(kw, "level"))
            cur->donor = (int)strtol(rest, NULL, 16);
    }
    map_text_close(&f);
    if (!goals) {                       /* Attack and Defend without a goal would never end */
        head.modes &= ~(1 << CMAP_ATTACK);
        m.modes &= ~(1 << CMAP_ATTACK);
    }
    if (cores != 3) {                   /* Three Towers with a core missing would be over in its first second */
        head.modes &= ~(1 << CMAP_THREE);
        m.modes &= ~(1 << CMAP_THREE);
    }
    if (sections)
        cm_add(&m, path);
    else
        cm_add(&head, path);
}

static int cm_cmp(const void *a, const void *b)
{
    return _stricmp(((const CustomMap *)a)->name, ((const CustomMap *)b)->name);
}

/* Each map that offers One Flag or Tower Hold gets a hidden row for it: the same file under that original's level. Off when that package has
 * no slimmed copy, and on Fortress Deux's own world (its package's copy is the one for the rules, without the world). */
static void cm_rules_rows(void)
{
    int i, k;
    s_ncm_shown = s_ncm;
    for (i = 0; i < s_ncm_shown; i++) {
        s_cm[i].rules = 0;
        s_cm[i].base = i;
        for (k = 0; k < 4; k++) {
            const int whole = !_stricmp(s_cm[i].world, k_cm_rules[k].package);  /* its own world: the package as it is */
            if (!(s_cm[i].modes >> k_cm_rules[k].row & 1))
                continue;
            if (!s_cm[i].world[0] || !_stricmp(s_cm[i].world, "MPFortress") || s_ncm >= CM_ALL || (!whole && (!package_ready(k_cm_rules[k].package, 1) || !package_ready(s_cm[i].world, k_cm_rules[k].row)))) {
                fprintf(stderr, "[CMAP] custom map \"%s\": no %s here\n", s_cm[i].name, k_cm_mode[k_cm_rules[k].row].word);
                s_cm[i].modes &= ~(1 << k_cm_rules[k].row);
                continue;
            }
            s_cm[s_ncm] = s_cm[i];
            s_cm[s_ncm].donor = k_cm_rules[k].level;
            s_cm[s_ncm].rules = k_cm_rules[k].row;
            s_cm[s_ncm].base = i;
            s_ncm++;
        }
    }
}

/* The custom maps, read again each time the map list opens (a new file shows without a restart). */
static void cm_scan(void)
{
    const char *p;
    int i;
    s_ncm = 0;
    map_files_scan();
    for (i = 0; (p = map_files_path(i)) != NULL; i++)
        cm_read(p);
    if (s_ncm > 1)
        qsort(s_cm, (size_t)s_ncm, sizeof s_cm[0], cm_cmp);
    cm_rules_rows();
    if (s_cm_cur >= s_ncm_shown)
        s_cm_cur = 0;
    if (!s_ncm)
        s_cm_on = 0;
    fprintf(stderr, "[CMAP] custom maps: %d found\n", s_ncm);
}

/* The map list's own move sound (mp_map_list_run 0x0023FC1C: sound 0xAD2 through 0x00022D90). */
extern void sub_00022D90(void);
static void cm_tick(void)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, esp = g_esp, ui = MEM32(0x00847024u);
    uint32_t a;
    if (!va_ok(ui) || !va_ok(MEM32(ui + 0x44u)) || !va_ok(MEM32(MEM32(ui + 0x44u) + 0xCu)))
        return;
    a = MEM32(MEM32(MEM32(ui + 0x44u) + 0xCu) + 4u);
    g_esp -= 4; MEM32(g_esp) = 0;       /* the game's pushes, last argument first */
    g_esp -= 4; MEM32(g_esp) = 0;
    g_esp -= 4; MEM32(g_esp) = a;
    g_esp -= 4; MEM32(g_esp) = 0xFFFFFFFFu;
    g_esp -= 4; MEM32(g_esp) = 0;
    g_esp -= 4; MEM32(g_esp) = 0;
    g_esp -= 4; MEM32(g_esp) = 4;
    g_esp -= 4; MEM32(g_esp) = MEM32(ui + 0x40u);
    g_esp -= 4; MEM32(g_esp) = 0;       /* return address */
    g_ecx = 0xAD2u;
    g_eax = 0xFFFFFFFFu;
    g_edx = 0xFFFFFFFFu;
    sub_00022D90();
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_esp = esp;
}

int cmap_mode_row(const char *word)
{
    int k;
    for (k = 0; k < CM_MODES; k++)
        if (!_stricmp(word, k_cm_mode[k].word))
            return k;
    return -1;
}

int cmap_mode_by_word(const char *word)
{
    int k;
    for (k = 0; k < CM_MODES; k++)
        if (!_stricmp(word, k_cm_mode[k].word))
            return k_cm_mode[k].gm;
    return -1;
}

const char *cmap_mode_word(int gm)
{
    int k;
    const int m = MEM8(CM_INDEX) - (int)CM_ROW0;
    if (gm == GM_MAP && m >= 0 && m < s_cm_rows && s_cm[m].rules)      /* One Flag to Three Towers: the Map mode under other rules */
        return k_cm_mode[s_cm[m].rules].word;
    for (k = 0; k < CM_MODES; k++)
        if (k_cm_mode[k].gm == gm)
            return k_cm_mode[k].word;
    return "ctf";
}

/* ---- our rows in the map table ---- */

#define CM_NAME_MAX   57                /* a longer plate text overruns the game's marquee buffer on its stack */
#define CM_STR_BYTES  0xC0u             /* a map's strings: +0 its name (wide), +0x80 its picture's folder */
#define CM_STR(m)     (s_cm_mem + CM_REC * CM_ALL + CM_STR_BYTES * (uint32_t)(m))

/* A map's id: the same for the same text (the map's and its routes' lines, without comments and line ends, so a
 * Windows and a Linux build agree). The top 4 bits set: no id of the game's has them (0x0029CDD0's hash). The host's
 * player list carries only the high half. */
static uint32_t cm_hash_file(uint32_t h, const char *path, int routes)
{
    char line[CUT_LINE_MAX], kw[16], f[200];     /* (a ground's line is long: all of it counts, or two versions of a map look the same online) */
    MapText t;
    if (!map_text_open(&t, path))
        return h;
    while (map_text_gets(line, sizeof line, &t)) {
        const char *c;
        cm_trim(line);
        if (!line[0] || line[0] == '#')
            continue;
        for (c = line; *c; c++)
            h = (h ^ (unsigned char)*c) * 0x01000193u;
        h = (h ^ 10u) * 0x01000193u;
        if (routes && sscanf(line, "%15s %199s", kw, f) == 2 && !strcmp(kw, "navroute")) {
            char p[MAP_PATH_CAP + 200];
            const char *a = strrchr(path, '/'), *b = strrchr(path, '\\'), *cutp = b > a ? b : a;
            snprintf(p, sizeof p, "%.*s/%s", (int)(cutp ? cutp - path : 0), path, f);
            h = cm_hash_file(h, p, 0);
        }
    }
    map_text_close(&t);
    return h;
}

static uint32_t cm_id(const CustomMap *m)
{
    const char *c;
    uint32_t h = cm_hash_file(0x811C9DC5u, m->path, 1);
    for (c = m->name; *c; c++)
        h = (h ^ (unsigned char)*c) * 0x01000193u;
    for (c = m->rules ? k_cm_mode[m->rules].word : ""; *c; c++)
        h = (h ^ (unsigned char)*c) * 0x01000193u;
    return 0xC0000000u | (((h >> 4) ^ h) & 0x0FFFFFFFu);
}

static uint32_t cm_row(int m)
{
    return MAP_TABLE + 0x28u * (CM_ROW0 + (uint32_t)m);
}

static void cm_rows_build(void)
{
    int m, k, i;
    s_cm_rows = 0;
    if (MEM32(CM_COUNT) != CM_ROW0 || !s_ncm)
        return;                         /* (not registered yet) */
    if (!s_cm_mem && !(s_cm_mem = xbox_ContiguousAlloc((CM_REC + CM_STR_BYTES) * CM_ALL, 4096)))
        return;
    for (m = 0; m < s_ncm; m++) {
        const uint32_t row = cm_row(m), from = MAP_TABLE + 0x28u * (uint32_t)(s_cm[m].donor - 0x4B);
        /* under other rules: still the record of the map's own rules, which says the era (+4: the WWII classes, weapons and packages) */
        const uint32_t own = MEM32(from + 8u), drec = s_cm[m].rules ? MEM32(MAP_TABLE + 0x28u * (uint32_t)(s_cm[s_cm[m].base].donor - 0x4B) + 8u) : own, rec = s_cm_mem + CM_REC * (uint32_t)m, str = CM_STR(m);
        uint32_t id = cm_id(&s_cm[m]);
        if (!va_ok(drec))
            break;
        for (k = 0; k < m; k++)         /* two maps with the same high half: the joiner couldn't tell them apart */
            if (MEM32(cm_row(k) + 4u) >> 16 == id >> 16) {
                fprintf(stderr, "[CMAP] custom maps \"%s\" and \"%s\" have the same id: the second gets another\n",
                        s_cm[k].name, s_cm[m].name);
                id += 0x10000u;
                k = -1;
            }
        memcpy((void *)XBOX_PTR(rec), (const void *)XBOX_PTR(drec), CM_REC);
        for (i = 0; i < CM_CLASSES; i++)        /* the game's own class limits stand in the record: 255 = any, 0 = the class isn't loaded */
            if (s_cm[m].cls[i] >= 0)
                MEM8(rec + k_cm_class[i].rec) = (uint8_t)s_cm[m].cls[i];
        if (s_cm[m].rules)              /* but the kind of map, which says what a win counts */
            memcpy((void *)XBOX_PTR(rec + 0x38u), (const void *)XBOX_PTR(own + 0x38u), 3);
        for (i = 0; i < CM_NAME_MAX && s_cm[m].name[i]; i++)
            MEM16(str + 2u * (uint32_t)i) = (unsigned char)s_cm[m].name[i];
        MEM16(str + 2u * (uint32_t)i) = 0;
        for (i = 0; i < 39 && s_cm[m].picture[i]; i++)
            MEM8(str + 0x80u + (uint32_t)i) = (uint8_t)s_cm[m].picture[i];
        MEM8(str + 0x80u + (uint32_t)i) = 0;
        MEM32(rec + 0x58u) = str;       /* the name (the picture's title, the roster, Level Details) */
        MEM32(rec + 0x6Cu) = str;       /* ... the Join page's */
        if (s_cm[m].world[0]) {         /* the donor's movies show its own place: */
            const uint32_t ditch = MEM32(MAP_TABLE + 8u + 0x28u * 7u);
            MEM32(rec + 0x18u) = 0;     /* no start movie (the game skips a 0 there), no briefing (cmap_no_brief), */
            for (i = 0x1C; i <= 0x28 && va_ok(ditch); i += 4)   /* and at the end The Ditch's: the winner's flag */
                MEM32(rec + (uint32_t)i) = MEM32(ditch + (uint32_t)i);
        }
        if (s_cm[m].players >= 2 && s_cm[m].players <= 16)
            MEM8(rec + 0x11u) = (uint8_t)s_cm[m].players;
        memcpy((void *)XBOX_PTR(row), (const void *)XBOX_PTR(from), 0x28);
        MEM32(row + 4u) = id;
        MEM32(row + 8u) = rec;
        s_cm_rows = m + 1;
    }
    for (m = 0; m < s_cm_rows; m++)
        fprintf(stderr, "[CMAP] custom map %d: \"%s\", id %08X, rules: level 0x%02X, %u players\n", (int)CM_ROW0 + m,
                s_cm[m].name, MEM32(cm_row(m) + 4u), s_cm[m].donor, MEM8(MEM32(cm_row(m) + 8u) + 0x11u));
}

/* The custom map a map index means, -1 none. */
static int cm_of_index(int index)
{
    return index >= (int)CM_ROW0 && index < (int)CM_ROW0 + s_cm_rows ? index - (int)CM_ROW0 : -1;
}

/* The row of map m (one that is shown) under those rules, itself when it has none. */
static int cm_sibling(int m, int rules)
{
    int k;
    for (k = s_ncm_shown; rules && k < s_cm_rows; k++)
        if (s_cm[k].base == m && s_cm[k].rules == rules)
            return k;
    return m;
}

int cmap_rules_here(int map)            /* does that map (its row) have the rules wanted? */
{
    const int m = map - CM_ROW0;
    return !s_rules_want || (m >= 0 && m < s_cm_rows && (s_cm[m].rules == s_rules_want || cm_sibling(m, s_rules_want) != m));
}

void cmap_rules_want(int v)
{
    s_rules_want = v >= CMAP_ONEFLAG && v <= CMAP_THREE ? v : 0;
}

int cmap_rules_wanted(void)
{
    return s_rules_want;
}

/* Host or alone: the map index on the row that fits the pick. The player list goes out again with it (both bytes), so the joiners of a lobby
 * follow. */
void cmap_rules_sync(void)
{
    const int m = cm_of_index((int8_t)MEM8(CM_INDEX));
    int w;
    if (m < 0 || gm_joiner())
        return;
    w = cm_sibling(s_cm[m].base, gm_mode_picked() == GM_MAP ? s_rules_want : 0);
    if (w == m)
        return;
    MEM8(CM_INDEX) = (uint8_t)(CM_ROW0 + (uint32_t)w);
    MEM8(0x00862E58u) = MEM8(0x00862E59u) = 1;
    fprintf(stderr, "[CMAP] \"%s\": the rules of level 0x%02X\n", s_cm[w].name, s_cm[w].donor);
}

/* A map index as the game's own eight know it: a custom map's donor (mp_shared_config.c: its settings and bots). */
int cmap_map_donor(int index)
{
    const int m = cm_of_index(index);
    return m >= 0 ? s_cm[m].donor - 0x4B : index;
}

/* The most players of the custom map an index means. In the map list the game hovers the donor (cmap_maplist_before), and Dumbots'
 * setup is loaded by that: a donor's index means the custom map hovered or picked on it. 0 = an original map. */
int cmap_map_players(int index)
{
    int m = cm_of_index(index), n;
    if (m < 0) {
        m = s_cm_in_list ? s_cm_on ? s_cm_cur : -1 : cm_of_index((int8_t)MEM8(CM_INDEX));
        if (m < 0 || m >= s_cm_rows || s_cm[m].donor - 0x4B != index)
            return 0;
    }
    n = s_cm[m].players;
    return n >= 2 && n <= 16 ? n : 0;
}

/* A custom map's name by its index (the Servers page), NULL = not one. */
const char *cmap_map_name(int index)
{
    const int m = cm_of_index(index);
    return m >= 0 ? s_cm[m].name : NULL;
}

/* The modes a map index offers (a bit a value of the Gamemode row): all of them on an original map. */
int cmap_modes(int index)
{
    const int m = cm_of_index(index);
    return m >= 0 ? s_cm[m].modes : (1 << gm_rows()) - 1;
}

static int m_rows_top(int index) { return cm_of_index(index) >= 0 ? CM_MODES - 1 : gm_rows() - 1; }

int cmap_mode_top(int index)
{
    const int modes = cmap_modes(index);
    int k = m_rows_top(index);
    while (k > 0 && !(modes >> k & 1))
        k--;
    return k;
}

/* Mode v (the Gamemode row's values: 0 Map ... 3 Gun Game, then the later ones) as that map can play it: itself, else the next
 * one offered in the direction dir. The game's own maps play them all. v and the answer are the row's values, not
 * GM_* (Juggernaut is 5 here and GM_JUG 7). */
int cmap_mode_fit(int index, int v, int dir)
{
    const int modes = cmap_modes(index);
    int k;
    if (cm_of_index(index) < 0)             /* an original map: none of the modes only custom maps have */
        return v < gm_rows() ? v : v == CMAP_ATTACK ? 1 : 0;
    v = v < 0 ? 0 : v >= CM_MODES ? CM_MODES - 1 : v;
    for (k = v; k >= 0 && k < CM_MODES; k += dir < 0 ? -1 : 1)
        if (modes >> k & 1)
            return k;
    for (k = v; k >= 0 && k < CM_MODES; k += dir < 0 ? 1 : -1)
        if (modes >> k & 1)
            return k;
    return 0;
}

/* ── Class limits ("classes demolisher=1 longranger=0"), a number a side ─────────────────────────────────────────────────────
 * The map's record holds the game's own limits, which the lobby and the pause's class list follow for people. The bots' classes are fitted
 * here, before mp_match_setup reads them; a person who takes a bot's place in a full class makes it change at its next death
 * (net_bots_classes_frame). The Grunt has no limit: there is always a class. */
#define MP_CLASS_COUNT 0x00777EC4u
#define MP_CLASS(i)    (0x00777ED0u + 0x40u * (uint32_t)(i))      /* +8 the side (Tediz), +0x14 the kind, +0x18 the era */

static int cm_has_classes(int m)
{
    int i;
    for (i = 0; i < CM_CLASSES; i++)
        if (s_cm[m].cls[i] >= 0)
            return 1;
    return 0;
}

/* How many of that kind of class (the class table's +0x14) a side may have in this match, 16 = any number. */
static int cm_class_limit(int m, uint32_t kind)
{
    int i;
    for (i = 0; i < CM_CLASSES; i++)
        if (k_cm_class[i].kind == kind && s_cm[m].cls[i] >= 0)
            return s_cm[m].cls[i] && !gm_teams_next() ? 16 : s_cm[m].cls[i];
    return 16;
}

int cmap_class_limit(uint32_t kind)
{
    const int m = cm_of_index((int8_t)MEM8(CM_INDEX));
    return m < 0 ? 16 : cm_class_limit(m, kind);
}

static void cm_classes_fit(int m)
{
    int n[2][8] = { { 0 } }, i, s, pass;
    const uint32_t ncls = MEM32(MP_CLASS_COUNT) < 64u ? MEM32(MP_CLASS_COUNT) : 64u;
    for (i = 0; MEM32(0x00863D04u) != 1u && i < 16; i++) {      /* the other machines' players have no slots yet at the host's start */
        const uint32_t e = 0x00864EC8u + 0xA50u * (uint32_t)i;
        for (s = 0; s < 2; s++)
            if (MEM8(e + 0x758u) >> s & 1u && MEM8(e + 0x76Cu + (uint32_t)s) < ncls)
                n[MEM32(e + 4u + 4u * (uint32_t)s) & 1u][MEM32(MP_CLASS(MEM8(e + 0x76Cu + (uint32_t)s)) + 0x14u) & 7u]++;
    }
    for (pass = 0; pass < 2; pass++)            /* people first, then the bots */
        for (i = 0; i < 16; i++) {
            const uint8_t who = MEM8(0x00849894u + (uint32_t)i), c = MEM8(0x007761F4u + (uint32_t)i);
            const uint32_t side = MEM32(0x007761A0u + 4u * (uint32_t)i) & 1u;
            uint32_t k, kind, grunt = c, best = ncls;
            if (who == 0xFFu || who == 0xF6u || (who == 0xFDu) != pass || c >= ncls)
                continue;
            kind = MEM32(MP_CLASS(c) + 0x14u) & 7u;
            if (pass ? n[side][kind] >= cm_class_limit(m, kind) : !cm_class_limit(m, kind)) {
                for (k = 0; k < ncls; k++) {
                    const uint32_t t = MP_CLASS(k), kk = MEM32(t + 0x14u) & 7u;
                    if (MEM32(t + 0x18u) != MEM32(MP_CLASS(c) + 0x18u) || (MEM32(t + 8u) != 0) != (MEM32(MP_CLASS(c) + 8u) != 0))
                        continue;
                    if (kk == 2u)
                        grunt = k;
                    if (pass && n[side][kk] < cm_class_limit(m, kk) && (best == ncls || n[side][kk] < n[side][MEM32(MP_CLASS(best) + 0x14u) & 7u]))
                        best = k;
                }
                k = best < ncls ? best : grunt;
                fprintf(stderr, "[CMAP] class limits: slot %d (%s) gets class %u instead of %u\n", i, side ? "Tediz" : "SHC", k, c);
                MEM8(0x007761F4u + (uint32_t)i) = (uint8_t)k;
                kind = MEM32(MP_CLASS(k) + 0x14u) & 7u;
            }
            n[side][kind]++;
        }
}

static uint16_t vehicle_bits(const char *words)         /* up to the line's end, or " place " */
{
    char t[96];
    const char *end = strstr(words, " place ");
    uint16_t r = 0;
    int k;
    snprintf(t, sizeof t, "%.*s", (int)(end ? end - words : (ptrdiff_t)strcspn(words, "\r\n")), words);
    for (k = 0; k < CM_VEHICLES; k++)
        if (strstr(t, k_cm_vehicle[k].word))
            r |= (uint16_t)(1u << k_cm_vehicle[k].type);
    return r;
}

/* The map's line of the terminal that stands there, NULL = none. */
static const LocAdd *terminal_line(float x, float z)
{
    int i;
    for (i = 0; i < s_nlocs; i++)
        if (!strncmp(s_locs[i].name, "MP_TERMINAL_VEHICLE_DISPLAY", 27) && fabsf(s_locs[i].p[0] - x) < 30.0f && fabsf(s_locs[i].p[2] - z) < 30.0f)
            return &s_locs[i];
    return NULL;
}

/* The Mule 52 (the user 2026-12-29: "we are missing the Mule 52 completely"). Every custom map plays by the old war's rules, and the original has the Mule in
 * the future only. The old war's code for it is whole (character type 0x12F beside the future's 0xEC, vehicle kind 6, its row in the menu), but it was never
 * finished: no model on the disc, no record to make it from, and a class's list leaves it out (0x0032DAE0). A map whose terminals tick it gets the three: the
 * future's model (its package comes in by itself with the first order), a record made by the game's own code from a place with the right name (hidden, as its
 * five others: cmap_object_name), and the list as in the future (cmap_mule, sub_0032DAE0). What the model takes from the future's own package and from the
 * Steed's: src/caff_cache.c s_builtin3. */
#define MULE_TYPE  5
#define MULE_NAME  "MP_VEHICLE_DROPSHIP_001"
static int s_mule;                      /* this map's terminals have it, under the old war's rules */

static void mule_prepare(void)          /* the map's text is read, its places not yet added to the level's */
{
    const uint32_t rec = MEM32(0x006BD92Cu);
    int i, want = 0;
    s_mule = 0;
    if (s_cm_armed < 0 || !va_ok(rec) || MEM32(rec + 4u) == 1u)     /* (the future has it by itself) */
        return;
    for (i = 0; i < s_nlocs; i++)
        if (!strncmp(s_locs[i].name, "MP_TERMINAL_VEHICLE_DISPLAY", 27)) {
            const uint16_t may = s_locs[i].offers != 0xFFFFu ? s_locs[i].offers : s_cm[s_cm_armed].vehicles;
            want |= may != 0xFFFFu && (may >> MULE_TYPE & 1u);
        }
    if (!want || s_nlocs >= LOC_ADD_MAX)
        return;
    memset(&s_locs[s_nlocs], 0, sizeof s_locs[0]);
    snprintf(s_locs[s_nlocs].name, sizeof s_locs[0].name, "%s", MULE_NAME);
    s_locs[s_nlocs++].offers = 0xFFFFu;
    MEM32(0x006A58F0u + 4u * 0x12Fu) = 0x005EF79Cu;     /* the names of the old war's models -> the future's: MultiVehicles\DropshipFuture, */
    MEM32(0x006A58F0u + 4u * 0x130u) = 0x005EF688u;     /* MultiVehiclesLOD\, */
    MEM32(0x006A58F0u + 4u * 0x131u) = 0x005EF564u;     /* MultiVehiclesLOD2\ (no original map makes one of the old war's: they can stay) */
    s_mule = 1;
    fprintf(stderr, "[CMAP] the Mule 52 is on this map\n");
}

int cmap_mule(void)
{
    return s_mule && s_cm_armed >= 0 && cmap_armed();
}

void cmap_object_name(uint32_t name, uint32_t rec)
{
    if (cmap_mule() && va_ok(name) && va_ok(rec) && !strncmp((const char *)XBOX_PTR(name), MULE_NAME, sizeof MULE_NAME - 1))
        MEM8(rec + 0xAu) = 1;           /* to make them from, not one that stands there */
}

/* The vehicles a map's terminals offer: the terminal's own list of what it may (block +0xA00, a byte a type), made when it first runs; and where they come
 * up: the block's +0xC x y z, +0x18 the heading. The game takes the nearest place of all terminals' for it, once (0x003BFEF0). */
static void terminals_frame(void)
{
    const uint32_t base = MEM32(0x0084A5F8u);
    uint32_t i, k;
    if (s_cm_armed < 0 || !va_ok(base) || !cmap_armed())
        return;
    for (i = 16; i < 0x80u; i++) {
        const uint32_t c = base + 0x6D0u * i, b = MEM32(c + 0x570u);
        if (MEM32(c + 0x64u) != 0x36u || MEM8(c + 0xA0u) != 7 || !va_ok(b) || MEM32(b + 8u) != 2u)
            continue;
        {
            const LocAdd *l = terminal_line(MEMF(c + 0x78u), MEMF(c + 0x80u));
            const uint16_t may = l && l->offers != 0xFFFFu ? l->offers : s_cm[s_cm_armed].vehicles;
            for (k = 0; may != 0xFFFFu && k < 11u; k++)
                MEM8(b + 0xA00u + k) = (uint8_t)(may >> k & 1u);
            if (may == 0xFFFFu && s_mule)       /* a terminal without a choice of its own beside one with the Mule */
                MEM8(b + 0xA00u + MULE_TYPE) = 0;
            for (k = 0; l && l->has_place && MEM8(b + 4u) && k < 4u; k++)
                MEMF(b + 0xCu + 4u * k) = l->place[k];
        }
    }
}

static void wide_put(uint32_t at, const char *t, int max)      /* UTF-8 (our words, a map's own) as the game's wide text */
{
    const char *p = t;
    int i;
    for (i = 0; i + 1 < max && *p; i++) {
        uint32_t c = (unsigned char)*p++;
        int more = c >= 0xF0u ? 3 : c >= 0xE0u ? 2 : c >= 0xC0u ? 1 : 0;
        for (c &= more == 3 ? 0x07u : more == 2 ? 0x0Fu : more ? 0x1Fu : 0x7Fu; more && (*p & 0xC0) == 0x80; more--)
            c = c << 6 | ((unsigned char)*p++ & 0x3Fu);
        MEM16(at + 2u * (uint32_t)i) = (uint16_t)(c > 0xFFFFu ? '?' : c);
    }
    MEM16(at + 2u * (uint32_t)i) = 0;
}

/* What the map list's panel says of a map: who made it, how many can play, its description, broken into lines. */
#define INFO_LINES 11
#define INFO_WIDE  21                   /* letters a line, about what the panel holds */
int cmap_info_lines(int index, uint32_t *text, int max)
{
    static uint32_t page;
    const int m = cm_of_index(index);
    const char *p;
    char l[160];
    int n = 0, least, most;
    if (m < 0 || (!s_cm[m].author[0] && !s_cm[m].about[0]))
        return 0;
    if (!page && !(page = xbox_ContiguousAlloc(4096, 4096)))
        return 0;
    if (max > INFO_LINES)
        max = INFO_LINES;
#define INFO_PUT(s) (wide_put(page + 0x100u * (uint32_t)n, s, 0x80), text[n] = page + 0x100u * (uint32_t)n, n++)
    if (s_cm[m].author[0]) {
        snprintf(l, sizeof l, gm_tr(N_("By %s")), s_cm[m].author);
        INFO_PUT(l);
    }
    least = MEM8(MEM32(cm_row(m) + 8u) + 0x10u);
    most = MEM8(MEM32(cm_row(m) + 8u) + 0x11u);
    snprintf(l, sizeof l, gm_tr(N_("%d to %d players")), least < 2 ? 2 : least, most);
    INFO_PUT(l);
    for (p = s_cm[m].about; *p && n < max;) {   /* at the spaces; what doesn't fit is cut */
        size_t i, cut = 0;
        int letters = 0;
        while (*p == ' ')
            p++;
        for (i = 0; p[i] && letters < INFO_WIDE; i++) {
            if (p[i] == ' ')
                cut = i;
            letters += (p[i] & 0xC0) != 0x80;
        }
        if (!p[i])
            cut = i;
        else if (!cut)
            while ((p[cut = i] & 0xC0) == 0x80)
                i--;
        snprintf(l, sizeof l, "%.*s%s", (int)(cut < 140u ? cut : 140u), p, p[cut] && n == max - 1 ? "..." : "");
        INFO_PUT(l);
        p += cut;
    }
#undef INFO_PUT
    return n;
}

/* The respawn pane's words for a team's bases: groups FORTBASESHC / FORTBASET (Fortress Deux's own names) and BASE2SHC ... BASE8T (bases_names). */
uint32_t cmap_base_text(const char *key)
{
    static uint32_t str;
    static const char *const side[2] = { "SHC", "T" };
    const char *p = key;
    int s, b;
    if (s_cm_armed < 0 || s_cm_armed >= s_ncm || !p)
        return 0;
    for (s = 0; s < 2; s++)
        for (b = 0; b < 8; b++) {
            char t[32], word[16];
            size_t n;
            uint32_t at;
            if (b)
                snprintf(word, sizeof word, "BASE%d%s", b + 1, side[s]);
            else
                snprintf(word, sizeof word, "FORTBASE%s", side[s]);
            n = strlen(word);
            if (_strnicmp(p, word, n) || (p[n] && p[n] != '_'))
                continue;
            if (!str && !(str = xbox_ContiguousAlloc(4096, 4096)))
                return 0;
            if (s_cm[s_cm_armed].base_name[s][b][0])
                snprintf(t, sizeof t, "%s", s_cm[s_cm_armed].base_name[s][b]);
            else
                snprintf(t, sizeof t, gm_tr(N_("Base %d")), b + 1);
            at = str + 0x80u * (uint32_t)(8 * s + b);
            wide_put(at, t, 32);
            return at;
        }
    return 0;
}

/* A map's own match settings, in the game's block 0x00862C84 (26 bytes) while the match is set up: lives on +7, their number +0x12, minutes
 * +0x11, radar +3. The host's own come back before the block is copied into his profile (mp_match_start) and in the menus. A Test's minutes
 * are the editor's. */
static uint8_t s_rule_was[26];
static int s_rule_on;

void cmap_settings_back(void)
{
    if (s_rule_on)
        memcpy((void *)XBOX_PTR(0x00862C84u), s_rule_was, sizeof s_rule_was);
    s_rule_on = 0;
}

void cmap_settings_on(int test)
{
    const int m = cm_of_index((int8_t)MEM8(CM_INDEX));
    cmap_settings_back();
    if (m >= 0 && cm_has_classes(m))
        cm_classes_fit(m);
    if (m < 0 || (s_cm[m].r_lives < 0 && s_cm[m].r_time < 0 && s_cm[m].r_radar < 0 && !cm_has_classes(m)))
        return;
    memcpy(s_rule_was, (const void *)XBOX_PTR(0x00862C84u), sizeof s_rule_was);
    s_rule_on = 1;
    if (cm_has_classes(m))
        MEM8(0x00862C89u) = 0;          /* the game's own Class Limit is off beside the map's */
    if (s_cm[m].r_radar >= 0)
        MEM8(0x00862C87u) = (uint8_t)s_cm[m].r_radar;
    if (!test && s_cm[m].r_time > 0)
        MEM8(0x00862C95u) = (uint8_t)s_cm[m].r_time;
    if (s_cm[m].r_lives >= 0 && !gm_no_lives_next(-1)) {
        MEM8(0x00862C8Bu) = s_cm[m].r_lives > 0;
        MEM8(0x00862C96u) = (uint8_t)s_cm[m].r_lives;
    }
    fprintf(stderr, "[CMAP] the map's own settings: lives %d, time %d, radar %d (-1 = the host's)\n", s_cm[m].r_lives, test ? -1 : s_cm[m].r_time, s_cm[m].r_radar);
}

/* For the console's playmap (recomp_manual.c, on the game thread): the files looked for again, then the index of the map
 * with this name or from this file, -1 = none. */
int cmap_find_again(const char *name)
{
    int m;
    cm_scan();
    cm_rows_build();
    for (m = 0; m < s_cm_rows && m < s_ncm_shown; m++)
        if (!_stricmp(s_cm[m].name, name))
            return (int)CM_ROW0 + m;
    for (m = 0; m < s_cm_rows && m < s_ncm_shown; m++)
        if (strstr(s_cm[m].path, name))
            return (int)CM_ROW0 + m;
    return -1;
}

int cmap_no_brief(void)
{
    const int m = cm_of_index((int8_t)MEM8(CM_INDEX));
    return m >= 0 && s_cm[m].world[0];
}

/* 1 = a custom map of this copy has this id (net_xnet.c's check of a search answer). */
int cmap_map_known(uint32_t id)
{
    int m;
    for (m = 0; m < s_cm_rows; m++)
        if (MEM32(cm_row(m) + 4u) == id)
            return 1;
    return 0;
}

/* Round the game's two lookups of an id a host sent (0x00234CC0: its player list; 0x00288C20: its search answer). */
void cmap_lookup_begin(void)
{
    if (s_cm_rows && MEM32(CM_COUNT) == CM_ROW0)
        MEM32(CM_COUNT) = CM_ROW0 + (uint32_t)s_cm_rows;
}

void cmap_lookup_end(void)
{
    if (s_cm_rows && MEM32(CM_COUNT) == CM_ROW0 + (uint32_t)s_cm_rows)
        MEM32(CM_COUNT) = CM_ROW0;
}

/* The front end's every frame, before its menus run (recomp_manual.c, sub_00235450): the rows are there before a
 * joiner's first player list. */
void cmap_menus_frame(void)
{
    if (!s_cm_rows && MEM32(0x007FA1F8u) == 0x46u && MEM32(CM_COUNT) == CM_ROW0) {
        static DWORD last;
        const DWORD now = GetTickCount();
        if (last && now - last < 2000u)
            return;                     /* none to list (the asset cache): not every frame */
        last = now;
        cm_scan();
        cm_rows_build();
    }
}

/* ---- the map list (mp_map_list_run 0x0023FAD0's wrapper) ---- */

void cmap_maplist_before(void)
{
    const DWORD now = GetTickCount();
    uint32_t bits;
    s_cm_in_list = 1;
    if (now - s_cm_seen > 500u) {       /* the list (re)opened: on the map picked last */
        const int m = cm_of_index((int8_t)MEM8(CM_INDEX));
        cm_scan();
        cm_rows_build();
        s_cm_on = m >= 0 && m < s_cm_rows;
        if (s_cm_on) {
            s_cm_cur = s_cm[m].base;
            s_cm_vanilla_cur = s_cm[s_cm_cur].donor - 0x4B;
        }
    }
    s_cm_seen = now;
    s_cm_was_picked = MEM8(CM_PICKED) != 0;
    if (!s_cm_rows)
        s_cm_on = 0;
    if (s_cm_was_picked || !s_cm_rows)
        return;
    bits = MEM32(CM_BITS);
    if (!s_cm_on) {
        if (bits & 8u) {                /* right: the custom maps */
            s_cm_on = 1;
            s_cm_vanilla_cur = (int8_t)MEM8(CM_CURSOR);
            MEM32(CM_BITS) = bits & ~8u;
            cm_tick();
            fprintf(stderr, "[CMAP] map list: custom maps (%d)\n", s_ncm_shown);
        }
    } else if (bits & 4u) {             /* left: back to the original maps */
        s_cm_on = 0;
        MEM32(CM_BITS) = bits & ~4u;
        if (s_cm_vanilla_cur >= 0)
            MEM8(CM_CURSOR) = (uint8_t)s_cm_vanilla_cur;
        cm_tick();
        fprintf(stderr, "[CMAP] map list: the original maps\n");
    } else {
        if ((bits & 1u) && s_cm_cur > 0) {
            s_cm_cur--;
            cm_tick();
        }
        if ((bits & 2u) && s_cm_cur < s_ncm_shown - 1) {
            s_cm_cur++;
            cm_tick();
        }
        MEM32(CM_BITS) = bits & ~3u;
    }
    if (s_cm_on) {
        MEM8(CM_CURSOR) = (uint8_t)(s_cm[s_cm_cur].donor - 0x4B);   /* the game hovers the donor */
        MEM8(CM_INDEX) = MEM8(CM_CURSOR);
    }
}

/* ... and after it: the map the lobby, the match and the side panels go by is our row (hovered or picked). */
void cmap_maplist_after(void)
{
    s_cm_in_list = 0;
    if (!s_cm_on || !s_cm_rows)
        return;
    MEM8(CM_INDEX) = (uint8_t)(CM_ROW0 + (uint32_t)cm_sibling(s_cm_cur, gm_mode_picked() == GM_MAP ? s_rules_want : 0));
    if (!s_cm_was_picked && MEM8(CM_PICKED))
        fprintf(stderr, "[CMAP] map list: custom map \"%s\" picked (%s; rules: level 0x%02X)\n", s_cm[s_cm_cur].name,
                s_cm[s_cm_cur].path, s_cm[s_cm_cur].donor);
}

/* 0x0020C570's wrapper (the list's rows), called from mp_map_list_run: our names instead of the original maps'. */
void cmap_maplist_rows(void)
{
    uint32_t d;
    int i, first;
    if (s_cm_in_list && MEM32(g_esp) == CM_LIST_RET)
        map_list_run(g_eax, s_cm_on, s_cm_rows > 0);            /* its heading and the slide (map_list.c) */
    if (!s_cm_in_list || !s_cm_on || !s_cm_rows || MEM32(g_esp) != CM_LIST_RET)
        return;
    d = MEM32(g_esp + 4u);
    if (!va_ok(d))
        return;
    first = s_cm_cur >= (int)CM_ROW0 ? s_cm_cur - (int)CM_ROW0 + 1 : 0;     /* (the game's list on its stack has room */
    for (i = 0; i + first < s_ncm_shown && i < (int)CM_ROW0; i++) {           /* for eight: the eight round the cursor) */
        const uint32_t row = d + (uint32_t)i * CM_DESC;
        const char *s = s_cm[i + first].name;
        uint32_t k;
        for (k = 0; k < 0x40u; k++)
            MEM16(row + 2u * k) = (uint16_t)(k < 0x3Fu && *s ? (unsigned char)*s++ : 0);
        MEM8(row + 0x100u) = 0;
    }
    MEM32(g_esp + 8u) = (uint32_t)i;
    MEM32(g_esp + 0xCu) = (uint32_t)(s_cm_cur - first);
}

/* ---- The custom map's own picture beside the list ----
 * The picture's texture is asked for by the level's name every frame (0x00221340: "frontend\MPlevelpictures\" +
 * [0x0069CF90 + 4 x level]), and a custom map's level is its donor's: our folder's name is there only while that
 * function draws (the profile's settings and the packages are found by the same name), from the panel's start
 * (sub_00200DB0, return 0x002213CA) to its end (sub_00201560, return 0x002215FC). The game loads another picture when
 * the map index changes, which it does between the eight and ours. */
#define CM_PIC_BEGIN  0x002213CAu
#define CM_PIC_END    0x002215FCu
static uint32_t s_cm_pic_at, s_cm_pic_was;      /* the level name swapped during the draw */

void cmap_picture(uint32_t ret)
{
    char rel[128];
    int m;
    if (ret == CM_PIC_END && s_cm_pic_at) {
        MEM32(s_cm_pic_at) = s_cm_pic_was;
        s_cm_pic_at = 0;
    }
    if (ret != CM_PIC_BEGIN || (m = cm_of_index((int8_t)MEM8(CM_INDEX))) < 0 || !s_cm[m].picture[0])
        return;
    snprintf(rel, sizeof rel, "texture\\frontend\\MPlevelpictures\\%s\\default.rba", s_cm[m].picture);
    if (!caff_assets_has(rel))
        return;                         /* none of its own: the donor's */
    s_cm_pic_at = 0x0069CF90u + 4u * (uint32_t)s_cm[m].donor;
    s_cm_pic_was = MEM32(s_cm_pic_at);
    MEM32(s_cm_pic_at) = CM_STR(m) + 0x80u;
}

/* The level whose name table entry ([0x0069CF90 + 4 L]) is <name>, or -1. */
static int cm_world_level(const char *name)
{
    int lv;
    for (lv = 0; lv < WORLD_LEVELS; lv++) {     /* (0 is BullPaddock) */
        const uint32_t p = MEM32(0x0069CF90u + 4u * (uint32_t)lv);
        if (va_ok(p) && !_stricmp((const char *)XBOX_PTR(p), name))
            return lv;
    }
    return -1;
}

/* A long fall (over 500) onto ground the story marks soft (+0x298 & 0x1E0 = 0x40, or kind 5: no harm done) plays the
 * landing 200, which only the story's characters have: a class character stayed in the falling animation, locked for
 * good (the original multiplayer maps have no such ground under a drop). They get the landing other ground gives them:
 * the hard one 39, and get up; a Sneeker in a Sneeker's movement (0x00301110) lands on the feet, 413. Still no harm. */
#define LAND_SOFT 0xC8u
#define LAND_HARD 0x27u
#define LAND_FEET 0x19Du
static uint32_t s_cm_land;              /* the character whose floor contact runs, on a custom map */

static uint32_t land_of(uint32_t c)
{
    const uint32_t ctl = MEM32(c + 0x568u), how = va_ok(ctl) ? MEM8(ctl + 0x97u) & 0x7Fu : 0u;
    return how == 0x21u || how == 0x59u ? LAND_FEET : LAND_HARD;
}

void cmap_land_begin(uint32_t c)
{
    s_cm_land = cmap_custom_world() && va_ok(c) ? c : 0;
}

void cmap_land_anim(uint32_t c, uint32_t sp)
{
    uint32_t tab, at;
    if (!s_cm_land || c != s_cm_land || MEM32(sp + 8u) != LAND_SOFT || !va_ok(MEM32(c + 0x74u))
        || !va_ok(tab = MEM32(MEM32(c + 0x74u) + 0x50u)) || !va_ok(MEM32(at = tab + land_of(c) * 12u)))
        return;
    MEM32(sp + 4u) = MEM32(at);
    MEM32(sp + 8u) = land_of(c);
    MEM32(sp + 0xCu) = MEM32(at + 8u);
    MEM32(sp + 0x10u) = MEM16(at + 4u);
    MEM32(sp + 0x14u) = land_of(c) == LAND_FEET ? 0x3F800000u : 0x3FA66666u;     /* its speed, 1 or 1.3, as there */
}

void cmap_land_end(uint32_t c)
{
    static const uint32_t at[3] = { 0x474u, 0x480u, 0x484u };   /* the animation the controller thinks it asked for */
    uint32_t ctl;
    int i;
    if (s_cm_land && c == s_cm_land && va_ok(ctl = MEM32(c + 0x568u)))
        for (i = 0; i < 3; i++)
            if (MEM32(ctl + at[i]) == LAND_SOFT) {
                MEM32(ctl + at[i]) = land_of(c);
                if (land_of(c) == LAND_FEET)
                    MEM8(c + 0x434u) = 0x0Au;   /* as the game sets it for this landing (30 for the hard one) */
            }
    s_cm_land = 0;
}

static void cm_sets_back(void)
{
    if (s_cm_sets_rec) {
        uint32_t i;
        for (i = 0; i < CM_NSETS; i++)
            MEM8(s_cm_sets_rec + 0x30u + i) = s_cm_sets[i];
        s_cm_sets_rec = 0;
    }
}

/* From cmap_level_change, on every copy of a match: the level loads with the map index on a row of ours: its world
 * in. */
static void cm_level_loading(int level)
{
    const CustomMap *m;
    int world = -1, at;
    uint32_t rec, d;
    if (level == 0x1D || level == 0x46) {   /* the main menu (out of multiplayer), the multiplayer menus */
        if (s_cm_armed >= 0)
            fprintf(stderr, "[CMAP] custom map \"%s\" ends\n", s_cm[s_cm_armed].name);
        s_cm_armed = -1;
        cm_sets_back();
        cmap_settings_back();
        return;
    }
    at = cm_of_index((int8_t)MEM8(CM_INDEX));
    if (at < 0 || level != s_cm[at].donor) {
        if (s_cm_armed >= 0) {          /* from a custom map straight into an original one, its donor itself even */
            fprintf(stderr, "[CMAP] custom map \"%s\" ends\n", s_cm[s_cm_armed].name);
            cmap_world_set(-1, 0);
            cm_sets_back();
        }
        s_cm_armed = -1;
        return;
    }
    m = &s_cm[at];
    if (m->world[0] && (world = cm_world_level(m->world)) < 0) {
        fprintf(stderr, "[CMAP] custom map \"%s\": no level called %s\n", m->name, m->world);
        return;
    }
    rec = MEM32(cm_row(at) + 8u);       /* the record mp_match_setup put in force ([0x006BD92C]) */
    d = MEM32(0x0069CF90u + 4u * (uint32_t)level);
    if (!va_ok(rec) || !va_ok(d))
        return;
    if (m->nosets) {                    /* (the record is made anew for every match: the second in a row had all sets loaded, 5.5 MB) */
        uint32_t i;
        if (s_cm_sets_rec != rec) {
            cm_sets_back();
            s_cm_sets_rec = rec;
            for (i = 0; i < CM_NSETS; i++)
                s_cm_sets[i] = MEM8(rec + 0x30u + i);
        }
        for (i = 0; i < (m->rules ? 8u : CM_NSETS); i++)    /* (+0x38 to +0x3A say the kind of map: other rules count a win by it) */
            MEM8(rec + 0x30u + i) = 0;
    }
    if (world >= 0)
        cmap_world_set(world, (uint32_t)level);
    s_cm_armed = at;
    fprintf(stderr, "[CMAP] custom map \"%s\": %s under %s's rules%s\n", m->name,
            cm_wm_on ? (const char *)XBOX_PTR(s_wm_world) : "its own world", (const char *)XBOX_PTR(d),
            m->nosets ? ", no vehicle / object sets" : "");
}

int cmap_ffa_spot(int n, float p[3], float *heading)
{
    if (!cm_wm_on || n < 0 || n >= s_nffaspot)
        return 0;
    memcpy(p, s_ffaspot[n], 3 * sizeof(float));
    *heading = s_ffaspot[n][3];
    return 1;
}

const char *cmap_armed_path(void)
{
    return s_cm_armed >= 0 && s_cm_armed < s_ncm ? s_cm[s_cm_armed].path : NULL;
}

/* 1 while a custom map picked in the list loads or plays. */
int cmap_armed(void)
{
    return s_cm_armed >= 0;
}

/* "in <modes> <line>": the line counts only in those modes, written ctf, tdm, ffa, gg, inf, jug with commas between (the Berri
 * Editor's mode ticks, the user 2026-12-20: "a weapon only in Team Deathmatch"). A line that names Team Deathmatch counts in
 * Infection too and one that names Free for All in Juggernaut, unless it says "-inf" / "-jug": the files from before those two modes
 * can't name them. The line to read (past the prefix, its first word in kw), or NULL when the match runs another mode. */
const char *cmap_in_mode(const char *line, char kw[16])
{
    const char *p = line + strspn(line, " \t"), *e;
    const int mode = gm_mode_in_play(), rules = s_cm_armed >= 0 && s_cm_armed < s_ncm ? s_cm[s_cm_armed].rules : 0;
    int bits, no, k, ok = 0;
    if (strncmp(p, "in", 2) || !isspace((unsigned char)p[2]))
        return line;
    p += 2;
    p += strspn(p, " \t");
    e = p + strcspn(p, " \t\r\n");
    bits = cm_mode_bits(p, e, &no);
    for (k = 0; k < CM_MODES; k++) {
        if (k_cm_mode[k].by >= 0 && (bits >> k_cm_mode[k].by & 1) && !(no >> k & 1))
            bits |= 1 << k;
        ok |= (mode == GM_MAP ? k == rules : k_cm_mode[k].gm == mode) && (bits >> k & 1);
    }
    p = e + strspn(e, " \t");
    if (!ok || sscanf(p, "%15s", kw) != 1)
        return NULL;
    return p;
}

/* The bot nodes a rule set's script asks for by id: a missing one gives it number 0xFFFF, and the game reads far past its nodes (0x00337FC0, a
 * crash 2026-12-28). So each is there: where the map says, else at the flag, else at a flag's goal. */
static void cm_rules_nodes(int rules)
{
    static const int of[4][10] = { { 47, 51, 156, 155, -1 }, { 161, 158, 167, 164, -1 }, { 201, 154, 60, 101, 0, 136, 128, 2, 233, -1 }, { 270, 153, 87, -1 } };
    const float *at = NULL;
    float goal[3];
    int i, k;
    const int *id;
    if (rules < CMAP_ONEFLAG || rules > CMAP_THREE)
        return;
    id = of[rules - CMAP_ONEFLAG];
    for (i = 0; i < s_nlocs && !at; i++)
        if (!strncmp(s_locs[i].name, "MP_PLUG_FLAG", 12) || !strncmp(s_locs[i].name, "MP_BUTTON", 9))
            at = s_locs[i].p;
    if (!at && cm_ntp) {
        for (k = 0; k < 3; k++)
            goal[k] = (float)cm_tp[0][3 + k];
        at = goal;
    }
    for (k = 0; at && id[k] >= 0; k++) {
        for (i = 0; i < cm_nnavid && cm_navid_id[i] != id[k]; i++)
            ;
        if (i == cm_nnavid && i < NAVID_MAX) {
            cm_navid_id[i] = id[k];
            memcpy(cm_navid_p[i], at, 12);
            cm_nnavid++;
        }
    }
}

/* A line for the rules in force? Three originals' scripts, each with its own flags (Fortress Deux's two have a team, the others' one none)
 * and its own places, known by the numbers they replace: files from before the modes line up without a prefix. */
static int cm_rules_line(int rules, const char *kw, const char *line)
{
    char name[64] = "";
    int x = 0;
    if (!strcmp(kw, "locadd") && sscanf(line, "%*s %63s", name) == 1 && !strncmp(name, "MP_PLUG_FLAG", 12))
        return (strstr(name, "_SHC") || strstr(name, "_TED")) ? !rules : rules == CMAP_ONEFLAG || rules == CMAP_TOWER;
    if (!strncmp(name, "MP_BUTTON_C", 11) || strstr(name, "COG_TYPE"))
        return rules == CMAP_PADS;
    if (!strncmp(name, "MP_BUTTON", 9) || !strncmp(name, "MP_BEAM", 7) || !strncmp(name, "MP_TARGET_TYPE", 14))
        return rules == CMAP_THREE;
    if (!strncmp(name, "MP_BARREL", 9))
        return !rules || rules == CMAP_PADS;    /* none of the other three has their model: the game would halt */
    if (!strcmp(kw, "taskpoint") && sscanf(line, "%*s %d", &x) == 1)
        return rules == CMAP_ONEFLAG ? abs(x) == 6326 : rules == CMAP_PADS ? x == -548 || x == 345 : !rules && (abs(x) == 3228 || abs(x) == 3559);
    if (!strcmp(kw, "towerpoint"))
        return rules == CMAP_TOWER;
    return 1;
}

/* The armed map's text, read again at every level load: the lines of its own "mode" section and those before the first
 * (every mode's). */
static void text_read(void)
{
    const CustomMap *m = s_cm_armed >= 0 && s_cm_armed < s_ncm ? &s_cm[s_cm_armed] : NULL;
    char line[CUT_LINE_MAX], kw[16];
    int skip = 0;
    MapText t;
    int had;
    cmap_text_reset();
    live_reset();
    if (!m)
        return;
    if (!map_text_open(&t, m->path)) {
        fprintf(stderr, "[CMAP] %s: can't open\n", m->path);
        return;
    }
    while (map_text_gets(line, sizeof line, &t)) {
        if (sscanf(line, "%15s", kw) != 1 || kw[0] == '#')
            continue;
        if (!strcmp(kw, "in")) {
            const char *r = cmap_in_mode(line, kw);
            if (!r)
                continue;               /* a line of another mode */
            memmove(line, r, strlen(r) + 1);
        }
        if (!cm_rules_line(m->rules, kw, line))
            continue;                   /* another original's flag, its script's places */
        if (!strcmp(kw, "mode")) {
            char name[64];
            const char *r = line + strspn(line, " \t") + 4;
            snprintf(name, sizeof name, "%s", r + strspn(r, " \t"));
            cm_trim(name);
            skip = m->mode[0] && _stricmp(name, m->mode) != 0;
        } else if (!skip) {
            had = s_nlb;
            if (!cmap_line(kw, line, m->path))
                fprintf(stderr, "[CMAP] %s: can't read: %s", m->path, line);
            live_keep(line, s_nlb > had ? had : -1);
        }
    }
    map_text_close(&t);
    infection_start();
    if (gm_mode_in_play() == GM_ATTACK)
        goals_spawns();
    else
        bases_names();
    cm_rules_nodes(m->rules);
    cm_text_level = m->donor;           /* (the file says 4c: under other rules the level that runs is another) */
    if (m->world[0] && cm_world_level(m->world) >= 0x4B)
        map_look_own_sky(m->world);     /* a multiplayer map's sky is set by its own task, which doesn't run */
    map_look_ready();
    fprintf(stderr, "[CMAP] %s%s%s: rules of level 0x%02X, %d spawns and flags, %d story objects, %d wall triangles, "
            "%d water lines, %d walked routes\n", m->path, m->mode[0] ? ", mode " : "", m->mode, cm_text_level, s_nlocs, s_nlb,
            s_nwall, cm_ndrown, cm_nroute);
}

/* ── Live editing ("live <file>", the Berri Editor while a Test match runs) ─────────────────────────────────────────────────────
 * The editor sends the map's text again after every change; it goes through the same filter as at the load and is compared with the lines in
 * force, line by line. Story objects and level parts are moved, turned, sized, hidden and shown by the game's own routine for a moved object
 * (0x0006B3D0: its sphere, the tree of objects, its matrix), Free for All spots, deadly areas, goals and the respawn wait are read again; every other
 * line waits for the next match and is named in the answer. A load reads the match's own file, so the editor sends again after one. */
#define LIVE_MAX 1024
typedef struct {
    char text[CUT_LINE_MAX - 100];
    int lb;                             /* a story object's line: its place in s_lb, -1 another */
    int hidden;
} LiveLine;
static LiveLine *s_live;
static int s_nlive;
static struct { int rec, n; int16_t p[3], r[3]; float s[3]; } s_lobj[LB_MAX];    /* its first record and how many, what they were before the line's own numbers */
static char s_live_path[MAP_PATH_CAP], s_live_out[8192];
static volatile LONG s_live_state;      /* 0 nothing, 1 asked, 2 answered */

static void live_reset(void)
{
    int i;
    s_nlive = 0;
    for (i = 0; i < LB_MAX; i++)
        s_lobj[i].rec = -1;
}

static void live_keep(const char *line, int lb)
{
    if (!s_live && !(s_live = calloc(LIVE_MAX, sizeof *s_live)))
        return;
    if (s_nlive >= LIVE_MAX)
        return;
    snprintf(s_live[s_nlive].text, sizeof s_live[0].text, "%s", line + strspn(line, " \t"));
    cm_trim(s_live[s_nlive].text);
    s_live[s_nlive].lb = lb;
    s_live[s_nlive++].hidden = 0;
}

static void live_base(int i, int rec, int n, uint32_t dst, int part)     /* line i's first record as the load made it */
{
    int k;
    s_lobj[i].rec = rec;
    s_lobj[i].n = n;
    for (k = 0; k < 3; k++) {
        s_lobj[i].p[k] = (int16_t)MEM16(dst + 2u * (uint32_t)k);
        s_lobj[i].r[k] = part ? 0 : (int16_t)MEM16(dst + 6u + 2u * (uint32_t)k);
        s_lobj[i].s[k] = part ? cmap_big() : MEMF(dst + 0x20u + 4u * (uint32_t)k);
    }
}

static void object_moved(uint32_t ob)   /* eax = the object; twice, as its sphere is made from the turns it had */
{
    extern void sub_0006B3D0(void);
    const uint32_t a = g_eax, c = g_ecx, d = g_edx, b = g_ebx, si = g_esi, di = g_edi, bp = g_ebp, sp = g_esp;
    int k;
    for (k = 0; k < 2; k++) {
        g_esp = sp - 4u;
        MEM32(g_esp) = 0;               /* return address */
        g_eax = ob;
        sub_0006B3D0();
    }
    g_eax = a; g_ecx = c; g_edx = d; g_ebx = b;
    g_esi = si; g_edi = di; g_ebp = bp; g_esp = sp;
}

static int live_object(int i, const LevelBit *b)
{
    int k, c;
    if (s_lobj[i].rec < 0 || b->deck[0] != b->deck[3] || b->gate || b->after || b->door.how)
        return 0;
    for (k = 0; k < s_lobj[i].n; k++) {
        const uint32_t ob = levelpart_object(s_lobj[i].rec + k);
        const float size = b->part ? (k ? b->solid : b->scale) : b->moved && b->scale > 0.0f ? b->scale : 1.0f;
        if (!ob || !MEM32(ob + 0x60u) || !MEM32(ob + 0x144u))
            return 0;
        for (c = 0; c < 3; c++) {
            MEM16(ob + 0x14u + 2u * (uint32_t)c) = (uint16_t)(b->moved ? (int16_t)lrintf(b->p[c]) : s_lobj[i].p[c]);
            MEMF(ob + 0x7Cu + 4u * (uint32_t)c) = s_lobj[i].s[c] * size;
        }
        MEMF(ob + 4u) = b->moved && (b->tilted || b->part) ? (float)lrintf(b->tilt) : (float)s_lobj[i].r[0];
        MEMF(ob + 8u) = b->moved && b->yaw == b->yaw ? (float)lrintf(b->yaw) : (float)s_lobj[i].r[1];
        MEMF(ob + 0xCu) = b->moved && (b->tilted || b->part) ? (float)lrintf(b->lean) : (float)s_lobj[i].r[2];
        MEM8(ob + 0xC2u) = 0;           /* there */
        if (MEM32(ob + 0x88u))
            MEM8(ob + 0xC3u) |= 0xFu;   /* (one that moves by itself, as the game's own message does) */
        object_moved(ob);
    }
    return 1;
}

void cmap_object_moved(uint32_t ob) { object_moved(ob); }

static void live_hide(int i)
{
    int k;
    for (k = 0; s_lobj[i].rec >= 0 && k < s_lobj[i].n; k++) {
        const uint32_t ob = levelpart_object(s_lobj[i].rec + k);
        if (ob)
            MEM8(ob + 0xC2u) = 1;
    }
}

static int first_word(const char *line, const char *const *w, int n)
{
    char kw[16] = "";
    int i;
    sscanf(line, "%15s", kw);
    for (i = 0; i < n; i++)
        if (!strcmp(kw, w[i]))
            return i;
    return -1;
}

static void live_apply(void)
{
    static const char *const obj[] = { "levelbit", "levelpart" }, *const again[] = { "ffaspot", "drown", "goal", "attackers", "respawn" };
    static const char *const quiet[] = { "mapname", "author", "about", "players", "picture", "modes" };
    LiveLine *in = calloc(LIVE_MAX, sizeof *in);
    uint8_t *done = calloc(LIVE_MAX, 1), *used = calloc(LIVE_MAX, 1);
    char line[CUT_LINE_MAX], kw[16];
    int n = 0, i, k, changed = 0, waits = 0, redo[5] = { 0 }, at = 0;
    MapText t;
    s_live_out[0] = 0;
    if (!in || !done || !used || !s_live || s_cm_armed < 0 || (int)MEM32(0x007FA1F8u) != cm_text_level || s_lpart_due || !map_text_open(&t, s_live_path)) {
        snprintf(s_live_out, sizeof s_live_out, "live: not now");
        free(in); free(done); free(used);
        return;
    }
    while (n < LIVE_MAX && map_text_gets(line, sizeof line, &t)) {      /* as text_read */
        if (sscanf(line, "%15s", kw) != 1 || kw[0] == '#' || !strcmp(kw, "mode"))
            continue;
        if (!strcmp(kw, "in")) {
            const char *r = cmap_in_mode(line, kw);
            if (!r)
                continue;
            memmove(line, r, strlen(r) + 1);
        }
        if (!cm_rules_line(s_cm[s_cm_armed].rules, kw, line))
            continue;
        snprintf(in[n].text, sizeof in[0].text, "%s", line + strspn(line, " \t"));
        cm_trim(in[n++].text);
    }
    map_text_close(&t);
    if (n >= LIVE_MAX || s_nlive >= LIVE_MAX) {     /* lines behind it were never compared: they would go */
        snprintf(s_live_out, sizeof s_live_out, "wait the map is too long for changes while it is played");
        free(in); free(done); free(used);
        return;
    }
    for (i = 0; i < n; i++)             /* the same line: nothing to do */
        for (k = 0; k < s_nlive; k++)
            if (!used[k] && !s_live[k].hidden && !strcmp(in[i].text, s_live[k].text)) {
                used[k] = done[i] = 1;
                break;
            }
    for (i = 0; i < n; i++) {           /* an object: the one of its name that is left over and nearest, else one that was taken out */
        LevelBit b;
        float best = 1e18f;
        int m = -1;
        const char *w = in[i].text;
        if (done[i] || first_word(w, obj, 2) < 0)
            continue;
        if (!levelbit_parse(&b, sscanf(w, "%15s", kw) == 1 ? kw : "", w))
            continue;
        for (k = 0; k < s_nlive; k++) {
            const LevelBit *o = s_live[k].lb >= 0 ? &s_lb[s_live[k].lb] : NULL;
            float d;
            if (used[k] || !o || o->part != b.part || strcmp(o->name, b.name) || strcmp(o->from, b.from) || strcmp(o->without, b.without) || o->still != b.still || (o->solid != 0.0f) != (b.solid != 0.0f))
                continue;
            d = (o->p[0] - b.p[0]) * (o->p[0] - b.p[0]) + (o->p[1] - b.p[1]) * (o->p[1] - b.p[1]) + (o->p[2] - b.p[2]) * (o->p[2] - b.p[2]);
            if (s_live[k].hidden)
                d += strcmp(s_live[k].text, w) ? 1e15f : 1e14f;
            if (d < best) {
                best = d;
                m = k;
            }
        }
        if (m >= 0) {                   /* a door, or there only until or after a goal, now or before: the one that stands stays as it is, the change waits */
            const LevelBit *o = &s_lb[s_live[m].lb];
            if (o->door.how || o->gate || o->after || b.door.how || b.gate || b.after || b.part) {     /* (a level part: its solid side doesn't move) */
                used[m] = 1;
                continue;
            }
        }
        if (m >= 0 && live_object(s_live[m].lb, &b)) {
            s_lb[s_live[m].lb] = b;
            snprintf(s_live[m].text, sizeof s_live[m].text, "%s", w);
            s_live[m].hidden = 0;
            used[m] = done[i] = 1;
            changed++;
        }
    }
    for (k = 0; k < s_nlive; k++) {     /* what is no longer in the text */
        const int w = first_word(s_live[k].text, again, 5);
        if (used[k] || s_live[k].hidden)
            continue;
        if (s_live[k].lb >= 0 && s_lobj[s_live[k].lb].rec >= 0 && !s_lb[s_live[k].lb].part) {
            live_hide(s_live[k].lb);
            s_live[k].hidden = 1;
            changed++;
        } else if (w >= 0)
            redo[w] = 1;
        else if (first_word(s_live[k].text, quiet, 6) < 0) {
            waits++;
            at += snprintf(s_live_out + at, sizeof s_live_out - (size_t)at, "%s", at < 7000 ? "gone " : "");
            if (at < 7000)
                at += snprintf(s_live_out + at, sizeof s_live_out - (size_t)at, "%s\n", s_live[k].text);
        }
    }
    for (i = 0; i < n; i++)
        if (!done[i] && first_word(in[i].text, again, 5) >= 0)
            redo[first_word(in[i].text, again, 5)] = 1;
    if (redo[2] || redo[3])
        redo[2] = redo[3] = 1;
    for (i = 0; i < 5; i++) {           /* those words are read again as a whole */
        if (!redo[i])
            continue;
        changed++;
        if (i == 0)
            s_nffaspot = 0;
        else if (i == 1) {
            cm_ndrown = 0;
            water_forget();
        } else if (i == 2) {
            memset(s_goal, 0, sizeof s_goal);
            s_ngoal = s_attackers = 0;
        } else if (i == 4)
            s_respawn = 0;
        for (k = 0; k < s_nlive; k++)
            if (first_word(s_live[k].text, again, 5) == i)
                s_live[k--] = s_live[--s_nlive];
        for (k = 0; k < n; k++)
            if (first_word(in[k].text, again, 5) == i && s_nlive < LIVE_MAX) {
                char l[300];
                snprintf(l, sizeof l, "%s\n", in[k].text);
                sscanf(l, "%15s", kw);
                cmap_line(kw, l, s_live_path);
                live_keep(in[k].text, -1);
                done[k] = 1;
            }
        if (i == 0)
            gm_spots_redo();
    }
    for (i = 0; i < n; i++)
        if (!done[i] && first_word(in[i].text, quiet, 6) < 0) {
            waits++;
            if (at < 7000)
                at += snprintf(s_live_out + at, sizeof s_live_out - (size_t)at, "wait %s\n", in[i].text);
        }
    snprintf(s_live_out + at, sizeof s_live_out - (size_t)at, "live: %d changed, %d wait for the next match", changed, waits);
    free(in);
    free(done);
    free(used);
}

int cmap_live_ask(const char *path)     /* any thread */
{
    if (s_live_state == 1)
        return 0;
    snprintf(s_live_path, sizeof s_live_path, "%s", path);
    InterlockedExchange(&s_live_state, 1);
    return 1;
}

const char *cmap_live_answer(void)      /* NULL = not yet */
{
    return s_live_state == 2 ? s_live_out : NULL;
}

static void live_frame(void)            /* the game thread */
{
    if (s_live_state != 1)
        return;
    live_apply();
    InterlockedExchange(&s_live_state, 2);
}

/* ── Bot-graph guards (wrappers in recomp_manual.c) ───────────────────────────────────────────────────────────────
 * A custom map's bot graph is ours; the donor's task may name node ids that no "navid" line places. The game's own code
 * then reads past the node array [0x0084B0E0] (0x38 a node, +0x10 the id, count s16 [0x0084B0E4]) and crashes: in
 * Spamono's task (its airlock / forcefield links by id pair, 0x0034B7A0) and in Fortress Deux's patrol job (0x00338D80).
 * The game's own maps have every id, so these change nothing there. One log line per id or index, so the missing ids can
 * be placed with navid. */
static int node_index_of(uint32_t id)
{
    const uint32_t base = MEM32(0x0084B0E0u);
    const int n = (int16_t)MEM16(0x0084B0E4u);
    int i;
    if (!va_ok(base))
        return -1;
    for (i = 0; i < n; i++)
        if ((uint32_t)MEM16(base + 0x10u + 0x38u * (uint32_t)i) == id)
            return i;
    return -1;
}

static void guard_note(const char *what, uint32_t v)
{
    static uint32_t seen[32];
    static int nseen;
    int i;
    for (i = 0; i < nseen; i++)
        if (seen[i] == v)
            return;
    if (nseen < 32)
        seen[nseen++] = v;
    fprintf(stderr, "[CMAP] guard: %s %u not in the bot graph (%d nodes): skipped\n", what, v,
            (int)(int16_t)MEM16(0x0084B0E4u));
}

int cmap_guard_link(uint32_t a, uint32_t b)
{
    if (node_index_of(a) < 0) {
        guard_note("a link's node id", a);
        return 0;
    }
    if (node_index_of(b) < 0) {
        guard_note("a link's node id", b);
        return 0;
    }
    return 1;
}

int cmap_guard_job(uint32_t job, uint32_t bot)
{
    const int n = (int16_t)MEM16(0x0084B0E4u);
    uint32_t type, idx = 0xFFFFFFFFu;
    if (!va_ok(job))
        return 1;
    type = MEM32(job + 4u);
    if (type == 11u || type == 12u) {
        idx = MEM32(job + 0xCu);
    } else if (type == 15u && va_ok(bot)) {
        const uint32_t step = MEM32((uint32_t)MEM16(bot + 0x60u) * 0x8CCu + MEM32(0x0084B330u) + 0x1D4u);
        if (step != 0xFFFFFFFFu) {
            if (step >= 64u) {
                guard_note("a patrol step", step);
                return 0;
            }
            idx = MEM32(job + 0x10u + 4u * step);
        }
    }
    if (idx != 0xFFFFFFFFu && (int)idx >= n) {
        guard_note("a bot job's node index", idx);
        return 0;
    }
    return 1;
}

/* A bot's job that names places this map doesn't have. The rules' task gives each bot a job by node ids (0x00338E50 walks
 * it): type 12 one place to guard, 14 one to face, 15 a patrol, +0x8C numbers in pairs from +0xC (a surface, a node; Fortress
 * Deux: twelve pairs, also in Team Deathmatch and Free for All). An id without a node is index 0xFFFF there, no goal,
 * and the bot stood where it was for the whole match (HauntedHouse, 2026-12-21; on the Windmill two of the twelve exist and
 * its bots walk between those). Without a single place: no job. */
int cmap_job_placeless(uint32_t job)
{
    const uint32_t n = (uint16_t)MEM16(0x0084B0E4u);
    uint32_t type, i, have = 0;
    if ((!cm_wm_on && cm_nav_spacing <= 0.0f) || !va_ok(job))
        return 0;
    if (gm_attack())                    /* (cmap_job_areas deals its own) */
        return 0;
    type = MEM32(job + 4u);
    if (type == 12u || type == 14u)
        return MEM32(job + 0xCu) >= n;
    if (type != 15u)
        return 0;
    for (i = 1; i < MEM32(job + 0x8Cu) && i < 32u; i += 2)
        if (MEM32(job + 0xCu + 4u * i) < n)
            have++;
    if (have && !(have < i / 2u && gm_no_teams() && cmap_bots_front()))         /* (without sides a map with some of them gets twelve too) */
        return 0;
    return !cmap_job_patrol(job);       /* twelve places of ours instead */
}

static int botjob_places(int patrol, int team, float p[][3], int max)
{
    int i, n = 0;
    for (i = 0; i < s_nbotjob && n < max; i++)
        if (s_botjob[i].patrol == patrol && (s_botjob[i].sides >> (team & 1) & 1))
            memcpy(p[n++], s_botjob[i].p, sizeof p[0]);
    return n;
}

int cm_patrol_places(int team, float p[][3], int max)
{
    return botjob_places(1, team, p, max);
}

/* Where that side starts (0 SHC, 1 Tediz): its first base's spawns. */
int cm_base_places(int team, float p[][3], int max)
{
    const char *of = team == 1 ? "MP_SPAWN_FORTBASET_" : "MP_SPAWN_FORTBASESHC_";
    int i, n = 0;
    for (i = 0; i < s_nlocs && n < max; i++)
        if (!strncmp(s_locs[i].name, of, strlen(of)) && !strstr(s_locs[i].name, "CAMERA"))
            memcpy(p[n++], s_locs[i].p, sizeof p[0]);
    return n;
}

/* A flag is named after the team that takes it, so a team guards the one with the other's name. */
int cm_guard_places(int team, float p[][3], int max)
{
    const char *of = team == 1 ? "_SHC" : "_TEDIZ";
    int i, n = 0;
    if (gm_attack()) {                  /* the open goal */
        if (max < 1 || attack_stage() >= s_ngoal)
            return 0;
        memcpy(p[0], s_goal[attack_stage()].p, sizeof p[0]);
        return 1;
    }
    if (team < 2 && (n = botjob_places(0, team, p, max)) > 0)
        return n;
    for (i = 0; i < s_nlocs && n < max; i++)
        if (!strncmp(s_locs[i].name, "MP_PLUG_FLAG", 12) && (team == 2 ? !strstr(s_locs[i].name, "_SHC") && !strstr(s_locs[i].name, "_TEDIZ") : strstr(s_locs[i].name, of) != NULL))
            memcpy(p[n++], s_locs[i].p, sizeof p[0]);
    return n;
}

/* ── The story world's sky and lighting ───────────────────────────────────────────────────────────────────────────
 * The sky: level_tasks_setup 0x00068AE0 copies the level's record to 0x0076FC88 ([0x008471A4]): +0..2 a colour, +3 the
 * sky type, +4 the sky-box set (6 names each in table 0x0068D058); sky_box_load 0x000637B0 (from level_init 0x002A96E0)
 * loads type 4's six textures aid\texture\backdrop\<name>. Every multiplayer level shares record 0x006A3FE0 (set 8,
 * MPMainWar, in no package); Fortress Deux's task sends message 35 (sky_box_set_names 0x00063FF0: set 10, its own box),
 * Spamono's doesn't, so a story world under its rules has a black sky. A story level's record: [0x0069D240 + 4 L] (the
 * Windmill: set 5, MPToth's textures, in its own package). The lighting: lighting_setup_load 0x0012B1D0 (esi = the name,
 * [0x0069CF90 + 4 L] = the donor's in a custom map's match) sets fog, the characters' top-down shadow map, ambient
 * particles and an environment box (Fortress Deux's: rain). Both are set to the story world's here. */
static int sky_ours(void)
{
    return cm_wm_on && MEM32(0x007FA1F4u) == cm_wm_level && s_level >= 0;
}

/* From sub_000637B0_enter: the story level's sky bytes into the level's record before the sky box loads. */
void cmap_sky(void)
{
    uint32_t rec = MEM32(0x008471A4u), story;
    int i;
    if (!sky_ours() || !va_ok(rec))
        return;
    story = MEM32(0x0069D240u + 4u * (uint32_t)s_level);
    if (!va_ok(story)) {                /* a multiplayer map has no record here (its own task sets its sky): black, then its pictures */
        MEM8(rec + 3u) = 3;
        map_look_sky(rec);
        return;
    }
    fprintf(stderr, "[CMAP] sky: type %u set %u -> the story world's type %u set %u\n", MEM8(rec + 3u), MEM8(rec + 4u),
            MEM8(story + 3u), MEM8(story + 4u));
    for (i = 0; i < 5; i++)
        MEM8(rec + (uint32_t)i) = MEM8(story + (uint32_t)i);
    map_look_sky(rec);                  /* the map's own choice */
}

/* From sub_0012B2B0_enter: the lighting setup is about to be applied. */
void cmap_fog(void)
{
    if (sky_ours())
        map_look_fog();
}

/* From sub_0012B1D0_enter: the lighting setup's name (esi), the story world's instead of the donor's. */
uint32_t cmap_lighting_name(uint32_t name)
{
    if (!sky_ours() || name != s_wm_donor || !va_ok(s_wm_world))
        return name;
    fprintf(stderr, "[CMAP] lighting setup: %s instead of %s\n", (const char *)XBOX_PTR(s_wm_world),
            (const char *)XBOX_PTR(name));
    return s_wm_world;
}

