/*
 * Diving in a custom map's water "To swim in" (branch worktree-berri-research only; docs/research/berri/plans/swimming.md, "Diving").
 *
 * The user, 2026-12-29: "Lets try getting this working for multiplayer. The multiplayers normal crouch/position change binds and jump
 * binds should work." In a match the game keeps everybody at the surface: its own dive asks for the story in about ten places and has
 * one set of springs for one player. So a class stays in the surface's swim (character +0x1B5 = 1, no air to run out of) and only his
 * height is ours: crouch held takes him down, jump held up, neither leaves him where he is. Three places in recomp_manual.c:
 *
 *   sub_002E0640  the water line +0x228 (dive_line): the probe looks for water from 85 above him down and loses it when he is deeper;
 *                 the game's own field for a line given from elsewhere, +0x230, is the surface over him for the call.
 *   sub_002D45D0  the swim's step (diver_step_begin / diver_step_end): its lift to the surface taken back, our step instead. For somebody at
 *                 another PC only the first half: his packets say how high he is, and every PC works out the swim by itself.
 *   the camera    (dive_camera): the byte that stops the eye at the water is off while its player dives.
 *
 * RECOMP_DIVE=0 = nobody dives; RECOMP_DIVE_LOG=1 = a line a second. And the user's rule of 2026-12-25, "Guns should not be usable when
 * in the water anyway. Only melee weapons (the sword and dagger) should be usable in water.": dive_no_guns.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#include "recomp_types.h"
#include "cheats.h"
#include "custom_maps.h"
#include "dive.h"
#include "net_rules.h"
#include "swim_bots.h"

#define SLOTS       16                          /* a match's players; online one of this PC can be any of them */
#define PLAYERS     4                           /* of this PC: the pad records' numbers */
#define SLOT_OF     0x00849894u                 /* u8 [player]: this PC's pad, 0xFD a bot, 0xFE somebody else's */
#define PADS        0x00763260u                 /* 0x1B0 a pad record */
#define DT          0x007FA21Cu                 /* the frame's length in seconds */
#define STEP        0x007FDB8Cu                 /* the frame's length, 1 = a 30th */
#define SPEED       12.0f                       /* a 30th: 360 a second, a little slower than swimming along */
#define BED         30.0f                       /* so far over the ground he stays */
#define FLOAT_AT    46.0f                       /* a swimmer's place under the surface */

/* Air (the user 2026-12-29: "Please add an underwater oxygen timer for multiplayer. Make it so if you run out of oxygen, it starts draining your health bar.
 * Oxygen gets restored when you breach the surface."): so many seconds under water, then a full health bar goes in DRAIN seconds, whatever the class has.
 * Each PC counts for its own players, whose energy it keeps; the others hear it from there, as of any hurt. RECOMP_DIVE_AIR=<seconds> for tests. */
#define AIR         20.0f
#define DRAIN       10.0f

static struct { int down; float vy, air, debt, full, drain; uint32_t last; } s_d[SLOTS];       /* full: this water's air, 0 = it never runs out */
static struct { float y; int under; } s_far[SLOTS];         /* a diver at another PC: how high his last report has him */
static struct { volatile float part; volatile uint32_t at; } s_air[PLAYERS];    /* for the picture: what is left, 0 to 1, and when that was */
static volatile int s_views;                    /* players at this PC */

static float air_full(void)
{
    static float v;
    if (v <= 0.0f) {
        const char *e = getenv("RECOMP_DIVE_AIR");
        v = e && atof(e) > 0.0 ? (float)atof(e) : AIR;
    }
    return net_rules_cheats_ok() ? v : AIR;     /* (nobody brings more air into somebody's game) */
}

static int on(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("RECOMP_DIVE");
        v = !(e && *e == '0');
    }
    return v;
}

static int ok(uint32_t v) { return v >= 0x10000u && v < 0x84000000u; }

/* This PC's player number of a character, -1 none (a bot, somebody at another PC). */
static int mine(uint32_t c)
{
    const uint32_t p = MEM16(c + 0x60u);
    return p < SLOTS && MEM8(SLOT_OF + p) < PLAYERS ? (int)p : -1;
}

static int far_away(uint32_t c)
{
    const uint32_t ctl = MEM32(c + 0x568u);
    return ok(ctl) && MEM32(ctl + 0xBCu) == 2u;
}

/* Which of this PC's players he is, 0 first: whose part of a split screen. */
static int view_of(int p)
{
    const int pad = MEM8(SLOT_OF + (uint32_t)p);
    int q, before = 0, all = 0;
    for (q = 0; q < SLOTS; q++)
        if (MEM8(SLOT_OF + (uint32_t)q) < PLAYERS) {
            all++;
            before += MEM8(SLOT_OF + (uint32_t)q) < pad;
        }
    s_views = all;
    return before < PLAYERS ? before : 0;
}

static void air_show(int p)
{
    const int v = view_of(p);
    if (s_d[p].full <= 0.0f)
        return;                                 /* nothing to count: no bubbles */
    s_air[v].part = s_d[p].air / s_d[p].full;
    s_air[v].at = GetTickCount();
}

/* One step under water. 1 = he has drowned. */
static int air_step(uint32_t c, int p, float step)
{
    s_d[p].last = GetTickCount();
    if (net_rules_cheats_ok() && cheats_active() & (CHEAT_BIT(CHEAT_GOD) | CHEAT_BIT(CHEAT_OXYGEN)))
        s_d[p].air = s_d[p].full;
    if (s_d[p].full <= 0.0f)
        return 0;
    s_d[p].air = fmaxf(0.0f, s_d[p].air - step / 30.0f);
    air_show(p);
    if (s_d[p].air > 0.0f)
        return 0;
    if (s_d[p].debt == 0.0f)
        fprintf(stderr, "[DIVE] player %d has no air left, energy %d of %d\n", p, (int16_t)MEM16(c + 0x3AEu), (int16_t)MEM16(c + 0x3B0u));
    s_d[p].debt += (float)(int16_t)MEM16(c + 0x3B0u) / s_d[p].drain * step / 30.0f + 1e-6f;
    while (s_d[p].debt >= 1.0f) {
        s_d[p].debt -= 1.0f;
        if ((int16_t)MEM16(c + 0x3AEu) <= 1) {
            fprintf(stderr, "[DIVE] player %d drowns\n", p);
            s_d[p].down = 0;
            s_d[p].debt = 0.0f;
            s_d[p].last = 0;
            cmap_drown(c);
            return 1;
        }
        MEM16(c + 0x3AEu) = (uint16_t)(MEM16(c + 0x3AEu) - 1u);
    }
    return 0;
}

/* What the picture shows for this PC's view `v` (any thread): 1 = a player under water, or just up again; *part of his air is left. */
int dive_air(int v, float *part, int *views)
{
    if (v < 0 || v >= PLAYERS || !s_air[v].at || GetTickCount() - s_air[v].at > 700u)
        return 0;
    *part = s_air[v].part;
    *views = s_views;
    return 1;
}

int dive_line(uint32_t c, int *kept)
{
    float top;
    if (!ok(c) || !((on() && cmap_swim_top(c, &top)) || swim_bot_top(MEM16(c + 0x60u), &top)) || !(MEMF(c + 0x7Cu) < top - 60.0f))        /* (or a bot that fell deep in) */
        return 0;
    *kept = MEM16(c + 0x230u);
    MEM16(c + 0x230u) = (uint16_t)(int16_t)floorf(top);
    return 1;
}

void dive_line_back(uint32_t c, int kept) { MEM16(c + 0x230u) = (uint16_t)kept; }

float diver_step_begin(uint32_t c) { return ok(c) ? MEMF(c + 0x7Cu) : 0.0f; }

/* Divers at other PCs: the swim's step here would lift them, so it is taken back whole (diver_step_end), and with it went the game's own way from where he
 * stood to where his report has him: he hung up to 250 behind (from there the game jumps) for as long as he kept still. So his height follows the reports here.
 * As ladders_remote; the machine's entry and the place still to make up: docs/research/mp/netpos-addresses.md. */
void divers_remote(void)
{
    const uint32_t chars = MEM32(0x0084A5F8u);
    const int machines = (int8_t)MEM8(0x00864EC1u);
    int m, j;
    if (!on() || !ok(chars) || !MEM8(0x007819D5u) || MEM32(0x00863D08u) != 3u || !cmap_armed()) {
        memset(s_far, 0, sizeof s_far);
        return;
    }
    for (m = 0; m < machines && m < 15; m++)
        for (j = 0; j < 2; j++) {
            const uint32_t e = 0x00864EC8u + 0xA50u * (uint32_t)m, s = e + 0x2A0u + 0x12Cu * (uint32_t)j, p = MEM32(e + 0xA3Cu + 4u * (uint32_t)j);
            const uint32_t c = chars + 0x6D0u * p;
            float top;
            if (MEM32(e + 0x75Cu) != 3u || !(MEM8(e + 0x758u) & 1u << j) || p >= SLOTS)
                continue;
            if (!MEM8(c + 0x64u) || !far_away(c) || MEM8(SLOT_OF + p) == 0xFDu || !cmap_swim_top(c, &top)) {
                s_far[p].under = 0;
                continue;
            }
            if (MEM8(s + 0x6Cu) <= 1u) {        /* a report has just come */
                s_far[p].y = MEMF(c + 0x7Cu) + MEMF(s + 0x14u);
                s_far[p].under = s_far[p].y < top - 60.0f;
            }
            if (s_far[p].under) {
                const float y = MEMF(c + 0x7Cu);
                MEMF(c + 0x7Cu) = y + (s_far[p].y - y) * 0.35f;
                MEMF(s + 0x14u) = 0.0f;
            }
        }
}

int diver_step_end(uint32_t c, float y0)
{
    static unsigned said;
    const float step = MEMF(STEP);
    const int p = ok(c) ? mine(c) : -1;
    uint32_t ctl, rec;
    float top, want, y, low;
    int down, up;
    if (!on() || !ok(c))
        return 0;
    ctl = MEM32(c + 0x568u);
    if (!ok(ctl) || !cmap_swim_top(c, &top)) {
        if (p >= 0)
            s_d[p].down = 0;
        return 0;
    }
    if (far_away(c)) {
        const uint32_t q = MEM16(c + 0x60u);
        if (q >= SLOTS || !s_far[q].under)      /* (up again: the game's own swim takes him to the surface) */
            return 0;
        MEMF(c + 0x7Cu) = y0;
        MEMF(ctl + 0x28u) = 0.0f;
        return 1;
    }
    if (p < 0)
        return 0;
    rec = PADS + 0x1B0u * (uint32_t)p;
    down = MEM32(rec + 0x170u) != 0;
    up = MEM32(rec + 0x70u) != 0;
    low = MEMF(c + 0x294u) + BED;
    if (!s_d[p].down) {
        if (!down || low > top - 60.0f)         /* (too shallow to go under) */
            return 0;
        s_d[p].down = 1;
        s_d[p].vy = 0.0f;
        if (!s_d[p].last || GetTickCount() - s_d[p].last > 500u) {      /* (the water lost and found again for a moment under it is no breath) */
            float own[2];                       /* the water's own ("air=", "drain=" in the map) */
            cmap_swim_air(c, own);
            s_d[p].full = own[0] >= 0.0f ? own[0] : air_full();
            s_d[p].drain = own[1] > 0.0f ? own[1] : DRAIN;
            s_d[p].air = s_d[p].full;
            s_d[p].debt = 0.0f;
        }
        fprintf(stderr, "[DIVE] player %d goes under at %.0f %.0f %.0f, the surface at %.0f, the bed at %.0f\n", p, (double)MEMF(c + 0x78u), (double)y0,
                (double)MEMF(c + 0x80u), (double)top, (double)(low - BED));
    }
    want = down == up ? 0.0f : down ? -SPEED : SPEED;
    s_d[p].vy += (want - s_d[p].vy) * (1.0f - powf(0.72f, step));
    y = y0 + s_d[p].vy * step;
    if (y < low) {                              /* the bed: also when it rises under him */
        y = low;
        s_d[p].vy = 0.0f;
    }
    if (y >= top - FLOAT_AT || (!down && y > top - FLOAT_AT - 6.0f)) {
        s_d[p].down = 0;                        /* up again: the game's own swim goes on from here */
        s_d[p].last = 0;                        /* a breath: all of his air is back */
        s_d[p].air = s_d[p].full;
        air_show(p);
        fprintf(stderr, "[DIVE] player %d is at the surface again\n", p);
        MEMF(c + 0x7Cu) = fminf(y, top - FLOAT_AT);
        return 1;
    }
    MEMF(c + 0x7Cu) = y;
    MEMF(c + 0xD0u) = MEMF(c + 0xD4u) = 0.0f;
    MEMF(ctl + 0x28u) = 0.0f;
    MEM16(c + 0x1B8u) = 0;                      /* the story's own count of his air: ours instead */
    if (air_step(c, p, step))
        return 1;
    if (getenv("RECOMP_DIVE_LOG") && said++ % 60u == 0u)
        fprintf(stderr, "[DIVE] player %d at %.0f (surface %.0f, bed %.0f), line %.0f, in water %d\n", p, (double)y, (double)top, (double)(low - BED),
                (double)MEMF(c + 0x228u), MEM8(c + 0x1B5u));
    return 1;
}

/* A single-player map's own air (its line "air <seconds> [<seconds a full health lasts>]", 0 = it never runs out). The story counts +0x1B8 up while he is
 * under, 60 a second; past 0x10E0 + 120 a piece of his energy goes and 60 come off, so 74 s and then a piece a second. The count is written so that this
 * comes when the map says: his breaths and his face with the bubbles go by it too. After the swim's step. */
int (*dive_map_air)(float *air, float *drain);

void dive_story_air(uint32_t c)
{
    static float under, owed;
    float air, drain, dt = MEMF(DT);
    if (!ok(c) || c != MEM32(0x0084A5F8u) || !dive_map_air || !dive_map_air(&air, &drain))
        return;
    if (MEM16(c + 0x1B8u) == 0u || !MEM8(c + 0x1B5u)) {
        under = owed = 0.0f;
        return;
    }
    if (dt > 0.0f && dt < 0.5f)
        under += dt;
    if (air <= 0.0f)
        MEM16(c + 0x1B8u) = 1u;
    else if (under < air)
        MEM16(c + 0x1B8u) = (uint16_t)(1.0f + under / air * 0x10DFu);
    else {
        owed += dt > 0.0f && dt < 0.5f ? dt : 0.0f;
        if (owed >= drain / 6.0f) {
            owed -= drain / 6.0f;
            MEM16(c + 0x1B8u) = 0x10E0u + 121u;
        } else
            MEM16(c + 0x1B8u) = 0x10E0u + 61u;
    }
}

int dive_is_under(uint32_t c)
{
    const int p = ok(c) ? mine(c) : -1;
    return p >= 0 && s_d[p].down;
}

uint32_t dive_camera(uint32_t ctl)
{
    uint32_t follows, c;
    if (!on() || !ok(ctl) || !MEM8(ctl + 0x198u) || !ok(follows = MEM32(ctl + 0x8E8u)) || !ok(c = MEM32(follows + 0x3E0u)) || !dive_is_under(c))
        return 0;
    MEM8(ctl + 0x198u) = 0;
    return ctl;
}

/* A stroke in the water. The game puts every weapon away while he swims (0x002F3B70 -> 0x002F48A0 with its put-away flag, so ctl +0xA0 and
 * +0x1F8 are 0 and the sword's own step 0x00322120 never runs). So it is ours: the slash's clip over the right arm alone (the layer the game
 * draws a weapon with on the run, 0x00319BC0), the blade in the hand meanwhile (ctl +0x1F8 = 2, +0x300 its descriptor: what 0x0007D060 asks),
 * and the attack's number and time (+0x1D8, +0x224) that the clip's key 0x00302C90 sets on land: the movement's end 0x002D8A5B then does the hit. */
#define STROKE      0.40f
#define COMBO       0.50f                       /* so soon after one the next of the three */
extern void sub_00319B50(void);
extern void sub_002F1BD0(void);
extern void sub_00021840(void);
static struct { float left, since; int n, shown; uint32_t desc, was; } s_st[SLOTS];

static void push(uint32_t v) { g_esp -= 4u; MEM32(g_esp) = v; }

static void stroke(uint32_t c, uint32_t slot, uint32_t id)
{
    const int p = mine(c);
    const uint32_t ctl = MEM32(c + 0x568u), recs = MEM32(slot + 0x1Cu), type = MEM32(c + 0x74u);
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx, r_esi = g_esi, r_edi = g_edi, r_esp = g_esp;
    uint32_t mode, clips, clip;
    if (p < 0 || !ok(ctl) || !ok(recs) || !ok(type) || s_st[p].left > 0.0f)
        return;
    mode = recs + 0xD8u * MEM32(slot + 8u);
    if (MEM32(mode + 0x14u) != 0x12u && MEM32(mode + 0x14u) != 8u)      /* the sword's attack, the dagger's stab: not the shield, not the throw */
        return;
    s_st[p].n = s_st[p].since < COMBO ? (s_st[p].n + 1) % 3 : 0;
    clip = (id == 5u ? 0x507u : 0x3F8u) + (uint32_t)s_st[p].n;
    clips = MEM32(type + 0x50u);
    s_st[p].left = STROKE;
    s_st[p].since = 0.0f;
    s_st[p].desc = MEM32(mode + 0x2Cu);
    MEMF(c + 0x224u) = 6.0f;                    /* 30ths */
    MEM8(c + 0x1D8u) = (uint8_t)((id == 5u ? 25 : 29) + s_st[p].n);     /* attacks 24.. the dagger's, 28.. the sword's, + 1 */
    MEM8(c + 0x215u) = 0;
    if (ok(clips) && ok(MEM32(clips + 12u * clip))) {
        g_edi = c;                              /* the right arm's bones, looked up once */
        push(0);
        sub_00319B50();
        g_esp = r_esp;
        push(0x0074A0A0u); push(4u); push(1u); push(0u);
        push(0x3DCCCCCDu);                      /* the layer comes and goes in 0.1 s */
        push(3u); push(1u);
        push(0x3DCCCCCDu);                      /* from the stroke before into this one */
        push(0x3FB33333u);                      /* 1.4 times, as on land */
        push(c);
        push(0);
        g_ebx = clip;
        sub_002F1BD0();
        g_esp = r_esp;
    }
    g_eax = c;                                  /* the weapon's sound */
    push(0xBF800000u); push(0x16u); push(0);
    sub_00021840();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx; g_esi = r_esi; g_edi = r_edi; g_esp = r_esp;
    if (getenv("RECOMP_DIVE_LOG"))
        fprintf(stderr, "[DIVE] player %d strikes: clip %X, attack %d\n", p, clip, MEM8(c + 0x1D8u));
}

/* Round the animation step 0x002F3B70: before it nothing is in his hand (it would put it away), after it the blade while a stroke lasts. */
void dive_blade_hide(uint32_t c)
{
    const int p = ok(c) ? mine(c) : -1;
    uint32_t ctl;
    if (p < 0 || !s_st[p].shown)
        return;
    s_st[p].shown = 0;
    ctl = MEM32(c + 0x568u);
    if (ok(ctl) && !MEM32(ctl + 0xA0u)) {
        MEM32(ctl + 0x1F8u) = 0;
        MEM32(ctl + 0x300u) = s_st[p].was;
    }
}

void dive_blade_show(uint32_t c)
{
    const int p = ok(c) ? mine(c) : -1;
    uint32_t ctl;
    if (p < 0)
        return;
    if (!(s_st[p].left > 0.0f)) {
        s_st[p].since = fminf(s_st[p].since + MEMF(DT), 9.0f);
        return;
    }
    s_st[p].left -= MEMF(DT);
    ctl = MEM32(c + 0x568u);
    if (!ok(ctl) || !MEM8(c + 0x1B5u) || !MEM16(c + 0x3AEu) || MEM32(ctl + 0xA0u) || MEM32(ctl + 0x1F8u) || !s_st[p].desc)
        return;
    s_st[p].was = MEM32(ctl + 0x300u);
    s_st[p].shown = 1;
    MEM32(ctl + 0x300u) = s_st[p].desc;
    MEM32(ctl + 0x1F8u) = 2u;
}

/* The inventory's step (its record, the player's pad record): while he swims a gun's fire presses are gone, a blade's are a stroke.
 * Record +0x24 fire pressed, +0x28 held, +0xC8 reload. */
void dive_no_guns(uint32_t inv, uint32_t rec)
{
    uint32_t c, cur, id;
    float top;
    if (!on() || !ok(inv) || !ok(rec) || !ok(c = MEM32(inv + 0xCu)) || !(MEM32(rec + 0x24u) || MEM32(rec + 0xC8u) || MEM32(rec + 0x28u))
        || !cmap_swim_top(c, &top))
        return;
    cur = MEM32(inv + 0x34u);
    if (cur >= 8u)
        return;
    id = MEM32(inv + 0x40u + 0x38u * cur + 0x14u);
    if (id == 5u || id == 10u) {                /* the dagger; the sabre, the katana */
        if (MEM32(rec + 0x24u))
            stroke(c, inv + 0x40u + 0x38u * cur, id);
        return;
    }
    MEM32(rec + 0x24u) = MEM32(rec + 0xC8u) = MEM32(rec + 0x28u) = 0;
}
