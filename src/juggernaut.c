/* Juggernaut (to-do 523, docs/game-modes.md 6h): Free for All's rules, and one player is the Juggernaut.
 *
 * The user's answers (2026-12-25): "A random player after 10 seconds" is the first; three times the health; "The Strayfur,
 * Bazooka, Hogster, and a dagger", all four at once; "Points: 1 per kill as the Juggernaut, 2 for killing it, first to 20";
 * kills between two normal players don't count; no vehicles, and since 2026-12-26 "No guns either" (the map's mounted
 * guns). The to-do: whoever kills the Juggernaut becomes it. Since 2026-12-27 the normal players are each other's friends
 * (game_modes.c gm_foes: whom bots attack, the names, the aim assist; a kill among them is a team kill: "friendly kills lose
 * you cp"), no vehicles for anyone, and he heals: "after 5 seconds without a hit, about 1 % of full health a second".
 *
 * The host decides who it is. It sees every player die with the killer in the dead one's controller (+0x3A4, the byte the
 * kill list goes by), also between two other machines. The role goes to the killer; with no killer (a fall, his own rocket, a
 * class change, he left), or one who is dead himself, to a random living player other than him. Who it is and who
 * killed the last one travel in the rules message's mode block, at once after a change (net_xnet_rules_now), then twice a
 * second as all of it.
 *
 * Points ride in the match block's score field (+2), as Gun Game's stages do: every machine sends its own players' and the
 * boards show them. A player's own machine books them: 1 for a kill he makes as the Juggernaut (juggernaut_score), 2 when
 * the host names him as the one who killed it. The two reach a joiner on different ways (the kill's own message, the rules), so
 * a kill told late, after he has got the role for it, is not counted once more (s_skip), and one the Juggernaut
 * made just before he fell still counts (s_was).
 *
 * Each machine does for its own players: the health and no mounted guns. The weapons are the class build's (game_modes.c
 * mode_weapons), on every machine for every player.
 *
 * Log: [JUGG]. RECOMP_JUGGERNAUT_FIRST=<slot>: that player is the first (tests). */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "game_modes.h"
#include "juggernaut.h"
#include "ui_text.h"

#define LOCAL_IDX    0x00862CCBu        /* s8 x2: each local player's slot */
#define VIEWS_M1     0x0084A144u        /* views - 1 */
#define MATCH_ROWS   0x00776280u        /* 0x2C a player: s16 kills +0, score +2 */
#define STATS_NOW    0x00862CBCu        /* u8: 20 = this machine's Stats go out next frame */
#define ENERGY       0x3AEu             /* s16: a character's energy, its full energy +2 */

#define START_S      10.0f
#define HEALTH       3                  /* times his class's */
#define HEAL_AFTER_S 5.0f               /* without a hit this long he heals */
#define HEAL_PART    0.01f              /* ... this much of his full energy a second */
#define PTS_KILL     1
#define PTS_SLAYER   2
#define KILLER_MS    1100u              /* the killer's byte may come after another machine's player is seen dead */
#define LATE_MS      2500u              /* a kill's own message may come this much after the role (or before it) */
#define SAY_MS       4000u
#define NO_RIDE_MS   3000u

static int s_jug = -1;
static int s_last = -1;                 /* the one before (a random pick leaves him out) */
static int s_slayer = -1;               /* who killed the last one, -1 nobody */
static uint8_t s_serial, s_heard;       /* a change's number; the last one heard, valid with s_hearing */
static int s_hearing;
static int s_changed;
static float s_from = -1.0f;            /* the match clock when the ten seconds began */
static int s_secs = (int)START_S;
static int s_begun;                     /* the first one has been picked */
static DWORD s_died_at;                 /* the host: the Juggernaut was first seen dead then */
static int s_pts[16];                   /* own players' points, -1 = not this machine's (or not looked yet) */
static uint32_t s_far;                  /* players another machine ran when last seen */
static DWORD s_kill_at[16];             /* own players' last kill that gave nothing */
static DWORD s_skip[16];                /* until then a kill of his is the one he got the role for */
static DWORD s_was[16];                 /* until then a kill of his is still the Juggernaut's */
static int s_full[16], s_base[16];      /* the full energy we gave him, and what it was; 0 = his own */
static int s_seen[16];                  /* his energy when last looked, and when (the match clock) it last went down */
static float s_hurt[16], s_healed[16];  /* ... and up to when he has been healed */
static uint8_t s_armed[16];             /* his weapons here are the Juggernaut's */
static DWORD s_you_at[2], s_ride_at[2];

void juggernaut_reset(void)
{
    int i;
    s_jug = s_last = s_slayer = -1;
    s_serial = s_heard = 0;
    s_hearing = s_changed = s_begun = 0;
    s_from = -1.0f;
    s_secs = (int)START_S;
    s_died_at = 0;
    s_far = 0;
    memset(s_kill_at, 0, sizeof s_kill_at);
    memset(s_skip, 0, sizeof s_skip);
    memset(s_was, 0, sizeof s_was);
    memset(s_full, 0, sizeof s_full);
    memset(s_base, 0, sizeof s_base);
    memset(s_armed, 0, sizeof s_armed);
    memset(s_you_at, 0, sizeof s_you_at);
    memset(s_ride_at, 0, sizeof s_ride_at);
    for (i = 0; i < 16; i++)
        s_pts[i] = -1;
}

int juggernaut_slot(void)
{
    return s_jug;
}

int juggernaut_changed(void)
{
    const int c = s_changed;
    s_changed = 0;
    return c;
}

static DWORD tick(void)
{
    const DWORD t = GetTickCount();
    return t ? t : 1u;
}

/* `until` is set and not over yet. */
static int before(DWORD until)
{
    return until && (int32_t)(until - tick()) > 0;
}

static int local_view(int p)
{
    int v;
    for (v = 0; v < 2 && v <= (int)MEM32(VIEWS_M1); v++)
        if ((int8_t)MEM8(LOCAL_IDX + (uint32_t)v) == p)
            return v;
    return -1;
}

/* ---- points --------------------------------------------------------------------------------------------------- */

static uint32_t field(int p)
{
    return MATCH_ROWS + 0x2Cu * (uint32_t)p + 2u;
}

int juggernaut_points(int p)
{
    int s;
    if (p < 0 || p >= 16)
        return 0;
    if (gm_slot_owned(p) && s_pts[p] >= 0)
        return s_pts[p];
    s = (int16_t)MEM16(field(p));
    return s < 0 ? 0 : s;
}

static void points_add(int p, int n, const char *why)
{
    s_pts[p] = juggernaut_points(p) + n;
    MEM16(field(p)) = (uint16_t)s_pts[p];
    MEM8(STATS_NOW) = 20;
    fprintf(stderr, "[JUGG] player %d: %s, %d point%s now\n", p, why, s_pts[p], s_pts[p] == 1 ? "" : "s");
}

void juggernaut_score(int p, int kills)
{
    if (p < 0 || p >= 16 || !kills)
        return;
    if (p == s_jug) {
        if (before(s_skip[p])) {
            s_skip[p] = 0;              /* the kill he became the Juggernaut by, told late */
            return;
        }
        points_add(p, PTS_KILL, "a kill as the Juggernaut");
    } else if (before(s_was[p]))
        points_add(p, PTS_KILL, "a kill as the Juggernaut, just before he fell");
    else
        s_kill_at[p] = tick();          /* a normal player's: nothing, or the Juggernaut (then the host names him) */
}

/* The score field holds the points; a player who comes over from another machine (its host left) goes on with his. */
static void points_step(void)
{
    int p;
    for (p = 0; p < 16; p++) {
        if (!gm_slot_there(p))
            continue;
        if (!gm_slot_owned(p)) {
            s_pts[p] = -1;
            s_far |= 1u << p;
            continue;
        }
        if (s_pts[p] < 0)
            s_pts[p] = s_far >> p & 1u ? juggernaut_points(p) : 0;
        s_far &= ~(1u << p);
        if ((int16_t)MEM16(field(p)) != s_pts[p])
            MEM16(field(p)) = (uint16_t)s_pts[p];
    }
}

/* ---- the role ------------------------------------------------------------------------------------------------- */

/* On every machine: p is the Juggernaut now (-1 nobody), `slayer` killed the last one (-1 nobody did). */
static void take_role(int p, int slayer)
{
    const DWORD now = tick();
    char name[64], line[160];
    if (s_jug >= 0 && s_jug < 16)
        s_was[s_jug] = now + LATE_MS;
    if (s_jug >= 0)
        s_last = s_jug;
    s_jug = p;
    s_slayer = slayer;
    if (p >= 0)
        s_begun = 1;
    if (slayer >= 0 && slayer < 16 && gm_slot_owned(slayer)) {
        points_add(slayer, PTS_SLAYER, "killed the Juggernaut");
        if (slayer == p && !(s_kill_at[p] && now - s_kill_at[p] < LATE_MS))
            s_skip[p] = now + LATE_MS;  /* his kill has not been told here yet */
    }
    fprintf(stderr, "[JUGG] the Juggernaut: player %d (the last one: %d, killed by %d)\n", p, s_last, slayer);
    fflush(stderr);
    if (p < 0)
        return;
    if (local_view(p) >= 0)
        s_you_at[local_view(p)] = now;
    gm_slot_name(p, name, sizeof name);
    if (name[0]) {
        snprintf(line, sizeof line, gm_tr(N_("%s is the Juggernaut")), name);
        gm_kill_list_say(line);
    }
}

static int s_was_joiner;                /* this copy heard another host in this match */

static void host_gives(int p, int slayer)
{
    if (s_was_joiner) {                 /* taken over: past any number the old host may have used unheard here */
        s_was_joiner = 0;
        s_serial += 16;
    }
    s_serial++;
    s_changed = 1;
    s_died_at = 0;
    take_role(p, slayer);
}

/* A random living player other than `not_him`; -1 nobody. */
static int pick(int not_him)
{
    static uint32_t rng;
    int list[16], n = 0, p;
    if (!rng)
        rng = GetTickCount() * 2654435761u | 1u;
    for (p = 0; p < 16; p++)
        if (p != not_him && gm_slot_alive(p))
            list[n++] = p;
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return n ? list[rng % (uint32_t)n] : -1;
}

static void host_step(void)
{
    const float clock = gm_clock();
    int p, n = 0;
    if (gm_showing_winner())
        return;
    if (gm_showdown()) {                /* the tied players play it off on equal terms */
        if (s_jug >= 0)
            host_gives(-1, -1);
        return;
    }
    for (p = 0; p < 16; p++)
        n += gm_slot_there(p);
    if (!s_begun) {
        if (s_from < 0.0f || clock < s_from)        /* (a host change: what was left of the old host's ten) */
            s_from = clock - (START_S - (float)s_secs);
        if (n < 2) {
            s_from = clock;
            s_secs = (int)START_S;
            return;
        }
        s_secs = (int)ceilf(START_S - (clock - s_from));
        if (s_secs > 0)
            return;
        s_secs = 0;
        {
            const char *e = getenv("RECOMP_JUGGERNAUT_FIRST");
            p = e && *e && gm_slot_alive(atoi(e)) ? atoi(e) : pick(-1);
        }
        if (p >= 0)
            host_gives(p, -1);
        return;
    }
    if (s_jug < 0) {                    /* nobody was alive to take it */
        if ((p = pick(n > 1 ? s_last : -1)) >= 0)
            host_gives(p, -1);
        return;
    }
    if (!gm_slot_there(s_jug)) {
        host_gives(pick(s_jug), -1);    /* he left */
        return;
    }
    if (gm_slot_alive(s_jug)) {
        s_died_at = 0;
        return;
    }
    if (!s_died_at)
        s_died_at = tick();
    p = gm_slot_killer(s_jug);
    if (p >= 0 && p < 16 && p != s_jug && gm_slot_there(p))     /* (dead himself: his points all the same) */
        host_gives(gm_slot_alive(p) ? p : pick(s_jug), p);
    else if (p == s_jug || gm_slot_class_change(s_jug) || tick() - s_died_at > KILLER_MS)
        host_gives(pick(s_jug), -1);
}

/* ---- every machine's own players --------------------------------------------------------------------------------- */

/* The clock is the match's: a solo pause stops it. */
static void heal_step(int p, uint32_t c)
{
    const float now = gm_clock();
    const int e = (int16_t)MEM16(c + ENERGY);
    int more;
    if (e < s_seen[p] || now < s_hurt[p])
        s_hurt[p] = now;
    if (now < s_hurt[p] + HEAL_AFTER_S || e >= s_full[p])
        s_healed[p] = now;
    else if ((more = (int)((now - s_healed[p]) * HEAL_PART * (float)s_full[p])) > 0) {
        s_healed[p] += (float)more / (HEAL_PART * (float)s_full[p]);
        MEM16(c + ENERGY) = (uint16_t)(e + more < s_full[p] ? e + more : s_full[p]);
    }
    s_seen[p] = (int16_t)MEM16(c + ENERGY);
}

/* Three times his class's energy, full, while he is it and lives. The spawn writes the class's own again (0x002B4B90), so
 * a value below ours is a new life. Only the energy, not the armour pool beside it. */
static void health_step(int p)
{
    const uint32_t c = gm_char((uint32_t)p);
    const int alive = gm_slot_alive(p), full = c ? (int16_t)MEM16(c + ENERGY + 2u) : 0;
    if (!c || !alive) {
        s_full[p] = 0;
        return;
    }
    if (p == s_jug) {
        if (full <= 0)
            return;
        if (s_full[p] && full >= s_full[p]) {
            heal_step(p, c);
            return;
        }
        s_base[p] = full;
        s_full[p] = full * HEALTH;
        MEM16(c + ENERGY + 2u) = (uint16_t)s_full[p];
        MEM16(c + ENERGY) = (uint16_t)s_full[p];
        s_seen[p] = s_full[p];
        s_hurt[p] = s_healed[p] = gm_clock();
        fprintf(stderr, "[JUGG] player %d: energy %d of %d (his class: %d)\n", p, s_full[p], s_full[p], full);
    } else if (s_full[p]) {             /* the role gone from a living one (a host change) */
        if (full == s_full[p]) {
            MEM16(c + ENERGY + 2u) = (uint16_t)s_base[p];
            if ((int16_t)MEM16(c + ENERGY) > s_base[p])
                MEM16(c + ENERGY) = (uint16_t)s_base[p];
        }
        s_full[p] = 0;
    }
}

/* On every machine for every player: a living one's weapons built again when the role comes (or goes). Dead, his next
 * life's build does it. */
static void arm_step(int p)
{
    const uint8_t want = p == s_jug;
    if (!gm_slot_alive(p)) {
        s_armed[p] = 0;
        return;
    }
    if (s_armed[p] != want && gm_weapons_rebuild(p))
        s_armed[p] = want;
}

static void lines_step(void)
{
    const int split = MEM32(VIEWS_M1) != 0u;
    int v;
    if (!s_begun) {
        char line[128];
        if (s_secs > 0 && s_secs <= (int)START_S) {
            snprintf(line, sizeof line, gm_tr(N_("The Juggernaut comes in %d")), s_secs);
            gm_text_line(line, split ? 52 : 120, 0.9f);
        }
        return;
    }
    for (v = 0; v < (split ? 2 : 1); v++) {
        const int y = !split ? 120 : v ? 292 : 52;
        if (s_jug != (int8_t)MEM8(LOCAL_IDX + (uint32_t)v))
            continue;
        if (s_ride_at[v] && tick() - s_ride_at[v] < NO_RIDE_MS)
            gm_text_line(gm_tr(N_("No mounted guns for the Juggernaut")), y, 0.9f);
        else if (s_you_at[v] && tick() - s_you_at[v] < SAY_MS)
            gm_text_line(gm_tr(N_("You are the Juggernaut")), y, 0.9f);
    }
}

void juggernaut_frame(void)
{
    int p;
    points_step();
    if (!gm_joiner())
        host_step();
    if (s_jug >= 0 && gm_out_of_seat(s_jug, 1) && local_view(s_jug) >= 0)     /* before his weapons change */
        s_ride_at[local_view(s_jug)] = tick();
    for (p = 0; p < 16; p++) {
        if (!gm_slot_there(p)) {
            s_armed[p] = 0;
            s_full[p] = 0;
            continue;
        }
        arm_step(p);
        if (gm_slot_owned(p))
            health_step(p);
    }
    if (!gm_showing_winner() && !gm_showdown())
        lines_step();
}

/* ---- the mode block: [1] flags (1 there is one, 2 somebody killed the last one, 4 it has begun), [2..4] his key, [5] seconds to
 * the start, [6] the change's number, [7..9] the slayer's key -------------------------------------------------------- */

void juggernaut_fill(uint8_t *b)
{
    b[1] = (uint8_t)((s_jug >= 0 && gm_slot_key(s_jug, b + 2) ? 1 : 0) | (s_slayer >= 0 && gm_slot_key(s_slayer, b + 7) ? 2 : 0)
                     | (s_begun ? 4 : 0));
    b[5] = (uint8_t)(s_secs < 0 ? 0 : s_secs);
    b[6] = s_serial;
}

void juggernaut_heard(const uint8_t *b)
{
    int p = -1, slayer = -1;
    s_secs = b[5] <= (int)START_S ? b[5] : (int)START_S;
    if (b[1] & 4u)
        s_begun = 1;
    s_serial = b[6];                    /* should this copy become the host */
    s_was_joiner = 1;
    if (s_hearing && b[6] == s_heard)
        return;
    if (!(b[1] & 4u))
        return;
    if ((b[1] & 1u) && ((p = gm_key_slot(b + 2)) < 0 || p >= 16 || !gm_slot_there(p)))
        return;                         /* he has no character here yet: the next message */
    /* The first change heard in a match joined late is an old one: its points are booked long since. */
    if ((b[1] & 2u) && s_hearing && ((slayer = gm_key_slot(b + 7)) < 0 || slayer >= 16))
        slayer = -1;
    s_hearing = 1;
    s_heard = b[6];
    if (p != s_jug || slayer >= 0)
        take_role(p, slayer);
}
