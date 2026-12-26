/**
 * The Weapon Selector cheat (to-do 192; design and status: docs/weapon-selector.md).
 *
 * How the game gives Conker a weapon (Ghidra, conker-notes 2026-12-07):
 *   - B's weapon is chosen every frame by player_b_kind_update 0x002F48A0: a
 *     context pad's kind (ctl +0x97 & 0x7F) first, else the level's weapon
 *     ctl +0xAC (the "B kind"), else the bat (or the pan in its levels).
 *   - 0x0031AA60 (eax = kind, esi = character) is the game's own "give and draw
 *     this weapon now" (cutscenes' "now the bat", level scripts' op 0x003622DF):
 *     weapon_draw_camera 0x0031A7A0 looks the kind up in 0x0074A0B0 (rows
 *     {kind, class, camera xml}), drops the held class when it differs
 *     (0x0031A730) and sets the new one (0x002B4CE0: its weapons from
 *     mpclass\<class> in General\Boot, always loaded, and its control xml
 *     mpControl\<class>, which halts the game when missing), loads the camera
 *     xml; then, when the class's slots hold the kind, it writes ctl +0xAC =
 *     +0xA0 = kind, +0x1F8 = 2 (out), attaches the model and sets the aim
 *     camera.
 *
 * So a pick is: the kit's files present (the level's packages or the carved
 * cache, feature "weapon" in caff_cache.c), then 0x0031AA60 at a safe frame
 * (the wheel: drawn at once), and ctl +0xAC kept on the pick while no weapon is
 * out (B then takes it out and puts it away as the level's own). A context pad
 * still wins over it (the game reads +0x97 first). No pick (WSEL_GAME) or the
 * cheat off puts the level's own +0xAC back. The controller is made again at
 * each load and reload: the level's own is read there, the pick written over it.
 *
 * Switches: RECOMP_WEAPON_PICK=<word> (the pick at start; wins over settings.ini's
 * cheat_weapon), RECOMP_WEAPON_LOG=1 ([WEAPON] lines; also `log weapon on`).
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "cheats.h"
#include "controls.h"
#include "settings.h"
#include "ui_text.h"
#include "warp.h"
#include "debug_tools.h"
#include "dev_logs.h"
#include "weapon_select.h"
#include "addons.h"
#include "outfit.h"

extern void sub_0031AA60(void);     /* give and draw a weapon: eax = kind, esi = character */
extern void sub_0031AB10(void);     /* put the weapon away: eax = character */
extern void sub_001CEAB0(void);     /* a camera's sights off the screen: eax = the camera, esi = 0x21 */
extern void sub_0031A730(void);     /* weapon_class_drop: eax = character */
extern int conker_asset_status(const char *path);           /* recomp_manual.c: -1 = no record */
extern int caff_assets_has(const char *rel);                /* caff_redirect.c */

#define PLAYER      0x0084A5F8u     /* the character array; the first is Conker */
#define LEVEL       0x007FA1F8u
#define MULTI       0x007819D5u     /* a multiplayer match */
#define CHAR_CTL    0x568u          /* his controller ("aim" in the notes) */
#define CTL_OUT     0xA0u           /* the weapon out (a kind), 0 = none */
#define CTL_CONTEXT 0x97u           /* a context pad's kind, bit 0x80 = taken out */
#define CTL_LEVEL   0xACu           /* the level's weapon (B's kind when no pad) */
#define CTL_STATE   0x1F8u          /* 0 none, 2 out (others: taking out / away) */
#define CTL_SUIT    0x23u           /* the Vault suit on: B is the suit's */
#define CHAR_TYPE   0x68u
#define CHAR_ENERGY 0x3AEu
#define CHAR_WATER  0x1B5u
#define CHAR_HEIGHT 0xDCu           /* above the floor (0 = on it) */
#define TYPE_BAT    0x9Au           /* ConkerBat (the Vampire Rat cheat) */

typedef struct {
    const char *name;               /* the menu's (N_) */
    const char *word;               /* the console's */
    uint32_t kind;                  /* the B kind (0x0074A0B0's first column) */
    const char *must[8];            /* below aid\: what halts the game when missing */
} Weapon;

/* The console's and settings' word list (cheat_weapon's choices, settings.c, keep in step). */

static const Weapon s_weapons[WSEL_COUNT] = {
    { N_("Frying Pan"), "pan", 0x76u, {
        "xmldata\\mpControl\\singleplayer\\fryingPan\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\fryingPan\\default.xmldata.bin",
        "bfdmodel\\attach\\FryingPanBound\\default.rbm" } },
    { N_("Baseball Bat"), "bat", 0x75u, {
        "xmldata\\mpControl\\singleplayer\\baseballbat\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\baseballbat\\default.xmldata.bin" } },
    { N_("Slingshot"), "slingshot", 0x02u, {
        "xmldata\\mpControl\\singleplayer\\catapult\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\cataplult\\default.xmldata.bin",
        "bfdmodel\\attach\\SPcatapult\\default.rbm" } },
    { N_("Flaming Slingshot"), "flaming", 0x13u, {      /* the slingshot's camera file */
        "xmldata\\mpControl\\singleplayer\\flamingCatapult\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\cataplult\\default.xmldata.bin",
        "bfdmodel\\attach\\catapult\\default.rbm" } },
    { N_("Throwing Knives"), "knives", 0x0Au, {
        "xmldata\\mpControl\\singleplayer\\knives\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\knives\\default.xmldata.bin",
        "bfdmodel\\attach\\knivesleft\\default.rbm",
        "bfdmodel\\attach\\kniferight\\default.rbm",
        "bfdmodel\\effects\\effects_models_knife_throw\\default.rbm" } },
    { N_("Toilet Paper"), "toilet", 0x34u, {
        "xmldata\\mpControl\\singleplayer\\bogroll\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\bogroll\\default.xmldata.bin",
        "bfdmodel\\attach\\bogroll\\default.rbm" } },
    { N_("Shotgun"), "shotgun", 0x37u, {
        "xmldata\\mpControl\\singleplayer\\shotgun\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\shotgun\\default.xmldata.bin",
        "bfdmodel\\attach\\Blunderbuss\\default.rbm" } },
    { N_("SMG"), "smg", 0x09u, {
        "xmldata\\mpControl\\singleplayer\\uzi\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\uzi\\default.xmldata.bin",
        "bfdmodel\\attach\\SPUzi\\default.rbm" } },
    { N_("Crossbow"), "crossbow", 0x3Bu, {
        "xmldata\\mpControl\\singleplayer\\VanHelsingCrossbow\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\VanHelsingCrossbow\\default.xmldata.bin",
        "bfdmodel\\attach\\VanHelsingCrossbow\\default.rbm" } },
    { N_("Bazooka"), "bazooka", 0x16u, {
        "xmldata\\mpControl\\singleplayer\\walkingBazooka\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\walkingBazooka\\default.xmldata.bin",
        "bfdmodel\\attach\\MPBazookaWWII\\default.rbm" } },  /* what he holds (the multiplayer one) */
    { N_("Pee"), "pee", 0x03u, {                         /* the "pee" feature's files (the Pub Menu's) */
        "xmldata\\mpControl\\singleplayer\\piss\\default.xmldata.bin",
        "xmldata\\mpCamera\\singleplayer\\piss\\default.xmldata.bin" } },
    /* No weapon (W-2, user 2026-12-07): B does nothing but a context pad's own. The field's
     * state between the hangover cure and the frying pan (warp "Training - Jumping"). */
    { N_("Open Hand"), "open", 0x00u, { NULL } },
};

static volatile LONG s_pick = WSEL_GAME;
static volatile LONG s_draw;            /* a draw asked for, not done yet */
static volatile LONG s_draw_at;         /* when (GetTickCount): it lapses after DRAW_WAIT_MS */
static volatile LONG s_dirty;           /* settings.ini's cheat_weapon is behind (weapon_select_poll) */
static volatile LONG s_loaded;
/* A draw not done within this (swimming, a scene, in the air) lapses: the pick
 * stays, B takes it out later. */
#define DRAW_WAIT_MS 1500u

/* A pick with a weapon out swaps it (W-4: out stays out, aimed stays aimed; put
 * away stays away). The game's give-and-draw on top of a weapon that is out
 * left the aim camera half way: still in its aiming mode (camera +0xC0 =
 * 0x100) with its aim state +0x5D0 cleared by the old camera file's release,
 * so the camera never aimed again (its weapon +0x2AC stayed the old one: the
 * slingshot's fixed view, the stick turning Conker; W-6) and the old sight
 * stayed (W-5). So a swap is the game's own two steps: the old one put away
 * at once (weapon_put_away; the camera leaves the aim that frame), every sight
 * taken down, and the new one drawn once the camera is out of the aim (the
 * camera's 0.4 s wait before the next aim cleared), which aims it afresh with
 * its own camera file and sight. Game thread only. */
static struct {
    uint32_t kind;                      /* the weapon to draw next, 0 = no swap under way */
    DWORD at;
} s_swap;
static volatile LONG s_swapping;        /* modern_poll: no B while it lasts */
#define SWAP_WAIT_MS 600u               /* the camera out of the aim by then, or it draws anyway */
#define CAM_MODE     0xC0u              /* the camera's mode: 0x100 = aiming over the shoulder */
#define CAM_AIM_MODE 0x100u
#define CAMC_HOLD    0x8F0u             /* its controller's wait before the next aim (s) */

/* The wheel: open while D-pad left (1) or the keys (2) are held, the weapon
 * pointed at, when it opened (its fade), the keyboard's mouse pointing. */
static volatile LONG s_wheel_ok;        /* the game thread: it may open now */
static volatile LONG s_wheel_by;
static volatile LONG s_wheel_hot = -1;
static volatile LONG s_wheel_t0;
static float s_mx, s_my;
#define WHEEL_STICK   0.5f              /* the stick past half way points */
#define WHEEL_MOUSE   40.0f             /* mouse counts from the middle before it points */
#define WHEEL_MOUSE_R 160.0f            /* ... and the most it keeps (turning back is quick) */
#define WHEEL_FADE_MS 120.0f

static struct {
    uint32_t ctl;                       /* the controller last seen (a new one = a load / reload) */
    uint32_t own;                       /* the level's own +0xAC there */
    uint32_t wrote;                     /* WROTE | the kind we last wrote into +0xAC, 0 = the game's */
    int said_kit;                       /* weapon + 1 whose missing kit was logged in said_lvl */
    uint32_t said_lvl;
} s;
#define WROTE 0x100u                    /* so Open Hand's kind 0 counts as written too */

/* A fix's switch: on unless the variable is "0" (A/B against the game as found). */
static int env_on(const char *name)
{
    const char *e = getenv(name);
    return !(e && *e == '0');
}

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static int log_on(void)
{
    return dev_log(DLOG_WEAPON);
}

/* The cheat on, and not overruled: the Vault suit outfit (W-1, the user 2026-12-07: "Equipping
 * the suit overrides the ability to use the weapon wheel until the suit is unequipped.") leaves
 * no wheel and no pick in his hands; the pick is kept for later. */
static int cheat_on(void)
{
    return (cheats_active() & CHEAT_BIT(CHEAT_WEAPON)) && outfit_get() != OUTFIT_SUIT;
}

const char *weapon_select_name(int w)
{
    return w >= 0 && w < WSEL_COUNT ? s_weapons[w].name : NULL;
}

const char *weapon_select_word(int w)
{
    return w >= 0 && w < WSEL_COUNT ? s_weapons[w].word : NULL;
}

int weapon_select_parse(const char *word)
{
    if (!word || !word[0])
        return -2;
    if (!_stricmp(word, "off") || !_stricmp(word, "game") || !_stricmp(word, "none"))
        return WSEL_GAME;
    for (int w = 0; w < WSEL_COUNT; w++)
        if (!_stricmp(word, s_weapons[w].word) || !_stricmp(word, s_weapons[w].name))
            return w;
    {
        static const struct { const char *word; int w; } alias[] = {
            { "uzi", WSEL_SMG }, { "fryingpan", WSEL_PAN }, { "bogroll", WSEL_TOILET },
            { "toiletpaper", WSEL_TOILET }, { "flamingslingshot", WSEL_FLAMING },
            { "piss", WSEL_PEE }, { "openhand", WSEL_OPEN },
            { "hand", WSEL_OPEN }, { "unarmed", WSEL_OPEN },
        };
        for (size_t i = 0; i < sizeof alias / sizeof alias[0]; i++)
            if (!_stricmp(word, alias[i].word))
                return alias[i].w;
    }
    return -2;
}

/* settings.ini's cheat_weapon (the word), RECOMP_WEAPON_PICK winning; once. Not RECOMP_WEAPON:
 * that is Unload Reloaded's weapon setting (settings.c exports it), whose "pan" made the pick. */
static void load(void)
{
    const char *e;
    int w;

    if (InterlockedCompareExchange(&s_loaded, 1, 0))
        return;
    e = getenv("RECOMP_WEAPON_PICK");
    w = weapon_select_parse(e && e[0] ? e : settings_get("cheat_weapon"));
    InterlockedExchange(&s_pick, w == -2 ? WSEL_GAME : w);
}

void weapon_select_pick(int w, int draw)
{
    if (w < WSEL_GAME || w >= WSEL_COUNT)
        return;
    load();
    InterlockedExchange(&s_pick, w);
    InterlockedExchange(&s_draw_at, draw ? (LONG)GetTickCount() : 0);
    InterlockedExchange(&s_draw, draw ? 1 : 0);
    InterlockedExchange(&s_dirty, 1);
    fprintf(stderr, "[WEAPON] pick: %s%s\n", w == WSEL_GAME ? "the level's own" : s_weapons[w].word,
            draw ? " (drawn at the next safe frame)" : "");
}

void weapon_select_poll(void)
{
    const int w = (int)s_pick;

    if (InterlockedExchange(&s_dirty, 0))
        settings_set("cheat_weapon", w >= 0 && w < WSEL_COUNT ? s_weapons[w].word : "game");
}

int weapon_select_get(void)
{
    load();
    return (int)s_pick;
}

int weapon_select_ready(int w)
{
    char path[200];

    if (w < 0 || w >= WSEL_COUNT)
        return 0;
    for (int i = 0; i < 8 && s_weapons[w].must[i]; i++) {
        snprintf(path, sizeof path, "aid\\%s", s_weapons[w].must[i]);
        if (conker_asset_status(path) == -1 && !caff_assets_has(s_weapons[w].must[i]))
            return 0;
    }
    return 1;
}

/* The first kit file missing, logged once per weapon and level. */
static void say_missing(int w, uint32_t lvl)
{
    char path[200];

    if (s.said_kit == w + 1 && s.said_lvl == lvl)
        return;
    s.said_kit = w + 1;
    s.said_lvl = lvl;
    for (int i = 0; i < 8 && s_weapons[w].must[i]; i++) {
        snprintf(path, sizeof path, "aid\\%s", s_weapons[w].must[i]);
        if (conker_asset_status(path) == -1 && !caff_assets_has(s_weapons[w].must[i])) {
            fprintf(stderr, "[WEAPON] no %s in level %02X: neither its packages nor the carved cache "
                    "have %s\n", s_weapons[w].word, lvl, path);
            return;
        }
    }
}

/* A call into the game with eax and esi set; registers put back after. */
static void game_call(void (*fn)(void), uint32_t eax, uint32_t esi)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;

    g_eax = eax;
    g_esi = esi;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address (the callee's ret pops it) */
    fn();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
}

/* The game's put-away at once (0x0031AB10: state, out and the aim cleared, any class but the
 * bat's dropped) skips what a weapon's own update does while it is being put away (state 3), so
 * that is done here too (the user's two reports, 2026-12-07, both after a swap while aiming):
 *   - the knives (0x0032BEC0) add the knife in his hand (attachment type 0x10B) at state 1 and
 *     take it off at state 3 (0x002B38F0: eax = character, the type on the stack): the knife
 *     stayed in his hand after knives -> toilet paper;
 *   - the pee (0x0032C160) keeps "peeing" ctl +0xD = 1 (and char +0x17D = 255) while out; its
 *     put-away clears +0xA0, +0xD and +0x17D. With +0xD left at 1 the game held him still
 *     unless another weapon was out (pee -> flaming slingshot, then away: no walking).
 * The toilet paper's and the slingshots' updates keep nothing else (their stand-still counters
 * +0x180 / +0x181 are set again each frame while out). Used by the swap, Scene 11's give (W-13)
 * and the Vault suit outfit's put-away. */
#define KIND_KNIVES     0x0Au
#define KIND_PEE        0x03u
#define ATT_KNIFE_HAND  0x10Bu
extern void sub_002B38F0(void);     /* remove a character's attachments of a type */

static void attach_remove_type(uint32_t c, uint32_t type)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;

    g_eax = c;
    g_esp -= 4;
    MEM32(g_esp) = type;                /* cdecl: popped with the registers below */
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address (the callee's ret pops it) */
    sub_002B38F0();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
}

/* W-19 (the user 2026-12-08: "Switching weapons while aiming the shotgun with the laser on keeps
 * the laser active. It can be fixed by switching back to the laser and aiming/holstering again."):
 * the shotgun's class update 0x0032C640 ends its laser (the beam's draw-layer objects, types 0x24
 * 0x61 0x71 0x8E, list 0x006B710C) with message 0x1A through 0x000DAA60 (cdecl: the type list, 4,
 * a {character, his id byte +0x10B} block, 0x1A) on the frame it finds itself still the weapon out
 * (ctl +0xA0) with its state at 0, which a put-away in steps passes through. The put-away at once
 * clears both together, so the update takes its not-out path (0x00319BC0) and the laser stayed.
 * Sent here for the shotgun and the crossbow (the same laser). */
#define KIND_SHOTGUN    0x37u
#define KIND_CROSSBOW   0x3Bu
#define KIND_TOILET     0x34u           /* the bog roll */
extern void sub_000DAA60(void);     /* a message to the draw-layer objects of some types (cdecl) */

static void laser_off(uint32_t c)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;
    const uint32_t data = (g_esp - 0x40u) & ~0xFu;  /* scratch below the guest stack */

    MEM32(data) = c;
    MEM32(data + 4u) = MEM8(c + 0x10Bu);
    g_esp = data - 0x10u;
    g_esp -= 4; MEM32(g_esp) = 0x1Au;
    g_esp -= 4; MEM32(g_esp) = data;
    g_esp -= 4; MEM32(g_esp) = 4u;
    g_esp -= 4; MEM32(g_esp) = 0x006B710Cu;
    g_esp -= 4; MEM32(g_esp) = 0u;      /* return address (the callee's ret pops it) */
    sub_000DAA60();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
}

void weapon_select_put_away(uint32_t c)
{
    const uint32_t ctl = va_ok(c) ? MEM32(c + CHAR_CTL) : 0;
    const uint32_t out = va_ok(ctl) ? MEM32(ctl + CTL_OUT) : 0;

    if (!va_ok(ctl))
        return;
    if (out == KIND_KNIVES)
        attach_remove_type(c, ATT_KNIFE_HAND);
    else if (out == KIND_PEE) {
        MEM8(ctl + 0xDu) = 0;
        MEM8(c + 0x17Du) = 0;
    }
    game_call(sub_0031AB10, c, c);
    if (out == KIND_SHOTGUN || out == KIND_CROSSBOW) {
        if (!env_on("RECOMP_WSEL_LASER_OFF"))
            return;                 /* =0: the laser left on, as found (A/B) */
        laser_off(c);
    }
    if (out == KIND_KNIVES || out == KIND_PEE || out == KIND_SHOTGUN || out == KIND_CROSSBOW)
        fprintf(stderr, "[WEAPON] level %02X: %02X put away at once, its own put-away's clean-up done (%s)\n",
                MEM32(LEVEL), out, out == KIND_KNIVES ? "the knife off his hand"
                : out == KIND_PEE ? "no longer peeing" : "its laser off");
}

/* Every clip of the held class full (a picked gun starts with a full clip:
 * the SMG came out with 5 of 50). The layout is the No reload cheat's
 * (recomp_manual.c cheat_no_reload): inventory ctl +0x444, 8 slots of 0x38
 * from +0x40, the weapon record at slot +0x1C; its modes (count +0x10, 0xD8
 * each) take from the shared clip +0x29C (mode kind +0x7C = 0) or their own
 * at +0x30 (kind 1); a clip: +8 rounds, +0xC size, +0x10 / +0x14 a second pool. */
static void fill_clip(uint32_t clip)
{
    if ((int32_t)MEM32(clip + 0xCu) > 0)
        MEM32(clip + 8u) = MEM32(clip + 0xCu);
    if ((int32_t)MEM32(clip + 0x14u) > 0)
        MEM32(clip + 0x10u) = MEM32(clip + 0x14u);
}

static void fill_clips(uint32_t ctl)
{
    const uint32_t inv = MEM32(ctl + 0x444u);

    if (!va_ok(inv))
        return;
    for (uint32_t i = 0; i < 8; i++) {
        const uint32_t rec = MEM32(inv + 0x40u + i * 0x38u + 0x1Cu);
        uint32_t modes;
        if (!va_ok(rec))
            continue;
        modes = MEM32(rec + 0x10u) > 8 ? 8 : MEM32(rec + 0x10u);
        for (uint32_t m = 0; m < modes; m++) {
            const uint32_t kind = MEM32(rec + 0x7Cu + m * 0xD8u);
            if (kind == 0)
                fill_clip(rec + 0x29Cu);
            else if (kind == 1)
                fill_clip(rec + 0x30u + m * 0xD8u);
        }
    }
}

static int kind_is_ours(uint32_t k)
{
    for (int w = 0; w < WSEL_COUNT; w++)
        if (s_weapons[w].kind == k)
            return 1;
    return 0;
}

/* He can change weapons now: alive, on foot, on the floor, out of water,
 * no scene, Conker (not the bat, not in the Vault suit). */
static int safe(uint32_t c, uint32_t ctl)
{
    return MEM16(c + CHAR_ENERGY) && !MEM8(c + CHAR_WATER) && MEMF(c + CHAR_HEIGHT) == 0.0f
           && MEM32(c + CHAR_TYPE) != TYPE_BAT && !MEM8(ctl + CTL_SUIT) && !MEM8(c + 0x250u)
           && !conker_SceneBusy() && !conker_Noclip();
}

/* The weapon out can be swapped: fully out (not mid take-out or put-away), a
 * story weapon, and B not a context pad's (its pad's weapon stays, as in the game). */
static int swappable(uint32_t ctl)
{
    const uint32_t out = MEM32(ctl + CTL_OUT);

    return out && MEM32(ctl + CTL_STATE) == 2 && kind_is_ours(out) && !(MEM8(ctl + CTL_CONTEXT) & 0x7Fu);
}

int weapon_select_swapping(void)
{
    return s_swapping != 0;
}

int weapon_select_open_hand(uint32_t chr)
{
    const uint32_t lvl = MEM32(LEVEL);

    return s_pick == WSEL_OPEN && cheat_on() && chr == MEM32(PLAYER)
           && !MEM8(MULTI) && lvl != 0x1Du && lvl != 0x46u;
}

/* To-do 396 (the user 2026-12-08: Rock Solid's idle dance "kept looping the same starting animation
 * frames rapidly ... This only occurs with the bat and frying pan"). Standing still, the player's
 * update asks 0x002D5A60 whether B's weapon (a context pad's, else +0xAC) is one with a holstered
 * stance: the SMG, shotgun, crossbow, bat or pan. Yes = 0x00311E60 runs the idle routine
 * 0x0030FFA0 every frame, which for the SMG / shotgun just re-asks their holstered stance, but for
 * the others steps the idle sequencer (0x0059E1D0) at each call: Rock Solid's dances (441-444, 459,
 * 460, each meant to last seconds) changed every 1-4 frames, faster at higher frame rates. No =
 * 0x002D5A20, which starts the next idle only once the one playing has ended (ctl +0x70). In the
 * game +0xAC is never the bat or pan (the bat is B's fallback, chosen at the press), so only the
 * cheat's written pick takes that path; for it the answer is no (recomp_manual.c's wrapper), as
 * for the fallback bat. The crossbow too (no holstered stance either); a level's own value stays
 * the game's. Seen with the cheat off as well: +0xAC poked to 0x75 or 0x76 did the same. */
int weapon_select_idle_plain(uint32_t chr)
{
    uint32_t ctl, kind;

    if (!cheat_on() || chr != MEM32(PLAYER) || !va_ok(ctl = MEM32(chr + CHAR_CTL)) || ctl != s.ctl
        || (MEM8(ctl + CTL_CONTEXT) & 0x7Fu) || MEM32(ctl + CTL_OUT))
        return 0;
    kind = MEM32(ctl + CTL_LEVEL);
    return (s.wrote & 0xFFu) == kind && (kind == 0x75u || kind == 0x76u || kind == 0x3Bu);
}

/* W-12 (the user 2026-12-07): the gargoyle on the field's bridge ("Training - The Baddie"),
 * hit with a picked weapon before his "I won't move" scene (TrainingLevel Scene 12), fell
 * back into the ground and snapped up again. Each hit asked for his Scene 11 fall
 * (characters\gargoyle\falloffbridge, his animation 4) through char_take_hit 0x002EDDD0's
 * hit state. In the game only the frying pan can hit him, and it never reaches him before
 * the scene: task 6 TrainingTheBaddieIntro plays Scene 12 as Conker steps into zone 41 and
 * ends itself that frame; task 7 TrainingTheBaddie then sets his energy to 2 (char TELL 31),
 * clears his no-hit window (TELL 18, +0x234) once Conker has the pan, and plays Scene 11
 * when a hit takes the energy below 2. Nothing makes him unhittable while task 6 runs, so
 * from a distance a gun's hits land. So "before Scene 12" is task 6 still loaded and not
 * done, and every hit on him then is dropped: no sound, no reaction, no damage. Not only a
 * picked weapon's: nothing else reaches him there. RECOMP_GARGOYLE_HOLD=0 = as the game. */
#define LVL_FIELD       0x29u           /* TrainingLevel */
#define TYPE_GARGOYLE   0x8Eu
#define TASK_LIST       0x00801904u     /* the loaded tasks: id +0 (& 0x3FF), next +0x34 */
#define TASK_STATE      0x00801910u     /* a byte per id: 3 = done */
#define TASK_BADDIE_INTRO 6u            /* TrainingTheBaddieIntro: plays Scene 12, then ends */

static int baddie_intro_runs(void)
{
    uint32_t t = MEM32(TASK_LIST);

    for (int n = 0; n < 64 && va_ok(t); n++, t = MEM32(t + 0x34u))
        if ((MEM32(t) & 0x3FFu) == TASK_BADDIE_INTRO)
            return MEM8(TASK_STATE + TASK_BADDIE_INTRO) != 3u;
    return 0;
}

/* W-13 (the user 2026-12-07): after Scene 12 the hit that takes his energy below 2 makes task 7
 * play Scene 11 (his fall) the next frame. When that hit came from a picked weapon, Scene 11 plays
 * as Update Cutscene's bat version (cutscene_edits.c, from "Ouch") with that weapon in his hands
 * instead of the bat. So each hit on him after Scene 12 notes the weapon out (ctl +0xA0) when it
 * is the cheat's pick; the scene start takes it (weapon_select_scene_kind) if it is recent. */
#define GARG_HIT_MS 3000u               /* the scene starts a frame after the hit; a gap = not ours */
static struct {
    uint32_t kind;                      /* the picked weapon of the last hit, 0 = not a pick's */
    DWORD at;
} s_garg;

static void garg_hit_note(void)
{
    const uint32_t c = MEM32(PLAYER), ctl = va_ok(c) ? MEM32(c + CHAR_CTL) : 0;
    const int pick = cheat_on() ? (int)s_pick : WSEL_GAME;
    const uint32_t out = va_ok(ctl) ? MEM32(ctl + CTL_OUT) : 0;

    s_garg.kind = pick != WSEL_GAME && out && out == s_weapons[pick].kind ? out : 0;
    s_garg.at = GetTickCount();
    if (log_on())
        fprintf(stderr, "[WEAPON] the gargoyle is hit after Scene 12 (out %02X, pick %s): %s\n", out,
                pick == WSEL_GAME ? "none" : s_weapons[pick].word,
                s_garg.kind ? "a picked weapon's" : "not a pick's");
}

int weapon_select_hit_ignored(uint32_t victim)
{
    static int on = -1;
    static unsigned said;

    if (on < 0) {
        const char *e = getenv("RECOMP_GARGOYLE_HOLD");
        on = !(e && *e == '0');
    }
    if (MEM32(LEVEL) != LVL_FIELD || MEM8(MULTI) || !va_ok(victim)
        || MEM32(victim + CHAR_TYPE) != TYPE_GARGOYLE)
        return 0;
    if (!baddie_intro_runs()) {
        garg_hit_note();
        return 0;
    }
    if (!on)
        return 0;
    if (said++ < 4 || log_on())
        fprintf(stderr, "[WEAPON] the gargoyle is hit before Scene 12: no reaction (W-12, hit %u)\n", said);
    return 1;
}

uint32_t weapon_select_scene_kind(uint32_t level, uint32_t scene)
{
    uint32_t kind;

    if (level != LVL_FIELD || scene != 11u || MEM8(MULTI))
        return 0;
    kind = s_garg.kind && GetTickCount() - s_garg.at < GARG_HIT_MS && cheat_on() ? s_garg.kind : 0;
    s_garg.kind = 0;
    return kind;
}

/* The scene's "now the bat" (action 0x6C sub 24 at 0x00057737, its kind 0x75 fixed in the code)
 * with another kind, on the player (the scene's Conker in play): the aim flag ctl +0x2C bit 2
 * off, the weapon out put away, the kind given and drawn (0x0031AA60: ctl +0xAC = +0xA0 = it, its
 * class and model), put away again. The scene's draw at 2454 (action 0x88) then only marks +0xAC
 * out (ctl +0x1F8 = 2, +0xA0 = it): the model shows from the class held. The game's put-away
 * (0x0031AB10) drops every class but the bat's (0x25), so the second put-away here is its fields
 * alone (out 0, state 0, the camera's aim byte 0 and +0x5D0 = 3), the class and its camera file
 * kept: with the class dropped the SMG's hands stayed empty in the scene. A gun's sight comes
 * down first, as at a swap (W-5). */
void weapon_select_scene_give(uint32_t kind)
{
    const uint32_t c = MEM32(PLAYER), ctl = va_ok(c) ? MEM32(c + CHAR_CTL) : 0;
    const uint32_t cam = va_ok(c) ? MEM32(c + 0x564u) : 0;

    if (!va_ok(ctl) || !kind)
        return;
    MEM8(ctl + 0x2Cu) &= 0xFBu;
    if (va_ok(cam)) {
        game_call(sub_001CEAB0, cam, 0x21u);
        MEM8(cam + 0x6DCu) = 0;
    }
    weapon_select_put_away(c);
    game_call(sub_0031AA60, kind, c);
    if (kind == 0x75u)                  /* the bat: as the scene's own step */
        game_call(sub_0031AB10, c, c);
    else {
        MEM32(ctl + CTL_STATE) = 0;
        MEM32(ctl + CTL_OUT) = 0;
        if (va_ok(cam)) {
            MEM8(cam) = 0;
            MEM32(cam + 0x5D0u) = 3u;
        }
    }
    fill_clips(ctl);
    if (ctl == s.ctl && MEM32(ctl + CTL_LEVEL) == kind)
        s.wrote = kind | WROTE;         /* ours, not "the level gave one" */
    fprintf(stderr, "[WEAPON] Scene 11: %02X in his hands for the bat (W-13; B kind %02X, out %02X, state %u)\n",
            kind, MEM32(ctl + CTL_LEVEL), MEM32(ctl + CTL_OUT), MEM32(ctl + CTL_STATE));
}

/* Drunk or hungover (W-11): while his drink amount, controller +8 (s16), is above 0 the
 * character update runs the drunk walk every frame (0x002D5870, from 0x002D6570's gate at
 * 0x002D7DE2; drunk stance set +0xE, the sway +0x1C / +0x4D8, half speed), which fought a
 * picked weapon's aim: he swapped between the aim and his drunk lean, the gun and laser off.
 * While a picked weapon (not the pee: its walk is the drunk one) is in his hands, from its
 * take-out to the end of its put-away, the amount is held at 0 and put back once it is away,
 * so he is drunk again. A new controller (a load, a death) has the level's own amount. The
 * "below 100 he turns hungover" rule is only in the pee's update (0x0032C160 at 0x0032C1E1). */
static struct {
    uint32_t ctl;                       /* whose amount we hold, 0 = none */
    int16_t amount;
} s_drunk;

static void drunk_frame(uint32_t ctl, int on)
{
    const uint32_t out = MEM32(ctl + CTL_OUT), st = MEM32(ctl + CTL_STATE);
    const int held = on && ((out && out != 0x03u && kind_is_ours(out) && st >= 1u && st <= 3u) || s_swap.kind);
    const int16_t now = (int16_t)MEM16(ctl + 8u);

    if (s_drunk.ctl && s_drunk.ctl != ctl)
        s_drunk.ctl = 0;
    if (held) {
        if (now > 0) {
            if (!s_drunk.ctl)
                fprintf(stderr, "[WEAPON] level %02X: drunk (%d, state %u) with %02X out: he aims sober until "
                        "it is away\n", MEM32(LEVEL), now, MEM8(ctl + 0x22u), out);
            s_drunk.ctl = ctl;
            s_drunk.amount = now;
            MEM16(ctl + 8u) = 0;
        }
    } else if (s_drunk.ctl) {
        if (now <= 0)
            MEM16(ctl + 8u) = (uint16_t)s_drunk.amount;
        fprintf(stderr, "[WEAPON] level %02X: the weapon away, drunk again (%d)\n", MEM32(LEVEL),
                (int16_t)MEM16(ctl + 8u));
        s_drunk.ctl = 0;
    }
}

static void swap_end(void)
{
    s_swap.kind = 0;
    InterlockedExchange(&s_swapping, 0);
}

static void draw_now(uint32_t c, uint32_t ctl, int pick, const char *how)
{
    const uint32_t kind = s_weapons[pick].kind;

    if (!kind)                          /* Open Hand: nothing to draw */
        return;
    game_call(sub_0031AA60, kind, c);
    fill_clips(ctl);
    s.wrote = MEM32(ctl + CTL_LEVEL) == kind ? (kind | WROTE) : 0;
    fprintf(stderr, "[WEAPON] level %02X: %s %s (out %02X, state %u, class %08X)\n", MEM32(LEVEL),
            s_weapons[pick].word, how, MEM32(ctl + CTL_OUT), MEM32(ctl + CTL_STATE), MEM32(ctl + 0x444u));
}

/* W-3: Unload Reloaded's Frying Pan renames the bat's model to the pan; with the cheat's bat or
 * pan picked the setting acts as Both (addons_weapon). The game switches it mid-level only where
 * it asks player_has_bat (0x002F6850's wrapper), which B skips while +0xAC holds a pick: so here
 * too, while nothing is out, and a held bat class is dropped so the next draw makes its model. */
static void pan_frame(uint32_t c, uint32_t ctl)
{
    uint32_t held;

    if (MEM32(ctl + CTL_OUT) || MEM32(ctl + CTL_STATE) || conker_SceneBusy() || !addons_pan_now())
        return;
    if (va_ok(held = MEM32(ctl + 0x444u)) && MEM32(held + 8u) == 0x25u) {
        game_call(sub_0031A730, c, c);
        fprintf(stderr, "[WEAPON] level %02X: held bat dropped for the frying pan switch\n", MEM32(LEVEL));
    }
}

/* A swap's two steps (s_swap above). 1 = it handled the frame. */
static int swap_frame(uint32_t c, uint32_t ctl, int pick)
{
    const uint32_t kind = s_weapons[pick].kind, cam = MEM32(c + 0x564u);
    const uint32_t camc = va_ok(cam) ? MEM32(cam + 4u) : 0;

    if (s_swap.kind) {
        if (s_swap.kind != kind || MEM32(ctl + CTL_OUT) || MEM32(ctl + CTL_STATE)
            || GetTickCount() - s_swap.at > DRAW_WAIT_MS) {
            /* Another pick meanwhile, the game took something out, or it waited too long:
             * B takes the pick out (+0xAC holds it). */
            if (log_on())
                fprintf(stderr, "[WEAPON] level %02X: the swap to %02X ended undrawn (pick %02X, out %02X, "
                        "state %u)\n", MEM32(LEVEL), s_swap.kind, kind, MEM32(ctl + CTL_OUT),
                        MEM32(ctl + CTL_STATE));
            swap_end();
            return 0;
        }
        if (va_ok(cam) && MEM32(cam + CAM_MODE) == CAM_AIM_MODE && GetTickCount() - s_swap.at < SWAP_WAIT_MS)
            return 1;                   /* the camera still leaving the aim */
        if (va_ok(camc))
            MEMF(camc + CAMC_HOLD) = 0.0f;
        swap_end();
        draw_now(c, ctl, pick, "swapped in");
        return 1;
    }
    if (MEM32(ctl + CTL_OUT) == kind || !swappable(ctl))
        return 0;
    {
        const uint32_t was = MEM32(ctl + CTL_OUT);
        /* Its sight (W-5): the message camera_update sends (0x0003C893) to the sight
         * sprites owned by this camera (0x000DAA60's types 0x7D, 0x89, 0x72, 0x80, ...). */
        if (va_ok(cam)) {
            game_call(sub_001CEAB0, cam, 0x21u);
            MEM8(cam + 0x6DCu) = 0;     /* "sight made": the next aim makes the new one */
        }
        weapon_select_put_away(c);      /* away at once: the camera leaves the aim this frame */
        MEM32(ctl + CTL_LEVEL) = kind;  /* B's, should the draw not come */
        s.wrote = kind | WROTE;
        s_swap.kind = kind;             /* Open Hand (0): away is all, no second step */
        s_swap.at = GetTickCount();
        InterlockedExchange(&s_swapping, kind != 0);
        fprintf(stderr, "[WEAPON] level %02X: %02X put away for %s (out %02X, state %u, camera mode %X)\n",
                MEM32(LEVEL), was, s_weapons[pick].word, MEM32(ctl + CTL_OUT), MEM32(ctl + CTL_STATE),
                va_ok(cam) ? MEM32(cam + CAM_MODE) : 0);
    }
    return 1;
}

static void wheel_open(int by)
{
    s_mx = s_my = 0.0f;
    InterlockedExchange(&s_wheel_hot, -1);
    InterlockedExchange(&s_wheel_t0, (LONG)GetTickCount());
    InterlockedExchange(&s_wheel_by, by);
    if (log_on())
        fprintf(stderr, "[WEAPON] wheel open (%s)\n", by == 1 ? "D-pad left" : "the keys");
}

/* Let go: the weapon pointed at is picked (none pointed at: nothing changes);
 * out if one was out, away if it was away (W-4). */
static void wheel_close(int take)
{
    const int hot = (int)InterlockedExchange(&s_wheel_hot, -1);

    InterlockedExchange(&s_wheel_by, 0);
    if (take && hot >= 0 && hot < WSEL_COUNT)
        weapon_select_pick(hot, 0);
    else if (log_on())
        fprintf(stderr, "[WEAPON] wheel shut%s\n", take ? " (nothing pointed at)" : " (not now)");
}

/* Top first, then clockwise (x right, y up). */
static int sector(float x, float y)
{
    float a = atan2f(x, y);
    if (a < 0.0f)
        a += 6.2831853f;
    return (int)floorf(a / (6.2831853f / (float)WSEL_COUNT) + 0.5f) % WSEL_COUNT;
}

void weapon_wheel_pad(unsigned short *buttons, short *rx, short *ry)
{
    const int held = (*buttons & 0x0004u) != 0;        /* D-pad left (XInput's bit) */
    const LONG by = s_wheel_by;
    float x, y;

    if (by == 1 && !(held && s_wheel_ok))
        wheel_close(held == 0);
    else if (!by && held && s_wheel_ok)
        wheel_open(1);
    if (!s_wheel_by)
        return;
    if (s_wheel_by == 1)
        *buttons &= (unsigned short)~0x0004u;
    x = (float)*rx / 32767.0f;
    y = (float)*ry / 32767.0f;
    if (x * x + y * y > WHEEL_STICK * WHEEL_STICK)
        InterlockedExchange(&s_wheel_hot, sector(x, y));
    *rx = *ry = 0;                       /* the camera holds still */
}

int weapon_wheel_open(void)
{
    return s_wheel_by != 0;
}

int weapon_wheel_mouse(long dx, long dy)
{
    float len;

    if (s_wheel_by != 2)
        return 0;
    s_mx += (float)dx;
    s_my -= (float)dy;                   /* the mouse's y grows downwards */
    len = sqrtf(s_mx * s_mx + s_my * s_my);
    if (len > WHEEL_MOUSE_R) {
        s_mx *= WHEEL_MOUSE_R / len;
        s_my *= WHEEL_MOUSE_R / len;
        len = WHEEL_MOUSE_R;
    }
    if (len > WHEEL_MOUSE)
        InterlockedExchange(&s_wheel_hot, sector(s_mx, s_my));
    return 1;
}

int weapon_wheel_view(int *hot, int *pick, float *fade)
{
    float t;

    if (!s_wheel_by)
        return 0;
    t = (float)(GetTickCount() - (DWORD)s_wheel_t0) / WHEEL_FADE_MS;
    *hot = (int)s_wheel_hot;
    *pick = (int)s_pick;
    *fade = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return 1;
}

/* Can the wheel be open now: the cheat on, playing the story on foot (not a
 * scene, a load, the game's pause, the main menu or a multiplayer match). The
 * keys open and close it here; the pad in weapon_wheel_pad. */
static void wheel_frame(int playing, uint32_t c)
{
    const int ok = playing && cheat_on() && !conker_SceneBusy()
                   && !MEM8(0x007FA275u) && MEM32(c + CHAR_TYPE) != TYPE_BAT;
    int keys;

    InterlockedExchange(&s_wheel_ok, ok);
    keys = ok && controls_keys_held(CONTROLS_STORY, controls_weapon_wheel());
    if (s_wheel_by == 2 && !keys)
        wheel_close(ok);
    else if (!s_wheel_by && keys)
        wheel_open(2);
    else if (s_wheel_by && !ok)
        wheel_close(0);
}

void weapon_select_frame(void)
{
    const uint32_t lvl = MEM32(LEVEL), c = MEM32(PLAYER);
    uint32_t ctl, kind;
    int pick, playing;

    load();
    playing = !(MEM8(MULTI) || lvl == 0x1Du || lvl == 0x46u || conker_LevelLoading() || conker_OnMainMenu()
                || conker_PubWalkMode() || !va_ok(c) || !MEM32(c + 0x64u)
                || !va_ok(ctl = MEM32(c + CHAR_CTL)));
    wheel_frame(playing, c);            /* first: letting go of the keys picks */
    weapon_models_frame(cheat_on(), playing && s_wheel_by);     /* stage 4: the slots' models */
    /* W-18 (the user 2026-12-08: "the shotgun sound doesn't play when shot ... tested on
     * Windmill"): its shot, shotgun_shot, is wave 6 of Spooky's own bank sfx_lv_spooky (1.2 MB),
     * silent where the level hasn't it (its laser's wave is in a bank every level has). Kept
     * loaded while the shotgun is picked or out; the level's own load counts as loaded. */
    {
        static int was;
        const int want = playing && cheat_on() && env_on("RECOMP_WSEL_SPOOKY_BANK")   /* =0: as found */
                         && (s_pick == WSEL_SHOTGUN || MEM32(ctl + CTL_OUT) == KIND_SHOTGUN);
        conker_SoundBank(SOUND_BANK_LV_SPOOKY, want);
        if (want != was && log_on())
            fprintf(stderr, "[WEAPON] Spooky's sound bank (the shotgun's shot) %s\n", want ? "wanted" : "let go");
        was = want;
    }
    /* The toilet paper's throw: its cue sloprano_throw_toiletroll (sfx_new) plays from Sloprano's
     * own bank hd_sfx_lv_sloprano (25 waves, 9.8 MB in memory), registered in PooBoss only, so the
     * picked roll flew in silence elsewhere. Kept loaded while it is picked or out, as W-18's.
     * RECOMP_WSEL_SLOPRANO_BANK=0 = as found. */
    {
        static int was;
        const int want = playing && cheat_on() && env_on("RECOMP_WSEL_SLOPRANO_BANK")
                         && (s_pick == WSEL_TOILET || MEM32(ctl + CTL_OUT) == KIND_TOILET);
        conker_SoundBank(SOUND_BANK_LV_SLOPRANO, want);
        if (want != was && log_on())
            fprintf(stderr, "[WEAPON] Sloprano's sound bank (the toilet paper's throw) %s\n",
                    want ? "wanted" : "let go");
        was = want;
    }
    pick = cheat_on() ? (int)s_pick : WSEL_GAME;    /* the Vault suit outfit: the level's own (W-1) */
    if (pick == WSEL_GAME)
        InterlockedExchange(&s_draw, 0);
    if (!playing)
        return;
    if (s_draw && GetTickCount() - (DWORD)s_draw_at > DRAW_WAIT_MS) {
        InterlockedExchange(&s_draw, 0);
        fprintf(stderr, "[WEAPON] level %02X: the draw lapsed (not safe for %u ms); B takes it out\n",
                lvl, DRAW_WAIT_MS);
    }
    if (ctl != s.ctl) {                 /* a new controller: a load or a reload */
        s.ctl = ctl;
        s.own = MEM32(ctl + CTL_LEVEL);
        s.wrote = 0;
        if (log_on())
            fprintf(stderr, "[WEAPON] level %02X: its own B weapon %02X\n", lvl, s.own);
    } else if (s.wrote && MEM32(ctl + CTL_LEVEL) != (s.wrote & 0xFFu)) {
        s.own = MEM32(ctl + CTL_LEVEL); /* the level gave one (a script, a scene): its own now */
        s.wrote = 0;
        if (log_on())
            fprintf(stderr, "[WEAPON] level %02X gave its own B weapon %02X\n", lvl, s.own);
    }

    drunk_frame(ctl, cheat_on());
    if (pick == WSEL_GAME) {
        swap_end();
        /* Back to the level's own once nothing is out (an SMG of ours put away by B). */
        if (s.wrote && !MEM32(ctl + CTL_OUT) && !MEM32(ctl + CTL_STATE)) {
            MEM32(ctl + CTL_LEVEL) = s.own;
            s.wrote = 0;
            fprintf(stderr, "[WEAPON] level %02X: B is the level's own again (%02X)\n", lvl, s.own);
        }
        return;
    }
    kind = s_weapons[pick].kind;
    if (!safe(c, ctl)) {
        if (s_swap.kind && GetTickCount() - s_swap.at > DRAW_WAIT_MS)
            swap_end();                 /* B takes it out later (+0xAC) */
        return;
    }
    if (!weapon_select_ready(pick)) {
        say_missing(pick, lvl);
        InterlockedExchange(&s_draw, 0);
        swap_end();
        return;
    }
    pan_frame(c, ctl);
    /* A weapon out: the pick comes out in its place (and aimed, as it was). */
    if (swap_frame(c, ctl, pick)) {
        InterlockedExchange(&s_draw, 0);
        return;
    }
    /* The console's "weapon <w> draw" with nothing out: drawn at once. */
    if (s_draw && !MEM32(ctl + CTL_OUT) && !MEM32(ctl + CTL_STATE)) {
        InterlockedExchange(&s_draw, 0);
        draw_now(c, ctl, pick, "drawn");
        return;
    }
    /* B takes out the pick: written while nothing is out, so a weapon of the
     * level's that is out stays until B puts it away. */
    if (MEM32(ctl + CTL_LEVEL) != kind && !MEM32(ctl + CTL_OUT)) {
        MEM32(ctl + CTL_LEVEL) = kind;
        s.wrote = kind | WROTE;
        if (log_on())
            fprintf(stderr, "[WEAPON] level %02X: B takes out %s (the level's own was %02X)\n", lvl,
                    s_weapons[pick].word, s.own);
    }
}

/* ---- Stage 3 (the user 2026-12-07): the slingshots, knives and toilet paper on the move ----
 * "when switched to the slingshot or throwing knives, please make it so you can use them while
 * moving similar to the SMG/Shotgun". With one of them out Conker stood still: the weapon walk
 * 0x00311100 (eax = the character; the stick to his walk +0x640 / +0x644 while a weapon is out)
 * walks only when the no-run count char +0x180 is 0 (0x002E5250) and the weapon out is the SMG,
 * the walking bazooka or one of 0x3B 0x0C 0x03 0x75 0x76 0x37 0x77 (0x00311227); their updates
 * (0x0032B260 slingshots, 0x0032BEC0 knives, 0x0032AED0 toilet paper) set +0x180 to 20 every
 * frame. So for that call (recomp_manual.c's wrapper) the gate sees the shotgun's kind and a 0.
 * Their own animation data has no walking clips (stance, turns, throw), so while he moves the
 * walk clip the game picks (0x003120D0, recomp_manual.c's wrapper) is the user's choice ("Yes,
 * use those"): the knives with the multiplayer Sneaker's knife moves, both slingshots with the
 * SMG's walk; all in Conker's own animation table. Only a pick's weapon (not a context pad's, nor
 * the level's own): the story's stand-still weapons stay as the game has them. */
#define CHAR_NORUN  0x180u              /* no-run frames ("nr" in the game's print) */
#define CTL_SPEED   0x390u              /* his speed (2 x the distance a 30 fps frame moves him) */
#define CHAR_WALK_F 0x640u              /* the weapon walk's stick, ahead (0x00311100) */
#define CHAR_WALK_S 0x644u              /* ... and sideways */

enum { LEG_WALK, LEG_RUN, LEG_WALKBACK, LEG_RUNBACK, LEG_SIDEWALK_L, LEG_SIDEWALK_R, LEG_SIDERUN_L,
       LEG_SIDERUN_R, LEG_COUNT };
/* Conker's animation table ([[char+0x74]+0x50], 12 bytes an entry) indices. */
static const uint16_t s_legs_knife_throw[LEG_COUNT] =   /* Class\Tediz\Sneaker\Knife\Throw\ */
    { 1400, 1401, 1409, 1410, 1405, 1406, 1407, 1408 };
static const uint16_t s_legs_knife_stab[LEG_COUNT] =    /* Class\Tediz\Sneaker\Knife\ */
    { 1025, 1026, 1031, 1032, 1027, 1028, 1029, 1030 };
static const uint16_t s_legs_smg[LEG_COUNT] =           /* Weapons\Uzi\Multi\ (the story SMG's) */
    { 1320, 1321, 1327, 1328, 1323, 1324, 1325, 1326 };

static int on_move_kind(uint32_t k)
{
    return k == 0x02u || k == 0x13u || k == 0x0Au || k == 0x34u;
}

/* Which legs a kind walks with. RECOMP_WSEL_LEGS_KNIFE / _TOILET = throw | stab | smg (trying
 * the sets out); the defaults are the user's. */
static const uint16_t *legs_for(uint32_t k)
{
    static int knife = -1, toilet = -1;
    if (knife < 0) {
        const char *e = getenv("RECOMP_WSEL_LEGS_KNIFE"), *t = getenv("RECOMP_WSEL_LEGS_TOILET");
        knife = e && !strcmp(e, "stab") ? 1 : e && !strcmp(e, "smg") ? 2 : 0;
        toilet = t && !strcmp(t, "stab") ? 1 : t && !strcmp(t, "smg") ? 2 : 0;
    }
    if (k == 0x02u || k == 0x13u)
        return s_legs_smg;
    {
        const int set = k == 0x0Au ? knife : toilet;
        return set == 2 ? s_legs_smg : set == 1 ? s_legs_knife_stab : s_legs_knife_throw;
    }
}

uint32_t weapon_select_walk_kind(uint32_t chr)
{
    uint32_t ctl, out;
    int pick;

    if (!cheat_on() || MEM8(MULTI) || !va_ok(chr) || chr != MEM32(PLAYER) || !va_ok(ctl = MEM32(chr + CHAR_CTL)))
        return 0;
    pick = (int)s_pick;
    out = MEM32(ctl + CTL_OUT);
    if (pick < 0 || pick >= WSEL_COUNT || out != s_weapons[pick].kind || !on_move_kind(out)
        || MEM32(ctl + CTL_STATE) != 2u || (MEM8(ctl + CTL_CONTEXT) & 0x7Fu))
        return 0;
    return out;
}

/* The stick the weapon walk reads (0x00311100: the pad record 0x00763260 + 0x1B0 a pad, by char
 * +0x60, 0x14 past the pad count [0x006BCFEB]; +0xC sideways, +0x10 ahead, 64 = full). Not the
 * walk's own +0x640 / +0x644: a clip with root motion (its flag +0x139 & 0x40, 0x002C5500 sets
 * char +0x3FC bit 1) writes its own push into +0x640 on some frames (the Sneaker's RunBack: a
 * frame of "ahead" every 0.3 s while he ran back). */
static int walk_stick(uint32_t chr, float *ahead, float *side)
{
    uint32_t idx = MEM16(chr + 0x60u), rec;

    if ((int)idx >= (int)(int8_t)MEM8(0x006BCFEBu))
        idx = 0x14u;
    rec = 0x00763260u + idx * 0x1B0u;
    *side = (float)(int32_t)MEM32(rec + 0xCu);
    *ahead = (float)(int32_t)MEM32(rec + 0x10u);
    return *side * *side + *ahead * *ahead > 8.0f * 8.0f;     /* let go (or a pad's drift): standing */
}

/* The walking clip and its rate for a picked weapon that walks (kind), the player moving: 0 when
 * he stands (let go, or no speed). The speed is smoothed against a one-frame dip. */
static int walk_leg(uint32_t chr, uint32_t kind, uint32_t *clip, float *rate, float *speed)
{
    static float vs;
    static int ran;
    const uint32_t ctl = MEM32(chr + CHAR_CTL);
    float v = MEMF(ctl + CTL_SPEED), f, s, ang, k;
    int leg, run;

    if (!(v > 0.0f) || !walk_stick(chr, &f, &s)) {
        vs = 0.0f;
        ran = 0;
        return 0;
    }
    vs = v > vs * 0.8f ? v : vs * 0.8f;
    v = vs;
    /* The game's own line between walk and run is 20 (0x003116E0); a run stays a run down to 14,
     * so a throw's slow-down doesn't flip the legs between the two clips. */
    run = ran = v > (ran ? 14.0f : 20.0f);
    ang = atan2f(fabsf(s), f) * 57.29578f;
    if (ang < 60.0f)
        leg = run ? LEG_RUN : LEG_WALK;
    else if (ang > 120.0f)
        leg = run ? LEG_RUNBACK : LEG_WALKBACK;
    else if (s < 0.0f)
        leg = run ? LEG_SIDERUN_L : LEG_SIDEWALK_L;
    else
        leg = run ? LEG_SIDERUN_R : LEG_SIDEWALK_R;
    /* The game's own rate for a weapon walk (0x003116E0): the speed x 0.08 (0.1 - 3) times the
     * pair's; the SMG's pairs (seen with `log weapon 2`): 0.4 its runs, 1.1 its walks. */
    k = v * 0.08f;
    *rate = (k < 0.1f ? 0.1f : k > 3.0f ? 3.0f : k) * (run ? 0.4f : 1.1f);
    *clip = legs_for(kind)[leg];
    *speed = v;
    return 1;
}

void weapon_select_walk_anim(uint32_t chr, uint32_t anim_p, uint32_t speed_p, uint32_t blend_p)
{
    static uint32_t said;
    const uint32_t kind = weapon_select_walk_kind(chr);
    uint32_t ctl, was, clip;
    float rate, v;

    if (!kind && dev_log(DLOG_WEAPON) >= 2 && va_ok(chr) && chr == MEM32(PLAYER) && va_ok(anim_p)
        && va_ok(speed_p) && va_ok(ctl = MEM32(chr + CHAR_CTL)) && MEMF(ctl + CTL_SPEED) > 0.0f
        && MEM32(anim_p) != 0xFFFFFFFFu && said != MEM32(anim_p)) {
        said = MEM32(anim_p);           /* `log weapon 2`: the game's own walk (the SMG's rates) */
        fprintf(stderr, "[WEAPON] game's walk with %02X: clip %u rate %.3f, speed %.1f, stick ahead %.2f side %.2f\n",
                MEM32(ctl + CTL_OUT), said, MEMF(speed_p), MEMF(ctl + CTL_SPEED), MEMF(chr + CHAR_WALK_F),
                MEMF(chr + CHAR_WALK_S));
    }
    if (!kind || !va_ok(anim_p) || !va_ok(speed_p))
        return;
    was = MEM32(anim_p);
    if (was == 0xFFFFFFFFu || !walk_leg(chr, kind, &clip, &rate, &v))
        return;                         /* an action (a throw) plays, or he stands: the game's own */
    /* The slingshots (the user 2026-12-07, after trying it: the SMG run's arms put the string in
     * the wrong place; "his upper half stays in the slingshot pulled back position and only animate
     * his feet"): the body keeps the game's own slingshot clip (its aiming stance); the walk goes
     * on his legs only, in the legs' layer (weapon_select_walk_layer). The toilet paper too (the
     * user the same night: "when you move with conker with the toilet paper, it clips through his
     * head": the Sneaker's raised throwing arm put the roll in his head). */
    if (kind == 0x02u || kind == 0x13u || kind == 0x34u)
        return;
    MEM32(anim_p) = clip;
    MEMF(speed_p) = rate;
    if (va_ok(blend_p))
        MEMF(blend_p) = 8.0f;
    if (log_on() && said != clip) {
        said = clip;
        fprintf(stderr, "[WEAPON] walk with %02X: clip %u (game's %d) rate %.2f, speed %.1f\n", kind, clip,
                (int)was, rate, v);
    }
}

/* While a full-body action clip plays (a throw, a shot) and he moves, the game lays its walking
 * clip over his legs (0x003118C0 -> 0x002F1BD0, slot 1, the legs' bone list 0x0074818C), picked
 * from the class's pairs as the walk's own: none for these weapons, so the legs stood still in the
 * throw's pose and he slid. That layer gets the walking clip too. */
int weapon_select_walk_layer(uint32_t chr, uint32_t *clip, float *rate)
{
    static uint32_t said;
    const uint32_t kind = weapon_select_walk_kind(chr);
    float v;

    if (!kind || !walk_leg(chr, kind, clip, rate, &v))
        return 0;
    if (log_on() && said != *clip) {
        said = *clip;
        fprintf(stderr, "[WEAPON] walk with %02X under an action clip (%u): legs %u rate %.2f\n", kind,
                MEM32(chr + 0xA4u), *clip, *rate);
    }
    return 1;
}

void weapon_select_state(char *out, size_t n)
{
    const uint32_t c = MEM32(PLAYER);
    const uint32_t ctl = va_ok(c) ? MEM32(c + CHAR_CTL) : 0;
    const int pick = weapon_select_get(), on = (cheats_active() & CHEAT_BIT(CHEAT_WEAPON)) != 0;
    char kits[400] = "";
    size_t k = 0;

    for (int w = 0; w < WSEL_COUNT && k < sizeof kits; w++)
        k += (size_t)snprintf(kits + k, sizeof kits - k, "%s%s %s", w ? ", " : "", s_weapons[w].word,
                              va_ok(ctl) ? (weapon_select_ready(w) ? "ready" : "no kit") : "?");
    snprintf(out, n, "Weapon Selector %s; pick: %s; B kind now %02X (out %02X, state %u, level's own "
             "%02X); kits here: %s", on ? "on" : "off",
             pick == WSEL_GAME ? "the level's own" : s_weapons[pick].word,
             va_ok(ctl) ? MEM32(ctl + CTL_LEVEL) : 0, va_ok(ctl) ? MEM32(ctl + CTL_OUT) : 0,
             va_ok(ctl) ? MEM32(ctl + CTL_STATE) : 0, s.own, kits);
}
