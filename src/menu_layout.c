/*
 * Menu Layout Updated: Exit / Boss Rush / Play (to-do 322; docs/menus-1.0.0.md).
 * See menu_layout.h. Report: docs/research/menus-1.0.0/d-saves-boards.md
 * (addresses are its: VERIFY lines there were checked in runs, see
 * docs/test-recipes/saves.md).
 *
 * The game's three slot records [0x0084B120 + 4 * slot] (0x2D8 bytes, vtable
 * 0x0063BCB0: +4 load, +8 save, +0xC reset) stay as they are: Game 1-3 play
 * through them exactly as in the original layout. Game 4 and up play through
 * s_xrec, a copy of record 0 whose save name (+8) is "Game N": the game's own
 * load (0x003531C0), play (0x001FB700) and autosaves then go to saves\GameN
 * through XAPI's name hash and save_names.c. New Game N >= 4 runs the game's
 * own 0x0034FC90 with record 2's pointer swapped to s_xrec for the call.
 *
 * Record fields used: +8 the attached save's name (guest UTF-16, 0 none), +0xC
 * state (0 none, 1 attached, 3 new, 4 loaded, 5 damaged, 7 conflict), +0x10
 * play time ms, +0x14 money, +0x18 lives, +0x19 energy, +0x1C the part the
 * slot page shows, +0x2B8 1 = not being played, +0x2C0 1 = nothing attached,
 * +0x2C4 the slot's own name (0x100-byte buffer), +0x2C8 the name's language,
 * +0x2CC progress bits set.
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <windows.h>    /* native Linux: src/compat/posix's (LONG, the Interlocked calls) */
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "settings.h"
#include "save_list.h"
#include "menu_layout.h"
#include "ui_text.h"
#include "boss_rush.h"          /* to-do 243: the Boss Rush board's start page */

#define REC0          0x0084B120u   /* the slot records, 4 bytes each */
#define PLAYED        0x0084B118u   /* the record being played, 0 = Chapters / none */
#define REC_SIZE      0x2D8u
#define LEVEL         0x007FA1F8u   /* 0x1D = the front end */
#define FE_STATE      0x00776574u   /* 3 = the boards */
#define BOARD_CUR     0x0077625Du   /* the board the cursor is on (0-5) */
#define BOARD_SHOWN   0x0077625Eu   /* the board whose page the callbacks read */
#define MENU_PRESS    0x00776238u   /* the menu's presses: 0x10 = A */
#define TURN_SPEED    0x0077621Cu
#define ZOOM          0x00776220u
#define ZOOM_SPEED    0x00776224u
#define MENU_STARTED  0x0084980Fu   /* the menu update's start block ran */
#define LIVE_BITS     0x0084B290u   /* -> the live progress bits */
#define GAME_LANGUAGE 0x007FA1DCu   /* 1 en, 2 ja, 3 de, 4 fr, 5 es, 6 it */
#define SLOT_NAMES    0x008014A0u   /* GAME_1..3 per language, 30 bytes each */
#define CUE_CANT      0xAD4u        /* xlive_menu_nooption (conker-notes "Sound by number") */
#define CUE_PLAY      0x500u        /* the slot page's Play */
#define CUE_SELECT    0xD15u        /* menu_pause_select: the page kit's A (to-do 243) */
#define SUBSTATE      0x00849874u   /* the slot page's state (0x001FB430): 0x13 = Game 3's frame
                                       shown, no press taken; 0x21 = a save started */
#define FE_HOLDER     0x0085E550u   /* -> the front end's page holder -> the page */
#define VIEWPORTS     0x0084A13Cu   /* viewport 0's render camera at +0x144 (P00 +0x90, P11 +0xA4) */

extern void sub_0046DAB2(void);     /* the game's allocation (-> 0x002AF3F0), cdecl size */
extern void sub_003531C0(void);     /* record load, ecx = record */
extern void sub_001FB700(void);     /* play: ecx = record, al = 1 (0 = Chapters) */
extern void sub_0034FC90(void);     /* New Game for slot eax; eax 0 = done */
extern void sub_003530C0(void);     /* erase, esi = record */
extern void sub_0034FB60(void);     /* eax = the most advanced of records 0-2 */
extern void sub_00353400(void);     /* the record ebx into the live game */
extern void sub_0024D090(void);     /* ui_page_set_group_alpha: ecx page, edi group, alpha pushed */

void conker_PlayCue(int cue);           /* recomp_manual.c: next frame */
void overlay_open_quit(void);           /* overlay.cpp: the quit question (any thread) */

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static int env_flag(const char *name)
{
    const char *e = getenv(name);
    return e && *e && *e != '0';
}

int menu_layout_on(void)
{
    const char *env, *v;

    if (!settings_preview())
        return 0;
    env = settings_env_override("menu_layout");
    v = env ? getenv(env) : settings_get("menu_layout");
    return v && !strcmp(v, "updated");
}

/* ---- guest calls ---------------------------------------------------------- */

typedef struct {
    uint32_t eax, ecx, edx, ebx, esi, edi, esp;
} Regs;

static void regs_keep(Regs *r)
{
    r->eax = g_eax; r->ecx = g_ecx; r->edx = g_edx; r->ebx = g_ebx;
    r->esi = g_esi; r->edi = g_edi; r->esp = g_esp;
}

static void regs_back(const Regs *r)
{
    g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx;
    g_esi = r->esi; g_edi = r->edi; g_esp = r->esp;
}

/* fn with the registers as set, a return address pushed (the callee pops it). */
static void call(void (*fn)(void))
{
    g_esp -= 4;
    MEM32(g_esp) = 0;
    fn();
}

static uint32_t guest_alloc(uint32_t size)
{
    Regs r;
    uint32_t p;
    regs_keep(&r);
    g_esp -= 4;
    MEM32(g_esp) = size;
    call(sub_0046DAB2);
    p = g_eax;
    regs_back(&r);
    return va_ok(p) ? p : 0;
}

static int mem_read(uint32_t va, void *out, size_t n, void *ctx)
{
    (void)ctx;
    if (!n || !va_ok(va) || !va_ok(va + (uint32_t)n - 1u))
        return 0;
    for (size_t i = 0; i < n; i++)
        ((uint8_t *)out)[i] = MEM8(va + (uint32_t)i);
    return 1;
}

static void wput(uint32_t dst, const wchar_t *w, uint32_t cap)
{
    uint32_t i;
    for (i = 0; w[i] && i + 1 < cap; i++)
        MEM16(dst + 2u * i) = (uint16_t)w[i];
    MEM16(dst + 2u * i) = 0;
}

/* UTF-8 into a guest UTF-16 buffer of cap units (BMP only). */
static void uput(uint32_t dst, const char *s, uint32_t cap)
{
    uint32_t o = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p && o + 1 < cap) {
        uint32_t c = *p++;
        if (c >= 0xE0 && p[0] && p[1]) {
            c = (c & 0x0F) << 12 | (p[0] & 0x3Fu) << 6 | (p[1] & 0x3Fu);
            p += 2;
        } else if (c >= 0xC0 && p[0]) {
            c = (c & 0x1F) << 6 | (p[0] & 0x3Fu);
            p++;
        }
        MEM16(dst + 2u * o++) = (uint16_t)c;
    }
    MEM16(dst + 2u * o) = 0;
}

/* ---- the save list (host) ------------------------------------------------- */

static volatile LONG s_list_ready;

static void list_ready(void)
{
    if (s_list_ready)
        return;
    save_list_init(settings_save_dir(), mem_read, NULL);
    save_list_scan();
    s_list_ready = 1;
    {
        SaveInfo s;
        int n = save_list_count();
        fprintf(stderr, "[MENULAYOUT] %d story save(s); played last Game %d, most advanced "
                "Game %d, New Game = Game %d, Boss Rush %s\n", n, save_list_last_played(),
                save_list_best(), save_list_next_free(),
                save_list_story_finished() ? "unlocked" : "locked");
        for (int i = 0; i < n && save_list_get(i, &s); i++)
            fprintf(stderr, "[MENULAYOUT]   Game %d (saves\\%s, \"%s\"): $%d, chocolate %d, "
                    "tails %d, %u:%02u:%02u, part %d, %d progress bits%s\n", s.number,
                    s.folder, s.name, s.money, s.chocolate, s.tails, s.time_ms / 3600000u,
                    s.time_ms / 60000u % 60u, s.time_ms / 1000u % 60u, s.shown, s.progress,
                    s.final_fight ? ", reached the final fight" : "");
    }
}

int menu_layout_saves(int rescan)
{
    list_ready();
    return rescan ? save_list_scan() : save_list_count();
}

int menu_layout_save(int i, SaveInfo *out)
{
    list_ready();
    return save_list_get(i, out);
}

int menu_layout_save_start(void)
{
    list_ready();
    return save_list_last_played();
}

int menu_layout_new_number(void)
{
    list_ready();
    return save_list_next_free();
}

/* The Debug menu's "Boss Rush unlocked (this run)" (the user, 2026-12-02: a
 * checkbox, off at every start, to try the boss rush without a finished story). */
static volatile LONG s_boss_force;

void menu_layout_boss_force_set(int on)
{
    InterlockedExchange(&s_boss_force, on ? 1 : 0);
    fprintf(stderr, "[MENULAYOUT] Boss Rush %s for this run (Debug menu)\n",
            on ? "unlocked" : "back to its own lock");
}

int menu_layout_boss_force(void)
{
    return s_boss_force != 0;
}

int menu_layout_boss_unlocked(void)
{
    if (s_boss_force)
        return 1;
    list_ready();
    return save_list_story_finished();
}

/* The game's language code for ui_text_in. */
static const char *lang_code(void)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    const uint32_t l = MEM32(GAME_LANGUAGE);
    return l < 7 ? codes[l] : "";
}

void menu_layout_save_label(int number, char *out, size_t n)
{
    const uint32_t lang = MEM32(GAME_LANGUAGE);
    uint32_t va, i;
    char word[48];
    size_t o = 0;

    if (lang == 2) {                    /* Japanese: ゲーム N, as the boards (to-do 290) */
        snprintf(out, n, "\xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0 %d", number);
        return;
    }
    /* The language's word from its GAME_1 text ("Spiel 1" -> "Spiel "). */
    va = SLOT_NAMES + ((lang >= 1 && lang <= 6 ? lang : 1) - 1u) * 3u * 30u;
    for (i = 0; i < 14 && o + 1 < sizeof word; i++) {
        const uint16_t c = MEM16(va + 2u * i);
        if (!c || (c >= '0' && c <= '9'))
            break;
        word[o++] = c < 0x80 ? (char)c : '?';
    }
    word[o] = '\0';
    if (!o)
        snprintf(word, sizeof word, "Game ");
    snprintf(out, n, "%s%d", word, number);
}

/* ---- the extra slot record ------------------------------------------------ */

static uint32_t s_xrec;                 /* our record (0x2D8) + its slot name (0x100) +
                                           its found-save entry (0x204, xrec_fill) */
#define XREC_ENTRY (REC_SIZE + 0x100u)
#define XREC_BYTES (XREC_ENTRY + 0x204u)
static int s_xrec_number;               /* the save it holds now, 0 none */
static uint32_t s_frame_rec;            /* the frame's record (ML_FRAME) */
static int s_frame_number;
static int s_frame_blank;               /* the frame's record is the empty one (New Game) */
static int s_pl_on;                     /* the Play page's layout is in (below) */

static int xrec_make(void)
{
    if (s_xrec)
        return 1;
    if (!va_ok(MEM32(REC0)))
        return 0;
    s_xrec = guest_alloc(XREC_BYTES);
    if (s_xrec)
        fprintf(stderr, "[MENULAYOUT] extra slot record at %08X\n", s_xrec);
    return s_xrec != 0;
}

/* XAPI's folder name for a save name (0x0042E6BB; save_names.c's hash_name). */
static void save_hex(const wchar_t *name, char out[13])
{
    uint64_t h = 0;
    for (; *name; name++)
        h = (h * 0x10000u + (uint16_t)*name) % 0xFFFFFFFFFFC5ull;
    snprintf(out, 13, "%012llX", (unsigned long long)h);
}

/* s_xrec as a copy of record 0 for Game <number>: attached to that save's
 * name (attach), or empty with "Game N" as its slot name (New Game). An
 * attached record's +8 points at a found-save entry as the save device makes
 * them (seen 2026-12-02 at Game 1's): the name (UTF-16, 0x100 bytes), then at
 * +0x100 the save's folder as XFindFirstSaveGame gives it ("U:\<hex>\"), which
 * the device's open (0x003519B0) uses. */
static void xrec_fill(int number, int attach)
{
    const uint32_t rec0 = MEM32(REC0), name = s_xrec + XREC_ENTRY;
    wchar_t w[24];
    char hex[13], dir[24];

    for (uint32_t i = 0; i < REC_SIZE; i += 4)
        MEM32(s_xrec + i) = MEM32(rec0 + i);
    /* Its data empty, as the game's own reset of a record leaves it (0x00353040, which New Game calls): the load 0x00353860 only adds the
     * file's progress bits to those that are there. Until 2026-12-29 record 0's stayed, so Game 4 and up got Game 1's progress when it was
     * further, and the next save in play kept it. */
    for (uint32_t i = 0x10u; i < 0x2B0u; i += 4u)
        MEM32(s_xrec + i) = 0;
    MEM8(s_xrec + 0x18u) = 4;
    MEM8(s_xrec + 0x19u) = 3;
    MEM8(s_xrec + 0x1Au) = 0x18;
    MEM32(s_xrec + 0x2CCu) = MEM32(s_xrec + 0x2D0u) = 0;
    MEM8(s_xrec + 0x2B0u) = MEM8(s_xrec + 0x2B1u) = MEM8(s_xrec + 0x2B2u) = 0;
    swprintf(w, 24, L"Game %d", number);
    MEM32(s_xrec + 0x2C4u) = s_xrec + REC_SIZE;
    wput(s_xrec + REC_SIZE, w, 0x80u);
    for (uint32_t i = 0; i < 0x204u; i += 4)
        MEM32(name + i) = 0;
    wput(name, w, 0x80u);
    save_hex(w, hex);
    snprintf(dir, sizeof dir, "U:\\%s\\", hex);
    for (uint32_t i = 0; dir[i]; i++)
        MEM8(name + 0x100u + i) = (uint8_t)dir[i];
    MEM8(s_xrec + 0x2B8u) = 1;
    if (attach) {
        MEM32(s_xrec + 8u) = name;
        MEM8(s_xrec + 0x2C0u) = 0;
        MEM32(s_xrec + 0x2C8u) = 1;     /* "Game N": English's word */
        MEM32(s_xrec + 0xCu) = 1;
    } else {
        MEM32(s_xrec + 8u) = 0;
        MEM8(s_xrec + 0x2C0u) = 1;
        MEM32(s_xrec + 0x2C8u) = 0;
        MEM32(s_xrec + 0xCu) = 0;
    }
    s_xrec_number = attach ? number : 0;
}

/* Game <number> (4 and up) loaded into s_xrec from its file. 1 = state 4. */
static int xrec_load(int number)
{
    Regs r;
    uint32_t st;

    if (!xrec_make())
        return 0;
    xrec_fill(number, 1);
    regs_keep(&r);
    g_ecx = s_xrec;
    call(sub_003531C0);
    regs_back(&r);
    st = MEM32(s_xrec + 0xCu);
    fprintf(stderr, "[MENULAYOUT] Game %d loaded into the extra record: state %u, $%u, "
            "lives %u, energy %u, part %u, %u progress bits\n", number, st,
            MEM32(s_xrec + 0x14u), MEM8(s_xrec + 0x18u), MEM8(s_xrec + 0x19u),
            MEM8(s_xrec + 0x1Cu), MEM32(s_xrec + 0x2CCu));
    if (st == 4) {                      /* its bits have to be the file's and no others: else playing it would save somebody else's progress */
        uint32_t bits = 0;
        for (uint32_t i = 0; i < 0x1Fu * 8u; i++)
            bits += MEM8(s_xrec + 0x37u + (i >> 3)) >> (i & 7u) & 1u;
        if (bits != MEM32(s_xrec + 0x2CCu)) {
            fprintf(stderr, "[MENULAYOUT] Game %d isn't played: %u progress bits in the record, %u in the file\n", number, bits, MEM32(s_xrec + 0x2CCu));
            st = 0;
        }
    }
    if (st != 4) {
        s_xrec_number = 0;
        return 0;
    }
    return 1;
}

/* The game's Play on a record (0x001FB700: [0x0084B118] = it, the live game from
 * it, front-end state 7 loads the level). */
static void play_record(uint32_t rec)
{
    Regs r;
    regs_keep(&r);
    g_ecx = rec;
    g_eax = 1;
    call(sub_001FB700);
    regs_back(&r);
    conker_PlayCue((int)CUE_PLAY);
    if (MEMF(ZOOM) > 0.0f && MEM8(BOARD_SHOWN) >= 3 && MEM8(BOARD_SHOWN) <= 5)
        MEM32(SUBSTATE) = 0x21u;        /* as the slot page after its Play: its groups fade out */
}

/* A guest UTF-16 save name's story number (save_list.c's rule), 0 = not one. */
static int guest_story_number(uint32_t name)
{
    char u[40];
    int i;
    for (i = 0; i < 39; i++) {
        const uint16_t c = MEM16(name + 2u * (uint32_t)i);
        if (!c)
            break;
        if (c >= 0x80)
            return 0;
        u[i] = (char)c;
    }
    u[i] = '\0';
    return i < 39 ? save_list_name_number(u) : 0;
}

/* Story saves 4 and up out of a guest vector of save-name pointers {begin, end,
 * cap} at vb. How many went. */
static int prune_vec(uint32_t vb)
{
    const uint32_t b = MEM32(vb), e = MEM32(vb + 4u);
    uint32_t w = b;
    int n = 0;

    if (!va_ok(b) || e < b || e - b > 0x1000u)
        return 0;
    for (uint32_t p = b; p < e; p += 4u) {
        const uint32_t nm = MEM32(p);
        if (va_ok(nm) && guest_story_number(nm) > 3) {
            n++;
            continue;
        }
        MEM32(w) = nm;
        w += 4u;
    }
    MEM32(vb + 4u) = w;
    return n;
}

/* Saves 4 and up stay out of the game's lists (save_names.c hides them from
 * the U:\ listing at boot), but the save device appends a save it creates to
 * its found list (device +0xC..+0x10), and the game's erase splits that list
 * again (0x0034F860) into story saves and the multiplayer profile list
 * [0x00870E8C]: a New Game 4 then an Erase of Game 1 put "Game 4" among the
 * profiles (seen 2026-12-02). Taken out of both; the entry itself stays (the
 * record's +8 points at it). */
static void prune_found(void)
{
    const uint32_t dev = MEM32(0x0084B110u);
    int n = 0;

    if (va_ok(dev))
        n += prune_vec(dev + 0xCu);
    n += prune_vec(0x00870E8Cu);
    if (n)
        fprintf(stderr, "[MENULAYOUT] %d save(s) 4+ taken out of the game's found / profile "
                "lists\n", n);
}

/* The live game (what Chapters shows) from the most advanced of all saves (D2):
 * the game took the best of Game 1-3; a save 4+ with more progress bits wins. */
static void live_best(void)
{
    Regs r;
    uint32_t best3, have = 0;
    SaveInfo s;
    int n;

    save_list_scan();
    n = save_list_best();
    if (n < 4 || !save_list_find(n, &s))
        return;
    regs_keep(&r);
    call(sub_0034FB60);
    best3 = g_eax;
    regs_back(&r);
    if (va_ok(best3))
        have = MEM32(best3 + 0x2CCu);
    if ((uint32_t)s.progress <= have || !xrec_load(n))
        return;
    regs_keep(&r);
    g_ebx = s_xrec;
    call(sub_00353400);
    regs_back(&r);
    fprintf(stderr, "[MENULAYOUT] Chapters follows Game %d (%d progress bits; Game 1-3's "
            "best has %u)\n", n, s.progress, have);
}

/* ---- requests (any thread -> game thread) ---------------------------------- */

/* LONG, not long, for what the Interlocked calls touch: 32 bits on Linux too
 * (long is 64 there, and a -1 written through them read back as 4294967295). */
static volatile LONG s_req;              /* what << 16 | number; 0 none */
static volatile LONG s_res;              /* 0 waiting, 1 done, -1 failed */
static char s_msg[256];
#ifdef _WIN32
static SRWLOCK s_msg_lock = SRWLOCK_INIT;
#define MSG_LOCK()   AcquireSRWLockExclusive(&s_msg_lock)
#define MSG_UNLOCK() ReleaseSRWLockExclusive(&s_msg_lock)
#else
#define MSG_LOCK()
#define MSG_UNLOCK()
#endif

static int done(int ok, const char *fmt, ...)
{
    va_list a;
    MSG_LOCK();
    va_start(a, fmt);
    vsnprintf(s_msg, sizeof s_msg, fmt, a);
    va_end(a);
    MSG_UNLOCK();
    fprintf(stderr, "[MENULAYOUT] %s\n", s_msg);
    InterlockedExchange(&s_res, ok ? 1 : -1);
    return ok;
}

static int at_menu(void)
{
    return MEM32(LEVEL) == 0x1Du && MEM32(FE_STATE) == 3u;
}

int menu_layout_ask(int what, int number, char *msg, size_t n)
{
    if (!settings_preview()) {
        snprintf(msg, n, "The new menus are off (settings_preview)");
        return 0;
    }
    if (what < ML_PLAY || what > ML_FRAME || number < 0 || number > SL_MAX_NUMBER) {
        snprintf(msg, n, "No such request");
        return 0;
    }
    if (what != ML_FRAME && !at_menu()) {
        snprintf(msg, n, "Only on the main menu's boards");
        return 0;
    }
    InterlockedExchange(&s_res, 0);
    InterlockedExchange(&s_req, (long)(what << 16 | number));
    snprintf(msg, n, "Asked");
    return 1;
}

int menu_layout_result(char *msg, size_t n)
{
    MSG_LOCK();
    snprintf(msg, n, "%s", s_msg);
    MSG_UNLOCK();
    return (int)s_res;
}

static void do_play(int number)
{
    SaveInfo s;

    save_list_scan();
    if (!save_list_find(number, &s)) {
        done(0, "Play Game %d: no such save", number);
        return;
    }
    if (number <= 3) {
        const uint32_t rec = MEM32(REC0 + 4u * (uint32_t)(number - 1));
        if (!va_ok(rec) || MEM32(rec + 0xCu) != 4u) {
            done(0, "Play Game %d: the game's slot isn't loaded", number);
            return;
        }
        play_record(rec);
    } else {
        if (!xrec_load(number)) {
            done(0, "Play Game %d: it didn't load (hidden from the game's list?)", number);
            return;
        }
        play_record(s_xrec);
    }
    done(1, "Play Game %d%s", number, number > 3 ? " (through the extra record)" : "");
}

static void do_new(void)
{
    Regs r;
    int number;
    uint32_t rec, ret;

    save_list_scan();
    number = save_list_next_free();
    if (number < 1) {
        done(0, "New Game: no free number");
        return;
    }
    if (number <= 3) {
        rec = MEM32(REC0 + 4u * (uint32_t)(number - 1));
        if (!va_ok(rec) || MEM32(rec + 0xCu) == 4u) {
            done(0, "New Game %d: the game's slot holds a save", number);
            return;
        }
        regs_keep(&r);
        g_eax = (uint32_t)(number - 1);
        call(sub_0034FC90);
        ret = g_eax;
        regs_back(&r);
    } else {
        uint32_t keep;
        if (!xrec_make()) {
            done(0, "New Game %d: no extra record", number);
            return;
        }
        xrec_fill(number, 0);
        rec = s_xrec;
        keep = MEM32(REC0 + 8u);
        MEM32(REC0 + 8u) = s_xrec;      /* slot 2's pointer, for the call only */
        regs_keep(&r);
        g_eax = 2;
        call(sub_0034FC90);
        ret = g_eax;
        regs_back(&r);
        MEM32(REC0 + 8u) = keep;
        s_xrec_number = number;
        prune_found();                  /* the device listed the new save */
    }
    /* 3 = new; the game's first write (in 0x0034FC90) leaves it 4 (seen 2026-12-02). */
    if (ret || (MEM32(rec + 0xCu) != 3u && MEM32(rec + 0xCu) != 4u)) {
        char why[48];
        snprintf(why, sizeof why, " (returned %u, state %u)", ret, MEM32(rec + 0xCu));
        done(0, "New Game %d failed%s", number, why);
        return;
    }
    play_record(rec);
    save_list_scan();
    done(1, "New Game: Game %d%s", number, save_list_find(number, NULL) ? ", its save made"
                                                                        : ", no save file yet");
}

static void do_delete(int number)
{
    char err[300];
    SaveInfo s;

    save_list_scan();
    if (!save_list_find(number, &s)) {
        done(0, "Delete Game %d: no such save", number);
        return;
    }
    if (number <= 3) {
        const uint32_t rec = MEM32(REC0 + 4u * (uint32_t)(number - 1));
        Regs r;
        if (!va_ok(rec) || !MEM32(rec + 8u)) {
            done(0, "Delete Game %d: the game's slot has no save", number);
            return;
        }
        if (save_list_backup(number, err, sizeof err)) {
            done(0, "Delete Game %d refused: %s", number, err);
            return;
        }
        regs_keep(&r);
        g_esi = rec;
        call(sub_003530C0);             /* the game's Erase: reset, the file, detached */
        regs_back(&r);
        save_list_scan();
        if (save_list_find(number, NULL)) {
            char e2[300];
            fprintf(stderr, "[MENULAYOUT] Game %d: the game's erase left its folder; "
                    "deleting it here\n", number);
            save_list_delete(number, e2, sizeof e2);
        }
    } else {
        if (s_xrec && s_xrec_number == number) {
            MEM32(s_xrec + 8u) = 0;
            MEM8(s_xrec + 0x2C0u) = 1;
            MEM32(s_xrec + 0xCu) = 0;
            s_xrec_number = 0;
        }
        if (save_list_delete(number, err, sizeof err)) {
            done(0, "Delete Game %d failed: %s", number, err);
            return;
        }
    }
    if (s_frame_number == number)
        s_frame_number = 0;
    {   /* the live game again from the best save, as the game does after an Erase */
        Regs r;
        uint32_t best;
        regs_keep(&r);
        call(sub_0034FB60);
        best = g_eax;
        if (va_ok(best)) {
            g_ebx = best;
            call(sub_00353400);
        }
        regs_back(&r);
        live_best();
    }
    prune_found();                      /* the game's erase split its lists again */
    done(1, "Game %d deleted (a copy in backups)", number);
}

/* The frame's record for Game <number>, or (-1) the empty frame: the part 0
 * picture is the bare canvas (seen 2026-12-02), the counts and the time are left
 * out by the Play page's layout and menu_layout_frame_blank. 0 = Game 3's own
 * values again. 1 = done, else why says why. */
static int frame_set(int number, char *why, size_t n)
{
    SaveInfo s;

    memset(&s, 0, sizeof s);
    if (!number) {
        s_frame_number = 0;
        s_frame_blank = 0;
        return 1;
    }
    if (number > 0) {
        save_list_scan();
        if (!save_list_find(number, &s) || !s.ok) {
            snprintf(why, n, "no Game %d", number);
            return 0;
        }
    }
    if (!s_frame_rec) {
        if (!va_ok(MEM32(REC0 + 8u)) || !(s_frame_rec = guest_alloc(REC_SIZE))) {
            snprintf(why, n, "no record for the frame");
            return 0;
        }
    }
    for (uint32_t i = 0; i < REC_SIZE; i += 4)
        MEM32(s_frame_rec + i) = MEM32(MEM32(REC0 + 8u) + i);
    MEM32(s_frame_rec + 0x10u) = s.time_ms;
    MEM32(s_frame_rec + 0x14u) = (uint32_t)s.money;
    MEM8(s_frame_rec + 0x18u) = (uint8_t)(number > 0 ? s.lives : 1);
    MEM8(s_frame_rec + 0x19u) = (uint8_t)s.chocolate;
    MEM8(s_frame_rec + 0x1Cu) = (uint8_t)(number < 0 ? 0 : s.shown ? s.shown : 1);
    MEM32(s_frame_rec + 0xCu) = 4u;
    s_frame_number = number > 0 ? number : 0;
    s_frame_blank = number < 0;
    return 1;
}

static void do_frame(int number)
{
    char why[64];

    if (!frame_set(number, why, sizeof why))
        done(0, "Frame: %s", why);
    else if (!number)
        done(1, "Frame: Game 3's own values again");
    else if (number < 0)
        done(1, "Frame: empty (New Game)");
    else
        done(1, "Frame shows Game %d", number);
}

static void take_request(void)
{
    const long q = InterlockedExchange(&s_req, 0);
    const int what = (int)(q >> 16), number = (int)(q & 0xFFFF);

    if (!q)
        return;
    if (what != ML_FRAME && !at_menu()) {
        done(0, "Request for Game %d dropped: not on the boards", number);
        return;
    }
    if (what == ML_PLAY)
        do_play(number);
    else if (what == ML_NEW)
        do_new();
    else if (what == ML_DELETE)
        do_delete(number);
    else
        do_frame(number);
}

uint32_t menu_layout_frame_record(void)
{
    if ((!s_frame_number && !s_frame_blank) || !s_frame_rec || MEM8(BOARD_SHOWN) != 5
        || !menu_layout_on())
        return 0;
    return s_frame_rec;
}

int menu_layout_frame_blank(void)
{
    return s_frame_blank && menu_layout_frame_record() != 0;
}

/* ---- the Play page (play_page.cpp draws the list; to-do 322) -----------------
 * Under the overlay's list the game shows Game 3's slot page with its picture
 * frame fed the highlighted save (s_frame_rec), laid out for the list (M3: list
 * left, frame right, the counts under it): the frame moved right and made
 * smaller, the counts (group 0x14's pictures and callback texts) in a row under
 * it, its Play / Erase list hidden, the board's title (Play) over the list. The
 * frame is a 3D model in the page's space (group 0x13's two 0x005FBD7C children:
 * the gold frame 0x005FBCDC, matrix +0x20; the photo 0x005FBD2C, matrix +0x30,
 * whose parts' pictures 0x005FBD68 (matrix +0x20) each keep a copy: all moved,
 * probed 2026-12-02); its play time is a page of its own on the plaque. The slot
 * page's state is held at 0x13: it shows group 0x13 and takes no press
 * (0x001FB430 does nothing there), so a pad press that reaches the game can't
 * play or erase Game 3. Everything changed is put back once the board is left
 * (zoom 0), on the same page only (a new page is made with its own values). */
#define PL_MATS       128
#define PL_FRAME_DX   175.0f        /* the frame: moved right (at 16:9; times the shape) */
#define PL_FRAME_DY   61.0f         /* and up */
#define PL_FRAME_K    0.85f         /* and made smaller */
#define PL_TITLE_X    (-352.0f)     /* the title's middle (at 16:9), over the list */
#define PL_ROW_Y      (-305.0f)     /* the counts' row */
#define PL_ROW_X      325.0f        /* its middle (at 16:9) */
#define PL_EDGE       738.0f        /* the screen's right edge (at 16:9: 766), less a little */
#define PL_ICON       60.0f         /* a count's picture: half size */
#define PL_TEXT       44.0f         /* its figure's size */
#define PL_CHAR       0.62f         /* a figure's width per character, times its size */
#define PL_GAP        56.0f         /* between two counts */
#define PL_SCALE      0.8f          /* the counts' size (the row the user saw with $2310, 2026-12-02) */
#define PL_CHOC_DX    (-26.0f)      /* the chocolate picture's left edge from the row's middle */
#define PL_MONEY_GAP  22.0f         /* the money figure's right end to the chocolate (the user
                                     * 2026-12-02: "Lower the gap between the money amount and
                                     * chocolate"; 56 before) */
#define PL_MONEY_PIC  60.0f        /* the bill picture moved right of where the left-aligned
                                     * figure's sum put it, so the $ touches it as before (shots
                                     * 2026-12-02: the centred figure's letters start further right) */
#define PL_ALIVE      8             /* game frames without the overlay's word: the page is down */

static volatile LONG s_pp_back;         /* the page's B, for the camera (menu_layout_boards) */
static volatile LONG s_pp_age = 1000;   /* game frames since the page's last frame */
static volatile LONG s_frame_want;      /* the page's frame: a number, -1 empty, 0 none */
static int s_frame_have;
static char s_newgame[64];              /* the game's "New Game" (UTF-8) */
static int s_newgame_lang = -1;

static struct {
    uint32_t page;                      /* the page the parts below are of */
    int nmat;
    uint32_t mat[PL_MATS];              /* the frame's matrices (4 x 4 floats) */
    float mat_own[PL_MATS][16];
    uint32_t pic[3], txt[3];            /* money, chocolate, tails: picture, figure */
    float pic_own[3][4], txt_own[3][4]; /* x y z half / x y z size */
    uint32_t title;                     /* group 0x13's title (Game 3's callback text) */
    float title_x;
    uint32_t list_fade;                 /* group 0x14's Play / Erase list's wrapper */
} s_pl;

void menu_layout_frame_want(int number)
{
    InterlockedExchange(&s_frame_want, (long)number);
}

void menu_layout_page_alive(void)
{
    InterlockedExchange(&s_pp_age, 0);
}

void menu_layout_page_back(void)
{
    InterlockedExchange(&s_pp_back, 1);
}

void menu_layout_new_game_word(char *out, size_t n)
{
    MSG_LOCK();
    snprintf(out, n, "%s", s_newgame);
    MSG_UNLOCK();
}

static uint32_t fe_page(void)
{
    const uint32_t h = MEM32(FE_HOLDER);
    const uint32_t p = va_ok(h) ? MEM32(h) : 0;
    return va_ok(p) ? p : 0;
}

/* A page's group element, 0 none. */
static uint32_t page_group(uint32_t page, uint32_t gid)
{
    const uint32_t ids = MEM32(page + 0x14u), ide = MEM32(page + 0x18u), els = MEM32(page + 4u);
    if (!va_ok(ids) || !va_ok(els) || ide < ids || ide - ids > 0x400u)
        return 0;
    for (uint32_t i = 0; ids + 4u * i < ide; i++)
        if (MEM32(ids + 4u * i) == gid) {
            const uint32_t el = MEM32(els + 4u * i);
            return va_ok(el) ? el : 0;
        }
    return 0;
}

static int is_wrap(uint32_t vt)
{
    return vt == 0x005FBDF4u || vt == 0x005FBDA4u || vt == 0x005FBD54u;
}

/* The end of a child's chain (fades and glows at +0x14); *fade = its last fade. */
static uint32_t chain_leaf(uint32_t o, uint32_t *fade)
{
    if (fade)
        *fade = 0;
    for (int d = 0; d < 6 && va_ok(o); d++) {
        const uint32_t vt = MEM32(o);
        if (!is_wrap(vt))
            return o;
        if (fade && vt != 0x005FBD54u)
            *fade = o;
        o = MEM32(o + 0x14u);
    }
    return 0;
}

static void fade_zero(uint32_t f)
{
    if (va_ok(f) && (MEM32(f) == 0x005FBDF4u || MEM32(f) == 0x005FBDA4u))
        MEMF(f + 0x20u) = MEMF(f + 0x24u) = MEMF(f + 0x28u) = 0.0f;
}

/* ui_page_set_group_alpha (0x0024D090; the boards' titles' tp_group_alpha). */
static void group_alpha(uint32_t page, uint32_t gid, float a)
{
    const uint32_t ebp = g_ebp;
    uint32_t bits;
    Regs r;
    memcpy(&bits, &a, 4);
    regs_keep(&r);
    g_esp -= 4;
    MEM32(g_esp) = bits;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    g_ecx = page;
    g_edi = gid;
    sub_0024D090();
    regs_back(&r);
    g_ebp = ebp;
}

/* The frame's matrices: wrappers (+0x14 on), the photo's parts (+0x18..+0x1C). */
static void pl_walk(uint32_t o, int depth)
{
    uint32_t vt;
    if (depth > 6 || !va_ok(o))
        return;
    vt = MEM32(o);
    if (is_wrap(vt) || vt == 0x005FBD7Cu) {
        pl_walk(MEM32(o + 0x14u), depth + 1);
        return;
    }
    if ((vt == 0x005FBCDCu || vt == 0x005FBD2Cu || vt == 0x005FBD68u) && s_pl.nmat < PL_MATS) {
        const uint32_t m = o + (vt == 0x005FBD2Cu ? 0x30u : 0x20u);
        for (int k = 0; k < 16; k++)
            s_pl.mat_own[s_pl.nmat][k] = MEMF(m + 4u * (uint32_t)k);
        s_pl.mat[s_pl.nmat++] = m;
    }
    if (vt == 0x005FBD2Cu) {
        const uint32_t b = MEM32(o + 0x18u), e = MEM32(o + 0x1Cu);
        for (uint32_t p = b; va_ok(b) && p < e && p - b < 0x400u; p += 4u)
            pl_walk(MEM32(p), depth + 1);
    }
}

/* This page's parts; 1 = the frame and the counts found. */
static int pl_find(uint32_t page)
{
    const uint32_t g13 = page_group(page, 0x13u), g14 = page_group(page, 0x14u);
    uint32_t last_pic = 0;

    memset(&s_pl, 0, sizeof s_pl);
    s_pl.page = page;
    if (!g13 || !g14)
        return 0;
    for (uint32_t c = MEM32(g13 + 8u); va_ok(c) && c < MEM32(g13 + 12u) && c - MEM32(g13 + 8u) < 0x100u;
         c += 4u) {
        const uint32_t o = MEM32(c), leaf = chain_leaf(o, NULL);
        if (va_ok(o) && MEM32(o) == 0x005FBD7Cu)
            pl_walk(o, 0);
        else if (leaf && MEM32(leaf) == 0x005FBD04u && MEM32(leaf + 0x38u) == 0x00204F40u) {
            s_pl.title = leaf;
            s_pl.title_x = MEMF(leaf + 0x18u);
        }
    }
    for (uint32_t c = MEM32(g14 + 8u); va_ok(c) && c < MEM32(g14 + 12u) && c - MEM32(g14 + 8u) < 0x100u;
         c += 4u) {
        uint32_t fade;
        const uint32_t leaf = chain_leaf(MEM32(c), &fade);
        int k;
        if (!leaf)
            continue;
        if (MEM32(leaf) == 0x005FBCF0u) {
            last_pic = leaf;
            continue;
        }
        if (MEM32(leaf) == 0x005FBD18u) {
            s_pl.list_fade = fade;
            continue;
        }
        if (MEM32(leaf) != 0x005FBD04u || !last_pic)
            continue;
        k = MEM32(leaf + 0x38u) == 0x00205010u ? 0 : MEM32(leaf + 0x38u) == 0x00205070u ? 1
            : MEM32(leaf + 0x38u) == 0x00204FA0u ? 2 : -1;
        if (k < 0)
            continue;
        s_pl.pic[k] = last_pic;
        s_pl.txt[k] = leaf;
        for (int i = 0; i < 4; i++) {
            s_pl.pic_own[k][i] = MEMF(last_pic + 0x14u + 4u * (uint32_t)i);
            s_pl.txt_own[k][i] = MEMF(leaf + 0x18u + 4u * (uint32_t)i);
        }
        last_pic = 0;
    }
    fprintf(stderr, "[MENULAYOUT] Play page: page %08X, %d frame matrices, counts %s, title %s, "
            "list %s\n", page, s_pl.nmat, s_pl.pic[0] && s_pl.pic[1] && s_pl.pic[2] ? "found" : "missing",
            s_pl.title ? "found" : "missing", s_pl.list_fade ? "found" : "missing");
    return s_pl.nmat > 0 && s_pl.pic[0] && s_pl.pic[1] && s_pl.pic[2];
}

static void pl_put_back(void)
{
    if (s_pl_on && s_pl.page && s_pl.page == fe_page() && MEM32(LEVEL) == 0x1Du) {
        for (int i = 0; i < s_pl.nmat; i++)
            for (int k = 0; k < 16; k++)
                MEMF(s_pl.mat[i] + 4u * (uint32_t)k) = s_pl.mat_own[i][k];
        for (int j = 0; j < 3; j++)
            for (int i = 0; i < 4; i++) {
                MEMF(s_pl.pic[j] + 0x14u + 4u * (uint32_t)i) = s_pl.pic_own[j][i];
                MEMF(s_pl.txt[j] + 0x18u + 4u * (uint32_t)i) = s_pl.txt_own[j][i];
            }
        if (s_pl.title)
            MEMF(s_pl.title + 0x18u) = s_pl.title_x;
        fprintf(stderr, "[MENULAYOUT] Play page: the slot page put back as it was\n");
    }
    s_pl_on = 0;
    s_frame_number = 0;
    s_frame_blank = 0;
    s_frame_have = 0;
    InterlockedExchange(&s_frame_want, 0);
}

/* The picture's shape over 16:9 (the page's x positions follow it: Hor+). */
static float pl_shape(void)
{
    const uint32_t vp = MEM32(VIEWPORTS), cam = va_ok(vp) ? MEM32(vp + 0x144u) : 0;
    float k = 1.0f;
    if (va_ok(cam) && MEMF(cam + 0x90u) > 0.1f && MEMF(cam + 0xA4u) > 0.1f)
        k = MEMF(cam + 0xA4u) / MEMF(cam + 0x90u) / (16.0f / 9.0f);
    return k < 0.7f ? 0.7f : k > 1.4f ? 1.4f : k;
}

static int digits(int v)
{
    char b[16];
    return snprintf(b, sizeof b, "%d", v);
}

/* The money figure's drawn width (its text's units), from the game's own measure:
 * the figure is drawn centred (+0x28), whose draw (0x00248C10) measures the string
 * first (0x003D4F60, whose wrapper in recomp_manual.c hands the width here right
 * after the money's callback). One frame late, so kept with its amount. */
static float s_money_w, s_money_l;
static int s_money_w_val = -1;          /* the amount it was measured for */
static int s_money_ask_val;             /* the amount drawn centred this frame */
static int s_money_ask;                 /* pl_apply centred it; the next measure is its */

void menu_layout_money_width(float w)
{
    if (!s_money_ask || !s_pl_on)
        return;
    s_money_ask = 0;
    if (w <= 0.0f || w > 2000.0f)
        return;
    if (s_money_ask_val != s_money_w_val)
        fprintf(stderr, "[MENULAYOUT] Play page: $%d drawn %.1f wide (letters from %.1f left of x)\n",
                s_money_ask_val, w, s_money_l);
    s_money_w = w;
    s_money_w_val = s_money_ask_val;
}

/* The money's picture and figure, the figure's right end at r (screen scale,
 * as pl_apply's x): it grows leftwards from there as the amount grows. */
static void pl_money(int val, float r, float scale, float pp, float pt)
{
    const uint32_t p = s_pl.pic[0], t = s_pl.txt[0], style = MEM32(t + 0x10u);
    const float ih = PL_ICON * scale, ts = PL_TEXT * scale;
    const int chars = digits(val) + 1;  /* and the $ */
    float w, l = 0.0f, rt, start, x;

    if (s_money_w_val == val)
        w = s_money_w;
    else if (s_money_w_val >= 0)        /* a new amount: the last one's width per character */
        w = s_money_w / (float)(digits(s_money_w_val) + 1) * (float)chars;
    else
        w = (float)chars * PL_CHAR * ts;
    if (va_ok(style))                   /* the draw starts its letters this far left of x */
        l = MEMF(style + 0x10u) * MEMF(style + 0x28u) * ts * (1.0f / 30.0f);
    s_money_l = l;
    rt = r / pt;                        /* (the text's units) */
    start = rt - w;
    MEMF(t + 0x18u) = start + 0.5f * w + 0.5f * l;  /* centred: start = x - w / 2 - l / 2 */
    MEMF(t + 0x1Cu) = PL_ROW_Y - 0.2f * ts;
    MEMF(t + 0x24u) = ts;
    MEM8(t + 0x28u) = 1;
    s_money_ask = 1;
    s_money_ask_val = val;
    /* the picture where it stood before the figure (the left-aligned figure's x was
     * (x + 2 ih pp + ts / 2) / pt + 0.8 ts, drawn from that minus l) */
    x = (start + l - 0.8f * ts) * pt - 2.0f * ih * pp - 0.5f * ts + PL_MONEY_PIC * scale;
    MEMF(p + 0x14u) = (x + ih * pp) / pp;
    MEMF(p + 0x18u) = PL_ROW_Y;
    MEMF(p + 0x20u) = ih;
}

/* Our layout, every frame (the title's centring byte is cleared by each draw). */
static void pl_apply(uint32_t page)
{
    const float k = pl_shape();
    const uint32_t rec = menu_layout_frame_record() ? s_frame_rec : MEM32(REC0 + 8u);
    const float scale = PL_SCALE * (k < 0.9f ? 0.82f : 1.0f);   /* 4:3: smaller, so that it ends on the screen and begins right of the prompts */
    float pp[3], pt[3], x;
    int vals[3];

    for (int i = 0; i < s_pl.nmat; i++) {
        const uint32_t m = s_pl.mat[i];
        const float *o = s_pl.mat_own[i];
        for (int j = 0; j < 12; j++)
            MEMF(m + 4u * (uint32_t)j) = o[j] * PL_FRAME_K;
        MEMF(m + 0x30u) = o[12] + PL_FRAME_DX * k - (k < 0.9f ? 14.0f : 0.0f);  /* (at 4:3 its right edge stood on the screen's) */
        MEMF(m + 0x34u) = o[13] + PL_FRAME_DY;
    }
    /* the counts in a row under the frame: money, chocolate, tails, each its
     * picture and figure. Chocolate and tails from a fixed spot (PL_CHOC_DX from
     * the row's middle), the money's figure ending PL_MONEY_GAP before the
     * chocolate, so a bigger amount grows leftwards (the user 2026-12-02: "move
     * the money closer to the chocolate and shift it as needed as the dollar
     * amount grows"). Worked out on the screen's scale: the pictures stand nearer
     * than the figures (z 35 / 10), so the page's perspective (70 / (70 - z / 10),
     * as the kit's persp_of) moves them further out from the middle. */
    vals[0] = va_ok(rec) ? (int)MEM32(rec + 0x14u) : 0;
    vals[1] = va_ok(rec) ? (int)MEM8(rec + 0x19u) : 0;
    vals[2] = va_ok(rec) ? (int)MEM8(rec + 0x18u) - 1 : 0;
    for (int j = 0; j < 3; j++) {
        pp[j] = 70.0f / (70.0f - 0.1f * s_pl.pic_own[j][2]);
        pt[j] = 70.0f / (70.0f - 0.1f * s_pl.txt_own[j][2]);
    }
    x = PL_ROW_X * k * pp[0] + PL_CHOC_DX;
    {   /* the whole row to the left when its end would be over the screen's edge: at 4:3 the number of tails was cut off (2026-12-29) */
        float end = x;
        for (int j = 1; j < 3; j++)
            end += (2.0f * PL_ICON * pp[j] + 0.5f * PL_TEXT + (float)digits(vals[j]) * PL_CHAR * PL_TEXT * pt[j] + (j < 2 ? PL_GAP : 0.8f * PL_TEXT)) * scale;
        if (end > PL_EDGE * k)
            x -= end - PL_EDGE * k;
    }
    pl_money(vals[0], x - PL_MONEY_GAP * scale, scale, pp[0], pt[0]);
    for (int j = 1; j < 3; j++) {
        const uint32_t p = s_pl.pic[j], t = s_pl.txt[j];
        const float ih = PL_ICON * scale, ts = PL_TEXT * scale;
        MEMF(p + 0x14u) = (x + ih * pp[j]) / pp[j];
        MEMF(p + 0x18u) = PL_ROW_Y;
        MEMF(p + 0x20u) = ih;
        MEMF(t + 0x18u) = (x + 2.0f * ih * pp[j] + 0.5f * ts) / pt[j] + 0.8f * ts;
        MEMF(t + 0x1Cu) = PL_ROW_Y - 0.2f * ts;
        MEMF(t + 0x24u) = ts;
        x += (2.0f * PL_ICON * pp[j] + 0.5f * PL_TEXT
              + (float)digits(vals[j]) * PL_CHAR * PL_TEXT * pt[j] + PL_GAP) * scale;
    }
    if (s_pl.title) {
        MEMF(s_pl.title + 0x18u) = PL_TITLE_X * k;
        MEM8(s_pl.title + 0x28u) = 1;
    }
    if (!s_frame_blank)
        group_alpha(page, 0x14u, 1.0f);
    fade_zero(s_pl.list_fade);
}

/* The page's layout wanted now: Menu Layout Updated, board 5 (Play) zoomed into
 * or zooming, or a save starting from it (state 7, while the page fades). */
static int pl_wanted(void)
{
    if (!menu_layout_on() || MEM32(LEVEL) != 0x1Du || MEM8(BOARD_SHOWN) != 5)
        return 0;
    if (MEM32(FE_STATE) == 7u)
        return s_pl_on;
    return MEM32(FE_STATE) == 3u && (MEMF(ZOOM) > 0.0f || MEMF(ZOOM_SPEED) > 0.0f);
}

int menu_layout_page_place(void)
{
    return settings_preview() && MEM32(FE_STATE) == 3u && pl_wanted();
}

/* The slot page held at 0x13 on the Play board (its case 0 has picked 0x14 / 0x16 /
 * an error page from Game 3's state by then; 0x21 = a save starting). */
static void pl_hold_state(void)
{
    const uint32_t st = MEM32(SUBSTATE);
    if (menu_layout_on() && MEM32(LEVEL) == 0x1Du && MEM32(FE_STATE) == 3u
        && MEM8(BOARD_SHOWN) == 5 && MEMF(ZOOM) >= 0.5f && st && st != 0x21u && st != 0x13u)
        MEM32(SUBSTATE) = 0x13u;
}

/* The game's "New Game" (group 0x16's text) in its language, for the list. */
static void pl_new_game_word(uint32_t page)
{
    const int lang = (int)MEM32(GAME_LANGUAGE);
    const uint32_t g = page_group(page, 0x16u);
    char u[64];
    size_t o = 0;

    if (lang == s_newgame_lang || !g)
        return;
    for (uint32_t c = MEM32(g + 8u); va_ok(c) && c < MEM32(g + 12u) && c - MEM32(g + 8u) < 0x40u;
         c += 4u) {
        const uint32_t leaf = chain_leaf(MEM32(c), NULL), str = leaf ? MEM32(leaf + 0x14u) : 0;
        if (!leaf || MEM32(leaf) != 0x005FBD90u || !va_ok(str))
            continue;
        for (uint32_t i = 0; i < 40; i++) {
            const uint32_t ch = MEM16(str + 2u * i);
            if (!ch)
                break;
            if (ch < 0x80 && o + 1 < sizeof u)
                u[o++] = (char)ch;
            else if (ch < 0x800 && o + 2 < sizeof u) {
                u[o++] = (char)(0xC0 | ch >> 6);
                u[o++] = (char)(0x80 | (ch & 0x3F));
            } else if (o + 3 < sizeof u) {
                u[o++] = (char)(0xE0 | ch >> 12);
                u[o++] = (char)(0x80 | (ch >> 6 & 0x3F));
                u[o++] = (char)(0x80 | (ch & 0x3F));
            }
        }
        break;
    }
    u[o] = '\0';
    MSG_LOCK();
    snprintf(s_newgame, sizeof s_newgame, "%s", u);
    MSG_UNLOCK();
    s_newgame_lang = lang;
    fprintf(stderr, "[MENULAYOUT] Play page: the game's New Game text \"%s\"\n", u);
}

void menu_layout_page_draw(uint32_t page)
{
    if (!settings_preview())
        return;
    if (!pl_wanted() || !va_ok(page) || page != fe_page()) {
        if (s_pl_on || s_frame_have)
            pl_put_back();
        return;
    }
    pl_hold_state();
    pl_new_game_word(page);
    if (page != s_pl.page || !s_pl_on) {
        s_pl_on = 0;
        if (!pl_find(page))
            return;
        s_pl_on = 1;
    }
    pl_apply(page);
}

/* Game thread, after the menu's update: the page held, its frame, the page opened
 * when the board is zoomed into (from the boards or Pub Crawl's toilet door). */
static void pl_update(void)
{
    static int said;
    const long want = s_frame_want;

    if (!pl_wanted())
        return;
    pl_hold_state();
    if (want != s_frame_have && MEM32(FE_STATE) == 3u) {
        char why[64];
        s_frame_have = (int)want;
        if (!frame_set((int)want, why, sizeof why))
            fprintf(stderr, "[MENULAYOUT] Play page: frame %ld: %s\n", want, why);
    }
    if (MEM32(FE_STATE) != 3u || MEMF(ZOOM_SPEED) < 0.0f || s_pp_back || s_pp_age < PL_ALIVE)
        return;
    if (play_page_open()) {
        InterlockedExchange(&s_pp_age, 0);
        fprintf(stderr, "[MENULAYOUT] Play page: opened (zoom %.2f)\n", MEMF(ZOOM));
        said = 0;
    } else if (!said) {
        said = 1;
        fprintf(stderr, "[MENULAYOUT] Play page: another menu is up; waiting\n");
    }
}

/* ---- the boards ------------------------------------------------------------- */

void menu_layout_title(uint32_t slot, uint32_t dst, uint32_t rgb)
{
    static const char *const words[3] = { N_("Exit"), N_("Boss Rush"), N_("Play") };

    if (slot > 2 || !va_ok(dst) || !menu_layout_on())
        return;
    list_ready();
    if (slot == 2 && s_frame_number && MEMF(ZOOM) > 0.0f && !s_pl_on) {
        char label[48];                 /* the console's frame N: the save it shows (the Play
                                           page keeps Play over its list) */
        menu_layout_save_label(s_frame_number, label, sizeof label);
        uput(dst, label, 31);
        return;
    }
    uput(dst, ui_text_in(lang_code(), words[slot]), 31);
    if (slot == 1 && va_ok(rgb) && !s_boss_force && !save_list_story_finished()) {
        /* Locked (D5): grey (not with the Debug menu's unlock). */
        const float g = (MEMF(rgb) + MEMF(rgb + 4u) + MEMF(rgb + 8u)) / 3.0f * 0.45f;
        MEMF(rgb) = MEMF(rgb + 4u) = MEMF(rgb + 8u) = g;
    }
}

/* A on Boss Rush: refused while locked (the game's "can't" sound); unlocked, the
 * boss rush's start page (to-do 243, boss_rush.c). */
static void boss_run_press(void)
{
    list_ready();
    if (!menu_layout_boss_unlocked()) {   /* (the saves, or the Debug menu's unlock) */
        conker_PlayCue((int)CUE_CANT);
        fprintf(stderr, "[MENULAYOUT] Boss Rush is locked: finish the story to unlock\n");
        return;
    }
    if (boss_rush_open_page()) {
        conker_PlayCue((int)CUE_SELECT);
        fprintf(stderr, "[MENULAYOUT] Boss Rush: the start page\n");
    }
}

void menu_layout_boards(void)
{
    uint32_t press;
    int board;

    if (MEM32(LEVEL) != 0x1Du || MEM32(FE_STATE) != 3u || !menu_layout_on())
        return;
    if (InterlockedExchange(&s_pp_back, 0)) {
        /* The Play page's B: the game's own B on the board (the camera below zooms
         * out, with its sound; the Pub Menu's page then closes at zoom 0). */
        if (MEM8(BOARD_SHOWN) == 5 && MEMF(ZOOM) > 0.0f && MEMF(ZOOM_SPEED) >= 0.0f) {
            MEM32(MENU_PRESS) |= 0x20u;
            fprintf(stderr, "[MENULAYOUT] Play page: B, the board zooms out\n");
        }
        return;
    }
    press = MEM32(MENU_PRESS);
    board = (int)MEM8(BOARD_CUR);
    if (!(press & 0x10u) || (board != 3 && board != 4) || MEMF(ZOOM) != 0.0f
        || MEMF(ZOOM_SPEED) != 0.0f || MEMF(TURN_SPEED) != 0.0f)
        return;
    MEM32(MENU_PRESS) = press & ~0x10u;     /* the board never zooms in */
    if (board == 3) {
        fprintf(stderr, "[MENULAYOUT] A on Exit: the quit question\n");
        overlay_open_quit();
    } else {
        boss_run_press();
    }
}

int menu_layout_pub_door(int board)
{
    if (!menu_layout_on())
        return 0;
    if (board == 3) {                   /* the hall's street door: Exit */
        fprintf(stderr, "[MENULAYOUT] Pub Crawl: the street door is Exit: the quit question\n");
        overlay_open_quit();
        return 1;
    }
    if (board == 4) {                   /* the window: Boss Rush */
        boss_run_press();
        return 1;
    }
    return 0;                           /* the toilet: Play (Game 3's page for now) */
}

void menu_layout_menu_update(int after)
{
    static uint8_t started;

    if (!after) {
        started = MEM8(MENU_STARTED);
        if (settings_preview() && MEM32(LEVEL) == 0x1Du)
            take_request();
        return;
    }
    if (!settings_preview())
        return;
    if (!started && MEM8(MENU_STARTED) && menu_layout_on()) {
        /* The menu's start block just reloaded Game 1-3 and took the best of them
         * into the live game: the best of all saves instead (Chapters). */
        list_ready();
        live_best();
    }
    pl_update();                        /* the Play page */
    /* The game's own Erase (the slot pages) splits the found list again too. */
    if (MEM32(LEVEL) == 0x1Du)
        prune_found();
}

/* ---- once a frame -------------------------------------------------------------- */

/* RECOMP_SAVELIST_CMD=<file> (tests, until the console has a command): a line
 * written there is run as menu_layout_command and the file deleted. */
static void cmd_file(void)
{
    static int every;
    static const char *path = (const char *)1;
    char line[128], msg[256];
    FILE *f;

    if (path == (const char *)1)
        path = getenv("RECOMP_SAVELIST_CMD");
    if (!path || !*path || ++every % 20)
        return;
    f = fopen(path, "rb");
    if (!f)
        return;
    line[0] = '\0';
    if (!fgets(line, sizeof line, f))
        line[0] = '\0';
    fclose(f);
    remove(path);
    line[strcspn(line, "\r\n")] = '\0';
    menu_layout_command(line, msg, sizeof msg);
    fprintf(stderr, "[MENULAYOUT] command \"%s\": %s\n", line, msg);
}

void menu_layout_frame(void)
{
    static int marked;
    uint32_t bits;

    if (!settings_preview())
        return;
    if (s_pp_age < 1000)
        InterlockedIncrement(&s_pp_age);  /* the Play page's word (menu_layout_page_alive) */
    if ((s_pl_on || s_frame_have) && !pl_wanted())
        pl_put_back();                  /* (Pub Crawl's walk draws no board page after B) */
    cmd_file();
    /* The ending seen (D1, report d section 5): live bit 199 set while a save
     * is played (not Chapters: [0x0084B118] 0). */
    if (!marked && MEM32(LEVEL) != 0x1Du && va_ok(MEM32(PLAYED))
        && va_ok(bits = MEM32(LIVE_BITS))
        && (MEM8(bits + SL_BIT_ENDING / 8u) >> (SL_BIT_ENDING % 8u)) & 1u) {
        marked = 1;
        list_ready();
        save_list_mark_finished("the ending was seen (bit 199 set in play)");
    }
}

/* ---- commands ------------------------------------------------------------------ */

int menu_layout_command(const char *line, char *msg, size_t n)
{
    char word[16] = "";
    int num = 0, got;

    got = sscanf(line, "%15s %d", word, &num);
    if (got < 1 || !strcmp(word, "list")) {
        int c = menu_layout_saves(1), o = 0;
        o += snprintf(msg + o, n - (size_t)o, "%d save(s):", c);
        for (int i = 0; i < c && o < (int)n - 40; i++) {
            SaveInfo s;
            if (menu_layout_save(i, &s))
                o += snprintf(msg + o, n - (size_t)o, " %d ($%d, %d bits)", s.number, s.money,
                              s.progress);
        }
        snprintf(msg + o, n - (size_t)o, "; last %d, new %d, boss run %s",
                 save_list_last_played(), save_list_next_free(),
                 menu_layout_boss_unlocked() ? "unlocked" : "locked");
        return 0;
    }
    if (!strcmp(word, "finished")) {
        list_ready();
        snprintf(msg, n, "story finished: %s", save_list_story_finished() ? "yes" : "no");
        return 0;
    }
    if (!strcmp(word, "play") && got == 2)
        return !menu_layout_ask(ML_PLAY, num, msg, n);
    if (!strcmp(word, "new"))
        return !menu_layout_ask(ML_NEW, 0, msg, n);
    if (!strcmp(word, "delete") && got == 2)
        return !menu_layout_ask(ML_DELETE, num, msg, n);
    if (!strcmp(word, "frame"))
        return !menu_layout_ask(ML_FRAME, got == 2 ? num : 0, msg, n);
    snprintf(msg, n, "usage: list | play N | new | delete N | frame N (0 = off) | finished");
    return 1;
}
