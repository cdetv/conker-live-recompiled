/*
 * The multiplayer profiles' controller settings (to-do 356; mp_profiles.h).
 *
 * A profile is a save of its own, <save dir>\saves\<name>\profile.bin (1 KB,
 * SaveMeta.xbx beside it with "Name=<name>"), signed as conker.bin is
 * (edit_save.c): +0 the total size 0x400, +4 the data size 0x28C, +0xC the
 * header's HMAC-SHA1, from +0x20 the profile's record (the game's copy at
 * [0x00862CD0] +0x11B4 once the multiplayer menus load it: the game's save
 * 0x003520E0 copies 0x28C bytes from there): +0x20 the controller scheme (0
 * Emily, 1 Victoria, 2 Samantha, 3 Elspeth, the order of the game's text),
 * +0x21 "normal look" (0 = Invert Y Look ticked), +0x22 vibration; the whole
 * file's HMAC in its last 20 bytes (docs/game-style-menus.md 11.2; checked on
 * the test profiles with scripts/test/menus/profile_sig.py).
 *
 * The game reads a profile only in the multiplayer menus (a profile picked,
 * 0x00237A80), so on the main menu and the story pause, where the Advanced
 * menu is, the file is the only copy: written here whole (a new file, then
 * renamed over the old) and signed as the game signs it, it reads as the
 * game's own.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "edit_save.h"
#include "mp_profiles.h"
#include "settings.h"

#define PROF_SIZE   0x400u
#define PROF_DATA   0x28Cu
#define PROF_SCHEME 0x20u
#define PROF_LOOK   0x21u          /* 0 = Invert Y Look ticked */
#define PROF_VIB    0x22u

/* ---- files ----------------------------------------------------------------- */

#ifdef _WIN32
#define SEP "\\"
static int widen(const char *s, WCHAR *w, int n)
{
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) > 0;
}

static FILE *open_file(const char *path, const WCHAR *mode)
{
    WCHAR w[600];
    return widen(path, w, 600) ? _wfopen(w, mode) : NULL;
}

static int replace_file(const char *from, const char *to)
{
    WCHAR a[600], b[600];
    return widen(from, a, 600) && widen(to, b, 600)
        && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static void remove_file(const char *path)
{
    WCHAR w[600];
    if (widen(path, w, 600))
        DeleteFileW(w);
}

static void list_dirs(const char *path, void (*fn)(const char *name, void *ctx), void *ctx)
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
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !wcscmp(fd.cFileName, L".")
            || !wcscmp(fd.cFileName, L".."))
            continue;
        if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, (int)sizeof name, NULL,
                                NULL) > 0)
            fn(name, ctx);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
#define RB L"rb"
#define WB L"wb"
#else
#define SEP "/"
static FILE *open_file(const char *path, const char *mode)
{
    return fopen(path, mode);
}

static int replace_file(const char *from, const char *to)
{
    return rename(from, to) == 0;
}

static void remove_file(const char *path)
{
    unlink(path);
}

static void list_dirs(const char *path, void (*fn)(const char *name, void *ctx), void *ctx)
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
        if (stat(full, &st) || !S_ISDIR(st.st_mode))
            continue;
        fn(e->d_name, ctx);
    }
    closedir(d);
}
#define RB "rb"
#define WB "wb"
#endif

/* "Name=..." from a SaveMeta.xbx (UTF-16LE) as UTF-8 (as save_list.c's); 0 = none. */
static int meta_name(const char *folder_path, char *out, size_t n)
{
    char path[700];
    unsigned char buf[512];
    size_t got, k, i, start = 0, end, o = 0;
    uint16_t u[256];
    FILE *f;

    snprintf(path, sizeof path, "%s" SEP "SaveMeta.xbx", folder_path);
    f = open_file(path, RB);
    if (!f)
        return 0;
    got = fread(buf, 1, sizeof buf, f);
    fclose(f);
    k = got / 2;
    for (i = 0; i < k; i++)
        u[i] = (uint16_t)(buf[2 * i] | buf[2 * i + 1] << 8);
    for (i = 0; i + 5 <= k; i++)
        if (u[i] == 'N' && u[i + 1] == 'a' && u[i + 2] == 'm' && u[i + 3] == 'e' && u[i + 4] == '=') {
            start = i + 5;
            break;
        }
    if (!start)
        return 0;
    for (end = start; end < k && u[end] != '\r' && u[end] != '\n' && u[end]; end++)
        ;
    for (i = start; i < end; i++) {
        uint32_t c = u[i];
        if (o + 4 >= n)
            break;
        if (c < 0x80) {
            out[o++] = (char)c;
        } else if (c < 0x800) {
            out[o++] = (char)(0xC0 | c >> 6);
            out[o++] = (char)(0x80 | (c & 0x3F));
        } else {
            out[o++] = (char)(0xE0 | c >> 12);
            out[o++] = (char)(0x80 | (c >> 6 & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    out[o] = '\0';
    return o > 0;
}

/* The profile's file, read whole and checked: 1 = this game's. */
static int read_profile(const char *path, uint8_t d[PROF_SIZE])
{
    FILE *f = open_file(path, RB);
    size_t got;

    if (!f)
        return 0;
    got = fread(d, 1, PROF_SIZE + 1, f);
    fclose(f);
    return got == PROF_SIZE && d[0] == 0x00 && d[1] == 0x04 && d[2] == 0 && d[3] == 0
        && (d[4] | d[5] << 8 | d[6] << 16 | (uint32_t)d[7] << 24) == PROF_DATA
        && edit_save_signed_ok(d, PROF_SIZE);
}

/* ---- the list ---------------------------------------------------------------- */

typedef struct {
    MpProfile *out;
    int max, n;
    char saves[600];
} ListCtx;

static void one_folder(const char *name, void *vctx)
{
    ListCtx *c = (ListCtx *)vctx;
    char folder[700], path[760];
    uint8_t d[PROF_SIZE + 1];
    MpProfile *p;

    if (c->n >= c->max || strlen(name) >= sizeof c->out[0].folder)
        return;
    snprintf(folder, sizeof folder, "%s" SEP "%s", c->saves, name);
    snprintf(path, sizeof path, "%s" SEP "profile.bin", folder);
    if (!read_profile(path, d))
        return;
    p = &c->out[c->n++];
    memset(p, 0, sizeof *p);
    snprintf(p->folder, sizeof p->folder, "%s", name);
    if (!meta_name(folder, p->name, sizeof p->name))
        snprintf(p->name, sizeof p->name, "%s", name);
    p->scheme = d[PROF_SCHEME] < 4 ? d[PROF_SCHEME] : 0;
    p->invert = d[PROF_LOOK] == 0;
    p->vibration = d[PROF_VIB] != 0;
    mp_profiles_aim_read(name, &p->aim_keys, &p->aim_pad);
}

static int by_name(const void *a, const void *b)
{
#ifdef _WIN32
    return _stricmp(((const MpProfile *)a)->name, ((const MpProfile *)b)->name);
#else
    return strcasecmp(((const MpProfile *)a)->name, ((const MpProfile *)b)->name);
#endif
}

int mp_profiles_list(MpProfile *out, int max)
{
    ListCtx c;

    memset(&c, 0, sizeof c);
    c.out = out;
    c.max = max;
    snprintf(c.saves, sizeof c.saves, "%s" SEP "saves", settings_save_dir());
    list_dirs(c.saves, one_folder, &c);
    qsort(out, (size_t)c.n, sizeof *out, by_name);
    return c.n;
}

/* ---- a change ------------------------------------------------------------------ */

#define FAIL(...) do { snprintf(err, (size_t)errn, __VA_ARGS__); return -1; } while (0)

int mp_profiles_write(const MpProfile *p, char *err, int errn)
{
    char path[760], tmp[780];
    uint8_t d[PROF_SIZE + 1];
    FILE *f;
    size_t put;

    if (!p || !p->folder[0] || strchr(p->folder, '/') || strchr(p->folder, '\\')
        || p->scheme < 0 || p->scheme > 3)
        FAIL("No such profile");
    snprintf(path, sizeof path, "%s" SEP "saves" SEP "%s" SEP "profile.bin", settings_save_dir(),
             p->folder);
    if (!read_profile(path, d))
        FAIL("%s's profile isn't one this game wrote", p->name);
    d[PROF_SCHEME] = (uint8_t)p->scheme;
    d[PROF_LOOK] = p->invert ? 0 : 1;
    d[PROF_VIB] = p->vibration ? 1 : 0;
    if (!edit_save_sign(d, PROF_SIZE))
        FAIL("Couldn't sign %s's profile", p->name);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    f = open_file(tmp, WB);
    if (!f)
        FAIL("Couldn't write %s's profile", p->name);
    put = fwrite(d, 1, PROF_SIZE, f);
    if (fclose(f) != 0 || put != PROF_SIZE) {
        remove_file(tmp);
        FAIL("Couldn't write %s's profile", p->name);
    }
    if (!replace_file(tmp, path)) {
        remove_file(tmp);
        FAIL("Couldn't replace %s's profile", p->name);
    }
    fprintf(stderr, "[CONTROLS] profile %s: scheme %d, Invert Y Look %s, Vibration %s\n",
            p->name, p->scheme, p->invert ? "on" : "off", p->vibration ? "on" : "off");
    return 0;
}

/* ---- the aim assist's two values (to-do 378) ---------------------------------------------------- */

#define AIM_FILE "aim_assist.ini"

static int folder_ok(const char *folder)
{
    return folder && folder[0] && !strchr(folder, '/') && !strchr(folder, '\\') && strcmp(folder, ".")
        && strcmp(folder, "..");
}

/* All three values: keyboard and mouse, controller, and X Configure's Allow Aim Assist when this profile hosts
 * (allow_when_hosting=, default off). */
static int aim_read_all(const char *folder, int *keys, int *pad, int *host)
{
    char path[760], line[96];
    FILE *f;
    int found = 0;

    *keys = MP_AIM_KEYS_DEFAULT;
    *pad = MP_AIM_PAD_DEFAULT;
    *host = MP_AIM_HOST_DEFAULT;
    if (!folder_ok(folder))
        return 0;
    snprintf(path, sizeof path, "%s" SEP "saves" SEP "%s" SEP AIM_FILE, settings_save_dir(), folder);
    f = open_file(path, RB);
    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "keyboard_mouse=", 15)) {
            *keys = line[15] == '1';
            found = 1;
        } else if (!strncmp(line, "controller=", 11)) {
            *pad = line[11] == '1';
            found = 1;
        } else if (!strncmp(line, "allow_when_hosting=", 19)) {
            *host = line[19] == '1';
            found = 1;
        }
    }
    fclose(f);
    return found;
}

static int aim_write_all(const char *folder, int keys, int pad, int host, char *err, int errn)
{
    char path[760], tmp[780];
    FILE *f;
    int bad;

    if (!folder_ok(folder))
        FAIL("No such profile");
    snprintf(path, sizeof path, "%s" SEP "saves" SEP "%s" SEP AIM_FILE, settings_save_dir(), folder);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    f = open_file(tmp, WB);
    if (!f)
        FAIL("Couldn't write %s's aim assist", folder);
    bad = fprintf(f, "# Conker: Live & Recompiled, the multiplayer aim assist for this profile (1 on, 0 off)\n"
                     "keyboard_mouse=%d\ncontroller=%d\nallow_when_hosting=%d\n", keys ? 1 : 0, pad ? 1 : 0,
                  host ? 1 : 0) < 0;
    if (fclose(f) != 0 || bad) {
        remove_file(tmp);
        FAIL("Couldn't write %s's aim assist", folder);
    }
    if (!replace_file(tmp, path)) {
        remove_file(tmp);
        FAIL("Couldn't replace %s's aim assist", folder);
    }
    fprintf(stderr, "[CONTROLS] profile folder %s: aim assist keyboard and mouse %s, controller %s, allowed when "
            "hosting %s\n", folder, keys ? "on" : "off", pad ? "on" : "off", host ? "yes" : "no");
    return 0;
}

int mp_profiles_aim_read(const char *folder, int *keys, int *pad)
{
    int host;
    return aim_read_all(folder, keys, pad, &host);
}

int mp_profiles_aim_write(const char *folder, int keys, int pad, char *err, int errn)
{
    int k, p, host;
    aim_read_all(folder, &k, &p, &host);
    return aim_write_all(folder, keys, pad, host, err, errn);
}

int mp_profiles_aim_host_read(const char *folder)
{
    int k, p, host;
    aim_read_all(folder, &k, &p, &host);
    return host;
}

int mp_profiles_aim_host_write(const char *folder, int on, char *err, int errn)
{
    int k, p, host;
    aim_read_all(folder, &k, &p, &host);
    return aim_write_all(folder, k, p, on, err, errn);
}

/* ---- online kills toward the Multiplayer unlocks (to-do 407) -------------------------------------------------- */

#define EARNED_FILE "mp_earned.ini"

long mp_profiles_kills_read(const char *folder)
{
    char path[760], line[96];
    FILE *f;
    long v = 0;

    if (!folder_ok(folder))
        return 0;
    snprintf(path, sizeof path, "%s" SEP "saves" SEP "%s" SEP EARNED_FILE, settings_save_dir(), folder);
    f = open_file(path, RB);
    if (!f)
        return 0;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "online_kills=", 13))
            v = strtol(line + 13, NULL, 10);
    fclose(f);
    return v < 0 ? 0 : v;
}

int mp_profiles_kills_write(const char *folder, long kills, char *err, int errn)
{
    char path[760], tmp[780];
    FILE *f;
    int bad;

    if (!folder_ok(folder))
        FAIL("No such profile");
    snprintf(path, sizeof path, "%s" SEP "saves" SEP "%s" SEP EARNED_FILE, settings_save_dir(), folder);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    f = open_file(tmp, WB);
    if (!f)
        FAIL("Couldn't write %s's online kills", folder);
    bad = fprintf(f, "# Conker: Live & Recompiled, this profile's kills of other players in System Link / online games\n"
                     "# (Flame Fire at %d, Purple Streak at %d)\nonline_kills=%ld\n", MP_KILLS_FLAME, MP_KILLS_PURPLE,
                  kills) < 0;
    if (fclose(f) != 0 || bad) {
        remove_file(tmp);
        FAIL("Couldn't write %s's online kills", folder);
    }
    if (!replace_file(tmp, path)) {
        remove_file(tmp);
        FAIL("Couldn't replace %s's online kills", folder);
    }
    return 0;
}

/* ---- X Configure's Allow MP Unlocks when this profile hosts (to-do 404) -------------------------------------- */

#define HOST_FILE "host_rules.ini"

int mp_profiles_unlocks_host_read(const char *folder)
{
    char path[760], line[96];
    FILE *f;
    int v = MP_UNLOCKS_HOST_DEFAULT;

    if (!folder_ok(folder))
        return v;
    snprintf(path, sizeof path, "%s" SEP "saves" SEP "%s" SEP HOST_FILE, settings_save_dir(), folder);
    f = open_file(path, RB);
    if (!f)
        return v;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "allow_mp_unlocks=", 17))
            v = line[17] == '1';
    fclose(f);
    return v;
}

int mp_profiles_unlocks_host_write(const char *folder, int on, char *err, int errn)
{
    char path[760], tmp[780];
    FILE *f;
    int bad;

    if (!folder_ok(folder))
        FAIL("No such profile");
    snprintf(path, sizeof path, "%s" SEP "saves" SEP "%s" SEP HOST_FILE, settings_save_dir(), folder);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    f = open_file(tmp, WB);
    if (!f)
        FAIL("Couldn't write %s's host settings", folder);
    bad = fprintf(f, "# Conker: Live & Recompiled, this profile's choices when it hosts a System Link / online game\n"
                     "allow_mp_unlocks=%d\n", on ? 1 : 0) < 0;
    if (fclose(f) != 0 || bad) {
        remove_file(tmp);
        FAIL("Couldn't write %s's host settings", folder);
    }
    if (!replace_file(tmp, path)) {
        remove_file(tmp);
        FAIL("Couldn't replace %s's host settings", folder);
    }
    fprintf(stderr, "[CONTROLS] profile folder %s: Allow MP Unlocks when hosting %s\n", folder, on ? "yes" : "no");
    return 0;
}

typedef struct {
    const char *want;
    char *out;
    int n, found;
    char saves[600];
} FindCtx;

static void find_one(const char *name, void *vctx)
{
    FindCtx *c = (FindCtx *)vctx;
    char folder[700], path[760], shown[96];
    uint8_t d[PROF_SIZE + 1];

    if (c->found || strlen(name) >= (size_t)c->n)
        return;
    snprintf(folder, sizeof folder, "%s" SEP "%s", c->saves, name);
    snprintf(path, sizeof path, "%s" SEP "profile.bin", folder);
    if (!meta_name(folder, shown, sizeof shown))
        snprintf(shown, sizeof shown, "%s", name);
    if (strcmp(shown, c->want) || !read_profile(path, d))
        return;
    snprintf(c->out, (size_t)c->n, "%s", name);
    c->found = 1;
}

int mp_profiles_folder_of(const char *name, char *folder, int n)
{
    FindCtx c;

    if (!name || !*name || !folder || n < 2)
        return 0;
    memset(&c, 0, sizeof c);
    c.want = name;
    c.out = folder;
    c.n = n;
    snprintf(c.saves, sizeof c.saves, "%s" SEP "saves", settings_save_dir());
    list_dirs(c.saves, find_one, &c);
    return c.found;
}
