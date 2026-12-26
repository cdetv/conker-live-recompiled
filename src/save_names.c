/**
 * Save folders named after their saves (SPEC 9.1 user files, user 2026-10-31).
 *
 * XAPI keeps each save in U:\<12 hex digits>\, a hash of the save's name
 * (0x0042E6BB: the name's UTF-16 characters as one number, modulo
 * 2^48 - 59): "Game 1" is 10C2167B1950, the multiplayer profile "drop"
 * 0072006F177C. On disk they are <save dir>\saves\Game1 and saves\drop
 * instead; the game still sees the hex names:
 *
 *   - g_xbox_path_redirect sends U:\ itself to saves\ and U:\<hex>\... to the
 *     folder of the save whose SaveMeta.xbx name hashes to <hex>. U:\'s own
 *     files (TitleMeta.xbx, TitleImage.xbx, SaveImage.xbx) stay in the old
 *     UserData\4d530051\.
 *   - g_xbox_dir_entry_redirect lists saves\<folder> as its hex name, so the
 *     game's look through U:\ (multiplayer profiles) finds them.
 *   - A save the game creates gets its named folder at once: the entry hook
 *     on 0x0042E6BB (recomp_manual.c) tells save_names_seen which name a hex
 *     belongs to before XAPI creates the folder.
 *
 * Story slots are GameN in every language ("Game 1", "Spiel 1", "Jeu 1",
 * "Juego 1", "Partita 1"); other names keep their text with characters
 * Windows refuses replaced by "_", and " (2)" when a folder is taken. A
 * folder is found by its SaveMeta.xbx name, so renaming one by hand is
 * harmless; two folders with the same save: the one named after it wins.
 * Story slots are the exception: saves\Game1..3 decide the slot, so a save
 * copied into another slot's folder becomes that slot at the next start
 * (its SaveMeta.xbx name renumbered). At start the old layout,
 * UserData\4d530051\<hex>\, is moved in, and a saves\<hex> folder with a
 * name is renamed.
 *
 * Any number of story saves (to-do 322, behind settings_preview() until
 * 1.0.0): "Game 4", "Game 12" ... are story saves too (folders Game4,
 * Game12), always named "Game N" whatever the language. The game's own
 * listing of U:\ never sees them (g_xbox_dir_entry_redirect hides them), or
 * it would take them for multiplayer profiles; they are played by name
 * through menu_layout.c's extra slot record, which the path redirect serves.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "host_path.h"
#include "save_backups.h"
#include "save_names.h"
#include "settings.h"

/* kernel.h; the host path is WCHAR on Windows, UTF-8 on Linux (host_path.h).
 * Save names stay UTF-16 on both (WCHAR, u16_ calls): the hex is their hash. */
extern int (*g_xbox_path_redirect)(const char *xbox_path,
                                   HOST_CHAR *host_path, DWORD buf_size);
extern int (*g_xbox_dir_entry_redirect)(const HOST_CHAR *host_dir,
                                        const HOST_CHAR *host_name,
                                        char *guest_name, DWORD buf_size);

#define MAX_SAVES 128
#define MAX_SEEN  64

typedef struct {
    char  hex[13];
    HOST_CHAR folder[MAX_PATH];     /* in saves\ */
    int   own;                  /* the folder is named after its save */
    int   story;                /* its story save's number (to-do 322), 0 = none */
} SaveFolder;

typedef struct {
    char  hex[13];
    WCHAR name[64];
} SeenName;

static SaveFolder s_map[MAX_SAVES];
static int s_count;
static SeenName s_seen[MAX_SEEN];
static int s_seen_next;
static CRITICAL_SECTION s_lock;
static int s_on;
static HOST_CHAR s_saves[MAX_PATH];      /* <save dir>\saves */
static HOST_CHAR s_saves_final[MAX_PATH];/* as GetFinalPathNameByHandleW gives it */
static HOST_CHAR s_old[MAX_PATH];        /* <save dir>\UserData\4d530051 */
static HOST_CHAR s_save_root[MAX_PATH];
static int (*s_prev)(const char *, HOST_CHAR *, DWORD);

static void hash_name(const WCHAR *name, char out[13])
{
    uint64_t h = 0;
    for (; *name; name++)
        h = (h * 0x10000u + *name) % 0xFFFFFFFFFFC5ull;
    sprintf_s(out, 13, "%012llX", (unsigned long long)h);
}

static int is_hex12_w(const HOST_CHAR *s)
{
    int i;
    for (i = 0; i < 12; i++)
        if (!host_isxdigit(s[i]))
            return 0;
    return s[12] == HOST_T('\0');
}

/* "Name=..." from <dir>\SaveMeta.xbx (UTF-16). */
static int meta_name(const HOST_CHAR *dir, WCHAR *name, size_t n)
{
    HOST_CHAR path[MAX_PATH];
    WCHAR buf[256];
    HANDLE h;
    DWORD got = 0;
    WCHAR *p, *end;

    host_snprintf(path, MAX_PATH, HOST_T("%s\\SaveMeta.xbx"), dir);
    h = host_create_file(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE
                    | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    ReadFile(h, buf, sizeof(buf) - sizeof(WCHAR), &got, NULL);
    CloseHandle(h);
    buf[got / sizeof(WCHAR)] = U16_T('\0');
    p = u16_strstr(buf, U16_T("Name="));
    if (!p)
        return 0;
    p += 5;
    end = p + u16_strcspn(p, U16_T("\r\n"));
    if (end == p || (size_t)(end - p) >= n)
        return 0;
    u16_strncpy(name, n, p, (size_t)(end - p));
    return 1;
}

/* A story save's number from its name, 0 for any other name: "Game 1" to
 * "Game 3" in the game's languages ("Spiel 2", "Partita 3"); with
 * settings_preview() (to-do 322) also "Game 4" and up (save_list.c's rule:
 * no leading 0, at most 999). Without it, as before: one digit 1-9 after
 * any of the words. */
static int story_number(const WCHAR *name, size_t *digit_at)
{
    static const WCHAR *const slots[] = { U16_T("Game "), U16_T("Spiel "), U16_T("Jeu "),
                                          U16_T("Juego "), U16_T("Partita ") };
    size_t i;

    for (i = 0; i < sizeof(slots) / sizeof(slots[0]); i++) {
        size_t k = u16_strlen(slots[i]);
        const WCHAR *p;
        int num = 0;
        if (u16_strncmp(name, slots[i], k) || name[k] < U16_T('1') || name[k] > U16_T('9'))
            continue;
        if (!settings_preview()) {      /* the rule before to-do 322: one digit, any word */
            if (name[k + 1])
                continue;
            if (digit_at)
                *digit_at = k;
            return name[k] - U16_T('0');
        }
        for (p = name + k; *p; p++) {
            if (*p < U16_T('0') || *p > U16_T('9') || num > 999)
                return 0;
            num = num * 10 + (*p - U16_T('0'));
        }
        if (num > 999 || (num > 3 && (i != 0 || !settings_preview())))
            return 0;
        if (digit_at)
            *digit_at = k;
        return num;
    }
    return 0;
}

/* Where the digit of a story slot's name is ("Game 1", "Spiel 2", ...), or
 * 0 for any other name. */
static size_t slot_digit_at(const WCHAR *name)
{
    size_t k = 0;
    return story_number(name, &k) ? k : 0;
}

/* The folder name a save name gets (before " (2)"): the same rules on
 * Linux, so a save folder means the same save on both. */
static void folder_for(const WCHAR *name, HOST_CHAR *out, size_t n)
{
    static const HOST_CHAR *const reserved[] = { HOST_T("CON"), HOST_T("PRN"), HOST_T("AUX"), HOST_T("NUL"),
        HOST_T("COM1"), HOST_T("COM2"), HOST_T("COM3"), HOST_T("COM4"), HOST_T("LPT1"), HOST_T("LPT2"), HOST_T("LPT3") };
    size_t i, len, k = slot_digit_at(name);

    if (k) {
#ifdef _WIN32
        swprintf_s(out, n, L"Game%s", name + k);
#else
        char num[8];                    /* digits only (story_number) */
        u16_to_utf8(name + k, num, sizeof num);
        snprintf(out, n, "Game%s", num);
#endif
        return;
    }
#ifdef _WIN32
    host_strcpy(out, n, name);
    for (i = 0; out[i]; i++)
        if (out[i] < 32 || host_strchr(HOST_T("<>:\"/\\|?*"), out[i]))
            out[i] = HOST_T('_');
#else
    {
        WCHAR u[64];                    /* names are under 64 (meta_name, save_names_seen) */

        for (i = 0; i + 1 < 64 && name[i]; i++)
            u[i] = name[i] < 32 || (name[i] < 128 && strchr("<>:\"/\\|?*", (char)name[i]))
                   ? U16_T('_') : name[i];
        u[i] = 0;
        u16_to_utf8(u, out, n);
    }
#endif
    len = host_strlen(out);
    while (len && (out[len - 1] == HOST_T(' ') || out[len - 1] == HOST_T('.')))
        out[--len] = HOST_T('\0');
    if (!len)
        host_strcpy(out, n, HOST_T("_"));
    for (i = 0; i < sizeof(reserved) / sizeof(reserved[0]); i++)
        if (!host_stricmp(out, reserved[i]))
            host_strcat(out, n, HOST_T("_"));
}

static int folder_exists(const HOST_CHAR *folder)
{
    HOST_CHAR path[MAX_PATH];
    DWORD a;
    host_snprintf(path, MAX_PATH, HOST_T("%s\\%s"), s_saves, folder);
    a = host_attributes(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* <base>, else "<base> (2)", ... : one not in saves\ yet. */
static void free_folder(const HOST_CHAR *base, HOST_CHAR *out, size_t n)
{
    int k;
    host_strcpy(out, n, base);
    for (k = 2; folder_exists(out) && k < 1000; k++)
        host_snprintf(out, n, HOST_T("%s (%d)"), base, k);
}

static SaveFolder *find_hex(const char *hex)
{
    int i;
    for (i = 0; i < s_count; i++)
        if (!_stricmp(s_map[i].hex, hex))
            return &s_map[i];
    return NULL;
}

static void put(const char *hex, const HOST_CHAR *folder, int own, int story)
{
    SaveFolder *e = find_hex(hex);
    if (!e) {
        if (s_count >= MAX_SAVES)
            return;
        e = &s_map[s_count++];
        strcpy_s(e->hex, sizeof(e->hex), hex);
    }
    host_strcpy(e->folder, MAX_PATH, folder);
    e->own = own;
    e->story = story;
}

/* The hex a folder in saves\ stands for: its save's name, else its own
 * name when that is a hex name (a folder XAPI made before its name came).
 * *own: the folder carries the name its save gets (saves\Game2 for "Game 2",
 * not a copy such as saves\Game2 - Copy). */
static int folder_hex(const HOST_CHAR *folder, char hex[13], int *own, int *story)
{
    HOST_CHAR dir[MAX_PATH], base[MAX_PATH];
    WCHAR name[64];
    host_snprintf(dir, MAX_PATH, HOST_T("%s\\%s"), s_saves, folder);
    *story = 0;
    if (meta_name(dir, name, 64)) {
        hash_name(name, hex);
        folder_for(name, base, MAX_PATH);
        *own = !host_stricmp(folder, base);
        *story = story_number(name, NULL);
        return 1;
    }
    if (is_hex12_w(folder)) {
        host_to_narrow(CP_ACP, 0, folder, -1, hex, 13, NULL, NULL);
        _strupr_s(hex, 13);
        *own = 0;
        return 1;
    }
    return 0;
}

static void scan(void)
{
    HOST_CHAR pattern[MAX_PATH];
    HOST_FIND_DATA fd;
    HANDLE h;
    char hex[13];
    int own, story;

    host_snprintf(pattern, MAX_PATH, HOST_T("%s\\*"), s_saves);
    h = host_find_first(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            && host_strcmp(fd.cFileName, HOST_T(".")) && host_strcmp(fd.cFileName, HOST_T(".."))
            && folder_hex(fd.cFileName, hex, &own, &story)) {
            /* Two folders with the same save: the one named after it wins. */
            SaveFolder *e = find_hex(hex);
            if (!e || own || !e->own || !folder_exists(e->folder))
                put(hex, fd.cFileName, own, story);
        }
    } while (host_find_next(h, &fd));
    FindClose(h);
}

/* The folder in saves\ for a hex name (s_lock held). */
static void lookup(const char *hex, HOST_CHAR *folder, size_t n)
{
    SaveFolder *e = find_hex(hex);
    int i;

    if (!e || !folder_exists(e->folder)) {
        scan();
        e = find_hex(hex);
    }
    if (e && folder_exists(e->folder)) {
        host_strcpy(folder, n, e->folder);
        return;
    }
    /* Not on disk (yet): named after the save when XAPI just hashed it. */
    for (i = 0; i < MAX_SEEN; i++)
        if (!_stricmp(s_seen[i].hex, hex)) {
            HOST_CHAR base[MAX_PATH];
            folder_for(s_seen[i].name, base, MAX_PATH);
            free_folder(base, folder, n);
            put(hex, folder, !host_stricmp(folder, base), story_number(s_seen[i].name, NULL));
            return;
        }
    host_from_narrow(CP_ACP, 0, hex, -1, folder, (int)n);
    put(hex, folder, 0, 0);
}

void save_names_seen(const WCHAR *name)
{
    char hex[13];
    int i;

    if (!s_on || !*name || u16_strlen(name) >= 64)
        return;
    hash_name(name, hex);
    EnterCriticalSection(&s_lock);
    for (i = 0; i < MAX_SEEN; i++)
        if (!strcmp(s_seen[i].hex, hex))
            break;
    if (i == MAX_SEEN) {
        i = s_seen_next;
        s_seen_next = (s_seen_next + 1) % MAX_SEEN;
        strcpy_s(s_seen[i].hex, sizeof(s_seen[i].hex), hex);
        u16_strcpy(s_seen[i].name, 64, name);
    }
    LeaveCriticalSection(&s_lock);
}

static int redirect(const char *xbox_path, HOST_CHAR *host, DWORD n)
{
    static const char prefix[] = "\\Device\\Harddisk0\\partition1\\UDATA\\4d530051";
    const size_t len = sizeof(prefix) - 1;
    const char *rest;
    char hex[13];
    HOST_CHAR folder[MAX_PATH], tail[MAX_PATH];
    int i;

    if (_strnicmp(xbox_path, prefix, len)
        || (xbox_path[len] && xbox_path[len] != '\\'))
        return s_prev ? s_prev(xbox_path, host, n) : 0;
    rest = xbox_path + len;
    if (*rest == '\\')
        rest++;
    if (!*rest) {                       /* U:\ itself: the list of saves */
        host_strcpy(host, n, s_saves);
        return 1;
    }
    for (i = 0; i < 12; i++)
        if (!isxdigit((unsigned char)rest[i]))
            return 0;                   /* U:\'s own files */
    if (rest[12] && rest[12] != '\\')
        return 0;
    memcpy(hex, rest, 12);
    hex[12] = '\0';
    _strupr_s(hex, sizeof(hex));
    host_from_narrow(CP_ACP, 0, rest + 12, -1, tail, MAX_PATH);
    EnterCriticalSection(&s_lock);
    lookup(hex, folder, MAX_PATH);
    LeaveCriticalSection(&s_lock);
    save_backups_before_open(folder);  /* to-do 487: its last states kept by themselves */
    host_snprintf(host, n, HOST_T("%s\\%s%s"), s_saves, folder, tail);
    {
        size_t k = host_strlen(host);
        while (k > 1 && host[k - 1] == HOST_T('\\'))
            host[--k] = HOST_T('\0');
    }
    return 1;
}

/* Lists saves\<folder> to the game as its hex name. Story saves 4 and up
 * (to-do 322) are left out (-1, kernel.h): the game's split of the found
 * saves (0x0034F860) would put them in the multiplayer profile list. They are
 * opened by name (redirect) from menu_layout.c's extra slot record. */
static int dir_entry(const HOST_CHAR *host_dir, const HOST_CHAR *host_name,
                     char *guest_name, DWORD n)
{
    int i, found = 0;

    if (host_stricmp(host_dir, s_saves_final))
        return 0;
    EnterCriticalSection(&s_lock);
    for (int pass = 0; pass < 2 && !found; pass++) {
        if (pass)
            scan();
        for (i = 0; i < s_count; i++)
            if (!host_stricmp(s_map[i].folder, host_name)) {
                strcpy_s(guest_name, n, s_map[i].hex);
                found = s_map[i].story > 3 && settings_preview() ? -1 : 1;
                break;
            }
    }
    LeaveCriticalSection(&s_lock);
    return found;
}

/* Moves <from> to saves\<folder>, or to backups\ when that save is in
 * saves\ already (the folder there wins: it is the one played since). */
static void move_in(const HOST_CHAR *from, const char *hex, const HOST_CHAR *base)
{
    HOST_CHAR folder[MAX_PATH], to[MAX_PATH];
    SaveFolder *e;

    scan();
    e = find_hex(hex);
    if (e && folder_exists(e->folder)) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        host_snprintf(to, MAX_PATH, HOST_T("%s\\backups\\%04u-%02u-%02u %02u%02u%02u old ")
                   HOST_T("save layout"), s_save_root, t.wYear, t.wMonth, t.wDay,
                   t.wHour, t.wMinute, t.wSecond);
        {
            HOST_CHAR backups[MAX_PATH];
            host_snprintf(backups, MAX_PATH, HOST_T("%s\\backups"), s_save_root);
            host_create_dir(backups, NULL);
        }
        host_create_dir(to, NULL);
        host_strcat(to, MAX_PATH, host_strrchr(from, HOST_T('\\')));
        fprintf(stderr, "[SAVES] %" HOST_PRIs " is in saves\\%" HOST_PRIs " already: old copy to %"
                HOST_PRIs "\n", from, e->folder, to);
    } else {
        free_folder(base, folder, MAX_PATH);
        host_snprintf(to, MAX_PATH, HOST_T("%s\\%s"), s_saves, folder);
        fprintf(stderr, "[SAVES] %" HOST_PRIs " -> saves\\%" HOST_PRIs "\n",
                host_strrchr(from, HOST_T('\\')) + 1, folder);
    }
    if (!host_move_file(from, to, 0))
        fprintf(stderr, "[SAVES] could not move %" HOST_PRIs " (error %lu)\n", from,
                (unsigned long)GetLastError());
}

/* A story slot's folder decides its slot (to-do 82): Game 2's files copied
 * into saves\Game3 still say "Game 2" in SaveMeta.xbx, a second Game 2 that
 * leaves slot 3 empty. The name gets the folder's number, the language's
 * word kept ("Spiel 2" -> "Spiel 3"). Saves 4 and up (to-do 322, with
 * settings_preview()) likewise, always as "Game N". */
#ifndef _WIN32
/* Linux: UTF-16 text has no swprintf (wchar_t is 32-bit there). Appends up
 * to count units of s to d (n units in all), and ASCII text likewise. */
static void u16_append(WCHAR *d, size_t n, const WCHAR *s, size_t count)
{
    size_t len = u16_strlen(d), i;
    for (i = 0; i < count && s[i] && len + 1 < n; i++)
        d[len++] = s[i];
    d[len] = 0;
}

static void u16_append_ascii(WCHAR *d, size_t n, const char *s)
{
    size_t len = u16_strlen(d);
    for (; *s && len + 1 < n; s++)
        d[len++] = (WCHAR)(unsigned char)*s;
    d[len] = 0;
}
#endif

static void slots_follow_folders(void)
{
    HOST_CHAR pattern[MAX_PATH], dir[MAX_PATH], path[MAX_PATH];
    WCHAR name[64];
    WCHAR buf[1024], out[1100], now[64], *p;
    HOST_FIND_DATA fd;
    HANDLE h, f;
    DWORD got, wrote;
    size_t k;

    host_snprintf(pattern, MAX_PATH, HOST_T("%s\\Game*"), s_saves);
    h = host_find_first(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        /* The folder's number: "Game<N>", N from 1 with no leading 0. */
        const HOST_CHAR *d = fd.cFileName + 4;
        int slot = 0, was;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            || host_strnicmp(fd.cFileName, HOST_T("Game"), 4) || *d < HOST_T('1') || *d > HOST_T('9'))
            continue;
        for (; *d >= HOST_T('0') && *d <= HOST_T('9') && slot <= 999; d++)
            slot = slot * 10 + (*d - HOST_T('0'));
        if (*d || slot > 999 || (slot > 3 && !settings_preview()))
            continue;
        host_snprintf(dir, MAX_PATH, HOST_T("%s\\%s"), s_saves, fd.cFileName);
        k = 0;
        if (!meta_name(dir, name, 64) || !(was = story_number(name, &k)) || was == slot)
            continue;
#ifdef _WIN32
        if (slot > 3)
            swprintf_s(now, 64, L"Game %d", slot);
        else
            swprintf_s(now, 64, L"%.*s%d", (int)k, name, slot);
#else
        {
            char num[16];
            now[0] = 0;
            if (slot > 3)
                u16_append_ascii(now, 64, "Game ");
            else
                u16_append(now, 64, name, k);
            snprintf(num, sizeof num, "%d", slot);
            u16_append_ascii(now, 64, num);
        }
#endif
        host_snprintf(path, MAX_PATH, HOST_T("%s\\SaveMeta.xbx"), dir);
        f = host_create_file(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                        NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "[SAVES] saves\\%" HOST_PRIs " holds %" U16_PRIs ": could not rename it "
                    "(error %lu)\n", fd.cFileName, U16_LOG(name), (unsigned long)GetLastError());
            continue;
        }
        got = 0;
        ReadFile(f, buf, sizeof(buf) - sizeof(WCHAR), &got, NULL);
        buf[got / sizeof(WCHAR)] = U16_T('\0');
        p = got < sizeof(buf) - sizeof(WCHAR) ? u16_strstr(buf, U16_T("Name=")) : NULL;
        if (p && !u16_strncmp(p + 5, name, u16_strlen(name))) {
            /* The text before the name, the new name, the rest. */
            const size_t before = (size_t)(p + 5 - buf);
#ifdef _WIN32
            swprintf_s(out, 1100, L"%.*s%s%s", (int)before, buf, now,
                       p + 5 + wcslen(name));
#else
            out[0] = 0;
            u16_append(out, 1100, buf, before);
            u16_append(out, 1100, now, (size_t)-1);
            u16_append(out, 1100, p + 5 + u16_strlen(name), (size_t)-1);
#endif
            SetFilePointer(f, 0, NULL, FILE_BEGIN);
            if (WriteFile(f, out, (DWORD)(u16_strlen(out) * sizeof(WCHAR)), &wrote, NULL)
                && wrote == u16_strlen(out) * sizeof(WCHAR) && SetEndOfFile(f))
                fprintf(stderr, "[SAVES] saves\\%" HOST_PRIs " held Game %d's save (%" U16_PRIs "): "
                        "now %" U16_PRIs "\n", fd.cFileName, was, U16_LOG(name), U16_LOG(now));
        }
        CloseHandle(f);
    } while (host_find_next(h, &fd));
    FindClose(h);
}

/* The old layout's save folders, saves\<hex> folders that have a name, and
 * story slots copied into another slot's folder. */
static void tidy(void)
{
    HOST_CHAR pattern[MAX_PATH], dir[MAX_PATH], base[MAX_PATH];
    WCHAR name[64];
    HOST_FIND_DATA fd;
    HANDLE h;
    char hex[13];
    int pass;

    /* First, so an old-layout copy of that slot goes to backups\. */
    slots_follow_folders();
    for (pass = 0; pass < 2; pass++) {
        host_snprintf(pattern, MAX_PATH, HOST_T("%s\\*"), pass ? s_saves : s_old);
        h = host_find_first(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                || !is_hex12_w(fd.cFileName))
                continue;
            host_snprintf(dir, MAX_PATH, HOST_T("%s\\%s"), pass ? s_saves : s_old,
                       fd.cFileName);
            if (!meta_name(dir, name, 64)) {
                if (pass)
                    continue;           /* no name: keeps its hex name */
                host_strcpy(base, MAX_PATH, fd.cFileName);
                host_to_narrow(CP_ACP, 0, fd.cFileName, -1, hex, 13,
                                    NULL, NULL);
                _strupr_s(hex, 13);
            } else {
                folder_for(name, base, MAX_PATH);
                hash_name(name, hex);
            }
            if (pass) {
                HOST_CHAR folder[MAX_PATH], to[MAX_PATH];
                free_folder(base, folder, MAX_PATH);
                host_snprintf(to, MAX_PATH, HOST_T("%s\\%s"), s_saves, folder);
                fprintf(stderr, "[SAVES] saves\\%" HOST_PRIs " -> saves\\%" HOST_PRIs "\n",
                        fd.cFileName, folder);
                if (!host_move_file(dir, to, 0))
                    fprintf(stderr, "[SAVES] could not rename %" HOST_PRIs " (error %lu)\n",
                            dir, (unsigned long)GetLastError());
            } else {
                move_in(dir, hex, base);
            }
        } while (host_find_next(h, &fd));
        FindClose(h);
    }
}

void save_names_init(const char *save_dir)
{
    HANDLE h;
    HOST_CHAR userdata[MAX_PATH];

    /* The same conversion xbox_path_init uses, so the paths match. */
    host_from_narrow(CP_UTF8, 0, save_dir, -1, s_save_root, MAX_PATH);
    host_snprintf(s_saves, MAX_PATH, HOST_T("%s\\saves"), s_save_root);
    host_snprintf(userdata, MAX_PATH, HOST_T("%s\\UserData"), s_save_root);
    host_snprintf(s_old, MAX_PATH, HOST_T("%s\\4d530051"), userdata);
    host_create_dir(s_saves, NULL);
    host_create_dir(userdata, NULL);
    host_create_dir(s_old, NULL);      /* U:\'s own files stay there */
    InitializeCriticalSection(&s_lock);

    h = host_create_file(s_saves, 0, FILE_SHARE_READ | FILE_SHARE_WRITE
                    | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "[SAVES] no saves folder (%" HOST_PRIs "): old layout kept\n",
                s_saves);
        return;
    }
    {
        HOST_CHAR final[MAX_PATH];
        DWORD k = host_final_path(h, final, MAX_PATH,
                                            FILE_NAME_NORMALIZED);
        CloseHandle(h);
        if (!k || k >= MAX_PATH) {
            fprintf(stderr, "[SAVES] saves folder unreadable: old layout kept\n");
            return;
        }
        host_strcpy(s_saves_final, MAX_PATH,
                 host_strncmp(final, HOST_T("\\\\?\\"), 4) ? final : final + 4);
    }

    tidy();
    scan();
    save_backups_init(s_save_root, s_saves);
    s_on = 1;
    s_prev = g_xbox_path_redirect;
    g_xbox_path_redirect = redirect;
    g_xbox_dir_entry_redirect = dir_entry;
    fprintf(stderr, "[SAVES] %d save folder(s) in %" HOST_PRIs "\n", s_count, s_saves);
}
