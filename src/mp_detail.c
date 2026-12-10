/* Detailed multiplayer characters (to-do 314; research docs/research/mp/314-plan.md).
 *
 * A match draws each class with the model the class-select lobby shows (finer, furred)
 * instead of its match model. giacomozama's recomp did this first (GPL: the idea only,
 * this is our own code, the same way as our outfit picker's step 1, src/outfit.c).
 * F2 Graphics "Detailed multiplayer characters" (settings.ini mp_detail, RECOMP_MP_DETAIL;
 * on by default, the user 2026-12-06); console `mpdetail` (--debug).
 *
 * Loading: the level's package list ([0x008758C8], rebuilt by 0x002AABB0 at every level
 * load: each entry +4 next, +0x10 "needed" byte, +0x14 its name) gets the classes in use
 * as "Characters\Multi\<class>" from 0x002B6690 (0x002AA660: ecx the folder, eax the
 * name, stack the list and the byte; ret 8; [[0x006BD92C]+4] == 1 = the Future era).
 * Right after it, all six classes of the match's era for both teams get their
 * "Characters\MultiFrontend\<class>" package the same way (the names from the game's own
 * table of them, 0x0068C848, 12 bytes an entry; ecx "Characters" 0x00607EE0), so the game
 * loads the select models with the match (0x002AA820) and drops them at the next level
 * that doesn't ask. All six, not only the flagged ones: an mpstart match had Sky Jockey
 * bots with that class's flag off (their match model loaded on demand). About 0.4 MB of
 * graphics memory each, 12 in a match. Only when the option is on as the match loads.
 *
 * The models' ids: the front end registers each class's four models with consecutive ids
 * (0x002347D0, frontend_multi.cpp): id "Multi\<class>", id + 1 "MultiFrontend\<class>",
 * + 2 "MultiLOD\", + 3 "MultiLOD2\" (the names table 0x006A58F0, filled at run time). A
 * character's drawn instance (slot 0, +0x4B0) is the game's download record: +0x18 = the
 * model id it was made for.
 *
 * Building (frame start, never in the draw): the select model's instance (0x00086440),
 * a copy of its scene (0x003ED030 size, 0x002AF0E0 memory, 0x000865C0 fill) and the
 * character's own animation controller handed to it through slot 0 for the call
 * (0x002B3510, ecx the character, ebx the bone handle +0x3C8), as outfit.c's build. A new
 * instance (a respawn, a class change) builds again; new bones only (the game parks a
 * character's bones while no viewport sees it) hand the controller again. The copy is
 * freed (0x003E7080) the frame after it is dropped.
 *
 * Drawing: only for the draw, only slot 0 and only when the LOD pick +0x3A8 is 0, the
 * select model's instance, copy and skeleton node go into +0x4B0 / +0x4C4 / +0x4EC: the
 * character draw 0x0007FB00 (every pass), and the kind 8 pass that 0x0007F4D0 draws by
 * itself (from its 0x0007F850 call, after the LOD pick, to its return). Everything else
 * keeps reading the match model (the camera's height, the effects' locator indexes: a
 * swap outside the draw crashed for giacomozama at 0x000C9356). The split-screen rules
 * (LOD >= 1 for 3-4 viewers, players 3+ with two) come with the LOD pick. Parts the game
 * hides on the match model (an arm shot off: its copy's bit, +0xC) are hidden on ours by
 * name before each draw.
 *
 * The match model stays (the game's effects use its own tables; giacomozama's list): a
 * cloaked Sneeker (controller +0x624; drawn by pass 10 anyway), a Sneeker's shield
 * (controller +0x5DD), characters of kind +0x64 0x3D / 0x3F (0x3D is hidden from enemies
 * like a cloak, 0x00348B40), and a character whose head was shot off (controller +0x570,
 * set by 0x00132AA0 until the respawn; the user's ask: the original's headless look).
 *
 * The Tediz Thermophile (CombatTediz...Poisoner): its select model's helmet is in the second
 * (see-through) list, which only the translucent pass 2 draws (0x000800A9-0x000801AE; the draw's
 * case table 0x000805C8 / 0x000805B0), and it doesn't show in a match: drawing that list with
 * blending off or depth writes on changed nothing (the model's recording sets its own states;
 * 2026-12-06). So its character draw runs twice: ours with its head parts hidden, then the
 * match model with only its head parts (the helmet), attachments drawn by the first run only
 * (RECOMP_MP_DETAIL_HELMET / `mpdetail helmet` 0: the whole match model instead). */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <windows.h>    /* native Linux: src/compat/posix's (LONG, InterlockedExchange) */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "mp_detail.h"
#include "warp.h"           /* conker_LevelLoading */
#include "follow_cam.h"     /* follow_target (research) */

extern void sub_00086440(void);     /* model instance: eax = model id, edi = another type */
extern void sub_003ED030(void);     /* a scene copy's size: ecx = the scene */
extern void sub_002AF0E0(void);     /* debug malloc (size, file, line, -1), cdecl */
extern void sub_000865C0(void);     /* fill a scene copy (scene, copy), cdecl */
extern void sub_002B3510(void);     /* hand the controller to each model: ecx = char, ebx = handle */
extern void sub_003E7080(void);     /* free (ptr), cdecl */
extern void sub_002AA660(void);     /* a package into the level's list: ecx folder, eax name; (list, needed) ret 8 */
extern void sub_00132AA0(void);     /* the head shot off (attacker, victim), cdecl (research) */

extern int conker_asset_status(const char *path);   /* recomp_manual.c: -1 = no record, 0 = loaded */

#define CHARS       0x0084A5F8u     /* -> character 0 (0x6D0 each) */
#define LEVEL       0x007FA1F8u
#define MULTI       0x007819D5u     /* multiplayer match */
#define NAMES       0x006A58F0u     /* model names by id */
#define NAMES_N     0x205u
#define PKG_LIST    0x008758C8u     /* -> the level's package list */
#define MP_SETUP    0x006BD92Cu     /* -> the match setup: +4 == 1 the Future era */
#define FE_TABLE    0x0068C848u     /* "Characters\MultiFrontend\<class>" x 24, 12 bytes each */
#define CHARACTERS  0x00607EE0u     /* "Characters" */
#define DL_LIST     0x00847234u     /* -> the first download record (+4 next) */
#define STAND_IN    0x0075DB48u     /* the instance a missing model gets */
#define MAX_CHARS   64
#define MAX_SLOTS   5
#define MAX_TRIES   30              /* frames to wait for a new instance's scene */
#define BITS_MAX    32              /* a copy's shown-bits bytes we keep */
#define MAX_PAIRS   64
#define FE_PREFIX   "Characters\\MultiFrontend\\"

typedef struct {
    uint32_t c, level, game_inst, handle;   /* the character as when built */
    uint32_t inst, copy, skel, id;          /* the select model's instance, copy, skeleton node, id */
    int poisoner;                           /* a Thermophile (CombatTediz...Poisoner: its helmet) */
    int his_n;                              /* the match model's parts (bit, is the head) */
    uint16_t his_bit[16];
    uint8_t his_head[16];
    int our_nhead;                          /* our head parts' bits */
    uint16_t our_head[4];
    int npairs;                             /* parts both models name alike */
    uint16_t pair[MAX_PAIRS][2];            /* (the match model's bit, ours) */
    uint8_t base[BITS_MAX];                 /* our copy's shown bits as built */
    uint8_t his_base[BITS_MAX];             /* the match copy's shown bits when built (research) */
    int nbytes;
    uint64_t hidden_logged;                 /* pairs whose hiding was logged (research) */
    int headless_logged;
} Built;

static Built s_bt[MAX_CHARS];
static struct { uint32_t c, level, game_inst; int tries, refused; } s_try[MAX_CHARS];
static uint32_t s_stale[MAX_CHARS];         /* copies to free at the next frame start */
static int s_nstale;
static volatile LONG s_opt = -1;            /* the option (settings / RECOMP_MP_DETAIL); -1 unread */
static volatile LONG s_env_load;            /* RECOMP_MP_DETAIL=load: loaded, drawn on nobody */
static volatile LONG s_con_want = MP_DETAIL_UNSET;
static volatile LONG s_con_load = -1;
static volatile LONG s_log;                 /* RECOMP_MP_DETAIL_LOG=1 / mpdetail log on: research lines */
static volatile LONG s_helmet = 1;          /* the Tediz Thermophile: 1 the match model's head on ours,
                                               0 the whole match model */
static volatile LONG s_poisoner;            /* RECOMP_MP_DETAIL_POISONER=1: the Thermophile as it comes */
static volatile LONG s_headmode;            /* after a headshot: 0 = ours with its head hidden (the game's neck
                                               stump, head_bits on +0x588, sits on it), 1 = the match model */
static volatile LONG s_headshot_ask;        /* research: a character whose head comes off next frame */
static int s_queued;                        /* select packages asked for at the last match load */
static uint32_t s_logged_ids[32];           /* models whose parts were logged (research) */
static int s_nlogged;
static uint32_t s_not_loaded_level = 0xFFFFFFFFu;   /* "isn't loaded" said for this level */
static struct {
    int on, run, poisoner;          /* run 1: the match model's head run (the Thermophile) */
    uint32_t c, inst, copy, skel;
    uint32_t bits;                  /* run 1: the match copy's bits, saved[] put back after */
    uint8_t saved[BITS_MAX];
} s_draw;
static uint32_t s_run0_c;           /* the Thermophile whose run 0 drew ours headless (run 1 may follow) */
static int s_k8;                            /* the kind 8 pass's swap is open */
static struct {                             /* counters for the status line (tests) */
    unsigned builds, rehands, drops, swaps, k8, cloak, shield, kind, headless, lod, heads;
} s_n;

typedef struct { uint32_t eax, ecx, ebx, edi; } Regs;

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

/* A call into the game: the registers given, the arguments pushed, a return address
 * pushed (popped by the callee); everything put back after. Returns eax. */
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

static void guest_str(uint32_t p, char *buf, int size)
{
    int i = 0;
    if (va_ok(p))
        for (; i < size - 1 && MEM8(p + (uint32_t)i); i++)
            buf[i] = (char)MEM8(p + (uint32_t)i);
    buf[i] = 0;
}

static void model_name(uint32_t id, char *buf, int size)
{
    guest_str(id < NAMES_N ? MEM32(NAMES + id * 4u) : 0u, buf, size);
}

/* The scene of an instance; 0 = none. */
static uint32_t inst_scene(uint32_t inst)
{
    uint32_t data = va_ok(inst) ? MEM32(inst + 0x24u) : 0u;
    return va_ok(data) ? MEM32(data + 8u) : 0u;
}

/* The model data's flags word (the draw's lists: 1 first, 2 see-through, 0x20, 8 fur). */
static uint32_t inst_flags(uint32_t inst)
{
    uint32_t data = va_ok(inst) ? MEM32(inst + 0x24u) : 0u;
    return va_ok(data) ? MEM16(data + 0xCu) : 0u;
}

static void read_env(void)
{
    const char *e;
    if (s_opt >= 0)
        return;
    e = getenv("RECOMP_MP_DETAIL_LOG");
    InterlockedExchange(&s_log, e && *e == '1');
    e = getenv("RECOMP_MP_DETAIL_POISONER");
    InterlockedExchange(&s_poisoner, e && *e == '1');
    e = getenv("RECOMP_MP_DETAIL_HELMET");
    if (e && *e)
        InterlockedExchange(&s_helmet, atoi(e) != 0);
    e = getenv("RECOMP_MP_DETAIL_HEAD");
    if (e && *e)
        InterlockedExchange(&s_headmode, *e != '0');
    /* settings.ini mp_detail reaches us as RECOMP_MP_DETAIL (settings.c's apply_env) */
    e = getenv("RECOMP_MP_DETAIL");
    if (e && !_stricmp(e, "load")) {
        InterlockedExchange(&s_env_load, 1);
        InterlockedExchange(&s_opt, 0);
    } else
        InterlockedExchange(&s_opt, !(e && *e == '0'));
    fprintf(stderr, "[MPDETAIL] detailed multiplayer characters %s (RECOMP_MP_DETAIL=%s)%s\n",
            s_opt ? "on" : s_env_load ? "loaded, drawn on nobody" : "off", e && *e ? e : "unset",
            s_log ? "; research lines on" : "");
}

static int want(void)
{
    read_env();
    if (s_con_want != MP_DETAIL_UNSET)
        return (int)s_con_want;
    return s_opt ? MP_DETAIL_ALL : MP_DETAIL_NONE;
}

static int load_on(void)
{
    read_env();
    if (s_con_load >= 0)
        return s_con_load > 0;
    return s_opt > 0 || s_env_load > 0;
}

void mp_detail_set_option(int on)
{
    read_env();
    InterlockedExchange(&s_opt, on ? 1 : 0);
    InterlockedExchange(&s_con_want, MP_DETAIL_UNSET);
    InterlockedExchange(&s_con_load, -1);
    fprintf(stderr, "[MPDETAIL] the option %s (%s)\n", on ? "on" : "off",
            on ? "the select models load with the next match" : "the match models from now on");
}

void mp_detail_want(int who)
{
    read_env();
    InterlockedExchange(&s_con_want, who);
    if (who != MP_DETAIL_NONE && who != MP_DETAIL_UNSET)
        InterlockedExchange(&s_con_load, 1);
}

void mp_detail_set_load(int on)
{
    read_env();
    InterlockedExchange(&s_con_load, on < 0 ? -1 : on ? 1 : 0);
}

/* ── Loading ─────────────────────────────────────────────────────────────────────────── */

void mp_detail_queue(void)
{
    uint32_t head, setup;
    int n = 0, future;
    char names[700] = "", root[16];

    s_queued = 0;
    if (!load_on() || !MEM8(MULTI))
        return;
    head = MEM32(PKG_LIST);
    setup = MEM32(MP_SETUP);
    guest_str(CHARACTERS, root, sizeof root);
    if (!va_ok(head) || !va_ok(setup) || strcmp(root, "Characters")) {
        fprintf(stderr, "[MPDETAIL] the package list or the game's names aren't as expected: "
                "select models not loaded\n");
        return;
    }
    future = MEM32(setup + 4u) == 1u;
    for (uint32_t k = 0; k < 24; k++) {
        const uint32_t path = MEM32(FE_TABLE + k * 12u);
        const char *cls;
        char nm[96];
        guest_str(path, nm, sizeof nm);
        if (_strnicmp(nm, FE_PREFIX, sizeof FE_PREFIX - 1))
            continue;
        cls = nm + sizeof FE_PREFIX - 1;
        if ((strstr(cls, "WWII") != NULL) == future)
            continue;               /* the other era */
        {
            Regs r = { 0 };
            const uint32_t a[2] = { head, 1u };
            r.eax = path + 11u;     /* "MultiFrontend\<class>", after "Characters\" */
            r.ecx = CHARACTERS;
            game_call(sub_002AA660, &r, a, 2);
        }
        n++;
        if (strlen(names) + strlen(cls) + 3 < sizeof names) {
            strcat(names, " ");
            strcat(names, cls);
        }
    }
    s_queued = n;
    fprintf(stderr, "[MPDETAIL] level %02X (%s era): %d select model(s) asked for with the match:%s\n",
            MEM8(LEVEL), future ? "Future" : "WWII", n, names);
}

/* ── Building ────────────────────────────────────────────────────────────────────────── */

static void drop(int i, const char *why)
{
    Built *bt = &s_bt[i];
    if (!bt->c)
        return;
    if (bt->copy && s_nstale < MAX_CHARS)
        s_stale[s_nstale++] = bt->copy;
    if (s_log)
        fprintf(stderr, "[MPDETAIL] character %d: dropped (%s)\n", i, why);
    s_n.drops++;
    memset(bt, 0, sizeof *bt);
}

static void refuse(int i, const char *fmt, const char *what)
{
    if (s_try[i].refused)
        return;
    s_try[i].refused = 1;
    fprintf(stderr, "[MPDETAIL] character %d not drawn with its select model: ", i);
    fprintf(stderr, fmt, what);
    fputc('\n', stderr);
}

/* Instance is one of the game's live download records. */
static int inst_live(uint32_t inst)
{
    int guard = 0;
    for (uint32_t r = MEM32(DL_LIST); va_ok(r) && guard < 4000; r = MEM32(r + 4u), guard++)
        if (r == inst)
            return 1;
    return 0;
}

/* A scene's part table: [scene+0x14] = { count, entries }, 20 bytes an entry: +0 the name,
 * +8 the bit in a copy's [copy+0xC] bytes (0x80 >> n). */
static int parts(uint32_t scene, uint32_t *ents)
{
    uint32_t t = va_ok(scene) ? MEM32(scene + 0x14u) : 0u, n;
    if (!va_ok(t))
        return 0;
    n = MEM32(t);
    *ents = MEM32(t + 4u);
    return n <= 256u && va_ok(*ents) ? (int)n : 0;
}

/* A part's role: its name's last "_PART_" word, upper case ("|teddy|_PART_UPPER|_PART_HEAD" and
 * "|sniper|_PART_head" are both HEAD). The two models of a class name their groups differently
 * (seen 2026-12-06: "|CombatTedizMultiWWIISharpShooter_sniper|..." against "|sniper|..."), and the
 * match models have parts the select models lack (STUMP, TAIL, FORCEFIELD). */
static void part_role(const char *nm, char *role, int size)
{
    const char *p = NULL;
    int i = 0;
    for (const char *q = nm; *q; q++)
        if (!_strnicmp(q, "_PART_", 6))
            p = q + 6;
    for (; p && p[i] && p[i] != '|' && i < size - 1; i++)
        role[i] = (char)(p[i] >= 'a' && p[i] <= 'z' ? p[i] - 32 : p[i]);
    role[i] = 0;
}

static void pair_parts(Built *bt, uint32_t his_scene, uint32_t our_scene)
{
    uint32_t ea, eb;
    const int ca = parts(his_scene, &ea), cb = parts(our_scene, &eb);
    char na[64], nb[64], ra[24], rb[24];
    bt->npairs = 0;
    bt->his_n = 0;
    bt->our_nhead = 0;
    for (int i = 0; i < ca && bt->his_n < 16; i++) {
        const uint32_t b = MEM32(ea + (uint32_t)i * 20u + 8u);
        guest_str(MEM32(ea + (uint32_t)i * 20u), na, sizeof na);
        part_role(na, ra, sizeof ra);
        if (b >= BITS_MAX * 8u)
            continue;
        bt->his_bit[bt->his_n] = (uint16_t)b;
        bt->his_head[bt->his_n++] = !strcmp(ra, "HEAD");
    }
    for (int j = 0; j < cb; j++) {
        const uint32_t ob = MEM32(eb + (uint32_t)j * 20u + 8u);
        guest_str(MEM32(eb + (uint32_t)j * 20u), nb, sizeof nb);
        part_role(nb, rb, sizeof rb);
        if (!rb[0] || ob >= BITS_MAX * 8u)
            continue;
        if (!strcmp(rb, "HEAD") && bt->our_nhead < 4)
            bt->our_head[bt->our_nhead++] = (uint16_t)ob;
        for (int i = 0; i < ca; i++) {
            const uint32_t hb = MEM32(ea + (uint32_t)i * 20u + 8u);
            guest_str(MEM32(ea + (uint32_t)i * 20u), na, sizeof na);
            part_role(na, ra, sizeof ra);
            if (strcmp(ra, rb))
                continue;
            if (bt->npairs < MAX_PAIRS && hb < BITS_MAX * 8u) {
                bt->pair[bt->npairs][0] = (uint16_t)hb;
                bt->pair[bt->npairs][1] = (uint16_t)ob;
                bt->npairs++;
            }
            break;
        }
    }
}

static int bit_on(uint32_t bits, uint32_t b)
{
    return (MEM8(bits + (b >> 3)) & (0x80u >> (b & 7u))) != 0;
}

/* Research: each select model's parts (and the match model's) once, and both models' list flags. */
static void log_parts_once(uint32_t id, const char *fn, uint32_t his_inst, uint32_t his_copy, uint32_t inst,
                           uint32_t copy)
{
    for (int k = 0; k < s_nlogged; k++)
        if (s_logged_ids[k] == id)
            return;
    if (s_nlogged < 32)
        s_logged_ids[s_nlogged++] = id;
    for (int m = 0; m < 2; m++) {
        const uint32_t in = m ? inst : his_inst, cp = m ? copy : his_copy;
        const uint32_t bits = va_ok(cp) ? MEM32(cp + 0xCu) : 0u;
        uint32_t e;
        const int n = parts(inst_scene(in), &e);
        char line[1600];
        int len = snprintf(line, sizeof line, "[MPDETAIL] parts of %s's %s model (flags %X): %d:", fn,
                           m ? "select" : "match", inst_flags(in), n);
        for (int j = 0; j < n && len > 0 && len < (int)sizeof line - 80; j++) {
            char nm[64];
            const uint32_t b = MEM32(e + (uint32_t)j * 20u + 8u);
            guest_str(MEM32(e + (uint32_t)j * 20u), nm, sizeof nm);
            len += snprintf(line + len, sizeof line - (size_t)len, " %s=%u%s", nm, b,
                            va_ok(bits) && b < BITS_MAX * 8u && !bit_on(bits, b) ? "(off)" : "");
        }
        fprintf(stderr, "%s\n", line);
    }
}

static int build_copy(uint32_t c, uint32_t handle, uint32_t inst, uint32_t copy, uint32_t slots, uint32_t *skel)
{
    const uint32_t keep_inst = MEM32(c + 0x4B0u), keep_copy = MEM32(c + 0x4C4u);
    uint32_t keep_skel[MAX_SLOTS];
    Regs r = { 0 };
    for (uint32_t s = 0; s < slots; s++)
        keep_skel[s] = MEM32(c + 0x4ECu + s * 4u);
    MEM32(c + 0x4B0u) = inst;
    MEM32(c + 0x4C4u) = copy;
    r.ecx = c;
    r.ebx = handle;
    game_call(sub_002B3510, &r, NULL, 0);
    *skel = MEM32(c + 0x4ECu);
    MEM32(c + 0x4B0u) = keep_inst;
    MEM32(c + 0x4C4u) = keep_copy;
    for (uint32_t s = 0; s < slots; s++)
        MEM32(c + 0x4ECu + s * 4u) = keep_skel[s];
    return va_ok(*skel) && *skel != keep_skel[0];
}

static void build(int i, uint32_t c)
{
    const uint32_t game_inst = MEM32(c + 0x4B0u), handle = MEM32(c + 0x3C8u);
    const uint32_t slots = MEM8(c + 0x511u) ? MEM8(c + 0x511u) : 1u;
    uint32_t id, inst, scene, size, copy, skel;
    char mn[64], fn[64], path[160];
    Regs r = { 0 };

    if (s_try[i].c != c || s_try[i].level != MEM32(LEVEL) || s_try[i].game_inst != game_inst) {
        memset(&s_try[i], 0, sizeof s_try[i]);
        s_try[i].c = c;
        s_try[i].level = MEM32(LEVEL);
        s_try[i].game_inst = game_inst;
    }
    if (s_try[i].refused || !inst_live(game_inst))
        return;
    id = MEM32(game_inst + 0x18u);
    model_name(id, mn, sizeof mn);
    if (id + 1u >= NAMES_N || _strnicmp(mn, "Multi\\", 6)) {
        s_try[i].refused = 1;       /* not a class (a vehicle, a flag): quietly */
        return;
    }
    model_name(id + 1u, fn, sizeof fn);
    if (_strnicmp(fn, "MultiFrontend\\", 14) || _stricmp(fn + 14, mn + 6)) {
        refuse(i, "no select model listed after %s", mn);
        return;
    }
    if (slots > MAX_SLOTS) {
        refuse(i, "%s", "more model slots than expected");
        return;
    }
    snprintf(path, sizeof path, "aid\\bfdmodel\\characters\\%s\\default.rbm", fn);
    if (conker_asset_status(path) != 0) {
        s_try[i].refused = 1;
        if (s_not_loaded_level != MEM32(LEVEL)) {
            s_not_loaded_level = MEM32(LEVEL);
            fprintf(stderr, "[MPDETAIL] level %02X: the select models aren't loaded (the option was off as the "
                    "match loaded): the match models until the next match\n", MEM8(LEVEL));
        }
        return;
    }
    r.eax = id + 1u;
    r.edi = id + 1u;                /* loaded (checked above): the game's own request */
    inst = game_call(sub_00086440, &r, NULL, 0);
    if (!va_ok(inst) || inst == STAND_IN) {
        refuse(i, "the game gave no instance for %s", fn);
        return;
    }
    scene = inst_scene(inst);
    if (!va_ok(scene)) {
        if (++s_try[i].tries >= MAX_TRIES)
            refuse(i, "%s has no scene yet", fn);
        return;                     /* not ready: next frame */
    }
    r.eax = 0;
    r.edi = 0;
    r.ecx = scene;
    size = game_call(sub_003ED030, &r, NULL, 0);
    {
        const uint32_t a[4] = { size, 0x00606AA8u, 0x13Au, 0xFFFFFFFFu };
        copy = game_call(sub_002AF0E0, NULL, a, 4);
    }
    if (!va_ok(copy)) {
        refuse(i, "no memory for %s's scene copy", fn);
        return;
    }
    {
        const uint32_t a[2] = { scene, copy };
        game_call(sub_000865C0, NULL, a, 2);
    }
    if (!build_copy(c, handle, inst, copy, slots, &skel)) {
        const uint32_t a[1] = { copy };
        game_call(sub_003E7080, NULL, a, 1);
        refuse(i, "%s has no skeleton node", fn);
        return;
    }
    {
        Built *bt = &s_bt[i];
        const uint32_t bits = MEM32(copy + 0xCu), his_copy = MEM32(c + 0x4C4u);
        const uint32_t his_bits = va_ok(his_copy) ? MEM32(his_copy + 0xCu) : 0u;
        memset(bt, 0, sizeof *bt);
        bt->c = c;
        bt->level = MEM32(LEVEL);
        bt->game_inst = game_inst;
        bt->handle = handle;
        bt->inst = inst;
        bt->copy = copy;
        bt->skel = skel;
        bt->id = id + 1u;
        bt->poisoner = strstr(fn, "CombatTediz") && strstr(fn, "Poisoner");
        bt->nbytes = va_ok(bits) ? BITS_MAX : 0;
        for (int k = 0; k < bt->nbytes; k++)
            bt->base[k] = MEM8(bits + (uint32_t)k);
        for (int k = 0; va_ok(his_bits) && k < BITS_MAX; k++)
            bt->his_base[k] = MEM8(his_bits + (uint32_t)k);
        pair_parts(bt, inst_scene(game_inst), scene);
        s_n.builds++;
        if (s_log) {
            fprintf(stderr, "[MPDETAIL] character %d (type %X, kind %X): %s (model %X) built in level %02X over %s "
                    "(%X): instance %08X, copy %08X (%u bytes), skeleton %08X, %u slots, %d parts paired\n",
                    i, MEM32(c + 0x68u), MEM32(c + 0x64u), fn, id + 1u, MEM8(LEVEL), mn, id, inst, copy, size,
                    skel, slots, bt->npairs);
            log_parts_once(id + 1u, fn + 14, game_inst, his_copy, inst, copy);
        }
    }
}

/* New bones for the same model (a character parked while no viewport saw it): hand the
 * controller to our copy again; its instance and copy stay. */
static void rehand(int i, uint32_t c)
{
    Built *bt = &s_bt[i];
    const uint32_t handle = MEM32(c + 0x3C8u), slots = MEM8(c + 0x511u) ? MEM8(c + 0x511u) : 1u;
    uint32_t skel;
    if (slots > MAX_SLOTS || !build_copy(c, handle, bt->inst, bt->copy, slots, &skel)) {
        drop(i, "no skeleton node for the new bones");
        return;
    }
    bt->handle = handle;
    bt->skel = skel;
    s_n.rehands++;
}

/* Research: the match model's parts hidden since the build (an arm, the head), and the headless flag. */
static void watch_parts(int i, Built *bt, uint32_t c)
{
    const uint32_t his_copy = MEM32(c + 0x4C4u), bits = va_ok(his_copy) ? MEM32(his_copy + 0xCu) : 0u;
    const uint32_t ctl = MEM32(c + 0x568u);
    if (va_ok(ctl) && MEM8(ctl + 0x570u) && !bt->headless_logged) {
        bt->headless_logged = 1;
        fprintf(stderr, "[MPDETAIL] character %d: head shot off (controller +0x570)\n", i);
    }
    if (!va_ok(bits))
        return;
    for (int k = 0; k < bt->npairs && k < 64; k++) {
        const uint32_t hb = bt->pair[k][0];
        const int was = (bt->his_base[hb >> 3] & (0x80u >> (hb & 7u))) != 0, now = bit_on(bits, hb);
        if (was && !now && !(bt->hidden_logged & (1ull << k))) {
            uint32_t e;
            char nm[64] = "?";
            const int n = parts(inst_scene(bt->game_inst), &e);
            for (int j = 0; j < n; j++)
                if (MEM32(e + (uint32_t)j * 20u + 8u) == hb)
                    guest_str(MEM32(e + (uint32_t)j * 20u), nm, sizeof nm);
            bt->hidden_logged |= 1ull << k;
            fprintf(stderr, "[MPDETAIL] character %d: the match model hides %s (bit %u): hidden on ours too\n", i,
                    nm, hb);
        }
    }
}

void mp_detail_frame(void)
{
    const uint32_t base = MEM32(CHARS);
    const int who = want();

    for (int k = 0; k < s_nstale; k++) {
        const uint32_t a[1] = { s_stale[k] };
        game_call(sub_003E7080, NULL, a, 1);
    }
    s_nstale = 0;
    if (conker_LevelLoading())
        return;
    if (s_headshot_ask) {           /* research (console mpdetail headshot <n>): the game's own head-off */
        const int k = (int)InterlockedExchange(&s_headshot_ask, 0);
        const uint32_t c = base + (uint32_t)k * 0x6D0u;
        if (MEM8(MULTI) && va_ok(base) && va_ok(MEM32(c + 0x568u))) {
            const uint32_t a[2] = { base, c };
            game_call(sub_00132AA0, NULL, a, 2);
            fprintf(stderr, "[MPDETAIL] research: character %d's head shot off (0x00132AA0)\n", k);
        }
    }
    for (int i = 0; i < MAX_CHARS; i++) {
        Built *bt = &s_bt[i];
        const uint32_t c = va_ok(base) ? base + (uint32_t)i * 0x6D0u : 0u;
        const int need = c && MEM8(MULTI) && (who == MP_DETAIL_ALL || who == i);
        if (bt->c && (!need || bt->c != c || MEM32(LEVEL) != bt->level || MEM32(c + 0x4B0u) != bt->game_inst))
            drop(i, !need ? "not asked now" : MEM32(LEVEL) != bt->level ? "a new level"
                    : "respawned or a new class");
        if (bt->c && MEM32(c + 0x3C8u) != bt->handle && va_ok(MEM32(c + 0x3C8u)))
            rehand(i, c);
        if (need && !bt->c && va_ok(MEM32(c + 0x4B0u)) && va_ok(MEM32(c + 0x4C4u))
            && va_ok(MEM32(c + 0x3C8u)) && va_ok(MEM32(c + 0x4ECu)))
            build(i, c);
        if (bt->c && s_log)
            watch_parts(i, bt, c);
    }
}

void mp_detail_char_removed(uint32_t c)
{
    for (int i = 0; c && i < MAX_CHARS; i++)
        if (s_bt[i].c == c)
            drop(i, "the game removed it");
}

/* ── Drawing ─────────────────────────────────────────────────────────────────────────── */

/* Our copy's shown bits: as built, then the match copy's by name (an arm, the head). */
static void mirror_parts(const Built *bt, uint32_t his_copy)
{
    const uint32_t from = va_ok(his_copy) ? MEM32(his_copy + 0xCu) : 0u;
    const uint32_t to = va_ok(bt->copy) ? MEM32(bt->copy + 0xCu) : 0u;
    if (!va_ok(to))
        return;
    for (int i = 0; i < bt->nbytes; i++)
        MEM8(to + (uint32_t)i) = bt->base[i];
    if (!va_ok(from))
        return;
    for (int k = 0; k < bt->npairs; k++) {
        const uint32_t hb = bt->pair[k][0], ob = bt->pair[k][1];
        const uint8_t v = MEM8(to + (ob >> 3));
        MEM8(to + (ob >> 3)) = (uint8_t)(bit_on(from, hb) ? v | (0x80u >> (ob & 7u)) : v & ~(0x80u >> (ob & 7u)));
    }
}

/* Two runs of the character draw for a Thermophile (helmet 3): ours with its head hidden, then the
 * match model with only its head (the helmet) shown, attachments drawn by the first only. */
int mp_detail_draw_runs(uint32_t index)
{
    return index < MAX_CHARS && s_bt[index].c && s_bt[index].poisoner && s_helmet ? 2 : 1;
}

int mp_detail_draw_extra(void)
{
    return s_draw.on && s_draw.run == 1;
}

/* The match model's second run: its copy's bits saved, then only its head parts kept as they are. */
static int head_run_begin(const Built *bt, uint32_t c)
{
    const uint32_t copy = MEM32(c + 0x4C4u), bits = va_ok(copy) ? MEM32(copy + 0xCu) : 0u;
    if (!va_ok(bits) || s_run0_c != c)
        return 0;
    for (int k = 0; k < BITS_MAX; k++)
        s_draw.saved[k] = MEM8(bits + (uint32_t)k);
    for (int k = 0; k < bt->his_n; k++)
        if (!bt->his_head[k])
            MEM8(bits + (bt->his_bit[k] >> 3)) &= (uint8_t)~(0x80u >> (bt->his_bit[k] & 7u));
    s_draw.on = 1;
    s_draw.run = 1;
    s_draw.c = c;
    s_draw.bits = bits;
    s_run0_c = 0;
    s_n.heads++;
    return 1;
}

int mp_detail_draw_begin(uint32_t index, int run)
{
    const Built *bt;
    uint32_t c, ctl;

    if (s_draw.on || index >= MAX_CHARS || !s_bt[index].c)
        return 0;
    bt = &s_bt[index];
    c = bt->c;
    if (run == 1)
        return head_run_begin(bt, c);
    s_run0_c = 0;
    if (MEM32(CHARS) + index * 0x6D0u != c || MEM32(c + 0x4B0u) != bt->game_inst || MEM32(c + 0x3C8u) != bt->handle)
        return 0;                   /* not as built */
    if (MEM8(c + 0x3A8u) != 0) {
        s_n.lod++;
        return 0;                   /* the far models are the game's */
    }
    if (bt->poisoner && !s_helmet && !s_poisoner)
        return 0;                   /* its helmet: held back */
    ctl = MEM32(c + 0x568u);
    if (va_ok(ctl)) {
        if (MEM8(ctl + 0x624u)) {
            s_n.cloak++;
            return 0;
        }
        if (MEM8(ctl + 0x5DDu)) {
            s_n.shield++;
            return 0;
        }
        if (MEM8(ctl + 0x570u) && s_headmode) {
            s_n.headless++;
            return 0;
        }
    }
    if (MEM32(c + 0x64u) == 0x3Du || MEM32(c + 0x64u) == 0x3Fu) {
        s_n.kind++;
        return 0;
    }
    s_draw.on = 1;
    s_draw.run = 0;
    s_draw.poisoner = bt->poisoner;
    s_draw.c = c;
    s_draw.inst = MEM32(c + 0x4B0u);
    s_draw.copy = MEM32(c + 0x4C4u);
    s_draw.skel = MEM32(c + 0x4ECu);
    mirror_parts(bt, s_draw.copy);
    if (run == 0 && bt->poisoner && s_helmet) {
        /* the head comes from the match model's run (mp_detail_draw_runs) */
        const uint32_t bits = va_ok(bt->copy) ? MEM32(bt->copy + 0xCu) : 0u;
        for (int k = 0; va_ok(bits) && k < bt->our_nhead; k++)
            MEM8(bits + (bt->our_head[k] >> 3)) &= (uint8_t)~(0x80u >> (bt->our_head[k] & 7u));
        s_run0_c = c;
    }
    MEM32(c + 0x4B0u) = bt->inst;
    MEM32(c + 0x4C4u) = bt->copy;
    MEM32(c + 0x4ECu) = bt->skel;
    s_n.swaps++;
    return 1;
}

void mp_detail_draw_end(void)
{
    const uint32_t c = s_draw.c;
    if (!s_draw.on)
        return;
    if (s_draw.run == 1) {
        for (int k = 0; k < BITS_MAX; k++)
            MEM8(s_draw.bits + (uint32_t)k) = s_draw.saved[k];
    } else {
        MEM32(c + 0x4B0u) = s_draw.inst;
        MEM32(c + 0x4C4u) = s_draw.copy;
        MEM32(c + 0x4ECu) = s_draw.skel;
    }
    s_draw.on = 0;
    s_draw.run = 0;
    s_draw.c = 0;
}

void mp_detail_kind8_begin(uint32_t c)
{
    const uint32_t base = MEM32(CHARS);
    if (s_k8 || s_draw.on || !va_ok(base) || c < base || (c - base) % 0x6D0u)
        return;
    s_k8 = mp_detail_draw_begin((c - base) / 0x6D0u, -1);     /* one run, nothing hidden for it */
    if (s_k8)
        s_n.k8++;
}

void mp_detail_kind8_end(void)
{
    if (!s_k8)
        return;
    s_k8 = 0;
    mp_detail_draw_end();
}

/* ── The console ─────────────────────────────────────────────────────────────────────── */

int mp_detail_research(const char *what, const char *value, char *reply, int size)
{
    read_env();
    if (!strcmp(what, "log")) {
        InterlockedExchange(&s_log, value && !strcmp(value, "on"));
        snprintf(reply, (size_t)size, "Research lines %s", s_log ? "on" : "off");
    } else if (!strcmp(what, "helmet") && value) {
        InterlockedExchange(&s_helmet, atoi(value) != 0);
        snprintf(reply, (size_t)size, "The Tediz Thermophile: %s", s_helmet ? "the match model's head on our body"
                 : "the whole match model");
    } else if (!strcmp(what, "head") && value) {
        InterlockedExchange(&s_headmode, atoi(value) != 0);
        snprintf(reply, (size_t)size, "After a headshot: %s", s_headmode ? "the match model until the respawn"
                 : "the select model with the head's part hidden");
    } else if (!strcmp(what, "headshot") && value) {
        const int i = !strcmp(value, "followed") ? follow_target(0) : atoi(value);
        const uint32_t base = MEM32(CHARS), c = va_ok(base) ? base + (uint32_t)i * 0x6D0u : 0u;
        if (!MEM8(MULTI) || i < 1 || i >= MAX_CHARS || !c || !va_ok(MEM32(c + 0x568u))) {
            snprintf(reply, (size_t)size, "No character %d to shoot (a match's player or bot, not player 1)", i);
            return 0;
        }
        InterlockedExchange(&s_headshot_ask, i);    /* done by the game thread (mp_detail_frame) */
        snprintf(reply, (size_t)size, "Character %d's head comes off at the next frame (research)", i);
    } else {
        snprintf(reply, (size_t)size, "mpdetail log on|off | helmet 0|1 | head 0|1 | headshot <n>|followed");
        return 0;
    }
    return 1;
}

void mp_detail_status(char *buf, int size)
{
    int n = 0, len;
    const int who = want();
    len = snprintf(buf, (size_t)size, "option %s, loading %s (%d asked for at the last match load), drawn on %s",
                   s_opt > 0 ? "on" : "off", load_on() ? "on" : "off", s_queued,
                   who == MP_DETAIL_NONE ? "nobody" : who == MP_DETAIL_ALL ? "everyone" : "one character");
    if (who >= 0 && len > 0 && len < size)
        len += snprintf(buf + len, (size_t)(size - len), " (%d)", who);
    if (len > 0 && len < size)
        len += snprintf(buf + len, (size_t)(size - len), "; draws %u (kind 8 %u), kept: far %u, cloak %u, "
                        "shield %u, kind %u, headless %u; builds %u, new bones %u, drops %u; Thermophile heads %u",
                        s_n.swaps, s_n.k8, s_n.lod, s_n.cloak, s_n.shield, s_n.kind, s_n.headless, s_n.builds,
                        s_n.rehands, s_n.drops, s_n.heads);
    for (int i = 0; i < MAX_CHARS && len > 0 && len < size; i++)
        if (s_bt[i].c) {
            char fn[64];
            model_name(s_bt[i].id, fn, sizeof fn);
            if (n++ < 12)
                len += snprintf(buf + len, (size_t)(size - len), "%s %d %s", n == 1 ? "; built:" : ",", i,
                                fn[0] ? fn + (strncmp(fn, "MultiFrontend\\", 14) ? 0 : 14) : "?");
        }
    if (n > 12 && len > 0 && len < size)
        snprintf(buf + len, (size_t)(size - len), " and %d more", n - 12);
    else if (!n && len > 0 && len < size)
        snprintf(buf + len, (size_t)(size - len), "; none built");
}
