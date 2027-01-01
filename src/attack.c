/* Attack and Defend: the round itself (the user's words in the overnight brief of 2026-12-28; the design:
 * docs/research/berri/plans/attack-defend.md).
 *
 * The map has 1 to 8 goals in a row, one open at a time. An attacker who stands in the open one takes it: `secs` seconds, half as fast
 * again with two or more, at half the speed while fewer defenders than attackers stand in it too and not at all with as many or more, and an empty one loses what was taken slowly. A `blow` goal then
 * has a charge that burns FUSE_S before it falls, a `hack` goal falls at once. With a goal its gates go (cmap_gates) and both sides' spawns move on
 * (spawns_step). The last goal: the attackers win; the time runs out: the defenders do.
 *
 * It is a mode with teams over the game's deathmatch rules, as Infection. Everything follows from one stage number and one progress number,
 * the host's; they travel in the rules message's mode block, and every machine makes its spawns, gates and bot places of them. So a
 * restart, a late joiner and a change of the host need nothing of their own.
 *
 * Log: [ATTACK]. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"
#include "attack.h"
#include "custom_maps.h"
#include "debug_tools.h"
#include "game_modes.h"
#include "ui_text.h"

/* The balance, all in one place (guesses until people have played it). */
#define FUSE_S     5.0f                 /* a charge burns this long (Doon's siren lasts as long) */
#define MORE       1.5f                 /* two or more attackers in it are this much faster */
#define PUSH       0.5f                 /* ... and more attackers than defenders in it get there at this part of the speed */
#define LOSE       0.5f                 /* an empty goal loses what was taken at this part of the speed */
#define DOWN       80.0f                /* a goal reaches so far below its place ... */
#define UP         220.0f               /* ... and above it */
#define SAY_S      4.0f                 /* "Goal 1 has fallen" stays this long */

#define SPAWNS     0x0084A220u          /* the spawn table: 0x18 a place, +0x17 bit 7 the head of a group, below it the side (3 closed) */
#define SPAWN_NAMES 0x0084A224u         /* 0x20 each */
#define NSPAWNS    0x007FAAACu
#define VIEWS_M1   0x0084A144u
#define LOCAL_IDX  0x00862CCBu

static int s_late;                      /* a joiner heard the host for the first time, and goals had fallen: 1 = still to be put right */
static int s_heard;
static int s_stage, s_changed, s_contested, s_in, s_said_stage;
static float s_prog, s_fuse, s_clock = -1.0f, s_said_at = -1.0f;

void attack_reset(void)
{
    s_late = s_heard = 0;
    s_stage = s_changed = s_contested = s_in = s_said_stage = 0;
    s_prog = s_fuse = 0.0f;
    s_clock = s_said_at = -1.0f;
}

int attack_stage(void)
{
    return s_stage;
}

int attack_changed(void)
{
    const int c = s_changed;
    s_changed = 0;
    return c;
}

static int inside(int p, const CmapGoal *g)
{
    const uint32_t c = gm_slot_there(p) ? gm_char((uint32_t)p) : 0u;
    float x, y, z;
    if (!c || !gm_slot_alive(p) || MEM8(c + 0x135u))        /* (not from a vehicle) */
        return 0;
    x = MEMF(c + 0x78u) - g->p[0];
    y = MEMF(c + 0x7Cu) - g->p[1];
    z = MEMF(c + 0x80u) - g->p[2];
    return x * x + z * z < g->r * g->r && y > -DOWN && y < UP;
}

static void fall(void)
{
    s_stage++;
    s_prog = s_fuse = 0.0f;
    s_changed = 1;
    fprintf(stderr, "[ATTACK] goal %d of %d has fallen\n", s_stage, cmap_goals(NULL));
}

int attack_next(void)
{
    if (!gm_attack() || gm_joiner() || s_stage >= cmap_goals(NULL))
        return 0;
    fall();
    return 1;
}

static void host_step(void)
{
    const CmapGoal *g;
    const int goals = cmap_goals(&g), attackers = cmap_attackers();
    const float clock = gm_clock();
    float dt = s_clock < 0.0f || clock < s_clock ? 0.0f : clock - s_clock;
    int p, a = 0, d = 0, contested;
    s_clock = clock;
    if (dt > 0.25f)
        dt = 0.25f;
    if (s_stage >= goals || gm_showing_winner())
        return;
    g += s_stage;
    if (s_fuse > 0.0f) {
        if ((s_fuse -= dt) <= 0.0f)
            fall();
        return;
    }
    for (p = 0; p < 16; p++)
        if (inside(p, g)) {
            if (gm_slot_side(p) == attackers)
                a++;
            else
                d++;
        }
    contested = a && d >= a;
    if (a && !d)
        s_prog += dt / g->secs * (a > 1 ? MORE : 1.0f);
    else if (a > d)
        s_prog += dt / g->secs * PUSH;
    else if (!a)
        s_prog -= dt / g->secs * LOSE;
    if (contested != s_contested || (a > 0) != (s_in > 0))
        s_changed = 1;
    s_contested = contested;
    s_in = a;
    if (s_prog < 0.0f)
        s_prog = 0.0f;
    if (s_prog >= 1.0f) {
        if (g->blow) {
            s_fuse = FUSE_S;
            s_prog = 1.0f;
            s_contested = 0;
            s_changed = 1;
            fprintf(stderr, "[ATTACK] goal %d: the charge burns\n", s_stage + 1);
        } else
            fall();
    }
}

int attack_over(int time_up)
{
    const int goals = cmap_goals(NULL);
    if (goals && s_stage >= goals)
        return cmap_attackers();
    return time_up ? !cmap_attackers() : -1;
}

/* Where each side comes back: its places of the latest goal that has any ("MP_SPAWN_ATK<n>_...", "MP_SPAWN_DEF<n>_..."; 0 = from the start). Every frame and
 * for every place of a group, not only its head: the game takes a group's member only when its own side fits. */
static void spawns_step(void)
{
    static const char *const word[2] = { "ATK", "DEF" };
    const uint32_t tab = MEM32(SPAWNS), names = MEM32(SPAWN_NAMES);
    const int n = (int)MEM32(NSPAWNS);
    int s, k, best;
    if (tab < 0x10000u || names < 0x10000u)
        return;
    for (s = 0; s < 2; s++) {
        const uint8_t side = (uint8_t)(s ? !cmap_attackers() : cmap_attackers());
        for (best = -1, k = 0; k < n && k < 256; k++) {
            const char *nm = (const char *)XBOX_PTR(names + 0x20u * (uint32_t)k);
            if (!strncmp(nm, word[s], 3) && nm[3] >= '0' && nm[3] <= '8' && nm[3] - '0' <= s_stage && nm[3] - '0' > best)
                best = nm[3] - '0';
        }
        for (k = 0; k < n && k < 256; k++) {
            const char *nm = (const char *)XBOX_PTR(names + 0x20u * (uint32_t)k);
            const uint32_t at = tab + 0x18u * (uint32_t)k + 0x17u;
            if (!strncmp(nm, word[s], 3) && nm[3] >= '0' && nm[3] <= '8')
                MEM8(at) = (uint8_t)((MEM8(at) & 0xFCu) | (nm[3] - '0' == best ? side : 3u));
        }
    }
}

/* Who joins late may stand at a base that closed long ago: he came in before the host's first word. Once: to a place of his side that is open now. */
static void late_step(void)
{
    const uint32_t tab = MEM32(SPAWNS);
    const int n = (int)MEM32(NSPAWNS), me = (int8_t)MEM8(LOCAL_IDX);
    const uint32_t c = me >= 0 && gm_slot_there(me) && gm_slot_alive(me) ? gm_char((uint32_t)me) : 0u;
    int k, shut = 0, open = -1;
    if (!s_late || !c || tab < 0x10000u)
        return;
    s_late = 0;
    for (k = 0; k < n && k < 256; k++) {
        const uint32_t r = tab + 0x18u * (uint32_t)k;
        const float dx = MEMF(c + 0x78u) - (float)(int16_t)MEM16(r), dy = MEMF(c + 0x7Cu) - (float)(int16_t)MEM16(r + 2u), dz = MEMF(c + 0x80u) - (float)(int16_t)MEM16(r + 4u);
        if ((MEM8(r + 0x17u) & 3u) == 3u)
            shut |= dx * dx + dy * dy + dz * dz < 500.0f * 500.0f;
        else if (open < 0 && (int)(MEM8(r + 0x17u) & 3u) == gm_slot_side(me))
            open = k;
    }
    if (shut && open >= 0) {
        const uint32_t r = tab + 0x18u * (uint32_t)open;
        fprintf(stderr, "[ATTACK] came in at a base that is closed: to the open one\n");
        conker_Teleport((float)(int16_t)MEM16(r), (float)(int16_t)MEM16(r + 2u) + 10.0f, (float)(int16_t)MEM16(r + 4u));
    }
}

int attack_goal_node(void)
{
    const CmapGoal *g;
    const int goals = cmap_goals(&g);
    return s_stage < goals ? cmap_node_near(g[s_stage].p) : -1;
}

/* A place of the world in view n's picture, by that view's camera of the last frame (view matrix +0x10, row vectors, projection +0x90 / +0xA4). */
static float picture(int view, float x, float y, float z, float out[3])
{
    const uint32_t views = MEM32(0x0084A13Cu), cam = views >= 0x10000u ? MEM32(views + 0x2B0u * (uint32_t)view + 0x144u) : 0u;
    float v[3], w;
    int i;
    out[0] = out[1] = out[2] = 0.0f;
    if (cam < 0x10000u)
        return 0.0f;
    for (i = 0; i < 3; i++)
        v[i] = x * MEMF(cam + 0x10u + 4u * (uint32_t)i) + y * MEMF(cam + 0x20u + 4u * (uint32_t)i) + z * MEMF(cam + 0x30u + 4u * (uint32_t)i) + MEMF(cam + 0x40u + 4u * (uint32_t)i);
    w = v[2] * MEMF(cam + 0x90u + 0x2Cu) + MEMF(cam + 0x90u + 0x3Cu);       /* (the projection's own sign for what is in front) */
    out[2] = w > 1.0f ? 1.0f : 0.0f;
    if (fabsf(w) < 1.0f)
        w = w < 0.0f ? -1.0f : 1.0f;
    out[0] = v[0] * MEMF(cam + 0x90u) / fabsf(w);
    out[1] = v[1] * MEMF(cam + 0xA4u) / fabsf(w);
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

int attack_view(int slot, int view, AttackView *v)
{
    const CmapGoal *g;
    const int goals = cmap_goals(&g);
    memset(v, 0, sizeof *v);
    if (s_stage >= goals)
        return 0;
    g += s_stage;
    v->goal = s_stage + 1;
    v->goals = goals;
    v->attacking = gm_slot_side(slot) == cmap_attackers();
    v->contested = s_contested;
    v->fuse = s_fuse > 0.0f ? (int)ceilf(s_fuse) : 0;
    v->blow = g->blow;
    v->here = inside(slot, g);
    v->progress = s_prog;
    memcpy(v->p, g->p, sizeof v->p);
    v->r = g->r;
    snprintf(v->name, sizeof v->name, "%s", g->name);
    if (view >= 0) {
        int i;
        v->dist = picture(view, g->p[0], g->p[1] + 170.0f, g->p[2], v->at);
        for (i = 0; i < ATTACK_RING; i++)
            picture(view, g->p[0] + g->r * cosf((float)i * 6.2831853f / ATTACK_RING), g->p[1] + 6.0f, g->p[2] + g->r * sinf((float)i * 6.2831853f / ATTACK_RING), v->ring[i]);
    }
    return 1;
}

static void say_step(void)
{
    const int split = MEM32(VIEWS_M1) != 0u, goals = cmap_goals(NULL);
    const float now = gm_clock();
    char line[160];
    int v;
    if (s_said_stage != s_stage) {
        if (s_stage > s_said_stage && s_stage < goals) {
            snprintf(line, sizeof line, gm_tr(N_("Goal %d of %d has fallen")), s_stage, goals);
            gm_kill_list_say(line);
            s_said_at = now;
        }
        s_said_stage = s_stage;
    }
    for (v = 0; v < (split ? 2 : 1); v++) {
        const int slot = (int8_t)MEM8(LOCAL_IDX + (uint32_t)v), y = !split ? 120 : v ? 292 : 52;
        AttackView a;
        if (slot < 0 || !attack_view(slot, -1, &a))
            continue;
        if (a.fuse)
            snprintf(line, sizeof line, gm_tr(a.here ? N_("Stand clear: %d") : N_("The charge goes off in %d")), a.fuse);
        else if (a.here && a.contested)
            snprintf(line, sizeof line, "%s", gm_tr(a.attacking ? N_("A defender holds it: get them out") : N_("You are holding it")));
        else if (a.here && a.attacking)
            snprintf(line, sizeof line, gm_tr(a.blow ? N_("Setting the charge: %d") : N_("Opening it: %d")), (int)(a.progress * 100.0f));
        else if (s_said_at >= 0.0f && now - s_said_at < SAY_S && now >= s_said_at)
            snprintf(line, sizeof line, gm_tr(N_("Goal %d of %d has fallen")), s_stage, goals);
        else if (now < 8.0f)
            snprintf(line, sizeof line, gm_tr(a.attacking ? N_("Attack: take the goals one by one") : N_("Defend: keep them away from the goals")));
        else
            continue;
        gm_text_line(line, y, 0.9f);
    }
}

void attack_frame(void)
{
    if (!gm_joiner())
        host_step();
    spawns_step();
    late_step();
    cmap_gates(s_stage);
    if (!gm_showing_winner())
        say_step();
}

/* ---- the mode block ------------------------------------------------------------------------------------------- */

void attack_fill(uint8_t *b)
{
    b[1] = (uint8_t)s_stage;
    b[2] = (uint8_t)(s_prog * 255.0f);
    b[3] = (uint8_t)(s_contested ? 1 : 0);
    b[4] = (uint8_t)(s_fuse > 0.0f ? (int)ceilf(s_fuse * 10.0f) : 0);
    b[5] = (uint8_t)s_in;
}

void attack_heard(const uint8_t *b)
{
    if (b[1] != s_stage)
        fprintf(stderr, "[ATTACK] the host: %u goals have fallen\n", b[1]);
    if (!s_heard && b[1])
        s_late = 1;
    s_heard = 1;
    s_stage = b[1];
    s_prog = (float)b[2] / 255.0f;
    s_contested = b[3] & 1;
    s_fuse = (float)b[4] / 10.0f;
    s_in = b[5];
    s_clock = -1.0f;                    /* (should this machine become the host) */
}
