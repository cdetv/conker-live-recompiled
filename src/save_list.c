/*
 * Any number of story saves (to-do 322; docs/menus-1.0.0.md): see save_list.h.
 *
 * The values per save are the slot record's (report d section 2): Money
 * (+0x14), Lives (+0x18; the frame shows one less, 0x00204FA0), StartingEnergy
 * (+0x19, the chocolate), Time (+0x10, ms), Level, StartPoint, one entry per
 * progress bit by its name (0x0074D00C). The frame's part is edit_save.c's
 * "shown" rule (the last part whose checkpoint bit is set, as 0x0035DE70).
 * Host code: Windows and POSIX file calls only, no guest memory (the game's
 * tables come through the EsRead the caller gives).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "save_list.h"

#define BIT_NAMES   0x0074D00Cu      /* 8 bytes a bit: its name (edit_save.c) */
#define PART_LISTS  0x0074CD44u      /* a chapter's {u16 cash, u16 checkpoint} */
#define PART_COUNTS 0x0074CD68u      /* parts per chapter */

typedef struct {
    SaveInfo info;
    int64_t mtime;              /* the cache's key with size */
    int64_t size;
    int seen;                   /* found by the scan going on */
} Entry;

static char s_dir[512];         /* <save dir> (UTF-8) */
static int s_init;
static Entry s_e[SL_MAX_SAVES];
static int s_n;
static int s_finished = -1;     /* the marker read: -1 not yet */

/* The game's tables, read once. */
static EsRead s_rd;
static void *s_ctx;
static int s_tables;            /* 1 read, -1 failed, 0 not yet */
static uint32_t s_key[ES_BITS];
static int s_parts[ES_CHAPTERS];
static uint16_t s_part_bit[ES_CHAPTERS][16];
static uint32_t s_key_final, s_key_nosuit, s_key_ending, s_key_money, s_key_lives,
    s_key_energy, s_key_time, s_key_level, s_key_spawn;

#ifdef _WIN32
static SRWLOCK s_lock = SRWLOCK_INIT;
#define LOCK()   AcquireSRWLockExclusive(&s_lock)
#define UNLOCK() ReleaseSRWLockExclusive(&s_lock)
#else
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK()   pthread_mutex_lock(&s_lock)
#define UNLOCK() pthread_mutex_unlock(&s_lock)
#endif

/* ---- files --------------------------------------------------------------- */

#ifdef _WIN32
#define SEP "\\"
static int widen(const char *s, WCHAR *w, int n)
{
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) > 0;
}

static FILE *open_read(const char *path)
{
    WCHAR w[600];
    return widen(path, w, 600) ? _wfopen(w, L"rb") : NULL;
}

/* Write time (seconds since 1970) and size; 0 = no such file. */
static int file_stat(const char *path, int64_t *mtime, int64_t *size)
{
    WCHAR w[600];
    WIN32_FILE_ATTRIBUTE_DATA a;
    ULARGE_INTEGER t;

    if (!widen(path, w, 600) || !GetFileAttributesExW(w, GetFileExInfoStandard, &a)
        || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return 0;
    t.LowPart = a.ftLastWriteTime.dwLowDateTime;
    t.HighPart = a.ftLastWriteTime.dwHighDateTime;
    *mtime = (int64_t)(t.QuadPart / 10000000ull) - 11644473600ll;
    *size = (int64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    return 1;
}

static int make_dir(const char *path)
{
    WCHAR w[600];
    return widen(path, w, 600) && (CreateDirectoryW(w, NULL)
                                   || GetLastError() == ERROR_ALREADY_EXISTS);
}

/* Calls fn for each sub-folder (dir = 1) or file (dir = 0) of path. */
static void list_dir(const char *path, int dirs, void (*fn)(const char *name, void *ctx),
                     void *ctx)
{
    WCHAR w[600];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    char name[MAX_PATH * 3];

    if (!widen(path, w, 590))
        return;
    wcscat_s(w, 600, L"\\*");
    h = FindFirstFileW(w, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        const int is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (is_dir != dirs || !wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
            continue;
        if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, (int)sizeof name, NULL,
                                NULL) > 0)
            fn(name, ctx);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static int copy_file(const char *from, const char *to)
{
    WCHAR a[600], b[600];
    return widen(from, a, 600) && widen(to, b, 600) && CopyFileW(a, b, FALSE);
}

static int remove_file(const char *path)
{
    WCHAR w[600];
    return widen(path, w, 600) && DeleteFileW(w);
}

static int remove_dir(const char *path)
{
    WCHAR w[600];
    return widen(path, w, 600) && RemoveDirectoryW(w);
}
#else
#define SEP "/"
static FILE *open_read(const char *path)
{
    return fopen(path, "rb");
}

static int file_stat(const char *path, int64_t *mtime, int64_t *size)
{
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode))
        return 0;
    *mtime = (int64_t)st.st_mtime;
    *size = (int64_t)st.st_size;
    return 1;
}

static int make_dir(const char *path)
{
    return !mkdir(path, 0755) || access(path, F_OK) == 0;
}

static void list_dir(const char *path, int dirs, void (*fn)(const char *name, void *ctx),
                     void *ctx)
{
    DIR *d = opendir(path);
    struct dirent *e;
    char full[1024];

    if (!d)
        return;
    while ((e = readdir(d))) {
        struct stat st;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        snprintf(full, sizeof full, "%s/%s", path, e->d_name);
        if (stat(full, &st) || (S_ISDIR(st.st_mode) != 0) != dirs)
            continue;
        fn(e->d_name, ctx);
    }
    closedir(d);
}

static int copy_file(const char *from, const char *to)
{
    FILE *a = fopen(from, "rb"), *b;
    char buf[8192];
    size_t n;
    int ok = 1;

    if (!a)
        return 0;
    b = fopen(to, "wb");
    if (!b) {
        fclose(a);
        return 0;
    }
    while ((n = fread(buf, 1, sizeof buf, a)) > 0)
        if (fwrite(buf, 1, n, b) != n)
            ok = 0;
    fclose(a);
    return fclose(b) == 0 && ok;
}

static int remove_file(const char *path)
{
    return unlink(path) == 0;
}

static int remove_dir(const char *path)
{
    return rmdir(path) == 0;
}
#endif

/* ---- names ----------------------------------------------------------------- */

/* "Name=..." from a SaveMeta.xbx (UTF-16LE) as UTF-8; 0 = none. */
static int meta_name(const char *folder_path, char *out, size_t n)
{
    char path[600];
    unsigned char buf[512];
    uint16_t u[256];
    size_t got, k, i, start = 0, end;
    FILE *f;

    snprintf(path, sizeof path, "%s" SEP "SaveMeta.xbx", folder_path);
    f = open_read(path);
    if (!f)
        return 0;
    got = fread(buf, 1, sizeof buf, f);
    fclose(f);
    k = got / 2;
    for (i = 0; i < k; i++)
        u[i] = (uint16_t)(buf[2 * i] | buf[2 * i + 1] << 8);
    for (i = 0; i + 5 <= k; i++)
        if (u[i] == 'N' && u[i + 1] == 'a' && u[i + 2] == 'm' && u[i + 3] == 'e'
            && u[i + 4] == '=') {
            start = i + 5;
            break;
        }
    if (!start)
        return 0;
    for (end = start; end < k && u[end] != '\r' && u[end] != '\n' && u[end]; end++)
        ;
    if (end == start)
        return 0;
    {
        size_t o = 0;
        for (i = start; i < end; i++) {
            uint32_t c = u[i];
            if (c < 0x80) {
                if (o + 1 >= n)
                    return 0;
                out[o++] = (char)c;
            } else if (c < 0x800) {
                if (o + 2 >= n)
                    return 0;
                out[o++] = (char)(0xC0 | c >> 6);
                out[o++] = (char)(0x80 | (c & 0x3F));
            } else {
                if (o + 3 >= n)
                    return 0;
                out[o++] = (char)(0xE0 | c >> 12);
                out[o++] = (char)(0x80 | (c >> 6 & 0x3F));
                out[o++] = (char)(0x80 | (c & 0x3F));
            }
        }
        out[o] = '\0';
    }
    return 1;
}

int save_list_name_number(const char *name)
{
    static const char *const words[] = { "Game ", "Spiel ", "Jeu ", "Juego ", "Partita " };
    size_t w;

    for (w = 0; w < sizeof words / sizeof words[0]; w++) {
        const size_t k = strlen(words[w]);
        const char *p;
        int num = 0;
        if (strncmp(name, words[w], k) || name[k] < '1' || name[k] > '9')
            continue;
        for (p = name + k; *p; p++) {
            if (*p < '0' || *p > '9' || num > SL_MAX_NUMBER)
                return 0;
            num = num * 10 + (*p - '0');
        }
        if (num > SL_MAX_NUMBER || (num > 3 && w != 0))
            return 0;
        return num;
    }
    return 0;
}

/* ---- the game's tables ------------------------------------------------------ */

static int rd32(uint32_t va, uint32_t *v)
{
    *v = 0;
    return s_rd(va, v, 4, s_ctx);
}

static void tables(void)
{
    char name[64];
    uint32_t p;

    if (s_tables)
        return;
    s_key_final = edit_save_key("FightTheAlien");
    s_key_nosuit = edit_save_key("FightTheAlienNoSuit");
    s_key_ending = edit_save_key("EndGameCutscene");
    s_key_money = edit_save_key("Money");
    s_key_lives = edit_save_key("Lives");
    s_key_energy = edit_save_key("StartingEnergy");
    s_key_time = edit_save_key("Time");
    s_key_level = edit_save_key("Level");
    s_key_spawn = edit_save_key("StartPoint");
    s_tables = -1;
    if (!s_rd)
        return;
    for (int i = 0; i < ES_BITS; i++) {
        if (!rd32(BIT_NAMES + (uint32_t)i * 8u, &p) || !p || !s_rd(p, name, sizeof name, s_ctx))
            return;
        name[sizeof name - 1] = '\0';
        s_key[i] = edit_save_key(name);
    }
    /* The names this file reads by hand must be the table's (checked here, once). */
    if (s_key[SL_BIT_FINAL] != s_key_final || s_key[SL_BIT_NO_SUIT] != s_key_nosuit
        || s_key[SL_BIT_ENDING] != s_key_ending) {
        fprintf(stderr, "[SAVELIST] the game's progress names aren't the ones expected\n");
        return;
    }
    for (int c = 0; c < ES_CHAPTERS; c++) {
        uint8_t cnt = 0;
        uint32_t l;
        if (!s_rd(PART_COUNTS + (uint32_t)c, &cnt, 1, s_ctx) || cnt != edit_save_parts(c)
            || cnt > 16 || !rd32(PART_LISTS + (uint32_t)c * 4u, &l))
            return;
        s_parts[c] = cnt;
        for (int k = 0; k < cnt; k++) {
            uint16_t b = 0xFFFF;
            if (!s_rd(l + (uint32_t)k * 4u + 2u, &b, 2, s_ctx))
                return;
            s_part_bit[c][k] = b;
        }
    }
    s_tables = 1;
}

/* ---- one save ---------------------------------------------------------------- */

static void read_save(const char *folder_path, SaveInfo *s)
{
    char path[600];
    static uint8_t d[ES_SAVE_SIZE];     /* (under the lock) */
    uint32_t count, v;
    size_t got;
    FILE *f;
    uint8_t bits[(ES_BITS + 7) / 8];

    s->ok = 0;
    snprintf(path, sizeof path, "%s" SEP "conker.bin", folder_path);
    f = open_read(path);
    if (!f)
        return;
    got = fread(d, 1, sizeof d, f);
    fclose(f);
    if (!edit_save_check(d, got, &count))
        return;
#define VAL(key, field) (field = edit_save_value(d, count, key, &v) ? (int)v : 0)
    VAL(s_key_money, s->money);
    VAL(s_key_lives, s->lives);
    VAL(s_key_energy, s->chocolate);
    VAL(s_key_level, s->level);
    VAL(s_key_spawn, s->spawn);
#undef VAL
    s->time_ms = edit_save_value(d, count, s_key_time, &v) ? v : 0;
    s->tails = (int)(uint8_t)(s->lives - 1);    /* as 0x00204FA0: a byte, minus one */
    s->final_fight = edit_save_value(d, count, s_key_final, &v) && v;
    s->no_suit = edit_save_value(d, count, s_key_nosuit, &v) && v;
    s->ending = edit_save_value(d, count, s_key_ending, &v) && v;
    s->progress = 0;
    s->last_bit = -1;
    s->shown = 0;
    if (s_tables > 0) {
        int before = 1;
        memset(bits, 0, sizeof bits);
        for (int i = 0; i < ES_BITS; i++)
            if (edit_save_value(d, count, s_key[i], &v) && v) {
                bits[i >> 3] |= (uint8_t)(1u << (i & 7));
                s->progress++;
                s->last_bit = i;
            }
        for (int c = 0; c < ES_CHAPTERS; c++) {
            for (int p = 0; p < s_parts[c]; p++) {
                const uint16_t b = s_part_bit[c][p];
                if (b < ES_BITS && (bits[b >> 3] >> (b & 7)) & 1)
                    s->shown = before + p;
            }
            before += s_parts[c];
        }
        if (!s->shown)
            s->shown = 1;
    }
    s->ok = 1;
}

/* ---- the scan ---------------------------------------------------------------- */

static Entry *find_folder(const char *folder)
{
    for (int i = 0; i < s_n; i++)
        if (!strcmp(s_e[i].info.folder, folder))
            return &s_e[i];
    return NULL;
}

static void folder_for_number(int number, char *out, size_t n)
{
    snprintf(out, n, "Game%d", number);
}

static void scan_one(const char *folder, void *ctx)
{
    char path[600], name[64];
    int number;
    int64_t mt = 0, sz = 0;
    Entry *e;
    (void)ctx;

    if (strlen(folder) >= sizeof s_e[0].info.folder)
        return;
    snprintf(path, sizeof path, "%s" SEP "saves" SEP "%s", s_dir, folder);
    if (!meta_name(path, name, sizeof name) || !(number = save_list_name_number(name)))
        return;
    {
        char cbin[640];
        snprintf(cbin, sizeof cbin, "%s" SEP "conker.bin", path);
        file_stat(cbin, &mt, &sz);
    }
    e = find_folder(folder);
    if (e && e->info.number == number && e->mtime == mt && e->size == sz
        && !strcmp(e->info.name, name)) {
        e->seen = 1;
        return;
    }
    if (!e) {
        if (s_n >= SL_MAX_SAVES) {
            static int said;
            if (!said++)
                fprintf(stderr, "[SAVELIST] more than %d story saves: the rest left out\n",
                        SL_MAX_SAVES);
            return;
        }
        e = &s_e[s_n++];
    }
    memset(e, 0, sizeof *e);
    e->seen = 1;
    e->mtime = mt;
    e->size = sz;
    e->info.number = number;
    e->info.written = mt;
    snprintf(e->info.folder, sizeof e->info.folder, "%s", folder);
    snprintf(e->info.name, sizeof e->info.name, "%s", name);
    read_save(path, &e->info);
}

static int by_number(const void *a, const void *b)
{
    const Entry *x = (const Entry *)a, *y = (const Entry *)b;
    if (x->info.number != y->info.number)
        return x->info.number - y->info.number;
    return strcmp(x->info.folder, y->info.folder);
}

void save_list_init(const char *save_dir, EsRead rd, void *ctx)
{
    LOCK();
    snprintf(s_dir, sizeof s_dir, "%s", save_dir ? save_dir : ".");
    s_rd = rd;
    s_ctx = ctx;
    s_tables = 0;
    s_n = 0;
    s_finished = -1;
    s_init = 1;
    UNLOCK();
}

int save_list_scan(void)
{
    char saves[600];
    int n, w;

    LOCK();
    if (!s_init) {
        UNLOCK();
        return 0;
    }
    tables();
    for (int i = 0; i < s_n; i++)
        s_e[i].seen = 0;
    snprintf(saves, sizeof saves, "%s" SEP "saves", s_dir);
    list_dir(saves, 1, scan_one, NULL);
    n = 0;
    for (int i = 0; i < s_n; i++)               /* folders gone since */
        if (s_e[i].seen)
            s_e[n++] = s_e[i];
    s_n = n;
    qsort(s_e, (size_t)s_n, sizeof s_e[0], by_number);
    /* Two folders with one number (Game 2 and Spiel 2): the folder named after the
     * number wins, as save_names.c decides the game's slots by folder. */
    n = 0;
    for (int i = 0; i < s_n; i++) {
        char own[16];
        folder_for_number(s_e[i].info.number, own, sizeof own);
        if (n > 0 && s_e[n - 1].info.number == s_e[i].info.number) {
            if (!strcmp(s_e[i].info.folder, own))
                s_e[n - 1] = s_e[i];
            continue;
        }
        s_e[n++] = s_e[i];
    }
    s_n = n;
    w = 0;
    for (int i = 0; i < n; i++)
        if (s_e[i].info.ok && s_e[i].info.final_fight)
            w = s_e[i].info.number;
    UNLOCK();
    if (w)
        save_list_mark_finished("a save reached the final fight (bit 182)");
    return n;
}

int save_list_count(void)
{
    int n;
    LOCK();
    n = s_n;
    UNLOCK();
    return n;
}

int save_list_get(int i, SaveInfo *out)
{
    int ok = 0;
    LOCK();
    if (i >= 0 && i < s_n) {
        *out = s_e[i].info;
        ok = 1;
    }
    UNLOCK();
    return ok;
}

int save_list_find(int number, SaveInfo *out)
{
    int ok = 0;
    LOCK();
    for (int i = 0; i < s_n && !ok; i++)
        if (s_e[i].info.number == number) {
            if (out)
                *out = s_e[i].info;
            ok = 1;
        }
    UNLOCK();
    return ok;
}

int save_list_last_played(void)
{
    int best = 0;
    int64_t t = 0;
    LOCK();
    for (int i = 0; i < s_n; i++)
        if (s_e[i].info.ok && (!best || s_e[i].info.written > t)) {
            best = s_e[i].info.number;
            t = s_e[i].info.written;
        }
    UNLOCK();
    return best;
}

int save_list_next_free(void)
{
    int n = 1;
    LOCK();
    for (int i = 0; i < s_n; i++)   /* sorted by number */
        if (s_e[i].info.number == n)
            n++;
        else if (s_e[i].info.number > n)
            break;
    UNLOCK();
    return n <= SL_MAX_NUMBER ? n : 0;
}

int save_list_best(void)
{
    int best = 0, most = -1;
    LOCK();
    for (int i = 0; i < s_n; i++)   /* lowest number first: a tie keeps the lower */
        if (s_e[i].info.ok && s_e[i].info.progress > most) {
            most = s_e[i].info.progress;
            best = s_e[i].info.number;
        }
    UNLOCK();
    return best;
}

/* ---- delete ------------------------------------------------------------------- */

typedef struct {
    const char *from, *to;
    int failed;
} CopyCtx;

static void copy_one(const char *file, void *ctx)
{
    CopyCtx *c = (CopyCtx *)ctx;
    char a[700], b[700];
    snprintf(a, sizeof a, "%s" SEP "%s", c->from, file);
    snprintf(b, sizeof b, "%s" SEP "%s", c->to, file);
    if (!copy_file(a, b))
        c->failed = 1;
}

static void remove_one(const char *file, void *ctx)
{
    CopyCtx *c = (CopyCtx *)ctx;
    char a[700];
    snprintf(a, sizeof a, "%s" SEP "%s", c->from, file);
    if (!remove_file(a))
        c->failed = 1;
}

#define FAIL(...) do { snprintf(err, errn, __VA_ARGS__); UNLOCK(); return 1; } while (0)

/* Game <number>'s folder copied to backups\ (lock held); its index, -1 = failed
 * (err says why). */
static int backup(int number, char *from, size_t fromn, char *to, size_t ton, char *err,
                  size_t errn)
{
    char backups[600], stamp[32];
    CopyCtx c;
    time_t t = time(NULL);
    struct tm tm;
    int i;

    for (i = 0; i < s_n && s_e[i].info.number != number; i++)
        ;
    if (i == s_n) {
        snprintf(err, errn, "There is no Game %d", number);
        return -1;
    }
    snprintf(from, fromn, "%s" SEP "saves" SEP "%s", s_dir, s_e[i].info.folder);
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H%M%S", &tm);
    snprintf(backups, sizeof backups, "%s" SEP "backups", s_dir);
    snprintf(to, ton, "%s" SEP "%s deleted Game %d", backups, stamp, number);
    if (!make_dir(backups) || !make_dir(to)) {
        snprintf(err, errn, "Can't make %s", to);
        return -1;
    }
    c.from = from;
    c.to = to;
    c.failed = 0;
    list_dir(from, 0, copy_one, &c);
    if (c.failed) {
        snprintf(err, errn, "Can't copy Game %d to %s: nothing deleted", number, to);
        return -1;
    }
    return i;
}

int save_list_backup(int number, char *err, size_t errn)
{
    char from[600], to[700];
    LOCK();
    if (backup(number, from, sizeof from, to, sizeof to, err, errn) < 0) {
        UNLOCK();
        return 1;
    }
    UNLOCK();
    fprintf(stderr, "[SAVELIST] Game %d copied to %s\n", number, to);
    snprintf(err, errn, "%s", to);
    return 0;
}

int save_list_delete(int number, char *err, size_t errn)
{
    char folder[64], from[600], to[700];
    CopyCtx c;
    int i;

    LOCK();
    if ((i = backup(number, from, sizeof from, to, sizeof to, err, errn)) < 0) {
        UNLOCK();
        return 1;
    }
    snprintf(folder, sizeof folder, "%s", s_e[i].info.folder);
    c.from = from;
    c.to = to;
    c.failed = 0;
    list_dir(from, 0, remove_one, &c);
    if (c.failed || !remove_dir(from))
        FAIL("Game %d only partly deleted (a copy is in %s)", number, to);
    memmove(&s_e[i], &s_e[i + 1], sizeof s_e[0] * (size_t)(s_n - i - 1));
    s_n--;
    UNLOCK();
    fprintf(stderr, "[SAVELIST] Game %d deleted (saves" SEP "%s; a copy in %s)\n", number,
            folder, to);
    snprintf(err, errn, "%s", to);
    return 0;
}

#undef FAIL

/* ---- the story finished --------------------------------------------------------- */

static void marker_path(char *out, size_t n)
{
    snprintf(out, n, "%s" SEP "story_finished.txt", s_dir);
}

int save_list_story_finished(void)
{
    int fin;
    LOCK();
    if (s_finished < 0 && s_init) {
        char path[600];
        int64_t mt, sz;
        marker_path(path, sizeof path);
        s_finished = file_stat(path, &mt, &sz);
    }
    fin = s_finished > 0;
    for (int i = 0; i < s_n && !fin; i++)
        fin = s_e[i].info.ok && s_e[i].info.final_fight;
    UNLOCK();
    return fin;
}

void save_list_mark_finished(const char *why)
{
    char path[600];
    int64_t mt, sz;
    FILE *f;

    LOCK();
    if (!s_init) {
        UNLOCK();
        return;
    }
    marker_path(path, sizeof path);
    if (s_finished > 0 || file_stat(path, &mt, &sz)) {
        s_finished = 1;
        UNLOCK();
        return;
    }
#ifdef _WIN32
    {
        WCHAR w[600];
        f = widen(path, w, 600) ? _wfopen(w, L"wb") : NULL;
    }
#else
    f = fopen(path, "wb");
#endif
    if (f) {
        time_t t = time(NULL);
        char stamp[32];
        struct tm tm;
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tm);
        fprintf(f, "Boss Rush unlocked %s: %s\r\n", stamp, why);
        fclose(f);
        s_finished = 1;
    }
    UNLOCK();
    fprintf(stderr, "[SAVELIST] story finished: %s (%s)\n", why,
            f ? "marker written" : "marker could not be written");
}
