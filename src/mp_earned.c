/* Earning the Multiplayer unlocks by play (to-do 407).
 *
 * The user (2026-12-08): "If we could add a way for kill to be tracked/stored to a profile so they can be unlocked
 * legitimately that would be nice too."; "Try to figure out earning them by play". What the original asked for
 * (0x00352320, conker-notes 2026-12-08 "the Multiplayer unlocks' rules"): Potty Mouth (+0x1439) = a save slot with the
 * story finished (+0x4D bit 0x40), the profile's +0x1434 above 6, or Xbox Live's "MOD#UnlockSwearing"; Flame Fire
 * (+0x143B) = Live's "MOD#YellowBullets" and Purple Streak (+0x143D) = Live's "MOD#PurpleBullets" only: values Rare's
 * Live service kept for a player (1,500 and 3,000 online kills, giacomozama's research for to-do 64). Without Live
 * those two could never be earned. Now each profile counts its kills of other players in System Link / online games
 * (saves\<folder>\mp_earned.ini) and 0x00352320's wrapper marks Flame Fire earned at 1,500 and Purple Streak at
 * 3,000; Potty Mouth stays the game's own (the story).
 *
 * A kill counts when this copy takes the dead player's machine's InformKiller (62) for its own local player, after
 * to-do 389's checks: the dead player is a real player of another machine (not a bot of the host's, not this
 * machine's split-screen partner), the event one the game counts as a kill (0, 1, 7, 12-14, 19, 20: mp_score_event's
 * kills +1). Claude's choices (easy to change here): bots never count (a host's own bots would be a free farm); the
 * count is the PC's file, which a player can edit: the server half (the count on the server browser's server) is in
 * docs/ideas.md. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "mp_earned.h"
#include "mp_profiles.h"
#include "aim_assist.h"
#include "net_rules.h"

#define OWN_UID   0x0086E9A0u           /* u16: this copy's machine uid */
#define PROFILES  0x00862CD0u           /* the two local players' profiles */
#define FAKE_BASE 0x7F00u               /* the host's bots' network ids (net_bots.c) */

static volatile LONG s_changed;

static int kill_event(uint32_t ev)
{
    return ev == 0u || ev == 1u || ev == 7u || (ev >= 12u && ev <= 14u) || ev == 19u || ev == 20u;
}

void mp_earned_informkiller(uint16_t km, int kj, uint16_t dm, int dj, uint32_t ev)
{
    const char *folder;
    char err[200];
    long n;
    (void)dj;
    if (km != MEM16(OWN_UID) || kj < 0 || kj > 1 || dm == km || (dm & 0xFFF0u) == FAKE_BASE || !kill_event(ev)
        || !net_rules_networked())
        return;
    folder = aim_assist_profile_folder(kj);
    if (!folder || !folder[0]) {
        fprintf(stderr, "[EARNED] local player %d's kill: no profile to count it in\n", kj);
        return;
    }
    n = mp_profiles_kills_read(folder) + 1;
    if (mp_profiles_kills_write(folder, n, err, (int)sizeof err)) {
        fprintf(stderr, "[EARNED] %s\n", err);
        return;
    }
    if (n == MP_KILLS_FLAME || n == MP_KILLS_PURPLE) {
        fprintf(stderr, "[EARNED] profile %s: %ld online kills: %s earned (to-do 407)\n", folder, n,
                n == MP_KILLS_FLAME ? "Flame Fire" : "Purple Streak");
        InterlockedExchange(&s_changed, 1);
    } else if (n % 100 == 0 || n <= 3) {
        fprintf(stderr, "[EARNED] profile %s: %ld online kills (Flame Fire at %d, Purple Streak at %d)\n", folder, n,
                MP_KILLS_FLAME, MP_KILLS_PURPLE);
    }
}

void mp_earned_apply(uint32_t prof)
{
    int p;
    for (p = 0; p < 2; p++) {
        const char *folder;
        long n;
        if (MEM32(PROFILES + 4u * (uint32_t)p) != prof)
            continue;
        folder = aim_assist_profile_folder(p);
        if (!folder || !folder[0])
            return;
        n = mp_profiles_kills_read(folder);
        if (n >= MP_KILLS_FLAME)
            MEM8(prof + 0x143Bu) = 1;
        if (n >= MP_KILLS_PURPLE)
            MEM8(prof + 0x143Du) = 1;
        return;
    }
}

int mp_earned_take_changed(void)
{
    return InterlockedExchange(&s_changed, 0) != 0;
}
