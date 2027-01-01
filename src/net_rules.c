/* The host's rules for its System Link / online game beyond Allow Aim Assist (net_rules.h).
 *
 * To-do 404 (the user 2026-12-08): "if this cheat is active, we need to make sure it does not work in online games
 * by default. We can add a toggle to the server host X Configure menu to 'Allow MP Unlocks' in their game that
 * enables them."; "Both system link and online."; "add 'Allow MP Unlocks' option to host X Configure regardless."
 * The Multiplayer unlocks cheat (to-do 64) forces Potty Mouth, Flame Fire and Purple Streak as earned; in a network
 * game it works only when the host allows it (recomp_manual.c asks net_rules_unlocks_ok). Unlocks a profile really
 * earned are the player's own and always stay.
 *
 * To-do 405 (the user 2026-12-08): "We have a lot of powerful dev features built into the game. Can we ensure they are
 * not usable during normal online play? If the host has a debug game of their own open, add a 'Debug' option to the X
 * configure screen, with a 'None', 'Host' and 'All' option to select who can use them in case its needed in an online
 * game for testing purposes." In a network game --debug reads as off (settings_debug asks net_rules_debug_ok) unless
 * the host's Debug lets this copy: the console and its key binds, the Debug menu, the debug-only F2 choices, noclip /
 * free camera / marks, every cheat by --debug alone, and the test command pipe. Only a host that runs --debug offers
 * the row; it starts at None at each new hosting (never remembered: a forgotten All would stay open).
 *
 * To-do 470 (the user 2026-12-16: "I want the host rules thing fixed, that is a bug"): the host left, and the copy that
 * took the game over went by its own remembered picks for everybody: Aim Assist and the unlocks went off in the middle of
 * a match, or came on in one whose host had not allowed them. Now the old host's Allow Aim Assist, Allow MP Unlocks and
 * Auto Balance stay (net_rules_host_moving / _moved) while that match lasts, its results board included, and no longer:
 * back in the lobby the new host's own choices count, as its X Configure shows them (the user the same day: "nobody who
 * joined their game should adopt the host settings in their x configure menu after the game, it should stay as what that
 * player had it set to locally"); its profile and settings are never touched. Debug starts at None there, as at each new
 * hosting.
 *
 * Both travel in net_xnet's KIND_RULES (the host's settings to every peer every 500 ms, to-do 378) as bits of its flags
 * byte; a joiner uses what it heard, neither until it hears (the user's default for Allow Aim Assist). A modified copy
 * can ignore all of this; what it then claims in a match meets to-do 389's checks. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "net_rules.h"
#include "aim_assist.h"
#include "auto_balance.h"
#include "mp_profiles.h"
#include "settings.h"

#define HOST_FLAG   0x00862C5Cu         /* u8: this copy hosts the session */
#define SESSION     0x00863D08u         /* 0 none, 1 joining, 2 lobby, 3 match, 4 leaving, 5 Create */
#define GAME_TYPE   0x00863D04u         /* 1 local, 2 System Link (our online too), 3 Live */
#define NETWORKED   0x00863D11u         /* u8: a System Link / online game (task_mp_update's test) */

static volatile LONG s_host_unlocks;    /* this copy's own Allow MP Unlocks when it hosts */
static volatile LONG s_host_debug;      /* ... and its Debug (NET_DEBUG_*) */
static volatile LONG s_heard = -1;      /* a joiner: the host's flags byte, -1 not heard */
static int s_host_loaded;               /* game thread: the remembered choice read this hosting */
static volatile LONG s_host_balance;    /* this copy's Auto Balance, for the flags (auto_balance.c has the setting) */
static volatile LONG s_host_votes;      /* to-do 430: the votes this copy allows as host (NET_RULES_VOTE_*) */
static LONG s_own_votes;                /* ... its own ones, as s_own_unlocks */
static int s_moving, s_kept;            /* game thread, to-do 470: inside a handover; the old host's choices in force */
static LONG s_own_unlocks, s_own_debug; /* ... this copy's own ones as they were before it */

int net_rules_networked(void)
{
    uint32_t s;
    if (!g_xbox_mem_offset)
        return 0;                       /* the game's memory is not there yet (settings_debug at start) */
    s = MEM32(SESSION);
    /* the lobby, the match and leaving it (not while still joining: the host's rules arrive with its hello, half a
     * second at most after it, while the joiner is in state 1) */
    return ((s == 2u || s == 3u || s == 4u) && (MEM32(GAME_TYPE) == 2u || MEM32(GAME_TYPE) == 3u))
        || MEM8(NETWORKED) != 0;
}

void net_rules_host_unlocks_set(int on)
{
    const LONG v = on ? 1 : 0;
    if (InterlockedExchange(&s_host_unlocks, v) != v)
        fprintf(stderr, "[RULES] the host's Allow MP Unlocks: %s (to-do 404)\n", v ? "on" : "off");
}

int net_rules_host_unlocks(void)
{
    return (int)s_host_unlocks;
}

void net_rules_host_debug_set(int level)
{
    static const char *const names[] = { "None", "Host", "All" };
    const LONG v = level < NET_DEBUG_NONE ? NET_DEBUG_NONE : level > NET_DEBUG_ALL ? NET_DEBUG_ALL : level;
    if (InterlockedExchange(&s_host_debug, v) != v)
        fprintf(stderr, "[RULES] the host's Debug: %s (to-do 405)\n", names[v]);
}

int net_rules_host_debug(void)
{
    return (int)s_host_debug;
}

uint8_t net_rules_flags(void)
{
    return (uint8_t)((s_host_unlocks ? NET_RULES_UNLOCKS : 0u) | ((uint32_t)s_host_debug << NET_RULES_DEBUG_SH)
                     | (s_host_balance ? NET_RULES_BALANCE : 0u) | (uint32_t)s_host_votes);
}

/* Configure Game's three vote rows (settings.ini vote_map, vote_skip, vote_kick: off for a new server, the user
 * 2026-12-25). */
static LONG votes_chosen(void)
{
    const char *m = settings_get("vote_map"), *s = settings_get("vote_skip"), *k = settings_get("vote_kick");
    return (LONG)((m && *m == '1' ? NET_RULES_VOTE_MAP : 0u) | (s && *s == '1' ? NET_RULES_VOTE_SKIP : 0u)
                  | (k && *k == '1' ? NET_RULES_VOTE_KICK : 0u));
}

int net_rules_votes(void)
{
    if (!net_rules_networked())
        return 0;
    if (MEM8(HOST_FLAG))
        return (int)s_host_votes;
    return s_heard >= 0 ? (int)(s_heard & (LONG)NET_RULES_VOTES) : 0;
}

void net_rules_heard(uint8_t flags)
{
    const LONG v = flags & (NET_RULES_UNLOCKS | (3u << NET_RULES_DEBUG_SH) | NET_RULES_BALANCE | NET_RULES_VOTES);
    LONG was;
    /* Out of every session (session 0): not ours to use. The host keeps sending to a player who left its game (its
     * hello stays), so a joiner back at its menus heard and forgot them twice a second (rules404, 2026-12-08); as
     * aim_assist_rules_heard. */
    if (!MEM32(SESSION))
        return;
    was = InterlockedExchange(&s_heard, v);
    if (was != v) {
        static const char *const names[] = { "None", "Host", "All", "?" };
        fprintf(stderr, "[RULES] the host's rules heard: Allow MP Unlocks %s, Debug %s, Auto Balance %s\n",
                (v & NET_RULES_UNLOCKS) ? "on" : "off", names[(v >> NET_RULES_DEBUG_SH) & 3],
                (v & NET_RULES_BALANCE) ? "on" : "off");
    }
}

/* The host's Debug before anyone changes it: None; RECOMP_NET_DEBUG=host|all for test copies (the kits drive their
 * games through the console's pipe, so a test host opens it to every copy: a host's own choice, as the row's). */
static int debug_default(void)
{
    const char *e = getenv("RECOMP_NET_DEBUG");
    if (e && !_stricmp(e, "all"))
        return NET_DEBUG_ALL;
    if (e && !_stricmp(e, "host"))
        return NET_DEBUG_HOST;
    return NET_DEBUG_NONE;
}

int net_rules_host_unlocks_remembered(void)
{
    const char *folder = aim_assist_profile_folder(0);
    const int v = folder && folder[0] ? mp_profiles_unlocks_host_read(folder) : MP_UNLOCKS_HOST_DEFAULT;
    if (s_kept)
        return (int)s_host_unlocks;     /* a match taken over: the old host's choice */
    fprintf(stderr, "[RULES] Allow MP Unlocks as host: %s (player 1's profile %s)\n", v ? "on" : "off",
            folder && folder[0] ? folder : "(none: the default)");
    net_rules_host_unlocks_set(v);
    return v;
}

void net_rules_host_moving(int in_match)
{
    const LONG v = s_heard;
    s_moving = 0;                       /* (also called when another player leaves: nothing to keep then) */
    if (!in_match || !net_rules_networked() || MEM8(HOST_FLAG) || v < 0)
        return;
    /* before the call: the new host's rules go out from inside it on */
    s_moving = 1;
    s_own_unlocks = s_host_unlocks;
    s_own_debug = s_host_debug;
    s_own_votes = s_host_votes;
    InterlockedExchange(&s_host_votes, v & (LONG)NET_RULES_VOTES);      /* to-do 430: the old host's, for this match */
    net_rules_host_unlocks_set((v & NET_RULES_UNLOCKS) != 0);
    net_rules_host_debug_set(debug_default());
    auto_balance_keep((v & NET_RULES_BALANCE) != 0);
    InterlockedExchange(&s_host_balance, auto_balance_chosen());
    aim_assist_host_keep(1);
}

void net_rules_host_moved(void)
{
    if (!s_moving)
        return;
    s_moving = 0;
    if (!MEM8(HOST_FLAG)) {             /* the host stays, or another copy took the game over: its rules come */
        net_rules_host_unlocks_set((int)s_own_unlocks);
        net_rules_host_debug_set((int)s_own_debug);
        InterlockedExchange(&s_host_votes, s_own_votes);
        auto_balance_keep(-1);
        aim_assist_host_keep(0);
        return;
    }
    s_kept = s_host_loaded = 1;
    fprintf(stderr, "[RULES] this copy hosts now: the old host's choices stay for this match (Allow Aim Assist %s, "
            "Allow MP Unlocks %s, Auto Balance %s; to-do 470)\n", aim_assist_host_allows() ? "on" : "off",
            s_host_unlocks ? "on" : "off", auto_balance_chosen() ? "on" : "off");
}

void net_rules_session_frame(int hosting, int in_session, int in_match)
{
    static int inited;
    if (!inited) {
        inited = 1;
        net_rules_host_debug_set(debug_default());
    }
    if (s_kept && !in_match) {          /* the match taken over is done: this copy's own choices again */
        s_kept = s_host_loaded = 0;
        auto_balance_keep(-1);
        aim_assist_host_keep(0);
        fprintf(stderr, "[RULES] the match taken over is done: this copy's own choices as host again\n");
    }
    InterlockedExchange(&s_host_balance, auto_balance_chosen());
    if (!s_kept)
        InterlockedExchange(&s_host_votes, votes_chosen());
    if (hosting && !s_host_loaded) {
        s_host_loaded = 1;
        net_rules_host_unlocks_remembered();
    } else if (!hosting && s_host_loaded) {
        /* hosting over: Debug back to None (the row may set it before the next game starts: Configure comes first) */
        s_host_loaded = 0;
        net_rules_host_debug_set(debug_default());
    }
    if (!in_session && s_heard >= 0) {
        InterlockedExchange(&s_heard, -1);
        fprintf(stderr, "[RULES] out of the session: the host's rules forgotten\n");
    }
}

/* The row's change (online_menus.c, game thread): kept in player 1's profile. */
void net_rules_host_unlocks_choose(int on)
{
    const char *folder = aim_assist_profile_folder(0);
    char err[200];
    net_rules_host_unlocks_set(on);
    if (folder && folder[0] && mp_profiles_unlocks_host_write(folder, on, err, (int)sizeof err))
        fprintf(stderr, "[RULES] %s\n", err);
}

int net_rules_unlocks_ok(void)
{
    if (!net_rules_networked())
        return 1;
    if (MEM8(HOST_FLAG))
        return s_host_unlocks != 0;
    return s_heard >= 0 && (s_heard & NET_RULES_UNLOCKS) != 0;
}

int net_rules_cheats_ok(void)
{
    return !MEM8(0x007819D5u) || settings_debug();
}

int net_rules_debug_ok(void)
{
    if (!net_rules_networked())
        return 1;
    if (MEM8(HOST_FLAG))
        return s_host_debug != NET_DEBUG_NONE;
    return s_heard >= 0 && ((s_heard >> NET_RULES_DEBUG_SH) & 3) == NET_DEBUG_ALL;
}
