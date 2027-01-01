/*
 * The story challenge options (to-do 508). See challenge.h.
 *
 * Hard (the user 2026-12-25: "Twice the chocolate"): an enemy's hit costs twice the chocolate. Every hit by a
 * character or its projectile goes through char_take_hit 0x002EDDD0, which asks 0x002F7D20 for the damage; a fall,
 * drowning and the gas reach 0x002F7D20 without it (seen in the game 2026-12-25: a beetle's hit logs both, a drop
 * only the damage). So the victim is marked while the hit code runs, and only a marked damage doubles. 0xFFFF and
 * the other "kills outright" values stay as they are.
 *
 * No Chocolate (the user: "Only the chocolate; a death still brings him back at full health"): the floating
 * chocolates are the game's only health pickup (0x002F4FF0 has one caller, the chocolate's update 0x000707F0).
 * They are level objects (0x150 bytes from [OBJS], [OBJ_COUNT] of them) with that update as their behaviour
 * (+0x88); hidden as the Boss Rush's Hard does it: the countdown +0xE0 never ends, +0x9F = 0x20, +0xC4 | 4. Done at
 * the level start and once a second (a chocolate made later). Off again: the countdown is ended, and the
 * game's own update brings them back.
 *
 * Everything here runs on the game thread; the settings are read live (settings_live).
 */
#include <windows.h>
#include <stdio.h>

#include "recomp_types.h"
#include "settings.h"
#include "debug_tools.h"
#include "boss_rush.h"
#include "challenge.h"

#define LEVEL        0x007FA1F8u    /* the level, 0x1D = the main menu's */
#define MULTI        0x007819D5u
#define CHARS        0x0084A5F8u    /* -> character 0, the story's player */
#define OBJS         0x008471B8u    /* -> the level's objects */
#define OBJ_COUNT    0x0076FD10u
#define OBJ_SIZE     0x150u
#define CHOC_FN      0x000707F0u    /* the chocolate's behaviour */
#define NEVER        0x7FFFFFFFu    /* its countdown: ~400 days of ticks */
#define NEVER_MIN    0x70000000u    /* still ours, however long it has counted */
#define KILLS        0x0CCCu        /* a damage from here on is a kill, not a number of pieces */

static const struct {
    const char *key, *name;
} s_opt[CHALLENGE_N] = {
    { "challenge_hard", "Hard" },
    { "challenge_no_chocolate", "No Chocolate" },
    { "challenge_one_life", "One Life" },   /* one_life.c */
};

/* One Life is held back (the user 2026-12-27: "Hold this one back from v1.2.0. I don't know if I want it in or not"; an idea
 * of theirs for it is in docs/ideas.md): no row in the menus, and a settings.ini that has it on from a test build does
 * nothing. The code stays; only the test switch RECOMP_CHALLENGE_ONE_LIFE=1 turns it on. */
#define ONE_LIFE_OUT 1

/* Hard and No Chocolate have their F2 rows with --debug only (the user 2026-12-28, until the "Modifiers" screen): without it a
 * settings.ini that has one on does nothing, or a player would have it on with no way to switch it off. */
static int held_back(int which)
{
    if (settings_env_override(s_opt[which].key))
        return 0;                       /* (a set RECOMP_ switch wins over settings.ini) */
    return which == CHALLENGE_ONE_LIFE ? ONE_LIFE_OUT : !settings_debug();
}

static uint32_t s_hit_victim;       /* the player, while an enemy's hit on him is worked out */

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

int challenge_on(int which)
{
    const char *v = held_back(which) ? NULL : settings_live(s_opt[which].key);

    return v && *v == '1' && !MEM8(MULTI) && MEM32(LEVEL) != 0x1Du && !conker_OnMainMenu()
        && !boss_rush_running();
}

/* The level's chocolate i, 0 = not one (or picked up for good: +0xC2). */
static uint32_t chocolate(int i)
{
    const uint32_t objs = MEM32(OBJS), o = objs + (uint32_t)i * OBJ_SIZE;

    return va_ok(objs) && MEM32(o + 0x88u) == CHOC_FN && MEM8(o + 0xC2u) != 1u ? o : 0u;
}

static int object_count(void)
{
    const int n = (int)MEM32(OBJ_COUNT);
    return n > 0 && n <= 4096 ? n : 0;
}

int chocolates_hide(int *seen)
{
    const int n = object_count();
    int hidden = 0, all = 0;

    for (int i = 0; i < n; i++) {
        const uint32_t o = chocolate(i);
        if (!o)
            continue;
        all++;
        if (MEM32(o + 0xE0u) >= NEVER_MIN && MEM32(o + 0xE0u) <= NEVER)
            continue;                   /* hidden already */
        MEM32(o + 0xE0u) = NEVER;
        MEM8(o + 0xC4u) |= 4u;
        MEM8(o + 0x9Fu) = 0x20;
        hidden++;
    }
    if (seen)
        *seen = all;
    return hidden;
}

int chocolates_show(void)
{
    const int n = object_count();
    int shown = 0;

    for (int i = 0; i < n; i++) {
        const uint32_t o = chocolate(i);
        if (o && MEM32(o + 0xE0u) >= NEVER_MIN && MEM32(o + 0xE0u) <= NEVER) {
            MEM32(o + 0xE0u) = 1;       /* its last tick: the game's update ends it */
            shown++;
        }
    }
    return shown;
}

static void no_chocolate(const char *when)
{
    int seen = 0;
    const int hidden = chocolates_hide(&seen);

    if (hidden)
        fprintf(stderr, "[CHALLENGE] No Chocolate: %d of %d hidden (level 0x%02X, %s)\n", hidden, seen,
                MEM32(LEVEL), when);
}

void challenge_level_started(void)
{
    if (challenge_on(CHALLENGE_NO_CHOCOLATE))
        no_chocolate("its start");
}

static void chocolate_frame(void)
{
    static ULONGLONG last;
    static int was;
    const ULONGLONG now = GetTickCount64();
    const int on = challenge_on(CHALLENGE_NO_CHOCOLATE);

    if (on && (!was || now - last >= 1000u)) {
        no_chocolate("in play");
        last = now;
    } else if (!on && was && !MEM8(MULTI) && MEM32(LEVEL) != 0x1Du && !boss_rush_running()) {
        const int n = chocolates_show();
        fprintf(stderr, "[CHALLENGE] No Chocolate off: %d back (level 0x%02X)\n", n, MEM32(LEVEL));
    }
    was = on;
}

void challenge_frame(void)
{
    static int was[CHALLENGE_N];

    for (int i = 0; i < CHALLENGE_N; i++) {
        const int on = challenge_on(i);
        if (on != was[i])
            fprintf(stderr, "[CHALLENGE] %s %s (level 0x%02X)\n", s_opt[i].name, on ? "on" : "off",
                    MEM32(LEVEL));
        was[i] = on;
    }
    chocolate_frame();
}

uint32_t challenge_hit_begin(uint32_t victim, uint32_t attacker)
{
    const uint32_t before = s_hit_victim;

    /* His own explosion is no enemy's hit. */
    s_hit_victim = va_ok(victim) && victim == MEM32(CHARS) && va_ok(attacker) && attacker != victim
                   && challenge_on(CHALLENGE_HARD) ? victim : 0u;
    return before;
}

void challenge_hit_end(uint32_t before)
{
    s_hit_victim = before;
}

uint32_t challenge_damage(uint32_t victim, uint32_t damage)
{
    if (!s_hit_victim || victim != s_hit_victim || !damage || damage >= KILLS)
        return damage;
    fprintf(stderr, "[CHALLENGE] Hard: an enemy's hit of %u made %u\n", damage, damage * 2u);
    return damage * 2u;
}
