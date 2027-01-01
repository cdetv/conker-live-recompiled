/* auto_balance.c: Auto Balance (to-do 434).
 *
 * The user (2026-12-15): "This is basically auto balancing, right? Can we just make it a general server setting and
 * have it auto balance teams in general instead of just bots?" The design they agreed to: one "Auto Balance" setting in
 * Configure Game (solo Dumbots too), off by default, in place of the game's own "Even Teams"; new players go to the
 * smaller side; bots switch first; a player only moves while the teams are still two or more apart, at a respawn, the
 * newest player first, with a message; Free for All and Gun Game ignore it.
 *
 * What the game has (code dig 2026-12-15, docs/conker-notes.md): Even Teams [0x00862C88] puts a joiner on the side with
 * fewer players and skips his team page, and hides the pause's Change Team; nothing evens teams that become uneven
 * later. That byte goes to the joiners with the player list, so it carries our setting too (hosts only; in solo
 * Dumbots it stays 0: Change Team stays there).
 *  - Solo Dumbots: the bots are dealt from the setup's two lists at mp_match_start; lists at most one apart (Num Bots
 *    and Randomize always make them so) are evened with the players counted, so a player never starts on the bigger
 *    side; lists two or more apart were made so by hand and stay.
 *  - The host's online bots: the same on net_bots.c's plan.
 *  - In a match, the host: teams two or more apart for 3 s: a dead bot of the bigger side comes back on the other
 *    (net_bots_flip_side); with no bot there, the newest player of that side at his next death (after 20 s anyone of
 *    that side who dies). He changes as with the game's own Change Team: the same kind of class on the other side, the
 *    score kept, no death counted.
 *  - In the lobby the same for players alone, the newest one at once (a bot plan is even by itself).
 * Log: [BALANCE]. RECOMP_AUTO_BALANCE=0/1 over the setting. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "auto_balance.h"
#include "game_modes.h"
#include "net_bots.h"
#include "settings.h"
#include "ui_text.h"

#define EVEN_TEAMS   0x00862C88u        /* u8: the settings block's Even Teams */
#define GAME_TYPE    0x00863D04u        /* 1 local, 2 System Link */
#define SESSION      0x00863D08u        /* 2 the lobby, 3 a match */
#define HOST_FLAG    0x00862C5Cu
#define ENDING       0x00776541u        /* the match is decided */
#define LOCAL_MASK   0x0086E980u        /* u8: the local players signed in */
#define LOCAL_TEAM   0x00862CC0u        /* u32 x2 */
#define LOCAL_IDX    0x00862CCBu        /* s8 x2: their slots */
#define SLOT_KIND    0x00849894u        /* u8 x16: 0/1 local, F6 remote, FD bot, FF free */
#define SLOT_TEAM    0x007761A0u        /* u32 x16 */
#define SLOT_CLASS   0x007761F4u        /* u8 x16 */
#define MACHINES     0x00864EC8u        /* the remote machines, 0xA50 each */
#define MACHINE_COUNT 0x00864EC1u       /* s8 */
#define CHARS        0x0084A5F8u
#define LIVES        0x008761F8u        /* s8, 0x24 a player */
#define MATCH_ROWS   0x00776280u        /* 0x2C a player: +0x24 team changes, +0x28 when the next is allowed */
#define LIST_DUE     0x00862E58u        /* u8: the player list goes out at the next chance */
#define CLASS_COUNT  0x00777EC4u
#define CLASSES      0x00777ED0u        /* 0x40 a class: +8 side, +0x14 kind, +0x18 era */
#define DUMBOTS      0x00862998u        /* u8: a match from Dumbots' pages */
#define BOTS_WORK    0x008626F8u        /* Dumbots' setup: +0x2A4 the Tediz list, +0x2B4 the SHC list (vectors) */
#define BOTS_SWAPPED 0x0086298Cu        /* u8: the two lists the other way round */
#define VIEWS_M1     0x0084A144u
#define LOCAL_CLASS  0x00864EBFu        /* u8 x2: the local players' classes */
#define CLASS_NEW    0x0086E983u        /* u8: bit per local player: his class goes out with the next player state */
#define LOOK_NEW     0x00862CA0u        /* u8: bit per local player: the lobby shows his class anew */

#define UNEVEN_MS    3000u              /* uneven this long before anyone moves (a player may be coming back) */
#define NEWEST_MS    20000u             /* the newest player's turn; then whoever of that side dies first */
#define LOBBY_MS     4000u
#define MESSAGE_MS   6000u

extern void sub_0023BBA0(void);         /* a bot of a kind the map has into a team list (cdecl, the list) */
extern void sub_00284C70(void);         /* a player's class change (ebx slot, edi class): the body dies uncounted */
extern void sub_001F7580(void);         /* the pause's Change Team (eax the character): the host's branch */
extern void sub_0028EAD0(void);         /* the lobby shows local player eax's class anew */
extern void sub_001C74F0(void);         /* mp_campaign_get (eax) */
extern void sub_001C7670(void);         /* a campaign game is on (ecx) -> al */

static void own_class_side(void);
static DWORD s_uneven_at, s_lobby_at, s_msg_at;
static int s_uneven_big = -1;
static int s_msg_team;
static int s_team_was[2] = { -1, -1 };

typedef struct { uint32_t r[8]; } GRegs;

static void g_save(GRegs *g)
{
    g->r[0] = g_eax; g->r[1] = g_ecx; g->r[2] = g_edx; g->r[3] = g_ebx;
    g->r[4] = g_esi; g->r[5] = g_edi; g->r[6] = g_ebp; g->r[7] = g_esp;
}

static void g_restore(const GRegs *g)
{
    g_eax = g->r[0]; g_ecx = g->r[1]; g_edx = g->r[2]; g_ebx = g->r[3];
    g_esi = g->r[4]; g_edi = g->r[5]; g_ebp = g->r[6]; g_esp = g->r[7];
}

static void g_push(uint32_t v)
{
    g_esp -= 4;
    MEM32(g_esp) = v;
}

static int s_kept = -1;                 /* the old host's setting in a match taken over (to-do 470), -1 none */

void auto_balance_keep(int on)
{
    const int was = s_kept;
    s_kept = on;
    if (on < 0 && was >= 0) {           /* the own one again: the lobby's Level Details, the joiners' rules */
        auto_balance_apply();
        if (MEM8(HOST_FLAG) && MEM32(SESSION) == 2u)
            MEM8(LIST_DUE) = 1;
    }
}

int auto_balance_chosen(void)
{
    static int env = -2;
    const char *v;
    if (env == -2) {
        v = getenv("RECOMP_AUTO_BALANCE");
        env = v && *v ? *v != '0' : -1;
    }
    if (env >= 0)
        return env;
    if (s_kept >= 0)
        return s_kept;
    v = settings_get("auto_balance");
    return v && *v == '1';
}

void auto_balance_choose(int on)
{
    if (on == auto_balance_chosen())
        return;
    settings_set("auto_balance", on ? "1" : "0");
    if (s_kept >= 0)
        s_kept = on;
    fprintf(stderr, "[BALANCE] Auto Balance %s\n", on ? "on" : "off");
    fflush(stderr);
    auto_balance_apply();
    if (MEM8(HOST_FLAG) && MEM32(SESSION) == 2u)
        MEM8(LIST_DUE) = 1;             /* the joiners hear it with the player list */
}

/* This copy hosts and the teams count: the setting acts. */
static int hosting(void)
{
    return MEM32(GAME_TYPE) == 2u && MEM8(HOST_FLAG) && auto_balance_chosen();
}

/* A mode of ours is picked: without teams, or (Infection) with sides of its own making. */
static int no_teams_picked(void)
{
    return gm_chosen() > GM_TDM;
}

/* To-do 439: Infection is the next (or this) match. Even Teams is on in it whatever Auto Balance says: that hides Change Team and
 * the joiners' team page, and lets own_class_side give a player moved over a class of his new side. */
static int infection_next(void)
{
    return gm_mode_next(GM_INF, -1);
}

void auto_balance_apply(void)
{
    uint8_t want;
    if (MEM32(GAME_TYPE) == 2u ? !MEM8(HOST_FLAG) && MEM32(SESSION) != 0u : MEM32(GAME_TYPE) != 1u || !MEM8(DUMBOTS))
        return;                         /* a joiner: the host's; the campaign: its own */
    /* Infection in solo Dumbots too: an infected player must not change back */
    want = (MEM32(GAME_TYPE) == 2u && auto_balance_chosen() && !no_teams_picked()) || infection_next();
    if (MEM8(EVEN_TEAMS) != want)
        MEM8(EVEN_TEAMS) = want;
}

void auto_balance_record(uint32_t rec)
{
    MEM8(rec + 4u) = (uint8_t)(auto_balance_chosen() && !no_teams_picked());
}

static volatile LONG s_note_at, s_note_team;

int auto_balance_lobby_note(void)
{
    const LONG at = s_note_at;
    return at && (DWORD)GetTickCount() - (DWORD)at < MESSAGE_MS + 2000u ? (int)s_note_team : -1;
}

/* ---- the bots at a match's start ------------------------------------------------------------------------- */

int auto_balance_plan(const int humans[2], int want[2], const int setup[2])
{
    int moved = 0;
    if (infection_next()) {             /* to-do 439: every bot starts as SHC */
        moved = want[1];
        want[0] += want[1];
        want[1] = 0;
        return moved != 0;
    }
    if (!auto_balance_chosen() || no_teams_picked() || abs(setup[0] - setup[1]) >= 2)
        return 0;                       /* off, or uneven by hand */
    for (;;) {
        const int t0 = humans[0] + want[0], t1 = humans[1] + want[1], big = t0 > t1 ? 0 : 1;
        const int d = abs(t0 - t1);
        /* two apart: one bot over; one apart with more players on the bigger side: they get the smaller one */
        if (d < 1 || !want[big] || (d == 1 && humans[big] <= humans[!big]))
            break;
        want[big]--;
        want[!big]++;
        moved++;
        if (d == 1 || moved > 15)
            break;
    }
    return moved != 0;
}

static int vec_len(uint32_t v)
{
    const uint32_t b = MEM32(v + 4u), e = MEM32(v + 8u);
    return b && e >= b ? (int)((e - b) / 4u) : 0;
}

static int campaign(void)
{
    GRegs r;
    int on;
    g_save(&r);
    g_eax &= ~0xFFu;
    g_push(0);
    sub_001C74F0();
    g_ecx = g_eax;
    g_push(0);
    sub_001C7670();
    on = (g_eax & 0xFFu) != 0;
    g_restore(&r);
    return on;
}

void auto_balance_match_start(void)
{
    uint32_t list[2];                   /* by side: 0 SHC, 1 Tediz */
    int humans[2] = { 0, 0 }, have[2], want[2], s;
    s_uneven_at = s_msg_at = 0;
    s_uneven_big = -1;
    s_team_was[0] = s_team_was[1] = -1;
    auto_balance_apply();
    own_class_side();
    if (MEM32(GAME_TYPE) != 1u || !MEM8(DUMBOTS) || !auto_balance_chosen() || no_teams_picked())
        return;
    for (s = 0; s < 2; s++)
        if (MEM8(LOCAL_MASK) >> s & 1u)
            humans[MEM32(LOCAL_TEAM + 4u * (uint32_t)s) & 1u]++;
    s = MEM8(BOTS_SWAPPED) != 0;
    list[1 ^ s] = BOTS_WORK + 0x2A4u;
    list[0 ^ s] = BOTS_WORK + 0x2B4u;
    have[0] = want[0] = vec_len(list[0]);
    have[1] = want[1] = vec_len(list[1]);
    if (have[0] + have[1] < 1 || have[0] + have[1] > 15 || campaign() || !auto_balance_plan(humans, want, have)) {
        fprintf(stderr, "[BALANCE] solo start: players %d / %d, bots %d / %d: as they are\n", humans[0], humans[1],
                have[0], have[1]);
        return;
    }
    while (vec_len(list[0]) != want[0]) {
        const int from = vec_len(list[0]) > want[0] ? 0 : 1;
        const uint32_t end = MEM32(list[from] + 8u) - 4u, kind = MEM32(end);
        const int n = vec_len(list[!from]);
        GRegs r;
        g_save(&r);
        g_push(list[!from]);
        g_push(0);                      /* return address; cdecl: the argument stays */
        sub_0023BBA0();                 /* the game's own way to make the list longer */
        g_restore(&r);
        if (vec_len(list[!from]) != n + 1) {
            fprintf(stderr, "[BALANCE] solo start: the list did not grow: left as it is\n");
            return;
        }
        MEM32(MEM32(list[!from] + 8u) - 4u) = kind;     /* the same kind of class */
        MEM32(list[from] + 8u) -= 4u;
    }
    fprintf(stderr, "[BALANCE] solo start: players %d / %d, bots %d / %d -> %d / %d\n", humans[0], humans[1], have[0],
            have[1], want[0], want[1]);
    fflush(stderr);
}

/* ---- the host, in a match --------------------------------------------------------------------------------- */

static uint32_t ctl_of_slot(int s)
{
    const uint32_t chars = MEM32(CHARS);
    const uint32_t ctl = chars && s >= 0 && s < 16 ? MEM32(chars + 0x6D0u * (uint32_t)s + 0x568u) : 0u;
    return ctl >= 0x10000u && ctl < 0x84000000u ? ctl : 0u;
}

typedef struct {
    int slot, local;                    /* local: 0 / 1 a player of this machine, -1 a remote one */
    uint32_t entry;                     /* ... its machine entry */
    int j, order;                       /* ... his number there; when he joined (higher = later) */
    int team;
} Human;

static int humans_list(Human *out, int max)
{
    int n = 0, k, j;
    const int mc = (int8_t)MEM8(MACHINE_COUNT);
    for (j = 0; j < 2 && n < max; j++)
        if (MEM8(LOCAL_MASK) >> j & 1u) {
            Human *h = &out[n++];
            h->slot = (int8_t)MEM8(LOCAL_IDX + (uint32_t)j);
            h->local = j;
            h->entry = 0;
            h->j = j;
            h->order = -1;              /* the host was first */
            h->team = (int)(MEM32(LOCAL_TEAM + 4u * (uint32_t)j) & 1u);
        }
    for (k = 0; k < mc && k < 15; k++) {
        const uint32_t e = MACHINES + 0xA50u * (uint32_t)k;
        for (j = 0; j < 2 && n < max; j++)
            if (MEM8(e + 0x758u) >> j & 1u) {
                Human *h = &out[n++];
                h->slot = (int32_t)MEM32(e + 0xA3Cu + 4u * (uint32_t)j);
                h->local = -1;
                h->entry = e;
                h->j = j;
                h->order = MEM16(e + 0x9D8u);   /* the network id: each joiner's is higher than the last */
                h->team = (int)(MEM32(e + 4u + 4u * (uint32_t)j) & 1u);
            }
    }
    return n;
}

/* The same kind of class, the other side's, of the same era (0x00292A30's rule); the class itself if there is none. */
static int other_class(int cls)
{
    const int n = (int)MEM32(CLASS_COUNT);
    const uint32_t c = CLASSES + 0x40u * (uint32_t)cls;
    int i;
    for (i = 0; cls >= 0 && cls < n && i < n && i < 64; i++) {
        const uint32_t o = CLASSES + 0x40u * (uint32_t)i;
        if (MEM32(o + 0x14u) == MEM32(c + 0x14u) && MEM32(o + 0x18u) == MEM32(c + 0x18u)
            && MEM32(o + 8u) != MEM32(c + 8u))
            return i;
    }
    return cls;
}

/* A player moved in the lobby is on the new side, but his class is his own machine's to say, and it stayed the old
 * side's (2026-12-15: he started as a Tediz in the SHC's landing craft, on every copy): the same kind of class of his
 * side, while Auto Balance is on. Every machine, for its own players. */
static void own_class_side(void)
{
    uint32_t j;
    if (MEM32(GAME_TYPE) != 2u || !MEM8(EVEN_TEAMS))
        return;
    for (j = 0; j < 2u; j++) {
        const int cls = MEM8(LOCAL_CLASS + j), team = (int)(MEM32(LOCAL_TEAM + 4u * j) & 1u);
        int to;
        if (!(MEM8(LOCAL_MASK) >> j & 1u) || cls >= (int)MEM32(CLASS_COUNT)
            || (MEM32(CLASSES + 0x40u * (uint32_t)cls + 8u) != 0u) == (team != 0) || (to = other_class(cls)) == cls)
            continue;
        MEM8(LOCAL_CLASS + j) = (uint8_t)to;
        MEM8(CLASS_NEW) |= (uint8_t)(1u << j);
        MEM8(LOOK_NEW) |= (uint8_t)(1u << j);
        if (MEM32(SESSION) == 2u) {
            GRegs r;
            g_save(&r);
            g_eax = j;
            g_push(0);
            sub_0028EAD0();             /* the model on his lobby page is the new class's */
            g_restore(&r);
            if (!infection_next()) {    /* (its words are Auto Balance's) */
                InterlockedExchange(&s_note_team, team);
                InterlockedExchange(&s_note_at, (LONG)(GetTickCount() ? GetTickCount() : 1u));
            }
        }
        fprintf(stderr, "[BALANCE] this machine's player %u is on the %s now: class %d -> %d\n", j,
                team ? "Tediz" : "SHC", cls, to);
        fflush(stderr);
    }
}

static void message(int team)
{
    s_msg_team = team;
    s_msg_at = GetTickCount() ? GetTickCount() : 1u;
}

/* A player to the other side. In a match only while he is dead: his next respawn is there. */
static void move_human(const Human *h, int in_match)
{
    const int to = !h->team;
    GRegs r;
    if (h->local >= 0) {
        if (in_match) {                 /* the host's own: the pause's Change Team, its use and its wait given back */
            const uint32_t row = MATCH_ROWS + 0x2Cu * (uint32_t)h->slot;
            const uint32_t n = MEM32(row + 0x24u), at = MEM32(row + 0x28u);
            g_save(&r);
            g_eax = MEM32(CHARS) + 0x6D0u * (uint32_t)h->slot;
            g_push(0);
            sub_001F7580();
            g_restore(&r);
            MEM32(row + 0x24u) = n;
            MEM32(row + 0x28u) = at;
            message(to);
        }
    } else {
        const uint32_t e = h->entry;
        const int cls = other_class(MEM8(e + 0x76Cu + (uint32_t)h->j));
        MEM8(e + 0x76Cu + (uint32_t)h->j) = (uint8_t)cls;
        MEM8(e + 0x75Bu) |= (uint8_t)(1u << h->j);
        MEM32(e + 4u + 4u * (uint32_t)h->j) = (uint32_t)to;
        if (in_match && h->slot >= 0 && h->slot < 16) {
            const uint32_t lives = LIVES + 0x24u * (uint32_t)h->slot;
            const uint8_t had = MEM8(lives);
            MEM32(SLOT_TEAM + 4u * (uint32_t)h->slot) = (uint32_t)to;
            MEM8(SLOT_CLASS + (uint32_t)h->slot) = (uint8_t)cls;
            g_save(&r);
            g_ebx = (uint32_t)h->slot;
            g_edi = (uint32_t)cls;
            g_push(0);
            sub_00284C70();
            g_restore(&r);
            MEM8(lives) = had;
        }
    }
    MEM8(LIST_DUE) = 1;
    fprintf(stderr, "[BALANCE] player in slot %d (%s, joined as %d) to the %s%s\n", h->slot,
            h->local >= 0 ? "this machine's" : "a remote one", h->order, to ? "Tediz" : "SHC",
            in_match ? " at his respawn" : " in the lobby");
    fflush(stderr);
}

/* Dead and waiting to respawn, as this (host) machine has him: 2 its own player or bot, 0xD a remote one. */
static int waits(int slot)
{
    const uint32_t ctl = ctl_of_slot(slot);
    const uint32_t st = ctl ? MEM32(ctl + 0x204u) : 0;
    return st == 2u || st == 0xDu;
}

/* ---- Infection's side changes (to-do 439) --------------------------------------------------------------------- */

int auto_balance_waits(int slot)
{
    return waits(slot);
}

int auto_balance_last_joined(void)
{
    Human h[32];
    const int n = humans_list(h, 32);
    int i, last = -1;
    for (i = 0; i < n; i++)
        if (h[i].order > last)
            last = h[i].order;
    return last;
}

void auto_balance_late_joiner(int order)
{
    Human h[32];
    const int n = MEM32(GAME_TYPE) == 2u ? humans_list(h, 32) : 0;
    int i;
    for (i = 0; i < n; i++)
        if (h[i].order > order && h[i].local < 0 && h[i].team == 0) {
            move_human(&h[i], 1);       /* (without a slot yet: his entry alone, his first spawn is there) */
            return;
        }
}

int auto_balance_move(int slot, int side)
{
    Human h[32];
    const int n = humans_list(h, 32);
    int i;
    if (slot < 0 || slot > 15)
        return 0;
    for (i = 0; i < n; i++)
        if (h[i].slot == slot) {
            const uint8_t host = MEM8(HOST_FLAG);
            if (h[i].team == side)
                return 1;
            if (MEM32(GAME_TYPE) == 1u)
                MEM8(HOST_FLAG) = 1;    /* the pause's Change Team asks a host by message otherwise (Dumbots has it set) */
            move_human(&h[i], 1);
            if (MEM32(GAME_TYPE) == 1u)
                MEM8(HOST_FLAG) = host;
            s_msg_at = 0;               /* Auto Balance's words are not this mode's */
            return 1;
        }
    if (MEM8(SLOT_KIND + (uint32_t)slot) != 0xFDu)
        return 0;
    if ((int)(MEM32(SLOT_TEAM + 4u * (uint32_t)slot) & 1u) == side)
        return 1;
    return net_bots_change_side(slot, other_class(MEM8(SLOT_CLASS + (uint32_t)slot)));
}

void auto_balance_all_shc(void)
{
    Human h[32];
    int n, i, s, moved = 0;
    for (s = 0; s < 16; s++) {          /* this machine's players, and solo Dumbots' bots (the online plan is all SHC already) */
        const uint8_t kind = MEM8(SLOT_KIND + (uint32_t)s), cls = MEM8(SLOT_CLASS + (uint32_t)s);
        if ((kind > 1u && kind != 0xFDu) || !(MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u))
            continue;
        MEM32(SLOT_TEAM + 4u * (uint32_t)s) = 0;
        if (cls < MEM32(CLASS_COUNT) && MEM32(CLASSES + 0x40u * (uint32_t)cls + 8u) != 0u)
            MEM8(SLOT_CLASS + (uint32_t)s) = (uint8_t)other_class(cls);
        moved++;
    }
    for (s = 0; s < 2; s++) {           /* what this machine keeps of its players: the side, the class of the slot */
        const int slot = (int8_t)MEM8(LOCAL_IDX + (uint32_t)s);
        if (slot < 0 || slot > 15 || MEM8(SLOT_KIND + (uint32_t)slot) != (uint8_t)s)
            continue;
        MEM32(LOCAL_TEAM + 4u * (uint32_t)s) = 0;
        if (MEM8(LOCAL_CLASS + (uint32_t)s) != MEM8(SLOT_CLASS + (uint32_t)slot)) {
            MEM8(LOCAL_CLASS + (uint32_t)s) = MEM8(SLOT_CLASS + (uint32_t)slot);
            MEM8(CLASS_NEW) |= (uint8_t)(1u << s);
        }
    }
    if (MEM32(GAME_TYPE) == 2u) {       /* the joiners: most were moved in the lobby (auto_balance_lobby_frame) */
        n = humans_list(h, 32);
        for (i = 0; i < n; i++)
            if (h[i].local < 0 && h[i].team == 1) {
                move_human(&h[i], 0);
                moved++;
            }
        MEM8(LIST_DUE) = 1;
    }
    fprintf(stderr, "[INFECT] everyone starts as SHC (%d moved over)\n", moved);
    fflush(stderr);
}

static void host_frame(void)
{
    Human h[32];
    int n, i, s, total[2] = { 0, 0 }, bots[2] = { 0, 0 }, big, newest = -1;
    const DWORD now = GetTickCount();
    if (!hosting() || MEM32(SESSION) != 3u || MEM8(ENDING) || gm_ours()) {
        s_uneven_at = 0;
        return;
    }
    n = humans_list(h, 32);
    for (i = 0; i < n; i++)
        total[h[i].team]++;
    for (s = 0; s < 16; s++)
        if (MEM8(SLOT_KIND + (uint32_t)s) == 0xFDu) {
            bots[MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u]++;
            total[MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u]++;
        }
    big = total[0] > total[1] ? 0 : 1;
    if (total[big] - total[!big] < 2) {
        s_uneven_at = 0;
        return;
    }
    if (!s_uneven_at || s_uneven_big != big) {
        s_uneven_at = now ? now : 1u;
        s_uneven_big = big;
        fprintf(stderr, "[BALANCE] uneven: SHC %d (%d bots), Tediz %d (%d bots)\n", total[0], bots[0], total[1], bots[1]);
        fflush(stderr);
    }
    if (now - s_uneven_at < UNEVEN_MS)
        return;
    if (bots[big]) {
        for (s = 15; s >= 0; s--)
            if (MEM8(SLOT_KIND + (uint32_t)s) == 0xFDu && (int)(MEM32(SLOT_TEAM + 4u * (uint32_t)s) & 1u) == big
                && waits(s) && net_bots_flip_side(s, other_class(MEM8(SLOT_CLASS + (uint32_t)s))))
                return;                 /* one a frame, then the count again */
        return;
    }
    for (i = 0; i < n; i++)
        if (h[i].team == big && h[i].slot >= 0 && h[i].slot < 16 && (newest < 0 || h[i].order > h[newest].order))
            newest = i;
    for (i = 0; i < n; i++)
        if (h[i].team == big && h[i].slot >= 0 && h[i].slot < 16 && waits(h[i].slot)
            && (i == newest || now - s_uneven_at > UNEVEN_MS + NEWEST_MS)) {
            move_human(&h[i], 1);
            return;
        }
}

void auto_balance_lobby_frame(void)
{
    Human h[32];
    int n, i, total[2] = { 0, 0 }, big, newest = -1;
    const DWORD now = GetTickCount();
    if (MEM32(SESSION) == 2u)
        own_class_side();
    if (MEM32(GAME_TYPE) == 2u && MEM8(HOST_FLAG) && MEM32(SESSION) == 2u && infection_next()) {
        /* To-do 439: a joiner on the Tediz side goes to the SHC here, so his own machine has time to give him an SHC class
         * before the match. The host's own players: auto_balance_all_shc, at the match's start. */
        auto_balance_apply();
        n = humans_list(h, 32);
        for (i = 0; i < n; i++)
            if (h[i].local < 0 && h[i].team == 1 && now - s_lobby_at > 500u) {
                s_lobby_at = now;
                move_human(&h[i], 0);
                break;
            }
        return;
    }
    if (!hosting() || MEM32(SESSION) != 2u || no_teams_picked()) {
        s_lobby_at = 0;
        return;
    }
    auto_balance_apply();
    n = humans_list(h, 32);
    for (i = 0; i < n; i++)
        total[h[i].team]++;
    big = total[0] > total[1] ? 0 : 1;
    if (n < 2 || total[big] - total[!big] < 2) {
        s_lobby_at = 0;
        return;
    }
    if (!s_lobby_at)
        s_lobby_at = now ? now : 1u;
    if (now - s_lobby_at < LOBBY_MS)
        return;
    for (i = 0; i < n; i++)
        if (h[i].team == big && h[i].local < 0 && (newest < 0 || h[i].order > h[newest].order))
            newest = i;
    s_lobby_at = 0;
    if (newest >= 0)
        move_human(&h[newest], 0);
}

/* ---- every machine: its own player was moved ------------------------------------------------------------------ */

static const char *tr(const char *en)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    const uint32_t lang = MEM32(0x007FA1DCu);   /* 0/1 English, 2 ja, 3 de, 4 fr, 5 es, 6 it */
    return ui_text_in(lang < 7 ? codes[lang] : "", en);
}

void auto_balance_frame(void)
{
    static uint32_t others_was;
    uint32_t others = 2166136261u;      /* the other machines' teams: they change too when a map swaps the sides */
    int j, k;
    const int mc = (int8_t)MEM8(MACHINE_COUNT);
    if (MEM32(GAME_TYPE) != 2u || MEM32(SESSION) != 3u) {
        s_team_was[0] = s_team_was[1] = -1;
        s_msg_at = 0;
        return;
    }
    host_frame();
    for (k = 0; k < mc && k < 15; k++)
        for (j = 0; j < 2; j++)
            others = (others ^ (MEM32(MACHINES + 0xA50u * (uint32_t)k + 4u + 4u * (uint32_t)j) & 1u)) * 16777619u;
    for (j = 0; j < 2; j++) {
        const int t = MEM8(LOCAL_MASK) >> j & 1u ? (int)(MEM32(LOCAL_TEAM + 4u * (uint32_t)j) & 1u) : -1;
        if (!MEM8(HOST_FLAG) && MEM8(EVEN_TEAMS) && t >= 0 && s_team_was[j] >= 0 && t != s_team_was[j]
            && others == others_was && !gm_ours()) {
            fprintf(stderr, "[BALANCE] the host moved this machine's player %d to the %s\n", j, t ? "Tediz" : "SHC");
            fflush(stderr);
            message(t);
        }
        s_team_was[j] = t;
    }
    others_was = others;
    if (s_msg_at && GetTickCount() - s_msg_at < MESSAGE_MS)
        gm_text_line(s_msg_team ? tr(N_("Auto Balance: you are on the Tediz now"))
                                : tr(N_("Auto Balance: you are on the SHC now")), MEM32(VIEWS_M1) ? 52 : 120, 0.9f);
    else
        s_msg_at = 0;
}
