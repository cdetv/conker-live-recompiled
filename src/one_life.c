/*
 * One Life (to-do 508). See one_life.h.
 *
 * The user (2026-12-25): a death costs "Back to the start of the chapter", and he has there "the health, cash and
 * progress he had when the chapter began; the normal lives stay untouched; the save is backed up first".
 *
 * What a game's state is: the slot record's fields (0x00353350 fills them from the live game at every save,
 * 0x00353400 puts them back when Play starts a save): level +0x1A and spawn +0x1B (live: [0x0084B248],
 * [0x0084B250]), cash +0x14, lives +0x18, health +0x19, the task flags +0x1D (26 bytes, 0x00801A00), the progress bits
 * +0x37 (31 bytes, [0x0084B290]) and the scenes seen +0x58 (600 bytes, 0x00765608). Nothing else of a story game
 * lives past its menu, so a copy of these is a whole save.
 *
 * The copy (s_snap) is taken when a chapter begins. A chapter's parts are the Chapters list's (0x0074CD44); a part
 * can start once its checkpoint's prerequisites (task row +0xC) are all done and it isn't done itself. When a part of
 * another chapter than the current one can start, that chapter begins: the copy is taken there and then, with the level
 * and the spawn the game's own Chapters list starts that part at (its task row, as 0x001FB760 reads them; the user
 * 2026-12-26: "It should restart the chapter/level as if the player had just selected that chapter/level from chapter
 * select"; Barn Boys begins in the windmill, but starts at the barn). The story goes back to Windy after Uga Buga: that
 * is a new beginning too. A copy taken where a game starts has the pair the game itself would reload after a death.
 *
 * The death: the game's own is left out (no life lost, no Gregg, no reload). At the frame's end the copy goes into
 * the slot record and the live game as 0x00353400 does it, but for the lives, and the game's own last step of Play
 * (0x001FB910) loads the level as a game started from the menu: every task, scene and object is made new from the
 * progress. Never the Chapters list's start 0x001FB760, which makes up its own progress. From the death to that load
 * no save can happen ([0x00801A31] = 0); the first one is the load's own, of the whole state put back.
 *
 * The files. The game's save is only ever written by the game. Ours, in the save folder:
 *   one_life\<Game N>.bin   the copy, so it is still there after a quit, with the progress of the save it belongs to:
 *                           a save that went on without One Life, was edited or put back from a backup no longer fits,
 *                           and the copy is taken anew where that save starts;
 *   backups\one_life\<Game N>\<date time>\        the save's files before the first use (again when it was off between);
 *   backups\one_life\<Game N>\before last death\  ... as they were at the last death.
 * If a backup can't be made, a death stays the game's own.
 */
#include <windows.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"
#include "settings.h"
#include "edit_save.h"
#include "save_list.h"
#include "menu_layout.h"
#include "cheats.h"
#include "speedrun.h"
#include "challenge.h"
#include "one_life.h"

#define LEVEL        0x007FA1F8u
#define LEVEL_ASKED  0x007FA1F4u
#define LOAD_KIND    0x007819D6u    /* what the game's outer loop does next: 2 a game starts, 3 a level loads */
#define MULTI        0x007819D5u
#define CHARS        0x0084A5F8u
#define C_ENERGY     0x3AEu
#define PLAYED       0x0084B118u    /* the slot record being played, 0 = Chapters / a warp: nothing saved */
#define SAVE_LEVEL   0x0084B248u    /* s8: the level a reload goes to */
#define SAVE_CASH    0x0084B24Cu    /* the cash kept over level loads */
#define SAVE_SPAWN   0x0084B250u
#define PROGRESS     0x0084B290u    /* -> the live progress bits */
#define TASK_FLAGS   0x00801A00u
#define SEEN         0x00765608u    /* the scenes seen, 8 bytes a level */
#define SAVE_DUE     0x00801A31u    /* 1 = the game's autosave (0x0035DB60) saves at its next chance */
#define STAT_LIVES   0x008761F8u
#define STAT_HEALTH  0x008761F9u
#define STAT_CASH    0x008761FCu
#define CHAPTER_GAME 0x00801A33u    /* 1 = started from the Chapters list */
#define START_LIVES  0x0074A4D8u
#define TASKS        0x0059E9A0u    /* 20 bytes a checkpoint: +8 level, +0xA spawn, +0xC -> its prerequisites */
#define PARTS        0x0074CD44u    /* per chapter -> {u16 cash, u16 checkpoint} */
#define NPARTS       0x0074CD68u
#define FLAG_BYTES   26
#define BIT_BYTES    31
#define SEEN_BYTES   600
#define PARTS_MAX    16
#define MILLION      1000000        /* the money cheat's: not his */
#define TIME_SLACK   10000u         /* ms: the play time runs on from the menu's Play, before the first load */
#define THRONE_EXT   0x48u          /* a death there respawns in place, no reload */

extern void sub_0035DF40(void);     /* the progress wiped (bits, task flags, task states) */
extern void sub_001FB910(void);     /* Play's last step: a game starts at [SAVE_LEVEL] / [SAVE_SPAWN] */

typedef struct {
    int32_t cash;                   /* -1: the money cheat was on, his own isn't known */
    uint8_t level, spawn, health, chapter;
    uint8_t flags[FLAG_BYTES], bits[BIT_BYTES], seen[SEEN_BYTES];
} Snap;

/* one_life\<Game N>.bin */
#define FILE_MAGIC 0x31464C4Fu      /* "OLF1" */
typedef struct {
    uint32_t magic, size;
    uint32_t saved_time;            /* the save it belongs to: its play time and progress */
    uint8_t  saved_bits[BIT_BYTES], pad;
    Snap     snap;
    uint32_t sum;                   /* of everything before it */
} SnapFile;

static Snap s_snap;
static int s_have;                  /* s_snap holds the chapter's start */
static int s_chapter;               /* the chapter he is in (0-8) */
static int s_want = -1;             /* the level the chapter's part is in, not entered yet; -1 none */
static int s_file_want = -1;        /* ... as the file read last says */
static uint8_t s_bits[BIT_BYTES];   /* the progress as last looked at */
static uint8_t s_can[ES_CHAPTERS][PARTS_MAX];
static char s_name[32];             /* the save's name ("Game 2"), "" = none */
static uint32_t s_saved_time;       /* the save as the game last wrote or loaded it */
static uint8_t s_saved_bits[BIT_BYTES];
static int s_backed;                /* the save's files are backed up for this use */
static int s_backup_failed;
static int s_dirty;                 /* the file is out of date */
static int s_ask;                   /* he died: back at the frame's end */
static int s_ours;                  /* the load asked is ours */
static uint8_t s_lives;             /* his lives over it */

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static int story(void)
{
    return !MEM8(MULTI) && MEM32(LEVEL) != 0x1Du && MEM32(LEVEL) < 0x4Bu && va_ok(MEM32(PROGRESS))
        && va_ok(MEM32(CHARS));
}

/* The option, with nothing that wins over it: God mode and Infinite lives lose no life either way. */
static int one_life_on(void)
{
    return challenge_on(CHALLENGE_ONE_LIFE)
        && !(cheats_active() & (CHEAT_BIT(CHEAT_GOD) | CHEAT_BIT(CHEAT_LIVES)));
}

static void get(uint32_t va, void *out, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        ((uint8_t *)out)[i] = MEM8(va + i);
}

static void put(uint32_t va, const void *in, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        MEM8(va + i) = ((const uint8_t *)in)[i];
}

static const char *chapter_name(int c)
{
    const char *n = edit_save_chapter_name(c);
    return n ? n : "?";
}

/* ---- the chapters -------------------------------------------------------------- */

static int bit(const uint8_t *bits, unsigned i)
{
    return i < ES_BITS && (bits[i >> 3] >> (i & 7u)) & 1;
}

/* Checkpoint cp can start: everything before it is done, it isn't. */
static int can_start(const uint8_t *bits, unsigned cp)
{
    const uint32_t list = MEM32(TASKS + cp * 20u + 0xCu);

    if (cp >= ES_BITS || bit(bits, cp) || !va_ok(list))
        return 0;
    for (uint32_t i = 0; i < 64; i++) {
        const unsigned b = MEM16(list + 2u * i);
        if (b == 0xFFFFu)
            return 1;
        if (!bit(bits, b))
            return 0;
    }
    return 0;
}

static unsigned part_cp(int c, int p)
{
    const uint32_t list = MEM32(PARTS + 4u * (uint32_t)c);
    return va_ok(list) ? MEM16(list + 4u * (uint32_t)p + 2u) : 0xFFFFu;
}

static int part_count(int c)
{
    const int n = MEM8(NPARTS + (uint32_t)c);
    return n < PARTS_MAX ? n : PARTS_MAX;
}

/* The progress looked at anew, no chapter begins from it (a game started). */
static void parts_sync(void)
{
    get(MEM32(PROGRESS), s_bits, BIT_BYTES);
    s_chapter = 0;
    s_want = -1;
    for (int c = 0; c < ES_CHAPTERS; c++)
        for (int p = 0; p < part_count(c); p++) {
            const unsigned cp = part_cp(c, p);
            s_can[c][p] = (uint8_t)can_start(s_bits, cp);
            if (bit(s_bits, cp))        /* the latest part done, as the save's card counts it (0x0035DE70) */
                s_chapter = c;
        }
}

static void snap_take(const char *why)
{
    const uint32_t chr = MEM32(CHARS);
    int e = MEM16(chr + C_ENERGY);

    if (e < 1 || e > 6)
        e = (int8_t)MEM8(STAT_HEALTH);  /* (dying this very frame) */
    s_snap.health = (uint8_t)(e < 1 ? 1 : e > 6 ? 6 : e);
    s_snap.cash = (int32_t)MEM32(STAT_CASH);
    if (s_snap.cash == MILLION && (cheats_active() & CHEAT_BIT(CHEAT_MONEY)))
        s_snap.cash = -1;
    s_snap.level = MEM8(SAVE_LEVEL);
    s_snap.spawn = MEM8(SAVE_SPAWN);
    s_snap.chapter = (uint8_t)s_chapter;
    get(TASK_FLAGS, s_snap.flags, FLAG_BYTES);
    get(MEM32(PROGRESS), s_snap.bits, BIT_BYTES);
    get(SEEN, s_snap.seen, SEEN_BYTES);
    s_have = 1;
    s_dirty = 1;
    fprintf(stderr, "[ONELIFE] %s: the start of %s is level 0x%02X spawn %u, health %u, $%d%s%s\n", why,
            chapter_name(s_chapter), s_snap.level, s_snap.spawn, s_snap.health, s_snap.cash,
            s_name[0] ? ", " : ", no save", s_name);
}

/* The progress moved on: a chapter may begin with it. */
static void parts_update(void)
{
    uint8_t now[BIT_BYTES];
    int next = -1, stays = 0;
    unsigned start = 0;

    get(MEM32(PROGRESS), now, BIT_BYTES);
    if (!memcmp(now, s_bits, BIT_BYTES))
        return;
    memcpy(s_bits, now, BIT_BYTES);
    for (int c = 0; c < ES_CHAPTERS; c++)
        for (int p = 0; p < part_count(c); p++) {
            const unsigned cp = part_cp(c, p);
            const int can = can_start(now, cp);
            if (can && !s_can[c][p]) {
                if (c == s_chapter)
                    stays = 1;
                else if (next < 0) {
                    next = c;
                    start = cp;
                }
            }
            s_can[c][p] = (uint8_t)can;
        }
    if (next < 0 || stays || !s_have)
        return;
    s_chapter = next;
    s_want = -1;
    snap_take("a chapter begins");
    if (MEM16(TASKS + start * 20u + 8u) < 0x4Bu) {      /* where the Chapters list starts it */
        s_snap.level = (uint8_t)MEM16(TASKS + start * 20u + 8u);
        s_snap.spawn = MEM8(TASKS + start * 20u + 0xAu);
        fprintf(stderr, "[ONELIFE] ... it starts at checkpoint %u as in the Chapters list: level 0x%02X spawn %u\n", start,
                s_snap.level, s_snap.spawn);
    }
}

/* ---- files ----------------------------------------------------------------------- */

static uint32_t sum_of(const SnapFile *f)
{
    const uint8_t *p = (const uint8_t *)f;
    uint32_t h = 2166136261u;

    for (size_t i = 0; i < offsetof(SnapFile, sum); i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static void file_path(char *out, size_t n)
{
    snprintf(out, n, "%s\\one_life\\%s.bin", settings_save_dir(), s_name);
}

static void file_write(void)
{
    char dir[MAX_PATH], path[MAX_PATH];
    SnapFile f;
    FILE *h = NULL;
    int ok;

    snprintf(dir, sizeof dir, "%s\\one_life", settings_save_dir());
    CreateDirectoryA(dir, NULL);
    file_path(path, sizeof path);
    memset(&f, 0, sizeof f);
    f.magic = FILE_MAGIC;
    f.pad = (uint8_t)(s_want + 1);      /* the chapter's own level still to be entered, 0 = none */
    f.size = sizeof f;
    f.saved_time = s_saved_time;
    memcpy(f.saved_bits, s_saved_bits, BIT_BYTES);
    f.snap = s_snap;
    f.sum = sum_of(&f);
    s_dirty = 0;
    if (fopen_s(&h, path, "wb") || !h) {
        fprintf(stderr, "[ONELIFE] %s can't be written: the chapter's start is lost at the next start\n", path);
        return;
    }
    ok = fwrite(&f, sizeof f, 1, h) == 1;
    ok = !fclose(h) && ok;
    if (!ok)
        fprintf(stderr, "[ONELIFE] %s: the write failed\n", path);
}

/* The copy that belongs to the save just started (s_saved_*). 1 = in s_snap. */
static int file_read(void)
{
    char path[MAX_PATH];
    SnapFile f;
    FILE *h = NULL;
    int ok;

    file_path(path, sizeof path);
    if (fopen_s(&h, path, "rb") || !h)
        return 0;
    ok = fread(&f, sizeof f, 1, h) == 1;
    fclose(h);
    if (!ok || f.magic != FILE_MAGIC || f.size != sizeof f || f.sum != sum_of(&f) || f.snap.level >= 0x4Bu
        || f.snap.chapter >= ES_CHAPTERS || f.snap.health < 1 || f.snap.health > 6) {
        fprintf(stderr, "[ONELIFE] %s isn't whole: not used\n", path);
        return 0;
    }
    if (memcmp(f.saved_bits, s_saved_bits, BIT_BYTES) || s_saved_time + TIME_SLACK < f.saved_time) {
        fprintf(stderr, "[ONELIFE] %s was played or changed without One Life since: the start is taken anew\n", s_name);
        return 0;
    }
    s_snap = f.snap;
    s_file_want = (int)f.pad - 1;
    return 1;
}

/* The save's files into backups\one_life\<name>\<what>. 1 = all of them. */
static int backup(const char *what)
{
    char folder[64] = "", from[MAX_PATH], to[MAX_PATH], a[MAX_PATH], b[MAX_PATH];
    const int number = save_list_name_number(s_name);
    WIN32_FIND_DATAA fd;
    HANDLE h;
    SaveInfo info;
    int files = 0, failed = 0;

    menu_layout_saves(1);
    if (number && save_list_find(number, &info))
        snprintf(folder, sizeof folder, "%s", info.folder);
    if (!folder[0]) {
        fprintf(stderr, "[ONELIFE] no save folder found for \"%s\"\n", s_name);
        return 0;
    }
    snprintf(to, sizeof to, "%s\\backups", settings_save_dir());
    CreateDirectoryA(to, NULL);
    snprintf(to, sizeof to, "%s\\backups\\one_life", settings_save_dir());
    CreateDirectoryA(to, NULL);
    snprintf(to, sizeof to, "%s\\backups\\one_life\\%s", settings_save_dir(), folder);
    CreateDirectoryA(to, NULL);
    snprintf(to, sizeof to, "%s\\backups\\one_life\\%s\\%s", settings_save_dir(), folder, what);
    CreateDirectoryA(to, NULL);
    snprintf(from, sizeof from, "%s\\saves\\%s", settings_save_dir(), folder);
    snprintf(a, sizeof a, "%s\\*", from);
    h = FindFirstFileA(a, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            snprintf(a, sizeof a, "%s\\%s", from, fd.cFileName);
            snprintf(b, sizeof b, "%s\\%s", to, fd.cFileName);
            if (CopyFileA(a, b, FALSE))
                files++;
            else
                failed++;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    fprintf(stderr, "[ONELIFE] saves\\%s copied to %s (%d files%s)\n", folder, to, files,
            failed ? ", some FAILED" : "");
    return files > 0 && !failed;
}

/* Before the first use on this save. A failure is tried again at the next death only. */
static void backup_first(void)
{
    char stamp[32];
    SYSTEMTIME t;

    GetLocalTime(&t);
    snprintf(stamp, sizeof stamp, "%04u-%02u-%02u %02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
             t.wSecond);
    s_backed = backup(stamp);
    s_backup_failed = !s_backed;
}

/* ---- the save being played ---------------------------------------------------------- */

/* The record's save name: the attached save's (+8), else the slot's own (+0x2C4). */
static void record_name(uint32_t rec, char *out, size_t n)
{
    uint32_t p = MEM32(rec + 8u);
    size_t i = 0;

    if (!va_ok(p) || !MEM16(p))
        p = MEM32(rec + 0x2C4u);
    if (va_ok(p))
        for (; i + 1 < n; i++) {
            const uint16_t c = MEM16(p + 2u * (uint32_t)i);
            if (!c)
                break;
            /* a file's name is made of it */
            out[i] = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == ' '
                     ? (char)c : '_';
        }
    out[i] = 0;
}

static void saved_note(uint32_t rec)
{
    s_saved_time = MEM32(rec + 0x10u);
    get(rec + 0x37u, s_saved_bits, BIT_BYTES);
}

void one_life_saved(uint32_t rec, int ok)
{
    if (!ok || !rec || rec != MEM32(PLAYED))
        return;
    saved_note(rec);
    s_dirty = 1;
    if (!one_life_on())
        s_backed = 0;                   /* it goes on without One Life: turned on again, it is backed up again */
}

void one_life_level_load(int viewer)
{
    const uint32_t rec = MEM32(PLAYED);
    uint8_t bits[BIT_BYTES];
    char name[32] = "";

    if (viewer || MEM8(MULTI))
        return;
    s_ask = 0;
    if (s_ours && MEM32(LEVEL_ASKED) != s_snap.level)
        s_ours = 0;                     /* something else was asked for in the same frame (a console warp) */
    if (s_ours) {
        s_ours = 0;
        if (!va_ok(rec)) {              /* no record to read them from (0x0032D230): the game gave its own */
            MEM8(STAT_LIVES) = s_lives;
            MEM8(STAT_HEALTH) = s_snap.health;
        }
        return;
    }
    if (MEM8(LOAD_KIND) == 3u || MEM32(LEVEL_ASKED) == 0x1Du || !va_ok(MEM32(PROGRESS)))
        return;                         /* a door, a reload, the menu: the same game */

    /* A game starts: Play, New Game, the Chapters list, a warp. The live game is already its save's. */
    if (va_ok(rec)) {
        record_name(rec, name, sizeof name);
        get(rec + 0x37u, bits, BIT_BYTES);
        if (s_have && s_name[0] && !strcmp(name, s_name) && !memcmp(bits, s_saved_bits, BIT_BYTES)
            && MEM32(rec + 0x10u) + TIME_SLACK >= s_saved_time) {
            const int chapter = s_chapter, want = s_want;
            parts_sync();
            s_chapter = chapter;
            s_want = want;
            return;                     /* the same save again, as this run left it */
        }
    }
    s_have = s_backed = s_backup_failed = s_dirty = 0;
    snprintf(s_name, sizeof s_name, "%s", name);
    parts_sync();
    if (!s_name[0])
        return;
    saved_note(rec);
    if (file_read()) {
        s_have = 1;
        s_backed = 1;                   /* (made when that file was) */
        s_chapter = s_snap.chapter;
        s_want = s_file_want;
        fprintf(stderr, "[ONELIFE] %s goes on: the start of %s is level 0x%02X spawn %u, health %u, $%d\n", s_name,
                chapter_name(s_chapter), s_snap.level, s_snap.spawn, s_snap.health, s_snap.cash);
    }
}

void one_life_level_started(int viewer)
{
    const uint32_t lv = MEM32(LEVEL);

    if (viewer || !story() || lv != (uint32_t)MEM8(SAVE_LEVEL))
        return;                         /* (not a level the game saves in: the pair is another level's) */
    parts_update();
    if (!s_have) {
        snap_take("taken where this game starts");
    } else if ((int)lv == s_want) {
        s_want = -1;
        snap_take("the chapter's own level");
    }
}

/* ---- a death ------------------------------------------------------------------------- */

int one_life_player_died(void)
{
    if (s_ask || s_ours)
        return 1;                       /* on the way back already */
    if (!one_life_on() || !story() || !s_have || MEM32(LEVEL) == THRONE_EXT)
        return 0;
    if (va_ok(MEM32(PLAYED))) {
        if (!s_backed)
            backup_first();
        if (!s_backed || !backup("before last death")) {
            fprintf(stderr, "[ONELIFE] the save can't be backed up: this death stays the game's own\n");
            return 0;
        }
    }
    s_ask = 1;
    fprintf(stderr, "[ONELIFE] Conker died in level 0x%02X: back to the start of %s\n", MEM32(LEVEL),
            chapter_name(s_snap.chapter));
    return 1;
}

static void go_back(void)
{
    const uint32_t rec = MEM32(PLAYED), chr = MEM32(CHARS), ctl = MEM32(chr + 0x568u);
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp;
    const uint32_t cash = s_snap.cash < 0 ? MEM32(STAT_CASH) : (uint32_t)s_snap.cash;
    const uint8_t chapter_game = MEM8(CHAPTER_GAME), start_lives = MEM8(START_LIVES);
    uint8_t seen[SEEN_BYTES];

    s_lives = MEM8(STAT_LIVES);
    /* A scene he has seen stays seen: only the skip asks for it, and it is his to skip the second time too. */
    get(SEEN, seen, SEEN_BYTES);
    for (int i = 0; i < SEEN_BYTES; i++)
        seen[i] |= s_snap.seen[i];

    /* The slot record, as a save at the chapter's start filled it (0x00353350); the lives are today's. The new
     * game's stats are read from it (0x0032D230). */
    if (va_ok(rec)) {
        MEM32(rec + 0x14u) = cash;
        MEM8(rec + 0x18u) = s_lives;
        MEM8(rec + 0x19u) = s_snap.health;
        MEM8(rec + 0x1Au) = s_snap.level;
        MEM8(rec + 0x1Bu) = s_snap.spawn;
        put(rec + 0x1Du, s_snap.flags, FLAG_BYTES);
        put(rec + 0x37u, s_snap.bits, BIT_BYTES);
        put(rec + 0x58u, seen, SEEN_BYTES);
    }
    /* The live game from it (0x00353400). */
    MEM8(SAVE_LEVEL) = s_snap.level;
    MEM8(SAVE_SPAWN) = s_snap.spawn;
    MEM32(STAT_CASH) = cash;
    MEM32(SAVE_CASH) = cash;
    MEM8(STAT_HEALTH) = s_snap.health;
    MEM16(chr + C_ENERGY) = s_snap.health;
    MEM16(chr + 0x1B8u) = 0;            /* as player_died does */
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address, popped by the callee */
    sub_0035DF40();
    put(TASK_FLAGS, s_snap.flags, FLAG_BYTES);
    put(MEM32(PROGRESS), s_snap.bits, BIT_BYTES);
    put(SEEN, seen, SEEN_BYTES);

    /* The game starts there, as Play's last step does it; what a warp in play also does (0x0009EEE0). */
    MEM16(0x00847258u) = 0;
    MEM8(0x007FA275u) = 0;              /* not paused */
    if (va_ok(ctl))
        MEM8(ctl + 0x1FCu) = s_snap.spawn;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_001FB910();
    MEM8(CHAPTER_GAME) = chapter_game;
    MEM8(START_LIVES) = start_lives;
    MEM8(SAVE_DUE) = 0;                 /* no save before the load's own */
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp;

    {
        /* The chapter's own level still not entered stays wanted: its entrance is the start then (seen 2026-12-26: a
         * death in the windmill before the barn, and the barn no longer counted). */
        const int chapter = s_snap.chapter, want = s_want;
        parts_sync();
        s_chapter = chapter;
        s_want = want;
    }
    speedrun_went_back();
    s_ours = MEM8(LOAD_KIND) == 2u;
    s_ask = !s_ours;                    /* refused (never seen): again next frame */
    fprintf(stderr, "[ONELIFE] back to %s: level 0x%02X spawn %u, health %u, $%d, lives %d as before%s\n",
            chapter_name(s_chapter), s_snap.level, s_snap.spawn, s_snap.health, (int)cash, (int)(int8_t)s_lives,
            MEM8(LOAD_KIND) == 2u ? "" : " (the load was REFUSED)");
}

void one_life_frame(int viewer)
{
    if (viewer || !story() || !s_have)
        return;
    if (s_ask) {
        if (!MEM8(0x0076EC82u) && !MEM8(0x00771130u))   /* 0x001FB910's own conditions */
            go_back();
        return;
    }
    if (s_ours || MEM8(LOAD_KIND))
        return;
    parts_update();
    if (!s_name[0] || !one_life_on())
        return;
    if (!s_backed && !s_backup_failed)
        backup_first();
    if (s_dirty && s_backed)
        file_write();
}

int one_life_shown(void)
{
    return one_life_on();
}
