/* The objectives Hold Tab's scoreboard shows (to-do 544; mp_objectives.h). The user (2026-12-28): "I want it to say the game
 * mode at the top, and the players objective/goal at the bottom." The lines are the ones the user passed on 2026-12-31
 * (docs/SPEC.md 10.8), after the maps' own mission briefs. This file is the one place they stand: change a line here, then
 * its de, fr, es, it, ja in lang\*.txt (check_lang.py --update): the names as the game's own texts have them in each
 * language (the SHC are OKE, HCE, AMA, QSG and the squirrel army), Japanese only in letters the game's font has. A line
 * too long for the bar scrolls; at most 120 letters. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"
#include "game_modes.h"
#include "juggernaut.h"
#include "mp_objectives.h"
#include "ui_text.h"

#define MAP_INDEX    0x0077627Cu        /* u8: the map, in the map list's order */
#define DEATHMATCH   0x00862C66u        /* u8: the running match has no map goals (mp_match_start 0x0025B170: the Team Deathmatch
                                         * setting, or in solo Dumbots Mission Aware off: that one leaves the setting's byte 0) */
#define LOCAL_IDX    0x00862CCBu        /* s8: the first local player's slot */
#define SIDES        0x007761A0u        /* u32 per slot: 0 SHC, 1 Tediz */

/* A map with its own rules (Gamemode "Map"): what the SHC do, what the Tediz do. */
static const struct { const char *shc, *tediz; } s_maps[8] = {
    /* Beach Dead */
    { N_("Destroy the three blockades and stop Professor Von Kriplespac before time runs out"),
      N_("Defend the three blockades until time runs out") },
    /* Fortress Deux */
    { N_("Steal the enemy's flag and bring it to your pickup point"),
      N_("Steal the enemy's flag and bring it to your pickup point") },
    /* Castle Von Tedistein */
    { N_("Capture all four power lines, then sacrifice a soldier in the Machine to overload it"),
      N_("Capture all four power lines, then sacrifice a soldier in the SHC's device to overload it") },
    /* A Bridge Too Narrow */
    { N_("Steal the enemy's map fragment and bring it to your uplink device"),
      N_("Steal the enemy's map fragment and bring it to your uplink device") },
    /* Three Towers */
    { N_("Capture all three towers to drop the enemy's shield, then destroy the Tediz' excavation"),
      N_("Capture all three towers to drop the enemy's shield, then destroy the SHC's Spawner") },
    /* Doon */
    { N_("Destroy or hack the gates, then destroy the Panther King's heart before time runs out"),
      N_("Defend the gates and the Panther King's tomb until time runs out") },
    /* T.M.S. Spamono */
    { N_("Carry the Energy Sphere into the enemy's base"),
      N_("Carry the Energy Sphere into the enemy's base") },
    /* The Ditch */
    { N_("Place your flag in all four towers"),
      N_("Place your flag in all four towers") },
};

/* A line with the match's own limit in it; without one (Off) the other line. */
static const char *with_limit(const char *line, const char *without, int limit)
{
    static char s[256];
    if (limit <= 0)
        return gm_tr(without);
    snprintf(s, sizeof s, gm_tr(line), limit);
    return s;
}

const char *mp_objective(void)
{
    const int me = (int8_t)MEM8(LOCAL_IDX);
    const int tediz = me >= 0 && me < 16 && (MEM32(SIDES + 4u * (uint32_t)me) & 1u);
    const uint32_t map = MEM8(MAP_INDEX);
    switch (gm_now()) {
    case GM_FFA:
        return with_limit(N_("Be the first to get %d kills"), N_("Get the most kills before time runs out"), gm_win_limit());
    case GM_GG:
        return gm_tr(N_("Get a kill with every weapon to win"));
    case GM_INF:                        /* the infected are the Tediz */
        return gm_tr(tediz ? N_("Infect every survivor before time runs out") : N_("Survive until time runs out"));
    case GM_JUG:
        return juggernaut_slot() == me
            ? with_limit(N_("You are the Juggernaut: kill the Weaklings, first to %d points wins"),
                         N_("You are the Juggernaut: kill the Weaklings, most points wins"), gm_win_limit())
            : with_limit(N_("Kill the Juggernaut to take their place, first to %d points wins"),
                         N_("Kill the Juggernaut to take their place, most points wins"), gm_win_limit());
    default:
        break;
    }
    if (MEM8(DEATHMATCH))
        return with_limit(N_("Be the first team to get %d kills"), N_("Get more kills than the enemy team before time runs out"), gm_win_limit());
    return map < 8u ? gm_tr(tediz ? s_maps[map].tediz : s_maps[map].shc) : "";
}
