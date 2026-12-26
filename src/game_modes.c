/* Game modes of our own for multiplayer matches (game_modes.h).
 *
 * Free for All (to-do 427, docs/game-modes.md; the user 2026-12-12): "No teams, everyone vs everyone to hit a score
 * limit/get the most kills before time is up. Players go through the normal team/class select process when joining
 * the server, but team player balance does not matter (everyone can be tediz/SHC and game should still work) and
 * everyone can attack anyone for points." Spawns: "randomly placed spawn points, distant enough from other players to
 * prevent instant killing"; no respawn-point pick ("Yes, for both game modes"). The automatic turrets "should be
 * disabled completely ... and not kill any players regardless of selected team". "Suicide/fall cost a kill."
 * The user's answers of 2026-12-13: "Disable med gun in free for all", "remove specialist ordnance from free for all
 * too", the end shows the winner's player model with their name overhead, with lives on and the time limit reached
 * "player with most kills+lives wins", a tie for the lead is played off by the tied players alone ("Unspawn any
 * players under top players and have top players face off for winning spot, last man standing"), new spawn spots on
 * every multiplayer map (16, spread out).
 *
 * The game has no mode without teams (every match is SHC vs Tediz) and no single "same team?" test: about 130 places
 * read a character's team ([char+0x238] -> a private 8-byte record, +0 = 0 SHC, 1 Tediz, 2 neutral) themselves. So
 * Free for All is a set of narrow wrappers (recomp_manual.c), each in force only while gm_ffa(): a same-side player
 * looks like the other side's for the length of one call, or a result is changed after it (the research of
 * 2026-12-12 / 13: _work\ffa_research\*.md, conker-notes "Free for All"). Players already hurt their own side (the
 * original punishes team kills instead of blocking them), so damage needs nothing.
 *
 * Where the mode comes from: the host's (or a solo game's) own pick (gm_choose: the Gamemode row, the console's
 * `gamemode`, RECOMP_GAME_MODE=ffa), sent to joiners in net_xnet's KIND_RULES after the flags byte (gm_rules_fill /
 * gm_rules_heard), with the match's state after it (gm_rules_fill_ext / gm_rules_heard_ext: the tie showdown and its
 * players, the winner, where each player respawns next); the game's own Team Deathmatch byte stays 1 under it (its
 * rules: the map's tasks off). */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "game_modes.h"
#include "open_fields.h"
#include "winner_screen.h"
#include "net_rules.h"
#include "name_filter.h"
#include "mp_options_menu.h"            /* mpo_set: the pick kept in settings.ini */
#include "ui_text.h"
#include "debug_tools.h"                /* conker_Teleport (ffaspots go) */

#define MP_FLAG      0x007819D5u        /* u8: a multiplayer match */
#define SESSION      0x00863D08u        /* 3 = in a match */
#define HOST_FLAG    0x00862C5Cu        /* u8: this copy hosts the session */
#define NET_ON       0x00863D11u        /* u8: a network game */
#define MATCH_ON     0x006BCFEEu        /* u8: the round-end check may run */
#define GAME_TYPE    0x00863D04u        /* 1 = Dumbots */
#define CHARS        0x0084A5F8u        /* characters, 0x6D0 each, players first */
#define CHAR_SIZE    0x6D0u
#define NPLAYERS     0x006BCFEBu        /* s8: players in the match (humans and bots) */
#define VIEWS_M1     0x0084A144u        /* views - 1 */
#define LOCAL_IDX    0x00862CCBu        /* s8 x2: each local player's character */
#define TWO_LOCAL    0x00864EBDu        /* u8: a second local player */
#define SLOT_KIND    0x00849894u        /* u8 per slot: 0 / 1 local, F6 remote, FD bot */
#define OUT_IN       0x007FCB48u        /* bit i: player i is out of the match */
#define ENDING       0x00776541u        /* u8: the match is decided */
#define END_FLAG2    0x0084981Fu        /* u8: set with it (the host's EndG goes out) */
#define WINNER       0x00776BD8u        /* u8: 0 SHC, 1 Tediz, 2 draw */
#define END_GUARD    0x00876758u        /* bit 0: the end cutscene record set up (0x00265DE0) */
#define END_CUT_A    0x00876740u
#define END_CUT_B    0x00876748u
#define END_TASK     0x0084B330u        /* -> the bots / task object: +0x18 the end countdown (1 .. 4 ticks) */
#define LIVES_ON     0x00862C8Bu        /* u8: Number of Lives on */
#define LIVES        0x008761F8u        /* s8 per player, 0x24 apart (stat 3) */
#define UNLIMITED    0x00849818u        /* bit 0: lives not counted (stat 3 set reads 6) */
#define KILLS        0x00776280u        /* the match block: s16 kills at +0, 0x2C per player */
#define CLOCK        0x00849C30u        /* f32: the match's seconds */
#define TIME_LIMIT   0x00862C95u        /* u8: minutes (below 1 the game uses 20) */
#define SPAWNS       0x0084A220u        /* -> the spawn points, 0x18 each */
#define NSPAWNS      0x007FAAACu        /* their count */
#define ROUTES       0x0084B0E0u        /* -> the bots' route nodes, 0x38 each (f32 x y z, +0xC radius, +0x12 links,
                                           +0x33 kind: 0 plain ground) */
#define NROUTES      0x0084B0E4u        /* s16: their count */
#define LEVEL_NOW    0x007FA1F8u
#define RESPAWN_FLAG 0x007FCB47u        /* u8: 1 while a player respawns (0 at the match's start) */
#define DUMBOTS      0x00862998u        /* u8: a Dumbots game */
#define TASK_AWARE   0x00862990u        /* u8: Dumbots' Task Aware (0 = a team deathmatch) */
#define TDM_BYTE     0x00862C9Cu        /* u8: the settings' Team Deathmatch (the Gamemode row: 1 = a deathmatch) */
#define ORDNANCE     0x00862C9Bu        /* u8: Weapons Terminals (Specialist Ordnance) */
#define NO_VEHICLES  0x00862C8Cu        /* u8: No Vehicles (the vehicle terminals left out) */
#define UPGRADES     0x00862C97u        /* u8: Upgrades (0: the map's MP_UPGRADE orbs left out) */
#define STATS_NOW    0x00862CBCu        /* u8: 20 = this machine's Stats go out next frame */
#define GAME_LANG    0x007FA1DCu        /* 0/1 English, 2 ja, 3 de, 4 fr, 5 es, 6 it */
#define TEXT_SCALE   0x00648D40u        /* the respawn countdown's text scale */
#define CAMS         0x008470DCu        /* camera records, 0x770 each */
#define CAM_SIZE     0x770u
#define BOARD_TEXTS  0x00849800u        /* -> the text table: +0xBCC / +0xBD0 the boards' two headers */

#define SPAWN_FAR    2500.0f            /* a spawn this far from every living player is "far" (research: groups are
                                           1500+ apart, the defender guns reach 1500, maps ~6000 x 7900 at least) */
#define SPAWN_REUSE_MS 3000u            /* a point handed out this recently is left for others (two deaths at once) */
#define NSPOTS       16                 /* new spots of our own a map (the user: one per player at the start) */
#define MAX_CANDS    (NSPOTS + 112)
#define HOLD_MS      6000u              /* the winner shown before the end's movie */
#define SHOWDOWN_MAX_MS 180000u         /* a tie showdown nobody wins in 3 minutes ends as a draw */
#define PLAN_MS      500u
#define PLAN_FRESH_MS 2500u
#define LATE_S       15.0f              /* a player still without a character here this long into the match joins it late */
#define SPAWN_YAW_90 90.0f              /* the game turns a spawn's yaw byte into the heading (+0x114, degrees)
                                           byte * 360 / 256 + 90 (char_place_at_spawn_point 0x002B7380, also
                                           0x002CE3B0): the first build left the 90 out, every spot faced 90 off */

static int s_mode = -1;                 /* this copy's pick (GM_*), -1 not read yet */
static int s_kill_limit = 20;           /* Free for All's Kill Limit (0 = Off), the user's default */
static int s_gg_reverse;                /* Gun Game's Weapon Order: 0 Normal, 1 Reverse */
static int s_gg_abilities = 1;          /* Gun Game's Abilities (the Med Gun and the Hacker): 1 On */
static volatile LONG s_heard_mode = -1; /* a joiner: the host's mode, -1 not heard */
static volatile LONG s_heard_limit;
static volatile LONG s_heard_gg = 2;    /* a joiner: the host's Gun Game settings (bit 0 Reverse, bit 1 Abilities) */
static int s_said_mode = -1;
/* To-do 467 (find 1): the host left and this copy took its game over (gm_host_moving / gm_host_moved): the mode, the
 * Kill Limit and Gun Game's settings it heard from that host stay while that match lasts, its results board included
 * (until the session ended before to-do 470: the next match in that lobby is the new host's own). Before, the new host went by
 * its own pick and told the others: a Gun Game match went on as Team Deathmatch for everybody. */
static int s_kept;                      /* 1 = the three below are in force, not this copy's own pick */
static int s_kept_mode, s_kept_limit, s_kept_gg;

const char *gm_mode_name(int mode)
{
    return mode == GM_GG ? "Gun Game" : mode == GM_FFA ? "Free for All" : mode == GM_TDM ? "Team Deathmatch" : "Map";
}

static int ptr_ok(uint32_t p)
{
    return p >= 0x00010000u && p < 0x84000000u;
}

static uint32_t char_of(int i)
{
    uint32_t chars = MEM32(CHARS);
    return ptr_ok(chars) && i >= 0 && i < 16 ? chars + CHAR_SIZE * (uint32_t)i : 0;
}

static int index_of(uint32_t c)
{
    uint32_t chars = MEM32(CHARS);
    if (!ptr_ok(chars) || c < chars || (c - chars) % CHAR_SIZE)
        return -1;
    return (int)((c - chars) / CHAR_SIZE);
}

static uint32_t ctl_of(uint32_t c)
{
    uint32_t ctl = c ? MEM32(c + 0x568u) : 0;
    return ptr_ok(ctl) ? ctl : 0;
}

static int is_player(uint32_t c)
{
    return c && ptr_ok(c) && MEM32(c + 0x64u) == 1u;
}

/* A character's team record and value (0 SHC, 1 Tediz, 2 neutral; -1 none). */
static uint32_t team_rec(uint32_t c)
{
    uint32_t t = c && ptr_ok(c) ? MEM32(c + 0x238u) : 0;
    return ptr_ok(t) ? t : 0;
}

static int team_of(uint32_t c)
{
    uint32_t t = team_rec(c);
    return t ? (int)MEM32(t) : -1;
}

static int nplayers(void)
{
    int n = (int8_t)MEM8(NPLAYERS);
    return n < 0 ? 0 : n > 16 ? 16 : n;
}

/* A slot holding a player (the round-end check's own test: the controller is there). */
static int present(int p)
{
    return p < nplayers() && ctl_of(char_of(p)) != 0;
}

static int16_t kills_of(int p)
{
    return (int16_t)MEM16(KILLS + 0x2Cu * (uint32_t)p);
}

static int lives_of(int p)
{
    return (int8_t)MEM8(LIVES + 0x24u * (uint32_t)p);
}

static void read_env(void)
{
    const char *e;
    if (s_mode >= 0)
        return;
    s_mode = GM_TDM;
    e = getenv("RECOMP_GAME_MODE");
    if (e && (!_stricmp(e, "ffa") || !strcmp(e, "2")))
        s_mode = GM_FFA;
    else if (e && (!_stricmp(e, "gg") || !strcmp(e, "3")))
        s_mode = GM_GG;
    else if (e && (!_stricmp(e, "map") || !strcmp(e, "0")))
        s_mode = GM_MAP;
    e = getenv("RECOMP_KILL_LIMIT");
    if (e && *e) {
        int n = atoi(e);
        s_kill_limit = n < 0 ? 0 : n > 50 ? 50 : n;
    }
    e = getenv("RECOMP_GG_ORDER");
    if (e && *e)
        s_gg_reverse = !_stricmp(e, "reverse") || !strcmp(e, "1");
    e = getenv("RECOMP_GG_ABILITIES");
    if (e && *e)
        s_gg_abilities = !(*e == '0' || !_stricmp(e, "off"));
    if (s_mode == GM_FFA)
        fprintf(stderr, "[FFA] Free for All for the matches this copy hosts or plays alone (Kill Limit %d; "
                "settings.ini game_mode / RECOMP_GAME_MODE)\n", s_kill_limit);
    else if (s_mode == GM_GG)
        fprintf(stderr, "[GG] Gun Game for the matches this copy hosts or plays alone (Weapon Order %s, Abilities "
                "%s; settings.ini game_mode / gg_order / gg_abilities)\n", s_gg_reverse ? "Reverse" : "Normal",
                s_gg_abilities ? "On" : "Off");
}

/* The pick, kept in settings.ini (game_mode, kill_limit; read back at the next start as RECOMP_GAME_MODE /
 * RECOMP_KILL_LIMIT): saved by the overlay thread (mpo_set queues it from any thread). */
void gm_choose(int mode, int kill_limit)
{
    char n[8];
    read_env();
    if (mode >= GM_MAP && mode <= GM_GG && mode != gm_chosen()) {
        s_mode = s_kept_mode = mode;    /* (s_kept_*: read only while a host's settings are kept) */
        fprintf(stderr, "[FFA] this copy's game mode: %s\n", gm_mode_name(mode));
        mpo_set("game_mode", mode == GM_GG ? "gg" : mode == GM_FFA ? "ffa" : mode == GM_TDM ? "tdm" : "map");
    }
    if (kill_limit >= 0 && kill_limit <= 50 && kill_limit != gm_kill_limit_chosen()) {
        s_kill_limit = s_kept_limit = kill_limit;
        fprintf(stderr, "[FFA] this copy's Kill Limit: %d%s\n", kill_limit, kill_limit ? "" : " (Off)");
        snprintf(n, sizeof n, "%d", kill_limit);
        mpo_set("kill_limit", n);
    }
}

/* The console's spawns (to-do 474) loads its maps as an empty Free for All match, whatever the pick: never saved. */
static int s_tour_mode, s_tour_task, s_tour_dumbots;

int gm_tour_mode(int on)
{
    if (on == 1 && !s_tour_mode) {
        s_tour_mode = 1;
        s_tour_task = MEM8(TASK_AWARE);
        s_tour_dumbots = MEM8(DUMBOTS);
        fprintf(stderr, "[FFA] spawns: its matches are Free for All\n");
    } else if (on == 0 && s_tour_mode) {
        s_tour_mode = 0;
        MEM8(TASK_AWARE) = (uint8_t)s_tour_task;
        MEM8(DUMBOTS) = (uint8_t)s_tour_dumbots;
        fprintf(stderr, "[FFA] spawns: this copy's own game mode again\n");
    }
    if (on == 1) {
        MEM8(TASK_AWARE) = 0;           /* the deathmatch rules Free for All builds on (ours_now) */
        MEM8(DUMBOTS) = 1;              /* 0 until the Dumbots page was open once */
    }
    return s_tour_mode;
}

int gm_chosen(void)
{
    read_env();
    return s_tour_mode ? GM_FFA : s_kept ? s_kept_mode : s_mode;
}

int gm_kill_limit_chosen(void)
{
    read_env();
    return s_tour_mode ? 0 : s_kept ? s_kept_limit : s_kill_limit;
}

void gm_gg_choose(int reverse, int abilities)
{
    read_env();
    if ((reverse == 0 || reverse == 1) && reverse != gm_gg_reverse_chosen()) {
        s_gg_reverse = reverse;
        s_kept_gg = (s_kept_gg & 2) | reverse;
        fprintf(stderr, "[GG] this copy's Weapon Order: %s\n", reverse ? "Reverse" : "Normal");
        mpo_set("gg_order", reverse ? "reverse" : "normal");
    }
    if ((abilities == 0 || abilities == 1) && abilities != gm_gg_abilities_chosen()) {
        s_gg_abilities = abilities;
        s_kept_gg = (s_kept_gg & 1) | abilities << 1;
        fprintf(stderr, "[GG] this copy's Abilities: %s\n", abilities ? "On" : "Off");
        mpo_set("gg_abilities", abilities ? "1" : "0");
    }
}

int gm_gg_reverse_chosen(void)
{
    read_env();
    return s_kept ? s_kept_gg & 1 : s_gg_reverse;
}

int gm_gg_abilities_chosen(void)
{
    read_env();
    return s_kept ? s_kept_gg >> 1 & 1 : s_gg_abilities;
}

/* A joiner of a network game: its rules are the host's. */
static int joiner(void)
{
    return net_rules_networked() && !MEM8(HOST_FLAG);
}

static int kill_limit_now(void)
{
    return joiner() ? (int)s_heard_limit : gm_kill_limit_chosen();
}

/* The game's deathmatch rules are in force (the map's tasks off): Free for All builds on them. */
static int deathmatch_rules(void)
{
    return MEM8(DUMBOTS) ? MEM8(TASK_AWARE) == 0u : MEM8(TDM_BYTE) == 1u;
}

/* This copy hosts or plays alone: its pick is a mode of ours and in force. The rest of a match taken over keeps the
 * old host's mode, which was in force there (the new host's own Dumbots bytes say nothing about it). */
static int ours_now(void)
{
    const int m = gm_chosen();
    return (m == GM_FFA || m == GM_GG) && (s_kept || deathmatch_rules());
}

/* To-do 467 (find 1): net_host_migrate's wrapper (recomp_manual.c), before and after it, on every copy. Kept before
 * the call: the new host tells the others its mode from inside it on. */
static int s_moving;

void gm_host_moving(int in_match)
{
    s_moving = 0;                       /* (also called when another player leaves: nothing to keep then) */
    if (s_kept || !in_match || !joiner() || s_heard_mode < 0)
        return;
    s_kept_mode = (int)s_heard_mode;
    s_kept_limit = (int)s_heard_limit;
    s_kept_gg = (int)(s_heard_gg & 3);
    s_kept = s_moving = 1;
}

void gm_host_moved(void)
{
    if (!s_moving)
        return;
    s_moving = 0;
    if (!MEM8(HOST_FLAG)) {             /* another copy took it over: its rules come */
        s_kept = 0;
        return;
    }
    fprintf(stderr, "[FFA] this copy hosts now: the old host's game mode stays for this match (%s, Kill Limit "
            "%d, Weapon Order %s, Abilities %s)\n", gm_mode_name(s_kept_mode), s_kept_limit,
            s_kept_gg & 1 ? "Reverse" : "Normal", s_kept_gg & 2 ? "On" : "Off");
}

/* The multiplayer menus' frame (online_menus.c): the match taken over is done, this copy's own pick counts again. */
void gm_session_frame(int in_match)
{
    if (in_match || !s_kept)
        return;
    s_kept = 0;
    fprintf(stderr, "[FFA] the match taken over is done: this copy's own game mode again (%s)\n",
            gm_mode_name(gm_chosen()));
}

/* The no-teams mode in force in this match (GM_FFA / GM_GG), else 0. */
static int mode_now(void)
{
    int m;
    if (!g_xbox_mem_offset || !MEM8(MP_FLAG))
        return 0;
    if (joiner())
        m = (int)s_heard_mode;
    else
        m = ours_now() ? gm_chosen() : 0;
    m = m == GM_FFA || m == GM_GG ? m : 0;
    if (m != s_said_mode && MEM32(SESSION) == 3u) {
        s_said_mode = m;
        fprintf(stderr, "[FFA] %s in this match (%s)\n", m ? gm_mode_name(m) : "no mode of ours",
                joiner() ? "the host's rules" : MEM8(HOST_FLAG) ? "this copy hosts" : "a local game");
    }
    return m;
}

int gm_ffa(void)
{
    return mode_now() == GM_FFA;
}

int gm_gg(void)
{
    return mode_now() == GM_GG;
}

int gm_no_teams(void)
{
    return mode_now() != 0;
}

/* Gun Game is what the next (or this) match will be, also in the menus and while a match loads: `tdm` = the settings'
 * Team Deathmatch byte to go by (a map's own in the host's map list), -1 the session's. */
int gm_gg_next(int tdm)
{
    if (!g_xbox_mem_offset)
        return 0;
    if (joiner())
        return s_heard_mode == GM_GG;
    return gm_chosen() == GM_GG && (tdm >= 0 && !MEM8(DUMBOTS) ? tdm == 1 : deathmatch_rules());
}

static int gg_reverse_now(void)
{
    return joiner() ? (int)(s_heard_gg & 1) : gm_gg_reverse_chosen();
}

static int gg_abilities_now(void)
{
    return joiner() ? (int)(s_heard_gg >> 1 & 1) : gm_gg_abilities_chosen();
}

void gm_rules_fill(uint8_t *mode, uint8_t *kill_limit)
{
    /* what is in force here, so a joiner never plays a mode of ours where the host doesn't */
    *mode = (uint8_t)(ours_now() ? gm_chosen() : MEM8(TDM_BYTE) ? GM_TDM : GM_MAP);
    *kill_limit = (uint8_t)gm_kill_limit_chosen();
}

void gm_rules_heard(uint8_t mode, uint8_t kill_limit)
{
    LONG m = mode <= GM_GG ? mode : GM_TDM;
    if (!MEM32(SESSION))
        return;                         /* out of every session: not ours to use (as net_rules_heard) */
    InterlockedExchange(&s_heard_limit, kill_limit <= 50 ? kill_limit : 0);
    if (InterlockedExchange(&s_heard_mode, m) != m)
        fprintf(stderr, "[FFA] the host's game mode heard: %s (Kill Limit %u)\n", gm_mode_name((int)m), kill_limit);
}

/* ---- calling the game ------------------------------------------------------------------------- */

extern void sub_00240F70(void);         /* the owner of a hit (eax -> its character or 0) */
extern void sub_00242A80(void);         /* mp_kill_event (cdecl killer, event, victim, kind, x) */
extern void sub_00265DE0(void);         /* the end cutscene record's set-up (eax = 0x008761E8) */
extern void sub_002CC0A0(void);         /* char_die (eax = the character, [esp+4] = the kind; caller pops) */
extern void sub_00289590(void);         /* net_player_id_from_char (eax char; [esi] u16 id, [edi] u32 j; eax 1) */
extern void sub_00289500(void);         /* net_char_from_player_id (ax id, esi j; eax = the character or 0) */
extern void sub_0022D760(void);         /* a board row pushed (eax = the list, ecx = the row) */
extern void sub_001F2B30(void);         /* text scale (xmm0) */
extern void sub_001F25F0(void);         /* the font printf (cl flags; x, y, format) */
extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */
extern void (*recomp_lookup(uint32_t xbox_va))(void);
int conker_wall_ray(uint32_t cam, const float from[3], float to[3]);

typedef struct { uint32_t a, b, c, d, si, di, bp, sp; } Regs;

static void regs_save(Regs *r)
{
    r->a = g_eax; r->b = g_ebx; r->c = g_ecx; r->d = g_edx;
    r->si = g_esi; r->di = g_edi; r->bp = g_ebp; r->sp = g_esp;
}

static void regs_load(const Regs *r)
{
    g_eax = r->a; g_ebx = r->b; g_ecx = r->c; g_edx = r->d;
    g_esi = r->si; g_edi = r->di; g_ebp = r->bp; g_esp = r->sp;
}

static uint32_t hit_owner(uint32_t obj)
{
    Regs r;
    uint32_t out;
    if (!obj || !ptr_ok(obj))
        return 0;
    regs_save(&r);
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* the return address its ret pops */
    g_eax = obj;
    sub_00240F70();
    out = g_eax;
    regs_load(&r);
    return out;
}

static void kill_event(int killer, int event, int victim, int kind)
{
    Regs r;
    regs_save(&r);
    g_esp -= 4; MEM32(g_esp) = 0;                       /* x */
    g_esp -= 4; MEM32(g_esp) = (uint32_t)kind;
    g_esp -= 4; MEM32(g_esp) = (uint32_t)victim;
    g_esp -= 4; MEM32(g_esp) = (uint32_t)event;
    g_esp -= 4; MEM32(g_esp) = (uint32_t)killer;
    g_esp -= 4; MEM32(g_esp) = 0;                       /* the return address */
    sub_00242A80();
    regs_load(&r);                                      /* cdecl: the caller pops the arguments */
}

/* A player's network key (the game's id lookups: the machine's user id and its local player j), 0 = none. */
static int key_of(int slot, uint16_t *id, uint8_t *j)
{
    Regs r;
    uint32_t c = char_of(slot), scratch;
    int ok;
    if (!c || !ctl_of(c))
        return 0;
    regs_save(&r);
    scratch = (g_esp - 0x40u) & ~0xFu;
    MEM32(scratch) = 0;
    MEM32(scratch + 4u) = 0;
    g_esp = scratch;
    g_esi = scratch;
    g_edi = scratch + 4u;
    g_eax = c;
    g_esp -= 4;
    MEM32(g_esp) = 0x0027EB2Fu;         /* as msg_plrtick_fill's call: net_bots then gives a host bot its id */
    sub_00289590();
    ok = (g_eax & 0xFFu) != 0;
    *id = MEM16(scratch);
    *j = (uint8_t)MEM32(scratch + 4u);
    regs_load(&r);
    return ok;
}

static int slot_of_key(uint16_t id, uint8_t j)
{
    Regs r;
    uint32_t c;
    regs_save(&r);
    g_eax = id;
    g_esi = j;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_00289500();
    c = g_eax;
    regs_load(&r);
    return index_of(c);
}

static uint32_t guest_alloc(uint32_t size)
{
    Regs r;
    uint32_t p;
    regs_save(&r);
    g_esp -= 4;
    MEM32(g_esp) = size;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_0024EDF0();
    p = ptr_ok(g_eax) ? g_eax : 0;
    regs_load(&r);
    if (p)
        memset((void *)XBOX_PTR(p), 0, size);
    return p;
}

/* Our guest block: wide strings the game draws (the boards' header, the winner's name lines). */
#define WSTR_UNITS 80u
enum { WS_HEADER, WS_NAME0, WS_NAME1, WS_CC_MSG, WS_CC_TITLE, WS_CC_YES, WS_CC_NO, WS_LINE, WS_COUNT };
static uint32_t s_wblock;

static uint32_t wstr(int which)
{
    if (!s_wblock)
        s_wblock = guest_alloc(WSTR_UNITS * 2u * WS_COUNT);
    return s_wblock ? s_wblock + WSTR_UNITS * 2u * (uint32_t)which : 0;
}

/* UTF-8 into our wide string (the font printf takes '%' and '#': left out). */
static uint32_t wstr_set(int which, const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    uint32_t dst = wstr(which), n = 0;
    if (!dst)
        return 0;
    while (*p && n + 1u < WSTR_UNITS) {
        unsigned c = *p++, more = 0;
        if (c >= 0xF0) { c &= 0x07; more = 3; }
        else if (c >= 0xE0) { c &= 0x0F; more = 2; }
        else if (c >= 0xC0) { c &= 0x1F; more = 1; }
        for (; more && (*p & 0xC0) == 0x80; more--)
            c = (c << 6) | (*p++ & 0x3Fu);
        if (c == '%' || c == '#')
            continue;
        MEM16(dst + 2u * n++) = (uint16_t)(c > 0xFFFF ? '?' : c);
    }
    MEM16(dst + 2u * n) = 0;
    return dst;
}

static const char *tr(const char *en)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    uint32_t lang = MEM32(GAME_LANG);
    return ui_text_in(lang < 7 ? codes[lang] : "", en);
}

/* ---- a team made the other side's for one call ------------------------------------------------ */

#define MAX_SWAPS 64                     /* calls within calls: up to 15 players each */
static struct { uint32_t rec, val; } s_swap[MAX_SWAPS];
static int s_nswap;

static void swap_put(uint32_t rec, uint32_t val)
{
    if (s_nswap >= MAX_SWAPS)
        return;
    s_swap[s_nswap].rec = rec;
    s_swap[s_nswap].val = MEM32(rec);
    s_nswap++;
    MEM32(rec) = val;
}

/* Back to the mark (the token a *_begin returned). */
static void swap_back(uint32_t mark)
{
    while (s_nswap > (int)mark) {
        s_nswap--;
        MEM32(s_swap[s_nswap].rec) = s_swap[s_nswap].val;
    }
}

/* Player `cand` on the same side (0 / 1) as `other` and not `other`: its team reads as other's opposite. */
uint32_t gm_swap_begin(uint32_t cand, uint32_t other)
{
    uint32_t mark = (uint32_t)s_nswap, rc;
    int tc, to;
    if (!gm_no_teams() || cand == other || !is_player(cand))
        return mark;
    rc = team_rec(cand);
    tc = team_of(cand);
    to = team_of(other);
    if (rc && tc == to && (tc == 0 || tc == 1))
        swap_put(rc, (uint32_t)(to ^ 1));
    return mark;
}

void gm_swap_end(uint32_t token)
{
    swap_back(token);
}

/* ---- kills ---------------------------------------------------------------------------------- */

static int s_cutting;                   /* the showdown puts players out (no kill off for it) */
static int s_showdown;                  /* the time limit ended with a tie for the lead: the tied play it off */
static uint32_t s_tied;                 /* the tied players (slots on this machine) */
static uint32_t s_sd_done;              /* this machine's players already given their showdown lives */
static DWORD s_sd_at;
static uint32_t s_kb_victim, s_kb_killer, s_kb_alive, s_kb_pic;   /* the kill bookkeeping's call (Gun Game) */
static uint8_t s_kb_killer_was;         /* the victim's ctl +0x3A4 before the call */
static uint32_t s_kb_hitter;            /* the object that hit (a character, a projectile, the game's scratch one) */
static void gg_kill_after(void);

/* mp_kill_bookkeeping (eax = the hitter, [esp+4] = the victim): a kill of a same-side player is scored as an
 * ordinary kill (the game's own event by weapon, its kill list line and unlock counting), never a team kill. Runs on
 * the victim's machine. A suicide (the same player) and a class change stay the game's. */
uint32_t gm_kill_begin(uint32_t hitter, uint32_t victim)
{
    uint32_t mark = (uint32_t)s_nswap, k, v, rv;
    int tk, tv;
    s_kb_victim = s_kb_killer = s_kb_alive = 0;
    s_kb_hitter = hitter;
    if (!gm_no_teams())
        return mark;
    k = hit_owner(hitter);
    v = hit_owner(victim);
    if (is_player(v) && ctl_of(v)) {
        s_kb_victim = v;
        s_kb_killer = is_player(k) ? k : 0;
        /* alive before this hit by its state alone: char_take_hit has already taken the hit's energy off (the fatal
         * hit leaves 0) before it calls the bookkeeping; char_die comes after it */
        s_kb_alive = MEM32(ctl_of(v) + 0x204u) == 0u;
        s_kb_killer_was = MEM8(ctl_of(v) + 0x3A4u);
    }
    if (!is_player(k) || !is_player(v) || k == v)
        return mark;
    tk = team_of(k);
    tv = team_of(v);
    rv = team_rec(v);
    if (rv && tk == tv && (tk == 0 || tk == 1))
        swap_put(rv, (uint32_t)(tk ^ 1));
    return mark;
}

void gm_kill_end(uint32_t token)
{
    swap_back(token);
    gg_kill_after();
    s_kb_victim = s_kb_killer = 0;      /* (a fall after it is not this hit's: own_doing) */
}

/* mp_event_points (ecx = the event, esi -> the kills it adds): a suicide (event 10) costs a kill. */
void gm_event_points(uint32_t event, uint32_t pkills)
{
    if (event == 10u && !s_cutting && gm_ffa() && ptr_ok(pkills))
        MEM32(pkills) = 0xFFFFFFFFu;
}

/* char_die (eax = the character): a player controlled on this machine (a human here, or a bot this copy runs) that
 * dies with no killer (a fall, the water, the map's kill planes) costs itself a kill: the game's own suicide event. */
uint32_t gm_char_alive_before(uint32_t ch)
{
    uint32_t ctl;
    if (!gm_no_teams() || !is_player(ch) || !(ctl = ctl_of(ch)))
        return 0;
    if (MEM32(ctl + 0xBCu) == 2u)       /* another machine's player: its own machine scores it */
        return 0;
    return MEM32(ctl + 0x204u) == 0u ? 1u : 0u;
}

void gm_char_died(uint32_t ch, uint32_t was_alive)
{
    uint32_t ctl = ctl_of(ch);
    int i = index_of(ch);
    if (!was_alive || !ctl || i < 0 || i >= 16 || MEM8(ENDING) || s_cutting)
        return;
    if (MEM8(ctl + 0x3A4u) != 0u || MEM32(ctl + 0x640u) != 0u)
        return;                         /* someone killed it (killer slot + 1), or a class change */
    fprintf(stderr, "[FFA] player %d died with no killer: a kill off (suicide event)\n", i);
    kill_event(i, 10, -1, 1);
}

/* char_take_hit (eax = the victim): while the winner is shown at the end, no player takes a hit. */
static int hold_on(void);

int gm_hit_ignored(uint32_t victim)
{
    return (MEM8(ENDING) || hold_on()) && gm_no_teams() && is_player(victim);
}

/* char_take_hit (eax = the victim, [esp+4] the attacker, [esp+0x30] the hit's multiplier): in Gun Game a hit by a
 * player holding the Dagger kills at once (the user 2026-12-13: "If it is not already, make the dagger 1 hit kill");
 * a rocket or grenade hits through its own character, so only the stab is a player's own hit. 0 = unchanged. */
static uint32_t weapon_in_hand(uint32_t c);

float gm_hit_scale(uint32_t victim, uint32_t attacker)
{
    if (!gm_gg() || !is_player(victim) || !is_player(attacker) || victim == attacker)
        return 0.0f;
    return weapon_in_hand(attacker) == 5u ? 100.0f : 0.0f;     /* 5 = the Dagger */
}

/* bots_team_strategy (0x00371160), after it: the bots' sight bits ([0x0084B330] + 0x8CF8 + 8 n: bit m = character m
 * seen) are tested by the game only for pairs of opposite sides (the sight test 0x00370D80: [esp+4] the looker, edi
 * the target; it sets both bits when the ray is clear, the strategy clears them first), so in Free for All and Gun
 * Game bots of the same original side never saw each other or such a player: they stood or circled together and
 * only followed the player (the user 2026-12-13: "Bots seem to get confused when by bots that have the same original
 * team as them ... They also won't attack the player, instead just staring at them/following them around"). The
 * same-side pairs with a bot of this machine in them get the same test here, a few a frame in turn. The strategy walks
 * on through all the bots' pairs every frame and clears a same-side pair's bits as it passes, so each pair's last answer
 * is kept and put back every frame (2026-12-16: without that the bits blinked 4-5 times a second, the bots lost the
 * target each time, their burst timer began again and they hardly ever fired at each other). */
#define SIGHT_PAIRS_A_FRAME 6
static uint16_t s_sight[16];            /* the same-side pairs' last answers: bit m of [n] */
#define BOTS_AI_ADDR 0x0084B330u        /* -> the bots' AI block (BOTS_AI below) */
extern void sub_00370D80(void);

static int bot_here(int p)
{
    uint32_t ctl = ctl_of(char_of(p));
    return ctl && MEM32(ctl + 0xBCu) == 1u;
}

static void sight_put(uint32_t st, int i, int j, int on)
{
    const uint32_t bi = st + 0x8CF8u + 8u * (uint32_t)i, bj = st + 0x8CF8u + 8u * (uint32_t)j;
    MEM32(bi) = on ? MEM32(bi) | 1u << j : MEM32(bi) & ~(1u << j);
    MEM32(bj) = on ? MEM32(bj) | 1u << i : MEM32(bj) & ~(1u << i);
}

void gm_bots_sight_after(void)
{
    static int s_i, s_j = 1;
    uint32_t st = MEM32(BOTS_AI_ADDR);
    int n = nplayers(), done = 0, tries = 0, a, b;
    Regs r;
    if (!gm_no_teams() || !ptr_ok(st) || n < 2 || n > 16)
        return;
    while (done < SIGHT_PAIRS_A_FRAME && tries++ < 16 * 16) {
        int i = s_i, j = s_j;
        uint32_t ci, cj;
        if (++s_j >= n) {               /* the next pair, round and round */
            if (++s_i >= n - 1)
                s_i = 0;
            s_j = s_i + 1;
        }
        if (i >= n || j >= n || i == j)
            continue;
        ci = char_of(i);
        cj = char_of(j);
        if (!is_player(ci) || !is_player(cj) || team_of(ci) != team_of(cj) || (!bot_here(i) && !bot_here(j)))
            continue;
        sight_put(st, i, j, 0);
        regs_save(&r);
        g_edi = (uint32_t)j;
        g_esp -= 4; MEM32(g_esp) = (uint32_t)i;
        g_esp -= 4; MEM32(g_esp) = 0;
        sub_00370D80();
        regs_load(&r);
        if (MEM32(st + 0x8CF8u + 8u * (uint32_t)i) >> j & 1u) {
            s_sight[i] |= (uint16_t)(1u << j);
            s_sight[j] |= (uint16_t)(1u << i);
        } else {
            s_sight[i] &= (uint16_t)~(1u << j);
            s_sight[j] &= (uint16_t)~(1u << i);
        }
        done++;
    }
    for (a = 0; a < n - 1; a++)
        for (b = a + 1; b < n; b++) {
            const uint32_t ca = char_of(a), cb = char_of(b);
            if (is_player(ca) && is_player(cb) && team_of(ca) == team_of(cb) && (bot_here(a) || bot_here(b)))
                sight_put(st, a, b, s_sight[a] >> b & 1);
        }
}

/* The bots' own "is that a friend of mine?" checks, each for the length of the call: every other player of the bot's
 * side reads as the other side's. The one that mattered: 0x00335130, "a friend in my line of fire", compares sides
 * alone and never skips the target itself, so in Free for All and Gun Game a bot aimed at a player of its own original
 * side and held its fire for good (the user 2026-12-13: "They also won't attack the player, instead just staring at
 * them/following them around", and 2026-12-15 at the Bridge's open doors; measured 2026-12-16: the friend mark on 76 to
 * 94 % of the time, 0 % for a bot of the other side, door or no door). 0x00333030 keeps a bot from a blast that takes
 * more friends than enemies, 0x0036C100 marks explosives down with friends near the target. The rest (a code dig the
 * same day): a bot healed a hurt same-side player with its Med Gun (0x0033D820), did not turn to one who shot it from
 * behind (0x0033C840), never noticed being aimed at by one, felt safer beside one and wandered away from him (all in
 * bot_think 0x0036D6D0), took him for nobody when it looked whether a place is safe to hack (0x00342B50), got into his
 * vehicle (0x0036A010) and, driving, waited for him to get out of the way (0x00335490). Left as they are: a same-side
 * player's vehicle is no target of its own (0x0036FD40; its rider is), and idle bots keep near their own side's middle
 * (0x00341750). */
uint32_t gm_bot_foes_begin(uint32_t bot)
{
    uint32_t mark = (uint32_t)s_nswap;
    int n, i, side;
    if (!gm_no_teams() || !is_player(bot) || ((side = team_of(bot)) != 0 && side != 1))
        return mark;
    n = nplayers();
    for (i = 0; i < n; i++) {
        const uint32_t c = char_of(i);
        if (c != bot && is_player(c) && team_rec(c) && team_rec(c) != team_rec(bot) && team_of(c) == side)
            swap_put(team_rec(c), (uint32_t)(side ^ 1));
    }
    return mark;
}

uint32_t gm_char(uint32_t slot)
{
    return slot < 16u ? char_of((int)slot) : 0u;
}

/* ---- enemies ---------------------------------------------------------------------------------- */

/* aim_assist_list_enemies ([esp+0xC] = the looking player's team): every other player of that side reads as the
 * other side's for the call (the looker itself too: its caller skips it). Flags, turrets and sentries of the side
 * stay out, as before. */
uint32_t gm_aim_begin(uint32_t team)
{
    uint32_t mark = (uint32_t)s_nswap;
    int n, i;
    if (!gm_no_teams() || (team != 0u && team != 1u))
        return mark;
    n = nplayers();
    for (i = 0; i < n; i++) {
        uint32_t c = char_of(i), rec = team_rec(c);
        if (is_player(c) && rec && MEM32(rec) == team)
            swap_put(rec, team ^ 1u);
    }
    return mark;
}

uint32_t gm_aim_end(uint32_t token, uint32_t list, uint32_t n)
{
    (void)list;
    swap_back(token);
    return n;
}

/* tag_is_friend (target, viewer; 1 = green): another player is red unless disguised (the Sneeker), as an enemy's. */
uint32_t gm_tag_friend(uint32_t target, uint32_t viewer, uint32_t was)
{
    uint32_t ctl, inv, d;
    if (!gm_no_teams() || target == viewer || !is_player(target))
        return was;
    ctl = ctl_of(target);
    inv = ctl ? MEM32(ctl + 0x444u) : 0;
    d = ptr_ok(inv) ? MEM32(inv + 0x280u) : 0;
    return ptr_ok(d) && MEM8(d + 5u) ? 1u : 0u;
}

/* The kill list line (0x0027A1F0 from mp_kill_line_build: [esp+4] kind, [esp+8] picture, [esp+0xC] friendly fire):
 * no friendly-fire line or icon, and a killer of this machine's side is coloured as any other enemy. */
void gm_kill_line_args(uint32_t args)
{
    if (!gm_no_teams())
        return;
    if (MEM32(args + 4u) == 2u)
        MEM32(args + 4u) = 3u;
    MEM32(args + 0xCu) = 0;
}

/* To-do 467 (find 3): the kill list's newest line (0x0027A1F0 has just added it: the chain from [0x00863AF0], next
 * +0xB0, its text at +0x10, the names in it already): the list's draw hands the text to the font printf as its format,
 * with no values, so a '%' or '#' from a player's name showed numbers from the stack. Both left out, in any mode. */
void gm_kill_line_added(void)
{
    uint32_t rec = MEM32(0x00863AF0u), next, text, i, n = 0;
    int k;
    if (!ptr_ok(rec))
        return;
    for (k = 0; k < 64 && ptr_ok(next = MEM32(rec + 0xB0u)); k++)
        rec = next;
    text = rec + 0x10u;
    for (i = 0; i < 80u && MEM16(text + 2u * i); i++) {
        const uint16_t c = MEM16(text + 2u * i);
        if (c != '%' && c != '#')
            MEM16(text + 2u * n++) = c;
    }
    if (n < i)
        MEM16(text + 2u * n) = 0;
}

/* sentry_ground_target_pick (eax = the sentry): the defender guns (MP_DEFENDER_GUN*: kinds 0xC5 SentryGun Future,
 * 0x138 SentryGun WWII; Fortress Deux's ceiling turrets) never pick a target: they sway idle and never fire. */
int gm_turret_idle(uint32_t sentry)
{
    uint32_t c, kind;
    static int said;
    if (!gm_no_teams() || !ptr_ok(sentry) || !ptr_ok(c = MEM32(sentry + 0x50u)))
        return 0;
    kind = MEM32(c + 0x68u);
    if (kind != 0xC5u && kind != 0x138u)
        return 0;
    if (!said) {
        said = 1;
        fprintf(stderr, "[FFA] the automatic turrets hold their fire (kind 0x%X)\n", kind);
    }
    return 1;
}

/* dumbots_team_greyed: no side greyed on the team page (every side may be picked, solo too). */
int gm_team_greyed_off(void)
{
    return !joiner() && (gm_chosen() == GM_FFA || gm_chosen() == GM_GG);
}

/* A joiner's lobby (our wrappers of lobby_team_page 0x0028E590, its pad input 0x0028EBD0 and 0x00290160, which read
 * Even Teams [0x00862C88]): 1 = the host's game is Free for All / Gun Game, so those calls read Even Teams as off.
 * With it on the game put a joiner on the smaller side and skipped the team page (the two-copy test 2026-12-13,
 * `_work\gg_net\run2`); the user's rule (2026-12-12): "Players go through the normal team/class select process when
 * joining the server, but team player balance does not matter (everyone can be tediz/SHC and game should still
 * work)". The host hears its joiners' picks as with Even Teams off; nothing else reads it in a match. The host's mode
 * comes with its rules every 0.5 s from the first hello, before the joiner's team page. */
int gm_even_teams_off(void)
{
    static int said;
    const LONG m = s_heard_mode;
    if (!joiner() || (m != GM_FFA && m != GM_GG))
        return 0;
    if (!said) {
        said = 1;
        fprintf(stderr, "[FFA] Even Teams read as off in this joiner's lobby (%s)\n", gm_mode_name((int)m));
    }
    return 1;
}

/* lobby_no_opposition (1 = only one side: the online lobby refuses the start): everyone on one side is a match. */
int gm_one_side_ok(void)
{
    static int said;
    const int m = joiner() ? (int)s_heard_mode : gm_chosen();   /* a joiner: the host's (1.1.1 refused it there) */
    if (m != GM_FFA && m != GM_GG)
        return 0;
    if (!said) {
        said = 1;
        fprintf(stderr, "[FFA] one side only: the match may start (%s)\n", gm_mode_name(m));
    }
    return 1;
}

/* team_head_count 0x002278E0's answer for mp_kill_event 0x00242A80, which books a kill only with somebody on both sides:
 * without teams (Free for All, Gun Game) two players anywhere are enough. team 0 is asked first, then 1. */
uint32_t gm_head_count(uint32_t team, uint32_t n)
{
    static uint32_t first;
    static int said;
    if (!gm_no_teams())
        return n;
    if (!team) {
        first = n;
        return n ? n : 1u;
    }
    if (first + n < 2u)
        return 0;
    if ((!first || !n) && !said) {
        said = 1;
        fprintf(stderr, "[FFA] everybody is on one side (%u and %u): kills count\n", first, n);
    }
    return n ? n : 1u;
}

/* ---- the Med Gun and Specialist Ordnance off (the user 2026-12-13) ------------------------------ */

/* mpclass_build (cdecl [esp+4] = the inventory, after it): the Med Gun's weapon slot (id 31, slot +0x40 + 0x38 k:
 * +0 present, +0xD hidden, +0x14 the id) left out: never on the Y wheel, never picked (keys 4-5 skip slots whose
 * present byte is 0). The Grunt, the Thermophile and the Long Ranger have it. */
void gm_class_built(uint32_t inv)
{
    static int said;
    int k;
    if (!gm_ffa() || !ptr_ok(inv))
        return;
    for (k = 0; k < 8; k++) {
        uint32_t slot = inv + 0x40u + 0x38u * (uint32_t)k;
        if (MEM8(slot) && MEM32(slot + 0x14u) == 31u) {
            MEM8(slot) = 0;
            MEM8(slot + 0xDu) = 1;
            if (said++ < 4)
                fprintf(stderr, "[FFA] the Med Gun left out of a class (slot %d)\n", k);
        }
    }
}

/* mp_object_init_from_name: the weapon terminals (MP_TERMINAL_VEND_*: Specialist Ordnance and what it hands out) are
 * made only when Weapons Terminals [0x00862C9B] is set: read as 0 for the call (each machine makes its own). */
uint32_t gm_objects_begin(void)
{
    uint32_t was;
    open_fields_objects(gm_no_teams());
    if (!gm_no_teams())
        return 0;
    was = MEM8(ORDNANCE) | (uint32_t)MEM8(NO_VEHICLES) << 8 | (uint32_t)MEM8(UPGRADES) << 24;
    MEM8(ORDNANCE) = 0;
    if (gm_gg()) {
        MEM8(NO_VEHICLES) = 1;          /* Gun Game: no vehicles either (the user: "Turrets/vehicles/Special Ordnance
                                           are disabled for gun game") */
        MEM8(UPGRADES) = 0;             /* and no upgrade orbs (MP_UPGRADE; the user 2026-12-13: "Remove upgrade orbs
                                           from gun game, they serve no purpose. They can stay in free-for-all") */
    }
    return was | 0x10000u;
}

void gm_objects_end(uint32_t token)
{
    if (token & 0x10000u) {
        MEM8(ORDNANCE) = (uint8_t)token;
        MEM8(NO_VEHICLES) = (uint8_t)(token >> 8);
        MEM8(UPGRADES) = (uint8_t)(token >> 24);
    }
}

/* ... after it (eax was the locator's name, [esp+4] the record): Gun Game leaves the mounted turrets out
 * (MP_TURRET_GUN*, player-controlled guns: the record's +0xA = 1, as the game marks a record it skips). */
void gm_objects_name(uint32_t name, uint32_t rec)
{
    char buf[40];
    int i;
    if (gm_no_teams())
        open_fields_object(rec);        /* every door opens for both sides (the user 2026-12-15) */
    if (!gm_gg() || !ptr_ok(name) || !ptr_ok(rec))
        return;
    for (i = 0; i < 39 && MEM8(name + (uint32_t)i); i++)
        buf[i] = (char)MEM8(name + (uint32_t)i);
    buf[i] = 0;
    if (!strncmp(buf, "MP_TURRET_GUN", 13)) {
        MEM8(rec + 0xAu) = 1;
        fprintf(stderr, "[GG] %s left out (no turrets in Gun Game)\n", buf);
    } else if (MEM32(rec) == 0x00607F00u && MEM8(rec + 0xAu))     /* the record named "Upgrade" (MP_UPGRADE) */
        fprintf(stderr, "[GG] %s left out (no upgrade orbs in Gun Game)\n", buf);
}

/* ---- Gun Game (to-do 425, docs/gun-game.md; the user's plan of 2026-12-12) --------------------------------
 * "each player starts with the same weapon, and with each kill, gets a new weapon, progressing through every weapon.
 * The game ends when a player has gotten a kill with every weapon." The Dagger always as a second weapon: a Dagger
 * kill gives no new gun but sends the victim back one weapon; at the end of the list only the Dagger is left, and a
 * kill with it wins. Med Gun and Hacker for everyone (the Abilities setting), the Spray Can kept, no grenades, no
 * turrets / vehicles / Specialist Ordnance. Suicide or a fall: back one weapon. Lives are not counted. At the time
 * limit the highest weapon wins, then the most kills.
 *
 * A player's stage (1 .. GG_STAGES, GG_STAGES + 1 = done) rides in the match block's score field (+2), which every
 * machine already sends for its own players (Stats) and the boards show: each machine keeps its own players' stages
 * (s_stage: a local human, or a bot it runs), the killer's machine moves its killer on (it knows the weapon in hand),
 * the victim's machine sends its victim back after a Dagger kill. The host (or a local game) ends the match. */
#define GG_STAGES 10
#define GG_DAGGER 5u
#define GG_MEDGUN 31u
#define GG_HACKER 66u
#define GG_OPEN_HAND 0x13u
#define GG_SPRAY  11u
#define WEAPON_DEFS 0x00800580u         /* -> each weapon's def by id (weapon_record_new: no null check) */

static const uint8_t k_gg_order[2][GG_STAGES] = {
    { 3, 9, 8, 4, 11, 1, 50, 2, 10, 5 },    /* Normal: Bazooka, Hogster, Strayfur, Sturm 21, Sinurator, DP 500,
                                               Krotch 45, Widowmaker, Sabre, Dagger */
    { 10, 2, 50, 1, 11, 4, 8, 9, 3, 5 },    /* Reverse: the same back to front, the Dagger last */
};

static int s_stage[16];                 /* this machine's own players' stages (0 = not set yet: 1) */
static int s_built[16];                 /* the stage each player's weapons here were last built for (0 = not yet) */
static uint32_t s_far;                  /* players another machine ran when last seen in this match (gg_frame) */
static void bot_knife_forget(int p);
static uint8_t s_lives_kept;            /* Number of Lives as picked, read as off in a Gun Game match (lives_off) */
static void lives_off(void);
static uint32_t s_rebuild;              /* own players whose weapons change at the next safe frame */
static uint32_t s_new_char, s_new_flag; /* mpclass_new's character and flag while it runs */
static DWORD s_last_up[16];             /* when each player last moved on by a kill */
#define GG_ONE_LEVEL_MS 750u            /* kills this soon after it give no new weapon (one level per weapon) */

extern void sub_00332000(void);         /* weapon_record_new (cdecl id, flag; eax = the record) */
extern void sub_003326A0(void);         /* weapon_record_free (esi -> the slot's record field) */
extern void sub_0031A730(void);         /* weapon_class_drop (eax = the character) */
extern void sub_002B4CE0(void);         /* weapon_class_set (ebx = the character, [esp+4] = the class) */

static int owned(int p)
{
    uint32_t ctl = ctl_of(char_of(p));
    return ctl && MEM32(ctl + 0xBCu) != 2u;
}

static int stage_of(int p)
{
    int s;
    if (p < 0 || p >= 16)
        return 1;
    if (owned(p) && s_stage[p] >= 1)
        return s_stage[p];
    s = (int16_t)MEM16(KILLS + 0x2Cu * (uint32_t)p + 2u);
    return s < 1 ? 1 : s > GG_STAGES + 1 ? GG_STAGES + 1 : s;
}

static uint32_t gg_weapon(int stage)
{
    stage = stage < 1 ? 1 : stage > GG_STAGES ? GG_STAGES : stage;
    return k_gg_order[gg_reverse_now() ? 1 : 0][stage - 1];
}

static int gg_listed(uint32_t id)
{
    int i;
    for (i = 0; i < GG_STAGES; i++)
        if (k_gg_order[0][i] == id)
            return 1;
    return 0;
}

static void stage_set(int p, int s, const char *why)
{
    if (s < 1)
        s = 1;
    if (s > GG_STAGES + 1)
        s = GG_STAGES + 1;
    if (stage_of(p) == s && s_stage[p] == s)
        return;
    s_stage[p] = s;
    MEM16(KILLS + 0x2Cu * (uint32_t)p + 2u) = (uint16_t)s;
    MEM8(STATS_NOW) = 20;               /* this machine's Stats go out next frame */
    if (s <= GG_STAGES)
        s_rebuild |= 1u << p;
    fprintf(stderr, "[GG] player %d: %s -> stage %d (%s, weapon %u)\n", p, why, s,
            s > GG_STAGES ? "every weapon done" : s == GG_STAGES ? "the Dagger alone" : "a new weapon",
            s > GG_STAGES ? 0u : gg_weapon(s));
}

/* The console's ggstage (tests): -1 not a Gun Game match, -2 not this machine's player, else 0. */
int gm_gg_stage_force(int p, int s)
{
    if (!gm_gg())
        return -1;
    if (p < 0 || p >= 16 || !owned(p))
        return -2;
    stage_set(p, s, "the console");
    return 0;
}

void gm_gg_stages_text(char *out, size_t n)
{
    int p, k = 0;
    if (!n)
        return;
    out[0] = 0;
    for (p = 0; p < nplayers() && p < 16 && k + 12 < (int)n; p++)
        if (char_of(p))
            k += snprintf(out + k, n - (size_t)k, "%s%d:%d/%d", k ? " " : "", p, stage_of(p), kills_of(p));
    if (!k)
        snprintf(out, n, "(none)");
}

/* The weapon in a player's hand (its current slot's id), 0 unknown. */
static uint32_t weapon_in_hand(uint32_t c)
{
    uint32_t ctl = ctl_of(c), inv = ctl ? MEM32(ctl + 0x444u) : 0, cur;
    if (!ptr_ok(inv))
        return 0;
    cur = MEM32(inv + 0x34u);
    if (cur > 7u || MEM32(inv + 0x30u) != 0u)
        return 0;
    return MEM32(inv + 0x40u + 0x38u * cur + 0x14u);
}

static uint32_t weapon_new(uint32_t id, uint32_t flag)
{
    Regs r;
    uint32_t rec;
    if (!ptr_ok(MEM32(WEAPON_DEFS + 4u * id))) {
        fprintf(stderr, "[GG] weapon %u has no def on this map: left out\n", id);
        return 0;
    }
    regs_save(&r);
    g_esp -= 4; MEM32(g_esp) = flag;
    g_esp -= 4; MEM32(g_esp) = id;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_00332000();
    rec = ptr_ok(g_eax) ? g_eax : 0;
    regs_load(&r);
    return rec;
}

static void slot_free(uint32_t slot)
{
    Regs r;
    if (!ptr_ok(MEM32(slot + 0x1Cu)))
        return;
    regs_save(&r);
    g_esi = slot + 0x1Cu;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_003326A0();
    regs_load(&r);
    MEM32(slot + 0x1Cu) = 0;
}

/* Gun Game's Dagger is melee only (the user 2026-12-13: "remove the ability to throw the dagger completely (only for
 * gun game) so it can only be used for melee attacks"). The knife's record has two modes: 0 the stab, 1 the throw
 * (its animation arrays: Sneaker\Knife, Sneaker\Knife\Throw). Every mode reader takes the count at rec +0x10 (the LT
 * step 0x0032E3F0, the wheel 0x0032E6F0, the bots' list 0x00330140), while a locked mode (+0x81) is still open with
 * the inventory's +0x10 set: so the count goes to 1, and the throw mode's own block (rec +0xC8 + 0xD8 m, freed per
 * mode by weapon_record_free up to the count) is freed here with the game's free 0x002AF1C0 (cdecl: the address of
 * the pointer; it zeroes it). */
extern void sub_002AF1C0(void);

static void dagger_melee_only(uint32_t rec)
{
    uint32_t n = MEM32(rec + 0x10u), m;
    Regs r;
    if (n < 2u || n > 8u)
        return;
    for (m = 1; m < n; m++) {
        uint32_t field = rec + 0xC8u + 0xD8u * m;
        if (!MEM32(field))
            continue;
        regs_save(&r);
        g_esp -= 4; MEM32(g_esp) = field;
        g_esp -= 4; MEM32(g_esp) = 0;
        sub_002AF1C0();
        regs_load(&r);
    }
    MEM32(rec + 0x10u) = 1;
}

static void slot_put(uint32_t inv, int k, uint32_t id, uint32_t kind, int hidden, uint32_t flag)
{
    uint32_t s = inv + 0x40u + 0x38u * (uint32_t)k, rec, n, m;
    slot_free(s);
    rec = weapon_new(id, flag);
    if (!rec) {
        MEM8(s) = 0;
        MEM32(s + 0x18u) = 0;
        return;
    }
    if (id == GG_DAGGER)
        dagger_melee_only(rec);
    MEM8(s) = 1;
    MEM8(s + 0xDu) = (uint8_t)hidden;
    MEM32(s + 0x14u) = id;
    MEM32(s + 0x18u) = kind;
    MEM32(s + 0x1Cu) = rec;
    n = MEM32(rec + 0x10u);
    for (m = 0; m < n && m < 8u; m++)
        if (MEM8(rec + 0x81u + 0xD8u * m) == 0u)
            break;
    MEM32(s + 8u) = m < n ? m : 0;
}

static void slot_clear(uint32_t inv, int k)
{
    uint32_t s = inv + 0x40u + 0x38u * (uint32_t)k;
    slot_free(s);
    MEM8(s) = 0;
    MEM8(s + 0xDu) = 1;
    MEM32(s + 0x18u) = 0;               /* kind 0: 0x0032E2B0 keeps it not present */
}

/* A player's Gun Game loadout, in the inventory mpclass_new just built: slot 0 the stage's weapon (the Dagger alone
 * at the last stage), slot 1 the Dagger, the Open Hand kept where it is, the Med Gun and the Hacker as hidden tools
 * (slots 4 and 5, with Abilities on), nothing else (no grenade); the item wheel only the Spray Can. */
static void gg_loadout(uint32_t inv, int p, uint32_t flag)
{
    int st = stage_of(p), k;
    uint32_t w = gg_weapon(st);
    for (k = 0; k < 8; k++) {
        uint32_t s = inv + 0x40u + 0x38u * (uint32_t)k;
        if (k < 4 && MEM8(s) && MEM32(s + 0x14u) == GG_OPEN_HAND)
            continue;
        if (k == 0)
            slot_put(inv, 0, w, 2u, 0, flag);
        else if (k == 1 && w != GG_DAGGER)
            slot_put(inv, 1, GG_DAGGER, 2u, 0, flag);
        else if (k == 4 && gg_abilities_now())
            slot_put(inv, 4, GG_MEDGUN, 10u, 1, flag);
        else if (k == 5 && gg_abilities_now())
            slot_put(inv, 5, GG_HACKER, 10u, 1, flag);
        else
            slot_clear(inv, k);
    }
    for (k = 0; k < 4; k++) {
        uint32_t it = inv + 0x200u + 0x20u * (uint32_t)k;
        if (MEM32(it + 0x14u) != GG_SPRAY) {
            MEM8(it) = 0;
            MEM32(it + 0x14u) = 10u;
        }
    }
    MEM32(inv + 0x34u) = 0;
    MEM32(inv + 0x30u) = 0;
    fprintf(stderr, "[GG] player %d's weapons: stage %d, weapon %u%s%s\n", p, st, w,
            w != GG_DAGGER ? " + Dagger" : "", gg_abilities_now() ? " + Med Gun, Hacker" : "");
}

/* Other classes' weapons animated (the user 2026-12-13: "Borrow the animation"). A character's animation set
 * (ctl +0x448, picked at spawn by 0x002B1180 from the table ANIM_SETS by side, era and class) holds at +0x7C a list of
 * {weapon id, per-mode array of animation blocks} (zero-ended), looked up by the weapon's id (0x002B1F60) for every
 * take-out, stance, move, fire and reload clip. Each class's list has only its own weapons, so another class's gun
 * played nothing. Every class's clips are on the same skeleton (characters\conker\Class\...), and the game itself
 * shares lists between classes (the Long Ranger's Krotch 45 plays the Sky Jockey's pistol clips, the Long Ranger's and
 * the Sky Jockey's grenades the Grunt's). Gun Game gives each set's list the missing Gun Game weapons (and the Med Gun,
 * the Hacker), each taken from the class that owns it in the same side and era group; outside Gun Game the lists are
 * put back. The sets are the game's own data: the new lists live in guest memory of ours. */
#define ANIM_SETS 0x006C86A8u           /* -> 25 animation sets: 0 the default, then 4 groups of the 6 classes */
#define ANIM_SET_N 25
#define ANIM_LIST_MAX 32
static const uint8_t k_gg_borrow[] = { 3, 9, 8, 4, 11, 1, 50, 2, 10, 5, GG_MEDGUN, GG_HACKER };
static struct { uint32_t set, orig, mine; } s_anim[ANIM_SET_N];
static int s_nanim;
static int s_anim_on;

/* The set's own list (the one before ours, if ours is in). */
static uint32_t anim_list_orig(uint32_t set)
{
    int k;
    for (k = 0; k < s_nanim; k++)
        if (s_anim[k].set == set)
            return s_anim[k].orig;
    return MEM32(set + 0x7Cu);
}

static uint32_t anim_list_find(uint32_t list, uint32_t id)
{
    int k;
    for (k = 0; k < ANIM_LIST_MAX && ptr_ok(list); k++) {
        uint32_t arr = MEM32(list + 8u * (uint32_t)k + 4u);
        if (!arr)
            break;
        if (MEM32(list + 8u * (uint32_t)k) == id)
            return arr;
    }
    return 0;
}

static void gg_anims_on(void)
{
    int i, k, added_sets = 0, added = 0;
    for (i = 1; i < ANIM_SET_N; i++) {
        uint32_t set = MEM32(ANIM_SETS + 4u * (uint32_t)i), orig, mine, now;
        int slot = -1, n = 0, m, b, g = (i - 1) / 6;
        if (!ptr_ok(set))
            continue;
        for (k = 0; k < s_nanim; k++)
            if (s_anim[k].set == set)
                slot = k;
        now = MEM32(set + 0x7Cu);
        if (slot >= 0 && now == s_anim[slot].mine)
            continue;                   /* ours already (a set shared by several groups: done once) */
        if (slot >= 0 && now != s_anim[slot].orig) {
            fprintf(stderr, "[GG] animation set 0x%08X's list changed by someone else: left alone\n", set);
            continue;
        }
        orig = slot >= 0 ? s_anim[slot].orig : now;
        if (!ptr_ok(orig))
            continue;
        while (n < ANIM_LIST_MAX && MEM32(orig + 8u * (uint32_t)n + 4u))
            n++;
        if (slot < 0 && s_nanim >= ANIM_SET_N)
            continue;
        mine = slot >= 0 && s_anim[slot].mine ? s_anim[slot].mine
                                              : guest_alloc(8u * (uint32_t)(n + (int)sizeof k_gg_borrow + 1));
        if (!mine)
            continue;
        for (m = 0; m < n; m++) {
            MEM32(mine + 8u * (uint32_t)m) = MEM32(orig + 8u * (uint32_t)m);
            MEM32(mine + 8u * (uint32_t)m + 4u) = MEM32(orig + 8u * (uint32_t)m + 4u);
        }
        for (b = 0; b < (int)sizeof k_gg_borrow; b++) {
            uint32_t id = k_gg_borrow[b], arr = 0;
            int c;
            if (anim_list_find(orig, id))
                continue;
            for (c = 1; c <= 6 && !arr; c++) {
                uint32_t donor = MEM32(ANIM_SETS + 4u * (uint32_t)(g * 6 + c));
                if (ptr_ok(donor) && donor != set)
                    arr = anim_list_find(anim_list_orig(donor), id);
            }
            if (!arr)
                continue;
            MEM32(mine + 8u * (uint32_t)m) = id;
            MEM32(mine + 8u * (uint32_t)m + 4u) = arr;
            m++;
            added++;
        }
        MEM32(mine + 8u * (uint32_t)m) = 0;
        MEM32(mine + 8u * (uint32_t)m + 4u) = 0;
        if (slot < 0) {
            slot = s_nanim++;
            s_anim[slot].set = set;
            s_anim[slot].orig = orig;
        }
        s_anim[slot].mine = mine;
        MEM32(set + 0x7Cu) = mine;
        added_sets++;
    }
    s_anim_on = 1;
    if (added_sets)
        fprintf(stderr, "[GG] other classes' weapons animated: %d animation sets, %d weapon lists borrowed\n",
                added_sets, added);
}

static void gg_anims_off(void)
{
    int k, back = 0;
    for (k = 0; k < s_nanim; k++)
        if (MEM32(s_anim[k].set + 0x7Cu) == s_anim[k].mine) {
            MEM32(s_anim[k].set + 0x7Cu) = s_anim[k].orig;
            back++;
        }
    s_anim_on = 0;
    if (back)
        fprintf(stderr, "[GG] the classes' own animation lists put back (%d sets)\n", back);
}

void gm_class_new_begin(uint32_t ch, uint32_t flag)
{
    s_new_char = ch;
    s_new_flag = flag;
}

void gm_class_new_end(uint32_t inv)
{
    int p = index_of(s_new_char);
    uint32_t flag = s_new_flag;
    s_new_char = 0;
    if (gm_gg())
        gg_anims_on();                  /* every build: cheap once in, and a list somebody reset is made again */
    else if (s_anim_on)
        gg_anims_off();
    if (!gm_gg() || !ptr_ok(inv) || p < 0 || p >= 16 || winner_screen_level())
        return;                         /* (the results' player: his class's own weapon) */
    gg_loadout(inv, p, flag);
    s_built[p] = stage_of(p);
    bot_knife_forget(p);                /* fresh records: the bots' Dagger rule reads their reaches again */
}

/* What a death the game books as the player's own really was (the user 2026-12-15: "the player gets downgraded when they
 * get killed by a normal weapon. They should only get downgraded if they kill themselves, or get killed by another
 * player with a dagger"). In their match five deaths were booked so: falls, the player's own last grenades, most of
 * them moments after other players' shots had taken their energy, and one blast no weapon of theirs could have made. So such
 * a death costs a weapon only when no other player hurt them in the last GG_HURT_MS, and a blast (a rocket's or a
 * grenade's picture) only when they fired such a weapon in the last GG_BLAST_MS (a Hogster grenade explodes 4.0-4.4 s
 * after the shot, measured; with 4000 here three own grenades of five cost nothing). */
#define GG_HURT_MS  4000u
#define GG_BLAST_MS 6500u
#define PIC_ROCKET  6u
#define PIC_GRENADE 24u
static DWORD s_hurt_at[16];             /* when another player last took energy off each player here */
static int8_t s_hurt_by[16];
static DWORD s_blast_at[16];            /* when each player last fired the Bazooka or the Hogster */

/* char_take_hit, after it: `before` = the victim's energy before the hit. */
void gm_hit_taken(uint32_t victim, uint32_t attacker, int before)
{
    const int v = index_of(victim);
    uint32_t k;
    if (!gm_gg() || v < 0 || v >= 16 || !owned(v) || (int)(int16_t)MEM16(victim + 0x3AEu) >= before)
        return;
    k = hit_owner(attacker);
    if (!is_player(k) || k == victim)
        return;
    s_hurt_at[v] = GetTickCount() ? GetTickCount() : 1u;
    s_hurt_by[v] = (int8_t)index_of(k);
}

/* 1 = the own-doing death just booked for player p costs him a weapon; else why not goes to the log. */
static int own_doing(int p)
{
    const DWORD now = GetTickCount();
    const int blast = s_kb_killer && s_kb_killer == s_kb_victim && index_of(s_kb_victim) == p
        && (s_kb_pic == PIC_ROCKET || s_kb_pic == PIC_GRENADE);
    if (s_hurt_at[p] && now - s_hurt_at[p] < GG_HURT_MS) {
        fprintf(stderr, "[GG] player %d: dead by its own doing, but player %d hurt it %u ms before: no weapon lost\n", p,
                s_hurt_by[p], (unsigned)(now - s_hurt_at[p]));
        return 0;
    }
    if (blast && (!s_blast_at[p] || now - s_blast_at[p] >= GG_BLAST_MS)) {
        fprintf(stderr, "[GG] player %d: a blast booked as its own, but it fired nothing that explodes (last %u ms ago): "
                "no weapon lost\n", p, s_blast_at[p] ? (unsigned)(now - s_blast_at[p]) : 0u);
        return 0;
    }
    return 1;
}

/* ... before it: the scorer's match row, the kills and the score as they are (0 for a slot out of range). */
uint32_t gm_score_begin(uint32_t scorer)
{
    return scorer < 16u ? MEM32(KILLS + 0x2Cu * scorer) : 0u;
}

/* mp_score_event (cdecl [esp+4] the scorer's slot; edi the event), after it, on the scorer's machine: one of this
 * machine's players made a kill (its kills went up): the next weapon, unless it was made with the Dagger (the victim's
 * machine sends the victim back instead), or with the Dagger at the last stage: every weapon done. A suicide (event
 * 10, also a fall: gm_char_died): back one weapon.
 * The game's own points (a kill +5, a suicide -5) never stay in the score field, which holds the stage here (to-do
 * 469, 2026-12-16). A kill is told to the killer's machine alone, but a suicide is booked on every machine that sees
 * the body fall, and on the others its -5 stood on the stage until that player's own machine sent its numbers (about a
 * second): a bot that had just died by its own doing when the host left went on at stage 1, not 2. */
void gm_score_event(uint32_t scorer, uint32_t event, uint32_t row_before)
{
    const int16_t kills_before = (int16_t)(row_before & 0xFFFFu);
    int p = (int)scorer, st;
    uint32_t id;
    if (!gm_gg() || p < 0 || p >= 16)
        return;
    MEM16(KILLS + 0x2Cu * (uint32_t)p + 2u) = (uint16_t)(row_before >> 16);
    if (!owned(p))
        return;
    st = stage_of(p);
    if (event == 10u) {
        if (own_doing(p))
            stage_set(p, st - 1, "a suicide or a fall");
        return;
    }
    if (kills_of(p) <= kills_before)
        return;
    id = weapon_in_hand(char_of(p));
    if (st >= GG_STAGES) {
        if (id == GG_DAGGER || id == 0u)
            stage_set(p, GG_STAGES + 1, "a Dagger kill at the last stage");
        return;
    }
    if (id == GG_DAGGER)
        fprintf(stderr, "[GG] player %d: a Dagger kill (no new weapon; the victim goes back one)\n", p);
    else if (GetTickCount() - s_last_up[p] < GG_ONE_LEVEL_MS)
        /* One level per weapon (the user 2026-12-13: "Ensure that only 1 level is granted per weapon to prevent someone
         * from killing multiple players at once with an explosive and skipping weapons"): the other kills of the same
         * blast come within a few frames of the first (the user's three: 3 ms), the next weapon only after its
         * take-out; the weapon in hand can't tell (a bot's grenade in flight while it holds the Open Hand). */
        fprintf(stderr, "[GG] player %d: a kill %u ms after the last new weapon (weapon %u in hand): no new weapon\n",
                p, (unsigned)(GetTickCount() - s_last_up[p]), id);
    else {
        s_last_up[p] = GetTickCount();
        stage_set(p, st + 1, "a kill");
    }
}

/* mp_kill_bookkeeping's arguments ([esp+0x14] the weapon's picture), before gm_kill_begin. */
void gm_kill_args(uint32_t esp)
{
    s_kb_pic = MEM32(esp + 0x14u);
}

/* ... after it: a fatal hit on one of this machine's players by a Dagger in another player's hand: back one weapon
 * (at the first nothing happens, the user's answer). */
/* The guest's return addresses on the stack now (words after a call in the game's code), newest first. */
static void guest_callers(char *out, size_t n, int most)
{
    uint32_t a, v;
    int k = 0, found = 0;
    out[0] = 0;
    for (a = g_esp; a < g_esp + 0x900u && found < most; a += 4u) {
        v = MEM32(a);
        if (v < 0x00011010u || v >= 0x00480000u)
            continue;
        if (MEM8(v - 5u) != 0xE8u && MEM8(v - 2u) != 0xFFu && MEM8(v - 3u) != 0xFFu && MEM8(v - 6u) != 0xFFu)
            continue;
        k += snprintf(out + k, n - (size_t)k, " %08X", v);
        found++;
        if (k > (int)n - 12)
            break;
    }
}

/* A fatal hit the game gives to its own victim: what hit (the owner chain, each step's type +0x64 and kind +0x68). */
static void self_kill_log(int v)
{
    uint32_t o = s_kb_hitter, h;
    char line[200], from[200];
    int k = 0, step;
    line[0] = 0;
    for (step = 0; step < 6 && ptr_ok(o); step++) {
        const uint32_t base = MEM32(CHARS);
        k += snprintf(line + k, sizeof line - (size_t)k, "%s%d(type %X kind %X)", step ? " <- " : "",
                      o >= base ? (int)((o - base) / CHAR_SIZE) : -1, MEM32(o + 0x64u), MEM32(o + 0x68u));
        h = MEM32(o + 0x23Cu);
        if (k > 150 || !ptr_ok(h) || MEM32(h) == o)
            break;
        o = MEM32(h);
    }
    guest_callers(from, sizeof from, 14);
    fprintf(stderr, "[FFA] player %d killed by %s (weapon %u in hand, picture %u): hit by %s, from%s\n", v,
            s_kb_killer == s_kb_victim ? "itself" : "another", weapon_in_hand(s_kb_victim), s_kb_pic, line, from);
}

static void gg_kill_after(void)
{
    int v = index_of(s_kb_victim);
    uint32_t vc = s_kb_victim, id;
    if (s_kb_alive && v >= 0 && (s_kb_killer == vc || getenv("RECOMP_KILL_LOG")) && MEM8(ctl_of(vc) + 0x3A4u) != 0u
        && (int16_t)MEM16(vc + 0x3AEu) <= 0)
        self_kill_log(v);
    if (!gm_gg() || !s_kb_alive || v < 0 || !owned(v) || !s_kb_killer || s_kb_killer == vc)
        return;
    {
        const uint8_t now = MEM8(ctl_of(vc) + 0x3A4u);
        if (!now || (now == s_kb_killer_was && (int16_t)MEM16(vc + 0x3AEu) > 0))
            return;                     /* not the fatal hit (it names the killer: slot + 1) */
    }
    id = weapon_in_hand(s_kb_killer);
    fprintf(stderr, "[GG] player %d killed by player %d (weapon %u in hand, picture %u)\n", v, index_of(s_kb_killer),
            id, s_kb_pic);
    if (id == GG_DAGGER)
        stage_set(v, stage_of(v) - 1, "killed with a Dagger");
}

/* weapon_ammo_spend (eax = the mode, [esp+4] = the record): a Gun Game weapon's reserve never runs out (the clip
 * still empties and reloads). */
static uint32_t s_ammo_block;
static int32_t s_ammo_count;

uint32_t gm_ammo_begin(uint32_t mode, uint32_t rec, uint32_t ch)
{
    uint32_t b;
    const int p = index_of(ch);
    if (p >= 0 && p < 16 && ptr_ok(rec) && (MEM32(rec) == 3u || MEM32(rec) == 9u))
        s_blast_at[p] = GetTickCount() ? GetTickCount() : 1u;
    if (!gm_gg() || !ptr_ok(rec) || !ptr_ok(mode) || !gg_listed(MEM32(rec)) || MEM32(rec) == GG_DAGGER)
        return 0;
    b = MEM32(mode + 0x7Cu) == 0u ? rec + 0x29Cu : mode + 0x30u;
    s_ammo_block = b;
    s_ammo_count = (int32_t)MEM32(b + 8u);
    return 1;
}

void gm_ammo_end(uint32_t token)
{
    if (token && s_ammo_block && (int32_t)MEM32(s_ammo_block + 8u) < s_ammo_count)
        MEM32(s_ammo_block + 8u) = (uint32_t)s_ammo_count;
    s_ammo_block = 0;
}

/* The camera across Gun Game's in-match class swap. weapon_class_drop frees the player's camera file
 * (cam_weapon_file_free on the view's camera controller, [char+0x564]+4), which also clears the camera record's
 * multiplayer byte ([controller+0x8E8] +0); weapon_class_set never loads it back (weapon_draw_camera and camera_init
 * do, after it): the camera went to a top-down view the player could not aim or fire from (the user's play,
 * 2026-12-13). Kept here: what the free clears, and the aim's yaw / pitch (the control record [ctl+0x4D4] +4 / +0x40,
 * made anew by the set); after the set the class's camera file is loaded as camera_init does
 * ("aid\xmldata\mpCamera\mpClasses\<class>\default.xmldata.bin") and the rest put back. */
typedef struct {
    uint32_t ctrl, rec, r5d0, c350, c354;
    float yaw, pitch;
    uint8_t aim, mp, f93, f94, f95, f7f9;
} CamKeep;

extern void sub_00039190(void);         /* cam_weapon_file_load (eax = the camera controller, [esp+4] = the path) */
#define CLASS_NAMES 0x0074A508u         /* -> each class's folder name by class id (mpControl / mpCamera) */

static void cam_keep(uint32_t c, CamKeep *k)
{
    uint32_t cam = MEM32(c + 0x564u), aim = MEM32(ctl_of(c) + 0x4D4u);
    memset(k, 0, sizeof *k);
    if (ptr_ok(aim)) {
        k->aim = 1;
        k->yaw = MEMF(aim + 4u);
        k->pitch = MEMF(aim + 0x40u);
    }
    if (!ptr_ok(cam) || !ptr_ok(MEM32(cam + 4u)))
        return;
    k->ctrl = MEM32(cam + 4u);
    k->rec = ptr_ok(MEM32(k->ctrl + 0x8E8u)) ? MEM32(k->ctrl + 0x8E8u) : 0;
    k->c350 = MEM32(k->ctrl + 0x350u);
    k->c354 = MEM32(k->ctrl + 0x354u);
    k->f93 = MEM8(k->ctrl + 0x93u);
    k->f94 = MEM8(k->ctrl + 0x94u);
    k->f95 = MEM8(k->ctrl + 0x95u);
    k->f7f9 = MEM8(k->ctrl + 0x7F9u);
    if (k->rec) {
        k->mp = MEM8(k->rec);
        k->r5d0 = MEM32(k->rec + 0x5D0u);
    }
}

static void cam_put_back(uint32_t c, uint32_t cls, const CamKeep *k)
{
    uint32_t aim = MEM32(ctl_of(c) + 0x4D4u), cam = MEM32(c + 0x564u), name, path;
    char buf[128];
    int len, i;
    Regs r;
    if (k->aim && ptr_ok(aim)) {
        MEMF(aim + 4u) = k->yaw;
        MEMF(aim + 0x40u) = k->pitch;
    }
    if (!k->ctrl || !ptr_ok(cam) || MEM32(cam + 4u) != k->ctrl)
        return;
    name = cls < 0x40u ? MEM32(CLASS_NAMES + 4u * cls) : 0;
    if (ptr_ok(name)) {
        char nm[48];
        for (i = 0; i < (int)sizeof nm - 1 && MEM8(name + (uint32_t)i); i++)
            nm[i] = (char)MEM8(name + (uint32_t)i);
        nm[i] = 0;
        len = snprintf(buf, sizeof buf, "aid\\xmldata\\mpCamera\\mpClasses\\%s\\default.xmldata.bin", nm);
        if (len > 0 && len < (int)sizeof buf) {
            regs_save(&r);
            path = (g_esp - 0x200u) & ~0xFu;
            for (i = 0; i <= len; i++)
                MEM8(path + (uint32_t)i) = (uint8_t)buf[i];
            g_esp = path;
            g_eax = k->ctrl;
            g_esp -= 4; MEM32(g_esp) = path;
            g_esp -= 4; MEM32(g_esp) = 0;
            sub_00039190();
            regs_load(&r);
        }
    }
    MEM32(k->ctrl + 0x350u) = k->c350;
    MEM32(k->ctrl + 0x354u) = k->c354;
    MEM8(k->ctrl + 0x93u) = k->f93;
    MEM8(k->ctrl + 0x94u) = k->f94;
    MEM8(k->ctrl + 0x95u) = k->f95;
    MEM8(k->ctrl + 0x7F9u) = k->f7f9;
    if (k->rec && MEM32(k->ctrl + 0x8E8u) == k->rec) {
        MEM8(k->rec) = k->mp;
        MEM32(k->rec + 0x5D0u) = k->r5d0;
    }
}

/* The hand models across the swap. A weapon's models are attachment records (the list at ATTACH_HEAD, 0xF0 bytes:
 * +0 the character's id byte, next +0xE0) whose +0xD0 points at the weapon's inventory slot (attach_new 0x000777D0,
 * from attach_add_type in the inventory's model sync 0x0032F650 / 0x0032F870). weapon_class_drop takes them off
 * through that sync, but one record per weapon: the DP 500 and the Krotch 45 have two (attach\MPDoublePistols\Right
 * and \Left), so one stayed, pointing into the freed inventory; drawn later it read garbage as the slot (a crash in
 * 0x0007D060, 2026-12-13: a bot given the Widowmaker after the Krotch 45). The original never drops an inventory in
 * the middle of a life (a class change respawns). After the drop, every record of this character still pointing
 * into the old inventory's slots is taken off (attach_remove 0x00076AD0, cdecl: the record, 0). */
#define ATTACH_HEAD 0x00847200u
extern void sub_00076AD0(void);         /* attach_remove */

static void hand_models_off(uint32_t c, uint32_t old_inv)
{
    const uint8_t id = MEM8(c + 0x10Bu);
    const uint32_t lo = old_inv + 0x40u, hi = old_inv + 0x40u + 8u * 0x38u;
    uint32_t a = MEM32(ATTACH_HEAD), next;
    int n, off = 0;
    Regs r;
    for (n = 0; ptr_ok(a) && n < 4096; n++, a = next) {
        uint32_t slot = MEM32(a + 0xD0u);
        next = MEM32(a + 0xE0u);
        if (MEM8(a) != id || slot < lo || slot >= hi)
            continue;
        regs_save(&r);
        g_esp -= 4; MEM32(g_esp) = 0;
        g_esp -= 4; MEM32(g_esp) = a;
        g_esp -= 4; MEM32(g_esp) = 0;
        sub_00076AD0();
        regs_load(&r);
        off++;
    }
    if (off)
        fprintf(stderr, "[GG] %d hand model%s of the old weapons taken off (left by the class drop)\n", off,
                off == 1 ? "" : "s");
}

/* A living player's weapons built again for their stage in the middle of a life: the class dropped and set again
 * (mpclass_new, then gm_class_new_end's loadout; energy, place and model stay), the hand models the drop leaves taken
 * off, the camera kept (cam_keep / cam_put_back). 0 = not done (dead: the respawn builds the class anew). */
static int weapons_rebuild(int p, uint32_t c, uint32_t ctl)
{
    uint32_t inv = MEM32(ctl + 0x444u), cls;
    CamKeep ck;
    Regs r;
    if (MEM32(ctl + 0x204u) != 0u || (int16_t)MEM16(c + 0x3AEu) <= 0 || !ptr_ok(inv))
        return 0;
    cls = MEM32(inv + 8u);              /* before the drop frees the inventory */
    cam_keep(c, &ck);
    regs_save(&r);
    g_eax = c;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_0031A730();
    regs_load(&r);
    hand_models_off(c, inv);
    regs_save(&r);
    g_ebx = c;
    g_esp -= 4; MEM32(g_esp) = cls;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_002B4CE0();
    regs_load(&r);
    cam_put_back(c, cls, &ck);
    fprintf(stderr, "[GG] player %d's weapons changed in the match%s%s\n", p, owned(p) ? "" : " (another machine's "
            "player: its new stage heard)", ck.ctrl ? " (its camera kept)" : "");
    return 1;
}

/* ---- the bots and the Dagger (the user 2026-12-13) -------------------------------------------------------------
 * "Make them only use the knife when up close, with a higher chance of doing so from behind you. Make it so if they
 * are in front of you they will switch to it too, but are less likely/need to be closer."
 * A bot picks among its first four slots in bot_choose_weapon 0x0036CC10 by the score 0x0036C100, where a mode
 * whose reach (mode record +4: rec +0x18 + 0xD8 m) is shorter than the distance to the target counts as unusable,
 * and with one usable weapon left the bot switches at once (two or more: it keeps its weapon up to 20 s). So this
 * machine's bots get the choice made here, each frame, through those reaches on their own records: the Dagger usable
 * (its own reach) only while this bot "has the knife out", else the stage's gun (and the Open Hand) only. The knife
 * comes out when the bot's attack target (bot state [0x0084B330] + 0x38 + 0x8CC x slot, +0x6C) is within
 * KNIFE_BACK_DIST with the bot behind it (more than KNIFE_BACK_DEG off the target's facing, char +0x114) and a roll
 * passes (KNIFE_BACK_P), or within KNIFE_FRONT_DIST in front with a smaller chance (KNIFE_FRONT_P); a failed roll waits
 * KNIFE_ROLL_MS before the next; the knife stays while the same target is within KNIFE_KEEP_DIST. The reaches are only
 * ever lowered to 0 and put back, never raised. Players' weapons are never changed. */
#define BOTS_AI 0x0084B330u
#define BOT_AI_SIZE 0x8CCu
#define KNIFE_BACK_DEG 100.0f
#define KNIFE_BACK_P 0.8f
#define KNIFE_FRONT_P 0.3f
#define KNIFE_BACK_DIST 250.0f          /* "up close" behind (the Dagger's own reach, 500, is how far a bot would run
                                           with it: an engagement range, not the stab's) */
#define KNIFE_FRONT_DIST 140.0f         /* in front: closer */
#define KNIFE_KEEP_DIST 400.0f          /* the knife stays out while the same target is within this */
#define KNIFE_ROLL_MS 1500u
#define MAX_MODES 4

typedef struct {
    uint32_t dag, other[3];             /* the records whose reaches were read: the Dagger, the gun and the Open Hand */
    float dag_reach, other_reach[3][MAX_MODES];
    int other_modes[3], knife, target, said_out, primed;
    DWORD next_roll, off_since;
} BotKnife;
static BotKnife s_bk[16];
static uint32_t s_bk_rng = 0x2545F491u;
static int s_bk_said, s_bk_said_reach, s_bk_said_probe;

static float bk_rand(void)
{
    s_bk_rng = s_bk_rng * 1664525u + 1013904223u;
    return (float)(s_bk_rng >> 8) / 16777216.0f;
}

static void bot_knife_forget(int p)
{
    if (p >= 0 && p < 16)
        memset(&s_bk[p], 0, sizeof s_bk[p]);
}

static void reach_set(uint32_t rec, int m, float v)
{
    MEMF(rec + 0x18u + 0xD8u * (uint32_t)m) = v;
}

static void bot_knife(int p, uint32_t c, uint32_t ctl)
{
    BotKnife *b = &s_bk[p];
    uint32_t inv = MEM32(ctl + 0x444u), ai = MEM32(BOTS_AI), dag = 0, other[3] = { 0, 0, 0 };
    int k, m, t, behind = 0, want, no = 0, gun = 0;
    float d = 1e9f;
    DWORD now = GetTickCount();
    if (!ptr_ok(inv) || !ptr_ok(ai))
        return;
    for (k = 0; k < 4; k++) {           /* the first four slots: what bot_choose_weapon picks from */
        uint32_t s = inv + 0x40u + 0x38u * (uint32_t)k, rec = MEM32(s + 0x1Cu), id = MEM32(s + 0x14u);
        if (!MEM8(s) || !ptr_ok(rec))
            continue;
        if (id == GG_DAGGER && !dag)
            dag = rec;
        else if (no < 3) {
            other[no++] = rec;
            gun |= id != GG_OPEN_HAND;
        }
    }
    if (!dag || !gun)
        return;                         /* the last stage: the Dagger alone, nothing to choose */
    if (dag != b->dag) {
        b->dag = dag;
        b->dag_reach = MEMF(dag + 0x18u);
        b->knife = 0;
        if (!s_bk_said_reach++)
            fprintf(stderr, "[GG] the Dagger's reach (the bots' knife rule): %.0f\n", b->dag_reach);
    }
    for (k = 0; k < no; k++)
        if (other[k] != b->other[k]) {
            b->other[k] = other[k];
            b->other_modes[k] = (int)MEM32(other[k] + 0x10u);
            if (b->other_modes[k] > MAX_MODES)
                b->other_modes[k] = MAX_MODES;
            for (m = 0; m < b->other_modes[k]; m++)
                b->other_reach[k][m] = MEMF(other[k] + 0x18u + 0xD8u * (uint32_t)m);
        }
    /* the attack target (bot state +0x6C, the one bot_choose_weapon measures to; -1 = none, and then it picks no
     * weapon at all) */
    t = (int8_t)MEM8(ai + 0x38u + BOT_AI_SIZE * (uint32_t)p + 0x6Cu);
    if (t != b->target) {
        b->target = t;
        b->knife = 0;
        b->next_roll = 0;
    }
    if (t >= 0 && t < 16 && t != p && char_of(t)) {
        uint32_t tc = char_of(t);
        float dx = MEMF(c + 0x78u) - MEMF(tc + 0x78u), dz = MEMF(c + 0x80u) - MEMF(tc + 0x80u);
        float h = MEMF(tc + 0x114u) * 0.017453293f;
        d = sqrtf(dx * dx + dz * dz);
        if (d > 1.0f)                   /* the bot's side of the target against its facing (sin h, cos h) */
            behind = (sinf(h) * dx + cosf(h) * dz) / d < cosf(KNIFE_BACK_DEG * 0.017453293f);
        if ((int16_t)MEM16(tc + 0x3AEu) <= 0)
            d = 1e9f;
    }
    if (b->knife)
        want = d <= KNIFE_KEEP_DIST;
    else {
        want = 0;
        if (d <= (behind ? KNIFE_BACK_DIST : KNIFE_FRONT_DIST) && (int32_t)(now - b->next_roll) >= 0) {
            b->next_roll = now + KNIFE_ROLL_MS;
            want = bk_rand() < (behind ? KNIFE_BACK_P : KNIFE_FRONT_P);
            if (want && s_bk_said++ < 80)
                fprintf(stderr, "[GG] bot %d takes the Dagger out: %s its target %d, %.0f away\n", p,
                        behind ? "behind" : "in front of", t, d);
        }
    }
    if (want || b->knife)
        b->off_since = now;
    else if (b->primed && MEM32(inv + 0x30u) == 0u && (int32_t)(now - b->off_since) > 1500) {
        uint32_t cur = MEM32(inv + 0x34u);
        if (cur < 4u && MEM32(inv + 0x40u + 0x38u * cur + 0x1Cu) == dag && !b->said_out && s_bk_said_probe++ < 30) {
            b->said_out = 1;            /* a probe: the knife in hand 1.5 s after the rule last let it (once a life) */
            fprintf(stderr, "[GG] bot %d has the Dagger in hand without the knife rule (its reach %.0f, attack "
                    "target %d %.0f away, %s)\n", p, MEMF(dag + 0x18u), t, d, behind ? "behind" : "in front");
        }
    }
    b->primed = 1;
    b->knife = want;
    reach_set(dag, 0, want ? b->dag_reach : 0.0f);
    for (k = 0; k < no; k++)
        for (m = 0; m < b->other_modes[k]; m++)
            reach_set(other[k], m, want ? 0.0f : b->other_reach[k][m]);
}

/* Every frame in Gun Game: lives not counted (unless a showdown), this machine's players' stages in the score field,
 * a living player whose stage changed gets the new weapons (weapons_rebuild), the bots' Dagger rule, and another
 * machine's player whose stage (heard in the score field, as the boards show it) differs from the one their weapons
 * here were built for gets them built again (each machine changes only its own players in the match; the others
 * built a remote player's weapons only at that player's spawn, so a kill's new weapon showed only after a death).
 * To-do 469 (2026-12-16): when the host leaves, its bots become the new host's own in the middle of the match: a
 * player another machine ran until now stays on the stage heard from it (the score field). Before, such a bot had
 * no stage here, was put on stage 1 and lost its weapon for everybody, its kills kept. */
static void gg_frame(void)
{
    int n = nplayers(), p;
    if (!s_showdown)
        MEM8(UNLIMITED) |= 1u;
    lives_off();                        /* (Dumbots fill the match's settings after its setup) */
    for (p = 0; p < n && p < 16; p++) {
        uint32_t c = char_of(p), ctl = ctl_of(c);
        if (!ctl)
            continue;
        if (!owned(p)) {
            int st;
            s_stage[p] = 0;             /* its machine keeps it */
            s_far |= 1u << p;
            st = stage_of(p);
            if (!s_built[p] || st == s_built[p])
                continue;
            if (gg_weapon(st) == gg_weapon(s_built[p]) && (st >= GG_STAGES) == (s_built[p] >= GG_STAGES))
                s_built[p] = st;        /* the same weapons (the Dagger alone at the end) */
            else
                weapons_rebuild(p, c, ctl);
            continue;
        }
        if (s_stage[p] < 1) {
            s_stage[p] = s_far >> p & 1u ? stage_of(p) : 1;
            if (s_far >> p & 1u)
                fprintf(stderr, "[GG] player %d is this machine's now: it goes on at stage %d\n", p, s_stage[p]);
        }
        s_far &= ~(1u << p);
        if ((int16_t)MEM16(KILLS + 0x2Cu * (uint32_t)p + 2u) != s_stage[p])
            MEM16(KILLS + 0x2Cu * (uint32_t)p + 2u) = (uint16_t)s_stage[p];
        if (s_rebuild >> p & 1u) {
            s_rebuild &= ~(1u << p);    /* done, or dead: the respawn builds the class anew */
            weapons_rebuild(p, c, ctl);
        }
        if (MEM32(ctl + 0xBCu) == 1u && MEM32(ctl + 0x204u) == 0u)
            bot_knife(p, c, ctl);
    }
}

/* ---- Gun Game: a class change while alive costs one weapon (to-do 456) ------------------------------------
 * The user (2026-12-13): "Make it so that when changing class while you are still alive, the player is
 * penalized/moved back one weapon. After choosing a class, have it say "If you change class while alive, you will go
 * down 1 gun" with a "Change Now" selection to respawn as the new class instantly, taking the gun reduction, or
 * "Nevermind" which brings them back to the class list." Their answer: on the first weapon no warning (Change Class as
 * now). The pause's class list asks for a change through 0x00296520 (eax 0x00862C40, ecx the local player, [esp+4]
 * the class; called from 0x001F86D1, ret 4); the change itself comes a frame later (0x001F874D: the class of the row
 * [0x00849858] then, the player sent to respawn as it). A living player of this machine past the first weapon who
 * picks another class than the one he plays ([0x00864EBF + local], the pause's own compare) gets the game's question
 * box of the pause's Quit? / Restart instead (0x0003C1E0 = the panels, 0x00232B60 with ebx = them and (the message,
 * the title, the A word, the B word, 0), ret 0x14; made again every frame it shows): A Change Now asks for the change
 * as the game would and takes one weapon off (the respawn builds the new class at that stage: no rebuild before it),
 * B Nevermind goes back to the class list. A dead player's pick is the game's as before (the class only). No menu
 * sounds from here (0x002431E0 from our C crashed the pause once: online_menus.c). */
#define CLASS_NOW    0x00864EBFu        /* s8 x2: each local player's class (the pause compares the pick with it) */
#define PAUSE_PLAYER 0x00776558u        /* u8: the local player who paused */
#define PAUSE_CURSOR 0x00849874u        /* the pause's cursor: 0x80 = the class list */
#define CLASS_ROW    0x00849858u        /* the class list's row (0 = Back) */
#define PAD_WORD     0x007761F0u        /* the pause's pad word: up 1, down 2, left 4, right 8, A 0x100, B 0x200 */
#define WORLD_STOP   0x007FA274u        /* u8: a Dumbots match's world stopped by the pause */
#define CC_KEYS      0x30Fu             /* up, down, left, right, A, B */
extern void sub_00296520(void);         /* the class list's change request (recomp_manual.c's wrapper) */
extern void sub_0003C1E0(void);         /* the panels (al = 0) */
extern void sub_00232B60(void);         /* the question box */

static int s_cc_open;                   /* the box is up */
static int s_cc_wait;                   /* Change Now asked: the class list's row kept until the change is made */
static uint32_t s_cc_go;                /* bit per player: Change Now's death under way, he respawns by himself */
static DWORD s_cc_go_at[16];
static uint32_t s_cc_local, s_cc_class, s_cc_row;
static uint8_t s_cc_world;
static DWORD s_cc_seen;

static int cc_player(void)
{
    return (int8_t)MEM8(LOCAL_IDX + s_cc_local);
}

int gm_class_pick(uint32_t local, uint32_t cls)
{
    int p, st;
    uint32_t ctl;
    if (!gm_gg() || local > 1u)
        return 0;
    p = (int8_t)MEM8(LOCAL_IDX + local);
    if (p < 0 || p >= 16 || !owned(p) || !(ctl = ctl_of(char_of(p))))
        return 0;
    st = stage_of(p);
    if (MEM32(ctl + 0x204u) != 0u       /* dead: the class only, as before (no warning, no loss) */
        || (int8_t)MEM8(CLASS_NOW + local) == (int8_t)cls      /* the class he plays: the game says no */
        || st <= 1 || st > GG_STAGES)  /* the first weapon: Change Class as now (the user's answer) */
        return 0;
    s_cc_open = 1;
    s_cc_wait = 0;
    s_cc_local = local;
    s_cc_class = cls;
    s_cc_row = MEM32(CLASS_ROW);
    s_cc_world = MEM8(WORLD_STOP);
    s_cc_seen = GetTickCount();
    fprintf(stderr, "[GG] player %d picks class %u while alive (stage %d): the warning box\n", p, cls, st);
    fflush(stderr);
    return 1;
}

static void cc_box_draw(void)
{
    const uint32_t msg = wstr_set(WS_CC_MSG, tr(N_("If you change class while alive, you will go down 1 gun")));
    const uint32_t title = wstr_set(WS_CC_TITLE, tr(N_("Change class")));
    const uint32_t yes = wstr_set(WS_CC_YES, tr(N_("Change Now")));
    const uint32_t no = wstr_set(WS_CC_NO, tr(N_("Nevermind")));
    Regs r;
    if (!msg || !title || !yes || !no)
        return;
    regs_save(&r);
    g_eax &= ~0xFFu;                    /* al = 0, as the pause's own call */
    sub_0003C1E0();
    if (ptr_ok(g_eax)) {
        g_ebx = g_eax;
        g_esp -= 4; MEM32(g_esp) = 0;
        g_esp -= 4; MEM32(g_esp) = no;
        g_esp -= 4; MEM32(g_esp) = yes;
        g_esp -= 4; MEM32(g_esp) = title;
        g_esp -= 4; MEM32(g_esp) = msg;
        g_esp -= 4; MEM32(g_esp) = 0;   /* the return address (its ret 0x14 takes the five) */
        sub_00232B60();
    }
    regs_load(&r);
}

static void cc_change_now(void)
{
    const int p = cc_player();
    const int st = stage_of(p);
    Regs r;
    s_cc_open = 0;
    regs_save(&r);
    g_eax = 0x00862C40u;
    g_ecx = s_cc_local;
    g_esp -= 4; MEM32(g_esp) = s_cc_class;
    g_esp -= 4; MEM32(g_esp) = 0;       /* not 0x001F86D6: our wrapper lets it through */
    sub_00296520();
    regs_load(&r);
    /* "respawn as the new class instantly" (the user; 2026-12-15: "Fix ... the gun game class change as well"): the
     * change is due now. Online the game makes the changer wait 5, 10, 15, then 20 s (table 0x006055E0 by the
     * changes so far, into the record's +0x18; only this machine's clock, the host asks for no wait). */
    if (p >= 0 && p < 16) {
        MEM32(KILLS + 0x2Cu * (uint32_t)p + 0x18u) = 0;
        s_cc_go |= 1u << p;
        s_cc_go_at[p] = GetTickCount();
    }
    if (MEM32(GAME_TYPE) == 1u)
        MEM8(WORLD_STOP) = 0;           /* as the pause after its request (0x001F86E3) */
    s_cc_wait = 1;
    s_cc_seen = GetTickCount();
    if (p >= 0 && p < 16) {
        stage_set(p, st - 1, "a class change while alive");
        s_rebuild &= ~(1u << p);        /* the respawn builds the new class's weapons at that stage */
    }
    fprintf(stderr, "[GG] player %d: Change Now (class %u)\n", p, s_cc_class);
    fflush(stderr);
}

/* Change Now's own death (follow_cam.c, gm_state_frame): 1 = player i of this machine goes straight on to his
 * respawn: no follow cam waiting for A, no respawn-point pane. Only while the class change's death is what he is dead
 * of (ctl +0x640, the old class; no other killer in +0x3A4: shot in between, he gets the usual screen). The kill takes its
 * countdown from how the body died (3 s for two of them): none here. */
int gm_class_respawn(int i)
{
    uint32_t ctl;
    if (i < 0 || i >= 16 || !(s_cc_go >> i & 1u))
        return 0;
    if (!gm_gg() || GetTickCount() - s_cc_go_at[i] > 15000u) {
        s_cc_go &= ~(1u << i);
        return 0;
    }
    ctl = ctl_of(char_of(i));
    if (!ctl || MEM32(ctl + 0x204u) != 2u)
        return 0;
    /* (+0x3A4: the killer's slot + 1; the change's own death writes his own, seen 2026-12-15) */
    if (!MEM32(ctl + 0x640u) || (MEM8(ctl + 0x3A4u) && MEM8(ctl + 0x3A4u) != (uint8_t)(i + 1))) {
        s_cc_go &= ~(1u << i);
        return 0;
    }
    MEM16(ctl + 0x212u) = 0;
    return 1;
}

void gm_pause_input(void)
{
    uint32_t w;
    int p;
    if (!s_cc_open && !s_cc_wait)
        return;
    p = cc_player();
    if (s_cc_wait) {                    /* until the change is made (the record's pending byte goes) */
        if (p >= 0 && p < 16 && MEM8(KILLS + 0x2Cu * (uint32_t)p + 0x1Cu) && GetTickCount() - s_cc_seen < 30000u
            && (MEM32(PAUSE_CURSOR) & 0x80u))
            MEM32(CLASS_ROW) = s_cc_row;
        else
            s_cc_wait = 0;
        return;
    }
    if (!gm_gg() || !(MEM32(PAUSE_CURSOR) & 0x80u) || MEM8(PAUSE_PLAYER) != s_cc_local
        || GetTickCount() - s_cc_seen > 500u || p < 0 || p >= 16 || !ctl_of(char_of(p))
        || MEM32(ctl_of(char_of(p)) + 0x204u) != 0u) {
        s_cc_open = 0;                  /* the pause closed, the list left or the player died: nothing taken */
        fprintf(stderr, "[GG] the class change warning closed (the pause or the player moved on)\n");
        return;
    }
    s_cc_seen = GetTickCount();
    w = MEM32(PAD_WORD);
    MEM32(PAD_WORD) = w & ~CC_KEYS;     /* the class list sees none of them */
    MEM32(CLASS_ROW) = s_cc_row;        /* its stick may have moved the row */
    MEM8(WORLD_STOP) = s_cc_world;      /* the pause's pick let the world run on: still stopped while asking */
    if (w & 0x100u) {
        cc_change_now();
        return;
    }
    if (w & 0x200u) {
        s_cc_open = 0;
        fprintf(stderr, "[GG] player %d: Nevermind (back to the class list)\n", p);
        return;
    }
    cc_box_draw();
}

/* ---- the Sinurator's flames for every class (to-do 449) ---------------------------------------------------
 * The user (2026-12-13): the Sinurator shows no flames and does no damage in Gun Game (only the Thermophile's works).
 * The flame stream's effect (type 15, made by the fire 0x0031D470 -> 0x0031D260 -> 0x000D0E00) runs its emitter
 * 0x000D1DB0 every frame; that tests the holder's class (inventory +8 == 3, the Thermophile) and returns 0 for any
 * other, so the effect is freed at once: no particles, and its hit pass 0x000D30F0 (the burn on the victim, from the
 * shooter's machine) never runs. In Gun Game the holder's class reads as the Thermophile for that one call while he
 * holds the Sinurator (movement state 0x5C); every machine runs it for its copy of the effect. */
static uint32_t s_flame_cls;

uint32_t gm_flame_begin(uint32_t eff)
{
    uint32_t data, chr, ctl, inv;
    if (!gm_gg() || !ptr_ok(eff) || !ptr_ok(data = MEM32(eff + 0x144u)) || !ptr_ok(chr = MEM32(data + 4u))
        || !(ctl = ctl_of(chr)) || !ptr_ok(inv = MEM32(ctl + 0x444u)))
        return 0;
    if (MEM32(ctl + 0xA0u) != 0x5Cu || MEM32(inv + 8u) == 3u)
        return 0;
    s_flame_cls = MEM32(inv + 8u);
    MEM32(inv + 8u) = 3u;
    return inv;
}

void gm_flame_end(uint32_t token)
{
    if (token)
        MEM32(token + 8u) = s_flame_cls;
}

/* ---- spawn spots of our own (the user 2026-12-13: 16 a map, spread out) --------------------------- */

typedef struct { float p[3]; uint8_t yaw; int game; } Cand;

static Cand s_spot[NSPOTS];
static int s_nspots;
static uint32_t s_spots_level = 0xFFFFFFFFu;
static int s_spots_nodes = -1;

/* The nearest of the game's open spawn points to p (for the fade's spawn camera and the game's own records). */
static int nearest_game_point(const float p[3])
{
    uint32_t tab = MEM32(SPAWNS);
    int n = (int)MEM32(NSPAWNS), k, best = -1;
    float bd = 0.0f;
    if (!ptr_ok(tab) || n <= 0)
        return -1;
    if (n > 127)
        n = 127;
    for (k = 0; k < n; k++) {
        uint32_t rec = tab + 0x18u * (uint32_t)k;
        float dx, dy, dz, d;
        if ((MEM8(rec + 0x17u) & 0x7Fu) > 2u)
            continue;
        dx = (float)(int16_t)MEM16(rec) - p[0];
        dy = (float)(int16_t)MEM16(rec + 2u) - p[1];
        dz = (float)(int16_t)MEM16(rec + 4u) - p[2];
        d = dx * dx + dy * dy + dz * dz;
        if (best < 0 || d < bd) {
            best = k;
            bd = d;
        }
    }
    return best;
}

/* Places no spot goes, by level (the first shots, 2026-12-13): Beach Dead's sea (route nodes reach into the water,
 * where the landing craft's players wade: two spots had the player swimming) and T.M.S. Spamono's two base cores (a
 * room with red lasers that killed a player of the other side at once). A node below `y_min` is left out. */
static const struct { uint32_t level; float y_min; } k_spot_floor[] = {
    { 75u, -150.0f },                   /* Beach Dead (mpstart map 0): the sea at y -170 .. -175, the beach -125 */
    { 81u, -50.0f },                    /* T.M.S. Spamono (map 6): the base cores at y -105, the rest 33 .. 144 */
};

int conker_CamWallRay(const float from[3], float to[3]);

/* Ground under p (a node sits 1-30 above it): the camera's wall test straight down. 1 = found, or no camera to ask. */
static int ground_under(const float p[3])
{
    float from[3], to[3];
    if (!ptr_ok(MEM32(CAMS)))
        return 1;
    from[0] = p[0]; from[1] = p[1] + 40.0f; from[2] = p[2];
    to[0] = p[0]; to[1] = p[1] - 120.0f; to[2] = p[2];
    return conker_CamWallRay(from, to);
}

/* Spots that face the map's middle, by level: above `y_min` (the user 2026-12-13: "For four towers, this map is a
 * circular arena with a wall you can stand on ... some that have you on the wall, facing the outside of the arena. For
 * those, can you adjust them so they are facing towards the center?"; the map is The Ditch, level 82, as the user then
 * said). */
static const struct { uint32_t level; float y_min; } k_spot_face_mid[] = {
    { 82u, 800.0f },                    /* the arena's wall top at y 925 .. 935, the floor below 170 */
};

/* Headings picked by eye, by level and spot position (within 50): where the camera's wall test cannot see what is in
 * front (railings, barbed wire, lava, low edges: the second rule's shots, 2026-12-13), a spot's heading was chosen from
 * eight shots of it (`ffaspots go <n> <heading>`, `_work\ffa_spots5\`). Degrees, +0x114's way (x sin, z cos). */
static const struct { uint32_t level; float x, z, heading; } k_spot_heading[] = {
    { 75u, -1001.0f, 16442.0f, 176.0f },    /* Beach Dead s00: out of the landing craft (moved: k_spot_move); the user's
                                                shot looks 174, walking straight out stuck at the ramp at times there */
    { 78u, -4165.0f, -4565.0f, 97.0f },     /* A Bridge Too Narrow s04: left of the crevasse (the user's shot) */
    { 75u, 3745.0f, 4435.0f, 180.0f },      /* Beach Dead s02: down the trench path (barbed wire beside it) */
    { 75u, 2778.0f, 12645.0f, 180.0f },     /* s06: up the beach to the fortress */
    { 75u, -3465.0f, 4305.0f, 135.0f },     /* s07: rock behind, long view to the fortress */
    { 75u, -2147.0f, 12864.0f, 135.0f },    /* s10: up the beach */
    { 75u, 138.0f, -1076.0f, 90.0f },       /* s13: the longer way down the wooden trench */
    { 76u, 1216.0f, -2490.0f, 315.0f },     /* Fortress Deux s04: across the courtyard, wall behind */
    { 77u, -8360.0f, 5026.0f, 135.0f },     /* Castle von Tedistein s00: to the castle, tower wall behind */
    { 77u, -5775.0f, 4001.0f, 315.0f },     /* s05: boxed in; the most open floor */
    { 77u, -2960.0f, -1827.0f, 225.0f },    /* s06: wedged against a pillar; the least bad */
    { 77u, -7288.0f, 4295.0f, 90.0f },      /* s11: along the walkway */
    { 77u, -2407.0f, -1069.0f, 90.0f },     /* s12: a tower top ringed by blocks; the least bad */
    { 77u, -6955.0f, 4867.0f, 90.0f },      /* s14: up the ramp */
    { 79u, 2225.0f, 1823.0f, 225.0f },      /* Three Towers s05: up the bank, away from the lava */
    { 79u, -2184.0f, -2261.0f, 0.0f },      /* s07: up the canyon, away from the lava */
    { 79u, 1405.0f, -1970.0f, 315.0f },     /* s08: along the walkway, not off the platform's edge */
    { 79u, -9522.0f, -11414.0f, 90.0f },    /* s10: across the vehicle pad, rock behind */
    { 79u, 10803.0f, -654.0f, 315.0f },     /* s12: open floor, rock wall behind */
    { 79u, 6617.0f, 1330.0f, 270.0f },      /* s13: down the walkway to the tower */
    { 80u, -2164.0f, -3692.0f, 315.0f },    /* Doon s00: down the corridor */
    { 80u, 2991.0f, -2533.0f, 315.0f },     /* s08: the open room */
    { 80u, -273.0f, 15156.0f, 90.0f },      /* s09: across the plaza */
    { 80u, -1197.0f, 9272.0f, 0.0f },       /* s12: toward the town, metal wall behind */
    { 80u, 2556.0f, 8175.0f, 270.0f },      /* s13: over a low wall, long view */
    { 80u, 6114.0f, 6845.0f, 135.0f },      /* s14: beside a turret; the open floor */
    { 82u, 3210.0f, 3231.0f, 270.0f },      /* The Ditch s05: along the wall top (a block on the way to the middle) */
    { 82u, -3205.0f, -3256.0f, 90.0f },     /* s06: along the wall top (the same) */
};

/* Spots whose player starts beside the route node they were made from, by level and the node's place (within 50): the
 * user's check of every spot (2026-12-18, the console's `spawns`): "move beach dead spot 1 to -962 -60 15914 so its in the
 * boat instead of on top of it"; "Fort Deux: Lower the spot slightly so there is no longer a drop". Only where the player
 * is put: the other spots are still spread out from the node's own place, so none of them changes. */
static const struct { uint32_t level; float x, z, to[3]; } k_spot_move[] = {
    { 75u, -1001.0f, 16442.0f, { -962.0f, -60.0f, 15914.0f } },     /* Beach Dead s00: on the craft's deck */
    { 76u, 5693.0f, 3397.0f, { 5693.0f, 2812.0f, 3397.0f } },       /* Fortress Deux s03: was 95 above the slope */
};

/* The map's own spawn points that faced a wall, by level and place: the heading instead (degrees, as above), in every
 * mode (the user 2026-12-18: "Spots 17, 18, 19, 25, and 30 all spawn you facing directly into the wall ... The spots
 * don't need to move, the character just needs to be rotated"; the angles are those of the user's screenshots). */
static const struct { uint32_t level; int16_t x, y, z; float heading; } k_point_heading[] = {
    { 79u, 1246, -44, -1409, 143.0f },      /* Three Towers, TowerCentral (`spawns` 17) */
    { 79u, 1579, -44, -1975, 325.0f },      /* TowerCentral (18) */
    { 79u, 10340, 235, -290, 205.0f },      /* TowerBeta (19) */
    { 79u, -6302, 557, -293, 90.0f },       /* TowerAlpha (25) */
    { 79u, 6459, -860, 5610, 125.0f },      /* Artifact (30) */
};

static uint8_t heading_yaw(float h)     /* degrees -> a spawn's yaw byte (SPAWN_YAW_90) */
{
    h = fmodf(h - SPAWN_YAW_90 + 720.0f, 360.0f);
    return (uint8_t)((int)(h * 256.0f / 360.0f + 0.5f) & 0xFF);
}

/* Their yaw bytes written into the level's own records (+7), so every reader turns: asked before the game picks a spawn
 * (a match's first player comes before our first frame) and every frame. */
void gm_points_turn(void)
{
    const uint32_t level = MEM32(LEVEL_NOW), tab = MEM32(SPAWNS);
    const int n = (int)MEM32(NSPAWNS);
    int i, k;
    if (!MEM8(MP_FLAG) || !ptr_ok(tab) || n <= 0 || n > 127)
        return;
    for (i = 0; i < (int)(sizeof k_point_heading / sizeof k_point_heading[0]); i++) {
        if (k_point_heading[i].level != level)
            continue;
        for (k = 0; k < n; k++) {
            const uint32_t rec = tab + 0x18u * (uint32_t)k;
            if ((int16_t)MEM16(rec) == k_point_heading[i].x && (int16_t)MEM16(rec + 2u) == k_point_heading[i].y
                && (int16_t)MEM16(rec + 4u) == k_point_heading[i].z)
                MEM8(rec + 7u) = heading_yaw(k_point_heading[i].heading);
        }
    }
}

#define HEAD_RAY  2000.0f               /* how far the view tests look */

/* The open distance from p along heading h (degrees, +0x114's way: x sin, z cos) at eye height, up to HEAD_RAY. */
static float view_open(const float p[3], float h)
{
    float from[3], to[3];
    from[0] = p[0]; from[1] = p[1] + 60.0f; from[2] = p[2];
    to[0] = p[0] + HEAD_RAY * sinf(h * 0.017453292f);
    to[1] = from[1];
    to[2] = p[2] + HEAD_RAY * cosf(h * 0.017453292f);
    if (!conker_CamWallRay(from, to))
        return HEAD_RAY;
    return sqrtf((to[0] - from[0]) * (to[0] - from[0]) + (to[2] - from[2]) * (to[2] - from[2]));
}

/* The way a spawn at p faces (the user 2026-12-13, after the first spot shots: "Can these be adjusted so the players
 * back is to the wall? ... In situations where the player is in a hall/narrow passage, make it so they are looking down
 * one direction of the passage"): of 16 headings, each scored by the open view ahead (up to HEAD_RAY), a wall close
 * behind (up to HEAD_RAY / 2 more: the back covered; in a passage the view along it still wins over its sides), ground
 * 250 ahead (else -800: not facing off a ledge) and the map's middle (heading `mid`, up to 300: near-ties, open
 * ground). `mid` itself with no camera to ask. Degrees. */
static float open_heading(const float p[3], float mid)
{
    float best = mid, bests = -1e9f, d[16];
    int k;
    if (!ptr_ok(MEM32(CAMS)))
        return mid;
    for (k = 0; k < 16; k++)
        d[k] = view_open(p, (float)k * 22.5f);
    for (k = 0; k < 16; k++) {
        float h = (float)k * 22.5f, s, diff, q[3];
        s = d[k] + 0.5f * (HEAD_RAY - d[(k + 8) & 15]);
        if (d[k] > 300.0f) {
            q[0] = p[0] + 250.0f * sinf(h * 0.017453292f);
            q[1] = p[1];
            q[2] = p[2] + 250.0f * cosf(h * 0.017453292f);
            if (!ground_under(q))
                s -= 800.0f;
        }
        diff = fabsf(fmodf(h - mid + 540.0f, 360.0f) - 180.0f);
        s += 300.0f * cosf(diff * 0.017453292f);
        if (s > bests) {
            bests = s;
            best = h;
        }
    }
    return best;
}

/* The map's 16 spots, worked out from the bots' route nodes (the same on every machine: the same map): plain ground
 * nodes (kind 0) with two or more ordinary links (not a cable or a drop), the wider lanes first when there are
 * enough, none in the places above, ground under each; the first the node farthest from the nodes' middle, then each
 * the node farthest from every spot chosen so far (spread over the whole map). Each faces as open_heading picks (or the
 * map's middle, k_spot_face_mid). None when the map has no routes (the game's points then). */
static void spots_make(void)
{
    uint32_t tab = MEM32(ROUTES);
    int n = (int16_t)MEM16(NROUTES), i, k, ncand = 0, wide = 0, use_wide, no_ground = 0;
    static int cand[1024];
    static float mind[1024];
    float cx = 0.0f, cy = 0.0f, cz = 0.0f;

    s_nspots = 0;
    s_spots_level = MEM32(LEVEL_NOW);
    s_spots_nodes = n;
    if (!ptr_ok(tab) || n <= 0)
        return;
    if (n > 1024)
        n = 1024;
    for (use_wide = 1; use_wide >= 0; use_wide--) {
        ncand = 0;
        for (i = 0; i < n; i++) {
            uint32_t nd = tab + 0x38u * (uint32_t)i;
            int links = 0, f, low = 0;
            if (MEM8(nd + 0x33u) != 0u)
                continue;
            for (f = 0; f < (int)(sizeof k_spot_floor / sizeof k_spot_floor[0]); f++)
                if (k_spot_floor[f].level == s_spots_level && MEMF(nd + 4u) < k_spot_floor[f].y_min)
                    low = 1;
            if (low)
                continue;
            for (k = 0; k < 8; k++)
                if (MEM16(nd + 0x12u + 4u * (uint32_t)k) != 0xFFFFu
                    && open_fields_link_was(i, k, MEM16(nd + 0x14u + 4u * (uint32_t)k)) == 0u)
                    links++;
            if (links < 2)
                continue;
            if (use_wide && MEMF(nd + 0xCu) < 40.0f)
                continue;
            cand[ncand++] = i;
        }
        if (use_wide)
            wide = ncand;
        if (ncand >= NSPOTS * 2)
            break;
    }
    if (ncand < NSPOTS) {
        fprintf(stderr, "[FFA] spots: only %d usable route nodes of %d on level %u: the game's spawn points\n",
                ncand, n, s_spots_level);
        return;
    }
    for (i = 0; i < ncand; i++) {
        uint32_t nd = tab + 0x38u * (uint32_t)cand[i];
        cx += MEMF(nd); cy += MEMF(nd + 4u); cz += MEMF(nd + 8u);
    }
    cx /= (float)ncand; cy /= (float)ncand; cz /= (float)ncand;
    for (i = 0; i < ncand; i++)
        mind[i] = 1e30f;
    {   /* the first: farthest from the middle */
        float best = -1.0f;
        int bi = 0;
        for (i = 0; i < ncand; i++) {
            uint32_t nd = tab + 0x38u * (uint32_t)cand[i];
            float dx = MEMF(nd) - cx, dy = MEMF(nd + 4u) - cy, dz = MEMF(nd + 8u) - cz;
            float d = dx * dx + dy * dy + dz * dz;
            if (d > best) {
                best = d;
                bi = i;
            }
        }
        k = bi;
    }
    for (;;) {
        uint32_t nd = tab + 0x38u * (uint32_t)cand[k];
        float p[3], h, best = -1.0f;
        int bi = -1;
        p[0] = MEMF(nd);
        p[1] = MEMF(nd + 4u);
        p[2] = MEMF(nd + 8u);
        if (!ground_under(p)) {
            no_ground++;
            mind[k] = -1.0f;            /* never chosen (water, a pit) */
        } else {
            Cand *s = &s_spot[s_nspots++];
            float mid = atan2f(cx - p[0], cz - p[2]) * 57.29578f;
            int f, face_mid = 0;
            memcpy(s->p, p, sizeof p);
            for (f = 0; f < (int)(sizeof k_spot_face_mid / sizeof k_spot_face_mid[0]); f++)
                if (k_spot_face_mid[f].level == s_spots_level && p[1] > k_spot_face_mid[f].y_min)
                    face_mid = 1;
            h = face_mid ? mid : open_heading(p, mid);
            for (f = 0; f < (int)(sizeof k_spot_heading / sizeof k_spot_heading[0]); f++) {
                float dx = p[0] - k_spot_heading[f].x, dz = p[2] - k_spot_heading[f].z;
                if (k_spot_heading[f].level == s_spots_level && dx * dx + dz * dz < 2500.0f)
                    h = k_spot_heading[f].heading;
            }
            s->yaw = heading_yaw(h);
            for (f = 0; f < (int)(sizeof k_spot_move / sizeof k_spot_move[0]); f++) {
                float dx = p[0] - k_spot_move[f].x, dz = p[2] - k_spot_move[f].z;
                if (k_spot_move[f].level == s_spots_level && dx * dx + dz * dz < 2500.0f)
                    memcpy(s->p, k_spot_move[f].to, sizeof s->p);
            }
            s->game = nearest_game_point(s->p);
            if (s_nspots >= NSPOTS)
                break;
            for (i = 0; i < ncand; i++) {
                uint32_t q = tab + 0x38u * (uint32_t)cand[i];
                float ex = MEMF(q) - p[0], ey = MEMF(q + 4u) - p[1], ez = MEMF(q + 8u) - p[2];
                float d = ex * ex + ey * ey + ez * ez;
                if (mind[i] >= 0.0f && d < mind[i])
                    mind[i] = d;
            }
        }
        for (i = 0; i < ncand; i++)     /* the next: farthest from every spot so far */
            if (mind[i] > best) {
                best = mind[i];
                bi = i;
            }
        if (bi < 0 || best <= 1.0f)
            break;
        k = bi;
    }
    fprintf(stderr, "[FFA] spots: %d made on level %u from %d route nodes (%d usable, %d wide, %d with no ground "
            "under them left out)\n", s_nspots, s_spots_level, n, ncand, wide, no_ground);
    for (i = 0; i < s_nspots; i++)
        fprintf(stderr, "[FFA] spot %d: %.0f %.0f %.0f yaw %u (game point %d)\n", i, s_spot[i].p[0], s_spot[i].p[1],
                s_spot[i].p[2], s_spot[i].yaw, s_spot[i].game);
}

/* Made again when the level or its route count changes: a map's routes may come in after the first players are
 * placed (the test of 2026-12-13: a 3-bot match had none at its start, then 526). */
static void spots_check(void)
{
    if (MEM32(LEVEL_NOW) != s_spots_level || (int16_t)MEM16(NROUTES) != s_spots_nodes)
        spots_make();
}

/* The candidates: our spots (0 .. s_nspots - 1), then the game's open points (s_nspots + k). */
static int ncands(void)
{
    int n = (int)MEM32(NSPAWNS);
    spots_check();
    if (!ptr_ok(MEM32(SPAWNS)) || n < 0)
        n = 0;
    if (n > MAX_CANDS - s_nspots)
        n = MAX_CANDS - s_nspots;
    return s_nspots + n;
}

static int cand_get(int c, Cand *out)
{
    uint32_t rec;
    if (c < 0)
        return 0;
    if (c < s_nspots) {
        *out = s_spot[c];
        return 1;
    }
    c -= s_nspots;
    if (c >= (int)MEM32(NSPAWNS) || !ptr_ok(MEM32(SPAWNS)) || c > 127)
        return 0;
    rec = MEM32(SPAWNS) + 0x18u * (uint32_t)c;
    if ((MEM8(rec + 0x17u) & 0x7Fu) > 2u)
        return 0;                       /* closed */
    out->p[0] = (float)(int16_t)MEM16(rec);
    out->p[1] = (float)(int16_t)MEM16(rec + 2u);
    out->p[2] = (float)(int16_t)MEM16(rec + 4u);
    out->yaw = MEM8(rec + 7u);
    out->game = c;
    return 1;
}

int gm_spot_count(void)
{
    return s_nspots;
}

uint8_t gm_spot_yaw(int n)
{
    return n >= 0 && n < s_nspots ? s_spot[n].yaw : 0;
}

/* The map's own spawn points (the records at [0x0084A220], their names 0x20 bytes each at [0x0084A224]). */
#define SPAWN_NAMES 0x0084A224u

int gm_point_count(void)
{
    const int n = (int)MEM32(NSPAWNS);
    return !ptr_ok(MEM32(SPAWNS)) || n < 0 ? 0 : n > 127 ? 127 : n;
}

int gm_point_get(int n, float p[3], float *heading, uint8_t *yaw, int *side, char *name, size_t size)
{
    const uint32_t names = MEM32(SPAWN_NAMES);
    uint32_t rec;
    size_t i;
    if (n < 0 || n >= gm_point_count())
        return 0;
    rec = MEM32(SPAWNS) + 0x18u * (uint32_t)n;
    p[0] = (float)(int16_t)MEM16(rec);
    p[1] = (float)(int16_t)MEM16(rec + 2u);
    p[2] = (float)(int16_t)MEM16(rec + 4u);
    *yaw = MEM8(rec + 7u);
    *heading = fmodf((float)*yaw * 360.0f / 256.0f + SPAWN_YAW_90, 360.0f);
    *side = (int)(MEM8(rec + 0x17u) & 0x7Fu);
    for (i = 0; i + 1 < size && i < 0x20u && ptr_ok(names); i++)
        if (!(name[i] = (char)MEM8(names + 0x20u * (uint32_t)n + (uint32_t)i)))
            break;
    name[i] = 0;
    return 1;
}

int gm_spot_get(int n, float *x, float *y, float *z, float *heading)
{
    if (n < 0 || n >= s_nspots)
        return 0;
    *x = s_spot[n].p[0];
    *y = s_spot[n].p[1];
    *z = s_spot[n].p[2];
    *heading = fmodf((float)s_spot[n].yaw * 360.0f / 256.0f + SPAWN_YAW_90, 360.0f);   /* as a spawn there faces */
    return 1;
}

void gm_spots_redo(void)
{
    s_spots_level = 0xFFFFFFFFu;        /* the game thread makes them again at its next frame */
}

/* A local player's character at p for this frame, facing as a spawn with that yaw byte faces: the writes of
 * debug_tools.c's tp and of gm_spot_go below (the place alone undone by the player's next step: a few frames in a row). */
static void char_place(uint32_t c, const float p[3], uint8_t yaw)
{
    const uint32_t ctl = ctl_of(c);
    const uint16_t a = (uint16_t)(yaw << 8);
    uint32_t view;
    if (!c || !ctl)
        return;
    MEMF(c + 0x78u) = MEMF(c + 0x30u) = p[0];
    MEMF(c + 0x7Cu) = MEMF(c + 0x34u) = p[1];
    MEMF(c + 0x80u) = MEMF(c + 0x38u) = p[2];
    MEMF(c + 0xD0u) = 0.0f;             /* the speeds, and a fall starts here */
    MEMF(c + 0xDCu) = 0.0f;
    MEMF(c + 0x110u) = 0.0f;
    MEMF(c + 0x3B8u) = p[1];
    MEM16(c + 0x170u) = a;
    MEM16(c + 0x172u) = a;
    MEM16(c + 0x174u) = a;
    MEMF(c + 0x114u) = (float)(int16_t)(uint16_t)(a + 0x4000u) * 0.005493164f;
    if (ptr_ok(view = MEM32(ctl + 0x4D4u)))
        MEMF(view + 4u) = fmodf((float)yaw * 360.0f / 256.0f + SPAWN_YAW_90, 360.0f);
}

/* Player 1 (spawn_tour.c). */
void gm_place_player(const float p[3], uint8_t yaw)
{
    char_place(char_of((int8_t)MEM8(LOCAL_IDX)), p, yaw);
}

/* Where player 1 looks now (degrees, as a spawn's heading), -1 = nobody to ask; a heading's yaw byte. */
float gm_player_looks(void)
{
    const uint32_t ctl = ctl_of(char_of((int8_t)MEM8(LOCAL_IDX)));
    uint32_t view;
    if (!ctl || !ptr_ok(view = MEM32(ctl + 0x4D4u)))
        return -1.0f;
    return fmodf(fmodf(MEMF(view + 4u), 360.0f) + 360.0f, 360.0f);
}

uint8_t gm_heading_yaw(float heading)
{
    return heading_yaw(heading);
}

/* ffaspots go: player 1 at spot n, facing as a spawn there would: the heading written as char_place_at_spawn_point
 * (0x002B7380) writes it (the angle words +0x170..+0x174, the heading +0x114 and the controller's copy). The first
 * build wrote +0x114 alone, which the angle words put back: the spot shots showed no spawn's facing. `face` >= 0: that
 * heading instead (degrees; the shots that pick a spot's heading by eye, k_spot_heading). */
int gm_spot_go(int n, float face)
{
    float x, y, z, h;
    int i = (int8_t)MEM8(LOCAL_IDX);
    uint32_t c = char_of(i), ctl, view;
    uint16_t a;
    if (!gm_spot_get(n, &x, &y, &z, &h) || !c)
        return 0;
    conker_Teleport(x, y, z);
    a = (uint16_t)(s_spot[n].yaw << 8);
    if (face >= 0.0f) {
        h = face;
        a = (uint16_t)((int)lrintf(fmodf(face - SPAWN_YAW_90 + 360.0f, 360.0f) * 256.0f / 360.0f) << 8);
    }
    MEM16(c + 0x170u) = a;
    MEM16(c + 0x172u) = a;
    MEM16(c + 0x174u) = a;
    MEMF(c + 0x114u) = (float)(int16_t)(uint16_t)(a + 0x4000u) * 0.005493164f;
    ctl = ctl_of(c);
    if (ctl && ptr_ok(view = MEM32(ctl + 0x4D4u)))
        MEMF(view + 4u) = h;
    return 1;
}

/* ---- spawns ----------------------------------------------------------------------------------- */

static uint32_t s_rand = 0x2545F491u;
static uint32_t rnd(void)
{
    if (s_rand == 0x2545F491u)
        s_rand ^= GetTickCount();
    s_rand ^= s_rand << 13;
    s_rand ^= s_rand >> 17;
    s_rand ^= s_rand << 5;
    return s_rand;
}

static DWORD s_given_at[MAX_CANDS];     /* when each candidate was handed out */
static int s_pick[16];                  /* a dead player's candidate, picked when its respawn started */
static Cand s_pick_c[16];
static DWORD s_pick_at[16];
static float s_start_pos[16][3];        /* players placed in this match start (none living yet) */
static int s_start_idx[16], s_start_k[16];      /* ... whose, at which candidate */
static int s_nstart;
static DWORD s_start_at;
static int s_spawn_lines;

static int alive(int i, int self)
{
    uint32_t c = char_of(i), ctl = ctl_of(c);
    return i != self && is_player(c) && ctl && MEM32(ctl + 0x204u) == 0u && (int16_t)MEM16(c + 0x3AEu) > 0
        && !(MEM32(OUT_IN) >> i & 1u);
}

static float dist3(const float a[3], const float b[3])
{
    float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

/* The nearest living player (or player placed in this start) to p, -1 none; `skip` a slot left out. */
static float nearest(const float p[3], int self, int start)
{
    float best = -1.0f, d;
    int n, i;
    if (start) {
        for (i = 0; i < s_nstart; i++) {
            d = dist3(s_start_pos[i], p);
            if (best < 0.0f || d < best)
                best = d;
        }
        return best;
    }
    n = nplayers();
    for (i = 0; i < n; i++) {
        uint32_t c;
        float q[3];
        if (!alive(i, self))
            continue;
        c = char_of(i);
        q[0] = MEMF(c + 0x78u); q[1] = MEMF(c + 0x7Cu); q[2] = MEMF(c + 0x80u);
        d = dist3(q, p);
        if (best < 0.0f || d < best)
            best = d;
    }
    return best;
}

/* How many players this match start already put at p (within 100 units). */
static int crowd_at(const float p[3])
{
    int i, c = 0;
    for (i = 0; i < s_nstart; i++)
        if (dist3(s_start_pos[i], p) < 100.0f)
            c++;
    return c;
}

/* A candidate for player `self`, far from every living player: a random one among those past SPAWN_FAR, else the
 * farthest (ties at random). At a match's start (nobody living yet) only our 16 spots count (the game's points when
 * the map has none), the players placed so far count instead of the living, and the spot holding the fewest of them
 * comes first. A candidate handed out in the last SPAWN_REUSE_MS (or in `taken`) counts as one more there. -1 none. */
static int pick_spawn(int self, int start, float *dist, const uint8_t *taken)
{
    int n = ncands(), k, nfar = 0, nbest = 0, bestc = 0x7FFFFFFF;
    int far_list[MAX_CANDS], best_list[MAX_CANDS];
    float bestd = -2.0f, dk[MAX_CANDS];
    DWORD now = GetTickCount();
    for (k = 0; k < n; k++) {
        Cand cd;
        int fresh, c;
        float d;
        dk[k] = -1.0f;
        if (start && s_nspots > 0 && k >= s_nspots)
            break;
        if (!cand_get(k, &cd))
            continue;
        fresh = (s_given_at[k] && now - s_given_at[k] < SPAWN_REUSE_MS) || (taken && taken[k]);
        d = nearest(cd.p, self, start);
        if (d < 0.0f)
            d = 1e9f;                   /* nobody living: any point */
        dk[k] = d;
        if (d >= SPAWN_FAR && !fresh)
            far_list[nfar++] = k;
        c = (start ? crowd_at(cd.p) : 0) + (fresh ? 1 : 0);
        if (c < bestc || (c == bestc && d > bestd + 1.0f)) {
            bestc = c;
            bestd = d;
            nbest = 0;
        }
        if (c == bestc && d >= bestd - 1.0f)
            best_list[nbest++] = k;
    }
    if (nfar > 0 && !start) {
        k = far_list[rnd() % (uint32_t)nfar];
        *dist = dk[k];
        return k;
    }
    if (nbest <= 0)
        return -1;
    k = best_list[rnd() % (uint32_t)nbest];
    *dist = dk[k];
    return k;
}

/* Online: where the host put each player's next spawn (gm_rules_fill_ext), by network key. */
typedef struct { uint16_t id; uint8_t j, used; Cand c; } Plan;
static Plan s_plan[16];                 /* the host's: made every PLAN_MS; a joiner's: as heard */
static int s_nplan;
static DWORD s_plan_at;                 /* a joiner: when the host's plan was heard */

static void joiner_rx(void);

static int plan_for(int slot, Cand *out)
{
    uint16_t id;
    uint8_t j;
    int i;
    if (!joiner() || !s_plan_at || GetTickCount() - s_plan_at > PLAN_FRESH_MS || !key_of(slot, &id, &j))
        return 0;
    for (i = 0; i < s_nplan; i++)
        if (s_plan[i].used && s_plan[i].id == id && s_plan[i].j == j) {
            *out = s_plan[i].c;
            return 1;
        }
    return 0;
}

/* The session's human players by network key, this machine's and every other machine's (the lobby's player list, which is
 * complete before the map loads). Read as the game counts them (0x00289250): the local players' bits [0x0086E980]; each
 * machine's (0x00864EC8, 0xA50 each) at +0x758, but for one refused, leaving or removed (+0x754 = 1 / 3 / 4). */
#define LOCAL_MASK   0x0086E980u        /* u8: bit j = local player j signed in */
#define OWN_UID      0x0086E9A0u        /* s16: this machine's id, -2 = the host, -1 in a key (0x00289590) */
#define MACHINES     0x00864EC8u
#define MACHINE_SIZE 0xA50u
#define MACHINE_N    0x00864EC1u        /* s8 */

static int human_keys(uint32_t keys[16])
{
    const int nm = (int8_t)MEM8(MACHINE_N);
    int16_t own = (int16_t)MEM16(OWN_UID);
    int n = 0, m, j;
    if (own == -2)
        own = -1;
    for (j = 0; j < 2; j++)
        if ((MEM8(LOCAL_MASK) >> j & 1u) || (j == 1 && MEM8(TWO_LOCAL)))
            keys[n++] = (uint32_t)(uint16_t)own << 8 | (uint32_t)j;
    for (m = 0; m < nm && m < 15; m++) {
        const uint32_t e = MACHINES + MACHINE_SIZE * (uint32_t)m, st = MEM32(e + 0x754u);
        if (st == 1u || st == 3u || st == 4u)
            continue;
        for (j = 0; j < 2 && n < 16; j++)
            if (MEM8(e + 0x758u) >> j & 1u)
                keys[n++] = (uint32_t)MEM16(e + 0x9D8u) << 8 | (uint32_t)j;
    }
    return n;
}

/* Online match start: each player's place in an order that is the same on every machine, which is the spot it takes: the
 * humans by network key, then the host's bots by slot (a bot has no key yet at that moment; without a place here it took
 * the spot farthest from the players placed so far: the joiner's, whom the host doesn't see yet). Until 2026-12-18 it
 * counted the characters there so far: at that moment a machine has only its own player's (the host also its bots'), so
 * the host's and every joiner's player took spot 0, and the joiner's was moved away a moment later (the user: "Also please
 * fix the both players spawning in the same spot bug, I did notice this with the broken spawns when playing online").
 * *humans = how many there are. -1 = unknown. */
static int start_rank(int slot, int *humans)
{
    uint32_t keys[16], mine;
    uint16_t id;
    uint8_t j;
    int nh = human_keys(keys), i, r = 0, listed = 0;
    *humans = nh;
    if (MEM8(SLOT_KIND + (uint32_t)slot) == 0xFDu) {
        for (i = 0; i < slot; i++)
            r += MEM8(SLOT_KIND + (uint32_t)i) == 0xFDu;
        return nh + r;
    }
    if (!key_of(slot, &id, &j))
        return -1;
    mine = (uint32_t)id << 8 | j;
    for (i = 0; i < nh; i++) {
        r += keys[i] < mine;
        listed |= keys[i] == mine;
    }
    return listed ? r : -1;
}

/* mp_spawn_point_get (cdecl: [esp+4] the character's index, [esp+8] s16[3] position out, [esp+0xC] f32[3] camera
 * out, [esp+0x10] pitch out, [esp+0x14] yaw out, [esp+0x18] / [esp+0x1C] two more): after the game's pick, a player
 * of this machine (or a bot it runs) gets our candidate instead. One place for the match's start, every respawn of a
 * human here and every bot's. */
void gm_spawn_point(uint32_t sp, uint32_t gen_ret)
{
    uint32_t tab = MEM32(SPAWNS), c, ctl, pos, cam, p;
    int idx, k = -1, start, gp, from_plan = 0, rank = -1, humans = 0;
    float d = -1.0f;
    Cand cd;
    DWORD now = GetTickCount();
    if (gen_ret || !gm_no_teams() || !ptr_ok(tab))
        return;
    idx = (int)MEM8(sp + 4u);
    c = char_of(idx);
    ctl = ctl_of(c);
    if (idx >= 16 || !is_player(c) || !ctl || MEM32(ctl + 0xBCu) == 2u)
        return;
    /* To-do 474 (the user's play online, 2026-12-17: outside the map on Doon and the Bridge, dead at once on Castle von
     * Tedistein, in the air over Three Towers' lava): s_spot still held the map before this one's spots here. A match's
     * first player is placed before the first gm_mp_frame, and the online start below took its spot without asking
     * (pick_spawn asks through ncands). The bots' routes aren't in yet then: no spots, one of the map's own points. */
    spots_check();
    start = !MEM8(RESPAWN_FLAG);
    if (start && now - s_start_at > 3000u) {
        s_nstart = 0;                   /* a new match start */
        memset(s_given_at, 0, sizeof s_given_at);
    }
    if (start) {
        int j;
        s_start_at = now;
        for (j = 0; j < s_nstart; j++)
            if (s_start_idx[j] == idx) {        /* placed again in this start: its first point is free again */
                if (s_start_k[j] >= 0)
                    s_given_at[s_start_k[j]] = 0;
                memcpy(s_start_pos[j], s_start_pos[s_nstart - 1], sizeof s_start_pos[j]);
                s_start_idx[j] = s_start_idx[s_nstart - 1];
                s_start_k[j] = s_start_k[s_nstart - 1];
                s_nstart--;
                break;
            }
    }
    /* To-do 479: a player who joins a match under way is placed before this copy's first frame in it, so the host's plan (it has
     * one for a player still loading, host_tx) is taken in here: far from everyone, as a respawn. Without it the start
     * order below gave the spot the host had started at (its key is always the last), the host often still on it. At a
     * match's own start the host has no plan for a loading player yet. */
    if (start && joiner())
        joiner_rx();
    if (!start && s_pick_at[idx] && now - s_pick_at[idx] < 15000u) {
        cd = s_pick_c[idx];             /* picked when the respawn began (gm_state_frame) */
        k = s_pick[idx];
        from_plan = k < 0;
        d = nearest(cd.p, idx, 0);
    } else if (plan_for(idx, &cd)) {
        from_plan = 1;
        d = nearest(cd.p, idx, start);
    } else {
        if (start && net_rules_networked() && s_nspots > 0) {
            rank = start_rank(idx, &humans);
            if (rank >= 0) {
                k = rank % s_nspots;
                d = nearest(s_spot[k].p, idx, 1);
            }
        }
        if (k < 0)
            k = pick_spawn(idx, start, &d, NULL);
        if (k < 0 || !cand_get(k, &cd)) {
            s_pick_at[idx] = 0;
            return;
        }
    }
    s_pick_at[idx] = 0;
    gp = cd.game >= 0 ? cd.game : nearest_game_point(cd.p);
    pos = MEM32(sp + 8u);
    cam = MEM32(sp + 0xCu);
    if (ptr_ok(pos)) {
        MEM16(pos) = (uint16_t)(int16_t)lrintf(cd.p[0]);
        MEM16(pos + 2u) = (uint16_t)(int16_t)lrintf(cd.p[1]);
        MEM16(pos + 4u) = (uint16_t)(int16_t)lrintf(cd.p[2]);
    }
    if (ptr_ok(cam)) {                  /* not read by its callers (research 2026-12-13): the game's placeholder */
        MEMF(cam) = cd.p[0] + 100.0f;
        MEMF(cam + 4u) = cd.p[1] + 100.0f;
        MEMF(cam + 8u) = cd.p[2];
    }
    if (ptr_ok(p = MEM32(sp + 0x10u)))
        MEM8(p) = 0;
    if (ptr_ok(p = MEM32(sp + 0x14u)))
        MEM8(p) = cd.yaw;
    if (gp >= 0) {
        uint32_t rec = tab + 0x18u * (uint32_t)gp;
        if (ptr_ok(p = MEM32(sp + 0x18u)))
            MEM32(p) = MEM8(rec + 0x14u);
        if (ptr_ok(p = MEM32(sp + 0x1Cu)))
            MEM32(p) = (uint32_t)(int32_t)(int8_t)MEM8(rec + 0x15u);
        MEM8(ctl + 0x216u) = (uint8_t)gp;
        MEM8(ctl + 0x2E4u) = (uint8_t)gp;
        MEM8(ctl + 0x1FCu) = (uint8_t)gp;
    }
    if (k >= 0 && k < MAX_CANDS)
        s_given_at[k] = now ? now : 1u;
    if (start && s_nstart < 16) {
        memcpy(s_start_pos[s_nstart], cd.p, sizeof cd.p);
        s_start_idx[s_nstart] = idx;
        s_start_k[s_nstart] = k;
        s_nstart++;
    }
    if (s_spawn_lines < 200) {
        s_spawn_lines++;
        fprintf(stderr, "[FFA] spawn: player %d (%s) at %s %d (%.0f %.0f %.0f yaw %u), %s %.0f away\n", idx,
                start ? "match start" : "respawn", from_plan ? "the host's plan" : k < s_nspots ? "spot" : "point",
                from_plan ? -1 : k < s_nspots ? k : k - s_nspots, cd.p[0], cd.p[1], cd.p[2], cd.yaw,
                start ? "nearest player placed" : "nearest living player", d);
        if (rank >= 0)
            fprintf(stderr, "[FFA] start order: player %d is number %d (%d human%s in the session, the bots after "
                    "them)\n", idx, rank, humans, humans == 1 ? "" : "s");
    }
}

/* ---- the tie showdown and lives -------------------------------------------------------------- */

/* (s_showdown, s_tied, s_sd_done, s_sd_at: with the kills, above) */

static int lives_counted(void)
{
    return MEM8(LIVES_ON) || s_showdown;
}

/* Puts one of this machine's living players out now: one life left, then the game's own death (char_die, kind 0xF)
 * and player_died take it to 0 and out (a spectator online, idle offline). */
static void put_out_now(int p)
{
    Regs r;
    uint32_t c = char_of(p);
    MEM8(LIVES + 0x24u * (uint32_t)p) = 1;
    regs_save(&r);
    s_cutting = 1;
    g_esp -= 4; MEM32(g_esp) = 0xFu;
    g_esp -= 4; MEM32(g_esp) = 0;
    g_eax = c;
    sub_002CC0A0();
    s_cutting = 0;
    regs_load(&r);
}

/* Every frame while a showdown runs, on every machine: lives count from now; each of this machine's players (a
 * human here or a bot it runs) once: a tied player one life left (two while waiting to respawn: the life goes at the
 * respawn), everyone else out (now when alive, at their respawn otherwise). */
static void showdown_apply(void)
{
    int n = nplayers(), p;
    MEM8(UNLIMITED) &= (uint8_t)~1u;
    for (p = 0; p < n; p++) {
        uint32_t c = char_of(p), ctl = ctl_of(c);
        int tied, living;
        if (!ctl || (s_sd_done >> p & 1u) || MEM32(ctl + 0xBCu) == 2u || (MEM32(OUT_IN) >> p & 1u))
            continue;
        s_sd_done |= 1u << p;
        tied = (s_tied >> p & 1u) != 0;
        living = MEM32(ctl + 0x204u) == 0u && (int16_t)MEM16(c + 0x3AEu) > 0;
        if (tied) {
            MEM8(LIVES + 0x24u * (uint32_t)p) = (uint8_t)(living ? 1 : 2);
            fprintf(stderr, "[FFA] showdown: player %d is tied for the lead: %d life left\n", p, 1);
        } else if (living) {
            fprintf(stderr, "[FFA] showdown: player %d leaves the field\n", p);
            put_out_now(p);
        } else {
            MEM8(LIVES + 0x24u * (uint32_t)p) = 1;
            fprintf(stderr, "[FFA] showdown: player %d leaves the field at its respawn\n", p);
        }
    }
}

/* ---- the respawn without the point pane ----------------------------------------------------- */

/* Before the player state machine (after the follow cam's hold): a local human whose death countdown ran out skips
 * the respawn-point pane. Its far spot is picked now (the fade's camera shows that area: +0x216), and the state goes
 * straight to 0xB, as after an A on the pane: the fade, the spawn camera, the respawn. A player who would go out of
 * the match (lives) is left to the game; one the follow cam holds reads state 1 here and comes through after its A. */
void gm_state_frame(void)
{
    int v, nv;
    DWORD now;
    if (!gm_no_teams() || MEM32(SESSION) != 3u || MEM8(ENDING))
        return;
    now = GetTickCount();
    nv = (int)MEM32(VIEWS_M1) + 1;
    if (nv > 2)
        nv = 2;
    for (v = 0; v < nv; v++) {
        int i = (int8_t)MEM8(LOCAL_IDX + (uint32_t)v), k = -1, gp;
        uint32_t c = char_of(i), ctl = ctl_of(c);
        float d = -1.0f;
        Cand cd;
        const int change = gm_class_respawn(i);     /* to-do 456: no death, whatever his lives say */
        if (!ctl || MEM32(ctl + 0xBCu) != 0u || MEM32(ctl + 0x204u) != 2u || (int16_t)MEM16(ctl + 0x212u) >= 1)
            continue;
        if (!change && lives_counted() && lives_of(i) < 2)
            continue;                   /* out of the match at the countdown's end: the game's */
        if (!plan_for(i, &cd)) {
            k = pick_spawn(i, 0, &d, NULL);
            if (k < 0 || !cand_get(k, &cd))
                continue;
        } else
            d = nearest(cd.p, i, 0);
        s_pick[i] = k;
        s_pick_c[i] = cd;
        s_pick_at[i] = now ? now : 1u;
        gp = cd.game >= 0 ? cd.game : nearest_game_point(cd.p);
        if (gp >= 0)
            MEM8(ctl + 0x216u) = (uint8_t)gp;
        MEM32(ctl + 0x204u) = 0xBu;
        if (change) {
            s_cc_go &= ~(1u << i);
            fprintf(stderr, "[GG] player %d: the new class respawns by itself, %u ms after Change Now\n", i,
                    (unsigned)(now - s_cc_go_at[i]));
        }
        fprintf(stderr, "[FFA] player %d respawns without the point pane: %s %d, %.0f from the nearest player\n",
                i, k < 0 ? "the host's plan" : k < s_nspots ? "spot" : "point", k < s_nspots ? k : k - s_nspots, d);
    }
}

/* ---- the match's end -------------------------------------------------------------------------- */

static int s_end_winner = -1;           /* the winner's slot on this machine (-1 none / a draw / not heard yet) */
static int s_end_reason;                /* 1 Kill Limit, 2 last standing, 3 time limit, 4 showdown, 5 no human left */
static DWORD s_end_seen_at;             /* when this machine saw the match decided */
static int s_end_said;
static int s_show_winner = -1;          /* the winner shown before the match is decided (HOLD_MS) */
static int s_show_reason;
static DWORD s_show_at;                 /* when the show began here (0 none) */
static uint16_t s_win_id;               /* a joiner: the winner's key as heard */
static uint8_t s_win_j, s_win_heard;
static char s_name[16][32];             /* each slot's name as the boards last built it */
static uint16_t s_wname[16][32];        /* each slot's name as the name tags / kill list / boards last gave it */
static int s_rows_logged;
static int s_built_logged;              /* "[FFA] board built" lines this match */

static const char *const reason_names[] = { "?", "the Kill Limit", "last player standing", "the time limit",
                                            "the tie showdown", "no human left", "every weapon done" };

/* The round-end check's own alive test: the controller there, not out, lives not 0 (a player dead and waiting to
 * respawn with lives left counts). */
static int alive_end(int p)
{
    return present(p) && !(MEM32(OUT_IN) >> p & 1u) && lives_of(p) != 0;
}

static int score_of(int p)
{
    int s = kills_of(p);
    if (gm_gg())
        return stage_of(p);             /* the user: "Time limits up, player with highest weapon wins" (then kills) */
    if (MEM8(LIVES_ON)) {
        int l = lives_of(p);
        if (l > 0)
            s += l;                     /* the user: "player with most kills+lives wins" */
    }
    return s;
}

/* Ends the match now with `winner` (a slot, -1 a draw): what the round-end check writes, so the results board, the
 * end movie and the host's EndG all follow as usual. The winner byte names the winner's side (its win movie); the
 * winner shows first on the one-list boards. */
static void end_now(int winner, int reason)
{
    Regs r;
    int w = winner >= 0 ? team_of(char_of(winner)) : 2;
    if (w != 0 && w != 1)
        w = 2;
    MEM8(WINNER) = (uint8_t)w;
    MEM8(ENDING) = 1;
    MEM8(END_FLAG2) = 1;
    if (!(MEM32(END_GUARD) & 1u)) {
        MEM32(END_GUARD) |= 1u;
        regs_save(&r);
        g_eax = 0x008761E8u;
        g_esp -= 4;
        MEM32(g_esp) = 0;
        sub_00265DE0();
        regs_load(&r);
    }
    MEM32(END_CUT_A) = 0xFFFFFFFFu;
    MEM32(END_CUT_B) = 0xFFFFFFFFu;
    s_end_winner = winner;
    s_end_reason = reason;
    fprintf(stderr, "[FFA] the match ends by %s: %s%d (%d kills), winner byte %d\n", reason_names[reason],
            winner >= 0 ? "player " : "a draw ", winner, winner >= 0 ? kills_of(winner) : 0, w);
}

/* The winner is shown for HOLD_MS before the match is decided (the game darkens the screen once it is decided, the
 * first test): the match runs on meanwhile with no hits taken (gm_hit_ignored), every view looks at the winner, then
 * end_now. A draw ends at once. */
#define BOT_NAMES 0x00875800u           /* -> 16 Dumbots names, 0x22 bytes (wide) each */

static void name_fallback(int w)
{
    uint32_t base, a, c, ctl;
    int i, k;
    if (w < 0 || w >= 16 || s_wname[w][0])
        return;
    c = char_of(w);
    ctl = ctl_of(c);
    /* this machine's own player, named by nothing yet (no kill, no death, no board): the profile's shown name */
    for (k = 0; k < 2; k++)
        if ((int8_t)MEM8(LOCAL_IDX + (uint32_t)k) == w && ctl && MEM32(ctl + 0xBCu) == 0u
            && MEM8(SLOT_KIND + (uint32_t)w) < 2u && ptr_ok(a = MEM32(0x00862CD0u + 4u * (uint32_t)k))
            && ptr_ok(a = MEM32(a + 8u))) {
            for (i = 0; i < 31 && MEM16(a + 2u * (uint32_t)i); i++)
                s_wname[w][i] = MEM16(a + 2u * (uint32_t)i);
            s_wname[w][i] = 0;
            if (i)
                return;
        }
    /* another machine's player, named by nothing yet here: his machine's entry, as the boards read it */
    for (k = 0; k < (int8_t)MEM8(0x00864EC1u) && k < 15; k++)
        for (i = 0; i < 2; i++) {
            const uint32_t e = 0x00864EC8u + 0xA50u * (uint32_t)k;
            char raw[17], shown[17];
            int j;
            if ((int32_t)MEM32(e + 0xA3Cu + 4u * (uint32_t)i) != w || !MEM8(e + 0x7BCu + (uint32_t)i))
                continue;
            for (j = 0; j < 16 && MEM8(e + 0x794u + 0x11u * (uint32_t)i + (uint32_t)j); j++)
                raw[j] = (char)MEM8(e + 0x794u + 0x11u * (uint32_t)i + (uint32_t)j);
            raw[j] = 0;
            memcpy(shown, raw, sizeof shown);
            if (name_filter_on())
                name_filter_censor(raw, shown, sizeof shown);
            for (j = 0; j < 16 && shown[j]; j++)
                s_wname[w][j] = (uint8_t)shown[j];
            s_wname[w][j] = 0;
            if (j)
                return;
        }
    /* a bot (on a joiner: the host's bot's stand-in, SLOT_KIND not FD there): its Dumbots name, found as the name
     * tags do (hud_char_name 0x00348480: the character's index +0x60, less one or two) */
    if ((MEM8(SLOT_KIND + (uint32_t)w) == 0xFDu || (ctl && MEM32(ctl + 0xBCu) == 1u))
        && ptr_ok(base = MEM32(BOT_NAMES))) {
        int idx = c ? (int)MEM16(c + 0x60u) : w;
        k = (MEM8(TWO_LOCAL) ? idx - 2 : idx - 1) & 15;
        a = base + 0x22u * (uint32_t)k;
        for (i = 0; i < 16 && MEM16(a + 2u * (uint32_t)i); i++)
            s_wname[w][i] = MEM16(a + 2u * (uint32_t)i);
        s_wname[w][i] = 0;
    } else if (s_name[w][0]) {
        for (i = 0; i < 31 && s_name[w][i]; i++)
            s_wname[w][i] = (uint8_t)s_name[w][i];
        s_wname[w][i] = 0;
    }
}

static int show_then_end(int winner, int reason)
{
    if (winner < 0) {
        end_now(winner, reason);
        return 1;
    }
    s_show_winner = winner;
    s_show_reason = reason;
    name_fallback(winner);
    s_show_at = GetTickCount() ? GetTickCount() : 1u;
    fprintf(stderr, "[FFA] the winner by %s: player %d (%d kills): shown for %u ms, then the end\n",
            reason_names[reason], winner, kills_of(winner), HOLD_MS);
    return 0;
}

/* The best of a set of slots by score, then kills; -1 when two share the best (or none). */
static int best_of(uint32_t set, int by_kills_only)
{
    int p, best = -1, bs = 0, bk = 0, tie = 0;
    for (p = 0; p < 16; p++) {
        int s, k;
        if (!(set >> p & 1u))
            continue;
        s = by_kills_only ? kills_of(p) : score_of(p);
        k = kills_of(p);
        if (best < 0 || s > bs || (s == bs && k > bk)) {
            best = p;
            bs = s;
            bk = k;
            tie = 0;
        } else if (s == bs && k == bk)
            tie = 1;
    }
    return tie ? -1 : best;
}

/* mp_round_end_check's replacement in Free for All (no arguments, eax 0 / 1; -1 = not ours, the game's own runs).
 * The game's team rules would end it wrongly (a "team" with nobody left, a team's score at the time limit). Only the
 * host or a local game decides; a joiner hears the end in the host's EndG. */
int gm_end_check(void)
{
    int n, p, lim, nalive = 0, nout = 0, humans = 0;
    uint32_t all = 0, living = 0;
    float limit_s;
    if (!gm_no_teams())
        return -1;
    if (MEM32(SESSION) != 3u || !MEM8(MATCH_ON))
        return 0;
    if (MEM8(ENDING))
        return 1;
    if (MEM8(NET_ON) && !MEM8(HOST_FLAG))
        return 0;
    if (s_show_at) {                    /* the winner is being shown: the end when that is over */
        if (GetTickCount() - s_show_at >= HOLD_MS) {
            end_now(s_show_winner, s_show_reason);
            return 1;
        }
        return 0;
    }
    n = nplayers();
    for (p = 0; p < n; p++) {
        if (!present(p))
            continue;
        all |= 1u << p;
        if (alive_end(p)) {
            living |= 1u << p;
            nalive++;
            if (MEM32(ctl_of(char_of(p)) + 0xBCu) == 0u)
                humans++;
        } else
            nout++;
    }
    if (!all)
        return 0;
    if (s_showdown) {
        uint32_t left = living & s_tied;
        int c = 0, w = -1;
        for (p = 0; p < 16; p++)
            if (left >> p & 1u) {
                c++;
                w = p;
            }
        if (c <= 1) {
            if (c == 0)
                w = best_of(s_tied, 1);
            return show_then_end(w, 4);
        }
        if (GetTickCount() - s_sd_at > SHOWDOWN_MAX_MS) {
            fprintf(stderr, "[FFA] the showdown ran out of time\n");
            return show_then_end(best_of(left, 1), 4);
        }
        return 0;
    }
    if (gm_gg()) {                      /* Gun Game: a kill with every weapon wins; no Kill Limit, no lives */
        for (p = 0; p < 16; p++)
            if ((all >> p & 1u) && stage_of(p) > GG_STAGES) {
                return show_then_end(p, 6);
            }
    }
    lim = gm_ffa() ? kill_limit_now() : 0;
    if (lim > 0) {
        int best = -1;
        for (p = 0; p < 16; p++)
            if ((all >> p & 1u) && kills_of(p) >= lim && (best < 0 || kills_of(p) > kills_of(best)))
                best = p;
        if (best >= 0) {
            return show_then_end(best, 1);
        }
    }
    if (MEM8(LIVES_ON) && gm_ffa()) {
        if (nalive <= 1 && nout > 0) {
            int w = -1;
            for (p = 0; p < 16; p++)
                if (living >> p & 1u)
                    w = p;
            if (w < 0)
                w = best_of(all, 0);
            return show_then_end(w, 2);
        }
        if (MEM32(GAME_TYPE) == 1u && humans == 0 && nalive > 0) {
            return show_then_end(best_of(living, 0) >= 0 ? best_of(living, 0) : best_of(all, 0), 5);
        }
    }
    limit_s = (float)(MEM8(TIME_LIMIT) < 1u ? 20u : MEM8(TIME_LIMIT)) * 60.0f;
    if (MEMF(CLOCK) > limit_s) {
        int bs = 0, first = 1, ntied = 0, nplay = 0, w = -1;
        uint32_t tied = 0, play = 0;
        for (p = 0; p < 16; p++)
            if ((all >> p & 1u) && (first || score_of(p) > bs)) {
                bs = score_of(p);
                first = 0;
            }
        for (p = 0; p < 16; p++)
            if ((all >> p & 1u) && score_of(p) == bs) {
                tied |= 1u << p;
                ntied++;
                w = p;
            }
        if (ntied == 1) {
            return show_then_end(w, 3);
        }
        if (gm_gg()) {
            /* Gun Game: of the players on the highest weapon the most kills wins (the user 2026-12-12: "player with
             * the most kills out of those players is winner"); the showdown only for a tie on both (Claude's call 2).
             * The first build went to the showdown on the weapon alone (the two-copy test 2026-12-13: 7 kills
             * against 5, both on weapon 4; fixed with the user's OK). */
            int bk = 0, nk = 0, wk = -1;
            for (p = 0; p < 16; p++)
                if (tied >> p & 1u) {
                    const int k = kills_of(p);
                    if (wk < 0 || k > bk) {
                        bk = k;
                        nk = 1;
                        wk = p;
                    } else if (k == bk)
                        nk++;
                }
            if (nk == 1) {
                fprintf(stderr, "[GG] time is up with %d players on weapon %d: player %d has the most kills (%d)\n",
                        ntied, bs, wk, bk);
                return show_then_end(wk, 3);
            }
            for (p = 0; p < 16; p++)
                if ((tied >> p & 1u) && kills_of(p) != bk)
                    tied &= ~(1u << p);     /* the showdown: the players tied on the weapon and the kills */
        }
        play = tied & living;
        for (p = 0; p < 16; p++)
            if (play >> p & 1u) {
                nplay++;
                w = p;
            }
        if (nplay <= 1) {               /* the tied players out of the match but one: theirs */
            return show_then_end(nplay == 1 ? w : best_of(tied, 1), 3);
        }
        s_showdown = 1;
        s_tied = play;
        s_sd_done = 0;
        s_sd_at = GetTickCount();
        fprintf(stderr, "[FFA] time is up with %d players tied on %d: the showdown starts (mask %04X)\n", nplay, bs,
                play);
        showdown_apply();
        return 0;
    }
    return 0;
}

/* ---- the one list of players: the boards and the HUD ------------------------------------------------- */

static int s_stamp;                     /* the board's rows are being built (gm_board_begin .. end) */
static uint32_t s_board_seen;           /* the slots already given a row in this build */

/* A board row pushed (eax = the list, ecx = the row; the return address): one built by mp_board_build_team_lists
 * (return 0x00228150, esi = the player list's element) has its slot's name kept (s_name), which gm_board_end goes by.
 * (A mark in the row itself does not survive: the push copies the row's fields, not its spare byte +0x8F; found
 * 2026-12-13.) A second row for a slot already given one keeps no name: the game lists every bot of the Dumbots
 * setup, and a setup bot not in the match (the console's mpstart with fewer bots than the setup: four extra players
 * on the results board, 2026-12-13) reads as slot 0, its kills and weapon too; gm_board_end leaves such rows out. */
void gm_board_row_push(uint32_t ret, uint32_t row, uint32_t elem)
{
    Regs r;
    void (*fn)(void);
    int slot;
    if (!s_stamp || ret != 0x00228150u || !ptr_ok(row) || !ptr_ok(elem) || !ptr_ok(MEM32(elem)))
        return;
    fn = recomp_lookup(MEM32(MEM32(elem)));         /* the element's slot (its first method) */
    if (!fn)
        return;
    regs_save(&r);
    g_ecx = elem;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    fn();
    slot = (int8_t)g_eax;
    regs_load(&r);
    if (slot < 0 || slot >= 16)
        return;
    {
        int i, agree = (int32_t)MEM32(row + 0x84u) == kills_of(slot);
        char nm[32];
        for (i = 0; i < 31 && MEM8(row + 4u + (uint32_t)i); i++)
            nm[i] = (char)MEM8(row + 4u + (uint32_t)i);
        nm[i] = 0;
        if (s_board_seen >> slot & 1u) {
            if (s_rows_logged < 40) {
                s_rows_logged++;
                fprintf(stderr, "[FFA] board row: %s, a second row for slot %d (no player of the match)\n", nm, slot);
            }
            return;
        }
        s_board_seen |= 1u << slot;
        if (s_rows_logged < 40) {
            s_rows_logged++;
            fprintf(stderr, "[FFA] board row: %s, kills %d, slot %d (its kills %d)%s\n", nm,
                    (int32_t)MEM32(row + 0x84u), slot, kills_of(slot), agree ? "" : ": NOT the same");
        }
        if (agree) {
            memcpy(s_name[slot], nm, sizeof nm);
            if (!s_wname[slot][0])
                for (i = 0; i < 32; i++)
                    s_wname[slot][i] = (uint8_t)nm[i];
        }
    }
}

/* hud_char_name 0x00348480 ([esp+8] = the character; eax = its wide name or 0), after it: the name kept for the
 * slot (the name tags and the kill list's lines: every player who killed or died, bots and players online alike). */
void gm_name_seen(uint32_t ch, uint32_t wname)
{
    int slot = index_of(ch), i;
    if (slot < 0 || slot >= 16 || !ptr_ok(wname) || !MEM16(wname) || !gm_no_teams())
        return;
    for (i = 0; i < 31 && MEM16(wname + 2u * (uint32_t)i); i++)
        s_wname[slot][i] = MEM16(wname + 2u * (uint32_t)i);
    s_wname[slot][i] = 0;
}

/* mp_board_fill_compare (edx = list A, ecx = list B; [esp+4] &winner, [esp+8] &tie, [esp+0xC] the EndGStat flag):
 * before it, in Free for All, the lists are built from this machine's own match block (flag 0: a joiner's kills
 * follow within seconds; EndGStat's lists would lose the out flags and the slots). */
int gm_board_begin(uint32_t flag_at)
{
    if (!gm_no_teams())
        return 0;
    if (!joiner())
        MEM32(flag_at) = 0;
    s_stamp = 1;
    s_board_seen = 0;
    return 1;
}

#define ROW_SIZE 0x94u

typedef struct { uint8_t b[ROW_SIZE]; int slot, named, key1, key2, key3; } Row;

static int row_cmp(const void *pa, const void *pb)
{
    const Row *a = (const Row *)pa, *b = (const Row *)pb;
    if (a->key1 != b->key1)
        return b->key1 - a->key1;
    if (a->key2 != b->key2)
        return b->key2 - a->key2;
    if (a->key3 != b->key3)
        return b->key3 - a->key3;
    return strncmp((const char *)a->b + 4, (const char *)b->b + 4, 127);
}

/* ... after it: every row of list B into list A (the game's push, which copies), B left empty (its buffer stays the
 * board's to free), A ranked: the winner first once the match is decided, then by score (kills, plus lives left with
 * Number of Lives on), kills, points; each name after its place ("1. "); A drawn first, no tie. al: the first row is
 * this machine's player (the results' "you won" effect only then). */
uint32_t gm_board_end(uint32_t list_a, uint32_t list_b, uint32_t pwin, uint32_t ptie, uint32_t al)
{
    Regs r;
    uint32_t b, e, a_begin, a_end, A, B;
    int n, i, into_b, total;
    static Row rows[32];
    s_stamp = 0;
    if (!ptr_ok(list_a) || !ptr_ok(list_b))
        return al;
    into_b = MEM8(ENDING) && MEM8(WINNER) == 0u;
    A = into_b ? list_b : list_a;       /* the list every row goes into */
    B = into_b ? list_a : list_b;
    regs_save(&r);
    b = MEM32(B + 4u);
    e = MEM32(B + 8u);
    if (ptr_ok(b) && e > b) {
        uint32_t row;
        for (row = b; row + ROW_SIZE <= e; row += ROW_SIZE) {
            g_eax = A;
            g_ecx = row;
            g_esp -= 4;
            MEM32(g_esp) = 0;
            sub_0022D760();
            g_esp = r.sp;
        }
        MEM32(B + 8u) = b;              /* B empty (its begin stays: the board frees it) */
    }
    regs_load(&r);
    a_begin = MEM32(A + 4u);
    a_end = MEM32(A + 8u);
    if (!ptr_ok(a_begin) || a_end <= a_begin)
        return al;
    total = (int)((a_end - a_begin) / ROW_SIZE);
    for (i = 0, n = 0; i < total && n < 32; i++) {
        Row *w = &rows[n];
        int slot = -1, p;
        memcpy(w->b, (const void *)XBOX_PTR(a_begin + ROW_SIZE * (uint32_t)i), ROW_SIZE);
        n++;
        /* the row's player: the present slot whose kept name it has (gm_board_row_push) */
        for (p = 0; p < nplayers() && slot < 0; p++)
            if (present(p) && s_name[p][0] && !strncmp(s_name[p], (const char *)w->b + 4, 31))
                slot = p;
        w->named = slot >= 0;
        if (slot >= 0 && *(int32_t *)(w->b + 0x84) != kills_of(slot))
            slot = -1;                  /* its kills not caught up yet (a joiner): not used for the order */
        w->slot = slot;
        w->key1 = MEM8(ENDING) && s_end_winner >= 0 && slot == s_end_winner ? 1 : 0;
        if (!w->key1 && slot < 0 && MEM8(ENDING) && s_end_winner >= 0 && s_wname[s_end_winner][0]) {
            int c, same = 1;
            for (c = 0; c < 31 && (s_wname[s_end_winner][c] || w->b[4 + c]); c++)
                if (s_wname[s_end_winner][c] != w->b[4 + c]) {
                    same = 0;
                    break;
                }
            w->key1 = same;
        }
        if (gm_gg())                    /* the weapon stage is the row's own points column */
            w->key2 = *(int32_t *)(w->b + 0x88);
        else {
            w->key2 = *(int32_t *)(w->b + 0x84);
            if (MEM8(LIVES_ON) && slot >= 0 && lives_of(slot) > 0)
                w->key2 += lives_of(slot);
        }
        w->key3 = *(int32_t *)(w->b + 0x84) * 65536 + *(int32_t *)(w->b + 0x88);
    }
    /* An offline Dumbots game with more rows than players (setup bots not in the match), and every player's name known
     * (s_name): a row whose name no player of the match has is left out. Only there: the extra rows come from the
     * Dumbots setup's list, which a network game doesn't use, and a joiner's names and players don't line up with its
     * rows (the first try left a joiner's results board with its own row alone, 2026-12-13). */
    if (MEM8(DUMBOTS) && !MEM8(NET_ON) && !joiner()) {
        int players = 0, named = 0, p, extra;
        for (p = 0; p < nplayers(); p++)
            if (present(p)) {
                players++;
                named += s_name[p][0] != 0;
            }
        extra = n - players;
        if (extra > 0 && players > 0 && named == players) {
            int k = 0;
            for (i = 0; i < n; i++) {
                if (!rows[i].named && extra > 0) {
                    extra--;
                    if (s_rows_logged < 60) {
                        s_rows_logged++;
                        fprintf(stderr, "[FFA] board row: %.31s is no player of this match: left off the board\n",
                                (const char *)rows[i].b + 4);
                    }
                    continue;
                }
                if (k != i)
                    rows[k] = rows[i];
                k++;
            }
            n = k;
        }
    }
    qsort(rows, (size_t)n, sizeof rows[0], row_cmp);
    for (i = 0; i < n; i++) {
        char name[128], pre[8];
        int pl;
        memcpy(name, rows[i].b + 4, 127);
        name[127] = 0;
        pl = snprintf(pre, sizeof pre, "%d. ", i + 1);
        memmove(rows[i].b + 4 + pl, name, 127 - (size_t)pl);
        memcpy(rows[i].b + 4, pre, (size_t)pl);
        rows[i].b[4 + 127] = 0;
        memcpy((void *)XBOX_PTR(a_begin + ROW_SIZE * (uint32_t)i), rows[i].b, ROW_SIZE);
    }
    if (n < total)
        MEM32(A + 8u) = a_begin + ROW_SIZE * (uint32_t)n;   /* the rows left out (its buffer stays the board's) */
    if (s_built_logged < 30) {
        s_built_logged++;
        fprintf(stderr, "[FFA] board built: %d rows of %d, list %08X%s\n", n, total, A,
                into_b ? " (the second list)" : "");
    }
    if (ptr_ok(pwin))
        MEM8(pwin) = into_b ? 0u : 1u;
    if (ptr_ok(ptie))
        MEM8(ptie) = 0;
    return (al & ~0xFFu) | (n > 0 && rows[0].b[0x8C] && MEM8(ENDING) ? 1u : 0u);
}

/* mp_board_draw: the first list's header reads "Free for All" for the call (both header slots: the first list uses
 * one by the winner byte). */
uint32_t gm_board_draw_begin(void)
{
    uint32_t t = MEM32(BOARD_TEXTS), s;
    if (!gm_no_teams() || !ptr_ok(t) || !(s = wstr_set(WS_HEADER, gm_gg() ? tr(N_("Gun Game"))
                                                                               : tr(N_("Free for All")))))
        return 0;
    return s;
}

static uint32_t s_hdr_old[2];

void gm_board_draw_swap(uint32_t s, int put)
{
    uint32_t t = MEM32(BOARD_TEXTS);
    if (!s || !ptr_ok(t))
        return;
    if (put) {
        s_hdr_old[0] = MEM32(t + 0xBCCu);
        s_hdr_old[1] = MEM32(t + 0xBD0u);
        MEM32(t + 0xBCCu) = s;
        MEM32(t + 0xBD0u) = s;
    } else {
        MEM32(t + 0xBCCu) = s_hdr_old[0];
        MEM32(t + 0xBD0u) = s_hdr_old[1];
    }
}

/* The boards' team scores and team pictures at the top (0x002284F0): none in Free for All. */
int gm_board_team_scores_off(void)
{
    return gm_no_teams();
}

/* The HUD's two team scores at the top (mp_hud_team_scores_draw 0x001CB330): not drawn in these modes (the user
 * 2026-12-16: "We can keep those numbers out for the initial release and revisit how we want to show scores later. It just
 * looks/feels weird to me to have the numbers in there current forms in the free-for-all game modes"). Until then this
 * player's kills or weapon number and the best other player's stood there (git history), but only in test matches: the
 * maps' scripts hide the row in a match started from the menus. */
int gm_hud_scores_off(void)
{
    return gm_no_teams();
}

static uint32_t s_hud_char;             /* the view's character, told by mp_hud_draw */

void gm_hud_view(uint32_t hud)
{
    uint32_t v = ptr_ok(hud) ? MEM32(hud + 0x38u) : 0;
    s_hud_char = ptr_ok(v) ? MEM32(v + 0xCu) : 0;
}

/* The weapon panel's mode picture beside L (0x001CC770 from 0x001C9196, mp_hud_draw): Gun Game's Dagger has only its
 * stab (the throw cut, dagger_melee_only), so with the Dagger in the HUD player's hand no picture is drawn there (the
 * user 2026-12-13: "Remove the throwing knife icon from the L button multiplayer UI in the bottom right of the screen
 * when dagger is equipped, since the knife can no longer be thrown"). */
int gm_mode_icon_off(void)
{
    return gm_gg() && s_hud_char && weapon_in_hand(s_hud_char) == GG_DAGGER;
}

/* ---- the radar (0x0037A5E0, the radar script's per-person callback: [esp+4] the person's slot) -----------------
 * The game's blip pass (0x0037AE70) keeps each person within 5000 units at a projected x / y (0x0087129C + 12 n,
 * 0x008712A4 + 12 n) and a fade 0.5 - 0.4 r (r = the projected length, 0x0087135C + 4 n); the callback draws the dot
 * (RADDrawPlayer 0x008717B1) while that fade is above 0, yellow (0xFFFF00, icon [0x008717B8]) for the viewer's team or a
 * disguised Sneeker, else red (0xFF0000, icon [0x008717BC]), into RADplayerColour 0x008717B4 / RADCharacterIcon
 * 0x00871294. Two fixes after it:
 * - every multiplayer match (the user 2026-12-13: "Dots appear before they are on the radar. Can we make it so they
 *   only show when they are on the actual radar circle?"): a dot whose centre is past the ring is not drawn. The dots
 *   sit on the radar's tilted disc (measured 2026-12-14 from six dots against their shots: x 169 px a unit across, y
 *   95 down, at 2x of a 1280x720 shot), so in those x / y the ring's outer edge runs about -1.24..1.24 across, -0.85
 *   ahead and 1.71 behind (the game's own perspective for the far side): with the dot's size, a circle of radius
 *   RADAR_R (RECOMP_RADAR_EDGE) round (0, RADAR_CY). The game's fade alone let dots ahead show up to r 1.25, well past
 *   the ring's far edge (the user's shot);
 * - Free for All and Gun Game ("Everyone's dot should be red in gun game and free for all"): a player of the viewer's
 *   original side is red too; a disguised Sneeker stays yellow, as his name tag stays green (gm_tag_friend). */
#define RADAR_DRAW   0x008717B1u
#define RADAR_COLOUR 0x008717B4u
#define RADAR_ICON   0x00871294u
#define RADAR_ICON_ENEMY 0x008717BCu
#define RADAR_XY     0x0087129Cu
#define RADAR_VIEWER 0x0084B350u
#define RADAR_R      1.18f
#define RADAR_CY     0.43f
/* To-do 476 (the user 2026-12-17: "Somewhat rare, but sometimes dots will show up outside of the radar still", shots of
 * an online Gun Game match at 120 fps): the blip pass also gives each person a height (0x0087129C + 12 n + 4: -16 x the
 * scale x how far above the viewer, so negative above), which the callback copies with x and y into the script's
 * variables (0x00871278 x, 0x0087127C height, 0x00871280 y) and the script lifts the dot by it: measured on 1.1.0b1
 * (`_work\gg477\old2`, radar_height.py: a bot held over the viewer at 0-900 units, and 300 ahead), 9.5 px a height unit
 * at 720p against 47.5 px a y unit, so the dot sits at y + 0.20 h. A player high above (a ledge, a tower, a Sky Jockey)
 * was drawn past the ring though its x / y were well inside. Now the lift is cut where the dot would leave the ring: the
 * dot stays on the radar, at the ring's edge (the player is near, only far above or below). */
#define RADAR_LIFT   0.20f
#define RADAR_H_VAR  0x0087127Cu
static float s_radar_edge = -1.0f;
static int s_lift_cut = -1;

void gm_radar_person(uint32_t n)
{
    float x, y, r, e, h, yd, ed;
    uint32_t c, v;
    if (n >= 16u || !MEM8(RADAR_DRAW))
        return;
    if (s_radar_edge < 0.0f) {
        const char *s = getenv("RECOMP_RADAR_EDGE");
        s_radar_edge = s && *s ? (float)atof(s) : RADAR_R;
        if (s_radar_edge <= 0.0f)
            s_radar_edge = RADAR_R;
    }
    x = MEMF(RADAR_XY + 12u * n);
    h = MEMF(RADAR_XY + 12u * n + 4u);
    y = MEMF(RADAR_XY + 12u * n + 8u);
    r = sqrtf(x * x + y * y);
    e = sqrtf(x * x + (y - RADAR_CY) * (y - RADAR_CY)) / s_radar_edge;     /* 1 = on the ring */
    yd = y + RADAR_LIFT * h;            /* where the lift puts it */
    ed = sqrtf(x * x + (yd - RADAR_CY) * (yd - RADAR_CY)) / s_radar_edge;
    if (getenv("RECOMP_RADAR_LOG")) {   /* tests: each dot's place, at most once a second a person */
        static DWORD said[16];
        if (GetTickCount() - said[n] > 1000u) {
            said[n] = GetTickCount();
            fprintf(stderr, "[RADAR] person %u: e %.3f r %.3f x %.3f y %.3f height %.3f lifted e %.3f %s\n", n, e, r, x,
                    y, h, ed, e > 1.0f ? "past the ring: not drawn"
                    : ed > 1.0f ? "drawn, its lift cut at the ring" : "drawn");
        }
    }
    if (e > 1.0f) {
        MEM8(RADAR_DRAW) = 0;
        return;
    }
    if (s_lift_cut < 0) {
        const char *s = getenv("RECOMP_RADAR_LIFT_CUT");    /* 0: the game's whole lift (1.1.0b1) */
        s_lift_cut = !(s && *s == '0');
    }
    if (ed > 1.0f && s_lift_cut && MEMF(RADAR_H_VAR) == h) {
        const float half = s_radar_edge * s_radar_edge - x * x;
        const float lim = half > 0.0f ? sqrtf(half) : 0.0f;
        const float edge_y = yd < RADAR_CY ? RADAR_CY - lim : RADAR_CY + lim;  /* the ring's edge on the lift's side */
        MEMF(RADAR_H_VAR) = (edge_y - y) / RADAR_LIFT;
    }
    if (!gm_no_teams() || (MEM32(RADAR_COLOUR) & 0x00FFFFFFu) != 0x00FFFF00u)
        return;
    c = char_of((int)n);
    v = MEM32(RADAR_VIEWER);
    if (!is_player(c) || c == v || gm_tag_friend(c, v, 0u))
        return;
    MEM32(RADAR_ICON) = MEM32(RADAR_ICON_ENEMY);
    MEM32(RADAR_COLOUR) = (MEM32(RADAR_COLOUR) & 0xFF000000u) | 0x00FF0000u;
}

/* ---- the winner shown at the end (the user: "displays the players player model with their name overhead") ---- */

static int hold_on(void)
{
    return s_show_at && GetTickCount() - s_show_at < HOLD_MS;
}

int gm_showing_winner(void)
{
    return hold_on() && s_show_winner >= 0 && gm_no_teams();
}

/* camera_update_view_matrix (cdecl: the camera): while the winner is shown, every local view looks at them from the
 * front, turning slowly round them; the camera's wall test pulls it in. 1 = written (the controller's own view). */
int gm_winner_camera(uint32_t cam)
{
    const uint32_t base = MEM32(CAMS);
    uint32_t ctl, c, off;
    float p[3], anchor[3], eye[3], hit[3], h, t, fit = 1.0f, len2 = 0.0f, dot = 0.0f;
    int k;
    if (!hold_on() || s_show_winner < 0 || !gm_no_teams() || !ptr_ok(base) || cam < base)
        return 0;
    off = cam - base;
    if (off % CAM_SIZE || off / CAM_SIZE > 1u)
        return 0;
    c = char_of(s_show_winner);
    ctl = MEM32(cam + 4u);
    if (!c || !ptr_ok(ctl))
        return 0;
    for (k = 0; k < 3; k++)
        p[k] = MEMF(c + 0x78u + 4u * (uint32_t)k);
    t = (float)(GetTickCount() - s_show_at) * 0.001f;
    h = MEMF(c + 0x114u) + 180.0f + 12.0f * t;  /* in front of them, turning 12 degrees a second */
    anchor[0] = p[0];
    anchor[1] = p[1] + 70.0f;
    anchor[2] = p[2];
    eye[0] = anchor[0] - 190.0f * sinf(h * 0.017453292f);
    eye[1] = anchor[1] + 25.0f;
    eye[2] = anchor[2] - 190.0f * cosf(h * 0.017453292f);
    memcpy(hit, eye, sizeof hit);
    if (conker_wall_ray(cam, anchor, hit)) {
        for (k = 0; k < 3; k++) {
            len2 += (eye[k] - anchor[k]) * (eye[k] - anchor[k]);
            dot += (hit[k] - anchor[k]) * (eye[k] - anchor[k]);
        }
        fit = len2 > 0.0f ? dot / len2 * 0.92f : 1.0f;
        if (fit < 0.2f)
            fit = 0.2f;
    }
    for (k = 0; k < 3; k++)
        eye[k] = anchor[k] + (eye[k] - anchor[k]) * fit;
    while (h > 180.0f)
        h -= 360.0f;
    while (h < -180.0f)
        h += 360.0f;
    MEM8(ctl + 0x7FAu) = 1;
    MEMF(ctl + 0x7FCu) = eye[0];
    MEMF(ctl + 0x800u) = eye[1];
    MEMF(ctl + 0x804u) = eye[2];
    MEMF(ctl + 0x808u) = 0.0f;
    MEMF(ctl + 0x80Cu) = 6.0f;          /* a little down at them (+ = down, the follow cam's shots) */
    MEMF(ctl + 0x810u) = h;
    return 1;
}

/* The winner's name over them: one centred line per view through the game's font printf (as the follow cam's). */
static void print_centred_at(uint32_t text, int32_t x, int32_t y, float scale);

static void print_centred(uint32_t text, int32_t y, float scale)
{
    print_centred_at(text, 213, y, scale);
}

/* x: the line's middle on the 640-wide screen as the printf takes it; the text pass places it in the 4:3 area
 * centred on the window (at 1280x720: host x = 160 + x * 1.5, measured on the death recap's shots), so 320 is the
 * screen's middle and 213 lands 160 px left of it. */
static void print_centred_at(uint32_t text, int32_t x, int32_t y, float scale)
{
    Regs r;
    regs_save(&r);
    g_xmm0.f[0] = MEMF(TEXT_SCALE) * scale;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_001F2B30();
    MEM8(0x0077616Eu) = 0xFF;           /* alpha, then the colour (gold) */
    MEM8(0x0077616Fu) = 0x40;
    MEM8(0x00776170u) = 0xD8;
    MEM8(0x00776171u) = 0xFF;
    g_esp -= 4; MEM32(g_esp) = text;
    g_esp -= 4; MEM32(g_esp) = (uint32_t)y;
    g_esp -= 4; MEM32(g_esp) = (uint32_t)x;
    g_ecx = (g_ecx & ~0xFFu) | 0x81u;   /* centred */
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_001F25F0();
    regs_load(&r);
}

/* To-do 434 (auto_balance.c's message): a line of ours the same way, in any mode. */
void gm_text_line(const char *utf8, int y, float scale)
{
    const uint32_t s = wstr_set(WS_LINE, utf8);
    if (s)
        print_centred_at(s, 320, y, scale);     /* the screen's middle (at 213 it sat 160 px left of it at 16:9) */
}

/* ---- the death recap (to-do 509, approved 2026-12-21; overnight research 2026-12-22,
 * docs/research/leads-1.3.0/match-polish.md 1) ------------------------------------------------------------------------
 * In a match, while this machine's player is dead and the respawn countdown runs (ctl +0x204 = 2 or 0x10, +0x212 above
 * 0), one line at the bottom of that player's view: the weapon's picture, then "<name> killed you" ("Your teammate <name>
 * killed you"; "You killed yourself", "You fell", "You died" without a picture). The user 2026-12-22: at the bottom, no
 * health line, "X killed you" with the icon from the weapon wheel left of the name, not in the follow cam. Taken once, at
 * the death: the fatal hit's bookkeeping (0x00241000) leaves the killer's slot + 1 at ctl +0x3A4 and the cause (the game's
 * XML_MP_DAMAGE_* number) at +0x3A8, on the victim's own machine, host or joiner. Pictures: the weapon wheel's own table
 * (0x001C8D1A: by weapon number, team; one table per era); what the wheel doesn't hold (vehicles, turrets, mines) takes
 * the kill list's picture (0x006B9A50 by cause). Drawn from the match HUD's draw (sub_001C7C60). Nothing while the winner
 * is shown. */
static struct { int on, show, slot, killer; uint32_t cause; char name[48]; } s_recap[2];

/* The XML_MP_WEAPON number behind a cause, 0 = none the wheel shows. */
static uint32_t recap_weapon(uint32_t c)
{
    if (c >= 1 && c <= 3) return 4;                                     /* Sturm 21 */
    if (c == 4 || c == 5) return 2;                                     /* Widowmaker */
    if (c >= 6 && c <= 8) return 3;                                     /* Bazooka */
    if (c == 9 || c == 10 || (c >= 73 && c <= 77)) return 5;            /* Dagger */
    if (c == 11 || c == 12) return 1;                                   /* DP 500 */
    if (c == 15) return 8;                                              /* Strayfur */
    if (c >= 16 && c <= 18) return 9;                                   /* Hogster */
    if (c == 19 || c == 20 || (c >= 78 && c <= 80)) return 10;          /* Sabre */
    if (c >= 21 && c <= 23) return 11;                                  /* Sinurator */
    if ((c >= 24 && c <= 30) || c == 98) return 12;                     /* a grenade */
    if (c == 67 || c == 68 || c == 90 || c == 101) return 45;           /* Fauster */
    return 0;
}

/* The picture's number, 0 = none. */
static uint32_t recap_picture(uint32_t cause)
{
    const uint32_t w = recap_weapon(cause), sel = MEM32(0x006BD92Cu);
    uint32_t pic = 0xFFFFFFFFu;
    if (w)
        pic = MEM32((ptr_ok(sel) && MEM32(sel + 4u) == 1u ? 0x006B9148u : 0x006B8EE8u) + w * 8u);
    if (pic == 0xFFFFFFFFu && cause < 102u)
        pic = MEM32(0x006B9A50u + cause * 4u);
    return pic == 0xFFFFFFFFu ? 0 : pic;
}

static void recap_name(int slot, char *out, size_t n)
{
    size_t k = 0;
    int i;
    out[0] = 0;
    if (slot < 0 || slot >= 16)
        return;
    name_fallback(slot);
    for (i = 0; i < 31 && s_wname[slot][i] && k + 4 < n; i++) {
        const unsigned c = s_wname[slot][i];
        if (c == '%' || c == '#')
            continue;
        if (c < 0x80)
            out[k++] = (char)c;
        else if (c < 0x800) {
            out[k++] = (char)(0xC0 | (c >> 6));
            out[k++] = (char)(0x80 | (c & 0x3F));
        } else {
            out[k++] = (char)(0xE0 | (c >> 12));
            out[k++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[k++] = (char)(0x80 | (c & 0x3F));
        }
    }
    out[k] = 0;
}

void gm_death_recap_frame(void)
{
    int views = MEM8(0x0084A144u) + 1, v;
    if (views > 2)
        views = 2;
    for (v = 0; v < 2; v++) {
        const int slot = v < views ? (int8_t)MEM8(LOCAL_IDX + (uint32_t)v) : -1;
        const uint32_t c = slot >= 0 ? char_of(slot) : 0, ctl = c ? ctl_of(c) : 0;
        const int dead = ctl && (MEM8(ctl + 0x204u) == 2u || MEM8(ctl + 0x204u) == 0x10u);
        if (!dead) {
            s_recap[v].on = s_recap[v].show = 0;
            continue;
        }
        if (!s_recap[v].on || s_recap[v].slot != slot) {
            const int k = (int8_t)MEM8(ctl + 0x3A4u) - 1;
            s_recap[v].on = 1;
            s_recap[v].slot = slot;
            s_recap[v].killer = k;
            s_recap[v].cause = MEM32(ctl + 0x3A8u) & 0xFFu;
            s_recap[v].name[0] = 0;
            if (k >= 0 && k < 16 && k != slot && char_of(k))
                recap_name(k, s_recap[v].name, sizeof s_recap[v].name);
            fprintf(stderr, "[RECAP] view %d: slot %d killed by %d (%s), cause %u, picture %u\n", v, slot, k,
                    s_recap[v].name, s_recap[v].cause, recap_picture(s_recap[v].cause));
        }
        /* only the countdown: the follow cam and the respawn-point pick come after it */
        s_recap[v].show = (int16_t)MEM16(ctl + 0x212u) > 0 && follow_target(v) < 0 && !gm_showing_winner();
    }
}

extern void sub_001CAAA0(void);         /* a flat picture of the match HUD (its four corners, picture, colour, ...) */
extern void sub_003D49A0(void);         /* the font's set-up (cdecl name, font) */
extern void sub_003D4F60(void);         /* a text's size (eax = text; cdecl max, &w, &h, tail) */
static uint32_t s_recap_buf;            /* guest: four corners (+0), the measure's w, h (+0x20) */

/* A text's width at the scale printed last, measured as the weapon wheel does (0x001CA66D). */
static float recap_text_width(uint32_t text)
{
    const uint32_t font = MEM32(0x006BAF28u), cur = MEM32(0x00776184u);
    const float scale = MEMF(0x0077615Cu);
    Regs r;
    if (!ptr_ok(font))
        return 0.0f;
    regs_save(&r);
    if (cur != 0x008072F4u) {
        g_esp -= 4; MEM32(g_esp) = cur;
        g_esp -= 4; MEM32(g_esp) = 0x00587BE4u;
        g_esp -= 4; MEM32(g_esp) = 0;
        sub_003D49A0();
        regs_load(&r);
    }
    MEM32(0x0080767Cu) = MEM32(font + 0xCu);
    MEM32(0x00807688u) = MEM32(font + 0x10u);
    MEM32(0x0084B508u) = MEM32(0x008497DCu);
    MEMF(0x0080765Cu) = MEMF(0x00807660u) = scale;
    MEM32(0x00776180u) = 0;
    MEMF(s_recap_buf + 0x20u) = 0.0f;
    g_eax = text;
    g_esp -= 4; MEM32(g_esp) = 0x005F59F0u;
    g_esp -= 4; MEM32(g_esp) = s_recap_buf + 0x24u;
    g_esp -= 4; MEM32(g_esp) = s_recap_buf + 0x20u;
    g_esp -= 4; MEM32(g_esp) = 0x7FFFFFFFu;
    g_esp -= 4; MEM32(g_esp) = 0x001CA70Cu;   /* as from the wheel (sub_003D4F60: the letters' width) */
    sub_003D4F60();
    regs_load(&r);
    return MEMF(s_recap_buf + 0x20u);
}

static void recap_quad(float x, float y, float half, uint32_t pic, uint32_t colour)
{
    const uint32_t b = s_recap_buf;
    const uint32_t args[11] = { b, b + 8u, b + 0x10u, b + 0x18u, pic, colour, 2u, 4u, 0u, 2u, 0u };
    Regs r;
    int i;
    for (i = 0; i < 4; i++) {
        MEMF(b + 8u * (uint32_t)i) = x + (i & 1 ? half : -half);
        MEMF(b + 8u * (uint32_t)i + 4u) = y + (i & 2 ? half : -half);
    }
    regs_save(&r);
    for (i = 10; i >= 0; i--) {
        g_esp -= 4;
        MEM32(g_esp) = args[i];
    }
    g_esp -= 4;
    MEM32(g_esp) = 0x001CA66Bu;         /* as from the weapon wheel's draw: its pictures' place, round the middle */
    g_eax = 0;
    g_ecx = 3;                          /* as the use prompt's picture (0x001C9F56) */
    sub_001CAAA0();
    regs_load(&r);
}

void gm_death_recap_draw(int v)
{
    static const int ys[3] = { 438, 197, 438 };      /* below the radar and the weapon panel */
    const float half = 18.0f, gap = 6.0f, mid = 13.0f;      /* mid: the text hangs below its y, this far to its middle */
    char line[160];
    uint32_t pic = 0, ws;
    int k, y;
    if (v < 0 || v > 1 || !s_recap[v].show)
        return;
    k = s_recap[v].killer;
    y = ys[MEM8(0x0084A144u) == 0 ? 0 : 1 + v];
    if (s_recap[v].cause == 83u)        /* a fall: the game books it as the player's own kill */
        snprintf(line, sizeof line, "%s", tr(N_("You fell")));
    else if (k == s_recap[v].slot)
        snprintf(line, sizeof line, "%s", tr(N_("You killed yourself")));
    else if (k < 0 || k >= 16 || !s_recap[v].name[0])
        snprintf(line, sizeof line, "%s", tr(N_("You died")));
    else {
        const uint32_t me = char_of(s_recap[v].slot), him = char_of(k);
        pic = recap_picture(s_recap[v].cause);
        snprintf(line, sizeof line, !gm_no_teams() && me && him && team_of(me) == team_of(him)
                     ? tr(N_("Your teammate %s killed you")) : tr(N_("%s killed you")), s_recap[v].name);
    }
    if (!s_recap_buf)
        s_recap_buf = guest_alloc(0x40u);
    if (!s_recap_buf || !(ws = wstr_set(WS_LINE, line)))
        return;
    print_centred_at(ws, 320 + (pic ? (int)(half + gap * 0.5f) : 0), y, 0.8f);
    if (pic) {
        const float x = 320.0f + half + gap * 0.5f - recap_text_width(ws) * 0.5f - gap - half;
        recap_quad(x + 1.5f, (float)y + mid + 1.5f, half, pic, 0xB4000000u);
        recap_quad(x, (float)y + mid, half, pic, 0xFFFFFFFFu);
    }
}

/* To-do 467 (find 3): a name goes to the font printf as its format, so '%' and '#' in it are read as numbers nobody
 * gave ("%d%d%x" showed as "194954973619464611001"): left out, as wstr_set and winner_note do. */
static void winner_name_draw(void)
{
    int nv, v, i, n = 0;
    uint32_t s;
    if (!hold_on() || s_show_winner < 0 || !s_wname[s_show_winner][0] || !(s = wstr(WS_NAME0)))
        return;
    for (i = 0; i < 31 && s_wname[s_show_winner][i]; i++)
        if (s_wname[s_show_winner][i] != '%' && s_wname[s_show_winner][i] != '#')
            MEM16(s + 2u * (uint32_t)n++) = s_wname[s_show_winner][i];
    MEM16(s + 2u * (uint32_t)n) = 0;
    nv = (int)MEM32(VIEWS_M1) + 1;
    if (nv > 2)
        nv = 2;
    for (v = 0; v < nv; v++)
        print_centred(s, nv == 1 ? 120 : v == 0 ? 52 : 292, 1.3f);
}

/* ---- online: the match's state to the joiners (KIND_RULES after the mode) ------------------------------- */

static volatile LONG s_txlock, s_rxlock;
static uint8_t s_tx[GM_RULES_EXT_MAX - 1];      /* the GG settings byte goes before it */
static int s_ntx;
static uint8_t s_rx[GM_RULES_EXT_MAX - 1];
static int s_nrx;
static DWORD s_rx_at;
static DWORD s_rx_used_at;

static void lock(volatile LONG *l)
{
    while (InterlockedCompareExchange(l, 1, 0) != 0)
        Sleep(0);
}

static void unlock(volatile LONG *l)
{
    InterlockedExchange(l, 0);
}

/* [0] Gun Game's settings (bit 0 Reverse, bit 1 Abilities: sent in the lobby too, before any class is made), then
 * the match's state (host_tx). */
int gm_rules_fill_ext(uint8_t *out, int cap)
{
    int n = 1;
    if (cap < 1)
        return 0;
    out[0] = (uint8_t)((gm_gg_reverse_chosen() ? 1u : 0u) | (gm_gg_abilities_chosen() ? 2u : 0u));
    lock(&s_txlock);
    /* To-do 467 (find 7): only while a match runs. The last match's state went out from the lobby too, and a joiner
     * whose next match had begun (the host a moment behind) took its winner or showdown for this one's. */
    if (MEM32(SESSION) != 3u)
        s_ntx = 0;
    if (s_ntx > 0 && s_ntx + 1 <= cap) {
        memcpy(out + 1, s_tx, (size_t)s_ntx);
        n += s_ntx;
    }
    unlock(&s_txlock);
    return n;
}

void gm_rules_heard_ext(const uint8_t *p, int len)
{
    if (len <= 0)
        return;
    if (InterlockedExchange(&s_heard_gg, p[0] & 3u) != (LONG)(p[0] & 3u))
        fprintf(stderr, "[GG] the host's Gun Game settings heard: Weapon Order %s, Abilities %s\n",
                p[0] & 1u ? "Reverse" : "Normal", p[0] & 2u ? "On" : "Off");
    p++;
    len--;
    if (len <= 0 || len > (int)sizeof s_rx)
        return;
    lock(&s_rxlock);
    memcpy(s_rx, p, (size_t)len);
    s_nrx = len;
    s_rx_at = GetTickCount();
    unlock(&s_rxlock);
}

/* The host, every frame: [0] flags (1 showdown, 2 decided with a winner, 4 a plan follows), [1..3] the winner's key
 * (id, j), [4] the tied players' count, 3 bytes a key each, then the plan's count and per player its key and where
 * it spawns next (s16 x y z, yaw): 10 bytes each; players still loading into the match first (to-do 479). */
static void host_tx(void)
{
    static DWORD plan_at;
    uint8_t b[sizeof s_tx];             /* 16 players: 1 + 3 + 1 + 48 + 1 + 160 = 214 */
    int n = 0, p, cnt_at;
    uint16_t id;
    uint8_t j;
    DWORD now = GetTickCount();
    b[n++] = (uint8_t)((s_showdown ? 1 : 0) | (s_show_winner >= 0 ? 2 : 0) | 4);
    if (s_show_winner >= 0 && key_of(s_show_winner, &id, &j)) {
        b[n++] = (uint8_t)id; b[n++] = (uint8_t)(id >> 8); b[n++] = j;
    } else {
        b[0] &= (uint8_t)~2u;
        b[n++] = 0; b[n++] = 0; b[n++] = 0;
    }
    cnt_at = n++;
    b[cnt_at] = 0;
    if (s_showdown)
        for (p = 0; p < 16; p++)
            if ((s_tied >> p & 1u) && n + 3 + 1 <= (int)sizeof b && key_of(p, &id, &j)) {
                b[n++] = (uint8_t)id; b[n++] = (uint8_t)(id >> 8); b[n++] = j;
                b[cnt_at]++;
            }
    if (now - plan_at >= PLAN_MS) {     /* each player's next spawn, no two on one candidate */
        uint8_t taken[MAX_CANDS];
        uint32_t keys[16];
        int np = nplayers(), nh = MEMF(CLOCK) >= LATE_S ? human_keys(keys) : 0, h;
        memset(taken, 0, sizeof taken);
        plan_at = now;
        s_nplan = 0;
        for (p = 0; p < np; p++)        /* the humans of the session without a character here: they are joining now */
            if (present(p) && key_of(p, &id, &j))
                for (h = 0; h < nh; h++)
                    if (keys[h] == ((uint32_t)id << 8 | j))
                        keys[h--] = keys[--nh];
        for (h = 0; h < nh; h++) {
            Cand cd;
            float d;
            const int k = pick_spawn(-1, 0, &d, taken);
            if (k < 0 || !cand_get(k, &cd))
                break;
            taken[k] = 1;
            s_plan[s_nplan].id = (uint16_t)(keys[h] >> 8);
            s_plan[s_nplan].j = (uint8_t)keys[h];
            s_plan[s_nplan].used = 1;
            s_plan[s_nplan].c = cd;
            s_nplan++;
        }
        for (p = 0; p < np && s_nplan < 16; p++) {
            Cand cd;
            float d;
            int k;
            if (!present(p) || !key_of(p, &id, &j))
                continue;
            k = pick_spawn(p, 0, &d, taken);
            if (k < 0 || !cand_get(k, &cd))
                continue;
            taken[k] = 1;
            s_plan[s_nplan].id = id;
            s_plan[s_nplan].j = j;
            s_plan[s_nplan].used = 1;
            s_plan[s_nplan].c = cd;
            s_nplan++;
        }
    }
    cnt_at = n++;
    b[cnt_at] = 0;
    for (p = 0; p < s_nplan && n + 10 <= (int)sizeof b; p++) {
        int16_t x = (int16_t)lrintf(s_plan[p].c.p[0]), y = (int16_t)lrintf(s_plan[p].c.p[1]);
        int16_t z = (int16_t)lrintf(s_plan[p].c.p[2]);
        b[n++] = (uint8_t)s_plan[p].id; b[n++] = (uint8_t)(s_plan[p].id >> 8); b[n++] = s_plan[p].j;
        b[n++] = (uint8_t)x; b[n++] = (uint8_t)((uint16_t)x >> 8);
        b[n++] = (uint8_t)y; b[n++] = (uint8_t)((uint16_t)y >> 8);
        b[n++] = (uint8_t)z; b[n++] = (uint8_t)((uint16_t)z >> 8);
        b[n++] = s_plan[p].c.yaw;
        b[cnt_at]++;
    }
    lock(&s_txlock);
    memcpy(s_tx, b, (size_t)n);
    s_ntx = n;
    unlock(&s_txlock);
}

/* A joiner, every frame: the host's latest state, the keys made this machine's slots. */
static void joiner_rx(void)
{
    uint8_t b[sizeof s_rx];
    int n, i, at = 0, cnt;
    DWORD at_time;
    lock(&s_rxlock);
    n = s_nrx;
    at_time = s_rx_at;
    memcpy(b, s_rx, sizeof b);
    unlock(&s_rxlock);
    if (n < 5 || at_time == s_rx_used_at)
        return;
    s_rx_used_at = at_time;
    if (b[0] & 2u) {
        s_win_id = (uint16_t)(b[1] | b[2] << 8);
        s_win_j = b[3];
        s_win_heard = 1;
    }
    at = 4;
    cnt = b[at++];
    if ((b[0] & 1u) && cnt > 0) {
        uint32_t tied = 0;
        for (i = 0; i < cnt && at + 3 <= n; i++, at += 3) {
            int s = slot_of_key((uint16_t)(b[at] | b[at + 1] << 8), b[at + 2]);
            if (s >= 0 && s < 16)
                tied |= 1u << s;
        }
        if (!s_showdown) {
            s_showdown = 1;
            s_sd_done = 0;
            s_sd_at = GetTickCount();
            fprintf(stderr, "[FFA] the host's showdown heard (mask %04X here)\n", tied);
        }
        s_tied = tied;
    } else
        at += 3 * cnt;
    if ((b[0] & 4u) && at < n) {
        cnt = b[at++];
        s_nplan = 0;
        for (i = 0; i < cnt && at + 10 <= n && s_nplan < 16; i++, at += 10) {
            Plan *pl = &s_plan[s_nplan++];
            pl->id = (uint16_t)(b[at] | b[at + 1] << 8);
            pl->j = b[at + 2];
            pl->used = 1;
            pl->c.p[0] = (float)(int16_t)(b[at + 3] | b[at + 4] << 8);
            pl->c.p[1] = (float)(int16_t)(b[at + 5] | b[at + 6] << 8);
            pl->c.p[2] = (float)(int16_t)(b[at + 7] | b[at + 8] << 8);
            pl->c.yaw = b[at + 9];
            pl->c.game = -1;
        }
        s_plan_at = at_time;
    }
}

/* ---- a joiner's start spot ------------------------------------------------------------------------ */

#define START_FIX_MS 4000u              /* a joiner's player may be moved this long after its match-start placement */
#define START_NEAR   200.0f             /* ... when another living player stands this close: two on one spot read 60 to
                                           135 apart; 500 (until 2026-12-18) moved a player a bot ran past */
#define START_STILL  100.0f             /* ... and it is still this close to where it was placed */
#define MOVE_FRAMES  10

static uint32_t s_start_fixed;          /* local slots already moved in this match */
static int s_move_slot = -1, s_move_left;
static Cand s_move_c;
static int s_start_said;                /* the "not moved" line given in this match */
static int s_why_slot = -1, s_why_plan; /* the last check: whose, the nearest player, the host's plan there */
static float s_why_near;

/* Online, a joiner: its player is not on the host yet when the host plans the match start, and the spot it takes
 * (start_rank) may still hold another player: somebody who respawned there when it joins a match under way, or a player
 * list that was not the same everywhere. Within START_FIX_MS of the start, a local player still standing where it was
 * placed with another living player within START_NEAR goes to the host's plan for it (far from everyone, as for a
 * respawn), once. The move lasts MOVE_FRAMES frames: the character's next step undid a single write (the console's tp). */
static void joiner_start_fix(void)
{
    DWORD now = GetTickCount();
    int nv, v;
    if (s_move_left > 0) {
        uint32_t c = char_of(s_move_slot);
        s_move_left--;
        char_place(c, s_move_c.p, s_move_c.yaw);        /* the facing too (it wrote +0x114 alone, 90 off and undone) */
        return;
    }
    if (!s_start_at || now - s_start_at > START_FIX_MS) {
        if (s_start_at && !s_start_said && !s_start_fixed) {
            s_start_said = 1;
            if (s_why_slot < 0)
                fprintf(stderr, "[FFA] start spot: no local player placed and alive in the first %u s\n",
                        START_FIX_MS / 1000u);
            else
                fprintf(stderr, "[FFA] start spot: player %d not moved (nearest player %.0f away, the host's plan "
                        "for it %s)\n", s_why_slot, s_why_near, s_why_plan ? "heard" : "not heard");
        }
        return;
    }
    nv = (int)MEM32(VIEWS_M1) + 1;
    if (nv > 2)
        nv = 2;
    for (v = 0; v < nv; v++) {
        int i = (int8_t)MEM8(LOCAL_IDX + (uint32_t)v), j, placed = -1;
        uint32_t c = char_of(i);
        float here[3], near_d, plan_d;
        Cand cd;
        if (i < 0 || i >= 16 || (s_start_fixed >> i & 1u) || !alive(i, -1))
            continue;
        for (j = 0; j < s_nstart; j++)
            if (s_start_idx[j] == i)
                placed = j;
        if (placed < 0)
            continue;
        here[0] = MEMF(c + 0x78u); here[1] = MEMF(c + 0x7Cu); here[2] = MEMF(c + 0x80u);
        if (dist3(here, s_start_pos[placed]) > START_STILL)
            continue;                   /* it has walked off: playing */
        near_d = nearest(here, i, 0);
        s_why_slot = i;
        s_why_near = near_d;
        s_why_plan = plan_for(i, &cd);
        if (near_d < 0.0f || near_d >= START_NEAR || !s_why_plan)
            continue;
        plan_d = nearest(cd.p, i, 0);
        if (plan_d >= 0.0f && plan_d <= near_d)
            continue;
        s_start_fixed |= 1u << i;
        s_move_slot = i;
        s_move_c = cd;
        s_move_left = MOVE_FRAMES;
        fprintf(stderr, "[FFA] start spot: player %d stood %.0f from another player; moved to the host's plan "
                "(%.0f %.0f %.0f), %.0f from the nearest\n", i, near_d, cd.p[0], cd.p[1], cd.p[2], plan_d);
        return;
    }
}

/* ---- every frame -------------------------------------------------------------------------------- */

/* The winner for the results screen (winner_screen.c), while the match still has his character: "[NAME] Wins" in the
 * player's language and his class now. */
static void winner_note(void)
{
    const int w = MEM8(ENDING) ? s_end_winner : s_show_winner;
    uint16_t t[64];
    const char *f;
    int n = 0, i;
    if ((!s_show_at && !MEM8(ENDING)) || w < 0 || w >= 16 || !char_of(w))
        return;
    name_fallback(w);
    if (!s_wname[w][0])
        return;
    f = tr(N_("%s Wins"));
    for (i = 0; f[i] && n < 63;) {
        const unsigned char c = (unsigned char)f[i];
        if (c == '%' && f[i + 1] == 's') {
            int k;
            for (k = 0; k < 32 && s_wname[w][k] && n < 63; k++)
                if (s_wname[w][k] != '%' && s_wname[w][k] != '#')
                    t[n++] = s_wname[w][k];
            i += 2;
        } else if (c < 0x80u) {
            t[n++] = c;
            i++;
        } else if (c < 0xE0u) {
            t[n++] = (uint16_t)((c & 0x1Fu) << 6 | ((unsigned char)f[i + 1] & 0x3Fu));
            i += 2;
        } else {
            t[n++] = (uint16_t)((c & 0x0Fu) << 12 | ((unsigned char)f[i + 1] & 0x3Fu) << 6
                                | ((unsigned char)f[i + 2] & 0x3Fu));
            i += 3;
        }
    }
    t[n] = 0;
    winner_screen_note(w, char_of(w), t);
}

/* Number of Lives in Gun Game (the user 2026-12-15: "Gun game always has unlimited lives"): its row is not in Configure
 * then (online_menus.c), and a number picked before for another mode must not count: the match's own byte reads off
 * from the match's setup on (no lives on the HUD, nobody out), and goes back once the menus run again, so the next
 * Free for All has it as picked. */
static void lives_off(void)
{
    if (!MEM8(LIVES_ON))
        return;
    s_lives_kept = MEM8(LIVES_ON);
    MEM8(LIVES_ON) = 0;
    fprintf(stderr, "[GG] Number of Lives read as off (Gun Game: unlimited lives)\n");
}

void gm_lives_back(void)
{
    if (s_lives_kept && MEM32(SESSION) != 3u) {
        if (!MEM8(LIVES_ON))
            MEM8(LIVES_ON) = s_lives_kept;
        s_lives_kept = 0;
    }
}

/* mp_match_setup: a new match; everything of the last one forgotten. */
void gm_match_setup(void)
{
    memset(s_recap, 0, sizeof s_recap);     /* to-do 509 */
    s_kept = 0;                         /* to-dos 467, 470: the match taken over is over, its mode with it */
    if (gm_gg_next(-1))
        lives_off();
    else if (s_lives_kept) {
        MEM8(LIVES_ON) = s_lives_kept;
        s_lives_kept = 0;
    }
    winner_screen_reset();
    memset(s_sight, 0, sizeof s_sight);
    s_showdown = 0;
    s_tied = s_sd_done = 0;
    s_end_winner = -1;
    s_end_reason = 0;
    s_end_seen_at = 0;
    s_end_said = 0;
    s_show_winner = -1;
    s_show_reason = 0;
    s_show_at = 0;
    s_rows_logged = 0;
    s_built_logged = 0;
    memset(s_wname, 0, sizeof s_wname);
    s_win_heard = 0;
    s_nplan = 0;
    s_plan_at = 0;
    s_nstart = 0;
    s_start_at = 0;
    s_start_fixed = 0;
    s_move_left = 0;
    s_start_said = 0;
    s_why_slot = -1;
    memset(s_name, 0, sizeof s_name);
    memset(s_stage, 0, sizeof s_stage);
    s_far = 0;
    memset(s_hurt_at, 0, sizeof s_hurt_at);
    memset(s_blast_at, 0, sizeof s_blast_at);
    memset(s_built, 0, sizeof s_built);
    memset(s_bk, 0, sizeof s_bk);
    s_bk_said = s_bk_said_reach = s_bk_said_probe = 0;
    s_rebuild = 0;
    if (s_anim_on && !gm_gg())
        gg_anims_off();
    memset(s_given_at, 0, sizeof s_given_at);
    memset(s_pick_at, 0, sizeof s_pick_at);
    lock(&s_rxlock);
    s_nrx = 0;
    unlock(&s_rxlock);
    lock(&s_txlock);
    s_ntx = 0;
    unlock(&s_txlock);
}

/* After task_mp_update (where the round-end check ran): the joiner's copy of the host's state, the showdown's lives,
 * the host's state for the joiners, and once the match is decided the winner shown for HOLD_MS (the end countdown
 * held at 1; no hits meanwhile, gm_hit_ignored) before the game's end goes on. */
void gm_mp_frame(void)
{
    uint32_t task;
    if (g_xbox_mem_offset && MEM8(MP_FLAG) && MEM32(SESSION) == 3u) {
        gm_points_turn();
        spots_check();                  /* the game thread (the camera's wall test is not safe elsewhere) */
        open_fields_routes(gm_no_teams());  /* after the spots: they are picked by the links as the level has them */
        open_fields_frame(gm_no_teams());
    }
    if (!gm_no_teams() || MEM32(SESSION) != 3u)
        return;
    if (joiner())
        joiner_rx();
    if (joiner() && !MEM8(ENDING))
        joiner_start_fix();
    if (gm_gg() && !MEM8(ENDING))
        gg_frame();
    if (s_showdown && !MEM8(ENDING))
        showdown_apply();
    if (!joiner() && net_rules_networked())
        host_tx();
    if (joiner() && s_win_heard && s_show_winner < 0) {
        static uint32_t said_key = 0xFFFFFFFFu;
        s_show_winner = s_end_winner = slot_of_key(s_win_id, s_win_j);
        if (s_show_winner < 0 && said_key != ((uint32_t)s_win_id << 8 | s_win_j)) {
            said_key = (uint32_t)s_win_id << 8 | s_win_j;
            fprintf(stderr, "[FFA] the host's winner heard (key %04X.%u) but no player here has it\n", s_win_id,
                    s_win_j);
        }
        name_fallback(s_show_winner);
        if (s_show_winner >= 0 && !MEM8(ENDING))
            s_show_at = GetTickCount() ? GetTickCount() : 1u;
    }
    if (s_show_at && !s_end_said) {
        char nm[32];
        int i;
        s_end_said = 1;
        for (i = 0; i < 31 && s_show_winner >= 0 && s_wname[s_show_winner][i]; i++)
            nm[i] = s_wname[s_show_winner][i] < 0x80u ? (char)s_wname[s_show_winner][i] : '?';
        nm[i] = 0;
        fprintf(stderr, "[FFA] the winner shown: player %d (%s)\n", s_show_winner, i ? nm : "no name known");
    }
    if (hold_on())
        winner_name_draw();
    winner_note();
    (void)task;
    if (MEM8(ENDING) && !s_end_seen_at)
        s_end_seen_at = GetTickCount() ? GetTickCount() : 1u;
}
