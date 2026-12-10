/* The Vault suit as an outfit (W-1 of the Weapon Selector's round 2; the user 2026-12-07:
 * "add the suit itself to the main outfits you can pick from. When selected it should act as
 * it does in game, save for the main menu where you can only walk"; docs/outfits.md "The
 * Vault suit"). Was a slot on the Weapon Selector's wheel until then (weapon_select.c).
 *
 * Not a look drawn over his model like the other outfits (outfit.c): in the Heist's last
 * fight Conker is the character EnvironmentSuit (type 0x82, Conker inside; his spawn record
 * keeps the level's type) and the controller's "suit on" byte +0x23 is 1, which makes B the
 * suit's punches (kind 0x77; the suit's B case 0x27 sets +0xA0 = 0x27, +0x23 = 1, char +0x3A9
 * = 6; conker-notes 2026-12-07). Done as the Vampire Rat cheat's swap (recomp_manual.c
 * batmode_frame): the player's record gets type 0x82 and movement kind 1 (the fight's), the
 * game's respawn 0x002CC720 rebuilds him in place (health kept); +0x23 = 1 on the new
 * controller. Back: the record's own type and kind, the same respawn. A load or a death
 * rebuilds the record with the level's type: in again once safe, while the pick is the suit.
 *
 * The user's answers (2026-12-07): "The suit acts as the suit. Context Pads don't work while
 * the suit is on. Disable the context pad light bulb from showing up while the suit is on as
 * well." (recomp_manual.c's sub_002CAE00 wrapper asks outfit_suit_worn); "Equipping the suit
 * overrides the ability to use the weapon wheel until the suit is unequipped." (weapon_select.c
 * asks outfit_get); the Pub Crawl walk: walking only (outfit_suit_walk_only, the pad's final
 * hook). Unlocked with the crown, after beating the game (outfit.c).
 *
 * Never in The Vault (level 0x40): the game's own suit is fought there, and it is never taken
 * off by us. Anywhere else a player in the suit is in ours. */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <windows.h>    /* native Linux: src/compat/posix's */
#endif
#include <stdio.h>
#include <stdlib.h>

#include "recomp_types.h"
#include "warp.h"
#include "debug_tools.h"
#include "outfit.h"
#include "weapon_select.h"      /* weapon_select_put_away: the game's put-away + the knives' / pee's clean-up */

extern void sub_002CC720(void);     /* respawn (char, keep place, no fade, 0, 1, 0), cdecl */
extern int conker_asset_status(const char *path);           /* recomp_manual.c: -1 = no record */
extern int caff_assets_has(const char *rel);                /* caff_redirect.c */

#define PLAYER      0x0084A5F8u     /* the character array; the first is Conker */
#define LEVEL       0x007FA1F8u
#define MULTI       0x007819D5u     /* a multiplayer match */
#define RECORDS     0x0084A1ACu     /* the character records, 0x54 each; the player's = char +0x60 */
#define CHAR_CTL    0x568u          /* his controller */
#define CHAR_TYPE   0x68u
#define CHAR_ENERGY 0x3AEu
#define CHAR_WATER  0x1B5u
#define CHAR_HEIGHT 0xDCu           /* above the floor (0 = on it) */
#define CTL_SUIT    0x23u           /* the Vault suit on: B is the suit's */
#define CTL_OUT     0xA0u           /* the weapon out (a kind), 0 = none */
#define CTL_STATE   0x1F8u          /* 0 none, 2 out (others: taking out / away) */
#define SUIT_TYPE   0x82u
#define SUIT_KIND   1u
#define LEVEL_VAULT 0x40u           /* The Vault: the game's own suit */
#define LEVEL_MENU  0x1Du           /* the main menu (the Pub Crawl walk) */

/* What halts the game when missing outside EndArena (the carved cache's "weapon" feature,
 * caff_cache.c: always carved, with the suit's moves). */
static const char *const s_kit[] = {
    "xmldata\\mpControl\\singleplayer\\environmentsuit\\default.xmldata.bin",
    "xmldata\\mpCamera\\singleplayer\\environmentsuit\\default.xmldata.bin",
    "bfdmodel\\characters\\EnvironmentSuit\\default.rbm",
};

static struct {
    uint32_t type, kind;            /* the record's own, to put back (from the last swap in) */
    int have;                       /* type / kind are set */
    uint32_t said_lvl;              /* the level whose missing kit was logged (+ 1) */
} s;

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

int outfit_suit_worn(uint32_t c)
{
    return va_ok(c) && c == MEM32(PLAYER) && !MEM8(MULTI) && MEM32(LEVEL) != LEVEL_VAULT
        && MEM32(c + CHAR_TYPE) == SUIT_TYPE;
}

int outfit_suit_walk_only(void)
{
    return conker_PubWalkMode() && outfit_suit_worn(MEM32(PLAYER));
}

static uint32_t player_record(uint32_t c)
{
    const uint32_t recs = MEM32(RECORDS);
    return va_ok(recs) ? recs + (uint32_t)MEM16(c + 0x60u) * 0x54u : 0;
}

static void respawn(uint32_t c)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;
    const uint32_t args[6] = { c, 1u, 1u, 0u, 1u, 0u };     /* keep place, no fade (the bat's) */

    for (int i = 5; i >= 0; i--) {
        g_esp -= 4;
        MEM32(g_esp) = args[i];
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_002CC720();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
}

/* Into the suit (in = 1) or out; health kept as the bat's swap keeps it. 1 = done. */
static int swap(uint32_t c, int in)
{
    const uint32_t rec = player_record(c), lvl = MEM32(LEVEL);
    const uint16_t energy = MEM16(c + CHAR_ENERGY);
    uint32_t ctl;

    if (!rec || MEM32(rec + 0x10u) != MEM32(c + CHAR_TYPE))
        return 0;                       /* the record isn't his any more */
    if (in) {
        s.type = MEM32(rec + 0x10u);
        s.kind = MEM32(rec + 0x0Cu);
        s.have = 1;
        MEM32(rec + 0x10u) = SUIT_TYPE;
        MEM32(rec + 0x0Cu) = SUIT_KIND;
    } else {
        if (!s.have) {
            fprintf(stderr, "[OUTFIT] level %02X: in the Vault suit with no type to go back to\n", lvl);
            return 0;
        }
        MEM32(rec + 0x10u) = s.type;
        MEM32(rec + 0x0Cu) = s.kind;
    }
    respawn(c);
    if (energy && energy < MEM16(c + CHAR_ENERGY))
        MEM16(c + CHAR_ENERGY) = energy;
    if (in && MEM32(c + CHAR_TYPE) == SUIT_TYPE && va_ok(ctl = MEM32(c + CHAR_CTL)))
        MEM8(ctl + CTL_SUIT) = 1;       /* B = the suit's punches */
    fprintf(stderr, "[OUTFIT] level %02X: %s the Vault suit (type %X, record %X)%s\n", lvl,
            in ? "into" : "out of", MEM32(c + CHAR_TYPE), MEM32(rec + 0x10u),
            conker_PubWalkMode() ? " on the Pub Crawl walk" : "");
    return 1;
}

/* Safe to swap: alive, on the ground, out of water and vehicles, nothing in his hands (the bat's rule). */
static int safe(uint32_t c, uint32_t ctl)
{
    return MEM16(c + CHAR_ENERGY) && !MEM32(ctl + 0x204u) && !MEM8(c + 0x250u) && !conker_Noclip()
           && MEM32(c + 0x64u) == 1u && !MEM8(c + CHAR_WATER) && MEMF(c + CHAR_HEIGHT) == 0.0f
           && !conker_SceneBusy();
}

static int scenes_in_suit(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_SUIT_SCENES");
        on = e && e[0] == '1';
    }
    return on;
}

static int kit_ready(void)
{
    char path[200];

    for (size_t i = 0; i < sizeof s_kit / sizeof s_kit[0]; i++) {
        snprintf(path, sizeof path, "aid\\%s", s_kit[i]);
        if (conker_asset_status(path) == -1 && !caff_assets_has(s_kit[i])) {
            if (s.said_lvl != MEM32(LEVEL) + 1u) {
                s.said_lvl = MEM32(LEVEL) + 1u;
                fprintf(stderr, "[OUTFIT] no Vault suit in level %02X: neither its packages nor the carved "
                        "cache have %s\n", MEM32(LEVEL), path);
            }
            return 0;
        }
    }
    return 1;
}

void outfit_suit_frame(void)
{
    const uint32_t lvl = MEM32(LEVEL), c = MEM32(PLAYER);
    const int want = outfit_get() == OUTFIT_SUIT;
    uint32_t ctl, type;

    if (MEM8(MULTI) || lvl == LEVEL_VAULT || lvl == 0x46u || conker_LevelLoading()
        || (lvl == LEVEL_MENU && !conker_PubWalkMode())
        || !va_ok(c) || !MEM32(c + 0x64u) || !va_ok(ctl = MEM32(c + CHAR_CTL)))
        return;
    type = MEM32(c + CHAR_TYPE);
    if (type == SUIT_TYPE) {
        /* Out when the pick changes and it is safe; a scene takes him out wherever he is (as the
         * Vampire Rat's bat: Conker for cutscenes, the suit again after), unless
         * RECOMP_SUIT_SCENES=1 keeps him in it (research). */
        if (!want || (conker_SceneBusy() && !scenes_in_suit())) {
            if (safe(c, ctl) || conker_SceneBusy())
                swap(c, 0);
            return;
        }
        if (!MEM8(ctl + CTL_SUIT))
            MEM8(ctl + CTL_SUIT) = 1;   /* a controller made again keeps B the suit's */
        return;
    }
    if (!want || outfit_story_conker() != c || conker_SceneBusy() || !safe(c, ctl))
        return;                         /* not plain Conker in one of his looks (the bat, a vehicle) */
    if (MEM32(ctl + CTL_OUT) || MEM32(ctl + CTL_STATE)) {
        /* A weapon in his hands: the game's own put-away first, the suit once it is away. */
        if (MEM32(ctl + CTL_STATE) == 2u) {
            const uint32_t was = MEM32(ctl + CTL_OUT);
            weapon_select_put_away(c);  /* + the knives' / pee's own clean-up */
            fprintf(stderr, "[OUTFIT] level %02X: %02X put away for the Vault suit (out %02X, state %u)\n",
                    lvl, was, MEM32(ctl + CTL_OUT), MEM32(ctl + CTL_STATE));
        }
        return;
    }
    if (!kit_ready())
        return;
    swap(c, 1);
}
