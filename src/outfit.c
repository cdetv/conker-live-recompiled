/* The outfit picker (to-do 59, docs/outfits.md). Step 1: the draw-only swap.
 *
 * How the game gives a character its look (Ghidra, 2026-12-04): the player's
 * setup (0x002B3200, ebp = the character) makes, for each of his models
 * ([c+0x511] of them, the model instances at +0x4B0), a copy of the model's
 * scene for him (+0x4C4: size 0x003ED030, ecx = scene; memory 0x002AF0E0(size,
 * file, line, -1), the game's debug malloc; filled by 0x000865C0(scene, copy),
 * which also finds its textures); then his animation controller from the
 * first model's "ndSkeleton" node (+0x3C4 its definition, +0x3C8 the handle:
 * the bone matrices, 64 bytes a joint), which 0x002B3510 (ecx = the character,
 * ebx = the handle) hands to every model: +0x4EC = that model's skeleton node,
 * and the handle written into the copy's data for it. So any copy whose
 * skeleton node holds the handle is posed by the same bones each frame.
 *
 * A model instance comes from 0x00086440 (eax = model id, edi = a type that
 * isn't it): the model's download node ([0x00847234] list, shared, counted),
 * or the stand-in 0x0075DB48 when the level's packages don't hold the model
 * (with edi = the model id it would load it instead, and a missing one halts
 * the game: never asked for here).
 *
 * The outfit: its instance, a copy of its scene made the same way, the
 * player's own controller handed to it (through slot 0 for the moment of the
 * call, as giacomozama's recomp does for multiplayer select models; the idea
 * only, this is our own code). It goes into his drawn slot only for his draws
 * (char_render_pass 0x0007FB00, every pass: opaque, fur, shadows ...): the
 * game reads slot 0 outside the draw too (the camera's height, effects'
 * locators), so between draws it keeps his own model. His parts' shown bits
 * (copy +0xC, by name: an ear shot off) are copied over by name before each
 * draw. All of Conker's outfits share his skeleton and animation list
 * (0x0071F990, r3), so his bones pose any of them.
 *
 * Built at the frame's start (never inside the draw: 0x00086440 may wait on
 * the loader), again after every respawn or level load (a new controller);
 * the copy is freed (0x003E7080) the frame after the game removes him.
 *
 * Step 2 (any outfit in any level): a model the level hasn't got comes from
 * the carved cache (load_model), into the graphics pool, which is 16 MB
 * bigger for it (recomp_manual.c "A bigger graphics pool").
 *
 * Step 3 (the menu, outfit_menu.c): the pick saved in settings.ini ([game]
 * outfit, read at the first frame), and the unlocks: <save dir>\outfits.txt,
 * shared by every save and kept for good, filled the moment the game puts him
 * in an outfit (outfit_frame) and from the saves' progress
 * (outfit_unlocks_from_saves).
 *
 * Step 4 (the accessories, outfit_acc.c): outfit_frame ends with
 * outfit_acc_frame (the pieces, the cigar's smoke); outfits.txt keeps the
 * accessories' unlocks too (bits ACC_BIT + a); the Soldier's own cigar (his
 * model's _PART_CIGAR) is hidden for his draw when turned off (outfit_draw_begin). */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <windows.h>    /* native Linux: src/compat/posix's (LONG, InterlockedExchange) */
#endif
#include <intrin.h>     /* _WriteBarrier (native Linux: src/compat/posix's) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>     /* lrintf (eyes_follow) */

#include "recomp_types.h"
#include "warp.h"
#include "outfit.h"
#include "settings.h"
#include "menu_layout.h"
#include "edit_save.h"
#include "ui_text.h"
#include "debug_tools.h"    /* conker_Peek (research dumps) */

extern void sub_00086440(void);     /* model instance: eax = model id, edi = another type */
extern void sub_003ED030(void);     /* a scene copy's size: ecx = the scene */
extern void sub_002AF0E0(void);     /* debug malloc (size, file, line, -1), cdecl */
extern void sub_000865C0(void);     /* fill a scene copy (scene, copy), cdecl */
extern void sub_002B3510(void);     /* hand the controller to each model: ecx = char, ebx = handle */
extern void sub_003E7080(void);     /* free (ptr), cdecl */
extern void sub_003F9110(void);     /* a copy's texture-animated layers into a list: (model data, copy), ebx = where */
extern void sub_003F9880(void);     /* one of them by object and layer name (see eye_layers) */
extern void (*recomp_lookup(uint32_t xbox_va))(void);

extern int conker_asset_status(const char *path);           /* recomp_manual.c: -1 = no record */
extern int caff_assets_has(const char *rel);                /* caff_redirect.c */
extern unsigned long long caff_assets_size(const char *rel); /* caff_redirect.c */
extern int caff_bundle_fits(const char *name, uint32_t gpu_bytes);  /* caff_guard.c */

#define CHARS       0x0084A5F8u     /* -> character 0, the player (0x6D0 each) */
#define LEVEL       0x007FA1F8u
#define MULTI       0x007819D5u     /* multiplayer match */
#define STAND_IN    0x0075DB48u     /* the instance a missing model gets */
#define MAX_SLOTS   5               /* the record's room: instances +0x4B0, copies +0x4C4 (Windy has 5) */

/* An outfit's files in the carved cache (below aid\; caff_cache.c's "outfit"
 * recipes): the model first, then the textures it asks for loose. */
static const char *const s_kit_soldier[] = {
    "bfdmodel\\characters\\ConkerWar\\default.rbm",
    "texture\\shared_background\\Cigar_Conker\\default.rba",
    "texture\\shared_background\\ConkerWar_Boot_Hat\\default.rba",
    "texture\\shared_background\\F_Conker_Main_War.1\\default.rba",
    "texture\\shared_background\\New_Conker_WBody\\default.rba",
    "texture\\shared_background\\Grunt_Main2\\default.rba", NULL,      /* his helmet */
};
static const char *const s_kit_hunter[] = {
    "bfdmodel\\characters\\ConkerHelsing\\default.rbm",
    "texture\\shared_background\\ConkerHelsing_Hair.1\\default.rba",
    "texture\\shared_background\\Conker_HelsingFace.1\\default.rba", NULL,
};
static const char *const s_kit_the_one[] = {
    "bfdmodel\\characters\\ConkerMatrix\\default.rbm", NULL,
};

static const struct {
    const char *name;               /* console word */
    const char *also[3];            /* other words for it */
    uint32_t model;                 /* model id (the names table 0x006A58F0) */
    const char *const *kit;         /* its files in the cache; NULL = always loaded */
} s_outfits[OUTFIT_COUNT] = {
    { "default", { "windy", "conker", "everyday" }, 0x000u, NULL },
    { "hunter", { "spooky", "helsing", "vampire" }, 0x114u, s_kit_hunter },
    { "soldier", { "war", NULL, NULL }, 0x111u, s_kit_soldier },
    { "theone", { "one", "heist", "matrix" }, 0x096u, s_kit_the_one },
};

/* Step 5: each part's outfit (OUTFIT_GAME = the chapter's); outfit_set sets all three. */
static volatile LONG s_part[OUTFIT_PART_COUNT] = { OUTFIT_GAME, OUTFIT_GAME, OUTFIT_GAME };
static volatile LONG s_suit;        /* W-1: the Vault suit picked (outfit_suit.c); the parts Story meanwhile */

#define EYE_LAYERS  4               /* the eyes' layers (s_eyes below): lids and pupils */
#define BITS_MAX    32              /* a copy's shown-bits bytes we keep (parts' bits < 256) */

/* An outfit's model built for him (one per outfit his parts use that isn't his own). */
typedef struct {
    uint32_t c;                     /* the character it was made for; 0 = none */
    uint32_t game_inst, handle;     /* his slot 0 instance and controller then */
    uint32_t level;
    uint32_t inst, copy, skel;      /* ours */
    int npairs;                     /* parts shared by name */
    uint16_t pair[64][2];           /* (his bit, ours) */
    uint8_t base[BITS_MAX];         /* our copy's shown bits as built (the masks start from them) */
    int nbytes;
    uint32_t eye_rec[EYE_LAYERS];   /* our copy's eye layers (eye_layers; 0 = not found) */
} Built;
static Built s_bt[OUTFIT_COUNT];

static uint32_t s_stale_copy[OUTFIT_COUNT];   /* copies to free at the next frame start */
static char s_pair_names[400];      /* the shared parts' names, for the log */
static struct {
    int on;                         /* refused here: not tried again until he or the level changes */
    uint32_t c, level;
} s_failed[OUTFIT_COUNT];

/* The runs of one char_render_pass (outfit_draw_runs): each a model and the parts it draws. */
#define ROLE_HEAD   (1 << OUTFIT_PART_HEAD)
#define ROLE_BODY   (1 << OUTFIT_PART_BODY)
#define ROLE_LEGS   (1 << OUTFIT_PART_LEGS)
#define ROLE_ALL    (ROLE_HEAD | ROLE_BODY | ROLE_LEGS)
#define MAX_RUNS    6               /* three parts' models and their extra passes */

/* His joints (conker-notes 2026-11-10: 29 joints; bit j = joint j): the thighs (3, 4), and the
 * legs from the thighs down (3, 4, 9, 10, 17, 18, 22, 23). */
#define J_THIGHS    ((1u << 3) | (1u << 4))
#define J_LEGS      (J_THIGHS | (1u << 9) | (1u << 10) | (1u << 17) | (1u << 18) | (1u << 22) | (1u << 23))
#define J_ALL       0x1FFFFFFFu
/* The waist of legs drawn under another outfit's top (the user 2026-12-05: the hunter's and The One's
 * belts showed through the soldier's jacket and the hoodie): his hips and lower spine (0, 1) narrowed
 * sideways round their own point for that run, so a pair of trousers' waistband and belt sits inside
 * the top instead of over it. Nothing is cut, so no hole opens. RECOMP_OUTFIT_WAIST=<joint mask hex>,
 * <factor> for research. */
#define J_WAIST     ((1u << 0) | (1u << 1))
#define WAIST_PULL  0.85f
/* The hunter's hips under his coat over other legs (decision 25): a pass of his legs part with his legs
 * folded, pushed back along the camera's view (FILL_PUSH) so they come out in front ("as if the shirt
 * was tucked into Conker's pants", the user). RECOMP_OUTFIT_WAIST=<mask>,<pull>,<tuck>,<push>. */
/* Since 2026-12-05 (night) the fills keep their own width (1.0): pulled in to 0.7 they still came through
 * the front of Default's shorts (the visible part hangs on his folded thighs, which the pull doesn't move)
 * and left see-through slivers between the fill and the coat's edge (the user: "the vampire hunter top
 * and the one top have parts that are transparent near the waste with the default pants"). The push below
 * tucks them in instead. */
#define TUCK_PULL   1.0f
/* The open coats' fills pushed back along the camera's view (fold_joints' `push`, world units) so the
 * other legs' waist in front of them wins wherever they meet: 2 left patches, 8 let a speck of his vest
 * through (close looks on the sunlit path, scripts/test/menus/outfit_waist.ps1). */
#define FILL_PUSH   4.0f

static struct {
    uint32_t c;                     /* 0 = nothing of ours this pass */
    int n, own;
    int att_run;                    /* the run that draws his attachments (one with no joints folded) */
    int outfit[MAX_RUNS];           /* the model of each run (OUTFIT_*) */
    int roles[MAX_RUNS];            /* the parts it draws (ROLE_*) */
    uint32_t fold[MAX_RUNS];        /* his joints folded for it (fold_joints) */
    uint8_t waist[MAX_RUNS];        /* its waist pulled in (J_WAIST): 1 legs under another outfit's top
                                       (WAIST_PULL), 2 the coats' fills (TUCK_PULL, FILL_PUSH); 0 none */
} s_runs;

static struct {
    uint32_t c, n;                  /* the character drawn, his slots (0: nothing swapped) */
    uint32_t inst[MAX_SLOTS], copy[MAX_SLOTS], skel[MAX_SLOTS];  /* his, to put back */
    uint32_t own_bits;              /* his own copy's bits changed for the run (put back after) */
    uint8_t own_saved[BITS_MAX];
    int own_nbytes;
    int extra;                      /* a run after the first */
} s_draw;

/* The console's hidden parts (research, step 5): words a part's name may hold. */
static char s_hide[8][32];
/* The console's collapsed joints (research, step 5): their skin matrices folded to the joint's
 * point while he draws, so what hangs on them disappears. Bit j = joint j (29 joints). */
static volatile LONG s_collapse;
static volatile LONG s_fills_off;    /* research (`outfit waist fills off`): the coats' fill passes left out */
static struct {
    uint32_t bones;
    int n;
    uint8_t joint[32];
    float saved[32][16];
} s_folded;
static int s_nhide;
static volatile LONG s_hide_gen;

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

/* A call into the game: the registers given, the arguments pushed, a return
 * address pushed (popped by the callee); everything put back after. Returns
 * eax. */
typedef struct { uint32_t eax, ecx, ebx, edi; } Regs;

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
        g_ebx = r->ebx;
        g_edi = r->edi;
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;
    fn();
    ret = g_eax;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
    return ret;
}

void outfit_set(int outfit)
{
    const int suit = outfit == OUTFIT_SUIT;
    if (suit || outfit < OUTFIT_GAME || outfit >= OUTFIT_COUNT)
        outfit = OUTFIT_GAME;           /* the suit: his parts Story under it (a scene shows him so) */
    for (int p = 0; p < OUTFIT_PART_COUNT; p++)
        InterlockedExchange(&s_part[p], outfit);
    InterlockedExchange(&s_suit, suit);
}

int outfit_get(void)
{
    const int h = (int)s_part[OUTFIT_PART_HEAD];
    if (s_suit)
        return OUTFIT_SUIT;
    for (int p = 1; p < OUTFIT_PART_COUNT; p++)
        if ((int)s_part[p] != h)
            return OUTFIT_CUSTOM;
    return h;
}

void outfit_set_part(int part, int outfit)
{
    if (part < 0 || part >= OUTFIT_PART_COUNT)
        return;
    if (outfit < OUTFIT_GAME || outfit >= OUTFIT_COUNT)
        outfit = OUTFIT_GAME;
    InterlockedExchange(&s_suit, 0);    /* a part picked: the suit comes off */
    InterlockedExchange(&s_part[part], outfit);
}

int outfit_get_part(int part)
{
    return part >= 0 && part < OUTFIT_PART_COUNT ? (int)s_part[part] : OUTFIT_GAME;
}

static const char *const s_part_word[OUTFIT_PART_COUNT] = { "head", "body", "legs" };
static const char *const s_part_title[OUTFIT_PART_COUNT] = { N_("Head"), N_("Body"), N_("Legs") };

int outfit_part_parse(const char *name)
{
    for (int p = 0; name && p < OUTFIT_PART_COUNT; p++)
        if (!_stricmp(name, s_part_word[p]))
            return p;
    return -1;
}

const char *outfit_part_word(int part)
{
    return part >= 0 && part < OUTFIT_PART_COUNT ? s_part_word[part] : "?";
}

const char *outfit_part_title(int part)
{
    return part >= 0 && part < OUTFIT_PART_COUNT ? s_part_title[part] : "?";
}

int outfit_parse(const char *name)
{
    if (!name || !*name)
        return -2;
    if (!_stricmp(name, "off") || !_stricmp(name, "game") || !_stricmp(name, "reset")
        || !_stricmp(name, "story"))
        return OUTFIT_GAME;
    if (!_stricmp(name, "suit") || !_stricmp(name, "vaultsuit") || !_stricmp(name, "vault"))
        return OUTFIT_SUIT;
    for (int i = 0; i < OUTFIT_COUNT; i++) {
        if (!_stricmp(name, s_outfits[i].name))
            return i;
        for (int k = 0; k < 3; k++)
            if (s_outfits[i].also[k] && !_stricmp(name, s_outfits[i].also[k]))
                return i;
    }
    return -2;
}

const char *outfit_name(int outfit)
{
    return outfit >= 0 && outfit < OUTFIT_COUNT ? s_outfits[outfit].name
         : outfit == OUTFIT_CUSTOM ? "custom" : outfit == OUTFIT_SUIT ? "suit" : "off";
}

/* ---- Step 3: the pick, the unlocks ----------------------------------------- */

/* settings.ini's words and the menu's names, OUTFIT_GAME first. His own clothes are
 * "Everyday" in the menu (the user 2026-12-05: "Can we change the outfit "Default" to
 * instead be titled "Everyday"?"); settings.ini keeps the word default (older files). */
static const char *const s_pick_word[OUTFIT_SUIT + 2] = {
    "story", "default", "hunter", "soldier", "theone", "custom", "suit",
};
static const char *const s_title[OUTFIT_SUIT + 2] = {
    N_("Story"), N_("Everyday"), N_("Vampire Hunter"), N_("Soldier"), N_("The One"), N_("Custom"),
    N_("Vault Suit"),
};

const char *outfit_title(int outfit)
{
    return outfit >= OUTFIT_GAME && outfit <= OUTFIT_SUIT ? s_title[outfit + 1] : s_title[0];
}

/* The three parts' lines in settings.ini, and the outfit line (custom while they differ). */
static int save_parts(void)
{
    static const char *const key[OUTFIT_PART_COUNT] = { "outfit_head", "outfit_body", "outfit_legs" };
    const int whole = outfit_get();
    int ok = settings_set("outfit", s_pick_word[whole + 1]);
    for (int p = 0; p < OUTFIT_PART_COUNT; p++)
        ok &= settings_set(key[p], s_pick_word[(int)s_part[p] + 1]);
    return ok;
}

int outfit_pick(int outfit)
{
    if (outfit < OUTFIT_GAME || (outfit >= OUTFIT_COUNT && outfit != OUTFIT_SUIT))
        return 0;
    outfit_set(outfit);                 /* Story or a whole outfit puts every part back (decision 24) */
    fprintf(stderr, "[OUTFIT] picked: %s\n", s_pick_word[outfit + 1]);
    if (outfit == OUTFIT_SOLDIER)
        outfit_acc_soldier_picked();    /* his cigar on with him (decision 13) */
    if (outfit == OUTFIT_THE_ONE)
        outfit_acc_the_one_picked();    /* his head is Sunglasses 1 (decision 29) */
    return save_parts();
}

int outfit_pick_part(int part, int outfit)
{
    if (part < 0 || part >= OUTFIT_PART_COUNT || outfit < OUTFIT_GAME || outfit >= OUTFIT_COUNT)
        return 0;
    outfit_set_part(part, outfit);
    fprintf(stderr, "[OUTFIT] picked: %s %s (the outfit now %s)\n", s_part_word[part],
            s_pick_word[outfit + 1], outfit_name(outfit_get()));
    if (part == OUTFIT_PART_HEAD && outfit == OUTFIT_SOLDIER)
        outfit_acc_soldier_picked();    /* his cigar is on his head */
    if (part == OUTFIT_PART_HEAD && outfit == OUTFIT_THE_ONE)
        outfit_acc_the_one_picked();    /* his head is Sunglasses 1 (decision 29) */
    return save_parts();
}

/* The unlocks: bit k = OUTFIT_k (Default always; OUTFIT_SUIT the Vault suit), bit ACC_BIT + a =
 * accessory a. */
#define ACC_BIT     8
#define UNLOCK_BITS (ACC_BIT + ACC_COUNT)
static volatile LONG s_unlocked = 1 << OUTFIT_DEFAULT;
static volatile LONG s_unlocks_read;    /* the file read (once) */
static volatile LONG s_unlock_lock;     /* the file and s_why */
static char s_why[UNLOCK_BITS][96];     /* each unlock's line after its word */

/* The word outfits.txt keeps for a bit; NULL = not an unlock. */
static const char *bit_word(int b)
{
    if ((b > OUTFIT_DEFAULT && b < OUTFIT_COUNT) || b == OUTFIT_SUIT)
        return s_pick_word[b + 1];
    if (b >= ACC_BIT && b < UNLOCK_BITS)
        return outfit_acc_word(b - ACC_BIT);
    return NULL;
}

static void unlock_lock(void)
{
    while (InterlockedCompareExchange(&s_unlock_lock, 1, 0))
        Sleep(0);
}

static void unlock_unlock(void)
{
    InterlockedExchange(&s_unlock_lock, 0);
}

static FILE *unlocks_open(const char *mode)
{
    char path[600];
    snprintf(path, sizeof path, "%s\\outfits.txt", settings_save_dir() ? settings_save_dir() : ".");
#ifdef _WIN32
    {
        WCHAR w[600], wm[8];
        if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 600)
            || !MultiByteToWideChar(CP_UTF8, 0, mode, -1, wm, 8))
            return NULL;
        return _wfopen(w, wm);
    }
#else
    for (char *p = path; *p; p++)       /* the toolkit's narrow calls take '\\'; fopen doesn't */
        if (*p == '\\')
            *p = '/';
    return fopen(path, mode);
#endif
}

/* Under the lock: the file read once ("<word> <why>" a line, '#' comments). */
static void unlocks_read(void)
{
    char line[200];
    FILE *f;
    if (s_unlocks_read)
        return;
    s_unlocks_read = 1;
    f = unlocks_open("rb");
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        char *e = line + strlen(line);
        while (e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '))
            *--e = 0;
        if (line[0] == '#' || !line[0])
            continue;
        for (int b = 0; b < UNLOCK_BITS; b++) {
            const char *w = bit_word(b);
            const size_t n = w ? strlen(w) : 0;
            if (w && !_strnicmp(line, w, n) && (line[n] == ' ' || !line[n])) {
                InterlockedOr(&s_unlocked, 1 << b);
                snprintf(s_why[b], sizeof s_why[b], "%s", line[n] ? line + n + 1 : "");
            }
        }
    }
    fclose(f);
    {
        char got[200] = "";
        for (int b = 0; b < UNLOCK_BITS; b++)
            if (bit_word(b) && (s_unlocked & (1 << b)) && strlen(got) + strlen(bit_word(b)) + 2 < sizeof got) {
                strcat(got, " ");
                strcat(got, bit_word(b));
            }
        fprintf(stderr, "[OUTFIT] unlocks read:%s\n", got);
    }
}

/* Under the lock: the file written whole. */
static void unlocks_write(void)
{
    FILE *f = unlocks_open("wb");
    if (!f) {
        fprintf(stderr, "[OUTFIT] outfits.txt could not be written\n");
        return;
    }
    fputs("# The outfit picker's unlocks (to-do 59): shared by every save, kept for good.\n"
          "# One a line: the outfit or accessory, then when and why. Written by the game.\n", f);
    for (int b = 0; b < UNLOCK_BITS; b++)
        if (bit_word(b) && (s_unlocked & (1 << b)))
            fprintf(f, "%s %s\n", bit_word(b), s_why[b]);
    fclose(f);
}

static int bit_unlocked(int b)
{
    if (!s_unlocks_read) {
        unlock_lock();
        unlocks_read();
        unlock_unlock();
    }
    return (s_unlocked >> b) & 1;
}

/* 1 when it was locked until now (then written to the file, with why). */
static int unlock_bit(int b, const char *why)
{
    char stamp[32] = "";
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    if (!bit_word(b))
        return 0;
    unlock_lock();
    unlocks_read();
    if (s_unlocked & (1 << b)) {
        unlock_unlock();
        return 0;
    }
    InterlockedOr(&s_unlocked, 1 << b);
    if (tm)
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", tm);
    snprintf(s_why[b], sizeof s_why[b], "%s %s", stamp, why ? why : "");
    unlocks_write();
    unlock_unlock();
    fprintf(stderr, "[OUTFIT] unlocked: %s (%s)\n", bit_word(b), why ? why : "");
    return 1;
}

/* Lock bits [from, to) again; the file follows. */
static void lock_bits(int from, int to)
{
    unlock_lock();
    unlocks_read();
    for (int b = from; b < to; b++)
        if (bit_word(b)) {
            InterlockedAnd(&s_unlocked, ~(1 << b));
            s_why[b][0] = 0;
        }
    unlocks_write();
    unlock_unlock();
}

int outfit_unlocked(int outfit)
{
    if (outfit == OUTFIT_GAME || outfit == OUTFIT_DEFAULT)
        return 1;
    if (outfit < 0 || (outfit >= OUTFIT_COUNT && outfit != OUTFIT_SUIT))
        return 0;
    return bit_unlocked(outfit);
}

/* W-1 (the user 2026-12-07: "The suit unlocks after beating the game."): with the crown, whose
 * rule that is (Heist's "End Cutscene" reached in a save, or the crown seen on him in the throne
 * room), whichever way the crown came. */
static void suit_with_crown(void)
{
    if (outfit_acc_unlocked(ACC_CROWN) && !bit_unlocked(OUTFIT_SUIT))
        unlock_bit(OUTFIT_SUIT, "with the crown (the game beaten)");
}

/* The army helmet comes with the Soldier, the sunglasses with The One (docs/outfits.md
 * section 3, decision 12). */
static void unlock_with(int outfit, const char *why)
{
    char w[120];
    const int a = outfit == OUTFIT_SOLDIER ? ACC_ARMYHAT : outfit == OUTFIT_THE_ONE ? ACC_SUNGLASSES : -1;
    if (a < 0)
        return;
    snprintf(w, sizeof w, "with the %s (%s)", outfit_name(outfit), why ? why : "");
    unlock_bit(ACC_BIT + a, w);
}

int outfit_unlock(int outfit, const char *why)
{
    int got;
    if (outfit <= OUTFIT_DEFAULT || (outfit >= OUTFIT_COUNT && outfit != OUTFIT_SUIT))
        return 0;
    got = unlock_bit(outfit, why);
    unlock_with(outfit, why);           /* also when the outfit was unlocked before step 4 */
    return got;
}

void outfit_lock(int outfit)
{
    if (outfit == OUTFIT_GAME)
        lock_bits(OUTFIT_DEFAULT + 1, OUTFIT_SUIT + 1);     /* bit OUTFIT_CUSTOM has no word: skipped */
    else if ((outfit > OUTFIT_DEFAULT && outfit < OUTFIT_COUNT) || outfit == OUTFIT_SUIT)
        lock_bits(outfit, outfit + 1);
    fprintf(stderr, "[OUTFIT] locked: %s\n", outfit == OUTFIT_GAME ? "all" : outfit_name(outfit));
}

int outfit_acc_unlocked(int a)
{
    return a >= 0 && a < ACC_COUNT && bit_unlocked(ACC_BIT + a);
}

int outfit_acc_unlock(int a, const char *why)
{
    return a >= 0 && a < ACC_COUNT ? unlock_bit(ACC_BIT + a, why) : 0;
}

void outfit_acc_lock(int a)
{
    if (a < 0)
        lock_bits(ACC_BIT, UNLOCK_BITS);
    else if (a < ACC_COUNT)
        lock_bits(ACC_BIT + a, ACC_BIT + a + 1);
    fprintf(stderr, "[OUTFIT] locked: %s\n", a < 0 ? "all accessories" : outfit_acc_word(a));
}

int outfit_acc_any_unlocked(void)
{
    for (int a = 0; a < ACC_COUNT; a++)
        if (outfit_acc_unlocked(a))
            return 1;
    return 0;
}

/* The Chapters list's part number (from 1) of a chapter's part (from 1). */
static int global_part(int chapter, int part)
{
    int g = 1;
    for (int c = 0; c < chapter; c++)
        g += edit_save_parts(c);
    return g + part - 1;
}

int outfit_unlocks_from_saves(void)
{
    /* Each unlock (its bit), and the part a save must have reached (docs/outfits.md 3:
     * Spooky, It's War; Heist's "Enter The Vertex", the bank, not its first part). The
     * accessories (step 4; Claude's reading of the user's rules, the part after the
     * moment): the gas mask past Windy's "Poo Cabin" (Pruned), the miner's helmet at
     * Bat's Tower's "Clang's Lair" (the user's "Through the Clang's Domain"), the wolf hat
     * at Uga Buga's "Rock Solid" (worn into the club), the cigar past It's War's first
     * SMG (TNT), the crown at Heist's "End Cutscene" (the game beaten); the army helmet and
     * the sunglasses come with their outfits (unlock_with). */
    static const struct { int bit, chapter, part; } s_at[] = {
        { OUTFIT_HUNTER, 6, 1 }, { OUTFIT_SOLDIER, 7, 1 }, { OUTFIT_THE_ONE, 8, 2 },
        { ACC_BIT + ACC_GASMASK, 1, 3 }, { ACC_BIT + ACC_MINER, 2, 6 }, { ACC_BIT + ACC_WOLFHAT, 5, 5 },
        { ACC_BIT + ACC_CIGAR, 7, 3 }, { ACC_BIT + ACC_CROWN, 8, 4 },
        { OUTFIT_SUIT, 8, 4 },          /* W-1: the Vault suit, the game beaten (as the crown) */
    };
    const int n = menu_layout_saves(1);
    int got = 0;
    for (int i = 0; i < n; i++) {
        SaveInfo s;
        if (!menu_layout_save(i, &s) || !s.ok)
            continue;
        for (size_t k = 0; k < sizeof s_at / sizeof s_at[0]; k++) {
            char why[80];
            if (s.shown < global_part(s_at[k].chapter, s_at[k].part) || bit_unlocked(s_at[k].bit))
                continue;
            snprintf(why, sizeof why, "Game %d is past it (%s, part %d)", s.number,
                     edit_save_chapter_name(s_at[k].chapter), s_at[k].part);
            got += s_at[k].bit < OUTFIT_COUNT ? outfit_unlock(s_at[k].bit, why) : unlock_bit(s_at[k].bit, why);
        }
    }
    /* Outfits unlocked before step 4 bring their pieces now. */
    if (outfit_unlocked(OUTFIT_SOLDIER) && !outfit_acc_unlocked(ACC_ARMYHAT))
        unlock_with(OUTFIT_SOLDIER, "unlocked before");
    if (outfit_unlocked(OUTFIT_THE_ONE) && !outfit_acc_unlocked(ACC_SUNGLASSES))
        unlock_with(OUTFIT_THE_ONE, "unlocked before");
    suit_with_crown();                  /* a crown unlocked before W-1 brings the suit */
    return got;
}

/* The model name for a model id ("Conker", "ConkerWar" ...). */
static const char *model_name(uint32_t id, char *buf, int size)
{
    uint32_t p = id < 0x205u ? MEM32(0x006A58F0u + id * 4u) : 0u;
    int i = 0;
    if (va_ok(p))
        for (; i < size - 1 && MEM8(p + (uint32_t)i); i++)
            buf[i] = (char)MEM8(p + (uint32_t)i);
    buf[i] = 0;
    return buf;
}

/* Conker's own looks: the types the game spawns him as, by outfit. -1 = not
 * Conker in one of his outfits (the bat, the Vault suit, a frontend model). */
static int own_outfit(uint32_t type)
{
    if (type <= 2u)
        return OUTFIT_DEFAULT;
    if (type >= 0x114u && type <= 0x116u)
        return OUTFIT_HUNTER;
    if (type >= 0x111u && type <= 0x113u)
        return OUTFIT_SOLDIER;
    if (type == 0x96u)
        return OUTFIT_THE_ONE;
    return -1;
}

/* The player record, when he is Conker in one of his outfits in a story level. */
static uint32_t story_conker(void)
{
    uint32_t c = MEM32(CHARS);
    if (MEM8(MULTI) || !va_ok(c) || own_outfit(MEM32(c + 0x68u)) < 0)
        return 0;
    return c;
}

/* The scene of an instance; 0 = none. */
static uint32_t inst_scene(uint32_t inst)
{
    uint32_t data = va_ok(inst) ? MEM32(inst + 0x24u) : 0u;
    return va_ok(data) ? MEM32(data + 8u) : 0u;
}

static void copy_name(uint32_t p, char *buf, int size)
{
    int i = 0;
    if (va_ok(p))
        for (; i < size - 1 && MEM8(p + (uint32_t)i); i++)
            buf[i] = (char)MEM8(p + (uint32_t)i);
    buf[i] = 0;
}

/* The parts both models name alike: [scene+0x14] = a count, then 20-byte
 * entries (+0 the name, +8 the bit in a copy's [copy+0xC] bytes, 0x80 >> n). */
static void pair_parts(Built *bt, uint32_t his_scene, uint32_t our_scene)
{
    uint32_t a = va_ok(his_scene) ? MEM32(his_scene + 0x14u) : 0u;
    uint32_t b = va_ok(our_scene) ? MEM32(our_scene + 0x14u) : 0u;
    char na[64], nb[64];
    bt->npairs = 0;
    s_pair_names[0] = 0;
    if (!va_ok(a) || !va_ok(b))
        return;
    uint32_t ca = MEM32(a), cb = MEM32(b), ea = MEM32(a + 4u), eb = MEM32(b + 4u);
    if (ca > 256u || cb > 256u || !va_ok(ea) || !va_ok(eb))
        return;
    for (uint32_t j = 0; j < cb; j++) {
        copy_name(MEM32(eb + j * 20u), nb, sizeof nb);
        if (!nb[0])
            continue;
        for (uint32_t i = 0; i < ca; i++) {
            copy_name(MEM32(ea + i * 20u), na, sizeof na);
            if (_stricmp(na, nb))
                continue;
            if (bt->npairs < 64 && MEM32(ea + i * 20u + 8u) < 0x800u
                && MEM32(eb + j * 20u + 8u) < 0x800u) {
                bt->pair[bt->npairs][0] = (uint16_t)MEM32(ea + i * 20u + 8u);
                bt->pair[bt->npairs][1] = (uint16_t)MEM32(eb + j * 20u + 8u);
                bt->npairs++;
                if (strlen(s_pair_names) + strlen(nb) + 2 < sizeof s_pair_names) {
                    strcat(s_pair_names, " ");
                    strcat(s_pair_names, nb);
                }
            }
            break;
        }
    }
}

/* Our copy's shown bits: as built, then his own copy's by name (an ear shot off). */
static void mirror_parts(Built *bt, uint32_t his_copy)
{
    uint32_t from = va_ok(his_copy) ? MEM32(his_copy + 0xCu) : 0u;
    uint32_t to = va_ok(bt->copy) ? MEM32(bt->copy + 0xCu) : 0u;
    if (!va_ok(to))
        return;
    for (int i = 0; i < bt->nbytes; i++)
        MEM8(to + (uint32_t)i) = bt->base[i];
    if (!va_ok(from))
        return;
    for (int k = 0; k < bt->npairs; k++) {
        uint32_t hb = bt->pair[k][0], ob = bt->pair[k][1];
        int on = (MEM8(from + (hb >> 3)) & (0x80u >> (hb & 7u))) != 0;
        uint8_t v = MEM8(to + (ob >> 3));
        MEM8(to + (ob >> 3)) = (uint8_t)(on ? v | (0x80u >> (ob & 7u)) : v & ~(0x80u >> (ob & 7u)));
    }
}

/* ---- Step 5: which part of him a model's part is ---------------------------------
 * Each Conker model names its parts alike (conker-notes 2026-12-04): "|group1|_PART_UPPER"
 * with "_PART_UPPER|_PART_HEAD" (and the ears, the Soldier's cigar under it), "_BODY",
 * "_HANDS", "_NECK", and "_PART_LOWER". A part is drawn by the run that draws its role;
 * the upper half's own group by any run that draws the head or the body. A name none of
 * these (a part of one outfit only) is drawn with every part of its model and logged. */
typedef struct {
    uint32_t scene;
    int gen;                        /* s_hide_gen when made */
    int n;
    uint16_t bit[64];
    uint8_t role[64];               /* ROLE_* */
    uint8_t cigar[64];              /* the Soldier's cigar */
    uint64_t hidden;                /* bit k: part k hidden by the console */
    int nbytes;                     /* bytes the bits take */
    /* Pieces that go with another part than their bit says (step 5), pointed at that part's
     * bit for our runs (move_pieces / unmove_pieces). Each piece is an ndVisibility node (type
     * 7: +0x30 / +0x34 its range in the model's recording, +0x38 its part's bit); a node left
     * out skips every node under it, so the "_PART_UPPER" group's bit also opens the head and
     * the hands. (1) The upper half's own pieces: nodes of the group's bit with no part under
     * them, geometry of the group itself: The One's coat (his model has no _PART_BODY) -> the
     * body's bit (else the hands'). (A node list for the hunter's trousers was tried and
     * dropped: his trousers, belt and coat tails share nodes, one leg in each; they are split
     * by his joints instead, run_rules.) */
    int outfit;                     /* the model's outfit (OUTFIT_*) */
    int upper_bit, body_bit, legs_bit;  /* -1 none */
    int n_move;
    uint32_t move_node[16];
    uint8_t move_bit[16];
} PartMap;

static int name_role(const char *nm)
{
    if (strstr(nm, "_PART_HEAD"))
        return ROLE_HEAD;
    /* The neck with the Body (the user 2026-12-04: the hunter's head on his own clothes "leaves
     * a hole in his neck"): each body's neck piece fills its own collar (plain Conker's fur cone
     * under the hoodie); a head brought its collar ring, which didn't reach another's. */
    if (strstr(nm, "_PART_NECK"))
        return ROLE_BODY;
    if (strstr(nm, "_PART_BODY") || strstr(nm, "_PART_HANDS"))
        return ROLE_BODY;
    if (strstr(nm, "_PART_LOWER"))
        return ROLE_LEGS;
    if (strstr(nm, "_PART_UPPER"))
        return ROLE_HEAD | ROLE_BODY;
    return 0;
}

/* A node pointer that belongs to this model's tree (within 2 MB of its root, aligned). */
static int node_ok(uint32_t p, uint32_t root)
{
    return p && !(p & 3u) && va_ok(p) && (p > root ? p - root : root - p) < 0x200000u;
}

/* 1 when a type-7 node is somewhere under `node` (its children and their next ones). */
static int vis_below(uint32_t node, uint32_t root, int depth)
{
    for (uint32_t k = MEM32(node + 0x14u); node_ok(k, root) && depth < 24; k = MEM32(k + 0x18u))
        if (MEM16(k + 4u) == 7u || vis_below(k, root, depth + 1))
            return 1;
    return 0;
}

static void add_move(PartMap *m, uint32_t node, int bit)
{
    for (int i = 0; i < m->n_move; i++)
        if (m->move_node[i] == node)
            return;
    if (m->n_move < 16 && bit >= 0) {
        m->move_node[m->n_move] = node;
        m->move_bit[m->n_move++] = (uint8_t)bit;
    }
}

/* (1) The upper half's own pieces: type-7 nodes of its bit with no type-7 node under them. */
static void find_own(PartMap *m, uint32_t node, uint32_t root, int depth, int *visits)
{
    for (; node_ok(node, root) && depth < 24 && ++*visits < 2000; node = MEM32(node + 0x18u)) {
        if (MEM16(node + 4u) == 7u && (int)MEM32(node + 0x38u) == m->upper_bit && !vis_below(node, root, 0)) {
            add_move(m, node, m->body_bit);
            continue;
        }
        find_own(m, MEM32(node + 0x14u), root, depth + 1, visits);
    }
}

static uint32_t vis_find(uint32_t node, uint32_t root, uint32_t start, int depth);

static const PartMap *part_map(uint32_t scene, int outfit)
{
    static PartMap s_maps[6];
    static int s_next;
    const int gen = (int)s_hide_gen;
    PartMap *m = NULL;
    uint32_t t, e, cnt;
    char nm[64];

    if (!va_ok(scene))
        return NULL;
    for (int i = 0; i < 6; i++)
        if (s_maps[i].scene == scene) {
            m = &s_maps[i];
            if (m->gen == gen && m->outfit == outfit)
                return m;
            break;
        }
    if (!m) {
        m = &s_maps[s_next];
        s_next = (s_next + 1) % 6;
    }
    memset(m, 0, sizeof *m);
    t = MEM32(scene + 0x14u);
    if (!va_ok(t) || (cnt = MEM32(t)) > 64u || !va_ok(e = MEM32(t + 4u)))
        return NULL;
    m->scene = scene;
    m->gen = gen;
    m->outfit = outfit;
    m->upper_bit = m->body_bit = m->legs_bit = -1;
    for (uint32_t i = 0; i < cnt; i++) {
        const uint32_t b = MEM32(e + i * 20u + 8u);
        int r;
        if (b >= BITS_MAX * 8u)
            continue;               /* past what we keep: left as the game has it */
        copy_name(MEM32(e + i * 20u), nm, sizeof nm);
        r = name_role(nm);
        if (!r) {
            static uint32_t told[8];
            int k, seen = 0;
            for (k = 0; k < 8 && told[k]; k++)
                seen |= told[k] == scene;
            if (!seen && k < 8) {
                told[k] = scene;
                fprintf(stderr, "[OUTFIT] part %s (bit %u) is none of head / body / legs: drawn with "
                        "every part of its model\n", nm, b);
            }
            r = ROLE_ALL;
        }
        m->bit[m->n] = (uint16_t)b;
        m->role[m->n] = (uint8_t)r;
        m->cigar[m->n] = strstr(nm, "_PART_CIGAR") != NULL;
        {
            const size_t L = strlen(nm);
            if (L >= 11 && !strcmp(nm + L - 11, "_PART_UPPER"))
                m->upper_bit = (int)b;
            if (strstr(nm, "_PART_BODY") || (m->body_bit < 0 && strstr(nm, "_PART_HANDS")))
                m->body_bit = (int)b;
            if (strstr(nm, "_PART_LOWER"))
                m->legs_bit = (int)b;
        }
        for (int w = 0; w < s_nhide; w++)       /* "=name": that part only */
            if (s_hide[w][0] == '=' ? !_stricmp(nm, s_hide[w] + 1) : s_hide[w][0] && strstr(nm, s_hide[w]) != NULL)
                m->hidden |= 1ull << m->n;
        if ((int)(b >> 3) + 1 > m->nbytes)
            m->nbytes = (int)(b >> 3) + 1;
        m->n++;
    }
    if (m->upper_bit >= 0 && va_ok(MEM32(scene + 8u))) {
        const uint32_t root = MEM32(MEM32(scene + 8u));
        int visits = 0;
        if (m->body_bit >= 0)
            find_own(m, root, root, 0, &visits);
        if (m->n_move) {
            static uint32_t told[8];
            int k, seen = 0;
            for (k = 0; k < 8 && told[k]; k++)
                seen |= told[k] == scene;
            if (!seen && k < 8) {
                told[k] = scene;
                fprintf(stderr, "[OUTFIT] %s's model (scene %08X): %d piece(s) of the upper half's own go with the "
                        "body (bit %d)\n", outfit_name(outfit), scene, m->n_move, m->body_bit);
            }
        }
    }
    return m;
}

/* For our runs: the moved pieces follow their new part's bit (shown in a run that draws that
 * part, hidden in one that doesn't); put back by unmove_pieces. */
static struct {
    int n;
    uint32_t node[16], was[16];
} s_pointed;

static void move_pieces(const PartMap *m)
{
    s_pointed.n = 0;
    if (!m)
        return;
    for (int i = 0; i < m->n_move; i++) {
        s_pointed.node[i] = m->move_node[i];
        s_pointed.was[i] = MEM32(m->move_node[i] + 0x38u);
        MEM32(m->move_node[i] + 0x38u) = m->move_bit[i];
    }
    s_pointed.n = m->n_move;
}

static void unmove_pieces(void)
{
    for (int i = s_pointed.n - 1; i >= 0; i--)
        MEM32(s_pointed.node[i] + 0x38u) = s_pointed.was[i];
    s_pointed.n = 0;
}

/* The bits of a copy for one run: a part stays shown (as its bit is now) when the run
 * draws its role; the console's hidden ones off; the Soldier's cigar as chosen (own: the
 * game's bit kept unless turned off; ours: as chosen). */
static void mask_parts(uint32_t copy, const PartMap *m, int roles, int own)
{
    const uint32_t bits = va_ok(copy) ? MEM32(copy + 0xCu) : 0u;
    if (!m || !va_ok(bits))
        return;
    for (int k = 0; k < m->n; k++) {
        const uint32_t b = m->bit[k], at = bits + (b >> 3), mask = 0x80u >> (b & 7u);
        int on = (MEM8(at) & mask) != 0;
        if (m->cigar[k])
            on = (own ? on : 1) && outfit_acc_soldier_cigar_shown();
        on = on && (m->role[k] & roles) && !(m->hidden >> k & 1);
        MEM8(at) = (uint8_t)(on ? MEM8(at) | mask : MEM8(at) & ~mask);
    }
}

static void drop_built(int o, const char *why)
{
    Built *bt = &s_bt[o];
    if (!bt->c)
        return;
    if (bt->copy) {
        if (s_stale_copy[o])
            fprintf(stderr, "[OUTFIT] a copy (%08X) left unfreed\n", s_stale_copy[o]);
        s_stale_copy[o] = bt->copy;
    }
    fprintf(stderr, "[OUTFIT] %s dropped (%s)\n", outfit_name(o), why);
    memset(bt, 0, sizeof *bt);
}

static void refuse(int outfit, uint32_t c, uint32_t level, const char *fmt, const char *what)
{
    if (s_failed[outfit].on && s_failed[outfit].c == c && s_failed[outfit].level == level)
        return;
    s_failed[outfit].on = 1;
    s_failed[outfit].c = c;
    s_failed[outfit].level = level;
    fprintf(stderr, "[OUTFIT] %s not drawn in level %02X: ", outfit_name(outfit), level);
    fprintf(stderr, fmt, what);
    fputc('\n', stderr);
}

/* RECOMP_OUTFIT_LOG=1: the effect objects tied to him ([0x007714E0 + type * 4]
 * lists, 0x000D9C60: +0 type, +0xC next; char effects keep the character at
 * +0x64), with their first bytes. Research for the cigar's smoke. */
static void log_char_effects(uint32_t c)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_OUTFIT_LOG");
        on = e && *e == '1';
    }
    if (!on)
        return;
    /* Read through conker_Peek: a list can hold a stale link into unmapped memory (a crash here
     * in the bank, 2026-12-05, with the test kits' RECOMP_OUTFIT_LOG=1). */
    for (uint32_t t = 0; t < 0x100u; t++) {
        uint32_t o = MEM32(0x007714E0u + t * 4u), rec[0x70 / 4];
        for (int n = 0; va_ok(o) && n < 4096 && conker_Peek(o, rec, sizeof rec); n++, o = rec[0xC / 4]) {
            char line[400];
            int k = 0;
            if (rec[0x64 / 4] != c)
                continue;
            k += snprintf(line + k, sizeof line - (size_t)k, "[OUTFIT] effect type %02X @%08X:", t, o);
            for (uint32_t w = 0; w < 0x70u / 4u && k < (int)sizeof line - 12; w++)
                k += snprintf(line + k, sizeof line - (size_t)k, " %08X", rec[w]);
            fprintf(stderr, "%s\n", line);
        }
    }
}

/* RECOMP_OUTFIT_LOG=1: a model's parts, each with its bit and shown (+) or
 * hidden (-) in this copy. */
static void log_parts(const char *who, uint32_t scene, uint32_t copy)
{
    uint32_t t = va_ok(scene) ? MEM32(scene + 0x14u) : 0u, bits = va_ok(copy) ? MEM32(copy + 0xCu) : 0u;
    char line[1200], nm[64];
    int k = 0;
    if (!getenv("RECOMP_OUTFIT_LOG") || !va_ok(t))
        return;
    k += snprintf(line, sizeof line, "[OUTFIT] %s parts (%u):", who, MEM32(t));
    for (uint32_t i = 0; i < MEM32(t) && i < 64u && k < (int)sizeof line - 80; i++) {
        uint32_t e = MEM32(t + 4u) + i * 20u, b = MEM32(e + 8u);
        copy_name(MEM32(e), nm, sizeof nm);
        k += snprintf(line + k, sizeof line - (size_t)k, " %s#%u%c", nm, b,
                      va_ok(bits) && b < 0x800u ? ((MEM8(bits + (b >> 3)) & (0x80u >> (b & 7u))) ? '+' : '-') : '?');
    }
    fprintf(stderr, "%s\n", line);
}

/* Step 2: an outfit whose model the level hasn't got is loaded from the carved
 * cache (caff_cache.c's "outfit" recipes) as the bat's is outside the mansion:
 * build's 0x00086440 with edi = the model id itself makes 0x00099EF0 go on
 * without a record (0x0009A1D0: a download node, the loose
 * aid\bfdmodel\characters\<name>\default.rbm asked for, which the redirect
 * serves from the cache) and waits for the load (its 0x0009A490 loop). The
 * spawn's own first step, 0x00099CF0, only looks for a character package
 * (aid\zpackage\characters\<name>: none, "the loader answers 3", 2026-12-04)
 * and is left out. A model neither has halts the game, so only when the cache
 * has it, and the graphics pool, less caff_bundle_fits' 1 MB margin, holds the
 * whole kit (its files' sizes: more than the .gpu the pool takes); else the
 * game's outfit stays. 1 = go on and load it. */
static int load_model(int outfit, uint32_t c, uint32_t level, uint32_t model, const char *name)
{
    const char *const *kit = s_outfits[outfit].kit;
    unsigned long long bytes = 0;
    char label[64];
    int missing = 0;

    if (!kit || !caff_assets_has(kit[0])) {
        refuse(outfit, c, level, "neither the level nor the asset cache has the %s model "
               "(the launcher's carve or the game's at start makes it)", name);
        return 0;
    }
    for (int k = 0; kit[k]; k++) {
        const unsigned long long n = caff_assets_size(kit[k]);
        bytes += n;
        if (!n) {
            missing++;
            fprintf(stderr, "[OUTFIT] %s: the cache lacks %s (it will look wrong)\n", name, kit[k]);
        }
    }
    snprintf(label, sizeof label, "outfit %s", name);
    if (bytes > 0x7FFFFFFFull || !caff_bundle_fits(label, (uint32_t)bytes)) {
        refuse(outfit, c, level, "no room for the %s model in the graphics pool", name);
        return 0;
    }
    fprintf(stderr, "[OUTFIT] %s: loading it from the asset cache (model %X, %llu bytes, %d files missing)\n",
            name, model, bytes, missing);
    return 1;
}

/* The outfit's instance and copy, posed by the player's controller. */
/* The eyes given to code (user 2026-12-07: drunk, the other heads' pupils didn't roll):
 * the player setup (0x002B3200) ends with 0x00313370, which for each of his copies makes
 * the list of its texture-animated layers (0x003F9110 -> [c+0x4D8+4i]), finds the eyes'
 * four layers in it (0x003F9880(list, model data, copy, object, 0, layer, &entry, &layer);
 * eax = 0x00313330), keeps where they are (bytes c+0x146.. per slot) and sets each one's
 * +0x1C (float) to 0: from then on what the eyes' code writes is what is drawn: the
 * pupils' "xfcolour" matrices (0x0008DCA0, the drunk roll) and, each frame, every layer's
 * flipbook frame +0x0C (0x000817D0: the blinks and the drunk droop on the lids, the
 * pupils' frame). A copy of ours never had that, so its eyes kept the model's own, at
 * rest. The same steps for every copy built here, its four records kept (eye_rec: right
 * lid, left lid, right pupil, left pupil; eyes_follow gives them his frames, pupil_outfits
 * in recomp_manual.c his roll); the list is only for finding them (freed after, through
 * the game's own free [0x0084B860]). `store`: 12 bytes of guest memory (the list's
 * pointer, the two results). */
static const struct { uint32_t obj, layer; uint32_t idx; const char *name; } s_eyes[EYE_LAYERS] = {
    /* idx: where his setup keeps that layer's (entry, layer) pair, from c+0x146 + slot x 8 */
    { 0x006383D8u, 0x006383E4u, 4u, "right lid" },      /* "right_eye", "colourright_eyelid" */
    { 0x005E977Cu, 0x005E9788u, 6u, "left lid" },       /* "left_eye", "colourleft_eyelid" */
    { 0x006383D8u, 0x006383C4u, 0u, "right pupil" },    /* "right_eye", "colourright_pupil" */
    { 0x005E977Cu, 0x006383B0u, 2u, "left pupil" },     /* "left_eye", "colourleft_pupil" */
};

static void eye_layers(int outfit, uint32_t inst, uint32_t copy, uint32_t store, uint32_t rec_out[EYE_LAYERS])
{
    const uint32_t m = va_ok(inst) ? MEM32(inst + 0x24u) : 0u, md = va_ok(m) ? MEM32(m + 8u) : 0u;
    char said[200];
    int k = 0;
    uint32_t list;
    Regs r = { 0 };

    for (int i = 0; i < EYE_LAYERS; i++)
        rec_out[i] = 0;
    if (!va_ok(md) || !va_ok(store))
        return;
    MEM32(store) = 0;
    r.ebx = store;
    {
        const uint32_t a[2] = { md, copy };
        game_call(sub_003F9110, &r, a, 2);
    }
    list = MEM32(store);
    if (!va_ok(list) || !va_ok(MEM32(list + 4u))) {
        fprintf(stderr, "[OUTFIT] %s: no animated layers in its copy (its eyes stay the model's)\n",
                outfit_name(outfit));
        return;
    }
    said[0] = 0;
    for (int i = 0; i < EYE_LAYERS; i++) {
        const uint32_t a[8] = { list, md, copy, s_eyes[i].obj, 0u, s_eyes[i].layer, store + 4u, store + 8u };
        uint32_t ent, rec;
        Regs e = { 0 };
        if (k > (int)sizeof said - 48)  /* room for one more entry */
            break;
        e.eax = 0x00313330u;
        MEM32(store + 4u) = MEM32(store + 8u) = 0xFFFFFFFFu;
        if (!game_call(sub_003F9880, &e, a, 8) || MEM32(store + 4u) >= MEM32(list)) {
            k += snprintf(said + k, sizeof said - (size_t)k, "%s%s not found", k ? ", " : "", s_eyes[i].name);
            continue;
        }
        ent = MEM32(MEM32(list + 4u) + MEM32(store + 4u) * 4u);
        rec = va_ok(ent) ? MEM32(ent + 4u) : 0u;
        if (!va_ok(rec)) {
            k += snprintf(said + k, sizeof said - (size_t)k, "%s%s no record", k ? ", " : "", s_eyes[i].name);
            continue;
        }
        rec += MEM32(store + 8u) * 0x78u;
        k += snprintf(said + k, sizeof said - (size_t)k, "%s%s (+1C %g, frames %d)", k ? ", " : "",
                      s_eyes[i].name, MEMF(rec + 0x1Cu), MEM32(rec + 0x44u) ? (int)MEM32(rec + 0x48u) : 0);
        MEMF(rec + 0x1Cu) = 0.0f;
        rec_out[i] = rec;
    }
    {
        void (*fr)(void) = recomp_lookup(MEM32(0x0084B860u));    /* the game's free, as 0x003F9110 uses */
        if (fr) {
            const uint32_t a1[1] = { MEM32(list + 4u) }, a2[1] = { list };
            game_call(fr, NULL, a1, 1);
            game_call(fr, NULL, a2, 1);
        }
    }
    fprintf(stderr, "[OUTFIT] %s: its eyes given to the eyes' code: %s\n", outfit_name(outfit), said);
}

/* His eyes' flipbook frames (+0x0C, which 0x000817D0 sets from the blink and drunk state
 * for the slot he draws, [c+0x3A8]) onto a copy of ours, before it draws: the frame
 * number read back from his layer (frame = (v x 2n - 1) / 2, n = its frames +0x48; only
 * flipbook layers, +0x44 set) and written for ours with its own count. */
static void eyes_follow(uint32_t c, const Built *bt)
{
    const uint32_t slot = MEM8(c + 0x3A8u), list = MEM32(c + 0x4D8u + slot * 4u);
    const uint32_t idx = c + 0x146u + slot * 8u;

    if (slot >= MAX_SLOTS || !va_ok(list) || !va_ok(MEM32(list + 4u)))
        return;
    for (int i = 0; i < EYE_LAYERS; i++) {
        const int8_t ent = (int8_t)MEM8(idx + s_eyes[i].idx), lay = (int8_t)MEM8(idx + s_eyes[i].idx + 1u);
        const uint32_t ours = bt->eye_rec[i];
        uint32_t his, e;
        int n, n2, f;
        if (ent < 0 || lay < 0 || !ours || (uint32_t)ent >= MEM32(list))
            continue;
        e = MEM32(MEM32(list + 4u) + (uint32_t)ent * 4u);
        his = va_ok(e) ? MEM32(e + 4u) : 0u;
        if (!va_ok(his))
            continue;
        his += (uint32_t)lay * 0x78u;
        n = (int)MEM32(his + 0x48u);
        n2 = (int)MEM32(ours + 0x48u);
        if (!MEM32(his + 0x44u) || !MEM32(ours + 0x44u) || n <= 0 || n2 <= 0 || n > 64 || n2 > 64)
            continue;
        f = (int)lrintf((MEMF(his + 0x0Cu) * 2.0f * (float)n - 1.0f) * 0.5f);
        if (f < 0)
            f = 0;
        if (f >= n2)
            f = n2 - 1;
        MEMF(ours + 0x0Cu) = ((float)f * 2.0f + 1.0f) / ((float)n2 * 2.0f);
    }
}

static void build(uint32_t c, int outfit)
{
    const uint32_t level = MEM32(LEVEL), model = s_outfits[outfit].model;
    const uint32_t handle = MEM32(c + 0x3C8u), slots = MEM8(c + 0x511u) ? MEM8(c + 0x511u) : 1u;
    uint32_t inst, scene, size, copy, skel, his_scene;
    uint32_t keep_inst, keep_copy, keep_skel[MAX_SLOTS], eye_rec[EYE_LAYERS];
    char name[48];
    Regs r = { 0 };
    int need_load;

    model_name(model, name, sizeof name);
    if (s_failed[outfit].on && s_failed[outfit].c == c && s_failed[outfit].level == level)
        return;                     /* refused here before: not again until something changes */
    if (slots > MAX_SLOTS) {
        char n[48];
        snprintf(n, sizeof n, "%u model slots (at most %d)", slots, MAX_SLOTS);
        refuse(outfit, c, level, "%s", n);
        return;
    }
    {
        char path[128];
        snprintf(path, sizeof path, "aid\\bfdmodel\\characters\\%s\\default.rbm", name);
        need_load = conker_asset_status(path) == -1;
        if (need_load && !load_model(outfit, c, level, model, name))
            return;                 /* refused (a line said why) */
    }
    r.eax = model;
    /* edi = the model itself loads it (load_model checked the cache has it);
     * otherwise any other type, so a missing model gets the stand-in. */
    r.edi = need_load ? model : MEM32(c + 0x68u) != model ? MEM32(c + 0x68u) : 0xFFFFu;
    inst = game_call(sub_00086440, &r, NULL, 0);
    if (!va_ok(inst) || inst == STAND_IN) {
        refuse(outfit, c, level, "the %s model could not be loaded here", name);
        return;
    }
    scene = inst_scene(inst);
    if (!va_ok(scene)) {
        refuse(outfit, c, level, "%s's model has no scene yet", name);
        return;
    }
    r.eax = 0;
    r.edi = 0;
    r.ecx = scene;
    size = game_call(sub_003ED030, &r, NULL, 0);
    {
        /* 16 bytes more than the scene needs: eye_layers' guest scratch, after it */
        const uint32_t a[4] = { ((size + 3u) & ~3u) + 16u, 0x00606AA8u, 0x4B9u, 0xFFFFFFFFu };
        copy = game_call(sub_002AF0E0, NULL, a, 4);
    }
    if (!va_ok(copy)) {
        refuse(outfit, c, level, "no memory for %s's scene copy", name);
        return;
    }
    {
        const uint32_t a[2] = { scene, copy };
        game_call(sub_000865C0, NULL, a, 2);
    }
    /* The controller to it, through slot 0 for the call; every slot's own
     * skeleton node back after (the call redoes them all, the same). */
    keep_inst = MEM32(c + 0x4B0u);
    keep_copy = MEM32(c + 0x4C4u);
    for (uint32_t s = 0; s < slots; s++)
        keep_skel[s] = MEM32(c + 0x4ECu + s * 4u);
    MEM32(c + 0x4B0u) = inst;
    MEM32(c + 0x4C4u) = copy;
    r.eax = 0;
    r.ecx = c;
    r.ebx = handle;
    game_call(sub_002B3510, &r, NULL, 0);
    skel = MEM32(c + 0x4ECu);
    MEM32(c + 0x4B0u) = keep_inst;
    MEM32(c + 0x4C4u) = keep_copy;
    for (uint32_t s = 0; s < slots; s++)
        MEM32(c + 0x4ECu + s * 4u) = keep_skel[s];
    if (!va_ok(skel) || skel == keep_skel[0]) {
        const uint32_t a[1] = { copy };
        game_call(sub_003E7080, NULL, a, 1);
        refuse(outfit, c, level, "%s's model has no skeleton node", name);
        return;
    }
    eye_layers(outfit, inst, copy, copy + ((size + 3u) & ~3u), eye_rec);
    {
        Built *bt = &s_bt[outfit];
        const uint32_t bits = MEM32(copy + 0xCu);
        memset(bt, 0, sizeof *bt);
        bt->c = c;
        bt->game_inst = keep_inst;
        bt->handle = handle;
        bt->level = level;
        bt->inst = inst;
        bt->copy = copy;
        bt->skel = skel;
        memcpy(bt->eye_rec, eye_rec, sizeof bt->eye_rec);
        bt->nbytes = BITS_MAX;
        if (va_ok(bits))            /* the shown bits as the fill left them: each draw starts from them */
            for (int i = 0; i < BITS_MAX; i++)
                bt->base[i] = MEM8(bits + (uint32_t)i);
        else
            bt->nbytes = 0;
        {
            const PartMap *m = part_map(scene, outfit);
            if (m && m->nbytes < bt->nbytes)
                bt->nbytes = m->nbytes;     /* only the bytes its parts use */
        }
        his_scene = inst_scene(keep_inst);
        pair_parts(bt, his_scene, scene);
        log_char_effects(c);
        log_parts("his", his_scene, keep_copy);
        log_parts("the outfit's", scene, copy);
        s_failed[outfit].on = 0;
        fprintf(stderr, "[OUTFIT] %s (%s, model %X) built in level %02X for type %X: instance %08X, "
                "copy %08X (%u bytes), skeleton %08X (his %08X), joints %08X / his %08X, %u slots; "
                "%d parts shared by name:%s\n",
                outfit_name(outfit), name, model, level, MEM32(c + 0x68u), inst, copy, size, skel,
                keep_skel[0], va_ok(skel) ? MEM32(skel + 0x34u) : 0u,
                va_ok(keep_skel[0]) ? MEM32(keep_skel[0] + 0x34u) : 0u, slots, bt->npairs,
                s_pair_names);
    }
}

/* ── The hunter's trousers with his Legs (decision 25) ─────────────────────────────────────
 * His model (ConkerHelsing) has no trousers part: in the first material group, each of its two
 * _PART_BODY visibility nodes (recording 0x1A04 and 0x2790, each 8 bytes into a _PART_UPPER node
 * with the same end) holds one triangle strip with his long coat and his trousers in it
 * (conker-notes "Outfits: the hunter's legs"). The trousers are surfaces of their own, only
 * stitched into the strips: strip one his left thigh, the crotch and the front of his hips with
 * the belt on top; strip two his right thigh (the rest of strip two, the hems, the striped vest's
 * tail at his seat and the ring round his tail, are the coat's: his texture, 2026-12-05). So each
 * strip is drawn from a block of ours instead: the coat's triangles under the two old nodes (their
 * ranges moved into the block), then the trousers' under a new visibility node on his _PART_LOWER
 * bit (put after the _PART_UPPER node), so the game's own masking shows them with his Legs, in
 * every pass and in step with the GPU (each node's 2-word slot is written by D3D's fixup records
 * as the recording runs, at the recording's data + the node's offset: a block outside the
 * recording works the same). His belt and the band under it go with the Body: they sat outside
 * every other top (the hoodie, the soldier's jacket, The One's coat). His hips (the front, the
 * crotch) go with the Legs; under his coat over other legs a pass of his legs part fills them in,
 * tucked behind those legs (run_rules: the user saw "a big hole in his stomach/crotch on all pants
 * except for matching vampire hunter pants", then wanted the pants on top). The `hips` bits below
 * would put a piece in both lists (unused now). The strip's first word jumps to the block; the block jumps back past
 * the strip. With every part shown (Story) he draws as before. The model's fixup need (scene
 * +0x3C) grows by the new nodes' records (12 bytes each): the ring is reserved by it (an overrun
 * crashed, conker-notes 2026-11-25). Found by the strips' indices, so a model loaded anew is
 * patched again. The trousers' pieces: the strip's triangles that share vertices with a seed
 * vertex; the belt: those of the front's piece whose three vertices all sit at or above HT_BELT_Y
 * in his rest pose (attr 0's s16 y; RECOMP_HT_BELT_Y for research). */
#define HT_SLOTS        4
#define HT_BLOCK        0x4000u     /* per model: the new nodes and both strips' draws */
#define HT_NODE_BYTES   0x50u
#define HT_NODES        2           /* the trousers' node per strip */
#define HT_NOP_FRAMES   30          /* then the strips' old slots are set to go on (old fixups done) */
#define HT_MAX_IDX      2048
#define HT_COAT         0           /* the lists drawn: the Body's (coat, belt, hips) */
#define HT_TROUSERS     1           /* the Legs' (thighs, hips) */
#define HT_BELT_Y       8303        /* the belt (8402 up) and the band under it, which showed through the
                                       soldier's jacket (the user, 2026-12-05); 7601 changed nothing more */

extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);

static const struct {
    uint32_t n, hash;               /* the strip's indices: count, FNV-1a */
    uint16_t seed[3];               /* a vertex of each trousers piece (0xFFFF: none) */
    uint8_t hips;                   /* bit s: seed s's piece is his hips (with the Body too) */
    int belt;                       /* seed[belt - 1]'s piece carries the belt; 0 = none */
} s_ht_strip[2] = {
    { 1527u, 0x3AA5C0B1u, { 700, 180, 270 }, 0, 3 },       /* left thigh, crotch, front + belt */
    { 186u, 0x868B8F2Fu, { 780, 0xFFFF, 0xFFFF }, 0, 0 },  /* right thigh */
};

static struct {
    uint32_t scene, data, block;    /* the model patched (0 = slot free), its recording's data, ours */
    uint32_t upper[2], moved[2];    /* its _PART_UPPER nodes and their new range start (still ours?) */
    uint32_t old_slot[4];           /* the strips' old slots (VAs), set to go on after HT_NOP_FRAMES */
    int nop_in;
} s_ht[HT_SLOTS];
static uint32_t s_ht_mem;           /* HT_SLOTS blocks (contiguous: the GPU jumps into them) */
static int s_ht_next;
static uint16_t s_ht_idx[HT_MAX_IDX], s_ht_par[1024];
static uint16_t s_ht_tri[2][2][HT_MAX_IDX * 3];    /* [strip][HT_COAT / _TROUSERS]: triangle lists */

static uint32_t s_ht_pos;           /* the group's vertex positions (s16 x3, stride 6), for the belt */

static int ht_belt_y(void)
{
    static int y = -1;
    if (y < 0) {
        const char *e = getenv("RECOMP_HT_BELT_Y");
        y = e && *e ? atoi(e) : HT_BELT_Y;
    }
    return y;
}

static int ht_belt_vertex(uint16_t v)
{
    const uint32_t at = s_ht_pos + v * 6u + 2u;
    return s_ht_pos && va_ok(at) && (int16_t)MEM16(at) >= ht_belt_y();
}

/* The group's vertex positions: attr 0 of its first ARRAY_OFFSET set, from its slot on. */
static uint32_t ht_positions(uint32_t data, uint32_t from, uint32_t to)
{
    for (uint32_t va = data + from; va < data + to; ) {
        const uint32_t w = MEM32(va), cnt = (w >> 18) & 0x7FFu;
        if ((w & 3u) == 1u || (w & 3u) == 2u) {     /* a jump / call slot: over it */
            va += 4u;
            continue;
        }
        if (w & 0x00030003u)
            return 0;
        if ((w & 0x1FFCu) == 0x1720u && cnt)
            return 0x80000000u | (MEM32(va + 4u) & 0x0FFFFFFFu);
        va += 4u + cnt * 4u;
    }
    return 0;
}

static int ht_patched(int k)
{
    const uint32_t u = s_ht[k].upper[0];
    return s_ht[k].scene && va_ok(u) && MEM16(u + 4u) == 7u && MEM32(u + 0x30u) == s_ht[k].moved[0];
}

static uint16_t ht_root(uint16_t v)
{
    while (s_ht_par[v] != v)
        v = s_ht_par[v] = s_ht_par[s_ht_par[v]];
    return v;
}

/* The strip in [lo, hi) of the recording (BEGIN_END strip .. BEGIN_END end): its indices; 0 =
 * not a plain strip. */
static int ht_read_strip(uint32_t lo, uint32_t hi)
{
    int n = 0;
    if (MEM32(lo) != 0x000417FCu || MEM32(lo + 4u) != 6u || MEM32(hi - 8u) != 0x000417FCu || MEM32(hi - 4u))
        return 0;
    for (uint32_t va = lo + 8u; va < hi - 8u; ) {
        const uint32_t w = MEM32(va), m = w & 0x1FFFu, cnt = (w >> 18) & 0x7FFu;
        if ((w & 0x00030003u) || (m != 0x1800u && m != 0x1808u) || !cnt)
            return 0;
        for (uint32_t i = 0; i < cnt; i++) {
            const uint32_t d = MEM32(va + 4u + i * 4u);
            if (n + 2 > HT_MAX_IDX)
                return 0;
            if (m == 0x1808u) {
                s_ht_idx[n++] = (uint16_t)d;
            } else {
                s_ht_idx[n++] = (uint16_t)(d & 0xFFFFu);
                s_ht_idx[n++] = (uint16_t)(d >> 16);
            }
        }
        va += 4u + cnt * 4u;
    }
    return n;
}

/* A triangle list's draw at `at`: BEGIN_END triangles, the indices in pairs (one alone at the
 * end), BEGIN_END end. Returns the next free word; 0 = past `end`. */
static uint32_t ht_emit(uint32_t at, uint32_t end, const uint16_t *idx, int n)
{
    int i = 0;
    if (at + 24u + (uint32_t)n * 2u + 8u * ((uint32_t)n / 2046u + 1u) > end)
        return 0;
    MEM32(at) = 0x000417FCu;
    MEM32(at + 4u) = 5u;
    at += 8u;
    while (n - i >= 2) {
        const int pairs = (n - i) / 2 > 1023 ? 1023 : (n - i) / 2;
        MEM32(at) = 0x40001800u | (uint32_t)pairs << 18;
        at += 4u;
        for (int k = 0; k < pairs; k++, i += 2, at += 4u)
            MEM32(at) = (uint32_t)idx[i] | (uint32_t)idx[i + 1] << 16;
    }
    if (i < n) {
        MEM32(at) = 0x00041808u;
        MEM32(at + 4u) = idx[i];
        at += 8u;
    }
    MEM32(at) = 0x000417FCu;
    MEM32(at + 4u) = 0u;
    return at + 8u;
}

/* The hunter's two strips' nodes in his model: for each, the _PART_UPPER node and the _PART_BODY
 * node under it (same end, 8 bytes in). Returns how many (in tree order). */
static int ht_find(uint32_t node, uint32_t root, const PartMap *m, uint32_t *u, uint32_t *b, int n, int depth)
{
    for (; node_ok(node, root) && depth < 24 && n < 2; node = MEM32(node + 0x18u)) {
        const uint32_t ch = MEM32(node + 0x14u);
        if (MEM16(node + 4u) == 7u && (int)MEM32(node + 0x38u) == m->upper_bit && node_ok(ch, root)
            && MEM16(ch + 4u) == 7u && (int)MEM32(ch + 0x38u) == m->body_bit
            && MEM32(ch + 0x30u) == MEM32(node + 0x30u) + 8u && MEM32(ch + 0x34u) == MEM32(node + 0x34u)) {
            u[n] = node;
            b[n++] = ch;
            continue;
        }
        n = ht_find(ch, root, m, u, b, n, depth + 1);
    }
    return n;
}

/* Strip k of the recording, [lo, hi): checked against the known one and cut into the Body's list
 * (coat, belt, hips) and the Legs' (thighs, hips): s_ht_tri[k], their index counts in nt; the belt's
 * triangles counted in *belt. 1 = done. */
static int ht_cut(int k, uint32_t data, uint32_t lo, uint32_t hi, int nt[2], int *belt)
{
    const int n = ht_read_strip(data + lo, data + hi);
    uint32_t h = 2166136261u;
    int i;
    for (i = 0; i < n; i++)
        h = (h ^ s_ht_idx[i]) * 16777619u;
    if (!n || (uint32_t)n != s_ht_strip[k].n || h != s_ht_strip[k].hash) {
        static int told;
        if (!told++)
            fprintf(stderr, "[OUTFIT] the hunter's strip %d is not the one known (%d indices, %08X): his "
                    "trousers stay with his body\n", k, n, h);
        return 0;
    }
    for (i = 0; i < 1024; i++)
        s_ht_par[i] = (uint16_t)i;
    for (i = 0; i + 2 < n; i++) {
        const uint16_t a = s_ht_idx[i], c = s_ht_idx[i + 1], d = s_ht_idx[i + 2];
        if (a >= 1024u || c >= 1024u || d >= 1024u)
            return 0;
        if (a != c && c != d && a != d) {
            s_ht_par[ht_root(c)] = ht_root(a);
            s_ht_par[ht_root(d)] = ht_root(a);
        }
    }
    nt[HT_COAT] = nt[HT_TROUSERS] = 0;
    *belt = 0;
    for (i = 0; i + 2 < n; i++) {
        const uint16_t a = s_ht_idx[i], c = s_ht_idx[i + 1], d = s_ht_idx[i + 2];
        int piece = -1, body, legs;
        if (a == c || c == d || a == d)
            continue;               /* the strip's joins */
        for (int s = 0; s < 3; s++)
            if (s_ht_strip[k].seed[s] < 1024u && ht_root(a) == ht_root(s_ht_strip[k].seed[s]))
                piece = s;
        if (piece < 0) {
            body = 1;               /* the coat */
            legs = 0;
        } else if (s_ht_strip[k].belt == piece + 1 && ht_belt_vertex(a) && ht_belt_vertex(c) && ht_belt_vertex(d)) {
            body = 1;               /* the belt and the band under it */
            legs = 0;
            (*belt)++;
        } else {
            body = s_ht_strip[k].hips >> piece & 1;     /* the hips: both */
            legs = 1;
        }
        for (int g = 0; g < 2; g++) {
            uint16_t *t;
            if (!(g == HT_COAT ? body : legs))
                continue;
            t = &s_ht_tri[k][g][nt[g]];
            t[0] = (i & 1) ? c : a; /* the strip's winding: every other one turned */
            t[1] = (i & 1) ? a : c;
            t[2] = d;
            nt[g] += 3;
        }
    }
    return nt[HT_COAT] && nt[HT_TROUSERS] && (!s_ht_strip[k].belt || *belt);
}

static void ht_patch(uint32_t scene)
{
    const PartMap *m = part_map(scene, OUTFIT_HUNTER);
    uint32_t root, sp = 0, pb, data, size, u[2], b[2], lo[2], hi[2], sec[2], x[2], y[2], t[2];
    uint32_t block, end, at;
    int k, slot, nt[2][2], belt[2];

    for (k = 0; k < HT_SLOTS; k++)
        if (s_ht[k].scene == scene && ht_patched(k))
            return;                 /* done */
    if (!m || m->upper_bit < 0 || m->body_bit < 0 || m->legs_bit < 0 || !va_ok(MEM32(scene + 8u)))
        return;
    root = MEM32(MEM32(scene + 8u));
    for (uint32_t n = root; node_ok(n, root) && !sp; n = MEM32(n + 0x14u))   /* ndSkeleton > ndStaticPushBuffer */
        if (MEM16(n + 4u) == 0x14u)
            sp = n;
    pb = sp ? MEM32(sp + 0x30u) : 0u;
    data = va_ok(pb) ? MEM32(pb + 4u) : 0u;
    size = va_ok(pb) ? MEM32(pb + 0xCu) : 0u;
    if (!va_ok(data) || data < 0x80000000u || size > 0x100000u || ht_find(root, root, m, u, b, 0, 0) != 2)
        return;
    {   /* the positions, for the belt: from the material group's slot (the type-C node above) */
        uint32_t g = u[0];
        for (int d = 0; d < 8 && node_ok(g, root) && MEM16(g + 4u) != 0xCu; d++)
            g = MEM32(g + 0x1Cu);
        s_ht_pos = node_ok(g, root) && MEM16(g + 4u) == 0xCu
                   ? ht_positions(data, MEM32(g + 0x20u), MEM32(b[0] + 0x30u)) : 0u;
        if (!va_ok(s_ht_pos))
            return;
    }
    /* Both strips this model's (counted and hashed), each cut into the Body's and the Legs' lists. */
    for (k = 0; k < 2; k++) {
        lo[k] = MEM32(b[k] + 0x30u) + 8u;
        hi[k] = MEM32(u[k] + 0x34u);
        if (lo[k] >= hi[k] || hi[k] > size || !ht_cut(k, data, lo[k], hi[k], nt[k], &belt[k]))
            return;
    }
    if (!s_ht_mem && !(s_ht_mem = xbox_ContiguousAlloc(HT_SLOTS * HT_BLOCK, 4096)))
        return;
    for (slot = 0; slot < HT_SLOTS && ht_patched(slot); slot++)
        ;
    if (slot == HT_SLOTS)
        slot = s_ht_next++ % HT_SLOTS;      /* all in use (never seen): the oldest */
    block = s_ht_mem + (uint32_t)slot * HT_BLOCK;
    end = block + HT_BLOCK;
    if ((block & 0xF0000000u) != (data & 0xF0000000u))
        return;                     /* the jumps' arithmetic wants both in one window */
    /* The block (nothing reads it yet): per strip [U slot][B slot] the Body's list, [T slot] the
     * Legs' list, then a jump back past the strip; the new nodes at its start. */
    at = block + HT_NODES * HT_NODE_BYTES;
    for (k = 0; k < 2; k++) {
        sec[k] = at;
        MEM32(at) = 0x00040100u;            /* NOP: go on */
        MEM32(at + 4u) = 0u;
        MEM32(at + 8u) = 0x00040100u;
        MEM32(at + 12u) = 0u;
        if (!(x[k] = ht_emit(at + 16u, end - 12u, s_ht_tri[k][HT_COAT], nt[k][HT_COAT])))
            return;
        MEM32(x[k]) = 0x00040100u;
        MEM32(x[k] + 4u) = 0u;
        if (!(y[k] = ht_emit(x[k] + 8u, end - 4u, s_ht_tri[k][HT_TROUSERS], nt[k][HT_TROUSERS])))
            return;
        MEM32(y[k]) = ((data + hi[k]) & 0x0FFFFFFFu) | 1u;
        at = y[k] + 4u;
        /* The new node: a copy of the _PART_BODY node on the legs' bit, the _PART_UPPER node's next. */
        t[k] = block + (uint32_t)k * HT_NODE_BYTES;
        for (uint32_t q = 0; q < 0x4Cu; q += 4u)
            MEM32(t[k] + q) = MEM32(b[k] + q);
        MEM32(t[k]) = t[k] + 0x3Cu;         /* its name, inline */
        MEM32(t[k] + 0x14u) = 0u;           /* no child */
        MEM32(t[k] + 0x18u) = MEM32(u[k] + 0x18u);
        MEM32(t[k] + 0x1Cu) = MEM32(u[k] + 0x1Cu);
        MEM32(t[k] + 0x30u) = x[k] - data;
        MEM32(t[k] + 0x34u) = y[k] - data;
        MEM32(t[k] + 0x38u) = (uint32_t)m->legs_bit;
    }
    /* Commit (the game thread, between draws): the old nodes' ranges into the block, the new
     * nodes in the tree, the fixup need, then the strips' jumps. */
    s_ht[slot].scene = 0;
    for (k = 0; k < 2; k++) {
        s_ht[slot].old_slot[k * 2] = data + MEM32(u[k] + 0x30u);
        s_ht[slot].old_slot[k * 2 + 1] = data + MEM32(b[k] + 0x30u);
        MEM32(u[k] + 0x30u) = sec[k] - data;
        MEM32(u[k] + 0x34u) = x[k] - data;
        MEM32(b[k] + 0x30u) = sec[k] + 8u - data;
        MEM32(b[k] + 0x34u) = x[k] - data;
        MEM32(u[k] + 0x18u) = t[k];
        s_ht[slot].upper[k] = u[k];
        s_ht[slot].moved[k] = sec[k] - data;
    }
    MEM32(scene + 0x3Cu) += HT_NODES * 12u;
    _WriteBarrier();                        /* x86 keeps stores in order; the executor may be reading */
    for (k = 0; k < 2; k++)
        MEM32(data + lo[k]) = (sec[k] & 0x0FFFFFFFu) | 1u;
    s_ht[slot].scene = scene;
    s_ht[slot].data = data;
    s_ht[slot].block = block;
    s_ht[slot].nop_in = HT_NOP_FRAMES;
    s_ht_next = slot + 1;
    fprintf(stderr, "[OUTFIT] the hunter's trousers on a node of their own (legs bit %d; the belt from y %d with "
            "the Body): scene %08X, recording %08X, block %08X; strip one %d Body + %d Legs "
            "triangles (%d belt), strip two %d + %d\n", m->legs_bit, ht_belt_y(), scene, data, block,
            nt[0][HT_COAT] / 3, nt[0][HT_TROUSERS] / 3, belt[0], nt[1][HT_COAT] / 3, nt[1][HT_TROUSERS] / 3);
}

int outfit_ht_block(uint32_t va)
{
    return s_ht_mem && va >= s_ht_mem && va < s_ht_mem + HT_SLOTS * HT_BLOCK;
}

/* Each frame: the hunter's model patched where he draws it (ours, or his own in Spooky); the old
 * slots set to go on once their last fixups are done. */
static void ht_frame(uint32_t c, int own)
{
    for (int k = 0; k < HT_SLOTS; k++)
        if (s_ht[k].nop_in > 0 && --s_ht[k].nop_in == 0 && ht_patched(k))
            for (int i = 0; i < 4; i++)
                MEM32(s_ht[k].old_slot[i]) = 0x00040100u;
    if (!c)
        return;
    if (own == OUTFIT_HUNTER)
        ht_patch(inst_scene(MEM32(c + 0x4B0u + MEM8(c + 0x3A8u) * 4u)));
    if (s_bt[OUTFIT_HUNTER].c == c)
        ht_patch(inst_scene(s_bt[OUTFIT_HUNTER].inst));
}

void outfit_frame(void)
{
    static int env_read;
    uint32_t c;
    int own, need[OUTFIT_COUNT] = { 0 };

    if (!env_read) {                /* the saved pick; RECOMP_OUTFIT=<name> over it (tests) */
        static const char *const key[OUTFIT_PART_COUNT] = { "outfit_head", "outfit_body", "outfit_legs" };
        const char *e = getenv("RECOMP_OUTFIT");
        const char *v = settings_get("outfit");
        env_read = 1;
        if (v && outfit_parse(v) >= OUTFIT_GAME)
            outfit_set(outfit_parse(v));
        else if (v && !_stricmp(v, "custom"))   /* step 5: a mix; each part's line (a missing one reads story) */
            for (int p = 0; p < OUTFIT_PART_COUNT; p++) {
                const char *pv = settings_get(key[p]);
                if (pv && outfit_parse(pv) >= OUTFIT_GAME)
                    outfit_set_part(p, outfit_parse(pv));
            }
        if (v)
            fprintf(stderr, "[OUTFIT] the pick: %s (head %s, body %s, legs %s)\n", v,
                    outfit_name((int)s_part[0]), outfit_name((int)s_part[1]), outfit_name((int)s_part[2]));
        if (e && outfit_parse(e) >= OUTFIT_GAME) {
            outfit_set(outfit_parse(e));
            fprintf(stderr, "[OUTFIT] RECOMP_OUTFIT: %s\n", outfit_name(outfit_parse(e)));
        } else if (e && strchr(e, '+')) {   /* step 5: <head>+<body>+<legs> (tests) */
            char w[64], *s = w, *t;
            snprintf(w, sizeof w, "%s", e);
            for (int p = 0; p < OUTFIT_PART_COUNT && s; p++, s = t) {
                t = strchr(s, '+');
                if (t)
                    *t++ = 0;
                if (outfit_parse(s) >= OUTFIT_GAME)
                    outfit_set_part(p, outfit_parse(s));
            }
            fprintf(stderr, "[OUTFIT] RECOMP_OUTFIT: head %s, body %s, legs %s\n", outfit_name((int)s_part[0]),
                    outfit_name((int)s_part[1]), outfit_name((int)s_part[2]));
        }
    }
    for (int o = 0; o < OUTFIT_COUNT; o++)
        if (s_stale_copy[o]) {
            const uint32_t a[1] = { s_stale_copy[o] };
            game_call(sub_003E7080, NULL, a, 1);
            s_stale_copy[o] = 0;
        }
    if (conker_LevelLoading())
        return;
    {
        static int saves_read;      /* the saves' progress once (the menu reads them again) */
        if (!saves_read) {
            saves_read = 1;
            outfit_unlocks_from_saves();
        }
    }
    suit_with_crown();              /* W-1: the crown seen on him in the throne room brings the suit */
    outfit_suit_frame();            /* W-1: the Vault suit put on or taken off (outfit_suit.c) */
    c = story_conker();
    /* Worn in the game: the outfit it put him in is unlocked for good. */
    if (c) {
        const int worn = own_outfit(MEM32(c + 0x68u));
        if (worn > OUTFIT_DEFAULT && !outfit_unlocked(worn)) {
            char why[48];
            snprintf(why, sizeof why, "worn in level %02X", MEM32(LEVEL));
            outfit_unlock(worn, why);
        }
    }
    /* The outfits his parts use (step 5: up to three models besides his own). */
    own = c ? own_outfit(MEM32(c + 0x68u)) : -1;
    for (int p = 0; c && p < OUTFIT_PART_COUNT; p++) {
        const int w = (int)s_part[p];
        if (w >= 0 && w != own)
            need[w] = 1;
    }
    for (int o = 0; o < OUTFIT_COUNT; o++) {
        Built *bt = &s_bt[o];
        if (bt->c && (bt->c != c || !need[o]
                      || (c && (MEM32(c + 0x4B0u) != bt->game_inst || MEM32(c + 0x3C8u) != bt->handle))
                      || MEM32(LEVEL) != bt->level))
            drop_built(o, !c ? "not Conker now" : !need[o] ? "not asked now" : "respawned or a new level");
    }
    for (int o = 0; o < OUTFIT_COUNT; o++)
        if (need[o] && !s_bt[o].c
            && va_ok(MEM32(c + 0x4B0u)) && va_ok(MEM32(c + 0x4C4u)) && va_ok(MEM32(c + 0x3C8u))
            && va_ok(MEM32(c + 0x4ECu)))  /* else not set up yet */
            build(c, o);
    ht_frame(c, own);               /* the hunter's trousers with his Legs (decision 25) */
    /* The accessories and the cigar's smoke (step 4, outfit_acc.c). */
    outfit_acc_frame(c);
}

/* A built outfit usable for his draw now: made for him, his drawn slot's instance and his
 * controller as then (else something else is in his slot: drawn as it is). */
static int built_ok(int o, uint32_t c, uint32_t slot)
{
    const Built *bt = &s_bt[o];
    return bt->c && bt->c == c && MEM32(c + 0x3C8u) == bt->handle
        && MEM32(c + 0x4B0u + slot * 4u) == bt->game_inst;
}

/* The outfit a part is drawn from now: the one asked for, or his own (Story, or a
 * model that couldn't be built here). */
static int part_outfit(int p, uint32_t c, int own, uint32_t slot)
{
    const int w = (int)s_part[p];
    return w < 0 || w == own || !built_ok(w, c, slot) ? own : w;
}

/* The models whose part bits don't split where the menu's parts do, mended by his joints
 * (fold_joints: what hangs only on folded joints draws as nothing). Seen 2026-12-04 by
 * folding joint groups (`outfit collapse`): the hunter's trousers hang on his thighs alone,
 * his coat tails on his hips and calves, all inside his body part (one trouser leg in each
 * of its two material groups, with a coat tail and the belt); The One's coat skirt hangs on
 * his legs, his trousers' piece at the waist on his hips.
 *   The hunter: his coat's long skirt hangs on his thighs with his trousers (folding the thighs
 * took the skirt), and his trousers have no part of their own: no fold or part split keeps one
 * without the other (two tries dropped the same night: a short jacket; coat pieces on his legs,
 * "squeezed at the hip": the user). Split per triangle instead, on the recording (ht_patch,
 * decision 25).
 *   The One's body without his legs: a pass of his legs part with his legs folded (the
 * trousers' waist fills his open coat; the user: "The One body leave transparency by
 * Conker's stomach/crotch area").
 *   The hunter's body without his legs: the same, his hips filling his open coat (the user: "a big
 * hole in his stomach/crotch"), pushed back along the camera's view (waist 2, FILL_PUSH) so
 * those come out in front of them (the user: "as if the shirt was tucked into Conker's pants").
 * Extra passes come after the parts' runs; the attachments are drawn by the first run with no
 * joint folded or pulled in (a hand's weapon on a folded joint would vanish). */
static void add_run(int outfit, int roles, uint32_t fold, int waist)
{
    if (s_runs.n >= MAX_RUNS)
        return;
    s_runs.outfit[s_runs.n] = outfit;
    s_runs.roles[s_runs.n] = roles;
    s_runs.waist[s_runs.n] = (uint8_t)waist;
    s_runs.fold[s_runs.n++] = fold;
}

static void run_rules(void)
{
    const int parts = s_runs.n;
    for (int k = 0; k < parts; k++) {
        const int o = s_runs.outfit[k], r = s_runs.roles[k];
        if (s_fills_off)
            continue;
        if (o == OUTFIT_THE_ONE && (r & ROLE_BODY) && !(r & ROLE_LEGS))
            add_run(OUTFIT_THE_ONE, ROLE_LEGS, J_LEGS, 2);
        if (o == OUTFIT_HUNTER && (r & ROLE_BODY) && !(r & ROLE_LEGS))
            add_run(OUTFIT_HUNTER, ROLE_LEGS, J_LEGS, 2);
    }
    s_runs.att_run = 0;
    for (int k = 0; k < s_runs.n; k++)
        if (!s_runs.fold[k] && !s_runs.waist[k]) {
            s_runs.att_run = k;
            break;
        }
}

/* Every one of his slots gets the outfit for the draw, not only the one drawn:
 * code inside the draw walks them all. Conker's fur count (0x00081FC0, from
 * char_render_pass) sends him "animTex_ConkerFur" at once, and its handler
 * (0x001DF940 -> 0x003F9AB0) sets that texture on each slot's copy using the
 * first slot's model: with only the drawn slot swapped, the outfit's model
 * met his own copies and read through them out of place (a crash in Windy,
 * 5 slots, 2026-12-04; in It's War, 3 slots, wrong writes that happened not
 * to crash).
 *
 * Step 5 (mix and match): his parts from up to three models, each drawn by a run of
 * char_render_pass's body of its own with only its parts shown (the head's run first),
 * all posed by his one skeleton. His own model's bits are put back after its run; ours
 * start from the bits they were built with. The Soldier's own cigar (decisions 13, 19,
 * his model's "_PART_CIGAR") goes with his head, as chosen. */
int outfit_draw_runs(uint32_t index)
{
    uint32_t c, slot, n;
    int own, src[OUTFIT_PART_COUNT];

    s_runs.c = 0;
    s_runs.n = 0;
    if (index != 0 || s_draw.c || s_draw.own_bits)
        return 1;
    c = MEM32(CHARS);
    if (!c || c != story_conker())
        return 1;
    own = own_outfit(MEM32(c + 0x68u));
    slot = MEM8(c + 0x3A8u);
    n = MEM8(c + 0x511u) ? MEM8(c + 0x511u) : 1u;
    if (n > MAX_SLOTS || slot >= n)
        return 1;
    for (int p = 0; p < OUTFIT_PART_COUNT; p++) {
        int k;
        src[p] = part_outfit(p, c, own, slot);
        for (k = 0; k < s_runs.n && s_runs.outfit[k] != src[p]; k++)
            ;
        if (k == s_runs.n) {
            s_runs.outfit[k] = src[p];
            s_runs.roles[k] = 0;
            s_runs.fold[k] = 0;
            s_runs.n++;
        }
        s_runs.roles[k] |= 1 << p;
    }
    /* Legs under another outfit's closed top (Default's hoodie, the soldier's jacket): the waist pulled in.
     * Not under the open coats (the hunter's, The One's): there the legs are meant to show, the coat's
     * tucked fill sits behind them, and the pull opened Default's shorts at the top of the crotch (the user
     * 2026-12-05: "Vampire hunter and the one still clip through the crotch of the original conker legs"). */
    for (int k = 0; k < s_runs.n; k++)
        s_runs.waist[k] = (s_runs.roles[k] & ROLE_LEGS) && !(s_runs.roles[k] & ROLE_BODY)
                          && src[OUTFIT_PART_BODY] != OUTFIT_HUNTER && src[OUTFIT_PART_BODY] != OUTFIT_THE_ONE;
    if (s_runs.n == 1 && s_runs.outfit[0] == own && !s_nhide && !s_collapse
        && !(own == OUTFIT_SOLDIER && !outfit_acc_soldier_cigar_shown())) {
        s_runs.n = 0;               /* his own model whole: nothing of ours */
        return 1;
    }
    run_rules();
    s_runs.c = c;
    s_runs.own = own;
    return s_runs.n;
}

/* Joints folded for a draw: each one's skin matrix (row vectors, [char+0x3C8] + j * 64) made to
 * send every vertex to the joint's own point (its bind position, joint record +0xC, through the
 * matrix), so whatever hangs on it alone draws as nothing; unfold_joints puts them back. The
 * joint records: [[char+0x4EC + slot * 4] + 0x34], 0x24 each (conker-notes 2026-11-10).
 * `pull` joints (not folded) are narrowed instead: world x and z (the skin matrices map his rest
 * pose to the world, y up) scaled round the joint's point by `f`, so what hangs on them comes in
 * sideways and keeps its height (the legs' waist under another top, J_WAIST; the coats' tucked fills).
 * Pulling them up as well opened a hole under The One's coat (2026-12-05, taken out); folding the
 * coats' fills' legs into the spine's point instead of the hip sockets changed nothing (taken out). */
static void joint_point(uint32_t m, uint32_t rec, float p[3])
{
    for (int k = 0; k < 3; k++)
        p[k] = MEMF(rec + 0xCu) * MEMF(m + (uint32_t)k * 4u) + MEMF(rec + 0x10u) * MEMF(m + 16u + (uint32_t)k * 4u)
             + MEMF(rec + 0x14u) * MEMF(m + 32u + (uint32_t)k * 4u) + MEMF(m + 48u + (uint32_t)k * 4u);
}

/* `push` (the open coats' fills, decision 28): the whole run moved `push` world units away from the
 * render camera along its own view rays (every joint scaled by k = 1 + push / the camera's distance
 * to his hips, round the camera's point): on screen it stays exactly where it was, only deeper, so
 * the other legs' waist in front of it within `push` wins the depth test (the user: "as if the shirt
 * was tucked into Conker's pants"), whatever the fill's shape. The render camera: [0x0084B868]
 * (inverse view) +0x80, as char_cam_inside reads it. */
static void fold_joints(uint32_t c, uint32_t slot, uint32_t mask, uint32_t pull, float f, float push)
{
    const uint32_t bones = MEM32(c + 0x3C8u), def = MEM32(c + 0x3C4u);
    const uint32_t skel = MEM32(c + 0x4ECu + slot * 4u), jt = va_ok(skel) ? MEM32(skel + 0x34u) : 0u;
    const int nj = va_ok(def) ? (int)MEM16(def + 0x10u) : 0;
    float e[3] = { 0.0f, 0.0f, 0.0f }, kp = 1.0f;
    s_folded.n = 0;
    if (!(mask | pull) && !(push > 0.0f))
        return;
    if (!va_ok(bones) || !va_ok(jt) || nj <= 0 || nj > 32)
        return;
    if (push > 0.0f) {
        const uint32_t rc = MEM32(0x0084B868u);
        float h[3], d2 = 0.0f;
        if (va_ok(rc)) {
            for (int k = 0; k < 3; k++)
                e[k] = MEMF(rc + 0x80u + (uint32_t)k * 4u);
            joint_point(bones, jt, h);      /* his hips (joint 0) */
            for (int k = 0; k < 3; k++)
                d2 += (h[k] - e[k]) * (h[k] - e[k]);
            if (d2 > 1.0f && d2 < 1e12f)
                kp = 1.0f + push / sqrtf(d2);
        }
    }
    for (int j = 0; j < nj; j++) {
        const uint32_t m = bones + (uint32_t)j * 64u, rec = jt + (uint32_t)j * 0x24u;
        float p[3];
        if (!((mask | pull) >> j & 1u) && kp == 1.0f)
            continue;
        for (int k = 0; k < 16; k++)
            s_folded.saved[s_folded.n][k] = MEMF(m + (uint32_t)k * 4u);
        s_folded.joint[s_folded.n++] = (uint8_t)j;
        joint_point(m, rec, p);
        if (mask >> j & 1u) {
            for (int k = 0; k < 12; k++)
                MEMF(m + (uint32_t)k * 4u) = 0.0f;
            for (int k = 0; k < 3; k++)
                MEMF(m + 48u + (uint32_t)k * 4u) = p[k];
        } else if (pull >> j & 1u) {
            for (int r = 0; r < 4; r++)     /* x' = f x + (1 - f) px, the same for z */
                for (int k = 0; k < 3; k += 2)
                    MEMF(m + (uint32_t)(r * 16 + k * 4)) *= f;
            MEMF(m + 48u) += (1.0f - f) * p[0];
            MEMF(m + 56u) += (1.0f - f) * p[2];
        }
        if (kp != 1.0f) {                   /* w' = e + kp (w - e): rows 0-2 times kp, the move kp t + (1 - kp) e */
            for (int k = 0; k < 12; k++)
                MEMF(m + (uint32_t)k * 4u) *= kp;
            for (int k = 0; k < 3; k++)
                MEMF(m + 48u + (uint32_t)k * 4u) = kp * MEMF(m + 48u + (uint32_t)k * 4u) + (1.0f - kp) * e[k];
        }
    }
    s_folded.bones = bones;
}

/* The ears bent round the drawn outfit's own points (the user 2026-12-31: one ear drawn out long in It's War, outfit
 * Default, photo mode's Sitting). His bones are made for the level's own model, and It's War's helmeted one has its two
 * ear joints elsewhere (45 140 17 against 15 169 3 in every other outfit's; the other 27 are the same): an ear of another
 * outfit swung round that point, the further off the more it bends. Both points stand in the models' joint records (+0xC,
 * as fold_joints reads them). An ear turns with the head but for its own bend round its point p, so with the point moved by
 * d its matrix's move grows by d x (the head's rows - the ear's). Put back with the folded joints (unfold_joints).
 * RECOMP_OUTFIT_EARS=0: as before. */
#define J_HEAD  8
#define J_EAR_1 14
#define J_EAR_2 15

static void fit_ears(uint32_t c, uint32_t slot, uint32_t our_skel)
{
    static int on = -1;
    const uint32_t bones = MEM32(c + 0x3C8u), def = MEM32(c + 0x3C4u), skel = MEM32(c + 0x4ECu + slot * 4u);
    const uint32_t his = va_ok(skel) ? MEM32(skel + 0x34u) : 0u, ours = va_ok(our_skel) ? MEM32(our_skel + 0x34u) : 0u;
    if (on < 0) {
        const char *e = getenv("RECOMP_OUTFIT_EARS");
        on = !e || *e != '0';
    }
    if (!on || !va_ok(bones) || !va_ok(def) || MEM16(def + 0x10u) != 29u || !va_ok(his) || !va_ok(ours) || his == ours)
        return;
    for (uint32_t j = J_EAR_1; j <= J_EAR_2; j++) {
        const uint32_t m = bones + j * 64u, h = bones + J_HEAD * 64u;
        float d[3];
        int folded = 0;
        for (int i = 0; i < s_folded.n; i++)
            folded |= s_folded.joint[i] == j;
        for (uint32_t k = 0; k < 3u; k++)
            d[k] = MEMF(ours + j * 0x24u + 0xCu + k * 4u) - MEMF(his + j * 0x24u + 0xCu + k * 4u);
        if (folded || s_folded.n >= 32 || !(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > 0.25f))
            continue;
        for (uint32_t k = 0; k < 16u; k++)
            s_folded.saved[s_folded.n][k] = MEMF(m + k * 4u);
        s_folded.joint[s_folded.n++] = (uint8_t)j;
        s_folded.bones = bones;
        for (uint32_t k = 0; k < 3u; k++)
            for (uint32_t r = 0; r < 3u; r++)
                MEMF(m + 48u + k * 4u) += d[r] * (MEMF(h + r * 16u + k * 4u) - MEMF(m + r * 16u + k * 4u));
    }
}

/* The waist pull's joints and factor for a run's kind (1 legs under another top, 2 the coats' tucked
 * fills; RECOMP_OUTFIT_WAIST=<mask hex>,<pull>,<tuck> or the console's `outfit waist` for research). */
static uint32_t s_waist_m = J_WAIST;
static float s_waist_k[4] = { 1.0f, WAIST_PULL, TUCK_PULL, FILL_PUSH };    /* [3]: the fills' push */

static void waist_pull(int kind, uint32_t *mask, float *f, float *push)
{
    static int read;
    uint32_t m = s_waist_m;
    float *k = s_waist_k;
    if (!read) {
        const char *e = getenv("RECOMP_OUTFIT_WAIST");
        read = 1;
        if (e && *e) {
            char *end;
            m = (uint32_t)strtoul(e, &end, 16);
            for (int i = 1; i < 4 && *end == ','; i++)
                k[i] = (float)strtod(end + 1, &end);
            s_waist_m = m;
            fprintf(stderr, "[OUTFIT] RECOMP_OUTFIT_WAIST: joints %08X pulled in to %.2f, tucked %.2f, pushed %.1f\n",
                    m, k[1], k[2], k[3]);
        }
    }
    *mask = m;
    *f = k[kind >= 0 && kind < 3 ? kind : 0];
    *push = kind == 2 ? k[3] : 0.0f;
}

void outfit_waist_set(uint32_t mask, float pull, float tuck, int fills, float push)
{
    s_waist_m = mask;
    s_waist_k[1] = pull;
    s_waist_k[2] = tuck;
    s_waist_k[3] = push;
    InterlockedExchange(&s_fills_off, !fills);
    fprintf(stderr, "[OUTFIT] waist: joints %08X pulled in to %.2f, tucked %.2f, pushed back %.1f, the coats' fills %s\n",
            mask, pull, tuck, push, fills ? "on" : "off");
}

void outfit_waist_get(uint32_t *mask, float *pull, float *tuck, int *fills, float *push)
{
    *mask = s_waist_m;
    *pull = s_waist_k[1];
    *tuck = s_waist_k[2];
    *fills = !s_fills_off;
    *push = s_waist_k[3];
}

static void unfold_joints(void)
{
    for (int i = s_folded.n - 1; i >= 0; i--)
        for (int k = 0; k < 16; k++)
            MEMF(s_folded.bones + (uint32_t)s_folded.joint[i] * 64u + (uint32_t)k * 4u) = s_folded.saved[i][k];
    s_folded.n = 0;
}

void outfit_collapse_joints(uint32_t mask)
{
    InterlockedExchange(&s_collapse, (LONG)mask);
    fprintf(stderr, "[OUTFIT] joints folded for his draws: %08X\n", mask);
}

int outfit_draw_begin(uint32_t index, int run)
{
    const uint32_t c = s_runs.c;
    uint32_t slot, n;
    int o, roles, flags = OUTFIT_DRAW_SWAPPED;

    if (index != 0 || !c || run < 0 || run >= s_runs.n || s_draw.c || s_draw.own_bits
        || MEM32(CHARS) != c)
        return 0;
    o = s_runs.outfit[run];
    roles = s_runs.roles[run];
    slot = MEM8(c + 0x3A8u);
    n = MEM8(c + 0x511u) ? MEM8(c + 0x511u) : 1u;
    if (roles & ROLE_HEAD)
        flags |= OUTFIT_DRAW_HEAD;
    if (run != s_runs.att_run) {        /* his attachments drawn by one run only */
        flags |= OUTFIT_DRAW_EXTRA;
        s_draw.extra = 1;
    }
    {
        uint32_t pull = 0;
        float f = 1.0f, push = 0.0f;
        if (s_runs.waist[run])
            waist_pull(s_runs.waist[run], &pull, &f, &push);
        fold_joints(c, slot, (uint32_t)s_collapse | s_runs.fold[run], pull & ~((uint32_t)s_collapse | s_runs.fold[run]), f,
                    push);
    }
    if (o == s_runs.own) {
        /* His own model: its parts' bits for this run, put back in outfit_draw_end. */
        const uint32_t copy = MEM32(c + 0x4C4u + slot * 4u);
        const uint32_t bits = va_ok(copy) ? MEM32(copy + 0xCu) : 0u;
        const PartMap *m = part_map(inst_scene(MEM32(c + 0x4B0u + slot * 4u)), o);
        if (m && va_ok(bits) && m->nbytes <= BITS_MAX) {
            s_draw.own_bits = bits;
            s_draw.own_nbytes = m->nbytes;
            for (int i = 0; i < m->nbytes; i++)
                s_draw.own_saved[i] = MEM8(bits + (uint32_t)i);
            mask_parts(copy, m, roles, 1);
            move_pieces(m);
        }
        return flags;
    }
    {
        const Built *bt = &s_bt[o];
        const PartMap *m = part_map(inst_scene(bt->inst), o);
        s_draw.c = c;
        s_draw.n = n;
        mirror_parts(&s_bt[o], MEM32(c + 0x4C4u + slot * 4u));
        eyes_follow(c, bt);
        mask_parts(bt->copy, m, roles, 0);
        move_pieces(m);
        fit_ears(c, slot, bt->skel);
        for (uint32_t s = 0; s < n; s++) {
            s_draw.inst[s] = MEM32(c + 0x4B0u + s * 4u);
            s_draw.copy[s] = MEM32(c + 0x4C4u + s * 4u);
            s_draw.skel[s] = MEM32(c + 0x4ECu + s * 4u);
            MEM32(c + 0x4B0u + s * 4u) = bt->inst;
            MEM32(c + 0x4C4u + s * 4u) = bt->copy;
            MEM32(c + 0x4ECu + s * 4u) = bt->skel;
        }
    }
    return flags;
}

void outfit_draw_end(void)
{
    const uint32_t c = s_draw.c;
    unmove_pieces();
    unfold_joints();
    if (s_draw.own_bits) {
        for (int i = 0; i < s_draw.own_nbytes; i++)
            MEM8(s_draw.own_bits + (uint32_t)i) = s_draw.own_saved[i];
        s_draw.own_bits = 0;
    }
    s_draw.extra = 0;
    if (!c)
        return;
    for (uint32_t s = 0; s < s_draw.n; s++) {
        MEM32(c + 0x4B0u + s * 4u) = s_draw.inst[s];
        MEM32(c + 0x4C4u + s * 4u) = s_draw.copy[s];
        MEM32(c + 0x4ECu + s * 4u) = s_draw.skel[s];
    }
    s_draw.c = 0;
}

int outfit_draw_extra(void)
{
    return s_draw.extra;
}

void outfit_hide_parts(const char *const *words, int n)
{
    s_nhide = 0;
    for (int i = 0; i < n && s_nhide < 8; i++)
        if (words[i] && words[i][0])
            snprintf(s_hide[s_nhide++], sizeof s_hide[0], "%s", words[i]);
    InterlockedIncrement(&s_hide_gen);
    fprintf(stderr, "[OUTFIT] parts hidden by the console: %d word(s)%s%s\n", s_nhide,
            s_nhide ? ", first " : "", s_nhide ? s_hide[0] : "");
}

/* One model's parts: "name#bit+role" ('+' shown in its copy now, '-' hidden). */
static int parts_of(char *out, int size, const char *who, uint32_t scene, uint32_t copy, int outfit)
{
    const PartMap *m = part_map(scene, outfit);
    const uint32_t t = va_ok(scene) ? MEM32(scene + 0x14u) : 0u, bits = va_ok(copy) ? MEM32(copy + 0xCu) : 0u;
    int k = snprintf(out, (size_t)size, "%s:", who);
    char nm[64];
    if (!m || !va_ok(t))
        return k + snprintf(out + k, (size_t)(size - k), " (no parts) ");
    for (uint32_t i = 0; i < MEM32(t) && i < 64u && k < size - 90; i++) {
        const uint32_t e = MEM32(t + 4u) + i * 20u, b = MEM32(e + 8u);
        const char *s;
        int r = 0;
        copy_name(MEM32(e), nm, sizeof nm);
        for (int j = 0; j < m->n; j++)
            if (m->bit[j] == b)
                r = m->role[j];
        s = strstr(nm, "_PART_") ? strstr(nm, "_PART_") : nm;     /* "|group1|" left out */
        k += snprintf(out + k, (size_t)(size - k), " %s#%u%c%s%s%s", s, b,
                      va_ok(bits) && b < 0x800u ? ((MEM8(bits + (b >> 3)) & (0x80u >> (b & 7u))) ? '+' : '-') : '?',
                      r & ROLE_HEAD ? "H" : "", r & ROLE_BODY ? "B" : "", r & ROLE_LEGS ? "L" : "");
    }
    return k + snprintf(out + k, (size_t)(size - k), ";");
}

/* Research (step 5): a model's node tree to the log (conker-notes 2026-11-25 "Blood in
 * Conker's eyes": node +4 type, +6 pass flags, +0x10 class (name at +0), +0x14 child, +0x18
 * next, +0x20 / +0x24 jump slot / end); type 7 (ndVisibility) and 0x0A nodes with their
 * first bytes. */
static uint32_t s_tree_root;            /* the walk stays within 2 MB of it (one model's data) */

static int tree_ok(uint32_t p)
{
    return p && !(p & 3u) && va_ok(p) && (p > s_tree_root ? p - s_tree_root : s_tree_root - p) < 0x200000u;
}

static void tree_walk(uint32_t node, int depth, int *count)
{
    for (; tree_ok(node) && depth < 24 && *count < 600; node = MEM32(node + 0x18u)) {
        char line[400];
        const uint32_t type = MEM16(node + 4u);
        int k = snprintf(line, sizeof line, "[OUTFIT] tree %*stype %X flags %X +10 %08X slot %X end %X @%08X",
                         depth * 2, "", type, MEM16(node + 6u), MEM32(node + 0x10u), MEM32(node + 0x20u),
                         MEM32(node + 0x24u), node);
        if (type == 7u)                 /* ndVisibility: +0x30 / +0x34 its range, +0x38 the part's bit */
            k += snprintf(line + k, sizeof line - (size_t)k, " VIS range %X..%X bit %u", MEM32(node + 0x30u),
                          MEM32(node + 0x34u), MEM32(node + 0x38u));
        fprintf(stderr, "%s\n", line);
        (*count)++;
        if (MEM32(node + 0x14u))
            tree_walk(MEM32(node + 0x14u), depth + 1, count);
    }
}

/* Research: one visibility node (by the start of its range, +0x30) of a model pointed at
 * another part's bit, to see what it holds; reset puts every one back. */
static struct {
    int n;
    uint32_t node[8], was[8];
} s_vis_try;

static uint32_t vis_find(uint32_t node, uint32_t root, uint32_t start, int depth)
{
    for (; node_ok(node, root) && depth < 24; node = MEM32(node + 0x18u)) {
        uint32_t f;
        if (MEM16(node + 4u) == 7u && MEM32(node + 0x30u) == start)
            return node;
        if ((f = vis_find(MEM32(node + 0x14u), root, start, depth + 1)) != 0)
            return f;
    }
    return 0;
}

int outfit_vis_try(int outfit, uint32_t start, int bit)
{
    const uint32_t c = story_conker();
    uint32_t inst, scene, root, node;
    if (bit < 0) {                      /* reset */
        for (int i = s_vis_try.n - 1; i >= 0; i--)
            MEM32(s_vis_try.node[i] + 0x38u) = s_vis_try.was[i];
        s_vis_try.n = 0;
        return 1;
    }
    if (!c || s_vis_try.n >= 8)
        return 0;
    inst = outfit >= 0 && outfit < OUTFIT_COUNT && s_bt[outfit].c == c ? s_bt[outfit].inst : MEM32(c + 0x4B0u);
    scene = inst_scene(inst);
    if (!va_ok(scene) || !va_ok(MEM32(scene + 8u)))
        return 0;
    root = MEM32(MEM32(scene + 8u));
    node = vis_find(root, root, start, 0);
    if (!node)
        return 0;
    s_vis_try.node[s_vis_try.n] = node;
    s_vis_try.was[s_vis_try.n++] = MEM32(node + 0x38u);
    MEM32(node + 0x38u) = (uint32_t)bit;
    fprintf(stderr, "[OUTFIT] visibility node %08X (range %X..%X) of %s: bit %u -> %d\n", node, start,
            MEM32(node + 0x34u), outfit_name(outfit), s_vis_try.was[s_vis_try.n - 1], bit);
    return 1;
}

void outfit_tree_log(int outfit)
{
    const uint32_t c = story_conker();
    uint32_t inst, scene;
    int count = 0;
    if (!c)
        return;
    inst = outfit >= 0 && outfit < OUTFIT_COUNT && s_bt[outfit].c == c ? s_bt[outfit].inst : MEM32(c + 0x4B0u);
    scene = inst_scene(inst);
    fprintf(stderr, "[OUTFIT] tree of %s (instance %08X, model %08X flags %X, scene %08X)\n",
            inst == MEM32(c + 0x4B0u) ? "his own model" : outfit_name(outfit), inst, MEM32(inst + 0x24u),
            va_ok(MEM32(inst + 0x24u)) ? MEM16(MEM32(inst + 0x24u) + 0xCu) : 0u, scene);
    if (va_ok(scene) && va_ok(MEM32(scene + 8u))) {
        s_tree_root = MEM32(MEM32(scene + 8u));
        tree_walk(s_tree_root, 0, &count);
    }
}

/* Research (decision 25, the hunter's legs): his model's recordings, the draws in them and
 * the vertex arrays they read, looked at outside the game. Files go where the console says
 * (_work: game data, never committed). */
long outfit_dump_mem(uint32_t va, uint32_t n, const char *path)
{
    FILE *f;
    uint8_t buf[4096];
    long done = 0;
    if (!n || n > 0x1000000u || !(f = fopen(path, "wb")))
        return -1;
    while (n) {
        const uint32_t k = n < (uint32_t)sizeof buf ? n : (uint32_t)sizeof buf;
        if (!conker_Peek(va, buf, k))
            break;
        fwrite(buf, 1, k, f);
        va += k;
        n -= k;
        done += (long)k;
    }
    fclose(f);
    return done;
}

static void dump_nodes(FILE *f, uint32_t node, int depth, int *count, const char *dir, const char *tag, long *bytes)
{
    for (; tree_ok(node) && depth < 24 && *count < 600; node = MEM32(node + 0x18u)) {
        fprintf(f, "%*snode %08X type %X flags %X slot %X end %X:", depth * 2, "", node, MEM16(node + 4u),
                MEM16(node + 6u), MEM32(node + 0x20u), MEM32(node + 0x24u));
        for (uint32_t k = 0; k < 0x80u; k += 4u)
            fprintf(f, " %08X", MEM32(node + k));
        fprintf(f, "\n");
        if (MEM16(node + 4u) == 0x14u)          /* ndStaticPushBuffer: its two recordings */
            for (int i = 0; i < 2; i++) {
                const uint32_t pb = MEM32(node + 0x30u + (uint32_t)i * 4u);
                const uint32_t data = va_ok(pb) ? MEM32(pb + 4u) : 0u, size = va_ok(pb) ? MEM32(pb + 0xCu) : 0u;
                char path[300];
                long w = -1;
                if (va_ok(data) && size && size < 0x400000u) {
                    snprintf(path, sizeof path, "%s/%s_rec%d.bin", dir, tag, i);
                    w = outfit_dump_mem(data, size, path);
                    if (w > 0)
                        *bytes += w;
                }
                fprintf(f, "%*srecording %d: object %08X data %08X size %X saved %ld\n", depth * 2, "", i, pb,
                        data, size, w);
            }
        (*count)++;
        if (MEM32(node + 0x14u))
            dump_nodes(f, MEM32(node + 0x14u), depth + 1, count, dir, tag, bytes);
    }
}

long outfit_dump(int outfit, const char *dir)
{
    const uint32_t c = story_conker();
    uint32_t inst, scene;
    char path[300];
    FILE *f;
    long bytes = 0;
    int count = 0;
    if (!c)
        return -1;
    inst = outfit >= 0 && outfit < OUTFIT_COUNT && s_bt[outfit].c == c ? s_bt[outfit].inst : MEM32(c + 0x4B0u);
    scene = inst_scene(inst);
    if (!va_ok(scene) || !va_ok(MEM32(scene + 8u)))
        return -1;
    snprintf(path, sizeof path, "%s/%s_nodes.txt", dir, outfit >= 0 ? outfit_name(outfit) : "own");
    if (!(f = fopen(path, "w")))
        return -1;
    fprintf(f, "%s: instance %08X model %08X scene %08X\n", inst == MEM32(c + 0x4B0u) ? "his own model"
            : outfit_name(outfit), inst, MEM32(inst + 0x24u), scene);
    s_tree_root = MEM32(MEM32(scene + 8u));
    dump_nodes(f, s_tree_root, 0, &count, dir, outfit >= 0 ? outfit_name(outfit) : "own", &bytes);
    fclose(f);
    return bytes;
}

void outfit_parts_line(char *out, int size)
{
    const uint32_t c = story_conker();
    int k = 0;
    char who[48], name[40];
    out[0] = 0;
    if (!c) {
        snprintf(out, (size_t)size, "not Conker in his outfits now");
        return;
    }
    snprintf(who, sizeof who, "his own (%s)", model_name(MEM32(c + 0x68u), name, sizeof name));
    k += parts_of(out + k, size - k, who, inst_scene(MEM32(c + 0x4B0u)), MEM32(c + 0x4C4u),
                  own_outfit(MEM32(c + 0x68u)));
    for (int o = 0; o < OUTFIT_COUNT && k < size - 100; o++)
        if (s_bt[o].c == c) {
            snprintf(who, sizeof who, " %s", outfit_name(o));
            k += parts_of(out + k, size - k, who, inst_scene(s_bt[o].inst), s_bt[o].copy, o);
        }
    fprintf(stderr, "[OUTFIT] parts: %s\n", out);
}

int outfit_pupil_copies(uint32_t c, uint32_t *inst, uint32_t *copy, int max)
{
    int n = 0;
    for (int o = 0; c && o < OUTFIT_COUNT && n < max; o++)
        if (s_bt[o].c == c && va_ok(s_bt[o].inst) && va_ok(s_bt[o].copy)) {
            inst[n] = s_bt[o].inst;
            copy[n++] = s_bt[o].copy;
        }
    return n;
}

void outfit_char_removed(uint32_t c)
{
    for (int o = 0; c && o < OUTFIT_COUNT; o++)
        if (c == s_bt[o].c)
            drop_built(o, "the game removed him");
    if (c && c == MEM32(CHARS))
        outfit_acc_char_removed(c);     /* his effects go with him */
}

uint32_t outfit_story_conker(void)
{
    return story_conker();
}

uint32_t outfit_menu_conker(void)
{
    const uint32_t c = story_conker();
    return c ? c : outfit_suit_worn(MEM32(CHARS)) ? MEM32(CHARS) : 0;
}

int outfit_drawn_part(int part)
{
    const uint32_t c = story_conker();
    if (!c || part < 0 || part >= OUTFIT_PART_COUNT)
        return -1;
    return part_outfit(part, c, own_outfit(MEM32(c + 0x68u)), MEM8(c + 0x3A8u));
}

int outfit_drawn(void)
{
    return outfit_drawn_part(OUTFIT_PART_HEAD);
}

int outfit_head_story(void)
{
    return (int)s_part[OUTFIT_PART_HEAD] == OUTFIT_GAME;
}

int outfit_menu_ok(void)
{
    return !MEM8(MULTI);            /* a multiplayer match: his outfits are single player's */
}

void outfit_state(char *out, int size)
{
    const uint32_t c = MEM32(CHARS);
    const int want = outfit_get();
    const int own = va_ok(c) ? own_outfit(MEM32(c + 0x68u)) : -1;
    const char *saved = settings_get("outfit");
    char drawn[80];
    if (!story_conker())
        snprintf(drawn, sizeof drawn, "nothing of ours");
    else
        snprintf(drawn, sizeof drawn, "head %s, body %s, legs %s", outfit_name(outfit_drawn_part(0)),
                 outfit_name(outfit_drawn_part(1)), outfit_name(outfit_drawn_part(2)));
    snprintf(out, (size_t)size, "outfit asked: %s (head %s, body %s, legs %s; saved pick: %s); the game's "
             "here: %s; drawn: %s; unlocked: default%s%s%s%s",
             outfit_name(want), outfit_name((int)s_part[0]), outfit_name((int)s_part[1]),
             outfit_name((int)s_part[2]), saved ? saved : "?",
             own >= 0 ? outfit_name(own) : outfit_suit_worn(c) ? "the Vault suit (ours)" : "not Conker",
             drawn, outfit_unlocked(OUTFIT_HUNTER) ? " hunter" : "", outfit_unlocked(OUTFIT_SOLDIER) ? " soldier" : "",
             outfit_unlocked(OUTFIT_THE_ONE) ? " theone" : "", outfit_unlocked(OUTFIT_SUIT) ? " suit" : "");
}
