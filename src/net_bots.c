/**
 * Dumbots in online (System Link) matches (to-do 66; the user's words 2026-12-03: "Dumbots work as usual
 * with dumbots filling empty slot, but if new player joins mid game dumbot gets removed for player").
 * Plan and addresses: docs/research/mp/66-online-bots-plan.md (section 6 = the build steps).
 *
 * The original has bots only in a local game (game type [0x00863D04] = 1): the slots get them in
 * mp_match_start 0x0025B170, the AI state and routes are set up in task_mp_init 0x003692F0 and
 * bots_routes_setup 0x00341330, and task_mp_update 0x00369590 runs bots_update 0x0036BC20 every frame,
 * all behind "type == 1". The host of an online match (type 2, host flag [0x00862C5C]) runs them here:
 *
 * - Slots (mp_match_setup's entry, inside mp_match_start): after the local humans, bots fill the match
 *   up to Configure's Max# Players ([0x00862C84]) less the humans in the lobby, each on the smaller
 *   team (the user 2026-12-02: "split evenly"), classes of the map's era as conker_MpStart picks them.
 *   Kind FD, so the level's character set-up (char_spawn_setup 0x002B2690) makes them bots. After
 *   mp_match_start our slots are put back to FD (its last loop frees remote players' old slots).
 * - The AI's set-up the local game does (task_mp_init's route timers 0x00341880 + bots_init_records
 *   0x0036B940; bots_routes_setup with the type reading 1 for the call) and its per-frame part (the
 *   1 s route timer tick 0x00341960, bots_update with the type reading 1 until its team strategy
 *   0x00371160 has run, so bot_think itself runs online).
 * - The bot range: bots_set_player_range 0x0036FC80 puts the first bot index (+0xC of the bots state
 *   [0x0084B330]) after every player when networked, so no slot would think; for the call the
 *   networked flag [0x00863D11] reads 0 and the range starts after the local humans, as in Dumbots.
 * - lobby_no_opposition 0x0028FA80: a host whose bots will fill the other team may start alone.
 * - The level scripts ask "a Dumbots game?" (question 22 of 0x00378020) at the level's load and give the
 *   bots their objectives only then: the host's answer is yes (net_bots_script_query). Without it the bots
 *   had nothing to attack: they stayed home (seen 2026-12-02, map 1 and Beach Dead; found by switching the
 *   host to a local game for parts of the load until the bots went out, then logging the questions).
 * - The HUD's name for a bot (name tags, kill list; 0x00348480) is its Dumbots name, as in a local game
 *   (online the lookup read a wild pointer: a crash at the first name tag).
 *
 * Step 1 (this file now): the host only; other machines do not see the bots (step 2), kills by and of
 * bots are not credited (step 3). On by default since 2026-12-03 (the user's list: "online bots on by
 * default" before the friends' test zip); RECOMP_ONLINE_BOTS=0 turns them off (the LAN regression routes
 * without bots), RECOMP_ONLINE_BOTS_MAX=n caps the count.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "net_bots.h"
#include "custom_maps.h"
#include "auto_balance.h"               /* to-do 434: the host's plan with even teams */
#include "game_modes.h"                 /* to-do 439: Infection's start */
#include "net_xnet.h"
#include "online_dumbots.h"

#define GAME_TYPE     0x00863D04u   /* u32: 1 local (Dumbots), 2 System Link, 3 Live */
#define NETWORKED     0x00863D11u   /* u8 */
#define HOST_FLAG     0x00862C5Cu   /* u8 */
#define MAX_PLAYERS   0x00862C84u   /* u8: Configure's Max# Players (System Link) */
#define SLOT_KIND     0x00849894u   /* u8 x16: 0/1 local, F6 remote, FD bot, FF free */
#define SLOT_TEAM     0x007761A0u   /* u32 x16 */
#define SLOT_CLASS    0x007761F4u   /* u8 x16: index into the class table */
#define SLOT_BOTBYTE  0x00849884u   /* u8 x16: the bot list's third byte (0) */
#define MACHINES      0x00864EC8u   /* remote machines, 0xA50 each */
#define MACHINE_COUNT 0x00864EC1u   /* s8 */
#define MAP_INDEX     0x0077627Cu   /* s8 */
#define MAP_RECORDS   0x00776F28u   /* + 0x28 a map: -> record, +4 its era */
#define CLASS_COUNT   0x00777EC4u
#define CLASSES       0x00777ED0u   /* 0x40 a class: +8 side (Tediz), +0x18 era */
#define BOTS_STATE    0x0084B330u   /* -> the bots state (0x14E70): +0xC first bot, +0xD players */
#define ROUTE_TIMER   0x008758DCu   /* float: the 1 s route timer tick's countdown */
#define FRAME_DT      0x007FA21Cu   /* float: this frame's seconds */
#define CHARS         0x0084A5F8u   /* -> characters, 0x6D0 each; +0x568 its controller */
#define PLAYER_COUNT  0x006BCFEBu   /* s8 */

extern void sub_00341880(void);     /* bots_route_timers_alloc */
extern void sub_0036B940(void);     /* bots_init_records */
extern void sub_00341960(void);     /* bots_route_timers_tick */
extern void sub_0036BC20(void);     /* bots_update */
extern void sub_003418D0(void);     /* the route timers' free */

static int s_on = -1;
static int s_max = -1;
static int s_in_start;              /* inside mp_match_start */
static int s_nbots;                 /* bots this match start put in */
static uint8_t s_slots[16];         /* their slots */
static int s_level;                 /* this level's AI set up by us (task_mp_init .. task_mp_exit) */
static int s_timers;                /* we allocated the route timers */
static int s_flip;                  /* bots_update running with the type reading 1 */
static uint32_t s_flip_old;
static int s_frames;
static ULONGLONG s_log_at;
static int s_noopp_logged;
static int s_bots_log;              /* RECOMP_BOTS_LOG=1: route set-up calls; a local game's bots too */
static int s_setup_intel = -1;       /* to-do 364: the online setup's intelligence at this match start (-1 none) */
static int s_q22_off;               /* RECOMP_ONLINE_BOTS_Q22=0: the scripts' "Dumbots?" as online (test) */
static void host_collect(void);     /* step 2, below */
static void host_send(void);

#define LOCAL_MASK    0x0086E980u   /* u8: the local players signed in */
#define LOCAL_TEAM    0x00862CC0u   /* u32 x2: the local players' teams (mp_match_start's source) */
#define TWO_LOCAL     0x00864EBDu   /* u8: a second local player */

typedef struct {                    /* one bot of the host's (its plan / the roster) */
    uint8_t slot, team, cls;        /* its slot on the host, team, class index */
    char name[17];
} PlanBot;

static void bot_name(int s, char *out);
static void client_reserve(void);
static void client_reserve_after(void);
static void host_send_roster(int now);
static int is_fake(uint16_t id);
static void host_watch_joins(void);
static void host_send_leaves(void);
static void wp_frame(void);         /* probe: the bots' weapons (item 49) */
static void wp_client(void);
static void flash_shots_arm(int s);
static void proj_shots_frame(void);
int net_bots_on(void)
{
    if (s_on < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS");
        const char *m = getenv("RECOMP_ONLINE_BOTS_MAX");
        const char *l = getenv("RECOMP_BOTS_LOG");
        const char *q22 = getenv("RECOMP_ONLINE_BOTS_Q22");
        s_bots_log = l && *l == '1';
        s_q22_off = q22 && *q22 == '0';
        s_on = !(e && *e == '0');       /* on by default (the user 2026-12-03); RECOMP_ONLINE_BOTS=0: off */
        s_max = m && *m ? atoi(m) : 15;
        if (s_max < 0 || s_max > 15)
            s_max = 15;
        fprintf(stderr, "[OBOTS] online bots %s (at most %d)\n", s_on ? "on" : "off (RECOMP_ONLINE_BOTS=0)", s_max);
    }
    return s_on;
}

/* ---- calls into the game (its registers kept) ---------------------------------------------------- */

static void call0(void (*f)(void))
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address: the callee's ret pops it */
    f();
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
}

/* An online match this copy hosts, with bots in its slots. */
static int host_bot_match(void)
{
    int s;
    if (!net_bots_on() || MEM32(GAME_TYPE) != 2u || !MEM8(HOST_FLAG))
        return 0;
    for (s = 0; s < 16; s++)
        if (MEM8(SLOT_KIND + (uint32_t)s) == 0xFDu)
            return 1;
    return 0;
}

/* ---- slots ------------------------------------------------------------------------------------- */

static uint8_t s_was_bot[16];       /* host: a bot of this match by its number, for the results list after it
                                     * (until the next match starts; a bot that left for a joiner is cleared) */

/* ---- a bot's number (to-do 386; docs/research/mp/386-bots-handover-plan.md section 6) -----------------
 * Every copy knows a bot by its number (its network id FAKE_BASE + the number): the bot's slot on the host that
 * started the match, kept for the whole match, also when another copy takes over as host. The other copies key
 * everything by it (stand-ins, records, the roster, BOT_LEAVE, held deaths, projectiles); the host keeps a table
 * number <-> its own slot. On the first host it is "number = slot". */
static uint8_t s_num_slot[16] = {   /* host: a bot's number -> its slot here (0xFF none) */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static uint8_t s_slot_num[16] = {   /* host: a slot here -> the number of the bot in it (0xFF none) */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

static uint8_t s_replaces[16];      /* host: by number, the leaving host's player (j + 1) this bot took the place of
                                     * (to-do 386 step 4; the roster's spare byte 6), 0 none */

static void nums_clear(void)
{
    memset(s_num_slot, 0xFF, sizeof s_num_slot);
    memset(s_slot_num, 0xFF, sizeof s_slot_num);
    memset(s_replaces, 0, sizeof s_replaces);
}

static void num_set(int num, int slot)
{
    if (num < 0 || num > 15 || slot < 0 || slot > 15)
        return;
    if (s_num_slot[num] < 16u)
        s_slot_num[s_num_slot[num]] = 0xFF;
    if (s_slot_num[slot] < 16u)
        s_num_slot[s_slot_num[slot]] = 0xFF;
    s_num_slot[num] = (uint8_t)slot;
    s_slot_num[slot] = (uint8_t)num;
}

static void num_drop_slot(int slot)
{
    if (slot < 0 || slot > 15 || s_slot_num[slot] > 15u)
        return;
    s_num_slot[s_slot_num[slot]] = 0xFF;
    s_slot_num[slot] = 0xFF;
}

/* Host: the number of the bot in a slot here (its slot when the table has none: the first host's numbering). */
static int num_of_slot(int slot)
{
    if (slot < 0 || slot > 15)
        return slot;
    return s_slot_num[slot] < 16u ? s_slot_num[slot] : slot;
}

/* Host: the slot here of a bot's number (-1 none). */
static int slot_of_num(int num)
{
    if (num < 0 || num > 15)
        return -1;
    if (s_num_slot[num] < 16u)
        return s_num_slot[num];
    return s_slot_num[num] > 15u ? num : -1;     /* not numbered (the table empty): number = slot */
}

void net_bots_match_start(int begin)
{
    int i, fixed = 0;
    if (begin) {
        s_in_start = 1;
        s_nbots = 0;
        s_noopp_logged = 0;
        memset(s_was_bot, 0, sizeof s_was_bot);
        nums_clear();                   /* a new match: the bots get their numbers in net_bots_match_setup */
        return;
    }
    s_in_start = 0;
    if (net_bots_on() && MEM32(GAME_TYPE) == 2u && !MEM8(HOST_FLAG)) {
        client_reserve_after();
        return;
    }
    for (i = 0; i < s_nbots; i++) {
        uint32_t a = SLOT_KIND + s_slots[i];
        if (MEM8(a) != 0xFDu) {
            MEM8(a) = 0xFDu;
            fixed++;
        }
    }
    if (s_nbots)
        fprintf(stderr, "[OBOTS] match started: %d bots, %d slots put back; players %d, networked %u\n",
                s_nbots, fixed, (int8_t)MEM8(PLAYER_COUNT), MEM8(NETWORKED));
}

/* The bots a match start puts in (host): after the local humans, up to Max# Players less every human,
 * each on the smaller team, classes of the map's era. at_start: inside mp_match_start (the local humans
 * are in their slots, the rest free); else the lobby, from the signed-in players as mp_match_start will
 * place them. The lobby sends this plan to the other machines (the roster, step 2) and the match start
 * makes the same one, so a client knows before its level loads which slots the host's bots take.
 * Returns the bots' count (0 none); *why = the log's words. */
static int plan_bots(PlanBot *out, int at_start, char *why, size_t whyn)
{
    int s, m, local = 0, remote = 0, p, n, nb = 0, team[2] = { 0, 0 }, k[2] = { 0, 0 };
    int tediz[16], shc[16], nt = 0, ns = 0, map;
    uint32_t i, ncls, rec;

    if (at_start) {
        /* mp_match_start has put the local humans first (kind = their local index), the rest free */
        for (s = 0; s < 16; s++) {
            if (MEM8(SLOT_KIND + (uint32_t)s) == 0xFFu)
                break;
            local++;
            team[MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u]++;
        }
    } else {
        for (s = 0; s < 2; s++)          /* as mp_match_start places them */
            if (MEM8(LOCAL_MASK) >> s & 1u || (s == 1 && MEM8(TWO_LOCAL))) {
                local++;
                team[MEM32(LOCAL_TEAM + 4u * (uint32_t)s) & 1u]++;
            }
    }
    for (m = 0; m < (int8_t)MEM8(MACHINE_COUNT) && m < 15; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
        for (s = 0; s < 2; s++)
            if (MEM8(e + 0x758u) >> s & 1u) {
                remote++;
                team[MEM32(e + 4u + 4u * (uint32_t)s) & 1u]++;
            }
    }
    p = MEM8(MAX_PLAYERS);
    if (p < 2 || p > 16)
        p = 16;
    n = p - local - remote;
    if (n > 16 - local - remote)
        n = 16 - local - remote;
    if (n > s_max)
        n = s_max;
    if (n <= 0) {
        snprintf(why, whyn, "%d players of %d, no bots", local + remote, p);
        return 0;
    }
    map = (int8_t)MEM8(MAP_INDEX);
    rec = map >= 0 ? MEM32(MAP_RECORDS + 0x28u * (uint32_t)map) : 0;
    ncls = MEM32(CLASS_COUNT);
    for (i = 0; rec && i < ncls && i < 64; i++) {    /* this era's classes, by side (+8) */
        uint32_t c = CLASSES + 0x40u * i;
        if (MEM32(c + 0x18u) != MEM32(rec + 4u))
            continue;
        if (MEM32(c + 8u)) {
            if (nt < 16)
                tediz[nt++] = (int)i;
        } else if (ns < 16) {
            shc[ns++] = (int)i;
        }
    }
    if (!nt || !ns) {
        snprintf(why, whyn, "map %d: no classes of its era on both sides (%d / %d), no bots", map, nt, ns);
        return 0;
    }
    {
        /* To-do 364: the online setup (X Configure's Dumbots page, online_dumbots.c) says the bots: its teams'
         * bots, the longer team losing first while they don't fit the free places; each bot's class the one
         * of its kind on its side in this era (else the side's classes in turn, as without a setup). */
        OnlineBotsSetup su;
        if (online_dumbots_setup(&su)) {
            int want[2] = { su.n[0], su.n[1] }, used[2] = { 0, 0 };
            while (want[0] + want[1] > n) {
                int t = want[0] < want[1] ? 1 : 0;
                if (!want[t])
                    t ^= 1;
                want[t]--;
            }
            auto_balance_plan(team, want, su.n);    /* to-do 434: the humans counted */
            for (s = local; s < 16 && nb < want[0] + want[1]; s++) {
                int t = used[0] < want[0] && (used[1] >= want[1] || team[0] <= team[1]) ? 0 : 1;
                /* (a bot Auto Balance moved over keeps the kind it had on its own side) */
                const int over = used[t] - su.n[t];
                int kind = over < 0 ? su.kind[t][used[t]] : su.kind[!t][(want[!t] + over) % 15], c = -1;
                PlanBot *b = &out[nb++];
                for (i = 0; rec && i < ncls && i < 64; i++) {
                    uint32_t cl = CLASSES + 0x40u * i;
                    if (MEM32(cl + 0x18u) == MEM32(rec + 4u) && !MEM32(cl + 8u) == !t
                        && (int)MEM32(cl + 0x14u) == kind) {
                        c = (int)i;
                        break;
                    }
                }
                b->slot = (uint8_t)s;
                b->team = (uint8_t)t;
                b->cls = (uint8_t)(c >= 0 ? c : t ? tediz[used[1] % nt] : shc[used[0] % ns]);
                bot_name(s, b->name);
                team[t]++;
                used[t]++;
            }
            s_setup_intel = su.intelligence;
            if (!nb) {
                snprintf(why, whyn, "Max# Players %d, %d local + %d remote; the online setup: %d + %d bots, none "
                         "placed", p, local, remote, su.n[0], su.n[1]);
                return 0;
            }
            snprintf(why, whyn, "Max# Players %d, %d local + %d remote; the online setup %d + %d -> %d + %d bots "
                     "in slots %d-%d, intelligence %d; teams %d / %d (map %d)", p, local, remote, su.n[0], su.n[1],
                     used[0], used[1], out[0].slot, out[nb - 1].slot, su.intelligence, team[0], team[1], map);
            return nb;
        }
        s_setup_intel = -1;
    }
    for (s = local; s < 16 && nb < n; s++) {
        int t = team[0] <= team[1] || gm_mode_next(GM_INF, -1) ? 0 : 1;     /* to-do 439: all SHC at the start */
        PlanBot *b = &out[nb++];
        b->slot = (uint8_t)s;
        b->team = (uint8_t)t;
        b->cls = (uint8_t)(t ? tediz[k[1]++ % nt] : shc[k[0]++ % ns]);
        bot_name(s, b->name);
        team[t]++;
    }
    snprintf(why, whyn, "Max# Players %d, %d local + %d remote -> %d bots in slots %d-%d; teams %d / %d (map %d)",
             p, local, remote, nb, out[0].slot, out[nb - 1].slot, team[0], team[1], map);
    return nb;
}

void net_bots_match_setup(void)
{
    PlanBot plan[16];
    char why[160];
    int i, n;

    if (!s_in_start || !net_bots_on() || MEM32(GAME_TYPE) != 2u)
        return;
    if (!MEM8(HOST_FLAG)) {
        client_reserve();               /* step 2: the host's bots get slots before the level loads */
        return;
    }
    n = plan_bots(plan, 1, why, sizeof why);
    for (i = 0; i < n; i++) {
        uint32_t u = plan[i].slot;
        if (MEM8(SLOT_KIND + u) != 0xFFu)
            continue;
        MEM8(SLOT_KIND + u) = 0xFDu;
        MEM32(SLOT_TEAM + 4u * u) = plan[i].team;
        MEM8(SLOT_CLASS + u) = plan[i].cls;
        MEM8(SLOT_BOTBYTE + u) = 0;
        s_slots[s_nbots++] = (uint8_t)u;
        num_set((int)u, (int)u);        /* its number for the match: its slot here (the first host) */
    }
    if (n > 0 && s_setup_intel >= 0 && s_setup_intel <= 4) {
        /* to-do 364: the online setup's intelligence, where mp_match_setup reads Dumbots' (the working copy's
         * +0x296 [0x0086298E] -> [0x00776563]; the bots' aim reads it too) */
        MEM8(0x0086298Eu) = (uint8_t)s_setup_intel;
    }
    fprintf(stderr, "[OBOTS] match start: %s\n", why);
    host_send_roster(1);                /* at once: a client starting now has the final list */
}

/* ---- the AI ------------------------------------------------------------------------------------ */

static int client_prepares(void);      /* to-do 386, below */
static int s_prepared;              /* client: the bots' AI state set up at this level's load (to-do 386) */

void net_bots_level_init(void)
{
    uint32_t st;
    s_level = host_bot_match();
    s_frames = 0;
    if (!s_level) {
        /* To-do 386 (plan docs/research/mp/386-bots-handover-plan.md section 5): a client that holds the host's
         * bots sets up the same AI state as the host (the route timers, the slot records, both teams' strategies;
         * the scripts then give the teams their objectives, question 22), unused unless it becomes the host. */
        if (client_prepares()) {
            call0(sub_00341880);        /* bots_route_timers_alloc */
            s_timers = 1;
            call0(sub_0036B940);        /* bots_init_records */
            s_prepared = 1;
            fprintf(stderr, "[OBOTS] client: the bots' AI state set up as the host's (for a handover)\n");
        }
        return;
    }
    call0(sub_00341880);                /* bots_route_timers_alloc */
    s_timers = 1;
    call0(sub_0036B940);                /* bots_init_records */
    st = MEM32(BOTS_STATE);
    fprintf(stderr, "[OBOTS] level set up for the host's bots: first bot %d, players %d\n",
            st ? (int8_t)MEM8(st + 0xCu) : -1, st ? (int8_t)MEM8(st + 0xDu) : -1);
}

void net_bots_level_exit(void)
{
    if (s_timers && MEM32(BOTS_STATE))
        call0(sub_003418D0);
    if (s_level)
        fprintf(stderr, "[OBOTS] level ended after %d bot frames\n", s_frames);
    s_timers = 0;
    s_level = 0;
    s_prepared = 0;
}

static void log_bots(void)
{
    uint32_t chars = MEM32(CHARS), st = MEM32(BOTS_STATE);
    int s, n = (int8_t)MEM8(PLAYER_COUNT);
    char line[1024];
    size_t len = 0;
    if (!chars || !st)
        return;
    for (s = 0; s < n && s < 16; s++) {
        uint32_t c = chars + 0x6D0u * (uint32_t)s, ctl;
        if (MEM8(SLOT_KIND + (uint32_t)s) != 0xFDu || !(ctl = MEM32(c + 0x568u)))
            continue;
        len += (size_t)snprintf(line + len, sizeof line - len, " %d:t%u/%u/L%d/%.0f,%.0f,%.0f", s,
                                MEM32(SLOT_TEAM + 4u * (uint32_t)s), MEM32(ctl + 0x204u),
                                (int8_t)MEM8(0x008761F8u + 0x24u * (uint32_t)s), MEMF(c + 0x78u),
                                MEMF(c + 0x7Cu), MEMF(c + 0x80u));
        if (len >= sizeof line - 64)
            break;
    }
    fprintf(stderr, "[OBOTS] frame %d: range %d-%d, bots (slot:team/state/x,y,z)%s\n", s_frames,
            (int8_t)MEM8(st + 0xCu), (int8_t)MEM8(st + 0xDu), line);
}

void net_bots_frame(void)
{
    float t;
    ULONGLONG now;
    net_bots_on();
    if (s_bots_log && MEM32(GAME_TYPE) == 1u && MEM32(BOTS_STATE)) {
        now = GetTickCount64();         /* RECOMP_BOTS_LOG=1: a local game's bots, to compare */
        if (now - s_log_at >= 10000u) {
            s_log_at = now;
            log_bots();
        }
        wp_frame();
        proj_shots_frame();             /* RECOMP_BOTS_FLASH_SHOTS=1 in a local game: its bots' bazooka shots */
        return;
    }
    if (!s_level)
        return;
    if (MEM32(GAME_TYPE) != 2u || !MEM8(HOST_FLAG) || !MEM32(BOTS_STATE))
        return;                         /* not the host any more (migration: step 6) */
    t = MEMF(ROUTE_TIMER) - MEMF(FRAME_DT);
    MEMF(ROUTE_TIMER) = t;
    if (t < 0.0f) {                     /* task_mp_update's type-1 part */
        MEMF(ROUTE_TIMER) = 1.0f;
        call0(sub_00341960);
    }
    s_flip_old = MEM32(GAME_TYPE);
    s_flip = 1;
    MEM32(GAME_TYPE) = 1;               /* until the team strategy has run (net_bots_strategy_done) */
    call0(sub_0036BC20);
    MEM32(GAME_TYPE) = s_flip_old;
    s_flip = 0;
    wp_frame();
    host_collect();                     /* step 2: the bots to the other machines */
    host_send();
    host_watch_joins();                 /* step 5: a bot leaves for a joiner */
    host_send_leaves();
    s_frames++;
    now = GetTickCount64();
    if (s_frames == 1 || now - s_log_at >= 10000u) {
        s_log_at = now;
        log_bots();
    }
}

void net_bots_strategy_done(void)
{
    static int s_whole = -1;            /* RECOMP_ONLINE_BOTS_TYPE1=1: the whole AI update as type 1 (test) */
    if (s_whole < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_TYPE1");
        s_whole = e && *e == '1';
        if (s_whole)
            fprintf(stderr, "[OBOTS] test: the bots' whole AI update runs as a local game (type 1)\n");
    }
    if (s_flip && !s_whole) {
        MEM32(GAME_TYPE) = s_flip_old;
        s_flip = 0;
    }
}

uint32_t net_bots_type_begin(void)
{
    uint32_t old;
    net_bots_on();
    if (s_bots_log)
        fprintf(stderr, "[OBOTS] bots_routes_setup called: type %u, host bots %d, state %08X\n",
                MEM32(GAME_TYPE), host_bot_match(), MEM32(BOTS_STATE));
    if (!host_bot_match() && !client_prepares())    /* to-do 386: a client that holds them too */
        return 0;
    old = MEM32(GAME_TYPE);
    MEM32(GAME_TYPE) = 1;
    fprintf(stderr, "[OBOTS] bot routes set up for the host's bots%s\n", MEM8(HOST_FLAG) ? "" : " (a client's copy)");
    return old | 0x80000000u;
}

void net_bots_type_end(uint32_t saved)
{
    if (saved)
        MEM32(GAME_TYPE) = saved & 0x7FFFFFFFu;
}

/* The HUD's name for a character (name tags, kill list lines; 0x00348480): a bot's name is the
 * Dumbots name of its slot only in a local game (0x0034850B); online it was looked up as a
 * player's profile ([0x00862CD0 + 4 * slot], other globals past slot 1) and the text draw read a
 * wild pointer (a crash at the first name tag, seen 2026-12-02). */
uint32_t net_bots_name_begin(uint32_t ch)
{
    uint32_t ctl, old;
    if (!s_level || MEM32(GAME_TYPE) != 2u || ch < 0x00010000u || ch >= 0x84000000u)
        return 0;
    ctl = MEM32(ch + 0x568u);
    if (ctl < 0x00010000u || ctl >= 0x84000000u || MEM32(ctl + 0xBCu) != 1u)
        return 0;
    old = MEM32(GAME_TYPE);
    MEM32(GAME_TYPE) = 1;
    return old | 0x80000000u;
}

/* The bots' sight cursors (2026-12-04, progress item 44: the friend, a client: "the bots aren't even trying to
 * kill him"). bots_set_player_range also puts the team strategy's round-robin cursors (bots state +0x1A..+0x1E:
 * which human / bot / character pair 0x00371160 sight-tests next, a few a frame) back to the first bot, and a
 * networked game (task_mp_update 0x00369590: [0x00863D11] set) calls it every frame. The original never had
 * bots online, so it never mattered; the host's bots then sight-tested only the first few pairs, every frame
 * again (RECOMP_SIGHT_LOG=1: targets 2-6 only): bots past slot 6 and every remote player were never "seen",
 * only listed at close range, and a remote player was never shot at. The cursors are kept when the range
 * (+0xC first bot, +0xD players) stays the same (RECOMP_ONLINE_BOTS_CURSORS=0 = as before). */
static uint8_t s_cursors[5], s_range[2];
static int s_keep_cursors = -1;

uint32_t net_bots_range_begin(void)
{
    uint32_t old, st;
    if (!host_bot_match())
        return 0;
    if (s_keep_cursors < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_CURSORS");
        s_keep_cursors = !(e && *e == '0');
        fprintf(stderr, "[OBOTS] the bots' sight cursors kept from frame to frame: %s\n",
                s_keep_cursors ? "on" : "off (RECOMP_ONLINE_BOTS_CURSORS=0)");
    }
    st = MEM32(BOTS_STATE);
    if (st) {
        int i;
        for (i = 0; i < 5; i++)
            s_cursors[i] = MEM8(st + 0x1Au + (uint32_t)i);
        s_range[0] = MEM8(st + 0xCu);
        s_range[1] = MEM8(st + 0xDu);
    }
    old = MEM8(NETWORKED);
    MEM8(NETWORKED) = 0;
    return old | 0x100u;
}

void net_bots_range_end(uint32_t saved)
{
    uint32_t st;
    if (!saved)
        return;
    MEM8(NETWORKED) = (uint8_t)saved;
    st = MEM32(BOTS_STATE);
    if (s_keep_cursors && st && MEM8(st + 0xCu) == s_range[0] && MEM8(st + 0xDu) == s_range[1]) {
        int i;
        for (i = 0; i < 5; i++)
            MEM8(st + 0x1Au + (uint32_t)i) = s_cursors[i];
    }
}

/* The level scripts' questions to the game (0x00378020; [esp+8] = which, 0-31; the answer in eax):
 * 9 = the players (networked: every player [0x006BCFEB]; else the local humans [0x006BCFEC]), 12 = every
 * player, 20 = networked, 21 = the authority (online: the host flag), 22 = a local Dumbots game (type 1),
 * 23 = [0x00862C66]. At a level's load the scripts ask 22, 23, 12, 21 and 27; a local game and an online
 * one answer them alike except 22 (map 1, 2026-12-02: 1 / 0). The scripts set the bots' objectives only
 * when 22 says Dumbots: online the host's bots had nothing to attack (map 1: team 1 hopped at a point in
 * its spawn with an empty route, team 0 roamed its own half; Beach Dead: the SHC stayed in their landing
 * craft) and no shot was fired. So the host of an online match with bots answers 22 as Dumbots does
 * (RECOMP_ONLINE_BOTS_Q22=0: as online, to compare). RECOMP_BOTS_LOG=1 logs each question's answer
 * once a level (again when it changes). */
static void script_probe_question(uint32_t q);

void net_bots_script_query(uint32_t q)
{
    static uint32_t s_seen[32];
    static uint8_t s_seen_level;
    uint32_t a = g_eax;
    int fix = 0;
    net_bots_on();
    if (q == 22u && !a && host_bot_match() && !s_q22_off) {
        g_eax = 1;
        fix = 1;
    } else if (q == 22u && !a && client_prepares()) {
        g_eax = 1;                      /* to-do 386: the teams' objectives on a client too, for a handover */
        fix = 2;
    }
    if (!s_bots_log || q >= 32u)
        return;
    script_probe_question(q);
    if (s_seen_level != MEM8(0x007FA1F8u)) {
        memset(s_seen, 0, sizeof s_seen);
        s_seen_level = MEM8(0x007FA1F8u);
    }
    if (s_seen[q] == (a | 0x80000000u))
        return;
    s_seen[q] = a | 0x80000000u;
    fprintf(stderr, "[OBOTS] script question %u: %d%s (type %u, networked %u, from 0x%08X)\n", q, (int)a,
            fix == 1 ? " -> 1 (Dumbots, for the host's bots)"
                     : fix == 2 ? " -> 1 (a client that holds the host's bots, for a handover)" : "",
            MEM32(GAME_TYPE), MEM8(NETWORKED), MEM32(g_esp - 4u));
}

/* "Is this character controlled on this machine?" (0x00281B00; char_take_hit and the explosion / damage
 * code ask it before they apply a hit): in a local game always; online only for this machine's own
 * players (net_local_index_of_char), its vehicles and the host's objects. The host's bots are the
 * host's: yes. Without it nobody took damage from or gave damage to a bot online (2026-12-02: no bot
 * died in 80 s of a 16-player map-1 match; the original's died within 40 s). */
/* "Controlled here?" (0x00281B00) for something a bot owns: the game asks it of a bullet's or explosion's hit
 * source too (0x002F06F0: a scratch character whose owner handle is the shooter), walks to the owner as
 * 0x00315260 does and asks whether that is a local player. A host bot is not one, so on the host no bot's
 * bullet, grenade or blast ever counted: it hurt nobody there and no hit message went to the victim's
 * machine (2026-12-04, the user watching the test copies: the client's Sneeker "is taking no damage from
 * enemies"). The owner walk below follows the same handles (+0x23C: +0 the object, +4 its serial against
 * the object's +0xB0 when +0x18 is set; characters only). RECOMP_ONLINE_BOTS_OWNED=0: the bot itself only. */
static uint32_t owner_root(uint32_t x)
{
    uint32_t chars = MEM32(CHARS), h, t;
    int step;
    for (step = 0; step < 8; step++) {
        h = MEM32(x + 0x23Cu);
        if (h < 0x00010000u || h >= 0x84000000u)
            break;
        t = MEM32(h);
        if (!chars || t < chars || t > chars + 0x36ED0u || (t - chars) % 0x6D0u || !MEM32(t + 0x64u)
            || (MEM8(h + 0x18u) && MEM32(t + 0xB0u) != MEM32(h + 4u)) || t == x)
            break;
        x = t;
    }
    return x;
}

uint32_t net_bots_owner_root(uint32_t x)
{
    return x >= 0x00010000u && x < 0x84000000u ? owner_root(x) : x;
}

int net_bots_controls(uint32_t ch)
{
    uint32_t ctl, type;
    static int s_owned = -1;
    if (!s_level || MEM32(GAME_TYPE) != 2u || !MEM8(HOST_FLAG) || ch < 0x00010000u || ch >= 0x84000000u)
        return 0;
    if (s_owned < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_OWNED");
        s_owned = !(e && *e == '0');
    }
    type = MEM32(ch + 0x64u);
    if (s_owned && type != 1u && type != 0x35u && type != 0x3Eu) {   /* the game's own answer for those */
        uint32_t root = owner_root(ch);
        if (root != ch && MEM32(root + 0x64u) == 1u) {
            static unsigned s_said;
            uint32_t rc = MEM32(root + 0x568u);
            if (s_bots_log && s_said < 30u && rc >= 0x00010000u && rc < 0x84000000u && MEM32(rc + 0xBCu) == 1u)
                fprintf(stderr, "[OBOTS] host: object %08X (type 0x%X) is bot slot %u's: controlled here (#%u)\n", ch,
                        type, (root - MEM32(CHARS)) / 0x6D0u, ++s_said);
            ch = root;
        }
    }
    ctl = MEM32(ch + 0x568u);
    return ctl >= 0x00010000u && ctl < 0x84000000u && MEM32(ctl + 0xBCu) == 1u;
}

/* g_eax = lobby_no_opposition's answer (1: only one team, the start is refused). */
static int client_roster_sides(int n[2]);       /* below: the host's bots by side, 0 = no fresh list */

void net_bots_no_opposition(void)
{
    int m, s, humans = 0, p;
    if (!g_eax || !net_bots_on() || MEM32(GAME_TYPE) != 2u)
        return;
    if (!MEM8(HOST_FLAG)) {
        /* A joiner: the host's bots count as the other side too. Seen 2026-12-15: on the host's side, with only bots
         * against them, his lobby said "No Opposition" and Ready did nothing, also for a match that was running. */
        int n[2] = { 0, 0 };
        if (!client_roster_sides(n))
            return;
        for (s = 0; s < 2; s++)
            if (MEM8(0x0086E980u) >> s & 1u)
                n[MEM32(LOCAL_TEAM + 4u * (uint32_t)s) & 1u]++;
        for (m = 0; m < (int8_t)MEM8(MACHINE_COUNT) && m < 15; m++) {
            uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
            for (s = 0; s < 2; s++)
                if (MEM8(e + 0x758u) >> s & 1u)
                    n[MEM32(e + 4u + 4u * (uint32_t)s) & 1u]++;
        }
        if (n[0] && n[1])
            g_eax = 0;
        return;
    }
    for (s = 0; s < 2; s++)
        if (MEM8(0x0086E980u) >> s & 1u)          /* local players signed in */
            humans++;
    for (m = 0; m < (int8_t)MEM8(MACHINE_COUNT) && m < 15; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
        humans += (MEM8(e + 0x758u) & 1u) + (MEM8(e + 0x758u) >> 1 & 1u);
    }
    p = MEM8(MAX_PLAYERS);
    if (p < 2 || p > 16)
        p = 16;
    if (humans >= p || s_max <= 0)
        return;
    g_eax = 0;
    if (!s_noopp_logged) {
        s_noopp_logged = 1;
        fprintf(stderr, "[OBOTS] one team only, but bots fill the other: the host may start (%d of %d)\n",
                humans, p);
    }
}

/* ==== Step 2: the host's bots on the other machines ==================================================
 *
 * The host fills each bot's PlrTick record with the game's own fill (msg_plrtick_fill 0x0027E2A0, the
 * bot's slot standing in as local player 0 for the call) and sends the records ~20 times a second as
 * our datagram kind 8 (net_xnet_send_bots), up to PER_DGRAM bots a datagram. A client keeps the newest
 * record of each bot and, once a frame (after net_plrtick_send_all 0x0027D8D0), gives it to the game's
 * own apply (msg_plrtick_apply 0x0027F630) with a made-up machine entry of the bot's (in our guest
 * block, never in the machine table: no loop over machines sees it, migration never elects it), so the
 * game's late-join path makes the bot a remote player there and moves it as one.
 * A bot's network id is FAKE_BASE + its number (its slot on the host that started the match; kept after a
 * handover, to-do 386: "a bot's number" above). The id lookups learn it:
 *   net_player_id_from_char 0x00289590 (host: a bot -> its id), net_char_from_player_id 0x00289500
 *   (both: an id -> the bot / its stand-in), net_remote_machine_from_char 0x00289370 (client: a
 *   stand-in -> its entry), net_machine_by_uid 0x00296370 (client: a bot's id -> the host's entry, so
 *   hits on a bot go to the host), net_machine_by_connection 0x00296250 (our apply: the bot's entry). */

#define SESSION       0x00863D08u   /* u8: 0 none, 2 lobby, 3 match */
#define LOCAL_P       0x00862CCBu   /* s8 x2: the local players' slots */
#define LEVEL_NOW     0x007FA1F8u
#define BOT_NAMES     0x00875800u   /* -> 16 Dumbots names, 0x22 bytes (wide) each */
#define PLRTICK_VT    0x00604128u   /* the PlrTick message's vtable */
#define FAKE_BASE     0x7F00u       /* a bot's network id: FAKE_BASE + its number (its slot on the first host) */
#define REC_SIZE      0xA0u         /* a player's record in a PlrTick (+0x44 + 0xA0 j) */
#define MSG_SIZE      0x2C4u
#define ENTRY_SIZE    0xA50u
#define PER_DGRAM     6
#define BOT_BYTES     (8 + 16 + (int)REC_SIZE)  /* slot, team, class, 0, id (u16), 0 (u16), name, record */
#define SEND_MS       50u

extern void sub_0024EDF0(void);     /* the game's malloc (cdecl size) */
extern void sub_0027E2A0(void);     /* msg_plrtick_fill (thiscall msg; j, the destination's entry) */
extern void sub_0027F630(void);     /* msg_plrtick_apply (fastcall msg) */
extern void sub_0027D540(void);     /* net_remote_join_in_progress (ecx entry, eax j; x, y, z) */
extern void sub_00289590(void);     /* net_player_id_from_char (eax char; [esi] u16 id, [edi] u32 j; eax 1 = found) */

typedef struct {
    int have, fresh;
    uint32_t from;                  /* the host's peer id */
    uint8_t team, cls;
    uint16_t id;
    char name[17];
    uint8_t rec[REC_SIZE];
    ULONGLONG at;
} BotRx;

static uint32_t s_mem;              /* our guest block: the message, a scratch entry, 16 bot entries */
static uint8_t s_press[16][4];      /* host: each bot's press bytes since the last send */
static ULONGLONG s_sent_at;
static uint32_t s_sends, s_sent_bots;
static BotRx s_rx[16];              /* client: by the bot's slot on the host */
static int s_ent_used[16];          /* client: the bot's entry is set up */
static int s_mapped[16];            /* client: its stand-in's slot, as last logged (-1 none) */
static uint32_t s_probe[16];
static int s_joined[16];            /* client: the game's join done for the bot's stand-in */
static uint32_t s_apply_entry, s_apply_conn;
static uint8_t s_rx_level;
static int s_rx_logged;
static ULONGLONG s_rx_log_at;
static void client_held_deaths(void);   /* step 3, below */
static void proj_received(const uint8_t *d, int len);
static void client_proj_apply(void);
static void host_send_proj(void);

#define FAKE_AT(m, s) ((m) + MSG_SIZE + ENTRY_SIZE * (1u + (uint32_t)(s)))
#define IK_AT(m)      ((m) + MSG_SIZE + ENTRY_SIZE * 17u)   /* step 3: an InformKiller message */
#define IK_SIZE       0x60u
#define PROJ_AT(m)    (IK_AT(m) + IK_SIZE)   /* step 3: a projectile message (vtable 0x00604208) */
#define PROJ_SIZE     0x58u

static uint32_t guest_mem(void)
{
    const uint32_t size = MSG_SIZE + ENTRY_SIZE * 17u + IK_SIZE + PROJ_SIZE;   /* + step 3's messages */
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    uint32_t m;
    if (s_mem)
        return s_mem;
    g_esp -= 4;
    MEM32(g_esp) = size;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address */
    sub_0024EDF0();
    m = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
    if (m < 0x00010000u || m >= 0x84000000u) {
        fprintf(stderr, "[OBOTS] no guest memory for the bots' records\n");
        return 0;
    }
    memset((void *)XBOX_PTR(m), 0, size);
    s_mem = m;
    fprintf(stderr, "[OBOTS] guest block %08X (%u bytes)\n", m, size);
    return m;
}

static uint32_t valid_ptr(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u ? a : 0;
}

static uint32_t char_ctl(int s)
{
    uint32_t chars = MEM32(CHARS), c;
    if (!chars || s < 0 || s > 15)
        return 0;
    c = chars + 0x6D0u * (uint32_t)s;
    return MEM32(c + 0x64u) ? valid_ptr(MEM32(c + 0x568u)) : 0;
}

static void bot_name(int s, char *out)
{
    uint32_t base = MEM32(BOT_NAMES), a;
    int i, k = (MEM8(TWO_LOCAL) ? s - 2 : s - 1) & 15;
    out[0] = 0;
    if (!valid_ptr(base))
        return;
    a = base + 0x22u * (uint32_t)k;
    for (i = 0; i < 16; i++) {
        uint16_t w = MEM16(a + 2u * (uint32_t)i);
        if (!w)
            break;
        out[i] = w >= 0x20 && w < 0x80 ? (char)w : '_';
        out[i + 1] = 0;
    }
}

/* Host, every frame after bots_update: the presses since the last send. The "fired" byte ctl +0x309 is an
 * event: the weapon code sets it at every shot (0x002FC240, right after the ammo is spent) and
 * net_plrtick_send_all, for this machine's own players, ORs it into the next record and then clears it
 * every frame (+0x308 = +0x309, +0x309 = 0); a client replays one shot of a remote player per record that
 * carries it (0x00300740 -> the weapon's replay, e.g. the bazooka's 0x0031B8D0, which clears it again).
 * Nothing cleared it for a host bot (the original never sent bots): after a bot's first shot every record
 * said "fired", so each of its stand-ins replayed a shot 20 times a second (progress item 49: the joiner's
 * Demolisher stand-ins fired 5303 bazooka shots against the host's 41, `_work\mp6\wp_online2`; the user:
 * "rapidly spamming his rocket launcher"). Cleared here as for a local player. Offline it stays latched,
 * as in the original (nothing sends it there). RECOMP_ONLINE_BOTS_FIRED=0: as before (test). */
static void host_collect(void)
{
    int s;
    static int s_clear = -1;
    if (s_clear < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_FIRED");
        s_clear = !(e && *e == '0');
        fprintf(stderr, "[OBOTS] host: a bot's \"fired\" byte cleared every frame as a local player's: %s\n",
                s_clear ? "on" : "off (RECOMP_ONLINE_BOTS_FIRED=0)");
    }
    for (s = 0; s < 16; s++) {
        uint32_t ctl;
        if (MEM8(SLOT_KIND + (uint32_t)s) != 0xFDu || !(ctl = char_ctl(s)))
            continue;
        s_press[s][0] |= MEM8(ctl + 0x309u);
        s_press[s][1] |= MEM8(ctl + 0x38Cu);
        s_press[s][2] |= MEM8(ctl + 0x2E1u);
        s_press[s][3] |= MEM8(ctl + 0x38Eu);
        if (s_clear && MEM32(ctl + 0xBCu) == 1u) {
            MEM8(ctl + 0x308u) = MEM8(ctl + 0x309u);
            MEM8(ctl + 0x309u) = 0;
        }
    }
}

/* The killer in a bot's record (to-do 379, the user 2026-12-06: "Fix the bots not showing in the kill feed
 * properly"). The fill turns the kill list's killer slot (ctl +0x3A4 - 1) into an id (+0x5C id, +0x60 j;
 * 0 / 4 = nobody) with net_player_id_from_char, while the bot stands in as local player 0: a bot that killed
 * itself (its own rocket or grenade at close range) came out as the host's own player, and the host's
 * player as nobody. The clients built their kill line from it: "drop-h <weapon> Earl Yoist" where the host
 * said "Earl Yoist just died" (`_work\mp6\kf379_1`, 9 of 33 lines). Asked again here with the local players
 * back, from the fill's own call site (id_caller_ok: a bot gets its id). RECOMP_ONLINE_BOTS_KILLER=0: as
 * before (test). */
static void host_fill_killer(uint32_t rec, uint32_t ctl)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    int8_t k = (int8_t)MEM8(ctl + 0x3A4u);
    uint32_t chars = MEM32(CHARS);
    static int s_redo = -1;
    if (s_redo < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_KILLER");
        s_redo = !(e && *e == '0');
        fprintf(stderr, "[OBOTS] host: a bot's killer looked up with the local players back: %s\n",
                s_redo ? "on" : "off (RECOMP_ONLINE_BOTS_KILLER=0)");
    }
    if (!s_redo || k <= 0 || k > 16 || !chars)
        return;
    g_eax = chars + 0x6D0u * (uint32_t)(k - 1);
    g_esi = rec + 0x5Cu;
    g_edi = rec + 0x60u;
    g_esp -= 4;
    MEM32(g_esp) = 0x0027EB2Fu;         /* the return address of the fill's own call */
    sub_00289590();
    if (!g_eax) {                       /* as the fill: nobody */
        MEM32(rec + 0x60u) = 4;
        MEM16(rec + 0x5Cu) = 0;
    }
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
}

/* One bot's record from the game's own fill: its slot as local player 0 for the call, its presses and
 * pending event as net_plrtick_send_all hands a local player's over (the scratch entry's +0xA2D..). */
static void host_fill(uint32_t m, int s, uint32_t ctl)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    uint32_t e = m + MSG_SIZE;
    uint8_t keep[4], lp0 = MEM8(LOCAL_P), mask = MEM8(LOCAL_MASK);
    MEM8(e + 0xA2Du) = 0;
    MEM8(e + 0xA2Eu) = 0;
    MEM32(e + 0xA30u) = 0;
    MEM32(e + 0xA34u) = 0;
    if (MEM8(ctl + 0x5BCu)) {
        MEM8(e + 0xA2Du) = MEM8(ctl + 0x5BCu);
        MEM8(e + 0xA2Eu) = MEM8(ctl + 0x5BDu);
        MEM32(e + 0xA30u) = MEM32(ctl + 0x5C0u);
        MEM32(e + 0xA34u) = MEM32(ctl + 0x5C4u);
    }
    keep[0] = MEM8(ctl + 0x309u);
    keep[1] = MEM8(ctl + 0x38Cu);
    keep[2] = MEM8(ctl + 0x2E1u);
    keep[3] = MEM8(ctl + 0x38Eu);
    MEM8(ctl + 0x309u) = s_press[s][0];
    MEM8(ctl + 0x38Cu) = s_press[s][1];
    MEM8(ctl + 0x2E1u) = s_press[s][2];
    MEM8(ctl + 0x38Eu) = s_press[s][3];
    MEM8(LOCAL_P) = (uint8_t)s;
    MEM8(LOCAL_MASK) = 1;
    memset((void *)XBOX_PTR(m), 0, MSG_SIZE);
    MEM32(m) = PLRTICK_VT;
    g_ecx = m;
    g_esp -= 4;
    MEM32(g_esp) = e;                   /* the destination's entry */
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* j */
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address (the fill returns with ret 8) */
    sub_0027E2A0();
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
    MEM8(LOCAL_P) = lp0;
    MEM8(LOCAL_MASK) = mask;
    host_fill_killer(m + 0x44u, ctl);   /* record j 0 */
    MEM8(ctl + 0x309u) = keep[0];
    MEM8(ctl + 0x38Cu) = keep[1];
    MEM8(ctl + 0x2E1u) = keep[2];
    MEM8(ctl + 0x38Eu) = keep[3];
    memset(s_press[s], 0, sizeof s_press[s]);
}

/* Host, every frame: the bots' records to every peer ~20 times a second. */
static void host_send(void)
{
    uint8_t dg[4 + PER_DGRAM * BOT_BYTES];
    int s, n = 0, off = 4;
    uint32_t m;
    ULONGLONG now = GetTickCount64();
    static int s_send_on = -1;          /* RECOMP_ONLINE_BOTS_SEND=0: no records filled or sent (test) */
    if (s_send_on < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_SEND");
        s_send_on = !(e && *e == '0');
    }
    if (!s_send_on || MEM8(SESSION) != 3u || now - s_sent_at < SEND_MS || !(m = guest_mem()))
        return;
    s_sent_at = now;
    for (s = 0; s < 16; s++) {
        uint32_t ctl;
        uint8_t *p;
        char name[17];
        if (MEM8(SLOT_KIND + (uint32_t)s) != 0xFDu || !(ctl = char_ctl(s)))
            continue;
        host_fill(m, s, ctl);
        p = dg + off;
        p[0] = (uint8_t)num_of_slot(s); /* the bot's number (to-do 386): the other copies' key */
        p[1] = (uint8_t)MEM32(SLOT_TEAM + 4u * (uint32_t)s);
        p[2] = MEM8(SLOT_CLASS + (uint32_t)s);
        p[3] = 0;
        p[4] = (uint8_t)((FAKE_BASE + (unsigned)p[0]) & 0xFFu);
        p[5] = (uint8_t)((FAKE_BASE + (unsigned)p[0]) >> 8);
        p[6] = p[7] = 0;
        bot_name(s, name);
        memset(p + 8, 0, 16);
        memcpy(p + 8, name, strlen(name) < 16 ? strlen(name) : 16);
        memcpy(p + 24, (const void *)XBOX_PTR(m + 0x44u), REC_SIZE);
        off += BOT_BYTES;
        s_sent_bots++;
        if (++n == PER_DGRAM) {
            dg[0] = 'B'; dg[1] = 1; dg[2] = (uint8_t)n; dg[3] = 0;
            net_xnet_send_bots(dg, off);
            n = 0;
            off = 4;
        }
    }
    if (n) {
        dg[0] = 'B'; dg[1] = 1; dg[2] = (uint8_t)n; dg[3] = 0;
        net_xnet_send_bots(dg, off);
    }
    if (!s_sends++)
        fprintf(stderr, "[OBOTS] host: the bots' records go to the session's peers (%u bots)\n",
                s_sent_bots);
}

/* ---- the roster: which slots the host's bots take ------------------------------------------------
 *
 * A client's level makes a usable character only for a slot that held a player when the level loaded
 * (architecture gotcha 20): a bot that turned up later stayed a placeholder there. So the host sends its
 * bot list, the roster, before the match too: in the lobby its plan (plan_bots, ~4 times a second), at
 * its match start the final list, in the match the list again every second (a joiner into a running
 * match goes through its own match start too). A client's match start (mp_match_setup's entry, as the
 * host's) puts each of them in a free slot after its own humans as a remote player (kind F6), so its
 * level makes a real character there; the bot's records then drive that character (client_apply). */
#define ROW_AT        0x00776280u   /* a player's match row (kills +0, score +2, ...), 0x2C by slot */
#define ROW_BYTES     0x2Cu
#define ROSTER_BYTES  (24 + (int)ROW_BYTES)   /* slot, team, class, 0, id (u16), 0 (u16), name (16), row */
#define ROSTER_MS_LOBBY 250u
#define ROSTER_MS_MATCH 1000u
#define ROSTER_FRESH_MS 3000u       /* a client reserves by a roster at most this old */

static PlanBot s_roster[16];        /* client: the host's list, newest (.slot = the bot's number) */
static int s_roster_n = -1;
static uint8_t s_roster_skill;      /* client: the host's bot skill + 1 (0 unknown; to-do 386) */
static ULONGLONG s_roster_at;
static int s_roster_logged = -2;
static uint8_t s_resv[16] = {       /* client: the host's slot -> the slot reserved here (0xFF none) */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static PlanBot s_resv_bot[16];      /* client: the reserved bots' roster lines, by the host's slot */
static int s_resv_n;
static void client_prepare(int s);
static void client_leaver_bot(int num, int j, const PlanBot *b);   /* to-do 386 step 4, at the file's end */
static void client_rows(void);
static void client_bot_left(int s, const char *why);
static void client_bot_side(int s, uint32_t fe, int team, int cls);     /* to-do 434 */
static ULONGLONG s_gone_at[16];
static ULONGLONG s_roster_sent_at;
static int s_roster_sent_n = -1;
static char s_roster_sig[160];
static uint8_t s_rows_sent[16][ROW_BYTES];  /* host: the bots' rows as last sent (a change goes out at once) */
static uint8_t s_roster_row[16][ROW_BYTES]; /* client: each bot's row, by the host's slot */

static void host_send_roster(int now)
{
    uint8_t dg[4 + 16 * ROSTER_BYTES];
    PlanBot plan[16];
    char why[160];
    int i, n = 0, in_match = MEM8(SESSION) == 3u;
    ULONGLONG t = GetTickCount64();
    if (!net_bots_on() || MEM32(GAME_TYPE) != 2u || !MEM8(HOST_FLAG))
        return;
    if (!now && t - s_roster_sent_at < (in_match ? ROSTER_MS_MATCH : ROSTER_MS_LOBBY)) {
        int changed = 0;                /* a bot's kills / score changed: at once (the boards) */
        for (i = 0; in_match && i < 16 && !changed; i++)
            changed = MEM8(SLOT_KIND + (uint32_t)i) == 0xFDu
                      && memcmp(s_rows_sent[i], (const void *)XBOX_PTR(ROW_AT + ROW_BYTES * (uint32_t)i),
                                ROW_BYTES);
        if (!changed)
            return;
    }
    s_roster_sent_at = t;
    if (in_match || now) {              /* the bots in their slots */
        for (i = 0; i < 16; i++) {
            if (MEM8(SLOT_KIND + (uint32_t)i) != 0xFDu)
                continue;
            plan[n].slot = (uint8_t)i;
            plan[n].team = (uint8_t)MEM32(SLOT_TEAM + 4u * (uint32_t)i);
            plan[n].cls = MEM8(SLOT_CLASS + (uint32_t)i);
            bot_name(i, plan[n].name);
            n++;
        }
        snprintf(why, sizeof why, "%d bots in their slots", n);
    } else {
        n = plan_bots(plan, 0, why, sizeof why);
    }
    for (i = 0; i < n; i++) {
        uint8_t *p = dg + 4 + ROSTER_BYTES * i;
        size_t len = strlen(plan[i].name);
        memset(p, 0, ROSTER_BYTES);
        /* the bot's number (to-do 386): in the match and at its start the number of the bot in that slot; the
         * lobby's plan names the slots the match start will give, which are their numbers */
        p[0] = (uint8_t)(in_match || now ? num_of_slot(plan[i].slot) : plan[i].slot);
        p[1] = plan[i].team;
        p[2] = plan[i].cls;
        /* the bots' skill + 1 (to-do 386: a client sets it up as the host's, for a handover; 0 = the setup's own) */
        p[3] = (uint8_t)(s_setup_intel >= 0 && s_setup_intel <= 4 ? s_setup_intel + 1 : 0);
        /* to-do 386 step 4: the leaving host's player (j + 1) this bot took the place of: each copy puts its stand-in
         * in that player's slot there */
        p[6] = (uint8_t)(in_match && p[0] < 16u ? s_replaces[p[0]] : 0);
        p[4] = (uint8_t)((FAKE_BASE + p[0]) & 0xFFu);
        p[5] = (uint8_t)((FAKE_BASE + p[0]) >> 8);
        memcpy(p + 8, plan[i].name, len < 16 ? len : 16);
        if (in_match || now) {          /* its kills / score row (the boards on the other machines) */
            memcpy(p + 24, (const void *)XBOX_PTR(ROW_AT + ROW_BYTES * plan[i].slot), ROW_BYTES);
            memcpy(s_rows_sent[plan[i].slot], p + 24, ROW_BYTES);
        }
    }
    dg[0] = 'B'; dg[1] = 2; dg[2] = (uint8_t)n; dg[3] = (uint8_t)in_match;
    i = net_xnet_send_bots(dg, 4 + ROSTER_BYTES * n);
    if (strcmp(why, s_roster_sig) || now) {   /* the log: when the list changes */
        snprintf(s_roster_sig, sizeof s_roster_sig, "%s", why);
        s_roster_sent_n = n;
        fprintf(stderr, "[OBOTS] host: roster sent to %d peers (%s): %s\n", i,
                in_match ? "match" : now ? "match start" : "lobby", why);
    }
}

/* Every frame (frame_timer_update's hook, the game thread): the host's roster in the lobby and match. */
static void script_probe_tick(void);   /* to-do 386's probe, at the file's end */

void net_bots_tick(void)
{
    uint8_t ses;
    wp_client();                        /* probe (RECOMP_BOTS_LOG=1): a client's stand-ins' shots */
    script_probe_tick();                /* probe (RECOMP_BOTS_LOG=1): the level scripts, every copy (to-do 386) */
    if (!net_bots_on() || MEM32(GAME_TYPE) != 2u || !MEM8(HOST_FLAG))
        return;
    ses = MEM8(SESSION);
    if (ses == 2u || ses == 3u)
        host_send_roster(0);
}

static void roster_received(const uint8_t *d, int len)
{
    int i, n = d[2];
    if (n > 16 || 4 + n * ROSTER_BYTES > len)
        return;
    for (i = 0; i < n; i++) {
        const uint8_t *p = d + 4 + ROSTER_BYTES * i;
        s_roster[i].slot = p[0] & 15u;
        s_roster[i].team = p[1];
        s_roster[i].cls = p[2];
        if (p[3] >= 1u && p[3] <= 5u)
            s_roster_skill = p[3];
        memcpy(s_roster[i].name, p + 8, 16);
        s_roster[i].name[16] = 0;
        memcpy(s_roster_row[s_roster[i].slot], p + 24, ROW_BYTES);
        if (d[3] && p[6] >= 1u && p[6] <= 2u)  /* to-do 386 step 4: in the leaving host's player's place */
            client_leaver_bot(s_roster[i].slot, p[6] - 1, &s_roster[i]);
    }
    if (d[3]) {
        int s, k, listed;
        for (s = 0; s < 16; s++) {      /* a stand-in the host no longer lists: gone (a lost BOT_LEAVE) */
            if (!s_ent_used[s])
                continue;
            for (k = 0, listed = 0; k < n; k++)
                listed |= s_roster[k].slot == s;
            if (!listed)
                client_bot_left(s, "not in the host's list");
        }
        client_rows();                  /* the bots' kills / score into their stand-ins' rows */
    }
    s_roster_n = n;
    s_roster_at = GetTickCount64();
    if (s_roster_logged != n) {
        s_roster_logged = n;
        fprintf(stderr, "[OBOTS] client: the host's roster: %d bots (%s)\n", n, d[3] ? "match" : "lobby");
    }
}

static int client_roster_sides(int n[2])
{
    int i;
    if (s_roster_n <= 0 || GetTickCount64() - s_roster_at > ROSTER_FRESH_MS)
        return 0;
    for (i = 0; i < s_roster_n; i++)
        n[s_roster[i].team & 1u]++;
    return 1;
}

/* Client, at its match start (mp_match_setup's entry, inside mp_match_start: its own humans are in the
 * first slots, the rest free): each bot of the host's roster gets the next free slot as a remote player
 * (kind F6), its team and class, so the level loads a character for it and mp_match_setup counts it. The
 * game's remote humans are not in a slot yet (they get the first free one at their first PlrTick). */
static void client_reserve(void)
{
    int i, s = 0, n = 0;
    memset(s_resv, 0xFF, sizeof s_resv);
    s_resv_n = 0;
    if (s_roster_n <= 0 || GetTickCount64() - s_roster_at > ROSTER_FRESH_MS) {
        fprintf(stderr, "[OBOTS] client: match start with no fresh roster (%d bots, %llu ms old): none reserved\n",
                s_roster_n, s_roster_n < 0 ? 0ull : (unsigned long long)(GetTickCount64() - s_roster_at));
        return;
    }
    if (s_roster_skill)                 /* to-do 386: the host's bot skill, where mp_match_setup reads it (the
                                         * host's net_bots_match_setup), so a takeover keeps it */
        MEM8(0x0086298Eu) = (uint8_t)(s_roster_skill - 1u);
    for (i = 0; i < s_roster_n; i++) {
        uint32_t u;
        while (s < 16 && MEM8(SLOT_KIND + (uint32_t)s) != 0xFFu)
            s++;
        if (s == 16)
            break;
        u = (uint32_t)s;
        MEM8(SLOT_KIND + u) = 0xF6u;
        MEM32(SLOT_TEAM + 4u * u) = s_roster[i].team & 1u;
        MEM8(SLOT_CLASS + u) = s_roster[i].cls;
        MEM8(SLOT_BOTBYTE + u) = 0;
        s_resv[s_roster[i].slot & 15u] = (uint8_t)s;
        s_resv_bot[s_roster[i].slot & 15u] = s_roster[i];
        n++;
    }
    s_resv_n = n;
    for (i = 0; i < 16; i++)            /* their entries now: the level's first frames look them up */
        if (s_resv[i] < 16u)
            client_prepare(i);
    fprintf(stderr, "[OBOTS] client: match start: %d of the host's %d bots get slots here (from %d)\n", n,
            s_roster_n, n ? s_resv[s_roster[0].slot & 15u] : -1);
}

/* Client, after mp_match_start: its last loop frees the slots of real remote players; ours are put
 * back as remote players should anything have freed them. */
static void client_reserve_after(void)
{
    int s, fixed = 0;
    for (s = 0; s < 16; s++) {
        uint8_t mine = s_resv[s];
        if (mine < 16 && MEM8(SLOT_KIND + mine) != 0xF6u) {
            MEM8(SLOT_KIND + mine) = 0xF6u;
            fixed++;
        }
    }
    if (s_resv_n)
        fprintf(stderr, "[OBOTS] client: match started: %d slots held for the host's bots, %d put back; "
                "players %d\n", s_resv_n, fixed, (int8_t)MEM8(PLAYER_COUNT));
}

/* Client (net_xnet's drain, the game thread): a datagram of the host's bots. */
void net_bots_on_datagram(uint32_t from_id, const uint8_t *d, int len)
{
    int i, n;
    if (len >= 4 && d[0] == 'B' && d[1] == 2) {
        roster_received(d, len);
        return;
    }
    if (len >= 4 && d[0] == 'B' && d[1] == 3) {     /* BOT_LEAVE (step 5) */
        for (i = 0; i < d[2] && 4 + i < len; i++)
            if (s_ent_used[d[4 + i] & 15u] || s_resv[d[4 + i] & 15u] < 16u)
                client_bot_left(d[4 + i], "the host's word");
        return;
    }
    if (len >= 4 && d[0] == 'B' && d[1] == 4) {     /* a bot's projectiles (step 3) */
        proj_received(d, len);
        return;
    }
    if (len < 4 || d[0] != 'B' || d[1] != 1)
        return;
    n = d[2];
    if (n > PER_DGRAM || 4 + n * BOT_BYTES > len)
        return;
    for (i = 0; i < n; i++) {
        const uint8_t *p = d + 4 + i * BOT_BYTES;
        BotRx *r = &s_rx[p[0] & 15u];
        if (GetTickCount64() - s_gone_at[p[0] & 15u] < 3000u)
            continue;                   /* it left (step 5): a record still on its way */
        r->have = r->fresh = 1;
        r->from = from_id;
        r->team = p[1];
        r->cls = p[2];
        r->id = (uint16_t)(p[4] | p[5] << 8);
        memcpy(r->name, p + 8, 16);
        r->name[16] = 0;
        memcpy(r->rec, p + 24, REC_SIZE);
        r->at = GetTickCount64();
    }
    if (!s_rx_logged) {
        s_rx_logged = 1;
        fprintf(stderr, "[OBOTS] client: the host's bots' records arrive (%d in the first)\n", n);
    }
}

/* The host's machine entry on a client (its +0 says host), or 0. */
static uint32_t host_entry(void)
{
    int k;
    for (k = 0; k < (int8_t)MEM8(MACHINE_COUNT) && k < 15; k++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)k;
        if (MEM8(e))
            return e;
    }
    return 0;
}

/* Client: a reserved bot's entry, ready before its first record: the game's remote player update
 * (0x00280A70) looks a remote character's entry up every frame from the level's start and frees the
 * character when it finds none (2026-12-03: B's reserved slots came back free before the first record). */
static void client_prepare(int s)
{
    uint32_t m = guest_mem(), fe, he;
    const PlanBot *b = &s_resv_bot[s];
    if (!m || s_resv[s] > 15u)
        return;
    fe = FAKE_AT(m, s);
    memset((void *)XBOX_PTR(fe), 0, ENTRY_SIZE);
    MEM32(fe + 4u) = b->team & 1u;
    MEM32(fe + 0x758u) = 0x01010101u;   /* player 0 in every list kind (net_bots_iter_next) */
    MEM32(fe + 0x75Cu) = 3;             /* in the match */
    MEM8(fe + 0x76Cu) = b->cls;
    memcpy((void *)XBOX_PTR(fe + 0x794u), b->name, 17);
    MEM8(fe + 0x7BCu) = 1;
    MEM16(fe + 0x9D8u) = (uint16_t)(FAKE_BASE + (unsigned)s);
    MEM8(fe + 0x9DAu) = 1;
    he = host_entry();
    MEM32(fe + 0x9DCu) = he ? MEM32(he + 0x9DCu) : 0;
    MEM32(fe + 0xA3Cu) = s_resv[s];
    MEM32(fe + 0xA40u) = 0xFFFFFFFFu;
    /* The state record's "frames since the last record" (+0x6C): the remote player update
     * (0x00280A70) refreshes the character from the record (its energy +0x62 among others) only while
     * it is 0, which an apply sets. Left 0 here it refreshed from an empty record before the first one
     * came: energy 0, and the game killed the bot at once (2026-12-03, B: state 13 before its join). */
    MEM8(fe + 0x2A0u + 0x6Cu) = 1;
    s_ent_used[s] = 1;
    s_mapped[s] = s_resv[s];
    s_joined[s] = 0;
}

/* Client: each bot's kills / score row (from the host's roster) into its stand-in's slot, for the pause
 * scoreboard and the results board (the game's Stats messages carry each machine's own players only). */
static void client_rows(void)
{
    int s;
    if (!s_mem || MEM8(SESSION) != 3u)
        return;
    for (s = 0; s < 16; s++) {
        int32_t slot;
        if (!s_ent_used[s])
            continue;
        slot = (int32_t)MEM32(FAKE_AT(s_mem, s) + 0xA3Cu);
        if (slot >= 0 && slot < 16)
            memcpy((void *)XBOX_PTR(ROW_AT + ROW_BYTES * (uint32_t)slot), s_roster_row[s], ROW_BYTES);
    }
}

/* keep: a new level of the same match: the reserved bots' entries are made again at once. */
static void client_reset(const char *why, int keep)
{
    int s, any = 0;
    for (s = 0; s < 16; s++) {
        any |= s_ent_used[s];
        s_ent_used[s] = 0;
        s_mapped[s] = -1;
        s_joined[s] = 0;
        if (!keep)                      /* a new level of this match: the host's newest records stay */
            s_rx[s].have = s_rx[s].fresh = 0;
    }
    if (!keep) {
        memset(s_resv, 0xFF, sizeof s_resv);
        s_resv_n = 0;
    }
    for (s = 0; s < 16; s++)
        if (s_resv[s] < 16u)
            client_prepare(s);
    if (any)
        fprintf(stderr, "[OBOTS] client: the bots' stand-ins forgotten (%s)%s\n", why,
                keep && s_resv_n ? "; the reserved ones made again" : "");
}

/* Client: the bot's stand-in joins as the apply's own late join does (msg_plrtick_apply 0x0027F7BF..):
 * the first free slot mapped to the bot's entry (0x00299350: entry +0xA3C, kind F6), then
 * net_remote_join_in_progress 0x0027D540 (ecx = the entry, eax = j, stack x, y, z) makes the
 * character. Done here, not by the apply: on a new player the apply also sends a first-contact message
 * (0x002575C0) on the sender's connection, and sent from outside the game's receive loop that send
 * crashed (2026-12-02, twice: 0x00417E30 writing a wild address); its only effect is a client's clock
 * when a host receives it, which does nothing. 1 = joined. */
static int stand_in_join(uint32_t fe, const BotRx *r, int slot)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    const int reserved = slot >= 0;
    if (reserved && MEM32(CHARS) && s_bots_log) {   /* what the level made in the reserved slot */
        uint32_t c = MEM32(CHARS) + 0x6D0u * (uint32_t)slot, ctl = valid_ptr(MEM32(c + 0x568u));
        fprintf(stderr, "[OBOTS] client: reserved slot %d before the join: type 0x%X state %d bc %d energy %d "
                "exists %u at %.0f,%.0f,%.0f\n", slot, MEM32(c + 0x64u), ctl ? (int)MEM32(ctl + 0x204u) : -1,
                ctl ? (int)MEM32(ctl + 0xBCu) : -1, (int)(int16_t)MEM16(c + 0x3AEu),
                valid_ptr(MEM32(0x0084A1B0u)) ? MEM8(MEM32(0x0084A1B0u) + (uint32_t)slot) : 0xFFu,
                MEMF(c + 0x78u), MEMF(c + 0x7Cu), MEMF(c + 0x80u));
    }
    if (!reserved) {                    /* no reservation: the first free slot */
        for (slot = 0; slot < 16 && MEM8(SLOT_KIND + (uint32_t)slot) != 0xFFu; slot++)
            ;
        if (slot == 16)
            return 0;
        MEM8(SLOT_CLASS + (uint32_t)slot) = 0;
        MEM32(fe + 0xA3Cu) = (uint32_t)slot;
        MEM8(SLOT_KIND + (uint32_t)slot) = 0xF6u;
    }
    g_ecx = fe;
    g_eax = 0;                          /* j */
    g_esp -= 4;
    MEM32(g_esp) = (uint32_t)(r->rec[0x10] | r->rec[0x11] << 8 | r->rec[0x12] << 16 | r->rec[0x13] << 24);
    g_esp -= 4;
    MEM32(g_esp) = (uint32_t)(r->rec[0x0C] | r->rec[0x0D] << 8 | r->rec[0x0E] << 16 | r->rec[0x0F] << 24);
    g_esp -= 4;
    MEM32(g_esp) = (uint32_t)(r->rec[0x08] | r->rec[0x09] << 8 | r->rec[0x0A] << 16 | r->rec[0x0B] << 24);
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address */
    sub_0027D540();
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
    fprintf(stderr, "[OBOTS] client: bot %04X (%s) joins in %s slot %d (the game's join: placed at its record)\n",
            r->id, r->name, reserved ? "its reserved" : "the first free", slot);
    return 1;
}

/* Client: a machine's player or another bot already in this slot. */
static int slot_mapped_elsewhere(uint32_t slot, uint32_t fe)
{
    int k, j;
    for (k = 0; k < (int8_t)MEM8(MACHINE_COUNT) && k < 15; k++)
        for (j = 0; j < 2; j++)
            if (MEM32(MACHINES + 0xA50u * (uint32_t)k + 0xA3Cu + 4u * (uint32_t)j) == slot)
                return 1;
    for (k = 0; s_mem && k < 16; k++)
        if (s_ent_used[k] && FAKE_AT(s_mem, k) != fe && MEM32(FAKE_AT(s_mem, k) + 0xA3Cu) == slot)
            return 1;
    return 0;
}

/* Client, every frame after net_plrtick_send_all: each new record through the game's own apply. */
static void client_apply(void)
{
    uint32_t m, he, conn;
    int s;
    /* After the match (4, or 2 while its multiplayer level is still loaded) the bots' entries stay: a
     * client builds its results board then (2026-12-03: forgotten at once, B's board had no bots). */
    if ((MEM8(SESSION) != 3u && MEM8(SESSION) != 4u && !(MEM8(SESSION) == 2u && MEM8(0x007819D5u)))
        || MEM32(GAME_TYPE) != 2u) {
        client_reset("not in a match", 0);
        return;
    }
    if (MEM8(SESSION) != 3u)
        return;                         /* the match is over: nothing applied */
    if (s_rx_level != MEM8(LEVEL_NOW)) {
        client_reset("another level", 1);
        s_rx_level = MEM8(LEVEL_NOW);
    }
    /* No wait for the host's own player here any more: the apply's first contact with a new player
     * (a send on the host's connection that crashed outside the receive loop, 2026-12-02) happens only
     * in its own late join, and every bot is mapped (reserved or joined by us) before its apply.
     * The join and the first apply go together, below: the join switches the character on, and the
     * game's remote update (0x00280A70) then copies its energy from the entry's state record, which only
     * the apply fills: joined alone, the bots had energy 0 and died at once (2026-12-03, B). */
    if (!(m = guest_mem()))
        return;
    he = host_entry();
    conn = he ? MEM32(he + 0x9DCu) : 0;
    for (s = 0; s < 16; s++)            /* a reserved bot not joined yet: its newest record now */
        if (s_ent_used[s] && !s_joined[s] && s_rx[s].have)
            s_rx[s].fresh = 1;
    for (s = 0; s < 16; s++) {
        BotRx *r = &s_rx[s];
        uint32_t fe = FAKE_AT(m, s), slot;
        const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
        const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
        if (!r->fresh)
            continue;
        r->fresh = 0;
        if (!s_ent_used[s]) {
            memset((void *)XBOX_PTR(fe), 0, ENTRY_SIZE);
            MEM32(fe + 0xA3Cu) = 0xFFFFFFFFu;
            MEM32(fe + 0xA40u) = 0xFFFFFFFFu;
            s_ent_used[s] = 1;
            s_mapped[s] = -1;
            s_joined[s] = 0;
        }
        MEM8(fe) = 0;                   /* not the host */
        MEM32(fe + 4u) = r->team;
        MEM8(fe + 0x758u) = 1;          /* player 0 present */
        MEM32(fe + 0x75Cu) = 3;         /* in the match */
        MEM8(fe + 0x76Cu) = r->cls;
        client_bot_side(s, fe, r->team & 1, r->cls);    /* to-do 434: the host moved it to the other side */
        memcpy((void *)XBOX_PTR(fe + 0x794u), r->name, 17);
        MEM8(fe + 0x7BCu) = 1;          /* the name is set */
        MEM16(fe + 0x9D8u) = r->id;
        MEM8(fe + 0x9DAu) = 1;
        MEM32(fe + 0x9DCu) = conn;
        if ((int32_t)MEM32(fe + 0xA3Cu) < 0 && s_resv[s] < 16u
            && MEM8(SLOT_KIND + s_resv[s]) == 0xF6u && !slot_mapped_elsewhere(s_resv[s], fe))
            MEM32(fe + 0xA3Cu) = s_resv[s];   /* the slot reserved at the match start */
        if (MEM32(LEVEL_NOW) != MEM32(0x007FA1F4u))
            continue;                   /* still loading: the apply would not take the record yet */
        if (!s_joined[s] && (int32_t)MEM32(fe + 0xA3Cu) >= 0 && s_resv[s] == MEM32(fe + 0xA3Cu)) {
            /* its first record: the game's join on the reserved slot, as for a remote human. Without it
             * the character the level made stayed at 0,0,0, fell out of the level and came back as a
             * placeholder (2026-12-03: three "just died" lines on B at the start, type 0x42) */
            stand_in_join(fe, r, (int)s_resv[s]);
            s_joined[s] = 1;
        }
        if ((int32_t)MEM32(fe + 0xA3Cu) < 0) {
            if (!stand_in_join(fe, r, -1))
                continue;               /* no free slot: the next record tries again */
            s_joined[s] = 1;
        }
        memset((void *)XBOX_PTR(m), 0, 0x44u);
        MEM32(m) = PLRTICK_VT;
        MEM32(m + 8u) = conn;
        MEM32(m + 0x34u) = 0;           /* j */
        MEM8(m + 0x38u) = 0;            /* no clock: the host's own ticks keep it */
        MEM8(m + 0x40u) = 1;            /* player 0 */
        memcpy((void *)XBOX_PTR(m + 0x44u), r->rec, REC_SIZE);
        s_apply_entry = fe;
        s_apply_conn = conn;
        {
            uint32_t out0 = MEM32(0x007FCB48u), sl = MEM32(fe + 0xA3Cu), ty0 = 0;
            uint8_t lv = MEM8(m + 0x44u + 0x3Fu);
            if (MEM32(CHARS) && sl < 16u)
                ty0 = MEM32(MEM32(CHARS) + 0x6D0u * sl + 0x64u);
            g_ecx = m;
            g_esp -= 4;
            MEM32(g_esp) = 0;           /* return address */
            sub_0027F630();
            g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
            g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
            if (s_bots_log && MEM32(0x007FCB48u) != out0 && sl < 16u && (MEM32(0x007FCB48u) >> sl & 1u))
                fprintf(stderr, "[OBOTS] probe: the apply set bot %04X's out bit (slot %u): message lives %u "
                        "(after %u), j %u, mask %02X, type 0x%X -> 0x%X, msg %08X, event %u, 41 %u, 4F %u\n", r->id,
                        sl, lv, MEM8(m + 0x44u + 0x3Fu), MEM32(m + 0x34u), MEM8(m + 0x40u), ty0,
                        MEM32(MEM32(CHARS) + 0x6D0u * sl + 0x64u), m, MEM8(m + 0x44u + 0x56u),
                        MEM8(m + 0x44u + 0x41u), MEM8(m + 0x44u + 0x4Fu));
        }
        s_apply_entry = 0;
        slot = MEM32(fe + 0xA3Cu);
        {   /* probe: the record's lives byte (+0x3F; 0 = out: the apply makes a placeholder), its
             * event (+0x56), the stand-in's type and out bit */
            uint32_t chars = MEM32(CHARS), ty = 0xFFFFu, key, st = 0xFFu, ctl = 0;
            int out = -1;
            if (chars && slot < 16u) {
                ty = MEM32(chars + 0x6D0u * slot + 0x64u) & 0xFFFFu;
                out = (int)(MEM32(0x007FCB48u) >> slot & 1u);
                if ((ctl = valid_ptr(MEM32(chars + 0x6D0u * slot + 0x568u))) != 0)
                    st = MEM32(ctl + 0x204u) & 0xFFu;
            }
            key = (uint32_t)r->rec[0x3F] | (uint32_t)r->rec[0x56] << 8 | ty << 16 | st << 24;
            key ^= (uint32_t)(out + 1) << 30;
            if (key != s_probe[s] && s_bots_log) {
                s_probe[s] = key;
                fprintf(stderr, "[OBOTS] probe: bot %04X record lives %u event %u; slot %d type 0x%X out %d state %u "
                        "bc %u energy %d at %.0f,%.0f,%.0f\n", r->id, r->rec[0x3F], r->rec[0x56], (int)slot, ty, out, st,
                        ctl ? MEM32(ctl + 0xBCu) : 99u, chars && slot < 16u ? (int)(int16_t)MEM16(chars + 0x6D0u * slot + 0x3AEu) : -1,
                        chars && slot < 16u ? MEMF(chars + 0x6D0u * slot + 0x78u) : 0.0f,
                        chars && slot < 16u ? MEMF(chars + 0x6D0u * slot + 0x7Cu) : 0.0f,
                        chars && slot < 16u ? MEMF(chars + 0x6D0u * slot + 0x80u) : 0.0f);
            }
        }
        if ((int)slot != s_mapped[s]) {
            fprintf(stderr, "[OBOTS] client: bot %04X (%s, team %u) stands in slot %d\n", r->id, r->name,
                    r->team, (int)slot);
            s_mapped[s] = (int)slot;
        }
    }
    client_proj_apply();
    client_held_deaths();
    if (GetTickCount64() - s_rx_log_at >= 10000u) {
        int n = 0, k;
        s_rx_log_at = GetTickCount64();
        for (k = 0; k < 16; k++)
            n += s_ent_used[k] && s_mapped[k] >= 0;
        if (n)
            fprintf(stderr, "[OBOTS] client: %d of the host's bots stand in this match\n", n);
    }
}

/* Probe (RECOMP_BOTS_LOG=1): who carries each flag, on every copy. The flag's "The X have the Flag" line
 * (its update 0x003B54C0) names the team of the character in its carrier byte (+0x251 = slot + 1), read
 * through that character's team record (+0x238). B said "Tediz" for every carrier (2026-12-03). */
static void flag_probe(void)
{
    static uint8_t s_carrier[128];
    uint32_t chars = MEM32(CHARS), c;
    if (!s_bots_log || !chars || MEM8(SESSION) != 3u)
        return;
    for (c = 16; c < 128; c++) {
        uint32_t ch = chars + 0x6D0u * c, who, tr, slot_ch;
        uint8_t k;
        if (!MEM32(ch + 0x64u))
            continue;
        k = MEM8(ch + 0x251u);
        if (k == s_carrier[c])
            continue;
        s_carrier[c] = k;
        if (!k || k > 16u) {
            fprintf(stderr, "[OBOTS] flag probe: object %u (type 0x%X) carried by nobody now (%u)\n", c,
                    MEM32(ch + 0x64u), k);
            continue;
        }
        slot_ch = chars + 0x6D0u * (k - 1u);
        tr = valid_ptr(MEM32(slot_ch + 0x238u));
        who = MEM8(HOST_FLAG) ? (MEM8(SLOT_KIND + k - 1u) == 0xFDu ? FAKE_BASE + (uint32_t)num_of_slot((int)k - 1) : 0)
                              : (net_bots_puppet_entry(slot_ch) ? MEM16(net_bots_puppet_entry(slot_ch) + 0x9D8u) : 0);
        fprintf(stderr, "[OBOTS] flag probe: object %u (type 0x%X, its team %d) carried by slot %u (bot %04X, kind %02X, "
                "slot team %u, team record %d)\n", c, MEM32(ch + 0x64u),
                valid_ptr(MEM32(ch + 0x238u)) ? (int)MEM32(MEM32(ch + 0x238u)) : -1, k - 1u, who,
                MEM8(SLOT_KIND + k - 1u), MEM32(SLOT_TEAM + 4u * (k - 1u)), tr ? (int)MEM32(tr) : -1);
    }
}

/* After net_plrtick_send_all (every machine, every frame in a match). */
void net_bots_plrtick_frame(void)
{
    if (!net_bots_on())
        return;
    flag_probe();
    if (!MEM8(HOST_FLAG))
        client_apply();
    else
        host_send_proj();
}

/* ==== Step 3: kills by and of the host's bots ===========================================================
 *
 * Online a death is credited by the dead player's machine: char_die 0x002CC0A0 sends InformKiller
 * (net_informkiller_send 0x00345B30) with the dead player's last-hit record (ctl +0x648: +6 the killer's
 * machine id, +8 its player, +0xC the kind of kill, +0x10 / +0x14 the dead one, +0x18) to the killer's
 * machine, whose apply (msg_informkiller_apply 0x00345F00) scores it (mp_score_event 0x00242BC0). The
 * game sends it only for a local human (ctl +0xBC = 0), and to a real machine. So, on the host:
 * - a bot dies (char_die's wrapper, net_bots_char_died): killed by another machine's player -> the game's
 *   own InformKiller to that machine; killed by the host's player or a bot -> the apply here;
 * - the host's player dies to a bot (net_informkiller_send's wrapper, net_bots_informkiller): the apply
 *   here instead of a send to nobody.
 * A client's player killed by a bot needs nothing new: its InformKiller goes to the host (the id lookups
 * of step 2), and the host's apply finds the bot by its id. */
#define OWN_ID        0x0086E9A0u   /* u16: this machine's id */

extern void sub_00345F00(void);     /* msg_informkiller_apply (fastcall msg) */
extern void sub_002CC0A0(void);     /* char_die (eax = the character, [esp+4] = the kind; ret): our wrapper */
extern void sub_00345B30(void);     /* net_informkiller_send (ebx = the dead character, [esp+4] = the
                                     * record; ret 4) */

static uint32_t s_kills_here, s_kills_sent;

/* This machine's id as the game writes it into a last-hit record or a message (net_player_id_from_char
 * 0x00289590: [0x0086E9A0], -2 written as -1). */
static uint16_t own_written_id(void)
{
    uint16_t o = MEM16(OWN_ID);
    return o == 0xFFFEu ? 0xFFFFu : o;
}

static void rec_clear(uint32_t rec)  /* as net_informkiller_send leaves it */
{
    MEM8(rec + 4u) = 0;
    MEM16(rec + 6u) = 0xFFFFu;
    MEM32(rec + 8u) = 0xFFFFFFFFu;
    MEM32(rec + 0xCu) = 0x1Fu;
    MEM16(rec + 0x10u) = 0xFFFFu;
    MEM32(rec + 0x14u) = 0xFFFFFFFFu;
    MEM32(rec + 0x18u) = 0x11u;
}

/* The game's own InformKiller apply on this machine, with a message made from the record. */
static void host_credit(uint32_t rec, const char *what)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    uint32_t m = guest_mem(), msg;
    if (!m)
        return;
    msg = IK_AT(m);
    memset((void *)XBOX_PTR(msg), 0, IK_SIZE);
    MEM32(msg + 8u) = 0xFFFFFFFFu;              /* no connection (as the game's factory leaves it): made here, not
                                                   received, so to-do 389's check (net_claims.c) finds no sender */
    MEM16(msg + 0x34u) = MEM16(rec + 6u);       /* the killer */
    MEM32(msg + 0x38u) = MEM32(rec + 8u);
    MEM32(msg + 0x3Cu) = MEM32(rec + 0xCu);     /* the kind of kill */
    MEM16(msg + 0x40u) = MEM16(rec + 0x10u);    /* the dead */
    MEM32(msg + 0x44u) = MEM32(rec + 0x14u);
    MEM32(msg + 0x48u) = MEM32(rec + 0x18u);
    if (s_kills_here++ < 40u || s_bots_log)
        fprintf(stderr, "[OBOTS] host: %s: killer %04X.%d, dead %04X.%d, kind %u: scored here\n", what,
                MEM16(rec + 6u), (int)MEM32(rec + 8u), MEM16(rec + 0x10u), (int)MEM32(rec + 0x14u),
                MEM32(rec + 0xCu));
    g_ecx = msg;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address */
    sub_00345F00();
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
    rec_clear(rec);
}

/* ---- a client's stand-in dies only when the host's bot does ----------------------------------------
 *
 * A client replays the host's bots from their records, hit reactions included, and the reaction's last
 * step (0x002F2950 -> char_die from 0x002F2C24) kills a character whose energy has run out. A stand-in's
 * energy comes from the host's records only in the frames one arrives (the remote player update
 * 0x00280A70), so the replay sometimes killed a stand-in the host's bot outlived (2026-12-03, Fortress
 * Deux: 7 deaths on B, 3 on the host; B then showed the body until the bot came back). A local death of a
 * stand-in now waits for the host's word: its newest record's energy (the state record's +0x62) 0 = the
 * bot is dead there too, and the death goes ahead; still alive after HOLD_MS = dropped. */
#define HOLD_MS 600u
static uint8_t s_hold_kind[16];     /* client: a held death per host slot, its kind + 1 (0 none) */
static ULONGLONG s_hold_at[16];
static int s_die_here;              /* our own char_die call: let it through */

static int stand_in_of(uint32_t ch)
{
    uint32_t chars = MEM32(CHARS);
    int s;
    if (!s_mem || !chars)
        return -1;
    for (s = 0; s < 16; s++) {
        int32_t slot;
        if (!s_ent_used[s])
            continue;
        slot = (int32_t)MEM32(FAKE_AT(s_mem, s) + 0xA3Cu);
        if (slot >= 0 && slot < 16 && chars + 0x6D0u * (uint32_t)slot == ch)
            return s;
    }
    return -1;
}

/* char_die's entry (every machine): 1 = held here (the wrapper skips the original). */
int net_bots_hold_death(uint32_t ch, uint32_t kind)
{
    int s;
    uint8_t energy;
    static int s_hold_on = -1;          /* RECOMP_ONLINE_BOTS_HOLD=0: the old way (test) */
    if (s_hold_on < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_HOLD");
        s_hold_on = !(e && *e == '0');
    }
    if (!s_hold_on || s_die_here || MEM8(HOST_FLAG) || !net_bots_on() || !valid_ptr(ch)
        || (s = stand_in_of(ch)) < 0)
        return 0;
    energy = MEM8(FAKE_AT(s_mem, s) + 0x2A0u + 0x62u);
    if (!energy)
        return 0;                       /* the host's bot is down too */
    if (!s_hold_kind[s]) {
        s_hold_kind[s] = (uint8_t)(kind + 1u);
        s_hold_at[s] = GetTickCount64();
        if (s_bots_log)
            fprintf(stderr, "[OBOTS] client: stand-in %04X's death (kind %u) waits for the host (its energy %u)\n",
                    FAKE_BASE + (unsigned)s, kind, energy);
    }
    return 1;
}

#define DOWN_MS 300u
static uint8_t s_up_seen[16];       /* client: the host's records showed the bot up since its last death */
static ULONGLONG s_down_at[16];     /* client: the host's bot down while its stand-in stands, since */

static void die_here(uint32_t ch, uint32_t kind)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    s_die_here = 1;
    g_eax = ch;
    g_esp -= 4;
    MEM32(g_esp) = kind;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address (char_die's ret pops it; the kind is ours) */
    sub_002CC0A0();
    s_die_here = 0;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
}

/* Client, every frame after the records: each held death goes ahead or is dropped; and the other way
 * round, a stand-in still up DOWN_MS after the host's bot went down dies here too (2026-12-03: bot 7F05
 * died on the host, its stand-in on B stayed up until the bot's respawn moved it). */
static void client_held_deaths(void)
{
    uint32_t chars = MEM32(CHARS);
    ULONGLONG now = GetTickCount64();
    int s;
    for (s = 0; s < 16; s++) {
        uint32_t fe, ch, ctl;
        int32_t slot;
        uint8_t energy;
        if (!s_ent_used[s] || !s_joined[s] || !s_mem || !chars
            || (slot = (int32_t)MEM32(FAKE_AT(s_mem, s) + 0xA3Cu)) < 0 || slot > 15) {
            s_hold_kind[s] = 0;
            s_up_seen[s] = 0;
            s_down_at[s] = 0;
            continue;
        }
        fe = FAKE_AT(s_mem, s);
        ch = chars + 0x6D0u * (uint32_t)slot;
        ctl = valid_ptr(MEM32(ch + 0x568u));
        energy = MEM8(fe + 0x2A0u + 0x62u);
        if (s_hold_kind[s]) {
            if (!energy) {
                uint32_t kind = s_hold_kind[s] - 1u;
                s_hold_kind[s] = 0;
                s_up_seen[s] = 0;
                if (s_bots_log)
                    fprintf(stderr, "[OBOTS] client: stand-in %04X dies now (the host's bot is down; held %llu ms)\n",
                            FAKE_BASE + (unsigned)s, (unsigned long long)(now - s_hold_at[s]));
                die_here(ch, kind);
            } else if (now - s_hold_at[s] > HOLD_MS) {
                s_hold_kind[s] = 0;
                if (s_bots_log)
                    fprintf(stderr, "[OBOTS] client: stand-in %04X stays up (the host's bot has energy %u)\n",
                            FAKE_BASE + (unsigned)s, energy);
            }
            continue;
        }
        if (energy) {
            s_up_seen[s] = 1;
            s_down_at[s] = 0;
        } else if (s_up_seen[s] && ctl && MEM32(ctl + 0x204u) == 0u) {
            if (!s_down_at[s])
                s_down_at[s] = now;
            else if (now - s_down_at[s] > DOWN_MS) {
                s_down_at[s] = 0;
                s_up_seen[s] = 0;
                if (s_bots_log)
                    fprintf(stderr, "[OBOTS] client: the host's bot %04X is down: its stand-in dies here too\n",
                            FAKE_BASE + (unsigned)s);
                die_here(ch, 2u);
            }
        } else
            s_down_at[s] = 0;
    }
}

static void bot_death_credit(uint32_t ch, uint32_t from, uint32_t kind);

/* After char_die (every machine): a host bot's death credited. */
void net_bots_char_died(uint32_t ch, uint32_t from, uint32_t kind)
{
    if (!MEM8(HOST_FLAG) && valid_ptr(ch) && net_bots_puppet_entry(ch)) {
        static unsigned s_dead_logged;  /* client: a stand-in died here (the host's word, or a fall) */
        if (s_dead_logged++ < 40u || s_bots_log)
            fprintf(stderr, "[OBOTS] client: stand-in %04X dies at %.0f,%.0f,%.0f (kind %u, from 0x%08X; state now %u; "
                    "the host's energy %u)\n",
                    MEM16(net_bots_puppet_entry(ch) + 0x9D8u), MEMF(ch + 0x78u), MEMF(ch + 0x7Cu), MEMF(ch + 0x80u),
                    kind, from, valid_ptr(MEM32(ch + 0x568u)) ? MEM32(MEM32(ch + 0x568u) + 0x204u) : 0xFFFFu,
                    MEM8(net_bots_puppet_entry(ch) + 0x2A0u + 0x62u));
        return;
    }
    if (s_bots_log && MEM8(HOST_FLAG) && valid_ptr(ch) && MEM32(CHARS) && ch >= MEM32(CHARS)
        && (ch - MEM32(CHARS)) / 0x6D0u < 16u && MEM8(SLOT_KIND + (ch - MEM32(CHARS)) / 0x6D0u) == 0xFDu)
        fprintf(stderr, "[OBOTS] host: bot %04X char_die (kind %u, from 0x%08X, s_level %d, bc %u)\n",
                FAKE_BASE + (unsigned)((ch - MEM32(CHARS)) / 0x6D0u), kind, from, s_level,
                valid_ptr(MEM32(ch + 0x568u)) ? MEM32(MEM32(ch + 0x568u) + 0xBCu) : 99u);
    bot_death_credit(ch, from, kind);
}

/* After char_set_dead 0x002CB810 (esi = the character, [esp+4] = the kind; every machine): the one step every death
 * takes, char_die's and the movement routines' own copies of it (to-do 477, 2026-12-17). Those copies (0x002F1E60,
 * 0x002CD100, 0x002D6570, 0x002E0640, 0x002E34D0, ... about twenty) send InformKiller for a local human just as
 * char_die does but never call char_die, so a host's bot killed through one of them was never scored: in a Gun Game
 * test match on 1.1.0b1, a bot blown away by a Bazooka died with its last-hit record filled in (killer, kind 7) and no
 * char_die at all; the host's own Bazooka kills of bots scored +0 three times of three, the bots' and the joiner's
 * often (the user's own play of 1.1.0b1 online, also hit by a friend: "Kills were counted either way, but upgrades
 * did not work properly"). Now the
 * credit is made here too; after char_die's own call it finds the record already cleared (once only). A class change
 * (kind 0x14) is never a kill. */
void net_bots_dead_state(uint32_t ch, uint32_t from, uint32_t kind)
{
    static int s_on = -1;               /* RECOMP_ONLINE_BOTS_DEAD=0: char_die's deaths only (the 1.1.0b1 way) */
    if (s_on < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_DEAD");
        s_on = !(e && *e == '0');
    }
    if (!s_on || kind == 0x14u || !MEM8(HOST_FLAG) || !net_bots_on())
        return;
    if (s_bots_log && valid_ptr(ch) && MEM32(CHARS) && ch >= MEM32(CHARS)
        && (ch - MEM32(CHARS)) / 0x6D0u < 16u && MEM8(SLOT_KIND + (ch - MEM32(CHARS)) / 0x6D0u) == 0xFDu)
        fprintf(stderr, "[OBOTS] host: bot %04X dead (kind %u, from 0x%08X)\n",
                FAKE_BASE + (unsigned)((ch - MEM32(CHARS)) / 0x6D0u), kind, from);
    bot_death_credit(ch, from, kind);
}

/* A host bot's death: its last-hit record scored here or sent to the killer's machine, then cleared. */
static void bot_death_credit(uint32_t ch, uint32_t from, uint32_t kind)
{
    uint32_t ctl, rec;
    uint16_t killer;
    if (!s_level || MEM32(GAME_TYPE) != 2u || !MEM8(HOST_FLAG) || !valid_ptr(ch))
        return;
    ctl = valid_ptr(MEM32(ch + 0x568u));
    if (!ctl || MEM32(ctl + 0xBCu) != 1u)
        return;
    if (!(rec = valid_ptr(MEM32(ctl + 0x648u)))) {
        if (s_bots_log)
            fprintf(stderr, "[OBOTS] host: bot %04X died (kind %u, from 0x%08X) with no last-hit record at all\n",
                    FAKE_BASE + (unsigned)((ch - MEM32(CHARS)) / 0x6D0u), kind, from);
        return;
    }
    if (MEM32(rec + 0xCu) == 0x1Fu) {   /* no hit recorded (or already credited) */
        if (s_bots_log)
            fprintf(stderr, "[OBOTS] host: bot %04X died (kind %u, from 0x%08X) with no last hit recorded\n",
                    FAKE_BASE + (unsigned)((ch - MEM32(CHARS)) / 0x6D0u), kind, from);
        return;
    }
    killer = MEM16(rec + 6u);
    /* Nobody's kill (a fall, the level): mp_last_hit_record 0x00345AB0 writes id FFFF and player -1. The host's
     * own player is id FFFF too (net_player_id_from_char 0x00289590 gives this machine's id, -2 written as -1),
     * but with its player number 0 / 1: taken for nobody's, the host's kills of bots scored nowhere (to-do 418,
     * the user 2026-12-10: "the bot kills do not show on the scoreboard or grant +CP for the host"). */
    if (killer == 0xFFFFu && MEM32(rec + 8u) == 0xFFFFFFFFu) {
        if (s_bots_log)
            fprintf(stderr, "[OBOTS] host: bot %04X died (kind %u, from 0x%08X): nobody's kill (record kind %u)\n",
                    FAKE_BASE + (unsigned)((ch - MEM32(CHARS)) / 0x6D0u), kind, from, MEM32(rec + 0xCu));
        rec_clear(rec);
        return;
    }
    if (killer == own_written_id() || is_fake(killer)) {
        host_credit(rec, "a bot died");
        return;
    }
    {   /* another machine's player: the game's own message to it */
        const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
        const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
        if (s_kills_sent++ < 40u || s_bots_log)
            fprintf(stderr, "[OBOTS] host: a bot died: killer %04X.%d (another machine), kind %u: InformKiller "
                    "sent\n", killer, (int)MEM32(rec + 8u), MEM32(rec + 0xCu));
        g_ebx = ch;
        g_esp -= 4;
        MEM32(g_esp) = rec;
        g_esp -= 4;
        MEM32(g_esp) = 0;               /* return address (ret 4 pops both) */
        sub_00345B30();
        g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
        g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
    }
}

/* net_informkiller_send's entry (every machine; ebx = the dead, rec = its record): 1 = done here (the
 * wrapper skips the original). The host's player killed by a bot: no machine to send to, so the apply
 * here. */
int net_bots_informkiller(uint32_t dead, uint32_t rec)
{
    if (s_bots_log && MEM8(HOST_FLAG) && valid_ptr(rec))  /* to-do 477: the host's own player's deaths told */
        fprintf(stderr, "[OBOTS] probe: host InformKiller: killer %04X.%d kind %u (+0x18 %u), dead %04X.%d (char "
                "%08X, bc %u)\n", MEM16(rec + 6u), (int)MEM32(rec + 8u), MEM32(rec + 0xCu), MEM32(rec + 0x18u),
                MEM16(rec + 0x10u), (int)MEM32(rec + 0x14u), dead,
                valid_ptr(dead) && valid_ptr(MEM32(dead + 0x568u)) ? MEM32(MEM32(dead + 0x568u) + 0xBCu) : 99u);
    if (s_bots_log && !MEM8(HOST_FLAG) && valid_ptr(rec))
        fprintf(stderr, "[OBOTS] probe: client InformKiller: killer %04X.%d kind %u (+0x18 %u), dead %04X.%d; "
                "bot's id: %s\n", MEM16(rec + 6u), (int)MEM32(rec + 8u), MEM32(rec + 0xCu), MEM32(rec + 0x18u),
                MEM16(rec + 0x10u), (int)MEM32(rec + 0x14u),
                is_fake(MEM16(rec + 6u)) ? (host_entry() ? "to the host's entry" : "no host entry") : "no");
    if (!s_level || MEM32(GAME_TYPE) != 2u || !MEM8(HOST_FLAG) || !valid_ptr(rec))
        return 0;
    if (MEM32(rec + 0xCu) == 0x1Fu || !is_fake(MEM16(rec + 6u)))
        return 0;
    host_credit(rec, "killed by a bot");
    return 1;
}

/* ---- the owner of a kill: a bot in a vehicle or at a mounted gun (item 34 / 47) -------------------------
 *
 * The kill bookkeeping (0x00241000, from char_take_hit) asks 0x00240F70 whose a hit is: a character's root
 * owner, or for a vehicle / mounted gun (a character of type 0x35 with its object at +0x570) the network
 * id of the one in its seat (object +0x32 id, +0x34 j; offline its seat +0x1F0 directly). A bot in the seat
 * has no network id of its own there (the gameplay callers of net_player_id_from_char get the machine's
 * own id for it: giving them the bot's broke the bots' fighting, see id_caller_ok), so online the hit was
 * the host's player's: the host's player "killed" a client the bot shot (credited to the host) or itself
 * (a team kill), on every machine (2026-12-04, Fortress Deux: weapon 46, `_work\mp6\killc3`). Now the
 * seat's character answers when it is a bot (the host) or a bot's stand-in (a client), as offline. */
static int bot_char(uint32_t d)
{
    uint32_t chars = MEM32(CHARS);
    if (!chars || d < chars || (d - chars) % 0x6D0u || (d - chars) / 0x6D0u > 15u)
        return 0;
    if (MEM8(HOST_FLAG))
        return s_level && MEM8(SLOT_KIND + (d - chars) / 0x6D0u) == 0xFDu;
    return net_bots_puppet_entry(d) != 0;
}

uint32_t net_bots_kill_owner(uint32_t obj, uint32_t res)
{
    static unsigned s_lines;
    static int s_on = -1;               /* RECOMP_ONLINE_BOTS_SEAT=0: the game's answer (test) */
    uint32_t chars = MEM32(CHARS), o, d, h, first, x = obj;
    int step;
    if (s_on < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_SEAT");
        s_on = !(e && *e == '0');
    }
    if (!net_bots_on() || !MEM8(NETWORKED) || !valid_ptr(obj) || !chars)
        return res;
    for (step = 0; step < 8 && x; step++) {   /* the object, then its owners (as the root walk 0x00315260) */
        h = valid_ptr(MEM32(x + 0x23Cu));
        first = h ? valid_ptr(MEM32(h)) : 0;
        if (first && h && MEM8(h + 0x18u) && MEM32(first + 0xB0u) != MEM32(h + 4u))
            first = 0;                  /* a stale handle */
        o = MEM32(x + 0x64u) == 0x35u ? valid_ptr(MEM32(x + 0x570u)) : 0;
        d = o ? valid_ptr(MEM32(o + 0x1F0u)) : 0;
        if (o && !(d && bot_char(d)) && first && bot_char(first))
            d = first;                  /* its owner (the one who got in: the client's from the host's message) */
        if (o && d && bot_char(d)) {
            if (d != res && (s_lines++ < 60u || s_bots_log))
                fprintf(stderr, "[OBOTS] the hit of object %d (step %d) is the bot's in it (slot %u), not slot %d's "
                        "(seat id %04X.%d)%s\n", x >= chars ? (int)((x - chars) / 0x6D0u) : -1, step,
                        (d - chars) / 0x6D0u, res ? (int)((res - chars) / 0x6D0u) : -1, MEM16(o + 0x32u),
                        (int)MEM32(o + 0x34u), s_on ? "" : " (switch off: as the game)");
            return s_on ? d : res;
        }
        if (!first || first == x)
            break;
        x = first;
    }
    if (s_bots_log && s_lines < 300u && obj != res && MEM32(obj + 0x64u) != 1u) {
        h = valid_ptr(MEM32(obj + 0x23Cu));
        first = h ? valid_ptr(MEM32(h)) : 0;
        s_lines++;
        fprintf(stderr, "[OBOTS] probe: kill owner of object %08X (type 0x%X, +0x570 %08X) -> slot %d; its owner handle "
                "-> %08X (type 0x%X, slot %d)\n", obj, MEM32(obj + 0x64u), MEM32(obj + 0x570u),
                res ? (int)((res - chars) / 0x6D0u) : -1, first, first ? MEM32(first + 0x64u) : 0u,
                first && first >= chars ? (int)((first - chars) / 0x6D0u) : -1);
    }
    return res;
}

/* ---- probe (RECOMP_BOTS_LOG=1): this machine's own player hit and killed online (item 34) ------------
 * What the hit records (the kill list's killer slot ctl +0x3A4 - 1 and weapon +0x3A8; the last-hit
 * record ctl +0x648 that InformKiller sends) and who the attacker was here. */
static unsigned s_probe_lines;
static uint16_t s_probe_hp;

/* 1 = this machine's own player, 2 = another machine's human (not a client's stand-in), 3 = the host's bot
 * (to-do 418: a joiner's kill of it left no last hit), 0 = not probed */
static int probe_own(uint32_t v)
{
    uint32_t chars = MEM32(CHARS), ctl, bc;
    if (!s_bots_log || !chars || v < chars || (v - chars) % 0x6D0u || (v - chars) / 0x6D0u > 15u
        || s_probe_lines > 600u || (MEM32(GAME_TYPE) != 1u && !MEM8(NETWORKED)))
        return 0;                       /* a local Dumbots game too: the original's rates to compare */
    ctl = valid_ptr(MEM32(v + 0x568u));
    if (!ctl || MEM32(v + 0x64u) != 1u)
        return 0;
    bc = MEM32(ctl + 0xBCu);
    if (bc == 0u)
        return 1;
    if (bc == 1u && MEM8(HOST_FLAG) && MEM8(NETWORKED) && MEM8(SLOT_KIND + (v - chars) / 0x6D0u) == 0xFDu)
        return 3;
    return bc == 2u && !net_bots_puppet_entry(v) ? 2 : 0;
}

static void probe_who(uint32_t a, char *out, size_t n)
{
    uint32_t chars = MEM32(CHARS), o;
    if (!valid_ptr(a)) {
        snprintf(out, n, "nothing (%08X)", a);
        return;
    }
    if (chars && a >= chars && (a - chars) % 0x6D0u == 0u && (a - chars) / 0x6D0u < 16u) {
        uint32_t fe = net_bots_puppet_entry(a), ctl = valid_ptr(MEM32(a + 0x568u));
        snprintf(out, n, "slot %u (type %u, bc %u, kind %02X%s%04X)", (a - chars) / 0x6D0u, MEM32(a + 0x64u),
                 ctl ? MEM32(ctl + 0xBCu) : 99u, MEM8(SLOT_KIND + (a - chars) / 0x6D0u),
                 fe ? ", stand-in of " : ", id ", fe ? MEM16(fe + 0x9D8u) : 0u);
        return;
    }
    o = valid_ptr(MEM32(a + 0x570u));
    snprintf(out, n, "object %08X type 0x%X (owner id %04X.%d, owner %08X)", a, MEM32(a + 0x64u),
             o ? MEM16(o + 0x32u) : 0xFFFFu, o ? (int)MEM32(o + 0x34u) : -9, o ? MEM32(o + 0x1F0u) : 0u);
}

static void probe_state(uint32_t v, char *out, size_t n)
{
    uint32_t ctl = valid_ptr(MEM32(v + 0x568u)), rec = ctl ? valid_ptr(MEM32(ctl + 0x648u)) : 0;
    snprintf(out, n, "energy %u, kill list killer slot+1 %d weapon %u; last hit: killer %04X.%d kind %u (+0x18 %u)",
             MEM16(v + 0x3AEu), ctl ? (int)(int8_t)MEM8(ctl + 0x3A4u) : -99, ctl ? MEM32(ctl + 0x3A8u) : 0u,
             rec ? MEM16(rec + 6u) : 0xFFFFu, rec ? (int)MEM32(rec + 8u) : -9, rec ? MEM32(rec + 0xCu) : 0u,
             rec ? MEM32(rec + 0x18u) : 0u);
}

void net_bots_probe_hit(uint32_t victim, uint32_t attacker, uint32_t from, int after)
{
    char who[160], st[200];
    int k = probe_own(victim);
    if (!k)
        return;
    if (!after) {
        s_probe_hp = MEM16(victim + 0x3AEu);
        return;
    }
    if (attacker == victim)
        return;                         /* its own (falls, the level) */
    probe_who(attacker, who, sizeof who);
    probe_state(victim, st, sizeof st);
    s_probe_lines++;
    fprintf(stderr, "[OBOTS] probe: %s player (slot %u) hit by %s from 0x%08X: energy %u -> %s\n",
            k == 1 ? "own" : k == 3 ? "host bot" : "remote", (victim - MEM32(CHARS)) / 0x6D0u, who, from, s_probe_hp, st);
}

void net_bots_probe_death(uint32_t ch, uint32_t from, uint32_t kind)
{
    char st[200];
    int k = probe_own(ch);
    if (!k)
        return;
    probe_state(ch, st, sizeof st);
    s_probe_lines++;
    fprintf(stderr, "[OBOTS] probe: %s player (slot %u) char_die kind %u from 0x%08X: %s\n",
            k == 1 ? "own" : k == 3 ? "host bot" : "remote", (ch - MEM32(CHARS)) / 0x6D0u, kind, from, st);
}

/* ---- probe (RECOMP_BOTS_LOG=1): a bot's weapon from the press to the shot (progress item 49) ------------
 *
 * Per bot slot, every ~10 s, in a local Dumbots game and on the host of an online one alike: frames with a
 * press (ctl +0x309 != 0; the OR of its values), weapon updates reached (the stance step 0x0031A520 every
 * weapon update calls, esi = the character) and how many of them it ended (al = 1), ammo checks
 * (0x00331A80; edx = the weapon slots' base, matched against each bot's weapon in hand) and how many
 * allowed a shot, and gun flashes (gun_flash_start 0x001A7F50, [esp+4] = the shooter: one a shot). With
 * the weapon in hand: inventory ctl +0x444 (or +0x528 while ctl +0x51C), entry +0x40 + 0x38 x [+0x34],
 * its slot [+8] in the slots [+0x1C] (0xD8 each): +0x14 the weapon, +0x7C the ammo mode, ammo at
 * base +0x29C (mode 0) or slot +0x30 (mode 1): +8 (or +0x10 when +0x14). */
static struct {
    unsigned press, upd, upd1, ammo, ammo_ok, flash, ev[3];
    uint8_t press_or;
    uint32_t from[3];                   /* the flashes' callers (return addresses) */
    unsigned from_n[3];
} s_wp[16];
static ULONGLONG s_wp_at;

/* Any player slot's character (bots, humans, a client's stand-ins: the flashes); bots only (the rest). */
static int wp_slot(uint32_t ch, int any)
{
    uint32_t chars = MEM32(CHARS), s, ctl;
    if (!chars || ch < chars || (ch - chars) % 0x6D0u || (s = (ch - chars) / 0x6D0u) > 15u)
        return -1;
    if (!(ctl = valid_ptr(MEM32(ch + 0x568u))))
        return -1;
    if (!any && (MEM8(SLOT_KIND + s) != 0xFDu || MEM32(ctl + 0xBCu) != 1u))
        return -1;
    return (int)s;
}

/* The weapon slot record in hand (0 none) and the slots' base. */
static uint32_t wp_in_hand(uint32_t ctl, uint32_t *base)
{
    uint32_t inv = valid_ptr(MEM32(ctl + 0x444u)), w, b;
    if (MEM8(ctl + 0x51Cu))
        inv = valid_ptr(MEM32(ctl + 0x528u));
    if (!inv || MEM32(inv + 0x30u) || MEM32(inv + 0x34u) > 7u)
        return 0;
    w = inv + 0x40u + 0x38u * MEM32(inv + 0x34u);
    if (!(b = valid_ptr(MEM32(w + 0x1Cu))) || MEM32(w + 8u) > 16u)
        return 0;
    *base = b;
    return b + 0xD8u * MEM32(w + 8u);
}

void net_bots_probe_weapon(int what, uint32_t a, uint32_t res)
{
    int s = -1;
    if (!s_bots_log)
        return;
    if (what == 1) {                    /* the ammo check: a = the slots' base */
        int k;
        for (k = 0; k < 16 && s < 0; k++) {
            uint32_t ctl = char_ctl(k), b;
            if (MEM8(SLOT_KIND + (uint32_t)k) == 0xFDu && ctl && MEM32(ctl + 0xBCu) == 1u && wp_in_hand(ctl, &b)
                && b == a)
                s = k;
        }
    } else {
        s = wp_slot(a, what == 2);
    }
    if (s < 0)
        return;
    switch (what) {
    case 0: s_wp[s].upd++; if ((res & 0xFFu) == 1u) s_wp[s].upd1++; break;
    case 1: s_wp[s].ammo++; if (res & 0xFFu) s_wp[s].ammo_ok++; break;
    case 2: {                           /* res = the caller's return address */
        int i;
        s_wp[s].flash++;
        if (res == 0x0031ADE4u && (MEM8(SLOT_KIND + (uint32_t)s) == 0xF6u
                                   || (MEM8(SLOT_KIND + (uint32_t)s) == 0xFDu && MEM32(GAME_TYPE) == 1u)))
            flash_shots_arm(s);         /* RECOMP_BOTS_FLASH_SHOTS=1: a stand-in's (or a local game's bot's)
                                         * bazooka shot on screen */
        for (i = 0; i < 3; i++)
            if (s_wp[s].from[i] == res || !s_wp[s].from[i]) {
                s_wp[s].from[i] = res;
                s_wp[s].from_n[i]++;
                break;
            }
        break;
    }
    default: break;
    }
}

static void wp_frame(void)
{
    int s;
    ULONGLONG now;
    char line[3072];
    size_t len = 0;
    if (!s_bots_log)
        return;
    line[0] = 0;
    for (s = 0; s < 16; s++) {
        uint32_t ctl = char_ctl(s);
        uint8_t p;
        if (MEM8(SLOT_KIND + (uint32_t)s) != 0xFDu || !ctl || MEM32(ctl + 0xBCu) != 1u)
            continue;
        p = MEM8(ctl + 0x309u);
        if (p) {
            s_wp[s].press++;
            s_wp[s].press_or |= p;
        }
        s_wp[s].ev[0] += MEM8(ctl + 0x38Cu) != 0;  /* the other event bytes the records carry */
        s_wp[s].ev[1] += MEM8(ctl + 0x2E1u) != 0;
        s_wp[s].ev[2] += MEM8(ctl + 0x38Eu) != 0;
    }
    now = GetTickCount64();
    if (now - s_wp_at < 10000u)
        return;
    s_wp_at = now;
    for (s = 0; s < 16; s++) {
        uint32_t ctl = char_ctl(s), rec = 0, base = 0, am = 0;
        int ammo = -1, i, bot = MEM8(SLOT_KIND + (uint32_t)s) == 0xFDu && ctl && MEM32(ctl + 0xBCu) == 1u;
        if (!ctl || (!bot && !s_wp[s].flash))
            continue;
        rec = wp_in_hand(ctl, &base);
        if (rec && MEM32(rec + 0x7Cu) == 0u)
            am = base + 0x29Cu;
        else if (rec && MEM32(rec + 0x7Cu) == 1u)
            am = rec + 0x30u;
        if (am)
            ammo = (int)(MEM32(am + 0x14u) ? MEM32(am + 0x10u) : MEM32(am + 8u));
        len += (size_t)snprintf(line + len, sizeof line - len,
                                " %d:%02X/c%u/%02X/w%d/a%d/p%u(%02X)/e%u.%u.%u/u%u-%u/k%u-%u/f%u", s,
                                MEM8(SLOT_KIND + (uint32_t)s), MEM8(SLOT_CLASS + (uint32_t)s), MEM8(ctl + 0xA0u),
                                rec ? (int)MEM32(rec + 0x14u) : -1, ammo, s_wp[s].press, s_wp[s].press_or,
                                s_wp[s].ev[0], s_wp[s].ev[1], s_wp[s].ev[2], s_wp[s].upd, s_wp[s].upd1,
                                s_wp[s].ammo, s_wp[s].ammo_ok, s_wp[s].flash);
        for (i = 0; i < 3 && s_wp[s].from[i]; i++)
            len += (size_t)snprintf(line + len, sizeof line - len, "%s%X*%u", i ? "," : "[", s_wp[s].from[i],
                                    s_wp[s].from_n[i]);
        if (i)
            len += (size_t)snprintf(line + len, sizeof line - len, "]");
        if (len >= sizeof line - 128)
            break;
    }
    memset(s_wp, 0, sizeof s_wp);
    fprintf(stderr, "[OBOTS] weapons (type %u, host %u; slot:kind/c class/weapon kind +0xA0/w weapon/a ammo/"
            "p fired frames(or)/e +0x38C.+0x2E1.+0x38E frames/u updates-ended/k ammo checks-passed/"
            "f flashes[callers*n]):%s\n", MEM32(GAME_TYPE), MEM8(HOST_FLAG), line);
}

/* A client's summary (its stand-ins' flashes): net_bots_tick, every frame. */
static void wp_client(void)
{
    if (s_bots_log && MEM32(GAME_TYPE) == 2u && !MEM8(HOST_FLAG) && MEM32(CHARS))
        wp_frame();
}

/* ---- the host's bots' projectiles on the other machines (step 3) -----------------------------------
 *
 * Online, a fired rocket / grenade / thrown knife reaches the other machines as a projectile message
 * (vtable 0x00604208): the shooter's machine queues a node for each new projectile on its controller
 * (ctl +0x368, by the projectile fire 0x003030C0, for a local human only: ctl +0xBC = 0) and
 * net_plrtick_send_all's net_proj_send_local 0x00284410 turns them into messages for every machine, which
 * spawn the projectile from their copy of the shooter (msg_proj_apply 0x00283E60: the shooter is the
 * sending machine's player +0x35). The host's bots (+0xBC = 1) queued nothing, so a bot's rockets and
 * grenades were neither seen nor felt on the other machines (a client's player is hurt only by what
 * explodes on its own machine). Now: the fire wrapper lets a host bot queue its nodes (+0xBC = 0 for that
 * call only); every frame the host turns each bot's nodes into messages with the game's own fills (as
 * net_proj_send_local does), sends their bodies (+0x34..+0x57) to the clients as 'B' 4, and frees the
 * nodes; a client applies each with the game's own msg_proj_apply, its connection lookup answering the
 * bot's stand-in entry (as for the records), so the stand-in fires it there. */
#define PROJ_VT       0x00604208u
#define PROJ_PAY      0x24u         /* the message's +0x34..+0x57 */
#define PROJ_MAX      8             /* a bot's messages a frame */
#define PROJ_Q        48

extern void sub_00283860(void);     /* msg_proj_fill_fire (thiscall msg; the shooter; ret 4) */
extern void sub_00283970(void);     /* msg_proj_fill (thiscall msg; the node; ret 4) */
extern void sub_002839C0(void);     /* msg_proj_fill_owner (thiscall msg; the node; ret 4): our wrapper */
extern void sub_00283E60(void);     /* msg_proj_apply (fastcall msg; ret) */
extern void sub_00284740(void);     /* net_proj_nodes_free (cdecl: the shooter): its nodes freed, +0x314 0 */

static struct { uint8_t slot; uint8_t pay[PROJ_PAY]; } s_pq[PROJ_Q];   /* client: received, not applied */
static int s_pq_n;
static unsigned s_proj_sent, s_proj_applied;

/* On by default (the user 2026-12-03: the bots' rockets and grenades on the joiners' screens matter for bot
 * matches); RECOMP_ONLINE_BOTS_PROJ=0 turns them off. The bots' shots (kind 0: the shot spawner 0x0030AF80
 * sets ctl +0x314 = 1 for every shooter, bots too; rockets, the beach guns) and grenades (kind 2: the throw
 * 0x0019DA00 sets +0x314 = 2) reach the clients this way; the projectile fire's nodes (kinds 3-13) were
 * never reached by a bot in the tests. Once (`_work\mp6\zip0890`) a big flat yellow block stayed on B's
 * screen from 50 s on with this on; not seen again in four runs (rocket1, rocket2, gun1, rocket8). */
static int proj_on(void)
{
    static int s_proj = -1;
    if (s_proj < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_PROJ");
        s_proj = !(e && *e == '0');
    }
    return s_proj;
}

/* The projectile fire's entry and exit (0x003030C0; [esp+4] = the shooter): a host bot queues its nodes. */
uint32_t net_bots_fire_begin(uint32_t ch)
{
    uint32_t chars = MEM32(CHARS), ctl, s;
    if (!s_level || !MEM8(HOST_FLAG) || !chars || ch < chars || (ch - chars) % 0x6D0u)
        return 0;
    s = (ch - chars) / 0x6D0u;
    if (s > 15u || MEM8(SLOT_KIND + s) != 0xFDu || !(ctl = valid_ptr(MEM32(ch + 0x568u))) || MEM32(ctl + 0xBCu) != 1u)
        return 0;
    if (s_bots_log) {                   /* probe: which bots reach the projectile fire, from where */
        static unsigned s_fires;
        if (s_fires++ < 60u)
            fprintf(stderr, "[OBOTS] host: bot %04X in the projectile fire (from 0x%08X, %s)\n",
                    FAKE_BASE + (unsigned)num_of_slot((int)s),
                    MEM32(g_esp), proj_on() ? "sent" : "sending off");
    }
    if (!proj_on())
        return 0;
    MEM32(ctl + 0xBCu) = 0;
    return ctl;
}

void net_bots_fire_end(uint32_t ctl)
{
    if (ctl)
        MEM32(ctl + 0xBCu) = 1;
}

/* A host bot's shot as a local player's (progress item 49; the user, playing a client: "rapidly spamming his
 * rocket launcher but no rockets are coming out or doing damage"). The shot routine 0x000AC710 ([esp+4] = the
 * shooter; the bazooka's shot 0x0031AD80 and three more callers: 0x00306D70, 0x00306E50, 0x00332FB0) tells a
 * local shooter (ctl +0xBC = 0) from any other when networked ([0x00863D11]): only a local shooter's shot spawns
 * its projectile (0x0030BF60: the bazooka's rocket, homing on the locked target) and stores its aim for the
 * records (+0x334 direction, +0x340 origin; +0x36C the lock); any other shooter's shot is a replay along the
 * aim its records brought, with no projectile. A host bot (+0xBC = 1) took the replay branch: on the host its
 * bazooka flashed and sounded with no rocket, and its records carried no aim (+0x334 never written), so a
 * client replayed its shots along a zero aim. Offline (not networked) the branch is not taken: the original's
 * Dumbots fire rockets. Now a host bot reads as local for the call: the rocket spawns (the projectile fire
 * wrapper above sees +0xBC = 0 already and leaves it; its node goes to the clients as kind 4) and its aim goes
 * into its records. RECOMP_ONLINE_BOTS_SHOT=0: as before (test). RECOMP_BOTS_LOG=1: the first shots logged. */
uint32_t net_bots_shot_begin(uint32_t ch)
{
    uint32_t chars = MEM32(CHARS), ctl, s;
    static int s_shot = -1;
    if (s_shot < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_SHOT");
        s_shot = !(e && *e == '0');
    }
    if (!s_shot || !s_level || !MEM8(HOST_FLAG) || !MEM8(NETWORKED) || !chars || ch < chars || (ch - chars) % 0x6D0u)
        return 0;
    s = (ch - chars) / 0x6D0u;
    if (s > 15u || MEM8(SLOT_KIND + s) != 0xFDu || !(ctl = valid_ptr(MEM32(ch + 0x568u))) || MEM32(ctl + 0xBCu) != 1u)
        return 0;
    MEM32(ctl + 0xBCu) = 0;
    return ctl;
}

void net_bots_shot_end(uint32_t ctl, uint32_t ch)
{
    static unsigned s_said;
    if (!ctl)
        return;
    MEM32(ctl + 0xBCu) = 1;
    if (s_bots_log && s_said < 40u) {
        uint32_t node = valid_ptr(MEM32(ctl + 0x368u));
        s_said++;
        fprintf(stderr, "[OBOTS] host: bot %04X's shot as a local player's (#%u): aim from %.0f,%.0f,%.0f dir "
                "%.2f,%.2f,%.2f, lock %d, target slot+1 %d, projectile node %s (kind %d)\n",
                FAKE_BASE + (unsigned)num_of_slot((int)((ch - MEM32(CHARS)) / 0x6D0u)), s_said, MEMF(ctl + 0x340u),
                MEMF(ctl + 0x344u),
                MEMF(ctl + 0x348u), MEMF(ctl + 0x334u), MEMF(ctl + 0x338u), MEMF(ctl + 0x33Cu),
                (int)(int8_t)MEM8(ctl + 0x36Cu), (int)(int8_t)MEM8(ctl + 0x292u), node ? "queued" : "none",
                node ? (int)(int8_t)MEM8(node + 0xCu) : -1);
    }
}

static void proj_ctor(uint32_t msg)
{
    memset((void *)XBOX_PTR(msg), 0, PROJ_SIZE);
    MEM32(msg) = PROJ_VT;
    MEM32(msg + 8u) = 0xFFFFFFFFu;
}

static void proj_fill(void (*fill)(void), uint32_t msg, uint32_t arg)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    g_ecx = msg;
    g_esp -= 4;
    MEM32(g_esp) = arg;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address (ret 4 pops both) */
    fill();
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
}

/* Host, every frame after net_plrtick_send_all: each bot's new projectiles to every client. */
static void host_send_proj(void)
{
    uint32_t m, chars = MEM32(CHARS);
    int s;
    if (!proj_on() || !s_level || MEM8(SESSION) != 3u || !chars || !(m = guest_mem()))
        return;
    for (s = 0; s < 16; s++) {
        uint32_t ctl, ch, node, msg = PROJ_AT(m);
        uint8_t dg[4 + PROJ_MAX * PROJ_PAY], fire;
        int n = 0;
        if (MEM8(SLOT_KIND + (uint32_t)s) != 0xFDu || !(ctl = char_ctl(s)))
            continue;
        fire = MEM8(ctl + 0x314u);
        node = valid_ptr(MEM32(ctl + 0x368u));
        if (!fire && !node)
            continue;
        ch = chars + 0x6D0u * (uint32_t)s;
        if (fire) {                     /* the shot itself (its sound and flash on the shooter) */
            proj_ctor(msg);
            proj_fill(sub_00283860, msg, ch);
            if (fire == 2u)
                MEM8(msg + 0x34u) = 2;
            MEM8(msg + 0x35u) = 0;
            memcpy(dg + 4 + PROJ_PAY * (uint32_t)n++, (const void *)XBOX_PTR(msg + 0x34u), PROJ_PAY);
        }
        for (; node && n < PROJ_MAX; node = valid_ptr(MEM32(node + 0x20u))) {
            int owner = 0, kind = -1;   /* as net_proj_send_local's switch on the node's kind (+0xC) */
            switch ((int8_t)MEM8(node + 0xCu)) {
            case 0x04: owner = 1; break;
            case 0x13: kind = 4; break;
            case 0x18: kind = 5; break;
            case 0x19: kind = 6; break;
            case 0x1A: kind = 7; break;
            case 0x1B: owner = 1; kind = 8; break;
            case 0x1C: kind = 9; break;
            case 0x1D: owner = 1; kind = 10; break;
            case 0x24: owner = 1; kind = 11; break;
            case 0x25: owner = 1; kind = 12; break;
            case 0x26: owner = 1; kind = 13; break;
            default: break;
            }
            proj_ctor(msg);
            proj_fill(owner ? sub_002839C0 : sub_00283970, msg, node);
            if (kind >= 0)
                MEM8(msg + 0x34u) = (uint8_t)kind;
            MEM8(msg + 0x35u) = 0;
            memcpy(dg + 4 + PROJ_PAY * (uint32_t)n++, (const void *)XBOX_PTR(msg + 0x34u), PROJ_PAY);
        }
        {   /* the nodes freed and the shot flag cleared, as for a local player after its sends */
            const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
            const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
            g_esp -= 4;
            MEM32(g_esp) = ch;
            g_esp -= 4;
            MEM32(g_esp) = 0;           /* return address (plain ret; the argument is ours) */
            sub_00284740();
            g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
            g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
        }
        if (!n)
            continue;
        dg[0] = 'B'; dg[1] = 4; dg[2] = (uint8_t)n; dg[3] = (uint8_t)num_of_slot(s);   /* its number */
        net_xnet_send_bots(dg, 4 + n * (int)PROJ_PAY);
        if (s_proj_sent++ < 20u || s_bots_log)
            fprintf(stderr, "[OBOTS] host: bot %04X fires: %d projectile message(s) sent (first kind %u, effect %u, "
                    "from %.0f,%.0f,%.0f, id %u; shot hash %08X)\n", FAKE_BASE + (unsigned)dg[3], n, dg[4], dg[4 + 2],
                    *(float *)(dg + 4 + 8), *(float *)(dg + 4 + 12), *(float *)(dg + 4 + 16),
                    (unsigned)(dg[4 + 0x22] | dg[4 + 0x23] << 8), MEM32(ctl + 0x330u));
    }
}

/* Client (the datagram drain, the game thread): a bot's projectiles, applied after the next records. */
static void proj_received(const uint8_t *d, int len)
{
    int i, n = d[2];
    if (n > PROJ_MAX || 4 + n * (int)PROJ_PAY > len)
        return;
    for (i = 0; i < n && s_pq_n < PROJ_Q; i++, s_pq_n++) {
        s_pq[s_pq_n].slot = d[3] & 15u;
        memcpy(s_pq[s_pq_n].pay, d + 4 + i * (int)PROJ_PAY, PROJ_PAY);
    }
}

/* Probe (RECOMP_BOTS_PROJ_SHOTS=1): shots of the client's screen 4, 12 and 24 frames after each of the first
 * 8 bot projectiles it fires (the rocket in flight; a stray object would stay). */
extern long overlay_dev_shot(const char *path, char *why, size_t why_size);
extern const char *settings_save_dir(void);
static int s_pshot_at[3] = { -1, -1, -1 }, s_pshot_n, s_pshot_frame, s_pshot_last = -1000;
static const char *s_pshot_name = "proj";
static int s_pshot_proj = -1, s_pshot_flash = -1;

static int pshots_on(void)
{
    if (s_pshot_proj < 0) {
        const char *e = getenv("RECOMP_BOTS_PROJ_SHOTS"), *f = getenv("RECOMP_BOTS_FLASH_SHOTS");
        s_pshot_proj = e && *e == '1';
        s_pshot_flash = f && *f == '1';
    }
    return s_pshot_proj || s_pshot_flash;
}

/* RECOMP_BOTS_FLASH_TRACE=<n>[,<n>...] (with RECOMP_FRAME_TRACE set, any path): flash set n's c shot also starts a
 * frame trace, as F9 does (to-do 309: the overhead icons' dark boxes in front of a bazooka's smoke, a trace of
 * that very moment). */
static int flash_trace_set(int n)
{
    static const char *e = (const char *)-1;
    const char *p;
    if (e == (const char *)-1)
        e = getenv("RECOMP_BOTS_FLASH_TRACE");
    for (p = e; p && *p; ) {
        if (atoi(p) == n)
            return 1;
        p = strchr(p, ',');
        if (p)
            p++;
    }
    return 0;
}

static void proj_shots_frame(void)
{
    int i;
    if (!pshots_on())
        return;
    s_pshot_frame++;
    for (i = 0; i < 3; i++)
        if (s_pshot_at[i] >= 0 && s_pshot_frame >= s_pshot_at[i]) {
            char path[MAX_PATH], why[160];
            s_pshot_at[i] = -1;
            snprintf(path, sizeof path, "%s\\shots\\%s%02d_%c.png", settings_save_dir(), s_pshot_name, s_pshot_n,
                     'a' + i);
            overlay_dev_shot(path, why, sizeof why);
            if (i == 2 && s_pshot_flash && flash_trace_set(s_pshot_n)) {
                extern volatile long g_pb_ftrace_key;
                g_pb_ftrace_key = 1;
                fprintf(stderr, "[OBOTS] flash%02d_c: frame trace started (RECOMP_BOTS_FLASH_TRACE)\n", s_pshot_n);
            }
        }
}

static void proj_shots_arm(void)
{
    if (!pshots_on() || !s_pshot_proj || s_pshot_at[0] >= 0 || s_pshot_at[1] >= 0 || s_pshot_at[2] >= 0
        || s_pshot_n >= 8)
        return;
    s_pshot_name = "proj";
    s_pshot_n++;
    s_pshot_at[0] = s_pshot_frame + 4;
    s_pshot_at[1] = s_pshot_frame + 12;
    s_pshot_at[2] = s_pshot_frame + 24;
}

/* Probe (RECOMP_BOTS_FLASH_SHOTS=1, progress item 49's white beam): a client's shots 2, 6 and 14 frames after a
 * stand-in's bazooka shot (gun_flash_start from 0x0031ADE4) within 2500 units of this machine's player, at most
 * one set every 2 s, 12 sets: flash<n>_a/b/c.png. In a local Dumbots game the same for its bots (the original's
 * picture, to compare). */
static void flash_shots_arm(int s)
{
    uint32_t chars = MEM32(CHARS), me, st;
    int8_t mine = (int8_t)MEM8(0x00862CCBu);
    float dx, dy, dz;
    if (!pshots_on() || !s_pshot_flash || (MEM8(HOST_FLAG) && MEM32(GAME_TYPE) == 2u) || mine < 0 || !chars
        || s_pshot_n >= 12
        || s_pshot_at[0] >= 0 || s_pshot_at[1] >= 0 || s_pshot_at[2] >= 0 || s_pshot_frame - s_pshot_last < 120)
        return;
    me = chars + 0x6D0u * (uint32_t)mine;
    st = chars + 0x6D0u * (uint32_t)s;
    dx = MEMF(st + 0x78u) - MEMF(me + 0x78u);
    dy = MEMF(st + 0x7Cu) - MEMF(me + 0x7Cu);
    dz = MEMF(st + 0x80u) - MEMF(me + 0x80u);
    if (dx * dx + dy * dy + dz * dz > 2500.0f * 2500.0f)
        return;
    s_pshot_name = "flash";
    s_pshot_n++;
    s_pshot_last = s_pshot_frame;
    s_pshot_at[0] = s_pshot_frame + 2;
    s_pshot_at[1] = s_pshot_frame + 6;
    s_pshot_at[2] = s_pshot_frame + 14;
    fprintf(stderr, "[OBOTS] client: stand-in slot %d's bazooka shot %.0f units away: shots flash%02d_a/b/c\n", s,
            (double)sqrtf(dx * dx + dy * dy + dz * dz), s_pshot_n);
}

/* Client, every frame after the records: the bots' projectiles through the game's own apply. */
static void client_proj_apply(void)
{
    uint32_t m = s_mem, he = host_entry(), conn = he ? MEM32(he + 0x9DCu) : 0;
    int i;
    proj_shots_frame();
    for (i = 0; i < s_pq_n && m && conn; i++) {
        int s = s_pq[i].slot;
        uint32_t fe = FAKE_AT(m, s), msg = PROJ_AT(m);
        const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
        const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
        if (!s_ent_used[s] || !s_joined[s] || (int32_t)MEM32(fe + 0xA3Cu) < 0 || (int32_t)MEM32(fe + 0xA3Cu) > 15)
            continue;
        proj_ctor(msg);
        MEM32(msg + 8u) = conn;
        memcpy((void *)XBOX_PTR(msg + 0x34u), s_pq[i].pay, PROJ_PAY);
        MEM8(msg + 0x35u) = 0;          /* the entry's player 0: the stand-in */
        s_apply_entry = fe;
        s_apply_conn = conn;
        g_ecx = msg;
        g_esp -= 4;
        MEM32(g_esp) = 0;               /* return address */
        sub_00283E60();
        g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
        g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
        s_apply_entry = 0;
        proj_shots_arm();
        if (s_proj_applied++ < 20u || s_bots_log)
            fprintf(stderr, "[OBOTS] client: bot %04X's projectile (kind %u, effect %u, id %u) fired by its stand-in "
                    "(slot %d)\n", FAKE_BASE + (unsigned)s, s_pq[i].pay[0], s_pq[i].pay[2],
                    (unsigned)(s_pq[i].pay[0x22] | s_pq[i].pay[0x23] << 8), (int)MEM32(fe + 0xA3Cu));
    }
    s_pq_n = 0;
}

/* ---- the player list: the bots in it (steps 3 and 4) ------------------------------------------------
 *
 * The game's player list (mp_player_iter_next 0x00022160: this machine's players, then each machine's two,
 * then, in a local game only, the Dumbots) is what the team head-count 0x002278E0, the pause scoreboard /
 * results board 0x00227F00 and the lobby's roster read. Online it never listed a bot: with a team of bots
 * only, mp_kill_event 0x00242A80 (it wants someone in both teams) recorded no kill at all, and the boards
 * showed humans only. In a match (the user 2026-12-03: bots only in the match, not the waiting room) it
 * now lists the bots after the game's own players, as remote players: a remote player is read through its
 * machine entry (the handle's +0xC: slot +0xA3C, team +4, class +0x76C, name +0x794, id +0x9D8), so each
 * bot has an entry: a client's stand-in entry; on the host one made for its own bot (used for nothing
 * else: no lookup returns it). */
static int s_host_ent[16];          /* host: the bot's entry is set up, by the bot's number */

/* Host: the entry of the bot in slot s (by its number, to-do 386: a new host's stand-in entries are the same
 * entries, kept by number). */
static uint32_t host_bot_entry(int s)
{
    uint32_t m = guest_mem(), fe;
    char name[17];
    int num = num_of_slot(s);
    if (!m || s < 0 || s > 15 || num < 0 || num > 15)
        return 0;
    fe = FAKE_AT(m, num);
    if (!s_host_ent[num]) {
        memset((void *)XBOX_PTR(fe), 0, ENTRY_SIZE);
        s_host_ent[num] = 1;
    }
    MEM32(fe + 4u) = MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u;
    MEM32(fe + 0x758u) = 0x01010101u;   /* player 0 in every list kind */
    MEM32(fe + 0x75Cu) = 3;
    MEM8(fe + 0x76Cu) = MEM8(SLOT_CLASS + (uint32_t)s);
    bot_name(s, name);
    memcpy((void *)XBOX_PTR(fe + 0x794u), name, 17);
    MEM8(fe + 0x7BCu) = 1;
    MEM16(fe + 0x9D8u) = (uint16_t)(FAKE_BASE + (unsigned)num);
    MEM8(fe + 0x9DAu) = 1;
    MEM32(fe + 0xA3Cu) = (uint32_t)s;
    MEM32(fe + 0xA40u) = 0xFFFFFFFFu;
    return fe;
}

/* After mp_player_iter_next said "no more" (it = the iterator): 1 = a bot listed. The cursor is the
 * iterator's Dumbots index +0x13C (used by local games only; the head-count clears it after its walk). */
static int iter_next_bots(uint32_t it, uint32_t from);

/* A local game started without the Dumbots setup (to-do 379): the launcher's QUICK MATCH and the console's
 * mpstart (conker_MpStart) leave the setup's working copy empty (its bot count +0x295 and the Dumbots flag
 * [0x00862998] = 0), from which mp_player_iter_next lists a local game's bots, so the kill list's lookup of the
 * player in a slot (0x00257E40, from the line builder 0x00260410) found no bot and every bot's name was blank:
 * "  just died", " <weapon> drop-j2" (`_work\mp6\kf379_local`; a Dumbots match from the menus names them).
 * For those two lookups only, the bots are listed after the game's players, each with an entry of ours as the
 * online host's bots have, named as the HUD names them (0x003462E0: the Dumbots names by slot, bot_name).
 * from = the return address into 0x00257E40, from2 = 0x00257E40's own (the line builder's two calls).
 * The boards (the pause menu's score list and the results: mp_board_build_team_lists 0x00227F00) walk the same list, so a
 * match started that way showed no bot there either (the Berri Editor's Test, the user 2026-12-20): listed for them too, and
 * also with the Dumbots flag set but no bot in the setup (its count [0x0086298D] = 0), as the editor's Test leaves it.
 * And for the team head-count 0x002278E0: with every bot missing one team counted empty, and then the game records no kill
 * at all (mp_kill_event 0x00242A80; the score list said 0 for everybody, seen 2026-12-21).
 * And for the lines about one player killing the same one again and again ("Player really HATES *", "* is at the mercy of Player!!",
 * "Player is victimizing *": 0x0027A4A0's two lookups), which said "*" for every bot (docs/berri-exe.md 7k, session B).
 * The names' table is made by the game when somebody first needs a name (0x00234090): in a match's first seconds it isn't there, and every
 * bot's row on the board was nameless. We ask for it.
 * RECOMP_LOCAL_BOT_NAMES=0: as before (test). */
extern void sub_00234090(void);     /* the 16 names, made once: [0x00875800] */
#define DUMBOTS_FLAG  0x00862998u   /* u8: a Dumbots setup in use (the working copy's +0x2A0) */
#define DUMBOTS_COUNT 0x0086298Du   /* s8: the bots in it (+0x295) */

int net_bots_local_iter_next(uint32_t it, uint32_t from, uint32_t from2)
{
    uint32_t k, m, chars = MEM32(CHARS);
    const int line = from >= 0x00257E40u && from < 0x00257EA2u && (from2 == 0x002605DDu || from2 == 0x0026066Fu || from2 == 0x0027A4CCu || from2 == 0x0027A52Du);
    const int board = from >= 0x002278E0u && from < 0x002281A0u;    /* the head-count and the boards */
    static int s_names = -1;
    if (s_names < 0) {
        const char *e = getenv("RECOMP_LOCAL_BOT_NAMES");
        s_names = !(e && *e == '0');
    }
    if (!s_names || MEM32(GAME_TYPE) != 1u || (MEM8(DUMBOTS_FLAG) && MEM8(DUMBOTS_COUNT)) || !chars || !valid_ptr(it)
        || (!line && !board))
        return 0;
    if (!(m = guest_mem()))
        return 0;
    if (!valid_ptr(MEM32(BOT_NAMES)))
        call0(sub_00234090);
    for (k = MEM32(it + 0x13Cu); k < 16u; k++) {
        uint32_t fe;
        char name[17];
        if (MEM8(SLOT_KIND + k) != 0xFDu || !char_ctl((int)k))
            continue;
        fe = FAKE_AT(m, k);
        memset((void *)XBOX_PTR(fe), 0, ENTRY_SIZE);
        bot_name((int)k, name);
        MEM32(fe + 4u) = MEM32(SLOT_TEAM + 4u * k) & 1u;    /* the boards' list it goes into */
        MEM32(fe + 0x758u) = 0x01010101u;
        MEM32(fe + 0x75Cu) = 3;
        MEM8(fe + 0x76Cu) = MEM8(SLOT_CLASS + k);
        memcpy((void *)XBOX_PTR(fe + 0x794u), name, 17);
        MEM8(fe + 0x7BCu) = 1;          /* player 0's name is set (0x00299D60) */
        MEM32(fe + 0xA3Cu) = k;         /* player 0's slot (the handle's [0], 0x00021EA0) */
        MEM32(fe + 0xA40u) = 0xFFFFFFFFu;
        MEM32(it + 0x124u) = 0;         /* player 0 */
        MEM32(it + 0x128u) = 0;
        MEM32(it + 0x12Cu) = fe;
        MEM32(it + 0x10u) = it + 0x120u;   /* the remote player's handle (vtable 0x005D1274, set by the caller) */
        MEM32(it + 0x13Cu) = k + 1u;
        return 1;
    }
    MEM32(it + 0x13Cu) = 16u;
    return 0;
}

int net_bots_iter_next(uint32_t it, uint32_t from)
{
    static uint32_t s_walk_it;          /* probe: bots listed in this walk (the host's results list) */
    static int s_walk_n;
    int r = iter_next_bots(it, from);
    if (from >= 0x0025B840u && from < 0x0025BB78u && s_bots_log) {
        if (it != s_walk_it) {
            s_walk_it = it;
            s_walk_n = 0;
        }
        if (r)
            s_walk_n++;
        else {
            fprintf(stderr, "[OBOTS] %s: the results list (0x0025B840) got %d bots (session %u, mp level flag %u)\n",
                    MEM8(HOST_FLAG) ? "host" : "client", s_walk_n, MEM8(SESSION), MEM8(0x007819D5u));
            s_walk_it = 0;
        }
    }
    return r;
}

static int iter_next_bots(uint32_t it, uint32_t from)
{
    uint32_t k, chars = MEM32(CHARS);
    static int s_list = -1;
    if (s_list < 0) {                   /* RECOMP_ONLINE_BOTS_LIST=0: not listed (to compare) */
        const char *e = getenv("RECOMP_ONLINE_BOTS_LIST");
        s_list = !(e && *e == '0');
    }
    if (s_bots_log && from >= 0x00227F00u && from < 0x002281A0u && !MEM8(HOST_FLAG)) {
        static ULONGLONG s_walk_at;     /* probe: every board build on a client, at most one line a second */
        if (GetTickCount64() - s_walk_at >= 1000u) {
            s_walk_at = GetTickCount64();
            fprintf(stderr, "[OBOTS] board build (from 0x%08X, t %llu): type %u, session %u, mp level flag %u, level %u, "
                    "chars %08X, it %08X, cursor %u, on %d\n", from, (unsigned long long)s_walk_at, MEM32(GAME_TYPE),
                    MEM8(SESSION), MEM8(0x007819D5u), MEM32(LEVEL_NOW), chars, it,
                    valid_ptr(it) ? MEM32(it + 0x13Cu) : 0xFFFFFFFFu, net_bots_on());
        }
    }
    if (s_bots_log && net_bots_on() && MEM32(GAME_TYPE) == 2u && valid_ptr(it) && MEM32(it + 0x13Cu) == 0u) {
        /* probe (RECOMP_BOTS_LOG=1): on a client, each caller's walk once per state while it holds bot
         * entries outside a running match, and the boards' builder 0x00227F00 always (where B's results
         * board lost its bots, 2026-12-03) */
        static uint32_t s_seen[64];
        static unsigned s_seen_n;
        uint32_t key, j;
        int used = 0, slotted = 0, board = from >= 0x00227F00u && from < 0x002281A0u;
        for (k = 0; k < 16u; k++)
            if (s_ent_used[k] && s_mem) {
                int32_t sl = (int32_t)MEM32(FAKE_AT(s_mem, k) + 0xA3Cu);
                used++;
                slotted += sl >= 0 && sl < 16;
            }
        key = (MEM8(SESSION) | (uint32_t)MEM8(0x007819D5u) << 4 | (MEM32(LEVEL_NOW) & 0xFFu) << 8
               | (uint32_t)(chars != 0) << 16 | (uint32_t)used << 17 | (uint32_t)slotted << 22) ^ (from * 2654435761u);
        for (j = 0; j < s_seen_n && s_seen[j] != key; j++)
            ;
        if ((board || (!MEM8(HOST_FLAG) && MEM8(SESSION) != 3u && used)) && j == s_seen_n && s_seen_n < 64u) {
            s_seen[s_seen_n++] = key;
            fprintf(stderr, "[OBOTS] board walk (from 0x%08X): session %u, mp level flag %u, level %u, type %u, "
                    "chars %s, host %u, s_level %d, entries %d (%d in a slot)\n", from, MEM8(SESSION),
                    MEM8(0x007819D5u), MEM32(LEVEL_NOW), MEM32(GAME_TYPE), chars ? "yes" : "none", MEM8(HOST_FLAG),
                    s_level, used, slotted);
        }
    }
    /* In the match (3, 4), and after it while its level is still loaded (2 with the multiplayer level
     * flag [0x007819D5]): a client builds its results board then (2026-12-03: B's board had no bots). The
     * waiting room (2, the front end) lists no bot (the user 2026-12-03). */
    if (!s_list || !net_bots_on() || MEM32(GAME_TYPE) != 2u || !chars || !valid_ptr(it)
        || !(MEM8(SESSION) == 3u || MEM8(SESSION) == 4u || (MEM8(SESSION) == 2u && MEM8(0x007819D5u))))
        return 0;
    for (k = MEM32(it + 0x13Cu); k < 16u; k++) {
        uint32_t fe = 0;
        if (MEM8(HOST_FLAG)) {          /* k = the bot's number (to-do 386) */
            int slot = slot_of_num((int)k);
            if ((s_level || MEM8(SESSION) == 4u) && slot >= 0 && MEM8(SLOT_KIND + (uint32_t)slot) == 0xFDu)
                fe = host_bot_entry(slot);
            else if (s_was_bot[k] && s_host_ent[k] && s_mem && MEM8(SESSION) != 3u)
                fe = FAKE_AT(s_mem, k);  /* after the match, its slot already freed: the results list
                                          * the host sends the clients (0x0025B840) */
        } else if (s_ent_used[k] && s_mem) {
            int32_t slot = (int32_t)MEM32(FAKE_AT(s_mem, k) + 0xA3Cu);
            if (slot >= 0 && slot < 16)   /* its character may be gone at the results board */
                fe = FAKE_AT(s_mem, k);
        }
        if (!fe)
            continue;
        MEM32(it + 0x124u) = 0;         /* player 0 */
        MEM32(it + 0x128u) = 0;
        MEM32(it + 0x12Cu) = fe;
        MEM32(it + 0x10u) = it + 0x120u;   /* the remote player's handle */
        MEM32(it + 0x13Cu) = k + 1u;
        return 1;
    }
    MEM32(it + 0x13Cu) = 16u;
    return 0;
}

/* ==== Step 5: a bot leaves for a joiner ==================================================================
 *
 * The user (to-do 66): "if new player joins mid game dumbot gets removed for player"; 2026-12-03: a bot of
 * the joiner's team leaves (else the other team's), and a replaced bot is left off the results board. The
 * host watches its machine entries; when the humans and its bots together pass Configure's Max# Players
 * (or 16), it removes one bot with the game's own removal (net_machine_players_remove 0x0027D730 on the
 * bot's host entry: its character, slot, carried objects, vehicle seat; the results board's "left" record
 * taken back) and tells every machine (BOT_LEAVE, sent ten times over 2.5 s; each copy removes its
 * stand-in the same way). The joiner's first PlrTick then takes the freed slot (its late join). */
#define LEFT_COUNT    0x00864635u   /* s8: the results board's "left the game" records */
#define LEAVE_SENDS   10
#define LEAVE_MS      250u

extern void sub_0027D730(void);     /* net_machine_players_remove (cdecl: the entry) */

static uint16_t s_seen_id[15];      /* host: the machines' ids and player masks last frame */
static uint8_t s_seen_mask[15];
static int s_seen_n;
static int s_join_team[2];          /* host: joiners not yet given a bot's place, by team */
static uint8_t s_leave_slot[16];    /* host: BOT_LEAVE still to send, by the bot's number (sends left) */
static ULONGLONG s_leave_at;

static void remove_entry_players(uint32_t fe)
{
    const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
    const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
    int8_t left = (int8_t)MEM8(LEFT_COUNT);
    g_esp -= 4;
    MEM32(g_esp) = fe;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address */
    sub_0027D730();
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
    g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
    MEM8(LEFT_COUNT) = (uint8_t)left;   /* the results board leaves the bot off (the user 2026-12-03) */
}

static void host_send_leaves(void)
{
    uint8_t dg[4 + 16];
    int s, n = 0;
    ULONGLONG t = GetTickCount64();
    if (t - s_leave_at < LEAVE_MS)
        return;
    for (s = 0; s < 16; s++)
        if (s_leave_slot[s]) {
            s_leave_slot[s]--;
            dg[4 + n++] = (uint8_t)s;
        }
    if (!n)
        return;
    s_leave_at = t;
    dg[0] = 'B'; dg[1] = 3; dg[2] = (uint8_t)n; dg[3] = 0;
    net_xnet_send_bots(dg, 4 + n);
}

/* Host, every frame in a match: joiners counted, a bot removed when there is no room for them. */
static void host_watch_joins(void)
{
    int k, j, s, humans = 0, bots = 0, p, want, team_n[2] = { 0, 0 }, bots_t[2] = { 0, 0 }, pick = -1, t;
    uint16_t ids[15];
    uint8_t masks[15];
    int n = (int8_t)MEM8(MACHINE_COUNT);
    if (n > 15)
        n = 15;
    for (s = 0; s < 2; s++)
        if (MEM8(LOCAL_MASK) >> s & 1u) {
            humans++;
            team_n[MEM32(LOCAL_TEAM + 4u * (uint32_t)s) & 1u]++;
        }
    for (k = 0; k < n; k++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)k;
        int was = -1;
        ids[k] = MEM16(e + 0x9D8u);
        masks[k] = MEM8(e + 0x758u) & 3u;
        for (j = 0; j < s_seen_n; j++)
            if (s_seen_id[j] == ids[k])
                was = j;
        for (j = 0; j < 2; j++) {
            if (!(masks[k] >> j & 1u))
                continue;
            humans++;
            t = (int)(MEM32(e + 4u + 4u * (uint32_t)j) & 1u);
            team_n[t]++;
            if (was < 0 || !(s_seen_mask[was] >> j & 1u)) {
                s_join_team[t]++;       /* a new player: a bot of its team leaves when there is no room */
                fprintf(stderr, "[OBOTS] host: a player joined (machine %04X, player %d, team %d)\n", ids[k], j, t);
            }
        }
    }
    memcpy(s_seen_id, ids, sizeof ids);
    memcpy(s_seen_mask, masks, sizeof masks);
    s_seen_n = n;
    for (s = 0; s < 16; s++)
        if (MEM8(SLOT_KIND + (uint32_t)s) == 0xFDu) {
            int num = num_of_slot(s);
            bots++;
            bots_t[MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u]++;
            if (num >= 0 && num < 16 && !s_was_bot[num] && host_bot_entry(s))
                s_was_bot[num] = 1;     /* its entry made now, for the results list after the match */
        }
    p = MEM8(MAX_PLAYERS);
    if (p < 2 || p > 16)
        p = 16;
    want = p - humans;
    if (want < 0)
        want = 0;
    if (bots <= want) {
        s_join_team[0] = s_join_team[1] = 0;
        return;
    }
    /* one bot a frame: the joiner's team first (the user 2026-12-03), else the team with more players */
    t = s_join_team[0] && bots_t[0] ? 0 : s_join_team[1] && bots_t[1] ? 1 : -1;
    if (t < 0) {
        int more = team_n[0] + bots_t[0] >= team_n[1] + bots_t[1] ? 0 : 1;
        t = bots_t[more] ? more : !more;
    }
    for (s = 15; s >= 0 && pick < 0; s--)   /* the last bot of that team */
        if (MEM8(SLOT_KIND + (uint32_t)s) == 0xFDu && (int)(MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u) == t)
            pick = s;
    if (pick < 0)
        return;
    if (s_join_team[t])
        s_join_team[t]--;
    {
        char name[17];
        uint32_t fe = host_bot_entry(pick);
        int num = num_of_slot(pick);    /* BOT_LEAVE and the entry by the bot's number (to-do 386) */
        bot_name(pick, name);
        if (!fe || num < 0 || num > 15)
            return;
        fprintf(stderr, "[OBOTS] host: bot %04X (%s, team %d) leaves for a player: %d humans + %d bots > %d\n",
                FAKE_BASE + (unsigned)num, name, t, humans, bots, p);
        remove_entry_players(fe);       /* its slot is free (kind FF) */
        s_host_ent[num] = 0;
        s_was_bot[num] = 0;             /* left off the results board (the user 2026-12-03) */
        memset(s_press[pick], 0, sizeof s_press[pick]);
        s_leave_slot[num] = LEAVE_SENDS;
        s_leave_at = 0;
        num_drop_slot(pick);
        host_send_roster(1);            /* the list without it */
    }
}

/* Client: the host's bot left (BOT_LEAVE): its stand-in removed by the game's own removal. */
static void client_bot_left(int s, const char *why)
{
    uint32_t fe;
    s &= 15;
    s_gone_at[s] = GetTickCount64();
    s_rx[s].have = s_rx[s].fresh = 0;
    if (!s_ent_used[s] || !s_mem) {
        s_resv[s] = 0xFF;
        return;
    }
    fe = FAKE_AT(s_mem, s);
    fprintf(stderr, "[OBOTS] client: bot %04X (%s) leaves (%s): slot %d freed\n", FAKE_BASE + (unsigned)s,
            (const char *)XBOX_PTR(fe + 0x794u), why, (int)MEM32(fe + 0xA3Cu));
    if ((int32_t)MEM32(fe + 0xA3Cu) >= 0)
        remove_entry_players(fe);
    s_ent_used[s] = 0;
    s_mapped[s] = -1;
    s_joined[s] = 0;
    s_resv[s] = 0xFF;
}

/* ---- the id lookups -------------------------------------------------------------------------------- */

static int is_fake(uint16_t id)
{
    return (id & 0xFFF0u) == FAKE_BASE;
}

/* Host: a bot's network id. */
/* Only the network messages' code gets a bot's id: given to every caller, the host's bots stopped
 * hurting anyone (2026-12-03, Fortress Deux: no death in 2 minutes with 15 bots, 4 in 80 s with the id
 * off; one of the gameplay callers, vehicles / carried objects / terminals, takes a player with an id for
 * another machine's). The callers that need it: the hit message (a client learns who hit it), the
 * last-hit record (kill credit), the PlrTick fill (the bots' records) and the kill feed's broadcast. */
static int id_caller_ok(uint32_t from)
{
    return (from >= 0x00281B80u && from < 0x002820A3u)      /* net_hitmsg_send */
           || (from >= 0x00345AB0u && from < 0x00345B30u)   /* mp_last_hit_record */
           || (from >= 0x0027E2A0u && from < 0x0027EB5Fu)   /* msg_plrtick_fill */
           || (from >= 0x0027A4A0u && from < 0x0027A72Bu)   /* the kill feed's broadcast */
           /* a carried object's state message (flags): its carrier. Without a bot's id the host sent its own
            * player, and the clients put the flag on the host's player ("The Tediz have the Flag" for every
            * bot carrier on B, 2026-12-03) */
           || (from >= 0x003B5D70u && from < 0x003B5E92u)
           || (from >= 0x003B4230u && from < 0x003B42A8u)
           || (from >= 0x003BCA00u && from < 0x003BCAC0u)
           /* a vehicle's state message (fill 0x0038F340): its owner (+0x7C/+0x7E/+0x80). Without a bot's id the
            * clients made the host's player the owner of every vehicle a bot got into, so its hits were the
            * host's player's there (2026-12-04, Fortress Deux vehicle 66, `_work\mp6\killc4`) */
           || (from >= 0x0038F340u && from < 0x0038F860u);
}

int net_bots_bot_id(uint32_t ch, uint16_t *id, uint32_t from)
{
    uint32_t chars = MEM32(CHARS);
    int s;
    static int s_id_on = -1;            /* RECOMP_ONLINE_BOTS_ID=0: no id for a bot (test) */
    if (s_id_on < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_ID");
        s_id_on = !(e && *e == '0');
    }
    if (!s_id_on || !s_level || !MEM8(HOST_FLAG) || !chars || ch < chars || !id_caller_ok(from))
        return 0;
    s = (int)((ch - chars) / 0x6D0u);
    if (s > 15 || chars + 0x6D0u * (uint32_t)s != ch || MEM8(SLOT_KIND + (uint32_t)s) != 0xFDu)
        return 0;
    *id = (uint16_t)(FAKE_BASE + (unsigned)num_of_slot(s));    /* its number (to-do 386) */
    return 1;
}

/* Both: the character of a bot's id (the host's bot, a client's stand-in); 0 = unknown. -1 = not a
 * bot's id (the game's own lookup goes on). */
int64_t net_bots_char_of_id(uint16_t id, uint32_t j)
{
    uint32_t chars = MEM32(CHARS);
    int s = id & 15;
    if (!net_bots_on() || !is_fake(id))
        return -1;
    if (j != 0 || !chars)
        return 0;
    if (MEM8(HOST_FLAG)) {              /* the number's slot here (to-do 386) */
        int slot = slot_of_num(s);
        if (s_level && slot >= 0 && MEM8(SLOT_KIND + (uint32_t)slot) == 0xFDu)
            return chars + 0x6D0u * (uint32_t)slot;
        return 0;
    }
    if (s_ent_used[s] && s_mem) {
        int32_t slot = (int32_t)MEM32(FAKE_AT(s_mem, s) + 0xA3Cu);
        if (slot >= 0 && slot < 16)
            return chars + 0x6D0u * (uint32_t)slot;
    }
    return 0;
}

/* Client: a stand-in's entry (0 = not one). */
uint32_t net_bots_puppet_entry(uint32_t ch)
{
    uint32_t chars = MEM32(CHARS);
    int s;
    if (!s_mem || MEM8(HOST_FLAG) || !chars)
        return 0;
    for (s = 0; s < 16; s++) {
        uint32_t fe = FAKE_AT(s_mem, s);
        int32_t slot;
        if (!s_ent_used[s])
            continue;
        slot = (int32_t)MEM32(fe + 0xA3Cu);
        if (slot >= 0 && slot < 16 && chars + 0x6D0u * (uint32_t)slot == ch)
            return fe;
    }
    return 0;
}

/* Client: the machine to tell about a bot (by its id): the host's. 0 = not a bot's id / the host.
 * from = the caller: the host's final results (msg apply 0x0025FA70, the results board's rows) want the
 * bot's own entry (its name, team, not the host's player). */
uint32_t net_bots_machine_of_id(uint16_t id, uint32_t from)
{
    if (!s_mem || MEM8(HOST_FLAG) || !is_fake(id))
        return 0;
    if (from >= 0x0025FA70u && from < 0x0025FD0Au) {
        uint32_t fe = FAKE_AT(s_mem, id & 15u);
        if (s_bots_log)
            fprintf(stderr, "[OBOTS] client: the host's results list names bot %04X (%s)\n", id,
                    MEM16(fe + 0x9D8u) == id ? (const char *)XBOX_PTR(fe + 0x794u) : "no entry here");
        return MEM16(fe + 0x9D8u) == id ? fe : 0;
    }
    return host_entry();
}

/* During our apply: its connection's entry is the bot's. */
uint32_t net_bots_apply_entry(uint32_t conn)
{
    return s_apply_entry && conn == s_apply_conn ? s_apply_entry : 0;
}

/* [NETPOS] (net_watch.c): a bot's network id by its slot here (the host's bot, a client's stand-in);
 * 0 = none. */
uint32_t net_bots_slot_netid(int p)
{
    int s;
    if (p < 0 || p > 15)
        return 0;
    if (MEM8(HOST_FLAG))
        return MEM8(SLOT_KIND + (uint32_t)p) == 0xFDu && s_level ? FAKE_BASE + (unsigned)num_of_slot(p) : 0;
    for (s = 0; s < 16 && s_mem; s++)
        if (s_ent_used[s] && (int32_t)MEM32(FAKE_AT(s_mem, s) + 0xA3Cu) == p)
            return MEM16(FAKE_AT(s_mem, s) + 0x9D8u);
    return 0;
}

/* ==== Probe: the level scripts on every copy (to-do 386's bots, plan step 0; RECOMP_BOTS_LOG=1) ==========
 *
 * docs/research/mp/386-bots-handover-plan.md: the teams' objectives exist only on the host's copy (its scripts give
 * them when question 22 says "a Dumbots game"). A copy that becomes host mid-match needs them. This probe counts each
 * question's asks and each of the scripts' multiplayer commands (0x003674B0: [esp+8] the command, [esp+0xC] its
 * arguments) per 10 s in a match, and names the first three of each command per level with its arguments, on every
 * copy, so a host and its clients can be compared at the load and after a handover: does 22 come again after a host
 * change, which commands does a client skip, what else would a client's "yes" change (client_prepares). */
#define SCRIPT_CMDS   100u

static uint32_t s_q_asks[32];        /* each question's asks since the last summary */
static uint32_t s_cmd_n[SCRIPT_CMDS];  /* each command's calls since the last summary */
static uint8_t s_cmd_named[SCRIPT_CMDS];  /* named this level (the first three) */
static uint8_t s_cmd_level = 0xFF;
static ULONGLONG s_script_sum_at;

/* To-do 386 (plan section 5, step 2): a client whose match has the host's bots sets up the bots' AI state at its
 * load as the host does (net_bots_level_init, the route list's call, question 22 answered yes, so its scripts give
 * the teams the host's objectives: seen with the probe, 2026-12-09, the scripts ask 22 only at the load and gate
 * only the bot commands 74-77, 89, 90 on it), so that it can run them if it becomes the host.
 * RECOMP_ONLINE_BOTS_PREP=0: not (test; as before). */
static int client_prepares(void)
{
    static int s_sw = -1;
    int s;
    if (s_sw < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_PREP");
        s_sw = !(e && *e == '0');
        fprintf(stderr, "[OBOTS] a client that holds the host's bots sets up their AI state at its load: %s\n",
                s_sw ? "on" : "off (RECOMP_ONLINE_BOTS_PREP=0)");
    }
    if (!s_sw || !net_bots_on() || MEM32(GAME_TYPE) != 2u || MEM8(HOST_FLAG))
        return 0;
    if (s_resv_n > 0)
        return 1;
    for (s = 0; s < 16; s++)
        if (s_ent_used[s])
            return 1;
    return 0;
}

static void script_probe_level(void)
{
    if (s_cmd_level != MEM8(LEVEL_NOW)) {
        s_cmd_level = MEM8(LEVEL_NOW);
        memset(s_cmd_named, 0, sizeof s_cmd_named);
    }
}

static void script_probe_question(uint32_t q)
{
    if (q < 32u)
        s_q_asks[q]++;
}

void net_bots_script_cmd(uint32_t cmd, uint32_t args)
{
    net_bots_on();
    if (!s_bots_log || cmd >= SCRIPT_CMDS)
        return;
    script_probe_level();
    s_cmd_n[cmd]++;
    if (s_cmd_named[cmd] < 3u) {
        uint32_t a8 = 0, ac = 0, a10 = 0;
        s_cmd_named[cmd]++;
        if (valid_ptr(args)) {
            a8 = MEM32(args + 8u);
            ac = MEM32(args + 0xCu);
            a10 = MEM32(args + 0x10u);
        }
        fprintf(stderr, "[OBOTS] script command %u (#%u this level): args %08X %08X %08X (host %u, session %u, "
                "level %u, type %u)\n", cmd, s_cmd_named[cmd], a8, ac, a10, MEM8(HOST_FLAG), MEM8(SESSION),
                MEM8(LEVEL_NOW), MEM32(GAME_TYPE));
    }
}

/* Every frame (net_bots_tick): the counts of the last 10 s, in a match. */
static void script_probe_tick(void)
{
    char line[1400];
    size_t len = 0;
    uint32_t i;
    ULONGLONG now;
    if (!s_bots_log || MEM32(GAME_TYPE) != 2u || MEM8(SESSION) != 3u)
        return;
    now = GetTickCount64();
    if (now - s_script_sum_at < 10000u)
        return;
    s_script_sum_at = now;
    len += (size_t)snprintf(line + len, sizeof line - len, "questions");
    for (i = 0; i < 32u && len < sizeof line - 32; i++)
        if (s_q_asks[i])
            len += (size_t)snprintf(line + len, sizeof line - len, " %u:%u", i, s_q_asks[i]);
    len += (size_t)snprintf(line + len, sizeof line - len, "; commands");
    for (i = 0; i < SCRIPT_CMDS && len < sizeof line - 32; i++)
        if (s_cmd_n[i])
            len += (size_t)snprintf(line + len, sizeof line - len, " %u:%u", i, s_cmd_n[i]);
    fprintf(stderr, "[OBOTS] scripts, last 10 s (host %u): %s\n", MEM8(HOST_FLAG), line);
    memset(s_q_asks, 0, sizeof s_q_asks);
    memset(s_cmd_n, 0, sizeof s_cmd_n);
}

/* ==== To-do 386: the old host's bots pass over to the new host (plan section 4 A, step 3) ===============
 *
 * The user 2026-12-09: "Bots should probably pass over", "In place". The game's handover (net_host_migrate
 * 0x0025DD40) never sees the old host's bots: on this copy they are stand-ins, remote players (slot kind F6, ctl
 * +0xBC = 2) with entries of ours outside the machine table, and from the moment this copy is host our lookup no
 * longer finds their entries, so the game's remote update (0x00280A70) would free them. Right after the handover,
 * on the copy that became host, each stand-in becomes this copy's bot with char_spawn_setup's own steps for a bot
 * (0x002B29CD..: slot kind FD, bots_list_add 0x0023B280 with edx 0x008626F8, ctl +0xBC = 1, char +0x43D = 1): the
 * character update (0x002D6570, by ctl +0xBC) then runs the AI for it instead of the records, where it stands. It
 * keeps its number (the other copies' stand-ins carry on), its name (written into this copy's Dumbots name list for
 * its slot, which the HUD and bot_name read), team, class and kills / score. The AI state was set up at this
 * level's load (client_prepares); without it the slot records and route timers are made now (no objectives).
 * A stand-in without a joined character cannot pass over: BOT_LEAVE for it. RECOMP_ONLINE_BOTS_PASS=0: they leave
 * with the old host as before (test). */
extern void sub_0023B280(void);     /* bots_list_add (edx = the list holder, [esp+4] = the slot; ret 4) */

/* ---- To-do 386 step 4: a bot in the leaving host's place (the user 2026-12-09: "Let a dumbot replace the leaving
 * host (unless its too complicated)"; plan section 10) ----------------------------------------------------------
 * Just before the handover every copy notes the leaving host's players as this copy has them (their slots here, team,
 * class, where they stood): the handover's own net_machine_players_remove then frees those slots. The new host puts a
 * bot of that team and class in its slot there with the game's own mid-match join (net_remote_join_in_progress
 * 0x0027D540 on one of our entries; the slot's kind FD first, so char_spawn_setup makes it a bot), where the player
 * stood, and lists it in the roster with "it took the leaving host's player j's place"; every other copy puts its
 * stand-in in the slot that player had there (a slot a player held at the load: the level spawns a character there; a
 * slot that never held one would leave a placeholder, architecture gotcha 20). RECOMP_ONLINE_BOTS_LEAVER=0: not
 * (test). */
typedef struct {
    int have, slot, team, cls;
    float x, y, z;
} Leaver;
static Leaver s_leaver[2];          /* the leaving host's players as this copy had them (its last handover) */

static int leaver_on(void)
{
    static int s_sw = -1;
    if (s_sw < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_LEAVER");
        s_sw = !(e && *e == '0');
    }
    return s_sw;
}

/* Before net_host_migrate (every copy): the host entry's players. */
void net_bots_migrating(void)
{
    uint32_t he, chars = MEM32(CHARS);
    int j;
    memset(s_leaver, 0, sizeof s_leaver);
    if (MEM8(HOST_FLAG) || !net_bots_on() || MEM32(GAME_TYPE) != 2u || MEM8(SESSION) != 3u || !(he = host_entry()))
        return;
    for (j = 0; j < 2; j++) {
        int32_t slot = (int32_t)MEM32(he + 0xA3Cu + 4u * (uint32_t)j);
        Leaver *l = &s_leaver[j];
        if (!(MEM8(he + 0x758u) >> j & 1u) || slot < 0 || slot > 15)
            continue;
        l->have = 1;
        l->slot = slot;
        l->team = (int)(MEM32(he + 4u + 4u * (uint32_t)j) & 1u);
        l->cls = MEM8(he + 0x76Cu + (uint32_t)j);
        if (chars) {
            uint32_t c = chars + 0x6D0u * (uint32_t)slot;
            l->x = MEMF(c + 0x78u);
            l->y = MEMF(c + 0x7Cu);
            l->z = MEMF(c + 0x80u);
        }
        fprintf(stderr, "[OBOTS] the host leaves: its player %d is in slot %d here (team %d, class %d, at "
                "%.0f,%.0f,%.0f)\n", j, slot, l->team, l->cls, l->x, l->y, l->z);
    }
}

/* A slot in its team's strategy (bots state +0x8F54 + 0x2D98 x team): the members +0x20.. (bytes), their count
 * +0x1E, each member's record +0x1D4 = -1, as the team set-up 0x00336FC0 does at the load for every character of
 * the team. A player who had no slot yet at the load (a remote human takes its slot at its first record) is not in
 * it: a bot put in that slot later crashed the AI at once (2026-12-09, _work\mp6\h386_s4b, in 0x0034B830 under
 * bots_update). 1 = added. */
static int team_add_member(int slot, int team, int quiet)
{
    uint32_t st = MEM32(BOTS_STATE), t;
    int i, n;
    char list[64];
    size_t len = 0;
    if (!st || team < 0 || team > 1 || slot < 0 || slot > 15)
        return 0;
    t = st + 0x8F54u + 0x2D98u * (uint32_t)team;
    n = MEM8(t + 0x1Eu);
    list[0] = 0;
    for (i = 0; i < n && i < 16; i++) {
        len += (size_t)snprintf(list + len, sizeof list - len, " %u", MEM8(t + 0x20u + (uint32_t)i));
        if (MEM8(t + 0x20u + (uint32_t)i) == (uint8_t)slot) {
            if (!quiet)
                fprintf(stderr, "[OBOTS] host now (handover): slot %d is in team %d's members already (%d:%s)\n", slot,
                        team, n, list);
            return 0;
        }
    }
    if (n >= 16)
        return 0;
    MEM8(t + 0x20u + (uint32_t)n) = (uint8_t)slot;
    MEM8(t + 0x1Eu) = (uint8_t)(n + 1);
    MEM32(st + 0x8CCu * (uint32_t)slot + 0x1D4u) = 0xFFFFFFFFu;
    fprintf(stderr, "[OBOTS] host now (handover): slot %d added to team %d's members (were %d:%s)\n", slot, team, n,
            list);
    return 1;
}

/* ---- To-do 434 (auto_balance.c): a bot changes sides while it is dead ------------------------------------------
 * As the pause's Change Team does for a player: the slot's team and class, then the game's class change 0x00284C70 (the
 * body dies uncounted; dead already, nothing dies), whose new loadout resets the lives: put back. Its AI belongs to a
 * team's strategy (the members team_add_member fills, made only at the level's load): out of the old one, into the new
 * one, both told to deal their objectives anew (+0x2D84), and the bot's own order and target forgotten. The other
 * machines hear its new side and class in its next record and in the roster. */
extern void sub_00284C70(void);

static void team_drop_member(int slot, int team)
{
    const uint32_t st = MEM32(BOTS_STATE), t = st + 0x8F54u + 0x2D98u * (uint32_t)team;
    int i, n;
    if (!st || team < 0 || team > 1)
        return;
    n = MEM8(t + 0x1Eu);
    for (i = 0; i < n && i < 16; i++)
        if (MEM8(t + 0x20u + (uint32_t)i) == (uint8_t)slot) {
            for (; i + 1 < n && i < 15; i++)
                MEM8(t + 0x20u + (uint32_t)i) = MEM8(t + 0x21u + (uint32_t)i);
            MEM8(t + 0x1Eu) = (uint8_t)(n - 1);
            return;
        }
}

static void ai_side(int slot, int to)
{
    const uint32_t st = MEM32(BOTS_STATE);
    int t;
    if (!st)
        return;
    team_drop_member(slot, !to);
    team_add_member(slot, to, 1);
    MEM32(st + 0x8CCu * (uint32_t)slot + 0x7E4u) = 0;
    MEM8(st + 0x8CCu * (uint32_t)slot + 0x139u) = 0;
    for (t = 0; t < 2; t++)
        MEM8(st + 0x8F54u + 0x2D98u * (uint32_t)t + 0x2D84u) = 1;
}

static int change_to(int slot, int cls, int to, int solo, int living, const char *why)
{
    const uint32_t ctl = char_ctl(slot), lives = 0x008761F8u + 0x24u * (uint32_t)slot;
    char name[17];
    uint8_t had;
    const int from = (int)(MEM32(SLOT_TEAM + 4u * (uint32_t)slot) & 1u);
    if ((!s_level && !solo) || !ctl || MEM8(SLOT_KIND + (uint32_t)slot) != 0xFDu
        || (MEM32(ctl + 0x204u) != 2u && !(living && MEM32(ctl + 0x204u) == 0u)))
        return 0;
    had = MEM8(lives);
    MEM32(SLOT_TEAM + 4u * (uint32_t)slot) = (uint32_t)to;
    MEM8(SLOT_CLASS + (uint32_t)slot) = (uint8_t)cls;
    {
        const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
        const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
        g_ebx = (uint32_t)slot;
        g_edi = (uint32_t)cls;
        g_esp -= 4;
        MEM32(g_esp) = 0;               /* return address */
        sub_00284C70();
        g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
        g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
    }
    MEM8(lives) = had;
    if (to != from)
        ai_side(slot, to);
    if (!solo) {
        host_bot_entry(slot);           /* its entry follows (the player list, the boards) */
        host_send_roster(1);
    }
    bot_name(slot, name);
    fprintf(stderr, "[OBOTS] host: bot in slot %d (%s) changes to the %s (class %d, lives %d): %s\n", slot,
            name, to ? "Tediz" : "SHC", cls, (int)(int8_t)had, why);
    fflush(stderr);
    return 1;
}

static int change_side(int slot, int cls, int solo, int living, const char *why)
{
    return change_to(slot, cls, !(MEM32(SLOT_TEAM + 4u * (uint32_t)slot) & 1u), solo, living, why);
}

/* A custom map's class limits (cmap_class_limit): the game's own count leaves the bots out, so a person gets a class bots have filled. One
 * of those bots then takes another class at its next death. Now and then, in a local game or on the host. */
void net_bots_classes_frame(void)
{
    static ULONGLONG at;
    const ULONGLONG now = GetTickCount64();
    int n[2][8] = { { 0 } }, s, k;
    const int solo = MEM32(GAME_TYPE) == 1u;
    if (now - at < 500u || (!solo && (!s_level || MEM32(GAME_TYPE) != 2u || !MEM8(HOST_FLAG))))
        return;
    at = now;
    for (k = 1; k < 7 && cmap_class_limit((uint32_t)k) >= 16; k++)
        ;
    if (k == 7 || !gm_teams_next())
        return;
    for (s = 0; s < 16; s++)
        if (MEM8(SLOT_KIND + (uint32_t)s) != 0xFFu && MEM8(SLOT_CLASS + (uint32_t)s) < MEM32(CLASS_COUNT))
            n[MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u][MEM32(CLASSES + 0x40u * MEM8(SLOT_CLASS + (uint32_t)s) + 0x14u) & 7u]++;
    for (s = 0; s < 16; s++) {
        const uint32_t c = MEM8(SLOT_CLASS + (uint32_t)s), side = MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u;
        uint32_t t, kind, best = 0xFFu;
        if (MEM8(SLOT_KIND + (uint32_t)s) != 0xFDu || c >= MEM32(CLASS_COUNT))
            continue;
        kind = MEM32(CLASSES + 0x40u * c + 0x14u) & 7u;
        if (n[side][kind] <= cmap_class_limit(kind))
            continue;
        for (t = 0; t < MEM32(CLASS_COUNT) && t < 64u; t++) {
            const uint32_t r = CLASSES + 0x40u * t, kk = MEM32(r + 0x14u) & 7u;
            if (MEM32(r + 0x18u) == MEM32(CLASSES + 0x40u * c + 0x18u) && (MEM32(r + 8u) != 0) == (side != 0) && n[side][kk] < cmap_class_limit(kk)
                && (best == 0xFFu || n[side][kk] < n[side][MEM32(CLASSES + 0x40u * best + 0x14u) & 7u]))
                best = t;
        }
        if (best != 0xFFu && change_to(s, (int)best, (int)side, solo, 0, "class limit")) {
            n[side][kind]--;
            n[side][MEM32(CLASSES + 0x40u * best + 0x14u) & 7u]++;
        }
    }
}

int net_bots_flip_side(int slot, int cls)
{
    return change_side(slot, cls, 0, 0, "Auto Balance");
}

int net_bots_change_side(int slot, int cls)
{
    return change_side(slot, cls, MEM32(GAME_TYPE) == 1u, 1, "infected");
}

/* A client: the host's record gives a joined stand-in another side or class than its slot here has. */
static void client_bot_side(int s, uint32_t fe, int team, int cls)
{
    const uint32_t slot = MEM32(fe + 0xA3Cu);
    if (!s_joined[s] || slot > 15u || MEM8(SLOT_KIND + slot) != 0xF6u
        || ((int)(MEM32(SLOT_TEAM + 4u * slot) & 1u) == team && MEM8(SLOT_CLASS + slot) == (uint8_t)cls))
        return;
    MEM32(SLOT_TEAM + 4u * slot) = (uint32_t)team;
    MEM8(SLOT_CLASS + slot) = (uint8_t)cls;
    MEM8(fe + 0x75Bu) |= 1u;            /* "new class": the game builds its character anew (0x00280940) */
    if (s_prepared)
        ai_side((int)slot, team);       /* should this copy become the host */
    fprintf(stderr, "[OBOTS] client: bot %04X changes to the %s (class %d) in slot %u\n", FAKE_BASE + (unsigned)s,
            team ? "Tediz" : "SHC", cls, slot);
    fflush(stderr);
}

/* The new host, after its stand-ins became bots: a bot in each leaving player's slot. */
static void host_leaver_bots(void)
{
    uint32_t m = guest_mem(), chars = MEM32(CHARS);
    int j;
    if (!leaver_on() || !m || !chars)
        return;
    for (j = 0; j < 2; j++) {
        Leaver *l = &s_leaver[j];
        uint32_t fe, ctl;
        char name[17];
        int num, slot = l->slot;
        if (!l->have)
            continue;
        if (MEM8(SLOT_KIND + (uint32_t)slot) != 0xFFu) {
            fprintf(stderr, "[OBOTS] host now (handover): the leaving player %d's slot %d is not free (kind %02X): "
                    "no bot in its place\n", j, slot, MEM8(SLOT_KIND + (uint32_t)slot));
            continue;
        }
        for (num = 0; num < 16 && (s_num_slot[num] < 16u || s_host_ent[num]); num++)
            ;
        if (num == 16)
            continue;
        MEM8(SLOT_KIND + (uint32_t)slot) = 0xFDu;
        MEM32(SLOT_TEAM + 4u * (uint32_t)slot) = (uint32_t)l->team;
        MEM8(SLOT_CLASS + (uint32_t)slot) = (uint8_t)l->cls;
        MEM8(SLOT_BOTBYTE + (uint32_t)slot) = 0;
        num_set(num, slot);
        if (!(fe = host_bot_entry(slot)))
            continue;
        {   /* the game's own mid-match join, as for a remote player (stand_in_join). Its x, y, z are whole numbers
             * it turns into floats itself ((float)param_2): float bits there put the first build's bot at
             * -996660480,... and its AI crashed (2026-12-09, _work\mp6\h386_s4a) */
            const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
            const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
            g_ecx = fe;
            g_eax = 0;                  /* j */
            g_esp -= 4;
            MEM32(g_esp) = (uint32_t)(int32_t)l->z;
            g_esp -= 4;
            MEM32(g_esp) = (uint32_t)(int32_t)l->y;
            g_esp -= 4;
            MEM32(g_esp) = (uint32_t)(int32_t)l->x;
            g_esp -= 4;
            MEM32(g_esp) = 0;           /* return address */
            sub_0027D540();
            g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
            g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
        }
        ctl = char_ctl(slot);
        team_add_member(slot, l->team, 0);
        bot_name(slot, name);
        s_was_bot[num] = 1;
        s_replaces[num] = (uint8_t)(j + 1);
        fprintf(stderr, "[OBOTS] host now (handover): bot %04X (%s) takes the leaving player %d's place in slot %d "
                "(team %d, class %d; spawned: type 0x%X, ctl kind %d, state %d, at %.0f,%.0f,%.0f)\n",
                FAKE_BASE + (unsigned)num, name, j, slot, l->team, l->cls, MEM32(chars + 0x6D0u * (uint32_t)slot + 0x64u),
                ctl ? (int)MEM32(ctl + 0xBCu) : -1, ctl ? (int)MEM32(ctl + 0x204u) : -1,
                MEMF(chars + 0x6D0u * (uint32_t)slot + 0x78u), MEMF(chars + 0x6D0u * (uint32_t)slot + 0x7Cu),
                MEMF(chars + 0x6D0u * (uint32_t)slot + 0x80u));
    }
}

/* A client: the new host's roster lists a bot in the leaving host's player j's place: its stand-in in the slot that
 * player had here (reserved as at a match start: kind F6, team, class, entry; the records then join it there). */
static void client_leaver_bot(int num, int j, const PlanBot *b)
{
    Leaver *l;
    if (!leaver_on() || num < 0 || num > 15 || j < 0 || j > 1 || MEM8(HOST_FLAG))
        return;
    l = &s_leaver[j];
    if (s_ent_used[num] || s_resv[num] < 16u || !l->have)
        return;                         /* known already, or no note of that player here: the first free slot */
    if (MEM8(SLOT_KIND + (uint32_t)l->slot) != 0xFFu)
        return;
    MEM8(SLOT_KIND + (uint32_t)l->slot) = 0xF6u;
    MEM32(SLOT_TEAM + 4u * (uint32_t)l->slot) = b->team & 1u;
    MEM8(SLOT_CLASS + (uint32_t)l->slot) = b->cls;
    MEM8(SLOT_BOTBYTE + (uint32_t)l->slot) = 0;
    s_resv[num] = (uint8_t)l->slot;
    s_resv_bot[num] = *b;
    s_resv_n++;
    client_prepare(num);
    l->have = 0;                        /* used */
    fprintf(stderr, "[OBOTS] client: bot %04X (%s) took the leaving host's player %d's place: its stand-in in that "
            "player's slot %d here\n", FAKE_BASE + (unsigned)num, b->name, j, l->slot);
}

static void name_to_list(int slot, const char *name)
{
    uint32_t base = MEM32(BOT_NAMES), a;
    int i, k = (MEM8(TWO_LOCAL) ? slot - 2 : slot - 1) & 15;
    if (!valid_ptr(base))
        return;
    a = base + 0x22u * (uint32_t)k;
    for (i = 0; i < 16 && name[i]; i++)
        MEM16(a + 2u * (uint32_t)i) = (uint8_t)name[i];
    MEM16(a + 2u * (uint32_t)i) = 0;
}

void net_bots_migrated(int was_host)
{
    static int s_pass = -1;
    uint32_t m = s_mem, chars = MEM32(CHARS), st;
    int s, n = 0, dropped = 0, k, nm;
    char got[96];
    size_t len = 0;
    if (s_pass < 0) {
        const char *e = getenv("RECOMP_ONLINE_BOTS_PASS");
        s_pass = !(e && *e == '0');
    }
    if (was_host || !MEM8(HOST_FLAG) || !net_bots_on() || MEM32(GAME_TYPE) != 2u || MEM8(SESSION) != 3u)
        return;
    if (!s_pass) {
        fprintf(stderr, "[OBOTS] host now (handover): the old host's bots are not passed over "
                "(RECOMP_ONLINE_BOTS_PASS=0)\n");
        return;
    }
    got[0] = 0;
    nums_clear();
    for (s = 0; s < 16 && m && chars; s++) {    /* s = the bot's number */
        uint32_t fe = FAKE_AT(m, s), ch, ctl;
        int32_t slot;
        char name[17];
        if (!s_ent_used[s])
            continue;
        slot = (int32_t)MEM32(fe + 0xA3Cu);
        ctl = slot >= 0 && slot < 16 ? char_ctl(slot) : 0;
        memcpy(name, (const void *)XBOX_PTR(fe + 0x794u), 16);
        name[16] = 0;
        if (!s_joined[s] || !ctl || MEM8(SLOT_KIND + (uint32_t)slot) != 0xF6u || MEM32(ctl + 0xBCu) != 2u) {
            fprintf(stderr, "[OBOTS] host now (handover): bot %04X (%s) cannot pass over (slot %d, joined %d): it "
                    "leaves\n", FAKE_BASE + (unsigned)s, name, (int)slot, s_joined[s]);
            if (slot >= 0 && slot < 16)
                remove_entry_players(fe);
            s_ent_used[s] = 0;
            s_leave_slot[s] = LEAVE_SENDS;
            s_leave_at = 0;
            dropped++;
            continue;
        }
        ch = chars + 0x6D0u * (uint32_t)slot;
        {   /* char_spawn_setup's bot steps (0x002B29CD..0x002B29F8) */
            const uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx;
            const uint32_t esi = g_esi, edi = g_edi, ebp = g_ebp, esp = g_esp;
            MEM8(SLOT_KIND + (uint32_t)slot) = 0xFDu;
            g_esp -= 4;
            MEM32(g_esp) = (uint32_t)MEM16(ch + 0x60u);
            g_edx = 0x008626F8u;
            g_esp -= 4;
            MEM32(g_esp) = 0;           /* return address */
            sub_0023B280();
            g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx;
            g_esi = esi; g_edi = edi; g_ebp = ebp; g_esp = esp;
            MEM32(ctl + 0xBCu) = 1;
            MEM8(ch + 0x43Du) = 1;
        }
        /* A stand-in that died before the handover waits in the player state machine's (0x002CB8A0) remote-death
         * state 0xD for its machine to send its energy back, which never comes for a bot (seen 2026-12-09, bot 7F01
         * dead for good under the new host, _work\mp6\h386_s3a). A bot's own death is state 2 with the respawn
         * countdown +0x212 (1/60 s), then the spawn spot (0x001FF3B0) and the respawn: it goes that way now. */
        if (MEM32(ctl + 0x204u) == 0xDu) {
            MEM32(ctl + 0x204u) = 2;
            MEM16(ctl + 0x212u) = 120;
            MEM16(ctl + 0x214u) = 0;
            fprintf(stderr, "[OBOTS] host now (handover): bot %04X was dead (waiting for its old host): it respawns "
                    "as a bot\n", FAKE_BASE + (unsigned)s);
        }
        name_to_list(slot, name);
        team_add_member(slot, (int)(MEM32(SLOT_TEAM + 4u * (uint32_t)slot) & 1u), 1);  /* a late stand-in's slot */
        num_set(s, slot);
        s_host_ent[s] = 1;              /* its entry is the host's entry for it now (the player list) */
        s_was_bot[s] = 1;
        memset(s_press[slot], 0, sizeof s_press[slot]);
        s_ent_used[s] = 0;              /* no longer a stand-in */
        s_joined[s] = 0;
        s_mapped[s] = -1;
        s_rx[s].have = s_rx[s].fresh = 0;
        s_hold_kind[s] = 0;
        len += (size_t)snprintf(got + len, sizeof got - len, " %X:%d", s, (int)slot);
        n++;
    }
    memset(s_resv, 0xFF, sizeof s_resv);
    s_resv_n = 0;
    if (n > 0 || s_prepared)            /* step 4: a bot in the leaving host's player's place (a match with the
                                         * host's bots: their AI state is set up here) */
        host_leaver_bots();
    s_level = host_bot_match();
    s_frames = 0;
    if (s_level && !s_prepared) {       /* the AI state was not set up at the load: the records and timers now */
        if (!s_timers) {
            call0(sub_00341880);        /* bots_route_timers_alloc */
            s_timers = 1;
        }
        call0(sub_0036B940);            /* bots_init_records (no objectives: the scripts gave them only at the load) */
        fprintf(stderr, "[OBOTS] host now (handover): the bots' AI state was not set up at the load: made now, "
                "without the map's objectives\n");
    }
    /* the joins watcher starts from the machines there now (else every player looks like a joiner) */
    nm = (int8_t)MEM8(MACHINE_COUNT);
    if (nm > 15)
        nm = 15;
    for (k = 0; k < nm; k++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)k;
        s_seen_id[k] = MEM16(e + 0x9D8u);
        s_seen_mask[k] = MEM8(e + 0x758u) & 3u;
    }
    s_seen_n = nm > 0 ? nm : 0;
    s_join_team[0] = s_join_team[1] = 0;
    st = MEM32(BOTS_STATE);
    fprintf(stderr, "[OBOTS] host now (handover): %d of the old host's bots pass over (number:slot%s), %d leave; "
            "AI %s (first bot %d, players %d)\n", n, n ? got : " none", dropped,
            s_level ? (s_prepared ? "set up at the load" : "set up now") : "off",
            st ? (int8_t)MEM8(st + 0xCu) : -1, st ? (int8_t)MEM8(st + 0xDu) : -1);
    if (s_level)
        host_send_roster(1);            /* at once: the other copies keep their stand-ins */
}
