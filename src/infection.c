/* Infection (to-do 439, docs/game-modes.md 6g): SHC against Tediz, and every SHC who dies joins the Tediz.
 *
 * The user's answers (2026-12-25): how many start as Tediz is "A row in Configure Game"; an SHC player who falls or kills
 * themself turns too ("Yes"); the infected fight with "Close combat only, a bit faster"; a free choice of class, "and you
 * become the same kind of Tediz"; bots "on both sides".
 *
 * The round: everybody starts as SHC (auto_balance.c auto_balance_all_shc, at the match's set-up). START_S seconds in, the
 * host picks the first Tediz at random. From then on every SHC death makes a Tediz of the same kind of class. With nobody left
 * the Tediz win; the time limit with SHC left is the SHC's, and one alone is shown then (the user 2026-12-27: "A solo
 * survivor should not win the game until the time limit is reached"). On screen the
 * two are the survivors and the infected (the user 2026-12-27), by those names on the boards, and the end says how it went.
 *
 * It is a mode with teams, unlike Free for All and Gun Game: the game's own deathmatch rules run under it (points, name tags,
 * radar, for the SHC spawns at their groups and the respawn-point pane; the infected come back at Free for All's spots, at once). The side change is Auto Balance's (auto_balance_move: a
 * player as with the pause's Change Team, a bot by net_bots_change_side), the host's alone; it reaches the joiners with the
 * game's own player list and the bots' roster, so no message of ours is needed for it. Only the countdown and the phase
 * travel in the rules message's mode block (infection_fill).
 *
 * A class change (the user 2026-12-27) only while the ten seconds run, "for everyone", with no wait and back where the match
 * began: infection_class_locked asks for it, game_modes.c gm_class_free, gm_class_picked and gm_state_frame do it.
 *
 * Each machine does for its own players (a human here, or a bot it runs) the speed. The Dagger alone is the class build's
 * (game_modes.c mode_weapons), on every machine for every player. No vehicles or mounted guns are made (gm_objects_begin).
 *
 * Log: [INFECT]. RECOMP_INFECTION_FIRST=<slot>: that player is among the first (tests). */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "auto_balance.h"
#include "game_modes.h"
#include "infection.h"
#include "ui_text.h"

#define LOCAL_IDX    0x00862CCBu        /* s8 x2: each local player's slot */
#define VIEWS_M1     0x0084A144u        /* views - 1 */

#define START_S      10.0f              /* the plan's "Infection starts in 10" */
#define SPEED        1.15f              /* the infected cover this much more ground (the brief: 15 % faster) */
#define STEP_MAX     60.0f              /* a longer step in one frame is a teleport or a spawn (as Super Speed) */
#define TURN_MS      1200u              /* an SHC's death turns him this long after it: the kill list writes its line 30 frames
                                           after a death and reads "changes class" from the fields the change sets */
#define FIRST_SAY_MS 5000u              /* side changes this soon after the start are named in the kill list */
#define YOU_MS       5000u              /* "You are infected" stays this long */

enum { WAITING, RUNNING };

static int s_phase;
static float s_from = -1.0f;            /* the match clock when the ten seconds began */
static int s_secs = (int)START_S;       /* seconds to the start, for the line on screen and the joiners */
static int s_first;                     /* SHC left right after the first were infected (the log's) */
static int s_order = -2;                /* the last player who had joined by then (-2 not known: a host change) */
static DWORD s_started;                 /* when this machine saw the start */
static DWORD s_due[16];                 /* the host: an SHC died then and has not turned yet */
static int s_side[16];                  /* each slot's side when last looked, -1 nobody there */
static uint32_t s_caught;               /* bit p: turned after his death and not back yet (infection_seen_from) */
static DWORD s_you_at[2];
static int s_over, s_over_left;         /* the end: 0 not yet, 1 the survivors have won, 2 the infected; how many survived */
static float s_px[16], s_pz[16];
static uint32_t s_pc[16];               /* the infected whose place s_px / s_pz is, 0 none */

void infection_reset(void)
{
    int i;
    s_phase = WAITING;
    s_from = -1.0f;
    s_secs = (int)START_S;
    s_first = 0;
    s_order = -2;
    s_started = 0;
    memset(s_due, 0, sizeof s_due);
    memset(s_you_at, 0, sizeof s_you_at);
    s_over = s_over_left = 0;
    s_caught = 0;
    memset(s_pc, 0, sizeof s_pc);
    for (i = 0; i < 16; i++)
        s_side[i] = -1;
}

int infection_running(void)
{
    return s_phase == RUNNING;
}

int infection_class_locked(void)
{
    return s_phase == RUNNING || s_secs <= 0;
}

static DWORD tick(void)
{
    const DWORD t = GetTickCount();
    return t ? t : 1u;
}

/* An SHC who still counts (on the host one who has died doesn't: he turns in a moment). */
static int healthy(int p)
{
    return gm_slot_there(p) && gm_slot_side(p) == 0 && !s_due[p];
}

/* The boards' and the end's side: an SHC who died a moment before the end and had not turned yet is one of the infected. */
int infection_side(int p)
{
    return gm_slot_side(p) != 0 || s_due[p] ? 1 : 0;
}

/* Names, radar and kill list (the user 2026-12-28, "Yes, keep them"): the player who was just caught is on the infected's side 1.2 s
 * after his death, and the one who got him turned green while he still lay there. He sees a survivor's colours till he is back. */
int infection_seen_from(int p)
{
    return p >= 0 && p < 16 && (s_caught >> p & 1u) ? 0 : gm_slot_side(p);
}

int infection_left(void)
{
    int p, n = 0;
    for (p = 0; p < 16; p++)
        n += healthy(p);
    return n;
}

/* ---- the host ------------------------------------------------------------------------------------------------- */

static int infect(int p, const char *why)
{
    if (!auto_balance_move(p, 1))
        return 0;
    s_due[p] = 0;
    fprintf(stderr, "[INFECT] player %d %s: a Tediz now, SHC left %d\n", p, why, infection_left());
    return 1;
}

static void pick_first(int want, const char *why)
{
    static uint32_t rng;
    const char *e = getenv("RECOMP_INFECTION_FIRST");
    int list[16], n = 0, p, i;
    if (!rng)
        rng = GetTickCount() * 2654435761u | 1u;
    for (p = 0; p < 16; p++)
        if (healthy(p))
            list[n++] = p;
    for (i = n - 1; i > 0; i--) {       /* shuffled */
        int k, t;
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        k = (int)(rng % (uint32_t)(i + 1));
        t = list[i];
        list[i] = list[k];
        list[k] = t;
    }
    if (e && *e)
        for (i = 1; i < n; i++)
            if (list[i] == atoi(e)) {
                list[i] = list[0];
                list[0] = atoi(e);
            }
    for (i = 0; i < n && want > 0; i++)
        want -= infect(list[i], why);
}

static void start_now(int players)
{
    static const int part[4] = { 0, 4, 3, 2 };      /* one player, one in four, one in three, half */
    const int d = part[gm_inf_start_now() & 3];
    int want = d ? (2 * players + d) / (2 * d) : 1; /* to the nearest */
    if (want < 1)
        want = 1;
    if (want > players - 1)
        want = players - 1;
    s_phase = RUNNING;
    s_started = tick();
    s_secs = 0;
    s_order = auto_balance_last_joined();
    fprintf(stderr, "[INFECT] it starts: %d of %d players are infected\n", want, players);
    pick_first(want, "is one of the first");
    s_first = infection_left();
    fflush(stderr);
}

static void host_step(void)
{
    const DWORD now = tick();
    const float clock = gm_clock();
    int p, tediz = 0;
    if (gm_showing_winner())
        return;
    auto_balance_apply();               /* Even Teams on: no Change Team in the pause (solo Dumbots reads it off else) */
    if (s_phase == WAITING) {
        int n = 0;
        for (p = 0; p < 16; p++)
            n += gm_slot_there(p);
        if (s_from < 0.0f || clock < s_from)        /* (a host change: what was left of the old host's ten) */
            s_from = clock - (START_S - (float)s_secs);
        if (n < 2) {                    /* nobody to infect yet: the ten seconds begin with the second player */
            s_from = clock;
            s_secs = (int)START_S;
            return;
        }
        s_secs = (int)ceilf(START_S - (clock - s_from));
        if (s_secs <= 0)
            start_now(n);
        return;
    }
    if (s_order == -2)
        s_order = auto_balance_last_joined();       /* this copy took the match over */
    /* Who joins from now on is a Tediz (the game itself puts a joiner on the smaller side), before his first spawn when the
     * list reaches him in time. */
    auto_balance_late_joiner(s_order);
    for (p = 0; p < 16; p++) {
        if (!gm_slot_there(p)) {
            s_due[p] = 0;
            continue;
        }
        if (gm_slot_side(p) != 0) {
            s_due[p] = 0;
            tediz++;
            continue;
        }
        /* a class change kills the body too, but it is no death: he comes back as an SHC */
        if (!s_due[p] && auto_balance_waits(p) && !gm_slot_class_change(p))
            s_due[p] = now;
        if (s_due[p]) {
            tediz++;
            if (now - s_due[p] >= TURN_MS)
                infect(p, gm_slot_alive(p) ? "died and was back already" : "died");
        }
    }
    if (!tediz && infection_left() > 1)
        pick_first(1, "takes the place of the last Tediz, who left");
}

static int over_side(int time_up, int *winner)
{
    int p, n = 0, last = -1;
    *winner = -1;
    if (s_phase != RUNNING)
        return time_up ? 0 : -1;
    for (p = 0; p < 16; p++)
        if (healthy(p)) {
            n++;
            last = p;
        }
    if (!n)
        return 1;
    if (!time_up)
        return -1;
    if (n == 1)
        *winner = last;
    return 0;
}

int infection_over(int time_up, int *winner)
{
    const int side = over_side(time_up, winner);
    if (side >= 0) {
        s_over = 1 + side;
        s_over_left = infection_left();
    }
    return side;
}

int infection_ended(void)
{
    return s_over != 0;
}

/* ---- every machine -------------------------------------------------------------------------------------------- */

static int local_view(int p)
{
    int v;
    for (v = 0; v < 2 && v <= (int)MEM32(VIEWS_M1); v++)
        if ((int8_t)MEM8(LOCAL_IDX + (uint32_t)v) == p)
            return v;
    return -1;
}

static void sides_step(void)
{
    int p;
    for (p = 0; p < 16; p++) {
        const int side = gm_slot_there(p) ? gm_slot_side(p) : -1;
        if (side != 1 || gm_slot_alive(p))
            s_caught &= ~(1u << p);
        if (s_side[p] == 0 && side == 1) {
            const int v = local_view(p);
            if (!gm_slot_alive(p))
                s_caught |= 1u << p;
            if (v >= 0)
                s_you_at[v] = tick();
            /* later ones stand in the kill list anyway, with who got them */
            if (!s_started || tick() - s_started < FIRST_SAY_MS) {
                char name[64], line[160];
                gm_slot_name(p, name, sizeof name);
                if (name[0]) {
                    snprintf(line, sizeof line, gm_tr(N_("%s is infected")), name);
                    gm_kill_list_say(line);
                }
            }
        }
        s_side[p] = side;
    }
}

/* The way he covered across the ground this frame, walls already applied, a bit more of it: as the story's Super Speed
 * (recomp_manual.c cheat_speed; the speed field itself compounds, see there). */
static void speed_step(void)
{
    int p;
    for (p = 0; p < 16; p++) {
        const uint32_t c = gm_slot_there(p) ? gm_char((uint32_t)p) : 0u;
        float x, z, dx, dz;
        if (!c || !gm_slot_owned(p) || gm_slot_side(p) != 1 || !gm_slot_alive(p) || MEM8(c + 0x135u)) {
            s_pc[p] = 0;
            continue;
        }
        x = MEMF(c + 0x78u);
        z = MEMF(c + 0x80u);
        dx = x - s_px[p];
        dz = z - s_pz[p];
        if (s_pc[p] == c && (dx != 0.0f || dz != 0.0f) && dx * dx + dz * dz < STEP_MAX * STEP_MAX) {
            x += dx * (SPEED - 1.0f);
            z += dz * (SPEED - 1.0f);
            MEMF(c + 0x78u) = MEMF(c + 0x30u) = x;
            MEMF(c + 0x80u) = MEMF(c + 0x38u) = z;
        }
        s_pc[p] = c;
        s_px[p] = x;
        s_pz[p] = z;
    }
}

static void lines_step(void)
{
    const int split = MEM32(VIEWS_M1) != 0u;
    int v;
    if (s_phase == WAITING) {
        char line[128];
        if (s_secs > 0 && s_secs <= (int)START_S && infection_left() > 1) {
            snprintf(line, sizeof line, gm_tr(N_("Infection starts in %d")), s_secs);
            gm_text_line(line, split ? 52 : 120, 0.9f);
        }
        return;
    }
    for (v = 0; v < (split ? 2 : 1); v++) {
        const int y = !split ? 120 : v ? 292 : 52;
        if (s_you_at[v] && tick() - s_you_at[v] < YOU_MS)
            gm_text_line(gm_tr(N_("You are infected: hunt the survivors")), y, 0.9f);
    }
}

/* The end's words, each player's own by his side (the user 2026-12-27). winner: the last survivor, shown with his name over him
 * (the words go under it), -1 none. */
void infection_end_draw(int winner)
{
    const int split = MEM32(VIEWS_M1) != 0u;
    int v;
    if (!s_over)
        return;
    for (v = 0; v < (split ? 2 : 1); v++) {
        const int me = (int8_t)MEM8(LOCAL_IDX + (uint32_t)v), y = (!split ? 120 : v ? 292 : 52) + (winner >= 0 ? 34 : 0);
        const char *say = s_over == 2 ? N_("The infection has spread to everyone")
                        : me >= 0 && me < 16 && infection_side(me) == 0 && gm_slot_alive(me) ? N_("You survived the infection... for now")
                        : s_over_left == 1 ? N_("A survivor has escaped") : N_("Some survivors have escaped");
        gm_text_line(gm_tr(say), y, 0.9f);
    }
}

void infection_frame(void)
{
    if (!gm_joiner())
        host_step();
    sides_step();
    speed_step();
    if (!gm_showing_winner())
        lines_step();
}

/* ---- the mode block ------------------------------------------------------------------------------------------- */

void infection_fill(uint8_t *b)
{
    b[1] = (uint8_t)s_phase;
    b[2] = (uint8_t)(s_secs < 0 ? 0 : s_secs);
    b[3] = (uint8_t)s_first;
    b[4] = (uint8_t)s_over;
    b[5] = (uint8_t)s_over_left;
}

void infection_heard(const uint8_t *b)
{
    if (b[1] == RUNNING && s_phase != RUNNING) {
        s_started = tick();
        fprintf(stderr, "[INFECT] the host's round runs (SHC at its start: %u)\n", b[3]);
    }
    s_phase = b[1] == RUNNING ? RUNNING : WAITING;
    s_secs = b[2] <= (int)START_S ? b[2] : (int)START_S;
    s_first = b[3] <= 16u ? b[3] : 16;
    s_over = b[4] <= 2u ? b[4] : 0;
    s_over_left = b[5];
}
