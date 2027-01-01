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
#include "follow_cam.h"
#include "custom_maps.h"                /* to-do 444 */
#include "game_modes.h"
#include "auto_balance.h"
#include "infection.h"
#include "juggernaut.h"
#include "net_xnet.h"                   /* net_xnet_rules_now */
#include "open_fields.h"
#include "winner_screen.h"
#include "match_awards.h"
#include "net_bots.h"                   /* a stand-in's entry: its name */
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
#define NO_TASKS     0x00862C66u        /* u8: this match is a deathmatch, what the map's script asks: no flags, no flag jobs */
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
static int s_team_limit;                /* Team Deathmatch's: a team's kills (0 = Off, the user's default; to 100) */
static int s_gg_reverse;                /* Gun Game's Weapon Order: 0 Normal, 1 Reverse */
static int s_gg_abilities = 1;          /* Gun Game's Abilities (the Med Gun and the Hacker): 1 On */
static volatile LONG s_heard_mode = -1; /* a joiner: the host's mode, -1 not heard */
static volatile LONG s_heard_limit;     /* Free for All's, or with Team Deathmatch the team's */
static volatile LONG s_heard_gg = 2;    /* a joiner: the host's Gun Game settings (bit 0 Reverse, bit 1 Abilities) */
static int s_said_mode = -1;
/* To-do 467 (find 1): the host left and this copy took its game over (gm_host_moving / gm_host_moved): the mode, the
 * Kill Limit and Gun Game's settings it heard from that host stay while that match lasts, its results board included
 * (until the session ended before to-do 470: the next match in that lobby is the new host's own). Before, the new host went by
 * its own pick and told the others: a Gun Game match went on as Team Deathmatch for everybody. */
static int s_kept;                      /* 1 = the three below are in force, not this copy's own pick */
static int s_kept_mode, s_kept_limit, s_kept_gg;
/* Party mutators (to-do 511). They travel in the rules message's options byte [5] (all bits: docs/research/
 * plans-after-1.2.0/511-party-mutators.md "The one allocation"): bits 0-2 the weapon set (to-do 438), 3-6 the mutators,
 * 7 kept for Allow Spectators (to-do 441). */
#define OPT_MUT_SHIFT 3
static int s_mut;                       /* this copy's own mutators (GM_MUT_*) */
static int s_set;                       /* this copy's own weapon set (GM_SET_*, to-do 438) */
static int s_kept_opts;                 /* the old host's options byte, as s_kept_gg */
/* The rules message's byte [6] (to-do 439): the settings of the mode in [2] alone. Infection: bits 0-1 how many start as
 * Tediz. King of the Hill and Hold the Bat: planned in docs/research/plans-after-1.2.0/439-infection.md. */
static int s_inf_start = 1;             /* this copy's own pick: one in four */
static int s_inf_instant;               /* ... the infected's Dagger kills with one hit (byte [6] bit 2) */
#define INF_INSTANT 4
static int s_jug_points = 20;           /* Juggernaut (to-do 523), bits 0-5: the points that win ("first to 20"), 0 Off */
static int s_kept_own;                  /* the old host's byte */
/* Friendly Fire (to-do 550; the user 2026-12-27: "The vanilla game has friendly fire at all times. We can add a "Friendly Fire"
 * toggle to map settings."), the host's: the rules message's byte [7], bit 0 = off. */
static int s_ff = 1, s_kept_ff = 1;
static volatile LONG s_heard_more;      /* a joiner: the host's byte */
#define MORE_FF_OFF 1
static volatile LONG s_heard_own = 1;   /* a joiner: the host's */
static volatile LONG s_heard_opts;      /* a joiner: the host's options byte */

const char *gm_mode_name(int mode)
{
    return mode == GM_ATTACK ? "Attack and Defend" : mode == GM_JUG ? "Juggernaut" : mode == GM_INF ? "Infection" : mode == GM_GG ? "Gun Game" : mode == GM_FFA ? "Free for All"
           : mode == GM_TDM ? "Team Deathmatch" : "Map";
}

/* 5 to 7 are kept for the modes to come (game_modes.h): a number this version has no rules for is never in force. */
int gm_mode_known(int mode)
{
    return (mode >= GM_MAP && mode <= GM_INF) || mode == GM_JUG || mode == GM_ATTACK;
}

/* A mode of ours, over the game's own deathmatch rules. */
static int is_ours(int mode)
{
    return mode > GM_TDM && gm_mode_known(mode);
}

/* settings.ini's and the console's words, by number. */
static const char *const k_mode_word[] = { "map", "tdm", "ffa", "gg", "infection", "", "", "juggernaut", "attack" };

const char *gm_mode_word(int mode)
{
    return k_mode_word[gm_mode_known(mode) ? mode : GM_TDM];
}

/* The Gamemode row's values in their order; a new mode goes at the end. A custom map's file names its modes in the same order
 * (custom_maps.c, k_cm_mode). */
static const uint8_t k_gm_row[] = { GM_MAP, GM_TDM, GM_FFA, GM_GG, GM_INF, GM_JUG };

int gm_rows(void)
{
    return (int)sizeof k_gm_row;
}

int gm_of_row(int v)
{
    return v == CMAP_ATTACK ? GM_ATTACK : v >= 0 && v < gm_rows() ? k_gm_row[v] : v >= CMAP_ONEFLAG && v <= CMAP_THREE ? GM_MAP : GM_TDM;   /* (a custom map's four more: the Map mode under other rules) */
}

int gm_row_of(int gm)
{
    int v;
    if (gm == GM_ATTACK)
        return CMAP_ATTACK;
    for (v = 0; v < gm_rows(); v++)
        if (k_gm_row[v] == gm)
            return v;
    return 1;
}

int gm_mode_parse(const char *s)
{
    int i;
    for (i = 0; s && i < (int)(sizeof k_mode_word / sizeof k_mode_word[0]); i++)
        if (gm_mode_known(i) && !_stricmp(s, k_mode_word[i]))
            return i;
    return -1;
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
    else if (e && (!_stricmp(e, "infection") || !strcmp(e, "4")))
        s_mode = GM_INF;
    else if (e && (!_stricmp(e, "juggernaut") || !strcmp(e, "7")))
        s_mode = GM_JUG;
    else if (e && (!_stricmp(e, "map") || !strcmp(e, "0")))
        s_mode = GM_MAP;
    e = getenv("RECOMP_KILL_LIMIT");
    if (e && *e) {
        int n = atoi(e);
        s_kill_limit = n < 0 ? 0 : n > 50 ? 50 : n;
    }
    e = getenv("RECOMP_TEAM_KILL_LIMIT");
    if (e && *e)
        s_team_limit = atoi(e) < 0 ? 0 : atoi(e) > 100 ? 100 : atoi(e);
    e = getenv("RECOMP_GG_ORDER");
    if (e && *e)
        s_gg_reverse = !_stricmp(e, "reverse") || !strcmp(e, "1");
    e = getenv("RECOMP_GG_ABILITIES");
    if (e && *e)
        s_gg_abilities = !(*e == '0' || !_stricmp(e, "off"));
    e = getenv("RECOMP_MUTATORS");
    if (e && *e && gm_mut_parse(e) >= 0)
        s_mut = gm_mut_parse(e);
    e = getenv("RECOMP_WEAPON_SET");
    if (e && *e && gm_set_parse(e) >= 0)
        s_set = gm_set_parse(e);
    e = getenv("RECOMP_JUGGERNAUT_POINTS");
    if (e && *e)
        s_jug_points = atoi(e) < 0 ? 0 : atoi(e) > 50 ? 50 : atoi(e);
    e = getenv("RECOMP_INFECTION_START");
    if (e && *e)
        s_inf_start = !_stricmp(e, "one") ? 0 : !_stricmp(e, "third") ? 2 : !_stricmp(e, "half") ? 3 : 1;
    e = getenv("RECOMP_INFECTION_INSTANT");
    if (e && *e)
        s_inf_instant = *e != '0';
    e = getenv("RECOMP_FRIENDLY_FIRE");
    if (e && *e)
        s_ff = *e != '0';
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
    if (gm_mode_known(mode) && mode != gm_chosen()) {
        s_mode = s_kept_mode = mode;    /* (s_kept_*: read only while a host's settings are kept) */
        fprintf(stderr, "[FFA] this copy's game mode: %s\n", gm_mode_name(mode));
        mpo_set("game_mode", gm_mode_word(mode));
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

/* Team Deathmatch's Kill Limit (the user 2026-12-31: "Add a kill limit for team death match, so games can end when a team hits a
 * certain number of kills ... off by default ... in increments of 5, from off to 100"), a value of its own beside Free for
 * All's. It rides in the same byte of the host's rules (gm_rules_fill). */
int gm_team_limit_chosen(void)
{
    read_env();
    return s_tour_mode ? 0 : s_kept && !is_ours(s_kept_mode) ? s_kept_limit : s_team_limit;
}

void gm_team_limit_choose(int kills)
{
    char n[8];
    read_env();
    if (kills < 0 || kills > 100 || kills == gm_team_limit_chosen())
        return;
    s_team_limit = kills;
    if (s_kept && !is_ours(s_kept_mode))
        s_kept_limit = kills;
    fprintf(stderr, "[TDM] this copy's Kill Limit for a team: %d%s\n", kills, kills ? "" : " (Off)");
    snprintf(n, sizeof n, "%d", kills);
    mpo_set("team_kill_limit", n);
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

int gm_joiner(void)
{
    return joiner();
}

/* ---- Infection's setting (to-do 439): how many start as Tediz ------------------------------------------------ */
static const char *const k_inf_word[4] = { "one", "quarter", "third", "half" };

/* This copy's byte [6]: its own pick's settings, or the old host's in a match taken over. */
static int own_byte(void)
{
    read_env();
    return s_kept ? s_kept_own : gm_chosen() == GM_INF ? (s_inf_start & 3) | (s_inf_instant ? INF_INSTANT : 0)
         : gm_chosen() == GM_JUG ? s_jug_points : 0;
}

int gm_jug_points_chosen(void)
{
    read_env();
    return s_kept && s_kept_mode == GM_JUG ? s_kept_own & 63 : s_jug_points;
}

void gm_jug_choose(int points)
{
    char n[8];
    read_env();
    if (points < 0 || points > 50 || points == gm_jug_points_chosen())
        return;
    s_jug_points = points;
    if (s_kept_mode == GM_JUG)
        s_kept_own = points;
    fprintf(stderr, "[JUGG] this copy's Points to Win: %d%s\n", points, points ? "" : " (Off)");
    snprintf(n, sizeof n, "%d", points);
    mpo_set("juggernaut_points", n);
}

static int jug_points_now(void)
{
    return joiner() ? (int)(s_heard_own & 63) : gm_jug_points_chosen();
}

int gm_inf_start_chosen(void)
{
    read_env();
    return s_kept && s_kept_mode == GM_INF ? s_kept_own & 3 : s_inf_start;
}

void gm_inf_choose(int start)
{
    read_env();
    if (start < 0 || start > 3 || start == gm_inf_start_chosen())
        return;
    s_inf_start = start;
    if (s_kept_mode == GM_INF)
        s_kept_own = (s_kept_own & INF_INSTANT) | start;        /* (read only while a host's settings are kept) */
    fprintf(stderr, "[INFECT] this copy's first Tediz: %s\n", k_inf_word[start]);
    mpo_set("infection_start", k_inf_word[start]);
}

int gm_inf_start_now(void)
{
    return joiner() ? (int)(s_heard_own & 3) : gm_inf_start_chosen();
}

int gm_inf_instant_chosen(void)
{
    read_env();
    return s_kept && s_kept_mode == GM_INF ? (s_kept_own & INF_INSTANT) != 0 : s_inf_instant;
}

void gm_inf_instant_choose(int on)
{
    read_env();
    on = on != 0;
    if (on == gm_inf_instant_chosen())
        return;
    s_inf_instant = on;
    if (s_kept_mode == GM_INF)
        s_kept_own = (s_kept_own & 3) | (on ? INF_INSTANT : 0);
    fprintf(stderr, "[INFECT] this copy's Instant Infection: %s\n", on ? "on" : "off");
    mpo_set("infection_instant", on ? "1" : "0");
}

static int inf_instant_now(void)
{
    return joiner() ? (s_heard_own & INF_INSTANT) != 0 : gm_inf_instant_chosen();
}

int gm_ff_chosen(void)
{
    read_env();
    return s_kept ? s_kept_ff : s_ff;
}

void gm_ff_choose(int on)
{
    read_env();
    on = on != 0;
    if (on == gm_ff_chosen())
        return;
    s_ff = s_kept_ff = on;
    fprintf(stderr, "[MODE] this copy's Friendly Fire: %s\n", on ? "on" : "off");
    mpo_set("friendly_fire", on ? "1" : "0");
}

static int ff_now(void)
{
    return joiner() ? !(s_heard_more & MORE_FF_OFF) : gm_ff_chosen();
}

/* ---- party mutators (to-do 511): the switches --------------------------------------------------------------
 * Four Off / On rows of Configure Game's Map part, the host's choice in every mode, all off by default (the user's
 * answers of 2026-12-25: "All, off by default"). Big Heads: every player's head drawn bigger (recomp_manual.c bh_*).
 * Low Gravity: every player's jumps and falls, no fall damage (sub_002EBAD0). One Shot: any hit by an enemy kills
 * (gm_one_shot_*). Vampire: a kill heals its killer (vampire_kill). Each machine works them out for itself from the same
 * bits. */
static const char *const k_mut_word[GM_MUTS] = { "bigheads", "lowgravity", "oneshot", "vampire" };

int gm_mut_parse(const char *s)
{
    int bits = 0, i;
    if (!s || !*s)
        return -1;
    if (!_stricmp(s, "off") || !_stricmp(s, "none"))
        return 0;
    if (!_stricmp(s, "all"))
        return GM_MUT_ALL;
    if (*s >= '0' && *s <= '9')
        return atoi(s) <= GM_MUT_ALL ? atoi(s) : -1;
    while (*s) {
        const size_t n = strcspn(s, ",+");
        for (i = 0; i < GM_MUTS; i++)
            if (strlen(k_mut_word[i]) == n && !_strnicmp(s, k_mut_word[i], n))
                break;
        if (i == GM_MUTS)
            return -1;
        bits |= 1 << i;
        s += n;
        if (*s)
            s++;
    }
    return bits;
}

void gm_mut_text(int bits, char *out, size_t n)
{
    int i;
    size_t k = 0;
    if (!n)
        return;
    out[0] = 0;
    for (i = 0; i < GM_MUTS && k < n; i++)
        if (bits >> i & 1)
            k += (size_t)snprintf(out + k, n - k, "%s%s", k ? "," : "", k_mut_word[i]);
    if (!k)
        snprintf(out, n, "off");
}

/* This copy's own options byte (the taken-over match keeps the old host's: to-do 467). */
static int opts_chosen(void)
{
    read_env();
    return s_kept ? s_kept_opts : s_mut << OPT_MUT_SHIFT | s_set;
}

int gm_mut_chosen(void)
{
    return opts_chosen() >> OPT_MUT_SHIFT & GM_MUT_ALL;
}

void gm_mut_choose(int bits)
{
    char t[64], n[8];
    read_env();
    if (bits < 0 || bits > GM_MUT_ALL || bits == gm_mut_chosen())
        return;
    s_mut = bits;
    s_kept_opts = (s_kept_opts & ~(GM_MUT_ALL << OPT_MUT_SHIFT)) | bits << OPT_MUT_SHIFT;
    gm_mut_text(bits, t, sizeof t);
    fprintf(stderr, "[MUT] this copy's mutators: %s\n", t);
    snprintf(n, sizeof n, "%d", bits);
    mpo_set("mutators", n);
}

int gm_mut_now(void)
{
    if (!g_xbox_mem_offset || !MEM8(MP_FLAG) || MEM32(SESSION) != 3u || s_tour_mode || winner_screen_level())
        return 0;                       /* the story, the menus, the lobby, the spawn tour, the results screen */
    return joiner() ? (int)(s_heard_opts >> OPT_MUT_SHIFT & GM_MUT_ALL) : gm_mut_chosen();
}

int gm_mut(int which)
{
    return (gm_mut_now() & which) != 0;
}

/* One log line a change, so a log says what a match was played with. */
static void mut_say(void)
{
    static int said;
    const int now = gm_mut_now();
    char t[64];
    if (now == said)
        return;
    said = now;
    gm_mut_text(now, t, sizeof t);
    fprintf(stderr, "[MUT] in this match: %s (%s)\n", t,
            joiner() ? "the host's rules" : MEM8(HOST_FLAG) ? "this copy hosts" : "a local game");
}

static int kill_limit_now(void)
{
    return joiner() ? (int)s_heard_limit : gm_kill_limit_chosen();
}

static int team_limit_now(void);

int gm_win_limit(void)
{
    return gm_jug() ? jug_points_now() : gm_ffa() ? kill_limit_now() : team_limit_now();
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
    return is_ours(m) && (s_kept || deathmatch_rules());
}

/* The team's Kill Limit in force here: Team Deathmatch's rules and no mode of ours, else 0. */
static int team_limit_now(void)
{
    if (!g_xbox_mem_offset)
        return 0;
    if (joiner())
        return s_heard_mode == GM_TDM ? (int)s_heard_limit : 0;
    return !is_ours(gm_chosen()) && deathmatch_rules() ? gm_team_limit_chosen() : 0;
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
    s_kept_opts = (int)(s_heard_opts & 0xFF);       /* to-do 511 */
    s_kept_own = (int)(s_heard_own & 0xFF);         /* to-do 439 */
    s_kept_ff = !(s_heard_more & MORE_FF_OFF);      /* to-do 550 */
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

/* ---- weapon sets (to-do 438): the pick ----------------------------------------------------------------------
 * The user's sets (2026-12-25): "Snipers: Widowmaker, Krotch 45; Melee: Sabre, Dagger; Explosives: Bazooka, Hogster, frag
 * grenade; Pistols: DP 500, Krotch 45; Automatics: Sturm 21, Strayfur"; for Free for All and Team Deathmatch only. */
#define OPT_SET 7                       /* the options byte's bits 0-2 */
static const char *const k_set_name[GM_SETS] = { "Normal", "Snipers", "Melee", "Explosives", "Pistols", "Automatics" };
static const uint8_t k_set_weapons[GM_SETS][3] = {     /* two weapons and a grenade (the game's weapon ids), 0 = none */
    { 0, 0, 0 }, { 2, 50, 0 }, { 10, 5, 0 }, { 3, 9, 12 }, { 1, 50, 0 }, { 4, 8, 0 },
};
static int mode_now(void);

const char *gm_set_name(int set)
{
    return k_set_name[set > 0 && set < GM_SETS ? set : 0];
}

int gm_set_parse(const char *s)
{
    int i;
    for (i = 0; s && i < GM_SETS; i++)
        if (!_stricmp(s, k_set_name[i]))
            return i;
    return -1;
}

int gm_set_chosen(void)
{
    const int s = opts_chosen() & OPT_SET;
    return s < GM_SETS ? s : 0;
}

void gm_set_choose(int set)
{
    char t[16];
    int i;
    read_env();
    if (set < 0 || set >= GM_SETS || set == gm_set_chosen())
        return;
    s_set = set;
    s_kept_opts = (s_kept_opts & ~OPT_SET) | set;
    fprintf(stderr, "[SET] this copy's weapon set: %s\n", k_set_name[set]);
    snprintf(t, sizeof t, "%s", k_set_name[set]);
    for (i = 0; t[i]; i++)
        if (t[i] >= 'A' && t[i] <= 'Z')
            t[i] = (char)(t[i] + ('a' - 'A'));
    mpo_set("weapon_set", t);
}

int gm_set_now(void)
{
    int m, s;
    if (!g_xbox_mem_offset || !MEM8(MP_FLAG) || s_tour_mode)
        return 0;
    if (joiner()) {
        m = (int)s_heard_mode;
        s = (int)(s_heard_opts & OPT_SET);
        return (m == GM_FFA || m == GM_TDM) && s < GM_SETS ? s : 0;
    }
    m = mode_now();                     /* a mode of ours or 0: the map's own game or Team Deathmatch */
    if ((m && m != GM_FFA) || (m == 0 && !(s_kept ? s_kept_mode == GM_TDM : deathmatch_rules())))
        return 0;
    return gm_set_chosen();
}

unsigned gm_set_weapon(int k)
{
    return k >= 0 && k < 3 ? k_set_weapons[gm_set_now()][k] : 0u;
}

/* The mode of ours in force in this match, else 0. */
static int mode_now(void)
{
    int m;
    if (!g_xbox_mem_offset || !MEM8(MP_FLAG))
        return 0;
    if (joiner())
        m = (int)s_heard_mode;
    else
        m = ours_now() ? gm_chosen() : 0;
    m = is_ours(m) ? m : 0;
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

/* The mode of the match being loaded or played, all four (a custom map's "in <modes>" lines, the Berri Editor's mode
 * ticks; the user 2026-12-20): a joiner goes by what the host said, else this copy's own pick under the deathmatch rules. */
int gm_mode_in_play(void)
{
    if (joiner() && s_heard_mode >= 0)
        return (int)s_heard_mode;
    if (!deathmatch_rules())
        return GM_MAP;
    return ours_now() ? gm_chosen() : GM_TDM;
}

int gm_gg(void)
{
    return mode_now() == GM_GG;
}

/* The modes without teams, Infection (SHC against Tediz) left out. */
int gm_no_teams(void)
{
    const int m = mode_now();
    return m != 0 && m != GM_INF && m != GM_ATTACK;
}

int gm_ours(void)
{
    return mode_now() != 0;
}

int gm_now(void)
{
    return mode_now();
}

int gm_infection(void)
{
    return mode_now() == GM_INF;
}

int gm_jug(void)
{
    return mode_now() == GM_JUG;
}

int gm_attack(void)
{
    return mode_now() == GM_ATTACK;
}

/* tag_is_friend puts a player's side back to the player list's every 2 s, which in solo Dumbots is the setup's two lists:
 * an infected bot would turn back. */
int gm_sides_held(void)
{
    return gm_infection() && MEM32(GAME_TYPE) == 1u;
}

/* Gun Game is what the next (or this) match will be, also in the menus and while a match loads: `tdm` = the settings'
 * Team Deathmatch byte to go by (a map's own in the host's map list), -1 the session's. */
int gm_gg_next(int tdm)
{
    return gm_mode_next(GM_GG, tdm);
}

int gm_mode_next(int mode, int tdm)
{
    if (!g_xbox_mem_offset)
        return 0;
    if (joiner())
        return s_heard_mode == mode;
    return gm_chosen() == mode && (s_kept || (tdm >= 0 && !MEM8(DUMBOTS) ? tdm == 1 : deathmatch_rules()));
}

/* Gun Game (the user 2026-12-15), Infection (a player who dies turns: nobody is ever out) and Juggernaut (points decide). */
int gm_unlimited_lives(int mode)
{
    return mode == GM_GG || mode == GM_INF || mode == GM_JUG || mode == GM_ATTACK;
}

int gm_no_lives_next(int tdm)
{
    const int m = joiner() ? (int)s_heard_mode : gm_chosen();
    if (!g_xbox_mem_offset)
        return 0;
    if (joiner() ? team_limit_now() > 0        /* Team Deathmatch with a Kill Limit (the user 2026-12-31) */
                 : !is_ours(m) && gm_team_limit_chosen() > 0 && (tdm >= 0 && !MEM8(DUMBOTS) ? tdm == 1 : deathmatch_rules()))
        return 1;
    return gm_unlimited_lives(m) && gm_mode_next(m, tdm);
}

int gm_teams_next(void)
{
    return !gm_mode_next(GM_FFA, -1) && !gm_mode_next(GM_GG, -1) && !gm_mode_next(GM_INF, -1) && !gm_mode_next(GM_JUG, -1);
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
    *kill_limit = (uint8_t)(*mode == GM_TDM ? gm_team_limit_chosen() : gm_kill_limit_chosen());
}

void gm_rules_heard(uint8_t mode, uint8_t kill_limit)
{
    const LONG m = gm_mode_known(mode) ? mode : GM_TDM;
    const LONG lim = kill_limit <= (m == GM_TDM ? 100 : 50) ? kill_limit : 0;
    LONG was;
    if (!MEM32(SESSION))
        return;                         /* out of every session: not ours to use (as net_rules_heard) */
    was = InterlockedExchange(&s_heard_limit, lim);
    if (InterlockedExchange(&s_heard_mode, m) != m || (was != lim && (m == GM_TDM || m == GM_FFA)))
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
enum { WS_HEADER, WS_HEADER2, WS_NAME0, WS_NAME1, WS_CC_MSG, WS_CC_TITLE, WS_CC_YES, WS_CC_NO, WS_LINE, WS_KILLS, WS_JUG, WS_COUNT };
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

const char *gm_tr(const char *en)
{
    return tr(en);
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

static int s_showdown;                  /* the time limit ended with a tie for the lead: the tied play it off */

/* Are players a and b enemies? Without teams everybody is, but in Juggernaut only he and each of the others (the user
 * 2026-12-27: "bots were trying to attack me even when I wasn't the juggernaut, as well as attacking other non-juggernaut
 * bots"); a tie played off there is everyone for himself. */
int gm_foes(int a, int b)
{
    if (a == b || a < 0 || b < 0)
        return 0;
    if (gm_jug() && !s_showdown)
        return a == juggernaut_slot() || b == juggernaut_slot();
    return gm_no_teams() || team_of(char_of(a)) != team_of(char_of(b));
}

/* Without teams: c's team reads as a friend's or an enemy's of side `side` for the call. */
static void side_put(uint32_t c, int side, int foe)
{
    const uint32_t rec = team_rec(c), want = (uint32_t)(foe ? side ^ 1 : side);
    if (rec && MEM32(rec) < 2u && MEM32(rec) != want)
        swap_put(rec, want);
}

/* Player `cand`'s team as it is for `other`: the opposite of other's for an enemy, other's own for a friend. */
uint32_t gm_swap_begin(uint32_t cand, uint32_t other)
{
    uint32_t mark = (uint32_t)s_nswap;
    int to;
    if (!gm_no_teams() || cand == other || !is_player(cand))
        return mark;
    to = team_of(other);
    if ((to == 0 || to == 1) && team_rec(cand) != team_rec(other))
        side_put(cand, to, !is_player(other) || gm_foes(index_of(cand), index_of(other)));
    return mark;
}

void gm_swap_end(uint32_t token)
{
    swap_back(token);
}

/* ---- kills ---------------------------------------------------------------------------------- */

/* A team kill online (the user 2026-12-27: "If killing a bot doesn't lose you cp in solo remove it from online as well, just
 * have it cost you a kill. have it remove it if you kill a teammate though"): the game's own penalty (event 9: a kill and CP
 * off, past its third band the pad dead for some seconds) looks at the killer alone. For a teammate who is a bot only the kill
 * stays, and the count its bands go by is not raised (gm_bot_tk_stats). Solo the game takes nothing, as ever. */
static int s_bot_tk;

/* The host's bot, or on a joiner that bot's stand-in. */
static int slot_is_bot(int p)
{
    return p >= 0 && p < 16 && char_of(p) && (MEM8(SLOT_KIND + (uint32_t)p) == 0xFDu || net_bots_puppet_entry(char_of(p)) != 0u);
}

/* The killer's own statistics for a kill told by the victim's machine (0x00345F90 from 0x00345F48; edi = the kind, 2 a team
 * kill; esi = the victim): 1 = left out. */
int gm_bot_tk_stats(uint32_t kind, uint32_t victim)
{
    return kind == 2u && is_player(victim) && slot_is_bot(index_of(victim));
}

static int s_cutting;                   /* the showdown puts players out (no kill off for it) */
static uint32_t s_tied;                 /* the tied players (slots on this machine) */
static uint32_t s_sd_done;              /* this machine's players already given their showdown lives */
static DWORD s_sd_at;
static uint32_t s_kb_victim, s_kb_killer, s_kb_alive, s_kb_pic;   /* the kill bookkeeping's call (Gun Game) */
static uint8_t s_kb_killer_was;         /* the victim's ctl +0x3A4 before the call */
static uint32_t s_kb_hitter;            /* the object that hit (a character, a projectile, the game's scratch one) */
static void gg_kill_after(void);

/* mp_kill_bookkeeping (eax = the hitter, [esp+4] = the victim): a kill of a same-side player is scored as an
 * ordinary kill (the game's own event by weapon, its kill list line and unlock counting), never a team kill; in Juggernaut a
 * kill between two normal players always as a team kill, whatever their sides ("friendly kills lose you cp"). Runs on
 * the victim's machine. A suicide (the same player) and a class change stay the game's. */
uint32_t gm_kill_begin(uint32_t hitter, uint32_t victim)
{
    uint32_t mark = (uint32_t)s_nswap, k, v;
    int tk;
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
    if (tk == 0 || tk == 1)
        side_put(v, tk, gm_foes(index_of(k), index_of(v)));
    return mark;
}

void gm_kill_end(uint32_t token)
{
    swap_back(token);
    gg_kill_after();
    s_kb_victim = s_kb_killer = 0;      /* (a fall after it is not this hit's: own_doing) */
}

/* mp_event_points (ecx = the event, esi -> the kills it adds): a suicide (event 10) costs a kill. */
void gm_event_points(uint32_t event, uint32_t pkills, uint32_t pdead)
{
    if (event == 9u && s_bot_tk && ptr_ok(pdead)) {     /* (gm_score_begin) */
        g_eax = 0;                      /* no CP */
        MEM32(pdead) = 0;               /* no dead controls, and nothing counted towards them */
    }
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

static int friendly_hit(uint32_t victim, uint32_t attacker, uint32_t key);

int gm_hit_ignored(uint32_t victim, uint32_t attacker, uint32_t key)
{
    if ((MEM8(ENDING) || hold_on()) && gm_ours() && is_player(victim))
        return 1;
    return friendly_hit(victim, attacker, key);
}

/* char_take_hit (eax = the victim, [esp+4] the attacker, [esp+0x30] the hit's multiplier): in Gun Game a hit by a
 * player holding the Dagger kills at once (the user 2026-12-13: "If it is not already, make the dagger 1 hit kill");
 * a rocket or grenade hits through its own character, so only the stab is a player's own hit. Infection with Instant
 * Infection on: a stab by an infected player on an SHC (his own side is hurt as always). 0 = unchanged. */
static uint32_t weapon_in_hand(uint32_t c);

float gm_hit_scale(uint32_t victim, uint32_t attacker)
{
    if (!gm_gg() && !(gm_infection() && inf_instant_now()))
        return 0.0f;
    if (!is_player(victim) || !is_player(attacker) || victim == attacker)
        return 0.0f;
    if (gm_infection() && (gm_slot_side(index_of(attacker)) != 1 || gm_slot_side(index_of(victim)) != 0))
        return 0.0f;
    return weapon_in_hand(attacker) == 5u ? 100.0f : 0.0f;     /* 5 = the Dagger */
}

/* ---- One Shot (to-do 511): "every hit kills" ----------------------------------------------------------------
 * A hit by another player (a shot, a blade, a blast's edge: "does the edge of an explosion kill too?" "Yes") that takes
 * anything off kills. Marked for the length of char_take_hit; the damage it asks of 0x002F7D20 (armour, the second pool,
 * then the energy) is then the game's own "kills outright" value. Falls and burning on one's own go past the mark. A
 * teammate's hit is left as it is (the game has no friendly-fire switch: teammates always hurt each other a little);
 * without teams (Free for All, Gun Game) everyone is an enemy. One's own blast hurts as always. Both the shooter's machine
 * (which foresees the death) and the victim's (which decides) mark it.
 * Fast weapons do 0 on most hits: a damage record with +0xF above 1 adds its hits up in the victim's +0x3B2 and gives 1
 * point when the sum goes over it (0x002ED900). So the sum is put to exactly that limit for the call: a hit worth 1 or
 * more goes over it, one worth nothing (outside a blast) does not. Only for records that hurt (+9 above 0): the Med
 * Gun's heal. */
#define DAMAGE_LIST  0x0084A5CCu        /* -> the damage records' list (0x002EDA90 walks it): [head], nodes {value, id, ,
                                           next +0xC}, the value -> the record */
#define DEADLY       0xFFFF             /* what the game's own records that kill outright give */
/* Juggernaut (the user 2026-12-27: "Sniper headshots still seem to insta-kill the juggernaut. Can you make it so instead they only
 * do the equivalent of 1/3 their total health?"): marked the same way, by what hit him; the "kills outright" of the sniper
 * rifle's records becomes a third of his full energy. The game gives a headshot that value by the attack's number
 * (0x6A-0x6D), not by the rifle's record, and takes the head off as well (0x00132AA0): not while he lives on. Before that hit the
 * shooter's machine takes 0x20 energy and the head off by itself (bullet_hit_char 0x0019AF70, the head hit: +0xE2 of the
 * hit's record 0x14): left out for him (gm_jug_headshot). */
#define SNIPER_STANDARD 4u              /* XML_MP_DAMAGE's numbers */
#define SNIPER_DUM_DUM  5u
static uint32_t s_jug_shot;             /* the hit under way: the Juggernaut hit by a sniper rifle, 0 = no */
static GmOneShot s_one_shot;            /* the hit under way: its victim (0 = not one of ours) */

static uint32_t damage_record(uint32_t key)
{
    const uint32_t list = MEM32(DAMAGE_LIST);
    uint32_t head, n, v;
    int k;
    if (!key || !ptr_ok(list) || !ptr_ok(head = MEM32(list)))
        return 0;
    for (k = 0, n = MEM32(head + 0xCu); k < 1024 && n != head && ptr_ok(n); k++, n = MEM32(n + 0xCu))
        if (MEM32(n + 4u) == key)
            return ptr_ok(v = MEM32(n)) && ptr_ok(v = MEM32(v)) ? v : 0;
    return 0;
}

static int owned(int p);

static int sniper_key(uint32_t key)
{
    return key == SNIPER_STANDARD || key == SNIPER_DUM_DUM;
}

static int jug_third(uint32_t ch)
{
    return ((int16_t)MEM16(ch + 0x3B0u) + 2) / 3;
}

/* bullet_hit_char's arguments (the victim, the bullet's hit record, the damage key): 1 = a sniper's headshot the Juggernaut lives
 * through. The caller then hides the head hit and gives the attack a headshot's number, so it is one everywhere after. */
int gm_jug_headshot(uint32_t victim, uint32_t rec, uint32_t key)
{
    return gm_jug() && is_player(victim) && index_of(victim) == juggernaut_slot() && ptr_ok(rec) && MEM32(rec + 0xE4u) == 3u
        && MEM8(rec + 0xE2u) == 0x14u && sniper_key(key) && !gm_mut(GM_MUT_ONE_SHOT)
        && (int16_t)MEM16(victim + 0x3AEu) > jug_third(victim);
}

/* The head-off effect of a headshot (0x00132AA0, after the damage): 1 = not for him, he lives (on the shooter's machine his energy
 * is still what his own one said last). */
int gm_head_stays(uint32_t victim)
{
    const int e = victim && victim == s_jug_shot ? (int16_t)MEM16(victim + 0x3AEu) : 0;
    return e > 0 && (owned(index_of(victim)) || e > jug_third(victim));
}

/* Friendly Fire off (to-do 550): a teammate's hit on a player does nothing, nor one on a vehicle with only teammates of his in it.
 * One's own blast hurts as always, and so does a hit that heals (the Med Gun's: a damage record of 0 or less). The victim's
 * machine decides and the shooter's foresees the same. */
static int friendly_hit(uint32_t victim, uint32_t attacker, uint32_t key)
{
    uint32_t k, rec, o;
    int i, seats, in = 0;
    if (!g_xbox_mem_offset || !MEM8(MP_FLAG) || MEM32(SESSION) != 3u || ff_now() || !ptr_ok(victim))
        return 0;
    k = hit_owner(attacker);            /* the player behind a bullet, a rocket, a gas cloud or a vehicle */
    if (!is_player(k) || k == victim)
        return 0;
    if (is_player(victim)) {
        if (gm_foes(index_of(k), index_of(victim)))
            return 0;
        rec = damage_record(key);
        return !rec || (int8_t)MEM8(rec + 9u) > 0;
    }
    if (MEM32(victim + 0x64u) != 0x35u || !ptr_ok(o = MEM32(victim + 0x570u)))
        return 0;
    seats = (int8_t)MEM8(o + 0x1ECu);
    for (i = 0; i < seats && i < 4; i++) {
        const uint32_t c = MEM32(o + 0x1F0u + 0xB0u * (uint32_t)i);
        if (!is_player(c))
            continue;
        if (c == k || gm_foes(index_of(k), index_of(c)))
            return 0;
        in++;
    }
    return in > 0;
}

GmOneShot gm_one_shot_begin(uint32_t victim, uint32_t attacker, uint32_t key, float *mul)
{
    const GmOneShot before = s_one_shot;
    uint32_t k, rec;
    s_one_shot.victim = 0;
    s_one_shot.sum_put = 0;
    s_jug_shot = 0;
    if (gm_jug() && is_player(victim) && index_of(victim) == juggernaut_slot() && sniper_key(key))
        s_jug_shot = victim;
    if (!gm_mut(GM_MUT_ONE_SHOT) || !is_player(victim) || index_of(victim) < 0 || index_of(victim) >= 16)
        return before;
    k = hit_owner(attacker);            /* the player behind a bullet, a rocket, a gas cloud or a vehicle */
    if (!is_player(k) || k == victim || !gm_foes(index_of(k), index_of(victim)))
        return before;
    s_one_shot.victim = victim;
    rec = damage_record(key);
    if (rec && MEM8(rec + 0xFu) > 1u && (int8_t)MEM8(rec + 9u) > 0) {
        s_one_shot.sum = MEM16(victim + 0x3B2u);
        s_one_shot.sum_put = 1;
        MEM16(victim + 0x3B2u) = MEM8(rec + 0xFu);
    }
    if (*mul > 0.0f && *mul < 1.0f)
        *mul = 1.0f;                    /* a weakened hit of 1 would round to 0 */
    return before;
}

void gm_one_shot_end(GmOneShot before)
{
    s_jug_shot = 0;
    if (s_one_shot.victim && s_one_shot.sum_put)
        MEM16(s_one_shot.victim + 0x3B2u) = s_one_shot.sum;
    s_one_shot = before;
}

int32_t gm_one_shot_damage(uint32_t ch, int32_t damage)
{
    if (ch && ch == s_one_shot.victim && damage > 0 && damage < DEADLY)
        return DEADLY;
    if (ch && ch == s_jug_shot && ch != s_one_shot.victim && damage >= DEADLY)
        return jug_third(ch);
    return damage;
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
        if (!is_player(ci) || !is_player(cj) || team_of(ci) != team_of(cj) || (!bot_here(i) && !bot_here(j))
            || !gm_foes(i, j))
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
                sight_put(st, a, b, gm_foes(a, b) && (s_sight[a] >> b & 1));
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
        if (c != bot && is_player(c) && team_rec(c) != team_rec(bot))
            side_put(c, side, gm_foes(i, index_of(bot)));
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
uint32_t gm_aim_begin(uint32_t team, uint32_t looker)
{
    uint32_t mark = (uint32_t)s_nswap;
    const int me = is_player(looker) ? index_of(looker) : -1;
    int n, i;
    if (!gm_no_teams() || (team != 0u && team != 1u))
        return mark;
    n = nplayers();
    for (i = 0; i < n; i++) {
        uint32_t c = char_of(i), rec = team_rec(c);
        if (is_player(c) && rec)        /* (Juggernaut: a friend's as the looker's own) */
            side_put(c, (int)team, me < 0 || c == looker || gm_foes(me, i));
    }
    return mark;
}

uint32_t gm_aim_end(uint32_t token, uint32_t list, uint32_t n)
{
    (void)list;
    swap_back(token);
    return n;
}

/* tag_is_friend (target, viewer; 1 = green): another player is red unless disguised (the Sneeker), as an enemy's; Juggernaut:
 * green between two normal players. Infection (the user 2026-12-27: "players on the enemy team should have red names and players
 * on your team should have green names"): by the two sides as they are now, seen by who looks (one just caught: as a
 * survivor till his respawn, infection_seen_from), and nothing else: the game's own
 * test also says friend for the Sneeker's disguise and for the same team record, which a player who has just been caught keeps
 * till his respawn, so all the names were green for him. */
uint32_t gm_tag_friend(uint32_t target, uint32_t viewer, uint32_t was)
{
    uint32_t ctl, inv, d;
    if (gm_infection() && is_player(target) && is_player(viewer))
        return gm_slot_side(index_of(target)) == infection_seen_from(index_of(viewer)) ? 1u : 0u;
    if (!gm_no_teams() || target == viewer || !is_player(target))
        return was;
    if (gm_jug() && is_player(viewer) && !gm_foes(index_of(target), index_of(viewer)))
        return 1u;
    ctl = ctl_of(target);
    inv = ctl ? MEM32(ctl + 0x444u) : 0;
    d = ptr_ok(inv) ? MEM32(inv + 0x280u) : 0;
    return ptr_ok(d) && MEM8(d + 5u) ? 1u : 0u;
}

/* The kill list line (0x0027A1F0 from mp_kill_line_build: [esp+4] kind, [esp+8] picture, [esp+0xC] friendly fire):
 * no friendly-fire line or icon, and a killer of this machine's side is coloured as any other enemy. Juggernaut: both by who was
 * whose enemy. Infection: by the side the player sees from (infection_seen_from). Whose line it is: the builder walks the players in their order and writes a dead one's when his count
 * (0x00779EA8) has just come down to 1; s_line_done = those whose line is written already (gm_mp_frame). */
#define KILL_COUNT 0x00779EA8u
static uint32_t s_line_done;

void gm_kill_line_args(uint32_t args)
{
    const int inf = gm_infection();
    if (!inf && !gm_no_teams())
        return;
    if (inf || (gm_jug() && !s_showdown)) {
        int v = 0, k, me;
        while (v < 16 && (MEM8(KILL_COUNT + (uint32_t)v) != 1u || (s_line_done >> v & 1u)))
            v++;
        if (v < 16) {
            s_line_done |= 1u << v;
            k = gm_slot_killer(v);
            me = (int8_t)MEM8(LOCAL_IDX);
            if (inf) {
                if (k >= 0 && k < 16 && k != v && (MEM32(args + 4u) == 2u || MEM32(args + 4u) == 3u))
                    MEM32(args + 4u) = gm_slot_side(k) == infection_seen_from(me) ? 2u : 3u;
            } else if (k >= 0 && k < 16 && k != v) {
                if (MEM32(args + 4u) == 2u || MEM32(args + 4u) == 3u)
                    MEM32(args + 4u) = gm_foes(me, k) ? 3u : 2u;
                MEM32(args + 0xCu) = !gm_foes(k, v);
            }
        }
        return;
    }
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
    if (!gm_ours() || gm_attack() || !ptr_ok(sentry) || !ptr_ok(c = MEM32(sentry + 0x50u)))   /* Infection too: no SHC safe behind them */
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
    return !joiner() && is_ours(gm_chosen());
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
    if (!joiner() || !is_ours((int)m) || m == GM_INF)       /* Infection: everyone starts as SHC, no side to pick */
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
    if (!is_ours(m))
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
    if ((!gm_ffa() && !gm_jug()) || !ptr_ok(inv))   /* (Juggernaut has Free for All's rules) */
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
 * made only when Weapons Terminals [0x00862C9B] is set: read as 0 for the call (each machine makes its own). With a weapon
 * set on in Team Deathmatch too (the user 2026-12-26: "Terminals off while a set is on"). */
uint32_t gm_objects_begin(void)
{
    uint32_t was;
    open_fields_objects(gm_ours() && !gm_attack());     /* Infection too: an SHC behind a field of his side could never be caught */
    if ((!gm_ours() || gm_attack()) && !gm_set_now())
        return 0;
    was = MEM8(ORDNANCE) | (uint32_t)MEM8(NO_VEHICLES) << 8 | (uint32_t)MEM8(UPGRADES) << 24;
    MEM8(ORDNANCE) = 0;
    if (gm_gg() || gm_infection() || gm_jug())
        MEM8(NO_VEHICLES) = 1;          /* Gun Game: no vehicles either (the user: "Turrets/vehicles/Special Ordnance
                                           are disabled for gun game"); 2026-12-27: "Remove vehicles and turrets from
                                           infection", "Remove vehicles from juggernaut as well" */
    if (gm_gg())
        MEM8(UPGRADES) = 0;             /* and no upgrade orbs (MP_UPGRADE; the user 2026-12-13: "Remove upgrade orbs
                                           from gun game, they serve no purpose. They can stay in free-for-all") */
    if (gm_ffa() && cmap_armed())
        MEM8(NO_VEHICLES) = 1;          /* a custom map has no vehicles in Free for All (the user 2026-12-25); the originals keep theirs */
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

/* ... after it (eax was the locator's name, [esp+4] the record): Gun Game and Infection leave the mounted turrets out
 * (MP_TURRET_GUN*, player-controlled guns: the record's +0xA = 1, as the game marks a record it skips). */
void gm_objects_name(uint32_t name, uint32_t rec)
{
    char buf[40];
    int i;
    if (gm_ours() && !gm_attack())
        open_fields_object(rec);        /* every door opens for both sides (the user 2026-12-15) */
    if ((!gm_gg() && !gm_infection()) || !ptr_ok(name) || !ptr_ok(rec))
        return;
    for (i = 0; i < 39 && MEM8(name + (uint32_t)i); i++)
        buf[i] = (char)MEM8(name + (uint32_t)i);
    buf[i] = 0;
    if (!strncmp(buf, "MP_TURRET_GUN", 13)) {
        MEM8(rec + 0xAu) = 1;
        fprintf(stderr, "[GG] %s left out (no turrets in %s)\n", buf, gm_mode_name(mode_now()));
    } else if (gm_gg() && MEM32(rec) == 0x00607F00u && MEM8(rec + 0xAu))     /* the record named "Upgrade" (MP_UPGRADE) */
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

/* throws: 1 = the Dagger keeps its throw (the Melee set; the user 2026-12-26: "Let it be thrown too"). */
static void slot_put(uint32_t inv, int k, uint32_t id, uint32_t kind, int hidden, int throws, uint32_t flag)
{
    uint32_t s = inv + 0x40u + 0x38u * (uint32_t)k, rec, n, m;
    slot_free(s);
    rec = weapon_new(id, flag);
    if (!rec) {
        MEM8(s) = 0;
        MEM32(s + 0x18u) = 0;
        return;
    }
    if (id == GG_DAGGER && !throws)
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
            slot_put(inv, 0, w, 2u, 0, 0, flag);
        else if (k == 1 && w != GG_DAGGER)
            slot_put(inv, 1, GG_DAGGER, 2u, 0, 0, flag);
        else if (k == 4 && gg_abilities_now())
            slot_put(inv, 4, GG_MEDGUN, 10u, 1, 0, flag);
        else if (k == 5 && gg_abilities_now())
            slot_put(inv, 5, GG_HACKER, 10u, 1, 0, flag);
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
static const uint8_t k_gg_borrow[] = { 3, 9, 8, 4, 11, 1, 50, 2, 10, 5, GG_MEDGUN, GG_HACKER,
                                       12 };    /* the frag grenade, the Explosives set's (to-do 438) */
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

/* A player's weapons with a weapon set on (to-do 438), in the inventory mpclass_new just built, whatever the class: the
 * Open Hand and the class's tools (Med Gun, Arc Welder, Snoopa, Hacking Device) stay in their slots as the mode has them
 * (the user: "As each mode has them now"; Free for All has already left the Med Gun out), its weapons and grenade go,
 * the set's take the first free slots. The Sky Jockey's tool sits in slot 3 (his class has one weapon less), so his
 * grenade goes to slot 5 of 8 (number 4): the wheel, G and the keys find it, a bot (first four slots) never throws it.
 * The kinds as the game gives them: 2 a weapon that is there from the start, 8 a grenade. The Dagger can be
 * thrown too, unlike Gun Game's (the user 2026-12-26). Nothing about ammo: the game's weapons have no reserve, only a clip that
 * is reloaded without end ("Never runs out, reloading stays" is how it always was). */
static void set_loadout(uint32_t inv, int p, int set, uint32_t flag)
{
    uint32_t taken = 0;
    int k, w;
    for (k = 0; k < 8; k++) {
        const uint32_t s = inv + 0x40u + 0x38u * (uint32_t)k, id = MEM32(s + 0x14u);
        if (ptr_ok(MEM32(s + 0x1Cu)) && (id == GG_OPEN_HAND || id == GG_MEDGUN || id == 32u || id == 33u || id == GG_HACKER))
            taken |= 1u << k;
        else {
            slot_clear(inv, k);
            MEM32(s + 0x14u) = 0;       /* no old id for the number keys to find */
        }
    }
    for (w = 0, k = 0; w < 3; w++) {
        uint32_t s;
        if (!k_set_weapons[set][w])
            continue;
        while (k < 8 && (taken >> k & 1u))
            k++;
        if (k == 8)
            break;
        s = inv + 0x40u + 0x38u * (uint32_t)k;
        slot_put(inv, k, k_set_weapons[set][w], w == 2 ? 8u : 2u, 0, 1, flag);
        MEM32(s + 4u) = (uint32_t)k;    /* the slot's own number, as mpclass_build writes it */
        MEM32(s + 0x30u) = 0;
        MEM32(s + 0x34u) = 0;
        if (w == 0)
            MEM32(inv + 0x34u) = (uint32_t)k;   /* in hand */
        taken |= 1u << k;
    }
    MEM32(inv + 0x30u) = 0;
    fprintf(stderr, "[SET] player %d's weapons: %s (%u, %u, grenade %u; slots taken %02X)\n", p, k_set_name[set],
            k_set_weapons[set][0], k_set_weapons[set][1], k_set_weapons[set][2], taken);
}

/* ---- a mode's own weapons (to-do 439) --------------------------------------------------------------------------
 * The weapons a mode gives one player whatever his class (zero-ended), NULL = his class's own. Infection: a Tediz has the
 * Dagger alone (the user 2026-12-25: "Close combat only"; which side he is of: the class record his character is built
 * from, set on every machine before the build). */
#define CLASS_REC    0x00800408u        /* -> each slot's class record: +8 the side */
static const uint8_t k_infected[] = { GG_DAGGER, 0 };
/* The Juggernaut (to-do 523; the user 2026-12-25: "The Strayfur, Bazooka, Hogster, and a dagger"), all four at once. */
static const uint8_t k_juggernaut[] = { 8, 3, 9, GG_DAGGER, 0 };

static const uint8_t *mode_weapons(int p)
{
    uint32_t rec;
    if (p < 0 || p >= 16)
        return NULL;
    if (gm_infection() && ptr_ok(rec = MEM32(CLASS_REC + 4u * (uint32_t)p)) && MEM32(rec + 8u) == 1u)
        return k_infected;
    if (gm_jug() && p == juggernaut_slot())
        return k_juggernaut;
    return NULL;
}

unsigned gm_mode_weapon(uint32_t ch, int k)
{
    const uint8_t *w = mode_weapons(index_of(ch));
    int i;
    if (!w)
        return 0xFFFFu;
    for (i = 0; w[i] && i < k; i++)
        ;
    return w[i];
}

/* They take the first free slots of the inventory mpclass_new just built, the first in hand; the Open Hand stays where it is,
 * everything else goes (the grenade, the class's tools), and of the item wheel all but the Spray Can, as in Gun Game. */
static void own_loadout(uint32_t inv, int p, const uint8_t *w, uint32_t flag)
{
    int k, hand = -1;
    for (k = 0; k < 8; k++) {
        const uint32_t s = inv + 0x40u + 0x38u * (uint32_t)k;
        if (k < 4 && MEM8(s) && MEM32(s + 0x14u) == GG_OPEN_HAND)
            continue;
        if (!*w) {
            slot_clear(inv, k);
            MEM32(s + 0x14u) = 0;       /* no old id for the number keys to find */
            continue;
        }
        slot_put(inv, k, *w++, 2u, 0, 0, flag);
        MEM32(s + 4u) = (uint32_t)k;    /* as set_loadout */
        MEM32(s + 0x30u) = 0;
        MEM32(s + 0x34u) = 0;
        if (hand < 0)
            hand = k;
    }
    for (k = 0; k < 4; k++) {
        const uint32_t it = inv + 0x200u + 0x20u * (uint32_t)k;
        if (MEM32(it + 0x14u) != GG_SPRAY) {
            MEM8(it) = 0;
            MEM32(it + 0x14u) = 10u;
        }
    }
    MEM32(inv + 0x34u) = hand < 0 ? 0u : (uint32_t)hand;
    MEM32(inv + 0x30u) = 0;
    fprintf(stderr, "[MODE] player %d's weapons are the mode's (%s)\n", p, gm_mode_name(mode_now()));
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
    const int set = gm_set_now();
    s_new_char = 0;
    if (gm_gg() || set || gm_infection() || gm_jug())
        gg_anims_on();                  /* every build: cheap once in, and a list somebody reset is made again */
    else if (s_anim_on)
        gg_anims_off();
    if (!ptr_ok(inv) || p < 0 || p >= 16 || winner_screen_level())
        return;                         /* (the results' player: his class's own weapon) */
    if (mode_weapons(p)) {
        own_loadout(inv, p, mode_weapons(p), flag);     /* to-do 439 */
        return;
    }
    if (!gm_gg() && !set)
        return;
    if (set) {
        set_loadout(inv, p, set, flag);         /* to-do 438 */
        return;
    }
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
uint32_t gm_score_begin(uint32_t scorer, uint32_t other, uint32_t event)
{
    s_bot_tk = event == 9u && slot_is_bot((int)other);
    if (s_bot_tk && MEM32(GAME_TYPE) != 1u)
        fprintf(stderr, "[MODE] player %u killed a teammate, a bot (slot %u): a kill off, no CP\n", scorer, other);
    return scorer < 16u ? MEM32(KILLS + 0x2Cu * scorer) : 0u;
}

/* Vampire (to-do 511): a kill gives its killer "a small piece" of his energy back (the user 2026-12-25): this part of the
 * full energy (char +0x3B0: his class's own; a bot's by the difficulty), never past full. On the killer's own machine,
 * which keeps his energy; the others hear it from there. Not for a suicide (event 10) or a team kill (9), nor for the
 * dead (a grenade that kills after its thrower fell). */
#define VAMPIRE_PART 0.20f              /* the user 2026-12-26: "do 1/5" */

static void vampire_kill(int p, uint32_t event, int kills_before)
{
    uint32_t c;
    int full, was, now;
    if (!gm_mut(GM_MUT_VAMPIRE) || p < 0 || p >= 16 || event == 9u || event == 10u || kills_of(p) <= kills_before
        || !owned(p) || !is_player(c = char_of(p)))
        return;
    was = (int16_t)MEM16(c + 0x3AEu);
    full = (int16_t)MEM16(c + 0x3B0u);
    if (was <= 0 || was >= full)
        return;
    now = was + (int)ceilf((float)full * VAMPIRE_PART);
    if (now > full)
        now = full;
    MEM16(c + 0x3AEu) = (uint16_t)now;
    fprintf(stderr, "[MUT] Vampire: player %d's kill, energy %d -> %d of %d\n", p, was, now, full);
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
    if (event == 9u && !s_bot_tk && p >= 0 && p < 16 && kills_of(p) < kills_before)
        fprintf(stderr, "[MODE] player %d killed a teammate, a player: a kill off, %d CP, controls dead %.0f s\n", p,
                (int16_t)MEM16(KILLS + 0x2Cu * (uint32_t)p + 2u) - (int16_t)(row_before >> 16), (double)MEMF(ctl_of(char_of(p)) + 0x66Cu));
    s_bot_tk = 0;
    vampire_kill(p, event, kills_before);       /* to-do 511: in every mode */
    if ((!gm_gg() && !gm_jug()) || p < 0 || p >= 16)
        return;
    MEM16(KILLS + 0x2Cu * (uint32_t)p + 2u) = (uint16_t)(row_before >> 16);
    if (gm_jug()) {                     /* to-do 523: the field holds the mode's own points */
        if (owned(p))
            juggernaut_score(p, event != 9u && event != 10u && kills_of(p) > kills_before);
        return;
    }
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
static float s_cc_clock[16];             /* the match clock then */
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

/* Infection (the user 2026-12-27: "Make it so the player can only change class during the first 10 second countdown to avoid
 * players swapping class to escape infection."; after it closed "for everyone"). "Is this class free" (0x00292E10) is asked
 * for each row of the pause's list (no = the row is grey), again before the change is made, here or by a joiner's message,
 * and on the host when that message comes (0x00284B60: no = the joiner keeps his class). */
int gm_class_locked(void)
{
    return MEM32(SESSION) == 3u && gm_infection() && infection_class_locked();
}

int gm_class_free(uint32_t ret, int was)
{
    if (!was || (ret != 0x001F84DEu && ret != 0x001F87BCu && ret != 0x001F88B0u && ret != 0x00284C19u) || !gm_class_locked())
        return was;
    if (ret != 0x001F84DEu) {
        fprintf(stderr, "[INFECT] a class change after the countdown: %s\n", ret == 0x00284C19u ? "a joiner's, refused" : "not made");
        fflush(stderr);
    }
    return 0;
}

/* The change asked for in the countdown is due at once (the game's wait of 5 to 20 s would outlast it), and he respawns by
 * himself (gm_class_respawn). */
void gm_class_picked(uint32_t local)
{
    int p;
    if (local > 1u || !gm_infection() || infection_class_locked())
        return;
    p = (int8_t)MEM8(LOCAL_IDX + local);
    if (p < 0 || p >= 16)
        return;
    MEM32(KILLS + 0x2Cu * (uint32_t)p + 0x18u) = 0;
    s_cc_go |= 1u << p;
    s_cc_go_at[p] = GetTickCount();
    s_cc_clock[p] = MEMF(CLOCK);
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

/* Change Now's own death, or Infection's class change (follow_cam.c, gm_state_frame): 1 = player i of this machine goes straight on to his
 * respawn: no follow cam waiting for A, no respawn-point pane. Only while the class change's death is what he is dead
 * of (ctl +0x640, the old class; no other killer in +0x3A4: shot in between, he gets the usual screen). The kill takes its
 * countdown from how the body died (3 s for two of them): none here. */
int gm_class_respawn(int i)
{
    uint32_t ctl;
    if (i < 0 || i >= 16 || !(s_cc_go >> i & 1u))
        return 0;
    if ((!gm_gg() && !gm_infection()) || GetTickCount() - s_cc_go_at[i] > 15000u) {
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
    /* Infection: a moment longer, till the kill list has its "changed to ..." (30 frames on, from the fields a respawn clears). */
    MEM16(ctl + 0x212u) = gm_infection() && MEMF(CLOCK) >= s_cc_clock[i] && MEMF(CLOCK) < s_cc_clock[i] + 1.1f
                                  && GetTickCount() - s_cc_go_at[i] < 4000u ? 2u : 0u;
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

/* The map the spots are for, as the tables below name it: the level, or 0x100 + the story level for a custom map (to-do
 * 444: the Windmill keeps its rules' level number, Fortress Deux's 76, so that map's places would count there too). */
static uint32_t spots_map(void)
{
    const int w = cmap_story_level();
    return w >= 0 ? 0x100u + (uint32_t)w : MEM32(LEVEL_NOW);
}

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
    s_spots_level = spots_map();
    s_spots_nodes = n;
    while (s_nspots < NSPOTS) {         /* a custom map's own, from its file: the same on every machine */
        Cand *s = &s_spot[s_nspots];
        float h;
        if (!cmap_ffa_spot(s_nspots, s->p, &h))
            break;
        s->yaw = heading_yaw(h);
        s->game = nearest_game_point(s->p);
        s_nspots++;
    }
    if (s_nspots) {
        fprintf(stderr, "[FFA] spots: %d of the custom map's own\n", s_nspots);
        return;
    }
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
    if (spots_map() != s_spots_level || (int16_t)MEM16(NROUTES) != s_spots_nodes)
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
/* Who spawns at our spread-out spots, with no point to pick: everybody without teams, and in Infection the infected (the user
 * 2026-12-27: "You should instead spawn at one of the free-for-all spawns whenever spawning as an infected"). */
static int free_spawn(int p)
{
    return gm_no_teams() || (gm_infection() && gm_slot_side(p) == 1);
}

void gm_spawn_point(uint32_t sp, uint32_t gen_ret)
{
    uint32_t tab = MEM32(SPAWNS), c, ctl, pos, cam, p;
    int idx, k = -1, start, gp, from_plan = 0, rank = -1, humans = 0;
    float d = -1.0f;
    Cand cd;
    DWORD now = GetTickCount();
    if (gen_ret || !gm_ours() || !ptr_ok(tab))
        return;
    idx = (int)MEM8(sp + 4u);
    if (!free_spawn(idx))
        return;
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

/* Infection's survivors come back where the match began (the user 2026-12-27: "If a player changes their class during infection,
 * they can choose any spawn location. Remove the ability to do so from infection and respawn them at the maps initial spawn
 * point."): ctl +0x216, which the pane would write, still holds the group the match's start picked; else one of the side's,
 * as that does (0x002B6FD0: +0x17 bit 7 = a group's first point, the low bits its side). -1 = the map has none. */
static int first_group(uint32_t ctl, int side)
{
    const uint32_t tab = MEM32(SPAWNS);
    const int n = (int)MEM32(NSPAWNS), now = (int8_t)MEM8(ctl + 0x216u);
    int k, list[128], got = 0;
    if (!ptr_ok(tab))
        return -1;
    for (k = 0; k < n && k < 128; k++)
        if (MEM8(tab + 0x18u * (uint32_t)k + 0x17u) == (uint8_t)(0x80 | side)) {
            if (k == now)
                return k;
            list[got++] = k;
        }
    return got ? list[rnd() % (uint32_t)got] : -1;
}

/* Before the player state machine (after the follow cam's hold): a local human whose death countdown ran out skips
 * the respawn-point pane. Its far spot is picked now (the fade's camera shows that area: +0x216), and the state goes
 * straight to 0xB, as after an A on the pane: the fade, the spawn camera, the respawn. A player who would go out of
 * the match (lives) is left to the game; one the follow cam holds reads state 1 here and comes through after its A. */
/* A custom map whose teams have one base each (to-do 444): the respawn-point pane would offer one row, or the names of
 * its rules' map. The only open spawn group of player i's side (a head: +0x17 bit 7, the side below it, 2 = both's) as
 * its index in the table; -1 with none or several, or not on a custom map: the pane as ever. */
static int one_base(int i)
{
    const uint32_t tab = MEM32(SPAWNS);
    const int n = (int)MEM32(NSPAWNS);
    int k, found = -1;
    if (!cmap_custom_world() || !ptr_ok(tab) || i < 0 || i > 15)
        return -1;
    for (k = 0; k < n && k < 127; k++) {
        const uint32_t s = MEM8(tab + 0x18u * (uint32_t)k + 0x17u);
        if (!(s & 0x80u) || ((s & 0x7Fu) != 2u && (s & 0x7Fu) != MEM32(0x007761A0u + 4u * (uint32_t)i)))
            continue;
        if (found >= 0)
            return -1;
        found = k;
    }
    return found;
}

/* The players of this machine whose respawn countdown ran out go back to that base at once: what A on the pane does. */
static void one_base_frame(void)
{
    const int nv = (int)MEM32(VIEWS_M1) + 1;
    int v;
    for (v = 0; v < nv && v < 2; v++) {
        const int i = (int8_t)MEM8(LOCAL_IDX + (uint32_t)v);
        const uint32_t ctl = ctl_of(char_of(i));
        int k;
        if (!ctl || MEM32(ctl + 0xBCu) != 0u || MEM32(ctl + 0x204u) != 2u || (int16_t)MEM16(ctl + 0x212u) >= 1
            || (lives_counted() && lives_of(i) < 2) || (k = one_base(i)) < 0)
            continue;
        MEM8(ctl + 0x216u) = (uint8_t)k;
        MEM32(ctl + 0x204u) = 0xBu;
    }
}

/* The pane opened all the same (a class change while alive goes straight to it): with one base it takes it by itself. */
void gm_one_base_pane(uint32_t c)
{
    const uint32_t ctl = ctl_of(c);
    if (ctl && !gm_no_teams() && one_base(index_of(c)) >= 0)
        MEM16(ctl + 0x212u) = 0;
}

/* A showdown in a match without Number of Lives: that view's player has no life to come back with. With Number of Lives the
 * game leaves its countdown text out by itself (0x002CBA5A). */
int gm_out_view(int view)
{
    return s_showdown && !MEM8(LIVES_ON) && lives_of((int8_t)MEM8(LOCAL_IDX + (uint32_t)(view & 1))) < 2;
}

void gm_state_frame(void)
{
    int v, nv;
    DWORD now;
    if (!gm_no_teams() && cmap_custom_world() && MEM32(SESSION) == 3u && !MEM8(ENDING))
        one_base_frame();
    if (!gm_ours() || MEM32(SESSION) != 3u || MEM8(ENDING))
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
        const int home = gm_infection() && !free_spawn(i);
        if (!home && !free_spawn(i))
            continue;
        if (!ctl || MEM32(ctl + 0xBCu) != 0u || MEM32(ctl + 0x204u) != 2u || (int16_t)MEM16(ctl + 0x212u) >= 1)
            continue;
        if (!change && lives_counted() && lives_of(i) < 2) {
            /* out of the match at the countdown's end: the game's own way, but for a showdown in a match without Number of
             * Lives: the game would offer its point pane for a respawn that never comes (step 5 of to-do 444, 2026-12-31).
             * What A on the pane does: the fade, then player_died takes the last life. */
            if (!MEM8(LIVES_ON)) {
                if (MEM8(ctl + 0x216u) >= MEM32(NSPAWNS))
                    MEM8(ctl + 0x216u) = 0;
                MEM32(ctl + 0x204u) = 0xBu;
                fprintf(stderr, "[FFA] showdown: player %d is out, without the point pane\n", i);
            }
            continue;
        }
        if (home) {
            if ((gp = first_group(ctl, gm_slot_side(i))) < 0)
                continue;
            MEM8(ctl + 0x216u) = (uint8_t)gp;
            MEM32(ctl + 0x204u) = 0xBu;
            s_cc_go &= ~(1u << i);
            fprintf(stderr, "[INFECT] player %d comes back at the match's first spawn (group %d)%s\n", i, gp,
                    change ? ", a new class" : "");
            continue;
        }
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
static int s_end_side = 2;              /* with no one winner: the side that won (0 SHC, 1 Tediz; Infection), 2 a draw */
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
                                            "the tie showdown", "no human left", "every weapon done",
                                            "the last survivor", "no survivor left", "the Points to Win",
                                            "a vote to skip it", "the last goal", "the host's Quit to Lobby" };
#define END_SKIPPED 10
#define END_GOALS   11                  /* Attack and Defend: the last goal */
#define END_HOST    12                  /* to-do 576: the host's Quit to Lobby */
static int s_skip;                      /* to-do 430: the players voted to skip this match; 2 = to-do 576, its host ended it */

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
    if (gm_jug())
        return juggernaut_points(p);    /* (then kills) */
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
    int w = winner >= 0 ? team_of(char_of(winner)) : s_end_side;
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
            winner >= 0 ? "player " : w == 2 ? "a draw " : "a side's win ", winner, winner >= 0 ? kills_of(winner) : 0, w);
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
    /* on a joiner a bot of the host's: its stand-in's own entry has the host's name for it (in a team match that was
     * the only way: its awards and double kills were left out, seen 2026-12-26) */
    if (c && ptr_ok(a = net_bots_puppet_entry(c))) {
        for (i = 0; i < 16 && MEM8(a + 0x794u + (uint32_t)i); i++)
            s_wname[w][i] = MEM8(a + 0x794u + (uint32_t)i);
        s_wname[w][i] = 0;
        if (i)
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

/* Infection's end (to-do 439, infection.c): nobody left: the Tediz; the time limit: the SHC, and one left alone is shown.
 * The game's own check would end it at once, with nobody on the Tediz side yet. */
static int infection_end(void)
{
    const float limit_s = (float)(MEM8(TIME_LIMIT) < 1u ? 20u : MEM8(TIME_LIMIT)) * 60.0f;
    const int time_up = MEMF(CLOCK) > limit_s;
    int w = -1;
    const int side = infection_over(time_up, &w), why = w >= 0 ? 7 : side ? 8 : 3;
    if (side < 0)
        return 0;
    s_end_side = side;
    if (w >= 0)
        return show_then_end(w, why);
    /* no one winner: the end's words (infection_end_draw) stand as long, over the match as it is */
    s_show_reason = why;
    s_show_at = GetTickCount() ? GetTickCount() : 1u;
    fprintf(stderr, "[FFA] the match is decided by %s: its words for %u ms, then the end\n", reason_names[why], HOLD_MS);
    return 0;
}

/* mp_round_end_check's replacement in Free for All (no arguments, eax 0 / 1; -1 = not ours, the game's own runs).
 * The game's team rules would end it wrongly (a "team" with nobody left, a team's score at the time limit). Only the
 * host or a local game decides; a joiner hears the end in the host's EndG. */
void gm_skip_match(void)
{
    s_skip = 1;
}

/* Team Deathmatch's Kill Limit reached (the user 2026-12-31: "When a kill limit is selected, the game ends when a teams combined
 * kills is equal to the kill limit"): that team wins, at once, as at the time limit. Kills as the boards count them. Both
 * in the same frame: the one with more, else a draw. Under it the game's own end at the time limit stands: the most kills. */
static int team_limit_end(void)
{
    const int lim = team_limit_now(), n = nplayers();
    int k[2] = { 0, 0 }, p;
    if (lim <= 0 || gm_ours() || !MEM8(NO_TASKS) || MEM32(SESSION) != 3u || !MEM8(MATCH_ON) || MEM8(ENDING)
        || (MEM8(NET_ON) && !MEM8(HOST_FLAG)))
        return 0;
    for (p = 0; p < n && p < 16; p++)
        if (present(p))
            k[gm_slot_side(p)] += kills_of(p);
    if (k[0] < lim && k[1] < lim)
        return 0;
    s_end_side = k[0] > k[1] ? 0 : k[1] > k[0] ? 1 : 2;
    fprintf(stderr, "[TDM] the Kill Limit of %d: SHC %d, Tediz %d\n", lim, k[0], k[1]);
    end_now(-1, 1);
    return 1;
}

/* To-do 576 (the user 2026-12-31): the host's "Quit to Lobby" in the pause: the same end as a skip vote's, in every mode. */
int gm_host_can_end(void)
{
    return MEM32(SESSION) == 3u && MEM8(NET_ON) && MEM8(HOST_FLAG) && MEM8(MATCH_ON) && !MEM8(ENDING) && !s_show_at;
}

void gm_host_end_match(void)
{
    if (gm_host_can_end())
        s_skip = 2;
}

int gm_end_check(void)
{
    int n, p, lim, nalive = 0, nout = 0, humans = 0;
    uint32_t all = 0, living = 0;
    float limit_s;
    /* To-do 430, in every mode: "A draw, with the results board" (the user 2026-12-25), so nobody skips to win. */
    if (s_skip && s_show_at)            /* its winner is being shown: too late to make it a draw */
        s_skip = 0;
    if (s_skip && MEM32(SESSION) == 3u && MEM8(MATCH_ON) && !MEM8(ENDING) && (!MEM8(NET_ON) || MEM8(HOST_FLAG))) {
        const int why = s_skip == 2 ? END_HOST : END_SKIPPED;
        s_skip = 0;
        s_show_at = 0;
        end_now(-1, why);
        return 1;
    }
    if (team_limit_end())
        return 1;
    if (!gm_ours())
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
    if (gm_infection())
        return infection_end();
    if (gm_attack()) {
        const int side = attack_over(MEMF(CLOCK) > (float)(MEM8(TIME_LIMIT) < 1u ? 20u : MEM8(TIME_LIMIT)) * 60.0f);
        if (side < 0)
            return 0;
        s_end_side = side;
        end_now(-1, side == cmap_attackers() ? END_GOALS : 3);
        return 1;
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
    if (gm_jug() && jug_points_now() > 0) {         /* to-do 523: the first to the Points to Win */
        int best = -1;
        for (p = 0; p < 16; p++)
            if ((all >> p & 1u) && score_of(p) >= jug_points_now() && (best < 0 || score_of(p) > score_of(best)))
                best = p;
        if (best >= 0)
            return show_then_end(best, 9);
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
    /* This machine's player without a profile (the console's mpstart, the Berri Editor's Test) has no name: his row was
     * blank. */
    if (ret == 0x00228150u && ptr_ok(row) && !MEM8(row + 4u) && MEM32(GAME_TYPE) == 1u)
        memcpy((void *)XBOX_PTR(row + 4u), "Player", 7);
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
    if (slot < 0 || slot >= 16 || !ptr_ok(wname) || !MEM16(wname) || !gm_ours())
        return;
    for (i = 0; i < 31 && MEM16(wname + 2u * (uint32_t)i); i++)
        s_wname[slot][i] = MEM16(wname + 2u * (uint32_t)i);
    s_wname[slot][i] = 0;
}

/* mp_board_fill_compare (edx = list A, ecx = list B; [esp+4] &winner, [esp+8] &tie, [esp+0xC] the EndGStat flag):
 * before it, in Free for All, the lists are built from this machine's own match block (flag 0: a joiner's kills
 * follow within seconds; EndGStat's lists would lose the out flags and the slots). */
/* The results' two big words in the glass, "SHC" "Win": Infection's side by its own name. After the game made the list. */
void gm_results_title(void)
{
    const uint32_t it = MEM32(0x00849924u), w = MEM8(WINNER);
    uint32_t s, i;
    if (!gm_infection() || w > 1u || !ptr_ok(it))
        return;
    s = wstr_set(WS_LINE, w ? tr(N_("Infected")) : tr(N_("Survivors")));
    for (i = 0; s && i < 63u && MEM16(s + 2u * i); i++)
        MEM16(it + 2u * i) = MEM16(s + 2u * i);
    if (s)
        MEM16(it + 2u * i) = 0;
}

int gm_board_begin(uint32_t flag_at)
{
    if (gm_infection() || gm_attack()) {                /* the two sides' lists stay (infection_board) */
        s_stamp = 1;
        s_board_seen = 0;
        return 1;
    }
    if (!gm_no_teams())
        return 0;
    if (!joiner())
        MEM32(flag_at) = 0;
    s_stamp = 1;
    s_board_seen = 0;
    return 1;
}

#define ROW_SIZE 0x94u

typedef struct { uint8_t b[ROW_SIZE]; int slot, named, who, key1, key2, key3; } Row;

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

static char s_jug_name[32];             /* the Juggernaut's, as the boards write it (gm_mp_frame) */

/* The first n rows into the two lists anew, each to the one its slot field says; the lists' buffers stay the board's. */
static int deal_rows(const uint32_t list[2], Row *rows, int n)
{
    static uint32_t scratch;            /* a row while it is pushed */
    int i;
    if (!scratch && !(scratch = guest_alloc(ROW_SIZE)))
        return 0;
    for (i = 0; i < 2; i++)
        MEM32(list[i] + 8u) = MEM32(list[i] + 4u);      /* empty */
    for (i = 0; i < n; i++) {
        Regs r;
        memcpy((void *)XBOX_PTR(scratch), rows[i].b, ROW_SIZE);
        regs_save(&r);
        g_eax = list[rows[i].slot & 1];
        g_ecx = scratch;
        g_esp -= 4;
        MEM32(g_esp) = 0;
        sub_0022D760();
        regs_load(&r);
    }
    return 1;
}

/* Infection's boards (to-do 439) keep the two sides' lists (A the Tediz, B the SHC). In solo Dumbots the game sorts the bots by
 * the setup's two lists, where an infected one is still an SHC: the rows are dealt again by the side each is on now, most
 * kills first. Once the match is decided the winner is the side the mode says, not the one with more points. */
#define LOCAL_TEAM   0x00862CC0u        /* u32 x2 */
#define SLOT_TEAM    0x007761A0u        /* u32 x16: the side of each slot's next spawn */

static uint32_t infection_board(uint32_t list_a, uint32_t list_b, uint32_t pwin, uint32_t ptie, uint32_t al)
{
    static Row rows[32];
    const uint32_t list[2] = { list_b, list_a };    /* by side */
    const int w = MEM8(WINNER);
    int n = 0, s, p;
    if (MEM32(GAME_TYPE) == 1u) {
        for (s = 0; s < 2; s++) {
            const uint32_t b = MEM32(list[s] + 4u), e = MEM32(list[s] + 8u);
            uint32_t r;
            for (r = b; ptr_ok(b) && r + ROW_SIZE <= e && n < 32; r += ROW_SIZE, n++) {
                memcpy(rows[n].b, (const void *)XBOX_PTR(r), ROW_SIZE);
                rows[n].slot = s;       /* (the side, here) */
                for (p = 0; p < nplayers(); p++)
                    if (present(p) && s_name[p][0] && !strncmp(s_name[p], (const char *)rows[n].b + 4, 31)) {
                        rows[n].slot = infection_side(p);
                        break;
                    }
                rows[n].key1 = *(const int32_t *)(rows[n].b + 0x84);     /* kills, then points: the game's order */
                rows[n].key2 = *(const int32_t *)(rows[n].b + 0x88);
                rows[n].key3 = 0;
            }
        }
        qsort(rows, (size_t)n, sizeof rows[0], row_cmp);
        deal_rows(list, rows, n);
    }
    if (!MEM8(ENDING) || w > 1)
        return al;
    if (ptr_ok(pwin))
        MEM8(pwin) = (uint8_t)w;
    if (ptr_ok(ptie))
        MEM8(ptie) = 0;
    return (al & ~0xFFu) | ((int)(MEM32(LOCAL_TEAM) & 1u) == w ? 1u : 0u);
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
    if (gm_infection() || gm_attack())
        return infection_board(list_a, list_b, pwin, ptie, al);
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
        w->who = slot;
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
        if (gm_gg() || gm_jug())        /* the weapon stage, or the Juggernaut's points, is the row's own points column */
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
    if (gm_jug()) {
        /* Juggernaut (the user 2026-12-27): "the juggernaut is listed at the top in red and non-juggernauts ... are underneath in
         * green, sorted by kill count high to low": list A, which the board writes in red, and list B in green, A first. */
        const uint32_t list[2] = { list_b, list_a };
        const int jug = juggernaut_slot();
        int known = 0;
        for (i = 0; i < n; i++)
            known |= jug >= 0 && rows[i].who == jug;
        for (i = 0; i < n; i++) {
            /* (a joiner's results come with the host's names, and the bots' players are gone by then: by his name) */
            rows[i].slot = jug >= 0 && (known ? rows[i].who == jug : s_jug_name[0] && !strncmp(s_jug_name, (const char *)rows[i].b + 4, 31));
            known |= rows[i].slot;
            rows[i].key1 = 0;
            rows[i].key2 = *(const int32_t *)(rows[i].b + 0x84);
            rows[i].key3 = *(const int32_t *)(rows[i].b + 0x88);
        }
        qsort(rows, (size_t)n, sizeof rows[0], row_cmp);
        deal_rows(list, rows, n);
        if (ptr_ok(pwin))
            MEM8(pwin) = 1u;
        if (ptr_ok(ptie))
            MEM8(ptie) = 0;
        for (i = 0; i < 2 && (int8_t)MEM8(LOCAL_IDX + (uint32_t)i) != s_end_winner; i++)
            ;
        return (al & ~0xFFu) | (MEM8(ENDING) && s_end_winner >= 0 && i < 2 ? 1u : 0u);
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
static int s_hdr_inf;                   /* the two lists' own words are in (Infection, Juggernaut) */
static int s_win_was = -1;              /* Juggernaut: the winner byte during the draw, which would put its side's list first */

uint32_t gm_board_draw_begin(void)
{
    uint32_t t = MEM32(BOARD_TEXTS), s;
    s_hdr_inf = 0;
    if (gm_infection() && ptr_ok(t)) {  /* the user 2026-12-27: "should be "Survivors" and "Infected"" */
        s_hdr_inf = wstr_set(WS_HEADER2, tr(N_("Infected"))) != 0u;
        return s_hdr_inf ? wstr_set(WS_HEADER, tr(N_("Survivors"))) : 0u;
    }
    if (gm_jug() && ptr_ok(t)) {        /* the user 2026-12-27: "Keep it "Weakling"" */
        s_hdr_inf = wstr_set(WS_HEADER2, tr(N_("Juggernaut"))) != 0u;
        return s_hdr_inf ? wstr_set(WS_HEADER, tr(N_("Weaklings"))) : 0u;
    }
    if (!gm_no_teams() || !ptr_ok(t) || !(s = wstr_set(WS_HEADER, gm_gg() ? tr(N_("Gun Game")) : tr(N_("Free for All")))))
        return 0;
    return s;
}

static uint32_t s_hdr_old[2];

void gm_board_draw_swap(uint32_t s, int put)
{
    uint32_t t = MEM32(BOARD_TEXTS);
    if (!put && s_win_was >= 0) {
        MEM8(WINNER) = (uint8_t)s_win_was;
        s_win_was = -1;
    }
    if (!s || !ptr_ok(t))
        return;
    if (put && gm_jug() && s_hdr_inf) {
        s_win_was = MEM8(WINNER);
        MEM8(WINNER) = 1u;
    }
    if (put) {
        s_hdr_old[0] = MEM32(t + 0xBCCu);
        s_hdr_old[1] = MEM32(t + 0xBD0u);
        MEM32(t + 0xBCCu) = s;          /* the SHC's list, the Tediz' */
        MEM32(t + 0xBD0u) = s_hdr_inf ? wstr(WS_HEADER2) : s;
    } else {
        MEM32(t + 0xBCCu) = s_hdr_old[0];
        MEM32(t + 0xBD0u) = s_hdr_old[1];
    }
}

/* Team Deathmatch: the two scores the pause's and the results' board show (the two s32 at args: the Tediz', the SHC's) are each
 * team's kills (the user 2026-12-31: "Show team kills"). The game counts flags and the like there, so they stood at 0 / 0;
 * what decides the match is the sum of the rows' kills, then of their CPs (0x002281A0), and these are the same rows: the
 * board's two lists, +0x20 and +0x30 (+4 begin, +8 end; a row: +0x84 kills). */
void gm_board_team_kills(uint32_t board, uint32_t args)
{
    int k;
    if (!ptr_ok(board) || gm_ours() || !MEM8(NO_TASKS))
        return;
    for (k = 0; k < 2; k++) {
        const uint32_t v = board + 0x20u + 0x10u * (uint32_t)k, end = MEM32(v + 8u);
        uint32_t r = MEM32(v + 4u);
        int32_t sum = 0;
        int i;
        if (ptr_ok(r) && ptr_ok(end))
            for (i = 0; i < 32 && r + ROW_SIZE <= end; i++, r += ROW_SIZE)
                sum += (int32_t)MEM32(r + 0x84u);
        MEM32(args + 4u * (uint32_t)k) = (uint32_t)sum;
    }
}

/* The boards' team scores and team pictures at the top (0x002284F0): none in Free for All. */
int gm_board_team_scores_off(void)
{
    return gm_ours();                   /* Infection: a side's points decide nothing */
}

/* The HUD's two team scores at the top (mp_hud_team_scores_draw 0x001CB330): not drawn in these modes (the user
 * 2026-12-16: "We can keep those numbers out for the initial release and revisit how we want to show scores later. It just
 * looks/feels weird to me to have the numbers in there current forms in the free-for-all game modes"). Until then this
 * player's kills or weapon number and the best other player's stood there (git history), but only in test matches: the
 * maps' scripts hide the row in a match started from the menus. */
int gm_hud_scores_off(void)
{
    return gm_ours();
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
 *   original side is red too; a disguised Sneeker stays yellow, as his name tag stays green (gm_tag_friend);
 * - Juggernaut (the user 2026-12-27: "Only the juggernaut should show as a red dot."): he is red and the normal players each
 *   other's yellow; to him everybody is red. */
#define RADAR_DRAW   0x008717B1u
#define RADAR_COLOUR 0x008717B4u
#define RADAR_ICON   0x00871294u
#define RADAR_ICON_ENEMY 0x008717BCu
#define RADAR_ICON_FRIEND 0x008717B8u
#define RADAR_XY     0x0087129Cu
#define RADAR_VIEWER 0x0084B350u
/* The place of a dot (the user 2026-12-29: "if they are directly in front of you and walk closer the dot moves closer from the center of the
 * radar, if they walk away the dot moves further from the center"): by the flat distance and direction only. The disc is a flat plate seen at a
 * slant, its middle the wedge's tip, its ring 5000 units away all round; the blip pass and the scene (UIRadar) place x / y on it rightly:
 *   f = behind / 5000, l = right / 5000, d = 5/6 - f/6, x = l / d, y = f / (0.8 d).
 * Two things spoiled it: the scene lifts the dot by the height (its mark on the plate, SP_PersonBase, has opacity 0), and our ring cut of 1.1.0
 * took x / y for straight lines on the screen and hid people ahead from 2780 units on (the ring: 5000). Now the height is 0 and the cut is the flat distance (to-do 557).
 * RECOMP_RADAR_ORIGINAL=1 = the original game (whole lift, no cut), 2 = as 1.1.0 to 1.1.1 (its cuts); for comparing. */
#define RADAR_X_VAR  0x00871278u
#define RADAR_H_VAR  0x0087127Cu
#define RADAR_Y_VAR  0x00871280u
#define RADAR_EDGE   0.95f              /* of 5000: a dot's middle on the ring's line behind (4755), just inside it ahead */
#define RADAR_R      1.18f              /* RECOMP_RADAR_ORIGINAL=2 */
#define RADAR_CY     0.43f
#define RADAR_LIFT   0.20f

static int radar_way(void)
{
    static int way = -1;
    if (way < 0) {
        const char *s = getenv("RECOMP_RADAR_ORIGINAL");
        way = s && (*s == '1' || *s == '2') ? *s - '0' : 0;
    }
    return way;
}

/* 1.1.0's cuts (to-dos 457, 476); 0 = the dot is not drawn. */
static int radar_old_cuts(float x, float h, float y)
{
    const float e = sqrtf(x * x + (y - RADAR_CY) * (y - RADAR_CY)) / RADAR_R, yd = y + RADAR_LIFT * h;
    if (e > 1.0f)
        return 0;
    if (sqrtf(x * x + (yd - RADAR_CY) * (yd - RADAR_CY)) > RADAR_R) {
        const float half = RADAR_R * RADAR_R - x * x, lim = half > 0.0f ? sqrtf(half) : 0.0f;
        MEMF(RADAR_H_VAR) = ((yd < RADAR_CY ? RADAR_CY - lim : RADAR_CY + lim) - y) / RADAR_LIFT;
    }
    return 1;
}

void gm_radar_person(uint32_t n)
{
    static float edge = -1.0f;
    static int log_on = -1;
    float x, h, y, f, l, r;
    int in;
    uint32_t c, v;
    if (!MEM8(RADAR_DRAW))
        return;
    if (edge < 0.0f) {
        const char *s = getenv("RECOMP_RADAR_EDGE");        /* of the reach, 5000 units */
        edge = s && *s ? (float)atof(s) : RADAR_EDGE;
        if (edge <= 0.0f)
            edge = RADAR_EDGE;
        log_on = getenv("RECOMP_RADAR_LOG") != NULL;
    }
    x = MEMF(RADAR_X_VAR);              /* the callback has just put this dot's three numbers there */
    h = MEMF(RADAR_H_VAR);
    y = MEMF(RADAR_Y_VAR);
    f = y * (2.0f / 3.0f) / (1.0f + y * (2.0f / 15.0f));    /* back to the flat place */
    l = x * (5.0f - f) / 6.0f;
    r = sqrtf(f * f + l * l);
    in = radar_way() == 1 ? 1 : radar_way() == 2 ? n >= 16u || radar_old_cuts(x, h, y) : r <= edge;
    if (radar_way() == 0)
        MEMF(RADAR_H_VAR) = 0.0f;
    if (log_on && n < 16u) {            /* tests: each dot's place, at most once a second a person */
        static DWORD said[16];
        if (GetTickCount() - said[n] > 1000u) {
            said[n] = GetTickCount();
            fprintf(stderr, "[RADAR] person %u: e %.3f flat %.0f ahead %.0f right %.0f x %.3f y %.3f height %.3f %s\n", n, r / edge,
                    r * 5000.0f, -f * 5000.0f, l * 5000.0f, x, y, h, in ? "drawn" : "past the ring: not drawn");
        }
    }
    if (!in) {
        MEM8(RADAR_DRAW) = 0;
        return;
    }
    if (n >= 16u)                       /* the game's second list (an enemy's things, shown to a Sneeker): its own colour */
        return;
    if (gm_jug()) {                     /* to-do 523: by who is whose enemy, whatever their sides */
        const int me = index_of(MEM32(RADAR_VIEWER)), foe = gm_foes(me, (int)n);
        if (me < 0 || me == (int)n)
            return;
        MEM32(RADAR_ICON) = MEM32(foe ? RADAR_ICON_ENEMY : RADAR_ICON_FRIEND);
        MEM32(RADAR_COLOUR) = (MEM32(RADAR_COLOUR) & 0xFF000000u) | (foe ? 0x00FF0000u : 0x00FFFF00u);
        return;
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
    return hold_on() && (s_show_winner >= 0 || gm_infection()) && gm_ours();
}

/* camera_update_view_matrix (cdecl: the camera): while the winner is shown, every local view looks at them from the
 * front, turning slowly round them; the camera's wall test pulls it in. 1 = written (the controller's own view). */
int gm_winner_camera(uint32_t cam)
{
    const uint32_t base = MEM32(CAMS);
    uint32_t ctl, c, off;
    float p[3], anchor[3], eye[3], hit[3], h, t, fit = 1.0f, len2 = 0.0f, dot = 0.0f;
    int k;
    if (!hold_on() || s_show_winner < 0 || !gm_ours() || !ptr_ok(base) || cam < base)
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
        print_centred_at(s, 320, nv == 1 ? 120 : v == 0 ? 52 : 292, 1.3f);     /* (its words stand under it) */
}

/* ---- online: the match's state to the joiners (KIND_RULES after the mode) ------------------------------- */

static volatile LONG s_txlock, s_rxlock;
#define EXT_HEAD 4                      /* the GG settings byte, the options byte, the mode's own and one more go before the state */
static uint8_t s_tx[GM_RULES_EXT_MAX - EXT_HEAD];
static int s_ntx;
static uint8_t s_rx[GM_RULES_EXT_MAX - EXT_HEAD];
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

/* [0] Gun Game's settings (bit 0 Reverse, bit 1 Abilities: sent in the lobby too, before any class is made), [1] the
 * options byte (to-do 511: OPT_MUT_SHIFT above; the message's own [5]), [2] the settings of the mode picked (to-do 439: own_byte;
 * the message's [6]), [3] one more (to-do 550: MORE_*; the message's [7]), then the match's state (host_tx). Both sides
 * always run the same version (net_xnet.c refuses another), so the state could move one byte on. */
int gm_rules_fill_ext(uint8_t *out, int cap)
{
    int n = EXT_HEAD;
    if (cap < EXT_HEAD)
        return 0;
    out[3] = (uint8_t)(gm_ff_chosen() ? 0 : MORE_FF_OFF);
    out[2] = (uint8_t)own_byte();
    out[1] = (uint8_t)opts_chosen();
    out[0] = (uint8_t)((gm_gg_reverse_chosen() ? 1u : 0u) | (gm_gg_abilities_chosen() ? 2u : 0u));
    lock(&s_txlock);
    /* To-do 467 (find 7): only while a match runs. The last match's state went out from the lobby too, and a joiner
     * whose next match had begun (the host a moment behind) took its winner or showdown for this one's. */
    if (MEM32(SESSION) != 3u)
        s_ntx = 0;
    if (s_ntx > 0 && s_ntx + EXT_HEAD <= cap) {
        memcpy(out + EXT_HEAD, s_tx, (size_t)s_ntx);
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
    if (len <= 0)
        return;
    {
        const LONG was = InterlockedExchange(&s_heard_opts, p[0]);
        if ((was ^ p[0]) >> OPT_MUT_SHIFT & GM_MUT_ALL) {
            char t[64];
            gm_mut_text(p[0] >> OPT_MUT_SHIFT & GM_MUT_ALL, t, sizeof t);
            fprintf(stderr, "[MUT] the host's mutators heard: %s\n", t);
        }
        if ((was ^ p[0]) & OPT_SET)
            fprintf(stderr, "[SET] the host's weapon set heard: %s\n", gm_set_name(p[0] & OPT_SET));
    }
    p++;
    len--;
    if (len <= 0)
        return;
    if (InterlockedExchange(&s_heard_own, p[0]) != (LONG)p[0])
        fprintf(stderr, "[MODE] the host's settings of its mode heard: %02X\n", p[0]);
    p++;
    len--;
    if (len <= 0)
        return;
    if (InterlockedExchange(&s_heard_more, p[0]) != (LONG)p[0])
        fprintf(stderr, "[MODE] the host's Friendly Fire heard: %s\n", p[0] & MORE_FF_OFF ? "off" : "on");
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
 * (id, j), [4] the tied players' count, 3 bytes a key each, then with flag 8 the mode block (GM_MODE_BLOCK bytes, to-do 439;
 * modes without one, Free for All and Gun Game, send none), then the plan's count and per player its key and where
 * it spawns next (s16 x y z, yaw): 10 bytes each; players still loading into the match first (to-do 479). */
static int mode_block_fill(uint8_t b[GM_MODE_BLOCK])
{
    memset(b, 0, GM_MODE_BLOCK);
    b[0] = (uint8_t)mode_now();
    if (b[0] == GM_INF)
        infection_fill(b);
    else if (b[0] == GM_JUG)
        juggernaut_fill(b);
    else if (b[0] == GM_ATTACK)
        attack_fill(b);
    else
        return 0;
    return 1;
}

static void mode_block_heard(const uint8_t b[GM_MODE_BLOCK])
{
    if (b[0] != mode_now())
        return;                         /* the mode changed between the two */
    if (b[0] == GM_INF)
        infection_heard(b);
    else if (b[0] == GM_JUG)
        juggernaut_heard(b);
    else if (b[0] == GM_ATTACK)
        attack_heard(b);
}

static void host_tx(void)
{
    static DWORD plan_at;
    uint8_t b[sizeof s_tx];             /* 16 players: 1 + 3 + 1 + 48 + 14 + 1 + 160 = 228 */
    uint8_t mb[GM_MODE_BLOCK];
    const int block = mode_block_fill(mb), plan = gm_no_teams() || gm_infection();
    int n = 0, p, cnt_at;
    uint16_t id;
    uint8_t j;
    DWORD now = GetTickCount();
    b[n++] = (uint8_t)((s_showdown ? 1 : 0) | (s_show_winner >= 0 ? 2 : 0) | (plan ? 4 : 0) | (block ? 8 : 0));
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
    if (block) {
        memcpy(b + n, mb, sizeof mb);
        n += (int)sizeof mb;
    }
    if (!plan) {                        /* with teams the game picks the spawns */
        lock(&s_txlock);
        memcpy(s_tx, b, (size_t)n);
        s_ntx = n;
        unlock(&s_txlock);
        return;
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
    if ((b[0] & 8u) && at + GM_MODE_BLOCK <= n) {
        mode_block_heard(b + at);
        at += GM_MODE_BLOCK;
    }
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
    fprintf(stderr, "[GG] Number of Lives read as off (this mode has unlimited lives)\n");
}

void gm_lives_back(void)
{
    if (s_lives_kept && MEM32(SESSION) != 3u) {
        if (!MEM8(LIVES_ON))
            MEM8(LIVES_ON) = s_lives_kept;
        s_lives_kept = 0;
    }
}

int gm_mode_picked(void)
{
    return !deathmatch_rules() ? GM_MAP : ours_now() ? gm_chosen() : GM_TDM;
}

/* To-do 444: a custom map offers only the modes its file names. A pick from another map that it doesn't offer gives way
 * to the nearest one it does. */
static void custom_map_mode(void)
{
    const int index = (int8_t)MEM8(0x0077627Cu);
    const int now = !deathmatch_rules() ? GM_MAP : ours_now() ? gm_chosen() : GM_TDM;
    const int row = now == GM_MAP ? cmap_rules_wanted() : gm_row_of(now);
    int fit;
    if (joiner())
        return;
    fit = cmap_mode_fit(index, row, 1);
    if (fit != row)
        cmap_rules_want(gm_of_row(fit) == GM_MAP ? fit : 0);
    if ((fit = gm_of_row(fit)) == now)
        return;
    fprintf(stderr, "[FFA] the map %s has no %s: %s instead\n", cmap_map_name(index) ? cmap_map_name(index) : "(an original)", gm_mode_name(now), gm_mode_name(fit));
    gm_choose(fit, -1);
    MEM8(TASK_AWARE) = fit == GM_MAP;
    MEM8(TDM_BYTE) = fit != GM_MAP;
    /* mp_match_start 0x0025B170 has made this of the two just before (0x0025B1B8): with the old answer, "not a deathmatch", the map's
     * script gave the bots its flag jobs in Team Deathmatch (2026-12-31, the user: "you are good to go with the fix") */
    MEM8(NO_TASKS) = fit != GM_MAP;
}

/* The host's lobby (online_menus.c, every frame of it, the map picked): the same already here, not only as the match starts. A
 * host who never opened Configure Game's Map part was listed as "Objectives", and a joiner waiting in the lobby had worked out
 * "not a deathmatch" from the old byte before the new one came: flags and team scores on that copy alone (step 5's online test,
 * 2026-12-31; the user: "Yes, fix it"). */
void gm_lobby_frame(void)
{
    if (!s_kept)
        custom_map_mode();
}

/* ---- for the match awards (to-do 510, match_awards.c) ------------------------------------------------------------ */

int gm_match_live(void)
{
    return MEM8(MP_FLAG) && MEM32(SESSION) == 3u;
}

int gm_slot_there(int p)
{
    return p >= 0 && p < 16 && present(p);
}

int gm_slot_owned(int p)
{
    return p >= 0 && p < 16 && owned(p);
}

int gm_slot_side(int p)
{
    return p >= 0 && p < 16 ? (int)(MEM32(SLOT_TEAM + 4u * (uint32_t)p) & 1u) : 0;
}

int gm_slot_key(int p, uint8_t k[3])
{
    uint16_t id;
    uint8_t j;
    if (!MEM8(NET_ON) || p < 0 || p >= 16 || !present(p) || !key_of(p, &id, &j))
        return 0;
    k[0] = (uint8_t)id;
    k[1] = (uint8_t)(id >> 8);
    k[2] = j;
    return 1;
}

int gm_key_slot(const uint8_t k[3])
{
    return slot_of_key((uint16_t)(k[0] | k[1] << 8), k[2]);
}

int gm_weapons_rebuild(int p)
{
    const uint32_t c = char_of(p), ctl = ctl_of(c);
    return ctl ? weapons_rebuild(p, c, ctl) : 0;
}

int gm_showdown(void)
{
    return s_showdown;
}

/* To-do 523, "marked for everyone": over the Juggernaut stands that word in gold in place of his name (the name is in the
 * score line and the kill list). The tag pass alone (recomp_manual.c); a disguise does not hide him. */
static int tag_is_jug(uint32_t ch)
{
    const int p = index_of(ch);
    return p >= 0 && p < 16 && gm_jug() && p == juggernaut_slot();
}

/* Juggernaut (the user 2026-12-27: "Make it so the juggernaut can reload the strayfur while moving. currently they are forced to
 * stand still (only make this change for this game mode)"): the Strayfur's update 0x00325870 alone sets the "can't run"
 * count +0x180 to 0xFF as its reload starts, till the clip ends; every other weapon's reload walks on (the legs are a layer
 * of their own). */
int gm_reload_walks(uint32_t ch)
{
    return tag_is_jug(ch);
}

uint32_t gm_tag_name(uint32_t ch, uint32_t name)
{
    const uint32_t s = name && tag_is_jug(ch) ? wstr_set(WS_JUG, tr(N_("Juggernaut"))) : 0u;
    return s ? s : name;
}

int gm_tag_gold(uint32_t ch)
{
    return tag_is_jug(ch);
}

float gm_clock(void)
{
    return MEMF(CLOCK);
}

/* A player of this machine out of his seat, the game's own way (0x0038DF90, edi = the character: the call the Exit button leads to;
 * the other machines hear it with his state). char +0x135 = the vehicle's character + 1; its object (+0x570, +4 points
 * back) has +0x1EC seats from +0x1F0 on, 0xB0 each. An empty vehicle blows up by its own countdown. The short time without
 * hits (+0x234) as after the Exit button (0x002F3909). */
extern void sub_0038DF90(void);
#define VT_MAP_GUN   0x006416B8u        /* a mounted gun of the map */

int gm_out_of_seat(int p, int guns)
{
    const uint32_t c = char_of(p), base = MEM32(CHARS);
    uint32_t v, o;
    int i, seats, in = 0;
    Regs r;
    if (!gm_slot_owned(p) || !c || !MEM8(c + 0x135u) || MEM8(c + 0x135u) > 0x80u)
        return 0;
    v = base + CHAR_SIZE * (MEM8(c + 0x135u) - 1u);
    if (MEM32(v + 0x64u) != 0x35u || !ptr_ok(o = MEM32(v + 0x570u)) || MEM32(o + 4u) != v
        || (!guns && MEM32(o) == VT_MAP_GUN))
        return 0;
    seats = (int8_t)MEM8(o + 0x1ECu);
    for (i = 0; i < seats && i < 4; i++)
        in |= MEM32(o + 0x1F0u + 0xB0u * (uint32_t)i) == c;
    if (!in)
        return 0;                       /* he only stands on it */
    regs_save(&r);
    g_edi = c;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_0038DF90();
    regs_load(&r);
    MEM8(c + 0x234u) = 0x14u;
    fprintf(stderr, "[MODE] player %d is put out of his %s\n", p, MEM32(o) == VT_MAP_GUN ? "gun seat" : "vehicle");
    return 1;
}

int gm_slot_alive(int p)
{
    return gm_slot_there(p) && alive(p, -1);
}

int gm_slot_kills(int p)
{
    return kills_of(p);
}

int gm_slot_killer(int p)
{
    const uint32_t ctl = ctl_of(char_of(p));
    return ctl ? (int8_t)MEM8(ctl + 0x3A4u) - 1 : -1;
}

/* mp_kill_line_build's own test for "changes class" instead of "just died": no other killer, ctl +0x640 the old class. */
int gm_slot_class_change(int p)
{
    const uint32_t ctl = ctl_of(char_of(p));
    const int k = gm_slot_killer(p);
    return ctl && (k < 0 || k == p) && MEM32(ctl + 0x640u) != 0u;
}

int gm_slot_same_side(int a, int b)
{
    return a != b && !gm_foes(a, b);    /* (Juggernaut: two normal players, whose kills are team kills) */
}

void gm_slot_name(int p, char *out, size_t n)
{
    recap_name(p, out, n);
}

void gm_slot_name_forget(int p)
{
    if (p >= 0 && p < 16)
        memset(s_wname[p], 0, sizeof s_wname[p]);
}

/* The host's own id is written FFFF on the wire (key_of there), but a joiner's entry for the host may hold another
 * number: asked the other way round. */
void gm_slot_keys(uint32_t keys[16])
{
    uint16_t id;
    uint8_t j;
    int p;
    memset(keys, 0, 16 * sizeof keys[0]);
    if (!MEM8(NET_ON))
        return;
    for (p = 0; p < 16; p++)
        if (present(p) && key_of(p, &id, &j))
            keys[p] = 0x80000000u | (uint32_t)id << 8 | j;
    if (joiner())
        for (j = 0; j < 2; j++)
            if ((p = slot_of_key(0xFFFFu, j)) >= 0 && p < 16)
                keys[p] = 0x80000000u | 0xFFFFu << 8 | j;
}

/* The kill list's own line function (cdecl kind, picture, friendly fire; ebx = the text, copied): kind 1 without a picture
 * is the game's "X just died". A paragraph sign starts a place for a name there: none from ours. */
extern void sub_0027A1F0(void);
void gm_kill_list_say(const char *utf8)
{
    const uint32_t s = wstr_set(WS_KILLS, utf8);
    uint32_t i;
    Regs r;
    if (!s)
        return;
    for (i = 0; MEM16(s + 2u * i); i++)
        if (MEM16(s + 2u * i) == 0xA7u)
            MEM16(s + 2u * i) = ' ';
    regs_save(&r);
    g_ebx = s;
    g_esp -= 4; MEM32(g_esp) = 0;       /* friendly fire */
    g_esp -= 4; MEM32(g_esp) = 0;       /* the picture */
    {
        /* the kind picks the line's colour: 0 light blue as the clock (seen 2026-12-26: 1 dark purple, 2 / 6 green,
         * 3 red, 4 white, 5 nothing, 7 black); RECOMP_SAY_KIND tries another */
        static int kind = -1;
        if (kind < 0) {
            const char *e = getenv("RECOMP_SAY_KIND");
            kind = e && *e ? atoi(e) : 0;
        }
        g_esp -= 4; MEM32(g_esp) = (uint32_t)kind;
    }
    g_esp -= 4; MEM32(g_esp) = 0;       /* the return address */
    sub_0027A1F0();
    regs_load(&r);
}

/* mp_match_setup: a new match; everything of the last one forgotten. */
void gm_match_setup(void)
{
    custom_map_mode();
    cmap_rules_sync();                  /* before the game reads the map's row (0x002408CF) */
    memset(s_recap, 0, sizeof s_recap);     /* to-do 509 */
    match_awards_reset();               /* to-do 510 */
    s_kept = 0;                         /* to-dos 467, 470: the match taken over is over, its mode with it */
    if (gm_no_lives_next(-1))
        lives_off();
    else if (s_lives_kept) {
        MEM8(LIVES_ON) = s_lives_kept;
        s_lives_kept = 0;
    }
    winner_screen_reset();
    memset(s_sight, 0, sizeof s_sight);
    s_showdown = 0;
    s_tied = s_sd_done = 0;
    infection_reset();                  /* to-do 439 */
    juggernaut_reset();                 /* to-do 523 */
    attack_reset();
    if (!joiner() && gm_mode_next(GM_INF, -1))
        auto_balance_all_shc();         /* the slots are dealt, no character made yet */
    s_end_side = 2;
    s_end_winner = -1;
    s_end_reason = 0;
    s_skip = 0;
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

/* ---- the score line's numbers (to-do 465; drawn by score_line.cpp) --------------------------------------------- */

static GmStanding s_stand[2];           /* the game thread's; read under s_stand_seq (odd = being written) */
static volatile LONG s_stand_seq;
static volatile ULONGLONG s_stand_at;   /* when they were last written (a solo pause stops that, and hides the line itself) */
#define STAND_FRESH_MS 1000u
static int s_led[2] = { -1, -1 };       /* this view's player led when last looked: 1, 0, -1 not known */
static ULONGLONG s_lead_at[2];
static int s_lead_won[2];
extern int conker_MpPauseOpen(void);    /* recomp_manual.c */
extern int conker_MpHudHidden(void);

/* a before b on the boards: by score, then kills */
static int ahead(int a, int b)
{
    const int sa = score_of(a), sb = score_of(b);
    return sa > sb || (sa == sb && kills_of(a) > kills_of(b));
}

static void standing_frame(void)
{
    const ULONGLONG now = GetTickCount64();
    const int on = gm_ours() && MEM32(SESSION) == 3u && MEM8(MP_FLAG);
    int nv = (int)MEM32(VIEWS_M1) + 1, v, p;

    nv = nv < 1 ? 1 : nv > 2 ? 2 : nv;
    s_stand_at = now;
    InterlockedIncrement(&s_stand_seq);
    for (v = 0; v < 2; v++) {
        GmStanding *s = &s_stand[v];
        const int me = on && v < nv ? (int8_t)MEM8(LOCAL_IDX + (uint32_t)v) : -1;
        int behind = 0, level = 0, better = 0, leads;

        memset(s, 0, sizeof *s);
        s->slot = -1;
        s->lead_age = -1.0f;
        if (me < 0 || !present(me)) {
            if (!on)
                s_led[v] = -1;
            continue;
        }
        for (p = 0; p < 16; p++) {
            if (p == me || !present(p))
                continue;
            if (ahead(p, me))
                better++;
            else if (ahead(me, p))
                behind++;
            else
                level++;
        }
        s->views = nv;
        s->slot = me;
        s->gun_game = gm_gg();
        s->mode = mode_now();
        s->players = better + behind + level + 1;
        s->place = better + 1;
        s->tied = level;
        s->value = s->gun_game ? stage_of(me) : gm_jug() ? juggernaut_points(me) : kills_of(me);
        s->limit = s->gun_game ? GG_STAGES : gm_jug() ? jug_points_now() : kill_limit_now();
        if (gm_jug() && juggernaut_slot() >= 0) {
            s->is_jug = juggernaut_slot() == me;
            recap_name(juggernaut_slot(), s->who, sizeof s->who);
        }
        if (s->gun_game && s->value > GG_STAGES)
            s->value = GG_STAGES;
        if (s->mode == GM_ATTACK) {
            s->shown = attack_view(me, v, &s->atk) && !MEM8(ENDING) && s_show_winner < 0 && !conker_MpPauseOpen() && !conker_MpHudHidden();
            s_led[v] = -1;
            continue;
        }
        if (s->mode == GM_INF) {        /* to-do 439: how many SHC are left, no places */
            s->value = infection_left();
            s->limit = 0;
            s->shown = infection_running() && !MEM8(ENDING) && !s_show_at && !conker_MpPauseOpen()
                && !conker_MpHudHidden();
            s_led[v] = -1;
            continue;
        }
        /* The lead: alone at the top with something done for it. Someone level with him takes nothing away yet: it is
         * lost when someone is ahead. */
        leads = !better && !level && s->players > 1
            && (gm_jug() ? s->value > 0 : kills_of(me) > 0 || (s->gun_game && s->value > 1));
        if (s_led[v] < 0)
            s_led[v] = leads;
        else if (leads && !s_led[v]) {
            s_led[v] = 1;
            s_lead_won[v] = 1;
            s_lead_at[v] = now;
        } else if (better && s_led[v]) {
            s_led[v] = 0;
            s_lead_won[v] = 0;
            s_lead_at[v] = now;
        }
        s->lead_won = s_lead_won[v];
        s->lead_age = s_lead_at[v] ? (float)(now - s_lead_at[v]) / 1000.0f : -1.0f;
        s->shown = alive(me, -1) && !MEM8(ENDING) && s_show_winner < 0 && !conker_MpPauseOpen() && !conker_MpHudHidden();
    }
    InterlockedIncrement(&s_stand_seq);
}

int gm_standing(int view, GmStanding *out)
{
    LONG a;
    int tries;

    /* The user 2026-12-27: "After quitting the game, the position/score counter ... remains on the bottom right of the screen,
     * through to the menus": the match's frames, which write the numbers, end with it and left the last ones standing. */
    if (view < 0 || view > 1 || !g_xbox_mem_offset || MEM32(SESSION) != 3u || !MEM8(MP_FLAG)
        || GetTickCount64() - s_stand_at > STAND_FRESH_MS)
        return 0;
    for (tries = 0; tries < 100; tries++) {
        a = s_stand_seq;
        if (a & 1)
            continue;
        *out = s_stand[view];
        if (s_stand_seq == a)
            return out->views > 0;
    }
    return 0;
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
        open_fields_routes(gm_ours() && !gm_attack());  /* after the spots: they are picked by the links as the level has them */
        open_fields_frame(gm_ours() && !gm_attack());
    }
    standing_frame();
    if (g_xbox_mem_offset) {
        int v;
        mut_say();                      /* to-do 511 */
        for (v = 0; v < 16; v++)        /* gm_kill_line_args */
            if (MEM8(KILL_COUNT + (uint32_t)v) == 1u)
                s_line_done |= 1u << v;
            else
                s_line_done &= ~(1u << v);
    }
    if (!gm_ours() || MEM32(SESSION) != 3u)
        return;
    if (joiner())
        joiner_rx();
    if (joiner() && !MEM8(ENDING) && gm_no_teams())
        joiner_start_fix();
    if (gm_infection() && !MEM8(ENDING)) {
        MEM8(UNLIMITED) |= 1u;          /* lives are not counted (Dumbots fill the settings after the set-up) */
        lives_off();
        infection_frame();
    }
    if (gm_attack() && !MEM8(ENDING)) {
        MEM8(UNLIMITED) |= 1u;
        lives_off();
        attack_frame();
    } else if (!gm_attack())
        cmap_gates(99);                     /* the other modes: as after the last goal */
    if (gm_gg() && !MEM8(ENDING))
        gg_frame();
    if (gm_jug() && !MEM8(ENDING)) {    /* to-do 523 */
        if (!s_showdown)
            MEM8(UNLIMITED) |= 1u;
        lives_off();
        juggernaut_frame();
        {
            char name[32];
            if (juggernaut_slot() < 0)
                s_jug_name[0] = 0;
            else {
                recap_name(juggernaut_slot(), name, sizeof name);
                if (name[0])
                    memcpy(s_jug_name, name, sizeof s_jug_name);
            }
        }
    }
    if (s_showdown && !MEM8(ENDING))
        showdown_apply();
    if (!joiner() && net_rules_networked())
        host_tx();
    if (gm_attack() && attack_changed())
        net_xnet_rules_now();
    if (gm_jug() && juggernaut_changed())
        net_xnet_rules_now();           /* the joiners hear who it is at once, not up to 0.5 s later */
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
    if (joiner() && gm_infection() && infection_ended() && !s_show_at && !MEM8(ENDING))      /* no one winner */
        s_show_at = GetTickCount() ? GetTickCount() : 1u;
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
    if (hold_on() && gm_infection())
        infection_end_draw(s_show_winner);
    if (gm_no_teams())
        winner_note();                  /* (Infection's results are a side's win, as the game shows it) */
    (void)task;
    if (MEM8(ENDING) && !s_end_seen_at)
        s_end_seen_at = GetTickCount() ? GetTickCount() : 1u;
}
