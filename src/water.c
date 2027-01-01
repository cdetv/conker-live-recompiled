/**
 * Better water (to-do 55, 0.8.0; plan docs/research/r4-0.8.0-water-plan.md).
 *
 * The game's water is a batch that bends a copy of the frame by a du/dv map
 * and mixes it with the water's colour by the vertex alpha. The copy
 * (0x00064B60, a small blurred 256x256 picture into the texture
 * [0x00847194]) is taken in the world draw of each view (0x002A5AA0), after
 * the scenery; the level's water follows in the level passes of 0x002A4ED0
 * (0x00064C20; Ghidra, 2026-11-28). Not in the "refraction pass" (pass 2,
 * bucket 4) as the r4 plan thought: DogFish has no refraction bucket
 * ([0x0076FE04] = 7, no bit 0x20) and its river is the first draw after the
 * copy (frame trace 2026-11-28), ahead of the transparent pass's scenery.
 *
 * So at the view's first copy this asks the runtime to keep its own copy of
 * the frame and its depth buffer (toolkit host effect NV_HOST_FX_WATER_COPY
 * = 8): the sharp bed under the water. Right after the copy it opens the
 * water window (NV_HOST_FX_WATER_PASS = 9, p0 1), inside which the runtime
 * tells water batches by the copy texture they read; the window closes (p0
 * 0) after the level's last pass (pass 2), or at the end of the world draw.
 * Later copies of the same view (the second one, the one after the
 * characters) are left alone. Which levels have water is the runtime's to
 * find: it copies only while water was drawn lately, else at the first
 * water batch.
 *
 * Not marked: Original (and no debug view), the software renderer, and the
 * camera under water (the camera's byte +0x8C2 = 1: the game then draws its
 * water first, reading the copy it took before; the original is kept there,
 * plan step 6). That byte follows the game's own camera only: photo mode
 * and the free camera move the render camera ([0x0084B868]) under a surface
 * with the byte at 0 (2026-11-29). So the copy mark also sends the world's
 * up in the render camera's space (p16-p18), and the runtime's water shader
 * keeps the game's look wherever the eye is below the surface (seen from
 * below, the copy behind the surface holds what is above the water, which
 * made the underside a clear window). `water under off` (the console)
 * sends zeros: no guard, for comparing.
 *
 * Parameters of the copy mark: the game's copy texture's data address
 * ([[0x00847194]+4], per level), flags (clear, ripples, not the first view,
 * the debug view, half size), near / far ([0x0076F7AC] / [0x0076F7B0]), the
 * render camera's ([0x0084B868]) projection x / y scale (+0x90 m00, +0xA4
 * m11, as the AO's), the game clock [0x007F9F4C] (seconds; it stands still
 * while paused and in photo mode, and steps one frame per photo-mode frame
 * step: r4 / r5 Verified), p7 clear water's depth scale (world units, about
 * a centimetre each: water that thick keeps 63 % of the game's look over
 * its bed), p8 the least of that anywhere (the shore), p9 clear water's
 * debug view, p15 the kind for every water batch (0 = the runtime's rule;
 * RECOMP_WATER_KIND or a level's own).
 *
 * Clear water (step 2): the runtime draws a clear water batch with its own
 * shader over its sharp copy of the view (the game's is a small blurred
 * one), thinner where the water is shallow: the bank shows its bed, deep
 * water keeps the game's colour. Its alpha test stays the game's, so the
 * Windmill's painted stretches (surface off by vertex alpha + alpha test
 * 0x7F, as in xemu: conker-notes 2026-11-28) stay as they are.
 *
 * Coloured fluids (step 3): UBend's gold sewage, BullPaddock's prune juice
 * (the trough and the pool by the barrel), BarnArena's slime and
 * DogFishNursery's green pools are water batches with a small colour tile
 * or a DOT_ST read of the copy; with Clear / Ultra Clear the runtime draws
 * them by clear water's rule with each level's own values (fluid_of; p10
 * depth, p11 least share): the bed shows more where the fluid is thin,
 * deep parts keep the game's look (never murkier than the original: user
 * 2026-11-28). The poo (PooCabin, PooBoss) reads no copy: not touched
 * (ripples only).
 *
 * RECOMP_WATER=original|clear|ripples|ultra (or 0-3; F2 Graphics "Water",
 * settings.ini [picture] water; ultra = Ultra Clear, user 2026-11-28),
 * RECOMP_WATER_DETAIL=half|full (F2 "Water detail", water_detail: the copy
 * at half size on weak graphics cards), RECOMP_WATER_DEPTH=<units> (unset:
 * 600 for clear, 1500 for ultra clear) and RECOMP_WATER_SHORE=<0-100>
 * (the least share in percent, default 0) for tuning, RECOMP_WATER_MASK=1
 * (every water batch tinted by its kind: blue clear, orange coloured,
 * magenta left as drawn; marks sent in Original too), RECOMP_WATER_KIND=
 * 1|2|3 (test switch: every water batch clear, coloured or left as drawn),
 * RECOMP_WATER_LOG=1 ([WATER] per level and per change of the camera under
 * water; every 10 s the views, marks and why not). Fluids:
 * RECOMP_WATER_FLUID=0 (left as drawn), RECOMP_WATER_FLUID_DEPTH (world
 * units) and _LEAST (percent) for tuning, as the console's `water fluid
 * ...`.
 *
 * Flow (step 5): with Clear / Ultra Clear, clear water gets fine ripples
 * drifting along the current, which the runtime works out per water mesh
 * from the game's swirl and the mesh (toolkit water_flow.c: the game's own
 * swirl drifts one fixed way over a whole mesh, across DogFish's middle bend
 * and uphill on half the Windmill stream). This side only sends each mode's
 * values with the copy mark (p12 / p13 the layers' strength, p14 their wave
 * lengths and the shade, p9's high bits the sparkle and the speed).
 * RECOMP_WATER_FLOW=0 turns them off; the console's `water flow ...` tunes
 * them, `water view flow` shows them.
 *
 * Ripples (step 4; F2 "Ripples" under "Water", settings.ini [picture]
 * water_ripples, RECOMP_WATER_RIPPLES=1; user 2026-11-28: its own switch,
 * greyed out with Original, Low / Medium off, High / Ultra on): rings
 * spreading where bodies and drops meet the water, on a wave sheet the
 * runtime keeps per view round the player (toolkit host effects
 * NV_HOST_FX_WATER_RINGS = 15 and NV_HOST_FX_WATER_RIPPLES = 14, sent ahead
 * of the copy mark). The rings: every ring the game makes goes through
 * 0x00191B00 (its strokes, splashes, landing drops, the floating things'
 * rings; Verified 2026-11-28 with a watch on the perturbation counter), so a
 * wrapper there records each (water_ring_spawn); and a body near its water
 * line (character +0x228; within 60 of it: wading and swimming; the
 * in-water flag +0x1B5 is Conker's swim state only, so the catfish and a
 * wading Conker would be missed) leaves a trail as it moves, a splash as it
 * drops in, a smaller one as it comes up, and a slow bob while it swims on
 * the spot. Each is numbered once; each view sends the ones it has not sent
 * yet. The water pixel's spot in the world comes from the render camera's
 * view matrix ([0x0084B868] +0x10), sent as the rows from the pixel's
 * camera-space point (the projection's signs folded in). The sheet steps on
 * the game clock, so photo mode freezes it and 30 / 240 fps give the same
 * rings. `water ripples ...` tunes it, `water view rings` shows the
 * level-space checker that must stay put on the world (the plan's VERIFY).
 * RECOMP_WATER_RINGLOG=1 logs every ring the game makes ([WATER] ring at).
 *
 * Light ripples (to-do 525; F2 "Light ripples" under "Water", 0-100 %,
 * settings.ini [picture] water_light, RECOMP_WATER_LIGHT; user 2026-12-25:
 * "Our own, smooth at every frame rate", indoor pools "half as strong", "On
 * in High and Ultra"): the dancing net of light on the ground of a pond.
 * With Clear / Ultra Clear the runtime lights the bed it shows through clear
 * water (the copy mark's p19-p22; coloured fluids get none); with the camera
 * under water, where the game's own look is kept and no copy is marked, a
 * pass of its own lights the ground below the water line (host effect
 * NV_HOST_FX_CAUSTICS = 20). It is sent right after the ambient occlusion
 * at layer 8, not at layer 2 as the plan had it: after the solid scenery,
 * before characters, bubbles, the shimmer dome and depth of field, which it
 * would else have drawn its lines across. Both need the view's camera
 * (view_eye.c). The game's 16 "caustic" pictures are not used: nothing in
 * the game asks for them. No level says where its roof is, so the indoor
 * ones are a list (s_indoor); the field counts as open sky though it is a
 * cave by its data. The net runs on the game clock: photo mode holds it.
 */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp_types.h"
#include "dev_logs.h"
#include "view_eye.h"
#include "warp.h"
#include "water.h"

#define WATER_KIND_RULE     0u          /* NV_HOST_WATER_KIND_* (toolkit) */
#define WATER_KIND_ORIGINAL 3u
#define WATER_F_CLEAR   1u              /* NV_HOST_WATER_* p1 bits */
#define WATER_F_RIPPLES 2u
#define WATER_F_VIEW    4u
#define WATER_F_MASK    8u
#define WATER_F_HALF    16u

static volatile int g_mode = -1;        /* < 0 = not read yet */
static int s_mask = -1, s_kind = -1;
static volatile int g_detail = -1;      /* 0 half, 1 full; < 0 not read */
static volatile float g_depth = -1.0f;  /* depth scale set for tuning, world
                                         * units; 0 = the mode's own */
static volatile float g_shore = -1.0f;  /* the least share, 0..1 */
static volatile int g_view;             /* debug view 0 off, 1 share, 2 leak */
static volatile int g_under = 1;        /* step 6's guard (the console) */

/* Coloured fluids (step 3): each level's values (fluid_of), and the ones
 * set for tuning (< 0: the level's own). On by default with Clear / Ultra
 * Clear; RECOMP_WATER_FLUID=0 or `water fluid off` leaves them as drawn. */
static volatile int g_fluid = -1;       /* < 0 not read yet */
static volatile float g_ftune[WATER_FLUID_VALUES] = { -1.0f, -1.0f };

/* Clear water's ripples (step 5): each mode's values (WATER_FLOW_*:
 * strengths and sparkle in percent, sizes in world units, speed in percent
 * of the game's swirl) and the ones set for tuning (< 0: the mode's own).
 * Clear: one light layer; Ultra Clear: two layers and sparkles (the plan,
 * user 2026-11-28 "Build B now"). First values, to be tuned with the user
 * on DogFish (2026-11-17: start at a calm river). */
static volatile int g_flow = -1;        /* < 0 not read yet */
static volatile float g_flowtune[WATER_FLOW_VALUES] = {
    -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f
};
static const float s_flow_clear[WATER_FLOW_VALUES] = {
    25.0f, 0.0f, 60.0f, 160.0f, 0.0f, 100.0f, 8.0f
};
/* Ultra Clear's sparkle 60 -> 20 -> 10 (2026-11-28): the shade and sparkle
 * were weighted by the fog factor, about 0 near the camera at DogFish and
 * the Harbour, so the 60 the user approved never showed; without the fog
 * (user: "change flow") 60 covered the water in bright blotches; 10 is the
 * user's pick after the sheets of 60 / 20. */
static const float s_flow_ultra[WATER_FLOW_VALUES] = {
    35.0f, 25.0f, 60.0f, 160.0f, 10.0f, 100.0f, 12.0f
};
static const float s_flow_lo[WATER_FLOW_VALUES] = {
    0.0f, 0.0f, 10.0f, 10.0f, 0.0f, 0.0f, 0.0f
};
static const float s_flow_hi[WATER_FLOW_VALUES] = {
    300.0f, 300.0f, 2000.0f, 2000.0f, 255.0f, 1000.0f, 100.0f
};

/* Ripples (step 4): on with Clear / Ultra Clear; each mode's values
 * (WATER_RIP_*: bend %, shade %, sparkle %, fade s, speed units/s, size %)
 * and the ones set for tuning (< 0: the mode's own). First values, for the
 * user's look. */
static volatile int g_ripples = -1;     /* < 0 not read yet */
static volatile float g_riptune[WATER_RIP_VALUES] = {
    -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f
};
/* Shade and sparkle carry the rings: the bend alone is lost in the river's
 * own swirl (DogFish sheets 2026-11-28: shade 10 without sparkle hardly
 * showed; 25-30 with a sparkle read as rings). */
static const float s_rip_clear[WATER_RIP_VALUES] = {
    100.0f, 25.0f, 30.0f, 1.2f, 120.0f, 100.0f
};
static const float s_rip_ultra[WATER_RIP_VALUES] = {
    100.0f, 30.0f, 60.0f, 1.2f, 120.0f, 100.0f
};
static const float s_rip_lo[WATER_RIP_VALUES] = {
    0.0f, 0.0f, 0.0f, 0.2f, 20.0f, 0.0f
};
static const float s_rip_hi[WATER_RIP_VALUES] = {
    500.0f, 100.0f, 255.0f, 5.0f, 160.0f, 1000.0f
};

/* The rings recorded, numbered (24 bits) and kept until every view sent
 * them (RIP_KEEP at most). */
#define RIP_KEEP 128u
#define RIP_SEQ_MASK 0xFFFFFFu
#define RIP_REACH 1000.0f               /* farther from the view's player: no
                                         * use to its sheet (512 each way) */
typedef struct {
    float x, z, r, a;                   /* world spot, radius, dip (units) */
} Imp;
static Imp s_imp[RIP_KEEP];
static uint32_t s_imp_seq;              /* the next ring's number */
static uint32_t s_sent[4];              /* per view: the next one to send */
static int s_sent_have[4];
static float s_view_cx, s_view_cz;      /* this view's sheet centre */

/* Bodies near the water (water_bodies): each character's last spot, height
 * against its water line, where it last left a trail, and the time it
 * has swum on the spot. */
#define BODIES 0x81u
#define BODY_NEAR 60.0f                 /* within this of the line */
#define BODY_TRAIL 6.0f                 /* a trail ring every this far */
#define BODY_JUMP 200.0f                /* moved this far: a warp, no trail */
/* The dips bodies make (radius, depth; world units): narrow and deep, so the
 * rings are short steep crests (a broad dip makes a long low swell that
 * hardly shows; 2026-11-28 sheets). The sheet's cells are 4 units. */
#define RING_SPLASH_R 8.0f              /* dropping in */
#define RING_SPLASH_A 6.0f
#define RING_UP_R 7.0f                  /* coming up from deep */
#define RING_UP_A 3.0f
#define RING_TRAIL_R 6.0f               /* moving at the line */
#define RING_TRAIL_A 1.0f
#define RING_BOB_R 6.0f                 /* swimming on the spot */
#define RING_BOB_A 0.6f
static struct {
    float x, z, rel, tx, tz, still;
    float above;                        /* the clock when last above its line */
    int have, inw, splashed;
    int deep;                           /* was below BODY_NEAR since */
} s_body[BODIES];
static float s_body_clock = -1.0f;

/* The world draw now running (game thread only). */
static int s_in_world;
static uint32_t s_view;
static int s_under;                     /* camera under water this view */
static int s_copies;                    /* copies in this view so far */
static int s_open;                      /* the water window is open */
static int s_pass_seen;                 /* the level's last pass ran this view */

/* RECOMP_WATER_LOG counts, every 10 s. */
static struct {
    uint32_t views, marked, closed_pass, closed_end, later, off, soft, under,
             no_tex;
    uint32_t spawns, no_ring, trails, splashes, ups, bobs, sent, too_far,
             rip_marks;
} s_n;
static uint32_t s_last_log, s_last_level = 0xFFFFFFFFu;
static int s_last_under = -1;

static uint32_t f2u(float f);

/* Light ripples (to-do 525): the strength in percent (< 0: not read yet) and
 * the values: ours, and the ones set for tuning (< 0: ours). First values,
 * for the user's look. */
static volatile float g_light = -1.0f;
static volatile float g_lighttune[WATER_LIGHT_VALUES] = {
    -1.0f, -1.0f, -1.0f, -1.0f
};
static const float s_light_own[WATER_LIGHT_VALUES] = {
    240.0f, 100.0f, 700.0f, 50.0f
};
static const float s_light_lo[WATER_LIGHT_VALUES] = {
    40.0f, 0.0f, 50.0f, 0.0f
};
static const float s_light_hi[WATER_LIGHT_VALUES] = {
    2000.0f, 1000.0f, 10000.0f, 100.0f
};
/* Levels under a roof: half as strong (user 2026-12-25). By their names
 * (room_reverb.c's rooms, and BladeBoardroom). Not the field: full strength,
 * a question on the review page. */
static const char *const s_indoor[] = {
    "BrontoCavern", "UBend", "HauntedHouse", "Bank", "BarnInside",
    "BoilerRoom", "ThroneRoom", "ThroneRoomExtended", "DogFishNursery",
    "BeeCavern", "TrainingCave", "VolcanoInside", "RaptorNest",
    "BrontoThroat", "RockSolid", "PooBoss", "PooCabin", "CogLand",
    "InsideSafe", "FlameTunnel", "LiftTunnel", "TankTunnel", "Lab",
    "WarBoss", "BladeBoardroom",
};
static uint32_t s_light_level = 0xFFFFFFFFu;    /* whose s_light_room is */
static int s_light_room;                /* 0 a fluid, 1 open sky, 2 indoors */

static long attach_ms(void)
{
    return (long)(clock() * 1000 / CLOCKS_PER_SEC);
}

/* Coloured fluids, per level (one kind each so far; from traces and step
 * 1's debug view, 2026-11-28): depth = world units (about a centimetre
 * each) of fluid that show 63 % of the game's look over the bed (as clear
 * water's 600), least = the game's look's least share anywhere, the
 * fluid's colour kept where it is thinnest. Ultra Clear: the depth x
 * ultra (WATER_FLUID_ULTRA, or 1: as Clear). A first version went over
 * to an opaque deep colour (depth, edge, darkness): murkier than the
 * original, the user turned it down (2026-11-28: UBend's pipe a dark
 * blob, the slime a flat picture).
 * The prune juice trough is shallow: at 150 the juice all but vanished
 * seen from above (its white floor showed), at 40 it stays purple, deeper
 * where deeper (Claude's pick from `_work\w055\out\fix\sheet_trough_*`;
 * the user: "looks good"), and Ultra Clear leaves it as Clear (user
 * 2026-11-28: "ultra clear is too clear" for the juice).
 * The user's look per fluid decides (2026-11-16: per fluid). */
typedef struct {
    uint32_t level;
    float v[WATER_FLUID_VALUES];        /* depth, least */
    float ultra;                        /* Ultra Clear's depth factor */
    const char *name;
} Fluid;
static const Fluid s_fluids[] = {
    { 0x00u, { 40.0f, 0.0f }, 1.0f, "prune juice" },               /* BullPaddock */
    { 0x10u, { 150.0f, 0.0f }, WATER_FLUID_ULTRA, "slime" },       /* BarnArena */
    { 0x17u, { 150.0f, 0.0f }, WATER_FLUID_ULTRA, "green pools" }, /* DogFishNursery */
    { 0x37u, { 150.0f, 0.0f }, WATER_FLUID_ULTRA, "gold sewage" }, /* UBend */
};
static const Fluid s_fluid_other = {
    0xFFFFFFFFu, { 150.0f, 0.0f }, WATER_FLUID_ULTRA, "a fluid"
};

static const Fluid *fluid_of(uint32_t level)
{
    size_t i;
    for (i = 0; i < sizeof s_fluids / sizeof s_fluids[0]; i++)
        if (s_fluids[i].level == level)
            return &s_fluids[i];
    return &s_fluid_other;
}

int water_level_fluid(uint32_t level)
{
    return fluid_of(level) != &s_fluid_other;
}

/* Value i (WATER_FLUID_*) set for tuning; < 0 or out of range: the level's
 * own again. least comes in percent. */
static void fluid_tune(int i, float v)
{
    static const float lo[WATER_FLUID_VALUES] = { 10.0f, 0.0f };
    static const float hi[WATER_FLUID_VALUES] = { 10000.0f, 100.0f };
    if (i < 0 || i >= WATER_FLUID_VALUES)
        return;
    if (!(v >= lo[i] && v <= hi[i]))
        g_ftune[i] = -1.0f;
    else
        g_ftune[i] = i == WATER_FLUID_LEAST ? v / 100.0f : v;
}

/* The fluid values in use in this level (tuning first, Ultra Clear's
 * depth factor for the fluid). */
static void fluid_now(uint32_t level, float out[WATER_FLUID_VALUES])
{
    const Fluid *f = fluid_of(level);
    int i;
    for (i = 0; i < WATER_FLUID_VALUES; i++)
        out[i] = g_ftune[i] >= 0.0f ? g_ftune[i] : f->v[i];
    if (g_ftune[0] < 0.0f && g_mode == WATER_ULTRA)
        out[0] *= f->ultra;
}

static void mode_read(void)
{
    if (g_mode < 0) {
        const char *e = getenv("RECOMP_WATER");
        int m = WATER_ORIGINAL;
        if (e && *e) {
            if (!_stricmp(e, "clear") || !strcmp(e, "1"))
                m = WATER_CLEAR;
            else if (!_stricmp(e, "ripples") || !strcmp(e, "2")) {
                m = WATER_CLEAR;        /* retired: clear with the ripples */
                if (g_ripples < 0 && !getenv("RECOMP_WATER_RIPPLES"))
                    g_ripples = 1;
            } else if (!_stricmp(e, "ultra") || !strcmp(e, "3"))
                m = WATER_ULTRA;
        }
        g_mode = m;
    }
    if (g_ripples < 0) {
        const char *e = getenv("RECOMP_WATER_RIPPLES");
        g_ripples = e && *e == '1';
    }
    if (s_mask < 0) {
        const char *e = getenv("RECOMP_WATER_MASK");
        s_mask = e && *e == '1';
    }
    if (s_kind < 0) {
        const char *e = getenv("RECOMP_WATER_KIND");
        s_kind = e && *e >= '1' && *e <= '3' ? *e - '0' : 0;
    }
    if (g_detail < 0) {
        const char *e = getenv("RECOMP_WATER_DETAIL");
        g_detail = e && (!_stricmp(e, "half") || !strcmp(e, "0")) ? 0 : 1;
    }
    if (g_depth < 0.0f) {
        const char *e = getenv("RECOMP_WATER_DEPTH");
        float v = e && *e ? (float)atof(e) : 0.0f;
        g_depth = v >= 10.0f && v <= 10000.0f ? v : 0.0f;
    }
    if (g_shore < 0.0f) {
        const char *e = getenv("RECOMP_WATER_SHORE");
        float v = e && *e ? (float)atof(e) : 0.0f;
        g_shore = v > 0.0f && v <= 100.0f ? v / 100.0f : 0.0f;
    }
    if (g_fluid < 0) {
        static const char *const names[WATER_FLUID_VALUES] = {
            "RECOMP_WATER_FLUID_DEPTH", "RECOMP_WATER_FLUID_LEAST",
        };
        const char *e = getenv("RECOMP_WATER_FLUID");
        int i;
        for (i = 0; i < WATER_FLUID_VALUES; i++) {
            const char *v = getenv(names[i]);
            if (v && *v)
                fluid_tune(i, (float)atof(v));
        }
        g_fluid = !(e && *e == '0');
    }
    if (g_flow < 0) {
        const char *e = getenv("RECOMP_WATER_FLOW");
        g_flow = !(e && *e == '0');
    }
    if (g_light < 0.0f) {
        const char *e = getenv("RECOMP_WATER_LIGHT");
        float v = e && *e ? (float)atof(e) : 0.0f;
        g_light = v > 0.0f ? (v < 100.0f ? v : 100.0f) : 0.0f;
    }
}

static float light_value(int i)
{
    return g_lighttune[i] >= 0.0f ? g_lighttune[i] : s_light_own[i];
}

/* The share of the strength this level gets. Game thread. */
static float light_share(uint32_t level)
{
    if (level != s_light_level) {
        const char *n = conker_WarpLevelName((int)level);
        size_t i;
        s_light_level = level;
        s_light_room = water_level_fluid(level) ? 0 : 1;
        for (i = 0; n && s_light_room
                    && i < sizeof s_indoor / sizeof s_indoor[0]; i++)
            if (!strcmp(n, s_indoor[i]))
                s_light_room = 2;
        /* The poo is no water either. */
        if (n && (!strcmp(n, "PooCabin") || !strcmp(n, "PooBoss")))
            s_light_room = 0;
    }
    return s_light_room == 2 ? light_value(WATER_LIGHT_INDOOR) / 100.0f
                             : (float)s_light_room;
}

/* The light ripples' strength here, 0..1; 0 with Water on Original. */
static float light_now(void)
{
    mode_read();
    if (g_mode < WATER_CLEAR || s_mask || !(g_light > 0.0f))
        return 0.0f;
    return g_light / 100.0f * light_share(MEM32(0x007FA1F8u));
}

void conker_SetWaterLight(float percent)
{
    mode_read();
    g_light = percent > 0.0f ? (percent < 100.0f ? percent : 100.0f) : 0.0f;
}

float conker_GetWaterLight(void)
{
    mode_read();
    return g_light;
}

void conker_SetWaterLightValue(int i, float v)
{
    if (i >= 0 && i < WATER_LIGHT_VALUES)
        g_lighttune[i] = v >= s_light_lo[i] && v <= s_light_hi[i] ? v : -1.0f;
}

float conker_GetWaterLightValues(float out[WATER_LIGHT_VALUES])
{
    int i;
    for (i = 0; i < WATER_LIGHT_VALUES; i++)
        out[i] = light_value(i);
    return light_share(MEM32(0x007FA1F8u));
}

/* The ripples' values in use: tuning first, else the mode's. */
static void flow_now(float out[WATER_FLOW_VALUES])
{
    const float *m = g_mode == WATER_ULTRA ? s_flow_ultra : s_flow_clear;
    int i;
    for (i = 0; i < WATER_FLOW_VALUES; i++)
        out[i] = g_flowtune[i] >= 0.0f ? g_flowtune[i] : m[i];
}

void conker_SetWaterFlow(int on)
{
    mode_read();
    g_flow = on != 0;
}

int conker_GetWaterFlow(void)
{
    mode_read();
    return g_flow;
}

void conker_SetWaterFlowValue(int i, float v)
{
    mode_read();
    if (i < 0 || i >= WATER_FLOW_VALUES)
        return;
    g_flowtune[i] = v >= s_flow_lo[i] && v <= s_flow_hi[i] ? v : -1.0f;
}

int conker_GetWaterFlowValues(float out[WATER_FLOW_VALUES])
{
    int i, set = 0;
    mode_read();
    flow_now(out);
    for (i = 0; i < WATER_FLOW_VALUES; i++)
        set |= (g_flowtune[i] >= 0.0f) << i;
    return set;
}

void conker_SetWaterDetail(int full)
{
    mode_read();
    g_detail = full != 0;
}

int conker_GetWaterDetail(void)
{
    mode_read();
    return g_detail;
}

/* The depth scale in use: the one set for tuning, else the mode's. */
static float depth_now(void)
{
    if (g_depth > 0.0f)
        return g_depth;
    return g_mode == WATER_ULTRA ? WATER_DEPTH_ULTRA : WATER_DEPTH_CLEAR;
}

void conker_SetWaterTuning(float depth, float shore, int view)
{
    mode_read();
    if (depth == 0.0f || (depth >= 10.0f && depth <= 10000.0f))
        g_depth = depth;
    if (shore >= 0.0f && shore <= 100.0f)
        g_shore = shore / 100.0f;
    if (view >= 0 && view <= 5)
        g_view = view;
}

void conker_GetWaterTuning(float *depth, float *shore, int *view)
{
    mode_read();
    *depth = depth_now();
    *shore = g_shore * 100.0f;
    *view = g_view;
}

void conker_SetWater(int mode)
{
    mode_read();
    if (mode == WATER_RIPPLES) {        /* retired: clear with the ripples */
        g_mode = WATER_CLEAR;
        g_ripples = 1;
    } else if (mode >= WATER_ORIGINAL && mode <= WATER_ULTRA) {
        g_mode = mode;
    }
}

void conker_SetWaterRipples(int on)
{
    mode_read();
    g_ripples = on != 0;
}

int conker_GetWaterRipples(void)
{
    mode_read();
    return g_ripples;
}

/* The ripples' values in use: tuning first, else the mode's. */
static void rip_now(float out[WATER_RIP_VALUES])
{
    const float *m = g_mode == WATER_ULTRA ? s_rip_ultra : s_rip_clear;
    int i;
    for (i = 0; i < WATER_RIP_VALUES; i++)
        out[i] = g_riptune[i] >= 0.0f ? g_riptune[i] : m[i];
}

void conker_SetWaterRippleValue(int i, float v)
{
    mode_read();
    if (i < 0 || i >= WATER_RIP_VALUES)
        return;
    g_riptune[i] = v >= s_rip_lo[i] && v <= s_rip_hi[i] ? v : -1.0f;
}

int conker_GetWaterRippleValues(float out[WATER_RIP_VALUES])
{
    int i, set = 0;
    mode_read();
    rip_now(out);
    for (i = 0; i < WATER_RIP_VALUES; i++)
        set |= (g_riptune[i] >= 0.0f) << i;
    return set;
}

/* The ripples are on for the marks (Clear / Ultra Clear, not the debug
 * tint). */
static int rip_on(void)
{
    mode_read();
    return g_ripples > 0 && g_mode >= WATER_CLEAR && !s_mask;
}

/* A ring recorded: numbered, kept for every view. */
static void imp_add(float x, float z, float r, float a)
{
    Imp *m = &s_imp[s_imp_seq % RIP_KEEP];
    m->x = x;
    m->z = z;
    m->r = r;
    m->a = a;
    s_imp_seq = (s_imp_seq + 1u) & RIP_SEQ_MASK;
}

static float u2f(uint32_t u)
{
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

void water_ring_spawn(uint32_t matrix, uint32_t a1, uint32_t a2, uint32_t a3,
                      uint32_t a4)
{
    static int said, every = -1;
    float x, y, z, s2, s3, r, a;

    if (!rip_on() || !matrix)
        return;
    if (a4 == 0xFFFFFFFFu) {            /* the game makes no ring then */
        s_n.no_ring++;
        return;
    }
    x = MEMF(matrix + 0x30u);
    y = MEMF(matrix + 0x34u);
    z = MEMF(matrix + 0x38u);
    s2 = u2f(a2);
    s3 = u2f(a3);
    if (!(x == x) || !(z == z))
        return;
    /* The game's ring grows from size a2 to a3 in a1 seconds (2026-11-28:
     * landing drops 0.5 s at 15-25, the floating things' 1 s from 4-10 to
     * 100, splashes 2.5 s from 15 to 30). The dip starts at its start size
     * (half of it as the radius) and is as deep as the ring gets wide: a
     * drop's small, the floating things' big rings bigger. */
    r = s2 == s2 && s2 > 0.0f ? s2 * 0.25f : 4.0f;
    r = r < 3.0f ? 3.0f : r > 8.0f ? 8.0f : r;
    a = s3 == s3 && s3 > 0.0f ? s3 / 100.0f * 2.0f : 0.5f;
    a = a < 0.2f ? 0.2f : a > 3.0f ? 3.0f : a;
    imp_add(x, z, r, a);
    s_n.spawns++;
    if (every < 0) {
        const char *e = getenv("RECOMP_WATER_RINGLOG");
        every = e && *e == '1';
    }
    if ((dev_log(DLOG_WATER) && said < 40) || every) {
        said++;
        fprintf(stderr, "[WATER] t=%ld ring at %.0f %.0f %.0f: args %g %g %g"
                " %08X (dip radius %.1f, depth %.2f; the view's player at"
                " %.0f %.0f)\n", attach_ms(), x, y, z, (double)u2f(a1),
                (double)s2, (double)s3, a4, r, a, s_view_cx, s_view_cz);
    }
}

/* The bodies near the water, once a game frame (the clock moved): a trail
 * every BODY_TRAIL units one moves within BODY_NEAR of its water line, a
 * splash as one drops in from above, a smaller one as one comes up from
 * deep, and a slow bob while Conker swims on the spot. By distance and
 * game time, so every frame rate leaves the same rings. */
static void water_bodies(void)
{
    const float clock = MEMF(0x007F9F4Cu);
    float dt;
    uint32_t arr = MEM32(0x0084A5F8u), i;

    if (!(clock == clock) || clock == s_body_clock)
        return;
    dt = s_body_clock >= 0.0f && clock > s_body_clock
         ? clock - s_body_clock : 0.0f;
    if (s_body_clock < 0.0f)            /* nobody was above a line yet */
        for (i = 0; i < BODIES; i++)
            s_body[i].above = -1e9f;
    s_body_clock = clock;
    if (!arr)
        return;
    for (i = 0; i < BODIES; i++) {
        const uint32_t c = arr + i * 0x6D0u;
        float line, x, y, z, rel, d;
        int at_line;                    /* within BODY_NEAR of its line */
        int inw;
        if (!MEM32(c + 0x64u)) {
            s_body[i].have = 0;
            s_body[i].above = -1.0f;
            s_body[i].inw = 0;
            continue;
        }
        line = MEMF(c + 0x228u);
        if (!(line > -9999.0f && line < 9999.0f)) {
            s_body[i].have = 0;
            continue;
        }
        x = MEMF(c + 0x78u);
        y = MEMF(c + 0x7Cu);
        z = MEMF(c + 0x80u);
        if (!(x == x && y == y && z == z))
            continue;
        rel = y - line;
        at_line = rel > -BODY_NEAR && rel < BODY_NEAR;
        inw = MEM8(c + 0x1B5u) == 1u;
        /* In: below the line within 0.6 s of being above it (a frame in
         * the air may have no line), or the swim starting (Conker's flag);
         * once until it is above again. */
        if (rel > 0.0f) {
            s_body[i].above = clock;
            s_body[i].splashed = 0;
        } else if (!s_body[i].splashed && rel > -400.0f
                   && ((clock - s_body[i].above < 0.6f
                        && clock >= s_body[i].above)
                       || (inw && !s_body[i].inw))) {
            imp_add(x, z, RING_SPLASH_R, RING_SPLASH_A);
            s_body[i].splashed = 1;
            s_n.splashes++;
        }
        s_body[i].inw = inw;
        if (rel < -BODY_NEAR)
            s_body[i].deep = 1;
        else if (rel > 0.0f)
            s_body[i].deep = 0;
        if (s_body[i].have) {
            float dx = x - s_body[i].x, dz = z - s_body[i].z;
            d = sqrtf(dx * dx + dz * dz);
            if (d > BODY_JUMP) {
                s_body[i].have = 0;
            } else {
                float tx = x - s_body[i].tx, tz = z - s_body[i].tz;
                if (s_body[i].deep && rel >= -45.0f && at_line) {
                    imp_add(x, z, RING_UP_R, RING_UP_A);        /* up */
                    s_body[i].deep = 0;
                    s_n.ups++;
                }
                if (!at_line) {
                    s_body[i].tx = x;
                    s_body[i].tz = z;
                    s_body[i].still = 0.0f;
                } else if (tx * tx + tz * tz >= BODY_TRAIL * BODY_TRAIL) {
                    imp_add(x, z, RING_TRAIL_R, RING_TRAIL_A);  /* trail */
                    s_body[i].tx = x;
                    s_body[i].tz = z;
                    s_body[i].still = 0.0f;
                    s_n.trails++;
                } else if (MEM8(c + 0x1B5u) == 1u) {
                    s_body[i].still += dt;              /* swimming still */
                    if (s_body[i].still >= 0.8f) {
                        imp_add(x, z, RING_BOB_R, RING_BOB_A);
                        s_body[i].still = 0.0f;
                        s_n.bobs++;
                    }
                }
            }
        }
        if (!s_body[i].have) {
            s_body[i].tx = x;
            s_body[i].tz = z;
            s_body[i].still = 0.0f;
        }
        s_body[i].x = x;
        s_body[i].z = z;
        s_body[i].rel = rel;
        s_body[i].have = 1;
    }
}

/* The render camera's rows from a camera-space point to world x (rx) and z
 * (rz): view_eye.c. ry (may be NULL): world y's row without the camera's
 * own height, which for this orthonormal matrix is the world's up in that
 * camera space (step 6). 0 when there is no camera. */
static int view_rows(float rx[4], float rz[4], float ry[3])
{
    float y[4];

    if (!view_eye_rows(rx, y, rz))
        return 0;
    if (ry)
        memcpy(ry, y, 3 * sizeof y[0]);
    return 1;
}

/* This view's sheet centre: the player its camera follows, else the
 * camera itself (rx[3], rz[3]: the world spot of the camera). */
static void view_centre(const float rx[4], const float rz[4])
{
    uint32_t cams = MEM32(0x008470DCu), chr;

    s_view_cx = rx[3];
    s_view_cz = rz[3];
    chr = cams && s_view < 4u ? MEM32(cams + s_view * 0x770u + 0x3E0u) : 0u;
    if (chr) {
        float x = MEMF(chr + 0x78u), z = MEMF(chr + 0x80u);
        if (x == x && z == z && fabsf(x) < 1e6f && fabsf(z) < 1e6f) {
            s_view_cx = x;
            s_view_cz = z;
        }
    }
}

int water_rings_mark(uint32_t prm[WATER_PARAMS])
{
    const uint32_t v = s_view & 3u;
    uint32_t first, n = 0;

    if (!rip_on())
        return 0;
    if (!s_sent_have[v]) {
        s_sent[v] = s_imp_seq;          /* from now on */
        s_sent_have[v] = 1;
    }
    if (((s_imp_seq - s_sent[v]) & RIP_SEQ_MASK) > RIP_KEEP)
        s_sent[v] = (s_imp_seq - RIP_KEEP) & RIP_SEQ_MASK;     /* lost */
    first = s_sent[v];
    memset(prm, 0, WATER_PARAMS * sizeof prm[0]);
    prm[1] = f2u(s_view_cx);
    prm[2] = f2u(s_view_cz);
    while (s_sent[v] != s_imp_seq && n < 13u) {
        const Imp *m = &s_imp[s_sent[v] % RIP_KEEP];
        float dx = m->x - s_view_cx, dz = m->z - s_view_cz;
        uint32_t w = 0;
        if (fabsf(dx) <= RIP_REACH && fabsf(dz) <= RIP_REACH) {
            int ix = (int)floorf(dx + 0.5f), iz = (int)floorf(dz + 0.5f);
            int rc = (int)(m->r * 0.5f + 0.5f) - 1;
            int ac = (int)(sqrtf(m->a / 8.0f) * 31.0f + 0.5f);
            rc = rc < 0 ? 0 : rc > 31 ? 31 : rc;
            ac = ac < 0 ? 0 : ac > 31 ? 31 : ac;
            w = ((uint32_t)ix & 0x7FFu) | ((uint32_t)iz & 0x7FFu) << 11
              | (uint32_t)rc << 22 | (uint32_t)ac << 27;
            s_n.sent++;
        } else {
            s_n.too_far++;              /* sent with no dip: its number */
        }
        prm[3 + n++] = w;
        s_sent[v] = (s_sent[v] + 1u) & RIP_SEQ_MASK;
    }
    if (!n)
        return 0;
    prm[0] = v | n << 2 | first << 8;
    return 1;
}

int water_ripples_mark(uint32_t prm[WATER_PARAMS])
{
    float rx[4], rz[4], rp[WATER_RIP_VALUES];

    if (!rip_on() || !view_rows(rx, rz, NULL))
        return 0;
    rip_now(rp);
    memset(prm, 0, WATER_PARAMS * sizeof prm[0]);
    prm[0] = f2u(rx[0]);
    prm[1] = f2u(rx[1]);
    prm[2] = f2u(rx[2]);
    prm[3] = f2u(rx[3]);
    prm[4] = f2u(rz[0]);
    prm[5] = f2u(rz[1]);
    prm[6] = f2u(rz[2]);
    prm[7] = f2u(rz[3]);
    prm[8] = f2u(s_view_cx);
    prm[9] = f2u(s_view_cz);
    prm[10] = MEM32(0x007F9F4Cu);                       /* game clock */
    prm[11] = f2u(rp[WATER_RIP_BEND] / 100.0f);
    prm[12] = f2u(rp[WATER_RIP_FADE]);
    prm[13] = f2u(rp[WATER_RIP_SPEED]);
    prm[14] = (s_view & 3u) | (g_view == 4 ? 0x100u : 0u)
            | ((uint32_t)rp[WATER_RIP_SHADE] & 0xFFu) << 16
            | ((uint32_t)rp[WATER_RIP_SPARKLE] & 0xFFu) << 24;
    prm[15] = f2u(rp[WATER_RIP_SIZE] / 100.0f);
    s_n.rip_marks++;
    return 1;
}

int conker_GetWater(void)
{
    mode_read();
    return g_mode;
}

void conker_SetWaterFluid(int on)
{
    mode_read();
    g_fluid = on != 0;
}

int conker_GetWaterFluid(void)
{
    mode_read();
    return g_fluid;
}

void conker_SetWaterFluidValue(int i, float v)
{
    mode_read();
    fluid_tune(i, v);
}

int conker_GetWaterFluidValues(float out[WATER_FLUID_VALUES],
                               const char **name)
{
    uint32_t level = MEM32(0x007FA1F8u);
    int i, set = 0;

    mode_read();
    fluid_now(level, out);
    if (name)
        *name = fluid_of(level)->name;
    for (i = 0; i < WATER_FLUID_VALUES; i++)
        set |= (g_ftune[i] >= 0.0f) << i;
    return set;
}

void conker_SetWaterMask(int on)
{
    mode_read();
    s_mask = on != 0;
}

int conker_GetWaterMask(void)
{
    mode_read();
    return s_mask;
}

void conker_SetWaterUnder(int on)
{
    g_under = on != 0;
}

int conker_GetWaterUnder(void)
{
    return g_under;
}

/* The kind every water batch of a level gets (0: the runtime's rule).
 * None of our own yet: a level whose water the rule gets wrong gets one. */
static uint32_t level_kind(uint32_t level)
{
    (void)level;
    return WATER_KIND_RULE;
}

static uint32_t f2u(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return u;
}

static void log_tick(void)
{
    uint32_t now = (uint32_t)GetTickCount64();

    if (!dev_log(DLOG_WATER))
        return;
    if (now - s_last_log < 10000u)
        return;
    if (s_last_log)
        fprintf(stderr, "[WATER] t=%ld last 10 s (%s%s): %u views, %u copies"
                " marked (windows closed after the level's last pass %u, at"
                " the world draw's end %u), %u later copies left alone; not"
                " marked: %u off, %u software renderer, %u camera under water,"
                " %u no copy texture\n", attach_ms(),
                g_mode == WATER_ULTRA ? "ultra clear"
                : g_mode == WATER_CLEAR ? "clear" : "original",
                s_mask ? ", debug view" : "", s_n.views, s_n.marked,
                s_n.closed_pass, s_n.closed_end, s_n.later, s_n.off, s_n.soft,
                s_n.under, s_n.no_tex);
    if (s_last_log && (s_n.rip_marks || s_n.spawns))
        fprintf(stderr, "[WATER] t=%ld ripples: %u ripples marks; rings: %u"
                " from the game (%u asked without a ring), %u trails, %u"
                " splashes in, %u coming up, %u bobs; %u sent to views, %u"
                " too far from a view's sheet\n", attach_ms(), s_n.rip_marks,
                s_n.spawns, s_n.no_ring, s_n.trails, s_n.splashes, s_n.ups,
                s_n.bobs, s_n.sent, s_n.too_far);
    memset(&s_n, 0, sizeof s_n);
    s_last_log = now;
}

void water_world_begin(uint32_t view)
{
    uint32_t cams = MEM32(0x008470DCu), cam, level = MEM32(0x007FA1F8u);

    mode_read();
    s_in_world = 1;
    s_view = view;
    cam = cams && view < 4u ? MEM32(cams + view * 0x770u + 4u) : 0u;
    s_under = cam && MEM8(cam + 0x8C2u) == 1u;
    s_copies = 0;
    s_open = 0;
    s_pass_seen = 0;
    view_eye_want(VIEW_EYE_CAUSTICS, light_now() > 0.0f);
    s_n.views++;
    if (dev_log(DLOG_WATER)) {
        if (level != s_last_level) {
            uint32_t tex = MEM32(0x00847194u);
            float fv[WATER_FLUID_VALUES];
            fluid_now(level, fv);
            fprintf(stderr, "[WATER] t=%ld level 0x%02X: mesh buckets %04X, the"
                    " game's copy texture %08X (data %08X), kind %u%s; %s:"
                    " depth %.0f, least %.0f %%%s\n",
                    attach_ms(), level, MEM16(0x0076FE04u),
                    tex, tex ? MEM32(tex + 4u) : 0u,
                    s_kind ? (uint32_t)s_kind : level_kind(level),
                    s_kind ? " (RECOMP_WATER_KIND)" : "",
                    fluid_of(level)->name, fv[0], fv[1] * 100.0f,
                    g_fluid ? "" : " (fluids left as drawn)");
            s_last_level = level;
        }
        if (view == 0u && s_under != s_last_under) {
            if (s_last_under >= 0)
                fprintf(stderr, "[WATER] t=%ld camera %s\n", attach_ms(),
                        s_under ? "under water (original kept)"
                                : "above water");
            s_last_under = s_under;
        }
    }
}

int water_world_end(void)
{
    int close = s_open;

    if (close)
        s_n.closed_end++;
    s_open = 0;
    s_in_world = 0;
    log_tick();
    return close;
}

int water_copy_mark(int gpu, uint32_t prm[WATER_COPY_PARAMS])
{
    uint32_t tex, cam, level;

    if (!s_in_world)
        return 0;                       /* game_draw's own copy */
    if (s_copies++ || s_pass_seen) {
        s_n.later++;
        return 0;
    }
    mode_read();
    if (g_mode == WATER_ORIGINAL && !s_mask) {
        s_n.off++;
        return 0;
    }
    if (!gpu) {
        s_n.soft++;
        return 0;
    }
    if (s_under) {
        s_n.under++;
        return 0;
    }
    tex = MEM32(0x00847194u);
    if (!tex || !MEM32(tex + 4u)) {
        s_n.no_tex++;
        return 0;
    }
    cam = MEM32(0x0084B868u);
    level = MEM32(0x007FA1F8u);
    memset(prm, 0, WATER_COPY_PARAMS * sizeof prm[0]);
    prm[0] = MEM32(tex + 4u);
    prm[1] = (g_mode >= WATER_CLEAR ? WATER_F_CLEAR : 0u)
           | (s_view ? WATER_F_VIEW : 0u) | (s_mask ? WATER_F_MASK : 0u)
           | (g_detail ? 0u : WATER_F_HALF);
    prm[2] = MEM32(0x0076F7ACu);                        /* near */
    prm[3] = MEM32(0x0076F7B0u);                        /* far */
    prm[4] = cam ? MEM32(cam + 0x90u) : f2u(1.0f);      /* m00 */
    prm[5] = cam ? MEM32(cam + 0xA4u) : f2u(1.0f);      /* m11 */
    prm[6] = MEM32(0x007F9F4Cu);                        /* game clock */
    prm[7] = f2u(depth_now());                          /* depth scale */
    prm[8] = f2u(g_shore);                              /* the least share */
    prm[9] = g_view < 4 ? (uint32_t)g_view : 0u;       /* 4: the rings',
                                                         * 5: the light's */
    prm[19] = f2u(light_now());                         /* light ripples */
    prm[20] = f2u(light_value(WATER_LIGHT_SIZE));
    prm[21] = f2u(light_value(WATER_LIGHT_SPEED) / 100.0f);
    prm[22] = g_view == 5 ? 1u : 0u;
    if (g_fluid && g_mode >= WATER_CLEAR) {
        float fv[WATER_FLUID_VALUES];
        fluid_now(level, fv);
        prm[10] = f2u(fv[WATER_FLUID_DEPTH]);           /* fluids: depth */
        prm[11] = f2u(fv[WATER_FLUID_LEAST]);           /* least share */
    }
    if (g_flow && g_mode >= WATER_CLEAR) {              /* ripples (step 5) */
        float fl[WATER_FLOW_VALUES];
        flow_now(fl);
        prm[12] = f2u(fl[WATER_FLOW_A] / 100.0f);
        prm[13] = f2u(fl[WATER_FLOW_B] / 100.0f);
        prm[14] = ((uint32_t)fl[WATER_FLOW_SIZE_A] & 0xFFFu)
                | ((uint32_t)fl[WATER_FLOW_SIZE_B] & 0xFFFu) << 12
                | ((uint32_t)fl[WATER_FLOW_SHADE] & 0xFFu) << 24;
        prm[9] |= ((uint32_t)fl[WATER_FLOW_SPARKLE] & 0xFFu) << 8
                | ((uint32_t)fl[WATER_FLOW_SPEED] & 0xFFFu) << 16;
    }
    prm[15] = s_kind ? (uint32_t)s_kind : level_kind(level);
    {
        float rx[4], rz[4], ry[3];
        int rows = view_rows(rx, rz, ry);
        if (rows && g_under) {          /* the view from under water (step 6) */
            prm[16] = f2u(ry[0]);
            prm[17] = f2u(ry[1]);
            prm[18] = f2u(ry[2]);
        }
        if (rip_on()) {                 /* ripples (step 4) */
            water_bodies();
            if (rows)
                view_centre(rx, rz);
            prm[1] |= WATER_F_RIPPLES;
        }
    }
    s_open = 1;
    s_n.marked++;
    return 1;
}

int water_light_mark(int gpu, uint32_t prm[WATER_LIGHT_PARAMS])
{
    const float s = light_now();
    uint32_t cams = MEM32(0x008470DCu), cam, chr;
    float line = -10000.0f;

    if (!s_in_world || !s_under || !gpu || !(s > 0.0f) || !cams
        || s_view >= 4u)
        return 0;
    /* The water line of the character the view follows; without one (he is
     * not over water) the camera's own (+0x15C, conker-notes). */
    cam = cams + s_view * 0x770u;
    chr = MEM32(cam + 0x3E0u);
    if (chr)
        line = MEMF(chr + 0x228u);
    if (!(line > -9999.0f && line < 9999.0f) && MEM32(cam + 4u))
        line = MEMF(MEM32(cam + 4u) + 0x15Cu);
    if (!(line > -9999.0f && line < 9999.0f))
        return 0;
    prm[0] = MEM32(0x007F9F4Cu);                        /* game clock */
    prm[1] = f2u(s);
    prm[2] = f2u(light_value(WATER_LIGHT_SIZE));
    prm[3] = f2u(light_value(WATER_LIGHT_SPEED) / 100.0f);
    prm[4] = f2u(line);
    prm[5] = f2u(light_value(WATER_LIGHT_REACH));
    return 1;
}

int water_pass_end(uint32_t pass)
{
    if (pass != 2u || !s_in_world)
        return 0;
    s_pass_seen = 1;
    if (!s_open)
        return 0;
    s_open = 0;
    s_n.closed_pass++;
    return 1;
}
