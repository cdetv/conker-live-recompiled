/* The outfit picker's accessories (to-do 59 step 4, docs/outfits.md decisions 12-19).
 *
 * How the game hangs a piece on a character (Ghidra, 2026-12-04; conker-notes
 * "Faces and mouths"): attachment types are a table at 0x0059BBD0 (type - 1, 8 bytes:
 * parts pointer, part count; a part is 0x20 bytes: +0 the model, +4 the bone's name,
 * +8 a per-frame callback, +9 the mode, +0xD flags). attach_add_type 0x002B37D0 (cdecl:
 * the character, the type, 1.0f, frames 0 = for good, 0, 0) makes one record per part
 * (0x000777D0: 0xF0 bytes in the list at 0x00847200; +0 his id, +2 the model, +0xA the
 * type, +0xC the callback) unless he already has that type with that model (then
 * nothing: one of a kind per character). attach_remove 0x00076AD0 (cdecl: the record,
 * 0) takes one off; a level change takes all of his off. The models are the held-object
 * names (0x006A6108 + model * 4): aid\bfdmodel\attach\<name>\default.rbm, from the
 * level's packages or, outside their own levels, the carved asset cache (caff_cache.c's
 * "outfit" recipes; the attachment guard in recomp_manual.c drops a piece whose model
 * is in neither instead of the game's halt).
 *
 * The pieces (all on his "neck" bone but the gas mask, whose part names no bone):
 * gas mask type 23 (callback 22: off when he swims, the gas state +0x1F8 cleared),
 * miner's helmet 60 (callback 8: the lamp), wolf hat 124, army helmet 35 ("CONKER_ARMY_
 * GEAR", callback 5), cigar 68 ("ARMY CIGAR"), sunglasses 48, crown 62. Ours are looks
 * only: their callback is cleared after the add, so nothing of the game's runs for them.
 *
 * The player's choices: one hat (the Hats row), the Cigar, Gas Mask and Sunglasses; the
 * Gas Mask can't be worn with the Cigar or Sunglasses (a newer choice turns the other
 * off). The Soldier's cigar is a part of his own model (_PART_CIGAR, outfit.c hides it
 * for the draw) with its own choice, on by default and again whenever he is picked
 * (decisions 13, 19); with the other outfits the Cigar is the attachment. Hats stay off
 * on the hunter's and the soldier's own headgear (decision 16).
 *
 * Story pieces (decision 15: "Story pieces do not win if outfit is not set to Story"):
 * the game's own records of these types on him are left as they are; with Outfit =
 * Story they are drawn and a piece of ours that clashes steps aside; with any other
 * outfit the draw (outfit_acc_hidden) leaves out those the player hasn't turned on.
 * When the game puts its own piece on him while ours of that type is there, ours comes
 * off first (outfit_acc_game_adds), so the game's add and everything it does go on as
 * in the original.
 *
 * The cigar's smoke (decision 18): War Conker's spawn (0x001C3ED0) makes it when his
 * model shows _PART_CIGAR: a character effect 0x00176470 (cdecl 300, 12.0f, 0xFF; ecx 8,
 * al = dl = 0) of type 0x2A ("CHAREFFECTS_TYPE_ADD_CHAREFFECT", list [0x007714E0 + 0x2A *
 * 4], next +0xC) with +0x64 = him, +0x68 his id, +0x69 the locator (0 = "mouth", table
 * 0x006B770C), +0x6A its kind (2 = smoke). Each frame 0x00176A80 puts it at the locator of
 * his own model (slot 0), sets +0x51 bit 0 (on) and runs +0x6A's handler from 0x005988FC,
 * which only says when it is off (2: while he swims; 0: unless a "cigShape" part shows).
 * Here: while a cigar is drawn on him his smoke effects run (one made the game's way when
 * he has none), else they are deleted the game's way (fx_free; the user 2026-12-04: "The
 * smoke from the cigar stays after unequipping it": setting +0x6A to 0 left the smoke
 * hanging there). The spawn keeps no pointer to the one it makes. */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <windows.h>    /* native Linux: src/compat/posix's (LONG, InterlockedExchange) */
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "outfit.h"
#include "photo_mode.h"
#include "settings.h"
#include "ui_text.h"

extern void sub_002B37D0(void);     /* attach_add_type */
extern void sub_00076AD0(void);     /* attach_remove */
extern void sub_00176470(void);     /* a character effect */
extern void sub_000F1950(void);     /* type 0x2A's destructor (cdecl, the effect): its kind's clean-up, then 0x000DA5E0 */

extern int conker_asset_status(const char *path);                   /* recomp_manual.c: -1 = no record */
extern int caff_assets_has(const char *rel);                        /* caff_redirect.c */
extern unsigned long long caff_assets_size(const char *rel);        /* caff_redirect.c */
extern int caff_bundle_fits(const char *name, uint32_t gpu_bytes);  /* caff_guard.c */

#define CHARS       0x0084A5F8u     /* -> character 0, the player */
#define LEVEL       0x007FA1F8u
#define ATT_HEAD    0x00847200u     /* the attachment list */
#define ATT_TYPES   0x0059BBD0u     /* (type - 1) * 8: parts, count */
#define ATT_NAMES   0x006A6108u     /* the attach models' names */
#define FX_LISTS    0x007714E0u
#define FX_CHAR     0x2Au
#define FX_SMOKE    2u
#define FX_DTORS    0x005906BCu     /* per effect type, 0x70 apart: +0 its destructor (0 = just freed) */
#define FX_BUSY     0x00771740u     /* the effects being walked now (count: the byte at 0x00771758) */
#define FX_NO_FREE  0x008472BDu     /* set: the destructors free nothing (the game's own rule) */
#define LEVEL_THRONE 0x18u          /* ThroneRoom: where he is crowned */
#define ITEM_SMG    0x09u           /* uzi */

static const struct {
    const char *word;               /* settings, outfits.txt, the console */
    const char *title;              /* the menu's (N_) */
    uint16_t type, model;           /* attachment type, its model */
    const char *model_name;
    int hat;
} s_acc[ACC_COUNT] = {
    { "gasmask", N_("Gas Mask"), 23, 0x42, "gasmask", 0 },
    { "minershelmet", N_("Miner's Helmet"), 60, 0x28, "effects_models_mine_helmet", 1 },
    { "wolfhat", N_("Wolf Hat"), 124, 0x5E, "effects_models_conker_ugga_hat", 1 },
    { "armyhelmet", N_("Army Helmet"), 35, 0x85, "effects_models_army_hat", 1 },
    { "cigar", N_("Cigar"), 68, 0x1D, "effects_models_conker_cigar", 0 },
    { "sunglasses", N_("Sunglasses"), 48, 0x79, "effects_models_matrix_sunglasses", 0 },
    { "crown", N_("Crown"), 62, 0x2B, "effects_models_conker_crown", 1 },
};

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

/* A call into the game: the registers given, the arguments pushed, a return address
 * pushed (popped by the callee); everything put back after. Returns eax. */
typedef struct { uint32_t eax, ecx, edx; } Regs;

static uint32_t game_call(void (*fn)(void), const Regs *r, const uint32_t *args, int n)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;
    uint32_t ret;
    for (int i = n - 1; i >= 0; i--) {
        g_esp -= 4;
        MEM32(g_esp) = args[i];
    }
    if (r) {
        g_eax = r->eax;
        g_ecx = r->ecx;
        g_edx = r->edx;
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;
    fn();
    ret = g_eax;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
    return ret;
}

const char *outfit_acc_word(int a)
{
    return a >= 0 && a < ACC_COUNT ? s_acc[a].word : NULL;
}

const char *outfit_acc_title(int a)
{
    return a >= 0 && a < ACC_COUNT ? s_acc[a].title : N_("None");
}

int outfit_acc_parse(const char *name)
{
    static const struct { const char *also; int a; } s_also[] = {
        { "mask", ACC_GASMASK }, { "helmet", ACC_MINER }, { "miner", ACC_MINER }, { "ugga", ACC_WOLFHAT },
        { "uggahat", ACC_WOLFHAT }, { "wolf", ACC_WOLFHAT }, { "army", ACC_ARMYHAT }, { "armyhat", ACC_ARMYHAT },
        { "glasses", ACC_SUNGLASSES }, { "shades", ACC_SUNGLASSES },
    };
    if (!name || !*name)
        return -1;
    for (int a = 0; a < ACC_COUNT; a++)
        if (!_stricmp(name, s_acc[a].word))
            return a;
    for (size_t k = 0; k < sizeof s_also / sizeof s_also[0]; k++)
        if (!_stricmp(name, s_also[k].also))
            return s_also[k].a;
    return -1;
}

int outfit_acc_is_hat(int a)
{
    return a >= 0 && a < ACC_COUNT && s_acc[a].hat;
}

static int acc_of_type(uint32_t type)
{
    for (int a = 0; a < ACC_COUNT; a++)
        if (s_acc[a].type == type)
            return a;
    return -1;
}

/* ---- The choices (settings.ini [game]; any thread) ---------------------------------- */

static volatile LONG s_read;            /* read once */
static volatile LONG s_hat = -1;        /* ACC_* of the hat worn, -1 none */
static volatile LONG s_cigar;           /* the other outfits' cigar */
static volatile LONG s_soldier_cigar = 1;
static volatile LONG s_gasmask, s_sunglasses;
static volatile LONG s_drawn = -1;      /* the outfit drawn (game thread's, for the rows) */

static int flag(const char *key, int def)
{
    const char *v = settings_get(key);
    return v && *v ? *v == '1' : def;
}

static void choices_read(void)
{
    const char *v, *e;
    if (InterlockedExchange(&s_read, 1))
        return;
    v = settings_get("outfit_hat");
    InterlockedExchange(&s_hat, v ? outfit_acc_parse(v) : -1);
    if (!outfit_acc_is_hat((int)s_hat))
        InterlockedExchange(&s_hat, -1);
    InterlockedExchange(&s_cigar, flag("outfit_cigar", 0));
    InterlockedExchange(&s_soldier_cigar, flag("outfit_soldier_cigar", 1));
    InterlockedExchange(&s_gasmask, flag("outfit_gasmask", 0));
    InterlockedExchange(&s_sunglasses, flag("outfit_sunglasses", 0));
    /* RECOMP_OUTFIT_ACC=<word>,<word>... (tests): those on (not saved), "none" = all off,
     * "nosoldiercigar" his own off, "unlockall" every piece unlocked (outfits.txt). */
    if ((e = getenv("RECOMP_OUTFIT_ACC")) != NULL) {
        char buf[200], *tok = buf;
        snprintf(buf, sizeof buf, "%s", e);
        InterlockedExchange(&s_hat, -1);
        InterlockedExchange(&s_cigar, 0);
        InterlockedExchange(&s_gasmask, 0);
        InterlockedExchange(&s_sunglasses, 0);
        for (char *p = buf;; p++) {
            const int end = !*p;
            int a;
            if (*p && *p != ',' && *p != ';' && *p != ' ')
                continue;
            *p = 0;
            if (!*tok) {
                if (end)
                    break;
                tok = p + 1;
                continue;
            }
            a = outfit_acc_parse(tok);
            if (outfit_acc_is_hat(a))
                InterlockedExchange(&s_hat, a);
            else if (a == ACC_CIGAR)
                InterlockedExchange(&s_cigar, 1);
            else if (a == ACC_GASMASK)
                InterlockedExchange(&s_gasmask, 1);
            else if (a == ACC_SUNGLASSES)
                InterlockedExchange(&s_sunglasses, 1);
            else if (!_stricmp(tok, "nosoldiercigar"))
                InterlockedExchange(&s_soldier_cigar, 0);
            else if (!_stricmp(tok, "unlockall"))      /* a test copy's outfits.txt gets them all */
                for (int k = 0; k < ACC_COUNT; k++)
                    outfit_acc_unlock(k, "RECOMP_OUTFIT_ACC");
            if (end)
                break;
            tok = p + 1;
        }
        fprintf(stderr, "[ACC] RECOMP_OUTFIT_ACC: %s\n", e);
    }
}

static int save_flag(const char *key, LONG v)
{
    return settings_set(key, v ? "1" : "0");
}

/* His head is The One's: picked (now, before its model is built) or the story's on Story (decision 29). */
static int head_is_the_one(void)
{
    const int h = outfit_get_part(OUTFIT_PART_HEAD);
    return h == OUTFIT_THE_ONE || (h == OUTFIT_GAME && outfit_drawn() == OUTFIT_THE_ONE);
}

int outfit_acc_hat(void)
{
    choices_read();
    return (int)s_hat;
}

int outfit_acc_set_hat(int a)
{
    choices_read();
    if (a >= 0 && !outfit_acc_is_hat(a))
        return 0;
    InterlockedExchange(&s_hat, a);
    fprintf(stderr, "[ACC] hat: %s\n", a >= 0 ? s_acc[a].word : "none");
    return settings_set("outfit_hat", a >= 0 ? s_acc[a].word : "none");
}

static int soldier_drawn(void)
{
    return (int)s_drawn == OUTFIT_SOLDIER;
}

int outfit_acc_on(int a)
{
    choices_read();
    if (outfit_acc_is_hat(a))
        return (int)s_hat == a;
    switch (a) {
    case ACC_CIGAR:
        return soldier_drawn() ? (int)s_soldier_cigar : (int)s_cigar;
    case ACC_GASMASK:
        return s_gasmask && !(soldier_drawn() && s_soldier_cigar);  /* his cigar wins on him */
    case ACC_SUNGLASSES:
        return outfit_acc_glasses() != 0;
    default:
        return 0;
    }
}

int outfit_acc_set(int a, int on)
{
    choices_read();
    on = on != 0;
    if (outfit_acc_is_hat(a))
        return outfit_acc_set_hat(on ? a : (int)s_hat == a ? -1 : (int)s_hat);
    switch (a) {
    case ACC_CIGAR:
        if (soldier_drawn()) {
            InterlockedExchange(&s_soldier_cigar, on);
            save_flag("outfit_soldier_cigar", on);
        } else {
            InterlockedExchange(&s_cigar, on);
            save_flag("outfit_cigar", on);
        }
        if (on && !soldier_drawn() && s_gasmask) {
            InterlockedExchange(&s_gasmask, 0);
            save_flag("outfit_gasmask", 0);
        }
        break;
    case ACC_GASMASK:
        InterlockedExchange(&s_gasmask, on);
        save_flag("outfit_gasmask", on);
        if (on && head_is_the_one())  /* his head is Sunglasses 1: off, so Default (decision 29) */
            outfit_pick_part(OUTFIT_PART_HEAD, OUTFIT_DEFAULT);
        if (on) {                       /* not with the cigar or the sunglasses (decision 14) */
            if (s_cigar) {
                InterlockedExchange(&s_cigar, 0);
                save_flag("outfit_cigar", 0);
            }
            if (s_sunglasses) {
                InterlockedExchange(&s_sunglasses, 0);
                save_flag("outfit_sunglasses", 0);
            }
            if (soldier_drawn() && s_soldier_cigar) {
                InterlockedExchange(&s_soldier_cigar, 0);
                save_flag("outfit_soldier_cigar", 0);
            }
        }
        break;
    case ACC_SUNGLASSES:                /* on = option 2, our pair (the console's on / off) */
        return outfit_acc_set_glasses(on ? 2 : 0);
    default:
        return 0;
    }
    fprintf(stderr, "[ACC] %s %s (hat %s, cigar %d, soldier's cigar %d, gas mask %d, sunglasses %d)\n",
            s_acc[a].word, on ? "on" : "off", (int)s_hat >= 0 ? s_acc[s_hat].word : "none", (int)s_cigar,
            (int)s_soldier_cigar, (int)s_gasmask, (int)s_sunglasses);
    return 1;
}

/* The Sunglasses row: Off / 1 / 2 (decision 29, the user 2026-12-05: "Off being no sunglasses, 1 being
 * the same as The One's head, and 2 being our current sunglasses selection"). 1 is The One's head with
 * his goggles, so it is read from the head drawn (the story's too) and set by picking that head; only
 * our pair (2) is kept, `outfit_sunglasses`. Both follow the sunglasses' rules (not with the gas mask). */
int outfit_acc_glasses(void)
{
    choices_read();
    if (head_is_the_one())
        return 1;
    return s_sunglasses ? 2 : 0;
}

int outfit_acc_set_glasses(int v)
{
    choices_read();
    if (v < 0 || v > 2)
        return 0;
    if (v == 1) {                       /* "Switching to sunglasses 1 ... changes head to the one" */
        if (!head_is_the_one())
            outfit_pick_part(OUTFIT_PART_HEAD, OUTFIT_THE_ONE);     /* clears ours and the gas mask */
        else
            outfit_acc_the_one_picked();
    } else {
        if (head_is_the_one())   /* "... changed from 1 to 2 or off, head option switches to Default" */
            outfit_pick_part(OUTFIT_PART_HEAD, OUTFIT_DEFAULT);
        InterlockedExchange(&s_sunglasses, v == 2);
        save_flag("outfit_sunglasses", v == 2);
        if (v == 2 && s_gasmask) {
            InterlockedExchange(&s_gasmask, 0);
            save_flag("outfit_gasmask", 0);
        }
    }
    fprintf(stderr, "[ACC] sunglasses %d (hat %s, gas mask %d, our pair %d)\n", v,
            (int)s_hat >= 0 ? s_acc[s_hat].word : "none", (int)s_gasmask, (int)s_sunglasses);
    return 1;
}

/* The One's head picked (the Head or Outfit row, Sunglasses 1): it is Sunglasses 1, so our pair is
 * replaced and the gas mask comes off (the sunglasses' rule). */
void outfit_acc_the_one_picked(void)
{
    choices_read();
    if (s_sunglasses) {
        InterlockedExchange(&s_sunglasses, 0);
        save_flag("outfit_sunglasses", 0);
    }
    if (s_gasmask) {
        InterlockedExchange(&s_gasmask, 0);
        save_flag("outfit_gasmask", 0);
    }
    fprintf(stderr, "[ACC] The One's head: Sunglasses 1 (our pair and the gas mask off)\n");
}

void outfit_acc_soldier_picked(void)
{
    choices_read();
    if (!s_soldier_cigar) {
        InterlockedExchange(&s_soldier_cigar, 1);
        save_flag("outfit_soldier_cigar", 1);
        fprintf(stderr, "[ACC] the Soldier picked: his cigar on\n");
    }
}

int outfit_acc_drawn(void)
{
    return (int)s_drawn;
}

int outfit_acc_hats_fit(void)
{
    return (int)s_drawn != OUTFIT_HUNTER && (int)s_drawn != OUTFIT_SOLDIER;
}

int outfit_acc_glasses_fit(void)
{
    return (int)s_drawn != OUTFIT_THE_ONE;      /* his own goggles: ours poked through them */
}

/* ---- The game's side (game thread) ------------------------------------------------- */

static int s_tables = -1;               /* -1 not checked, else a bit per accessory whose type and model are as expected */
static uint32_t s_ours[ACC_COUNT];      /* our records on him */
static uint32_t s_game[ACC_COUNT];      /* the game's own record of each on him this frame */
static uint8_t s_show[ACC_COUNT];       /* drawn on him this frame (ours or the game's) */
static uint32_t s_refused[ACC_COUNT];   /* level | 0x10000: not hung there (not again); | 0x20000: trying there */
static volatile LONG s_active;          /* s_show is for him */
static uint8_t s_id;                    /* his id */
static int s_adding;                    /* our own attach_add_type */
static int s_soldier_cigar_shown;

static void str_of(uint32_t p, char *buf, int size)
{
    int i = 0;
    if (va_ok(p))
        for (; i < size - 1 && MEM8(p + (uint32_t)i); i++)
            buf[i] = (char)MEM8(p + (uint32_t)i);
    buf[i] = 0;
}

/* Each piece's type in the game's table as expected (its first part's model and that
 * model's name); a piece that isn't is never hung. */
static void tables_check(void)
{
    char nm[64];
    if (s_tables >= 0)
        return;
    s_tables = 0;
    for (int a = 0; a < ACC_COUNT; a++) {
        const uint32_t e = ATT_TYPES + (uint32_t)(s_acc[a].type - 1u) * 8u, parts = MEM32(e);
        if (!va_ok(parts) || MEM8(e + 4u) < 1u || MEM16(parts) != s_acc[a].model) {
            fprintf(stderr, "[ACC] %s: attachment type %u isn't the expected one: never hung\n", s_acc[a].word,
                    s_acc[a].type);
            continue;
        }
        str_of(MEM32(ATT_NAMES + s_acc[a].model * 4u), nm, sizeof nm);
        if (_stricmp(nm, s_acc[a].model_name)) {
            fprintf(stderr, "[ACC] %s: model %X is \"%s\", not %s: never hung\n", s_acc[a].word, s_acc[a].model,
                    nm, s_acc[a].model_name);
            continue;
        }
        s_tables |= 1 << a;
    }
}

/* The record is in the list, his, of that type. */
static int rec_alive(uint32_t rec, uint8_t id, uint16_t type)
{
    uint32_t p = MEM32(ATT_HEAD);
    for (int n = 0; va_ok(p) && n < 4096; n++, p = MEM32(p + 0xE0u))
        if (p == rec)
            return MEM8(p) == id && MEM16(p + 0xAu) == type;
    return 0;
}

static void take_off(int a, const char *why)
{
    const uint32_t args[2] = { s_ours[a], 0 };
    if (!s_ours[a])
        return;
    if (rec_alive(s_ours[a], MEM8(s_ours[a]), s_acc[a].type))
        game_call(sub_00076AD0, NULL, args, 2);
    fprintf(stderr, "[ACC] %s off (%s)\n", s_acc[a].word, why);
    s_ours[a] = 0;
}

/* The model here: in the level's packages, or the cache's with room in the graphics
 * pool. 0 = not now (said once for this level). */
static int model_here(int a, uint32_t level)
{
    char path[160], rel[160], label[64];
    snprintf(rel, sizeof rel, "bfdmodel\\attach\\%s\\default.rbm", s_acc[a].model_name);
    snprintf(path, sizeof path, "aid\\%s", rel);
    if (conker_asset_status(path) != -1)
        return 1;                       /* the level has it (the guard checks its status) */
    if (!caff_assets_has(rel)) {
        fprintf(stderr, "[ACC] %s: neither level %02X nor the asset cache has %s\n", s_acc[a].word, level, path);
        return 0;
    }
    snprintf(label, sizeof label, "accessory %s", s_acc[a].word);
    if (!caff_bundle_fits(label, (uint32_t)caff_assets_size(rel)))
        return 0;
    return 1;
}

static void put_on(uint32_t c, int a, uint32_t level)
{
    static int s_wait[ACC_COUNT], s_tries[ACC_COUNT];
    const uint32_t args[6] = { c, s_acc[a].type, 0x3F800000u, 0, 0, 0 };
    uint32_t rec;
    if (s_refused[a] == (level | 0x10000u))
        return;
    if (s_refused[a] != (level | 0x20000u)) {   /* a new level (or after a hang): tries afresh */
        s_tries[a] = 0;
        s_wait[a] = 0;
        s_refused[a] = (level | 0x20000u);
    }
    if (s_wait[a] > 0) {
        s_wait[a]--;
        return;
    }
    if (!model_here(a, level)) {
        s_refused[a] = (level | 0x10000u);      /* not in this level (said why) */
        return;
    }
    s_adding = 1;
    rec = game_call(sub_002B37D0, NULL, args, 6);
    s_adding = 0;
    if (!va_ok(rec) || !rec_alive(rec, MEM8(c + 0x10Bu), s_acc[a].type)) {
        /* His models still loading (0x002B21B0), or the model guard's no: again in a
         * second, five times. */
        if (++s_tries[a] >= 5) {
            fprintf(stderr, "[ACC] %s: the game didn't hang it in level %02X (record %08X): not again here\n",
                    s_acc[a].word, level, rec);
            s_refused[a] = (level | 0x10000u);
        }
        s_wait[a] = 60;
        return;
    }
    MEM8(rec + 0xCu) = 0;               /* its callback: none (looks only) */
    if (a == ACC_MINER) {
        /* The lamp's glow, the model's first part: the game's lamp callback (8, 0x00163B90)
         * hides it while its timer +0xB0 is 0 and lights it in the dark; ours has none, so
         * the glow is hidden here (a plain helmet, no glare in daylight). */
        const uint32_t ref = MEM32(rec + 0x54u), copy = MEM32(rec + 0x58u);
        const uint32_t data = va_ok(ref) ? MEM32(ref + 0x24u) : 0u, scene = va_ok(data) ? MEM32(data + 8u) : 0u;
        const uint32_t parts = va_ok(scene) ? MEM32(scene + 0x14u) : 0u;
        const uint32_t ents = va_ok(parts) ? MEM32(parts + 4u) : 0u, bits = va_ok(copy) ? MEM32(copy + 0xCu) : 0u;
        const uint32_t bit = va_ok(ents) ? MEM32(ents + 8u) : 0xFFFFu;
        if (va_ok(bits) && bit < 0x800u)
            MEM8(bits + (bit >> 3)) = (uint8_t)(MEM8(bits + (bit >> 3)) & ~(0x80u >> (bit & 7u)));
    }
    s_ours[a] = rec;
    fprintf(stderr, "[ACC] %s on (record %08X, model %X, bone %u, level %02X)\n", s_acc[a].word, rec,
            MEM16(rec + 2u), MEM16(rec + 4u), level);
}

/* ---- The cigar's smoke -------------------------------------------------------------- */

#define MAX_SMOKE 8
static uint32_t s_muted[MAX_SMOKE];     /* his smoke effects set to 0 by us */
static int s_nmuted;
static uint32_t s_made;                 /* the one we made */
static int s_make_wait;                 /* frames before another try */

static int fx_alive(uint32_t o, uint32_t c)
{
    uint32_t p = MEM32(FX_LISTS + FX_CHAR * 4u);
    for (int n = 0; va_ok(p) && n < 4096; n++, p = MEM32(p + 0xCu))
        if (p == o)
            return MEM32(o + 0x64u) == c;
    return 0;
}

static int smoking(uint32_t c)
{
    uint32_t o = MEM32(FX_LISTS + FX_CHAR * 4u);
    for (int n = 0; va_ok(o) && n < 4096; n++, o = MEM32(o + 0xCu))
        if (MEM32(o + 0x64u) == c && MEM8(o + 0x6Au) == FX_SMOKE)
            return 1;
    return 0;
}

/* One character effect deleted as the game deletes its effects (0x001C1B40): out of the list
 * of those being walked, then its type's destructor (type 0x2A: its kind's clean-up, then the
 * free list). 1 = gone. */
static int fx_free(uint32_t o)
{
    const int busy = (int)(int8_t)MEM8(0x00771758u);
    if (MEM32(o) != FX_CHAR || MEM32(FX_DTORS + FX_CHAR * 0x70u) != 0x000F1950u || MEM8(FX_NO_FREE))
        return 0;
    for (int i = 0; i < busy && i < 6; i++)
        if (MEM32(FX_BUSY + (uint32_t)i * 4u) == o)
            MEM32(FX_BUSY + (uint32_t)i * 4u) = MEM32(o + 0xCu);
    {
        const uint32_t a[1] = { o };
        game_call(sub_000F1950, NULL, a, 1);
    }
    return MEM32(o) != FX_CHAR;     /* moved to the free list (type 1) */
}

static void smoke(uint32_t c, int on)
{
    if (!on) {
        /* Deleted, not muted: a muted one (+0x6A = 0) left its smoke hanging in the air. */
        for (int pass = 0; pass < MAX_SMOKE; pass++) {
            uint32_t o = MEM32(FX_LISTS + FX_CHAR * 4u), hit = 0;
            for (int n = 0; va_ok(o) && n < 4096; n++, o = MEM32(o + 0xCu))
                if (MEM32(o + 0x64u) == c && MEM8(o + 0x6Au) == FX_SMOKE) {
                    hit = o;
                    break;
                }
            if (!hit)
                break;
            if (!fx_free(hit)) {        /* the game frees nothing now: muted as before */
                MEM8(hit + 0x6Au) = 0;
                if (s_nmuted < MAX_SMOKE)
                    s_muted[s_nmuted++] = hit;
                fprintf(stderr, "[ACC] the cigar's smoke muted (effect %08X: not freed now)\n", hit);
                continue;
            }
            if (hit == s_made)
                s_made = 0;
            fprintf(stderr, "[ACC] the cigar's smoke off (effect %08X deleted)\n", hit);
        }
        return;
    }
    if (s_nmuted) {
        int back = 0;
        for (int i = 0; i < s_nmuted; i++)
            if (fx_alive(s_muted[i], c) && MEM8(s_muted[i] + 0x6Au) == 0) {
                MEM8(s_muted[i] + 0x6Au) = FX_SMOKE;
                back++;
            }
        fprintf(stderr, "[ACC] the cigar's smoke back (%d of %d)\n", back, s_nmuted);
        s_nmuted = 0;
    }
    if (smoking(c))
        return;
    if (s_make_wait > 0) {
        s_make_wait--;
        return;
    }
    {
        /* As War Conker's spawn makes it: the mouth locator, smoke. */
        const uint32_t args[3] = { 300, 0x41400000u, 0xFF };
        Regs r = { 0, 8, 0 };
        const uint32_t o = game_call(sub_00176470, &r, args, 3);
        if (!va_ok(o)) {
            s_make_wait = 120;
            fprintf(stderr, "[ACC] the cigar's smoke: no effect made (the game's list full?)\n");
            return;
        }
        MEM32(o + 0x64u) = c;
        MEM8(o + 0x68u) = MEM8(c + 0x10Bu);
        MEM8(o + 0x69u) = 0;            /* "mouth" */
        MEM8(o + 0x6Au) = FX_SMOKE;
        MEM8(o + 0x6Bu) = 0;
        s_made = o;
        fprintf(stderr, "[ACC] the cigar's smoke made (effect %08X)\n", o);
    }
}

void outfit_acc_char_removed(uint32_t c)
{
    (void)c;
    s_nmuted = 0;
    s_made = 0;
    memset(s_ours, 0, sizeof s_ours);   /* his records go with him */
    InterlockedExchange(&s_active, 0);
}

/* ---- Once a frame ------------------------------------------------------------------- */

static void unlocks_seen(uint32_t c, uint32_t level)
{
    char why[64];
    for (int a = 0; a < ACC_COUNT; a++) {
        if (!s_game[a] || a == ACC_CIGAR || outfit_acc_unlocked(a))
            continue;               /* the cigar: the SMG's rule below */
        if (a == ACC_CROWN && level != LEVEL_THRONE)
            continue;               /* crowned at the end, not the front end's */
        snprintf(why, sizeof why, "worn in level %02X", level);
        outfit_acc_unlock(a, why);
    }
    /* The cigar: the SMG out in It's War (the user's rule: "the SMG taken at its context pad"). */
    if (!outfit_acc_unlocked(ACC_CIGAR)) {
        const uint32_t type = MEM32(c + 0x68u), aim = MEM32(c + 0x568u);
        if (type >= 0x111u && type <= 0x113u && va_ok(aim) && MEM32(aim + 0x1F8u) == 2u
            && (MEM32(aim + 0xA0u) & 0x7Fu) == ITEM_SMG) {
            snprintf(why, sizeof why, "the SMG out in level %02X", level);
            outfit_acc_unlock(ACC_CIGAR, why);
        }
    }
}

void outfit_acc_frame(uint32_t c)
{
    const uint32_t player = MEM32(CHARS), level = MEM32(LEVEL);
    int want[ACC_COUNT], drawn, soldier, story, gas, game_hat = 0;
    uint8_t id;

    tables_check();
    choices_read();
    if (!c) {
        /* Not Conker in his outfits now (the bat, the Vault suit, a match): ours off him. */
        for (int a = 0; a < ACC_COUNT; a++)
            if (s_ours[a] && va_ok(player))
                take_off(a, "he isn't Conker in his outfits now");
        memset(s_ours, 0, sizeof s_ours);
        InterlockedExchange(&s_active, 0);
        InterlockedExchange(&s_drawn, -1);
        s_soldier_cigar_shown = 0;
        return;
    }
    id = MEM8(c + 0x10Bu);
    drawn = outfit_drawn();
    InterlockedExchange(&s_drawn, drawn);
    soldier = drawn == OUTFIT_SOLDIER;
    story = outfit_head_story();        /* step 5: the head follows the chapter, its pieces too */

    /* Ours still on him; the game's own. */
    for (int a = 0; a < ACC_COUNT; a++)
        if (s_ours[a] && !rec_alive(s_ours[a], id, s_acc[a].type))
            s_ours[a] = 0;              /* gone with a level change or a remove-by-type */
    memset(s_game, 0, sizeof s_game);
    {
        uint32_t p = MEM32(ATT_HEAD);
        for (int n = 0; va_ok(p) && n < 4096; n++, p = MEM32(p + 0xE0u)) {
            const int a = MEM8(p) == id ? acc_of_type(MEM16(p + 0xAu)) : -1;
            if (a >= 0 && p != s_ours[a])
                s_game[a] = p;
        }
    }
    unlocks_seen(c, level);

    /* What the player has on (decisions 14, 16, 19). */
    gas = s_gasmask && !(soldier && s_soldier_cigar) && outfit_acc_unlocked(ACC_GASMASK);
    for (int a = 0; a < ACC_COUNT; a++) {
        want[a] = outfit_acc_unlocked(a) && (s_tables >> a & 1);
        if (s_acc[a].hat)
            want[a] = want[a] && (int)s_hat == a && drawn != OUTFIT_HUNTER && !soldier;
        game_hat |= s_acc[a].hat && s_game[a];
    }
    want[ACC_GASMASK] = want[ACC_GASMASK] && gas;
    want[ACC_SUNGLASSES] = want[ACC_SUNGLASSES] && s_sunglasses && !gas && drawn != OUTFIT_THE_ONE;
    want[ACC_CIGAR] = want[ACC_CIGAR] && !soldier && s_cigar && !gas;

    /* What is drawn: with Story the game's own pieces and ours that don't clash with
     * them; else only the player's (decision 15). */
    for (int a = 0; a < ACC_COUNT; a++) {
        int show = want[a];
        if (story) {
            if (s_game[a])
                show = 1;
            else if ((s_acc[a].hat && game_hat)
                     || ((a == ACC_SUNGLASSES || a == ACC_CIGAR) && s_game[ACC_GASMASK])
                     || (a == ACC_GASMASK && (s_game[ACC_SUNGLASSES] || s_game[ACC_CIGAR])))
                show = 0;
        }
        s_show[a] = (uint8_t)show;
    }
    s_soldier_cigar_shown = soldier && s_soldier_cigar && !s_show[ACC_GASMASK];
    s_id = id;
    InterlockedExchange(&s_active, 1);

    /* Ours on where one is drawn and the game has none. */
    for (int a = 0; a < ACC_COUNT; a++) {
        const int need = s_show[a] && !s_game[a];
        const uint32_t was = s_ours[a];
        if (need && !s_ours[a])
            put_on(c, a, level);
        else if (!need && s_ours[a])
            take_off(a, s_game[a] ? "the game's own is on" : want[a] ? "steps aside for a story piece" : "not chosen now");
        /* In photo mode the world stands still and nothing places the piece: his ears gone, no hat, his eyes showing
         * through the back of his head (seen 2026-12-25). One frame on by itself (to-do 517). */
        if (s_ours[a] != was && photo_active())
            photo_ask_step();
    }

    /* The smoke while a cigar is drawn (decision 18). */
    smoke(c, s_soldier_cigar_shown || s_show[ACC_CIGAR]);
}

int outfit_acc_soldier_cigar_shown(void)
{
    return s_soldier_cigar_shown;
}


/* The sunglasses over his eyes (the user 2026-12-04: "Move over his eyes"). The angular pair
 * sits on the brow of every outfit's head. The attachment draw (0x000780E0 -> 0x00077F70)
 * places a record without a matrix buffer of its own (+0x60 = 0, as ours) at his bone's
 * skin matrix, [char+0x3C8] + bone * 64 (row vectors: rows 0-2 the axes, 0.5 long at his
 * size, row 3 the place), so for our sunglasses' draw that matrix is moved along its own
 * axes and put back after (as the stump fix and Big Head move a matrix for one draw).
 * The offset by outfit; `outfit glasses <x> <y> <z>` (console) tries others. */
static float s_glasses_try[10];
static int s_glasses_tried;
static uint32_t s_moved_m;
static uint32_t s_moved_saved[16];

/* off[0..2] along his head bone's axes (x, y up, z), off[3] the size (1 = the model's), off[4..6]
 * turns about x, y, z (degrees), off[7..9] the point the size and turns are about (the pair's
 * middle, in the head bone's units). */
static void glasses_offset(int drawn, float off[10])
{
    if (s_glasses_tried) {
        memcpy(off, s_glasses_try, sizeof s_glasses_try);
        return;
    }
    off[3] = 1.0f;
    off[4] = off[5] = off[6] = off[7] = off[8] = off[9] = 0.0f;
    /* The head bone's rows: x sideways, y up, z forward (seen 2026-12-04 in frozen front and
     * side shots: z +6 out in front, -6 into his head; a turn about z rolled them). Centred and
     * 12 down (the user: "I'd say its acceptable"; x 2 had them off centre, into his left eye);
     * 3 forward: the lenses just in front of his eyes, the arms back to his ears (the user on 6:
     * "from your side shot its too far forward"; 2 touched his eye, 4 stood out). */
    (void)drawn;
    off[0] = 0.0f;
    off[1] = -12.0f;
    off[2] = 3.0f;
}

void outfit_acc_glasses_try(const float v[10])
{
    memcpy(s_glasses_try, v, sizeof s_glasses_try);
    if (!(s_glasses_try[3] > 0.1f && s_glasses_try[3] < 4.0f))
        s_glasses_try[3] = 1.0f;
    s_glasses_tried = 1;
}

/* out = x * y (3x3). */
static void mul3(float out[3][3], const float x[3][3], const float y[3][3])
{
    float o[3][3];
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            o[i][k] = x[i][0] * y[0][k] + x[i][1] * y[1][k] + x[i][2] * y[2][k];
    memcpy(out, o, sizeof o);
}

int outfit_acc_draw_begin(uint32_t rec)
{
    const uint32_t c = MEM32(CHARS);
    uint32_t m;
    float off[10], t[3], r[3][3], a[3][3], q[3];
    if (s_moved_m || !s_active || !rec || rec != s_ours[ACC_SUNGLASSES] || !va_ok(c)
        || MEM8(c + 0x10Bu) != MEM8(rec) || MEM32(rec + 0x60u) || MEM8(c + 0xA1u) == 5u)
        return 0;
    glasses_offset((int)s_drawn, off);
    if (off[0] == 0.0f && off[1] == 0.0f && off[2] == 0.0f && off[3] == 1.0f && off[4] == 0.0f
        && off[5] == 0.0f && off[6] == 0.0f)
        return 0;
    m = MEM32(c + 0x3C8u);
    if (!va_ok(m))
        return 0;
    m += (uint32_t)MEM16(rec + 4u) * 64u;
    for (int i = 0; i < 16; i++)
        s_moved_saved[i] = MEM32(m + (uint32_t)i * 4u);
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            memcpy(&r[i][k], &s_moved_saved[i * 4 + k], 4);
    for (int k = 0; k < 3; k++)
        memcpy(&t[k], &s_moved_saved[12 + k], 4);
    /* In the bone's own space (row vectors, v' = v * M): v -> (v - P) * A + P + off, A = the
     * size times the turns about x, y, z, so M' = A * R and t' = t + (P + off - P * A) * R: the
     * pair grows and turns about its own middle P, then moves. */
    {
        const float cx = cosf(off[4] * 0.01745329f), sx = sinf(off[4] * 0.01745329f);
        const float cy = cosf(off[5] * 0.01745329f), sy = sinf(off[5] * 0.01745329f);
        const float cz = cosf(off[6] * 0.01745329f), sz = sinf(off[6] * 0.01745329f);
        const float rx[3][3] = { { 1, 0, 0 }, { 0, cx, sx }, { 0, -sx, cx } };
        const float ry[3][3] = { { cy, 0, -sy }, { 0, 1, 0 }, { sy, 0, cy } };
        const float rz[3][3] = { { cz, sz, 0 }, { -sz, cz, 0 }, { 0, 0, 1 } };
        mul3(a, rx, ry);
        mul3(a, a, rz);
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 3; k++)
                a[i][k] *= off[3];
    }
    for (int k = 0; k < 3; k++)
        q[k] = off[7 + k] + off[k] - (off[7] * a[0][k] + off[8] * a[1][k] + off[9] * a[2][k]);
    for (int k = 0; k < 3; k++) {
        float v = t[k] + q[0] * r[0][k] + q[1] * r[1][k] + q[2] * r[2][k];
        uint32_t u;
        memcpy(&u, &v, 4);
        MEM32(m + 48u + (uint32_t)k * 4u) = u;
    }
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++) {
            float v = a[i][0] * r[0][k] + a[i][1] * r[1][k] + a[i][2] * r[2][k];
            uint32_t u;
            memcpy(&u, &v, 4);
            MEM32(m + (uint32_t)(i * 16 + k * 4)) = u;
        }
    s_moved_m = m;
    return 1;
}

void outfit_acc_draw_end(void)
{
    if (!s_moved_m)
        return;
    for (int i = 0; i < 16; i++)
        MEM32(s_moved_m + (uint32_t)i * 4u) = s_moved_saved[i];
    s_moved_m = 0;
}

int outfit_acc_hidden(uint32_t rec)
{
    int a;
    if (!s_active || !rec || MEM8(rec) != s_id)
        return 0;
    a = acc_of_type(MEM16(rec + 0xAu));
    return a >= 0 && rec != s_ours[a] && !s_show[a];
}

void outfit_acc_game_adds(uint32_t c, uint32_t type)
{
    const int a = acc_of_type(type);
    if (s_adding || a < 0 || !c || c != MEM32(CHARS) || !s_ours[a])
        return;
    take_off(a, "the game puts its own on");
}

void outfit_acc_state(char *out, int size)
{
    int k = 0;
    choices_read();
    k += snprintf(out + k, (size_t)(size - k), "accessories: hat %s, cigar %d, soldier's cigar %d, gas mask %d, "
                  "sunglasses %d (0 off, 1 The One's head, 2 ours); drawn:", (int)s_hat >= 0 ? s_acc[s_hat].word : "none",
                  (int)s_cigar, (int)s_soldier_cigar, (int)s_gasmask, outfit_acc_glasses());
    for (int a = 0; a < ACC_COUNT && k < size - 40; a++)
        if (s_active && s_show[a])
            k += snprintf(out + k, (size_t)(size - k), " %s(%s)", s_acc[a].word, s_ours[a] ? "ours" : "game's");
    if (k < size - 40 && s_soldier_cigar_shown)
        k += snprintf(out + k, (size_t)(size - k), " soldier's-own-cigar");
    if (k < size - 40 && s_active) {
        const uint32_t c = MEM32(CHARS);
        int smoke_n = 0;
        uint32_t o = MEM32(FX_LISTS + FX_CHAR * 4u);
        for (int n = 0; va_ok(o) && n < 4096; n++, o = MEM32(o + 0xCu))
            if (MEM32(o + 0x64u) == c && MEM8(o + 0x6Au) == FX_SMOKE)
                smoke_n++;
        k += snprintf(out + k, (size_t)(size - k), "; smoke effects %d", smoke_n);
    }
    if (k < size - 40)
        k += snprintf(out + k, (size_t)(size - k), "; unlocked:");
    for (int a = 0; a < ACC_COUNT && k < size - 20; a++)
        if (outfit_acc_unlocked(a))
            k += snprintf(out + k, (size_t)(size - k), " %s", s_acc[a].word);
}
