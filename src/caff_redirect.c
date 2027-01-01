/*
 * Carved assets for the game (to-do 43): the game's open of a disc file under
 * dvddata\aid\ goes to <save dir>\assets\aid\<the same path> when the cache
 * holds that file. The game itself then loads it through its own doors
 * (docs/research/r3-asset-loading.md): a loose resource at its normal path,
 * a character package at spawn, a level package list entry.
 *
 * The cache adds files and never replaces one the disc has: a cached file
 * whose path also exists on the disc is left alone (a [CAFF] line says so).
 * Developer switch RECOMP_ASSETS_REPLACE=1 lets those replace the disc's too,
 * for tests such as serving an unpacked level from the cache.
 *
 * Only files the stamp vouches for (listed, at its size) are served; see
 * vouch() below for the test exceptions.
 *
 * The cache's file list is read once here (nothing is carved while the game
 * runs), so an open costs a lookup in memory and no disc access. The first
 * 20 redirected opens are logged; RECOMP_CAFF_LOG=1 logs every one. Chained in
 * front of the save-name and decensor redirects (src/save_names.c,
 * src/decensor.c) through g_xbox_path_redirect; every other path goes on to
 * them unchanged.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "caff_cache.h"
#include "caff_slim.h"
#include "custom_maps.h"
#include "host_path.h"

extern int (*g_xbox_path_redirect)(const char *xbox_path, HOST_CHAR *host_path, DWORD buf_size);
static int (*s_prev)(const char *, HOST_CHAR *, DWORD);

typedef struct {
    char  *rel;         /* below aid\, as found in the cache */
    HOST_CHAR *host;        /* <save dir>\assets\aid\<rel> */
    int    on_disc;     /* the disc has this path too */
    unsigned long long size;
} Asset;

static Asset *s_assets;
static int    s_count, s_cap, s_replace, s_log_all;
static LONG   s_logged;

static int cmp_asset(const void *a, const void *b)
{
    return _stricmp(((const Asset *)a)->rel, ((const Asset *)b)->rel);
}

static void add(const HOST_CHAR *root, const HOST_CHAR *rel, unsigned long long size)
{
    char u[MAX_PATH * 3];
    HOST_CHAR host[MAX_PATH * 2];
    size_t hl;

    if (!host_to_narrow(CP_UTF8, 0, rel, -1, u, sizeof u, NULL, NULL))
        return;
    if (s_count == s_cap) {
        int cap = s_cap ? s_cap * 2 : 64;
        Asset *na = realloc(s_assets, (size_t)cap * sizeof *na);
        if (!na)
            return;
        s_assets = na;
        s_cap = cap;
    }
    host_snprintf(host, MAX_PATH * 2, HOST_T("%s\\%s"), root, rel);
    hl = host_strlen(host) + 1;
    s_assets[s_count].rel = _strdup(u);
    s_assets[s_count].host = malloc(hl * sizeof(HOST_CHAR));
    if (!s_assets[s_count].rel || !s_assets[s_count].host) {
        free(s_assets[s_count].rel);
        free(s_assets[s_count].host);
        return;
    }
    memcpy(s_assets[s_count].host, host, hl * sizeof(HOST_CHAR));
    s_assets[s_count].on_disc = 0;
    s_assets[s_count].size = size;
    s_count++;
}

/* Every file below root\rel, rel growing as it goes down. A half-written
 * "<name>.tmp" (a carve stopped midway) is not an asset. */
static void scan(const HOST_CHAR *root, const HOST_CHAR *rel, int depth)
{
    HOST_CHAR pat[MAX_PATH * 2], sub[MAX_PATH * 2];
    HOST_FIND_DATA fd;
    HANDLE h;

    if (depth > 16)
        return;
    host_snprintf(pat, MAX_PATH * 2, rel[0] ? HOST_T("%s\\%s\\*") : HOST_T("%s\\*"), root, rel);
    if ((h = host_find_first(pat, &fd)) == INVALID_HANDLE_VALUE)
        return;
    do {
        size_t n = host_strlen(fd.cFileName);

        if (!host_strcmp(fd.cFileName, HOST_T(".")) || !host_strcmp(fd.cFileName, HOST_T("..")))
            continue;
        host_snprintf(sub, MAX_PATH * 2, rel[0] ? HOST_T("%s\\%s") : HOST_T("%s%s"), rel, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            scan(root, sub, depth + 1);
        else if (!(n > 4 && !host_stricmp(fd.cFileName + n - 4, HOST_T(".tmp"))))
            add(root, sub, ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow);
    } while (host_find_next(h, &fd));
    FindClose(h);
}

/* "D:\dvddata\aid\x", "\Device\CdRom0\dvddata\aid\x", "\??\D:\dvddata\aid\x"
 * -> "x"; anything else -> NULL. */
static const char *aid_rel(const char *p)
{
    if (!_strnicmp(p, "\\Device\\CdRom0\\", 15))
        p += 15;
    else if (!_strnicmp(p, "D:\\", 3))
        p += 3;
    else if (!_strnicmp(p, "\\??\\D:\\", 7))
        p += 7;
    else
        return NULL;
    return _strnicmp(p, "dvddata\\aid\\", 12) ? NULL : p + 12;
}

/* Where a file the cache serves is on the disk (rel below aid\): 1 = host filled in. */
static int assets_path(const char *rel, HOST_CHAR *host, DWORD n)
{
    Asset key, *a;

    if (!s_count)
        return 0;
    key.rel = (char *)rel;
    a = bsearch(&key, s_assets, (size_t)s_count, sizeof *s_assets, cmp_asset);
    if (!a || (a->on_disc && !s_replace) || host_strlen(a->host) >= n)
        return 0;
    host_strcpy(host, n, a->host);
    return 1;
}

/* A custom multiplayer map (to-do 444): while its match loads, its world's and its rules' level packages are the slimmed
 * copies (caff_slim.c); any other load gets the disc's whole package. */
static int slim_redirect(const char *rel, HOST_CHAR *host, DWORD n)
{
    static const char dir[] = "zpackage\\Level\\";
    char level[64], slim[128];
    const char *e;

    if (_strnicmp(rel, dir, sizeof dir - 1))
        return 0;
    rel += sizeof dir - 1;
    e = strchr(rel, '\\');
    if (!e || (size_t)(e - rel) >= sizeof level || _stricmp(e, "\\default.rbm"))
        return 0;
    memcpy(level, rel, (size_t)(e - rel));
    level[e - rel] = 0;
    const int as = cmap_match_package(level);    /* 1 the world, 2 the rules, 3 and 4 the world under One Flag's, Tower Hold's */
    if (!as)
        return 0;
    if (as >= 3)
        snprintf(slim, sizeof slim, CAFF_WORLD_PATH, caff_slim_as[as - 3][0], level);
    else
        snprintf(slim, sizeof slim, as == 2 && _stricmp(level, "MPFortress") ? CAFF_RULES_PATH : CAFF_SLIM_PATH, level);
    if (!assets_path(slim, host, n))
        return 0;
    fprintf(stderr, "[CMAP] Level\\%s: the slimmed copy%s\n", level, as == 2 ? " (the rules)" : "");
    return 1;
}

/* The custom maps' own pictures (map_picture.c) and skies (map_look.c): found while the game runs too (the map list looks for new files each time it
 * opens), so they are a list of their own that only grows, each entry whole before it counts. */
#define EXTRA_MAX 8192
static struct { char rel[96]; HOST_CHAR host[MAX_PATH * 2]; } s_extra[EXTRA_MAX];
static uint32_t s_extra_of[EXTRA_MAX];          /* 0: from now on; else the map it came for (caff_redirect_kit) */
static uint32_t s_kit_now, s_kit_last;          /* the map that is on, 0 none; the last number given */
static uint32_t s_kit_was;                      /* the one before it, while its level still runs (the next is asked for some frames before): 0 none */
static uint32_t s_extra_key[EXTRA_MAX];         /* a number made of its name: the search runs at every file the game opens */
static volatile LONG s_nextra;

static uint32_t extra_key(const char *rel)
{
    uint32_t h = 0x811C9DC5u;
    for (; *rel; rel++)
        h = (h ^ (uint32_t)(*rel >= 'A' && *rel <= 'Z' ? *rel + 32 : (unsigned char)*rel)) * 0x01000193u;
    return h;
}
static char s_game8[MAX_PATH * 3], s_save8[MAX_PATH * 3];

static const HOST_CHAR *extra_of(const char *rel, uint32_t kit)
{
    LONG i, n = s_nextra;
    const uint32_t k = n ? extra_key(rel) : 0;
    for (i = 0; i < n; i++)
        if (s_extra_key[i] == k && (!s_extra_of[i] || s_extra_of[i] == kit) && !_stricmp(s_extra[i].rel, rel))
            return s_extra[i].host;
    return NULL;
}
static const HOST_CHAR *extra_find(const char *rel)
{
    const HOST_CHAR *h = extra_of(rel, s_kit_now);
    return h || !s_kit_was ? h : extra_of(rel, s_kit_was);
}

static int redirect(const char *xbox_path, HOST_CHAR *host, DWORD n);

/* The game's and the save folder (UTF-8), NULL before caff_redirect_init. */
const char *caff_redirect_dirs(const char **save_dir)
{
    *save_dir = s_save8[0] ? s_save8 : NULL;
    return s_game8[0] ? s_game8 : NULL;
}

/* aid\<rel> comes from that file from now on; 1 = fine. On the game's thread. */
static int extra_add(const char *rel, const char *host, uint32_t of)
{
    static LONG next;
    LONG n = s_nextra, i;
    if (strlen(rel) >= sizeof s_extra[0].rel)
        return 0;
    for (i = 0; n >= EXTRA_MAX && i < EXTRA_MAX; i++, next = (next + 1) % EXTRA_MAX)      /* full, after many maps in one run: the place of a file of a map that is over */
        if (s_extra_of[next] && s_extra_of[next] != s_kit_now && s_extra_of[next] != s_kit_was)
            n = next;
    if (n >= EXTRA_MAX)
        return 0;
    if (n < s_nextra)
        s_extra_of[n] = 0xFFFFFFFFu;    /* nobody's while it is written */
    if (!host_from_narrow(CP_UTF8, 0, host, -1, s_extra[n].host, MAX_PATH * 2))
        return 0;
    strcpy(s_extra[n].rel, rel);
    s_extra_key[n] = extra_key(rel);
    s_extra_of[n] = of;
    if (n == s_nextra)
        InterlockedIncrement(&s_nextra);
    return 1;
}

int caff_redirect_extra(const char *rel, const char *host)
{
    return extra_find(rel) != NULL || extra_add(rel, host, 0);
}

/* The same for as long as one map is played (story_kits.c: what its characters of other levels need). Afterwards, or in a match, the game must find missing
 * what always was: it goes by that. The first that brings a name has it. */
int caff_redirect_kit(const char *rel, const char *host)
{
    const LONG n = s_nextra;
    const uint32_t k = extra_key(rel);
    HOST_CHAR w[MAX_PATH * 2];
    LONG i;
    if (!s_kit_now)
        return 0;
    if (extra_of(rel, s_kit_now))
        return 1;
    if (host_from_narrow(CP_UTF8, 0, host, -1, w, MAX_PATH * 2))
        for (i = 0; i < n; i++)         /* known from a map before */
            if (s_extra_of[i] && s_extra_key[i] == k && !_stricmp(s_extra[i].rel, rel) && host_strlen(s_extra[i].host) == host_strlen(w)
                && !memcmp(s_extra[i].host, w, host_strlen(w) * sizeof *w)) {
                s_extra_of[i] = s_kit_now;
                return 1;
            }
    return extra_add(rel, host, s_kit_now);
}

/* 1: a map begins, with nothing brought yet (what the level that still runs has of the last one stays until 2: that level is gone); 0: it is over. */
void caff_redirect_kits(int on)
{
    s_kit_was = on == 1 ? s_kit_now : 0;
    if (on != 2)
        s_kit_now = on ? ++s_kit_last : 0;
}

static int redirect(const char *xbox_path, HOST_CHAR *host, DWORD n)
{
    const char *rel = aid_rel(xbox_path);
    const HOST_CHAR *ex = rel && s_nextra ? extra_find(rel) : NULL;

    if (ex && host_strlen(ex) < n) {
        host_strcpy(host, n, ex);
        return 1;
    }
    if (rel && s_count && slim_redirect(rel, host, n))
        return 1;
    if (rel && s_count) {
        Asset key, *a;

        key.rel = (char *)rel;
        a = bsearch(&key, s_assets, (size_t)s_count, sizeof *s_assets, cmp_asset);
        if (a && (!a->on_disc || s_replace) && host_strlen(a->host) < n) {
            host_strcpy(host, n, a->host);
            if (InterlockedIncrement(&s_logged) <= 20 || s_log_all)
                fprintf(stderr, "[CAFF] %s -> assets\\aid\\%s\n", xbox_path, a->rel);
            return 1;
        }
    }
    return s_prev ? s_prev(xbox_path, host, n) : 0;
}

/* Is aid\<rel> served from the cache? (for the guards, to-do 43 step 7) */
int caff_assets_has(const char *rel)
{
    Asset key, *a;

    if (s_nextra && extra_find(rel))
        return 1;
    if (!s_count)
        return 0;
    key.rel = (char *)rel;
    a = bsearch(&key, s_assets, (size_t)s_count, sizeof *s_assets, cmp_asset);
    return a && (!a->on_disc || s_replace);
}

/* The size of a file the cache serves (rel below aid\), 0 when it serves none:
 * for a guard's room check (src/outfit.c, to-do 59). */
unsigned long long caff_assets_size(const char *rel)
{
    Asset key, *a;

    if (!s_count)
        return 0;
    key.rel = (char *)rel;
    a = bsearch(&key, s_assets, (size_t)s_count, sizeof *s_assets, cmp_asset);
    return a && (!a->on_disc || s_replace) ? a->size : 0;
}

static int flag_on(const char *name)
{
    const char *v = getenv(name);
    return v && v[0] && strcmp(v, "0");
}

static void drop(Asset *a)
{
    free(a->rel);
    free(a->host);
}

/* Only what the stamp vouches for is served (to-do 43, step 7): listed there,
 * at the stamp's size. A file it doesn't list (a stray, a test's leftover) or
 * of another size (damaged) could make the game halt on a model it can't
 * read; without a stamp (never carved, or a carve stopped midway) nothing is
 * served. A linked assets\aid (tests: run.ps1 -AssetsLink) and
 * RECOMP_ASSETS_ANY=1 (tests: files put in by hand, run.ps1 -Copy) are served
 * as they are. */
static void vouch(const char *save_dir, int linked)
{
    CaffCacheFile *f;
    int nf, i, j, kept = 0, said = 0;

    if (linked || flag_on("RECOMP_ASSETS_ANY")) {
        fprintf(stderr, "[CAFF] assets: %s, so every file there is served without the stamp's check\n",
                linked ? "assets\\aid is a link (a test)" : "RECOMP_ASSETS_ANY=1");
        return;
    }
    if ((nf = caff_cache_files(save_dir, &f)) < 0) {
        fprintf(stderr, "[CAFF] assets: no stamp.json (never carved, or a carve stopped midway): "
                "none of the %d file(s) in assets\\aid served\n", s_count);
        for (i = 0; i < s_count; i++)
            drop(&s_assets[i]);
        s_count = 0;
        return;
    }
    for (i = 0; i < s_count; i++) {
        const CaffCacheFile *m = NULL;

        for (j = 0; j < nf && !m; j++)
            if (!_stricmp(f[j].path, s_assets[i].rel))
                m = &f[j];
        if (m && m->size == s_assets[i].size) {
            s_assets[kept++] = s_assets[i];
            continue;
        }
        if (said++ < 20) {
            if (m)
                fprintf(stderr, "[CAFF] assets\\aid\\%s not served: %llu bytes, the stamp says %llu "
                        "(damaged; the launcher carves it again)\n", s_assets[i].rel,
                        s_assets[i].size, m->size);
            else
                fprintf(stderr, "[CAFF] assets\\aid\\%s not served: the stamp doesn't list it\n",
                        s_assets[i].rel);
        }
        drop(&s_assets[i]);
    }
    s_count = kept;
    free(f);
}

/* Call after the other redirects are in place, before the game runs. */
void caff_redirect_init(const char *game_dir, const char *save_dir)
{
    HOST_CHAR root[MAX_PATH], game[MAX_PATH], disc[MAX_PATH * 2];
    DWORD at;
    int i, replaced = 0;

    s_replace = flag_on("RECOMP_ASSETS_REPLACE");
    s_log_all = flag_on("RECOMP_CAFF_LOG");
    snprintf(s_game8, sizeof s_game8, "%s", game_dir);
    snprintf(s_save8, sizeof s_save8, "%s", save_dir);
    s_prev = g_xbox_path_redirect;      /* in place with nothing carved too: the maps' pictures come later */
    g_xbox_path_redirect = redirect;
    if (!host_from_narrow(CP_UTF8, 0, save_dir, -1, game, MAX_PATH))
        return;
    host_snprintf(root, MAX_PATH, HOST_T("%s\\assets\\aid"), game);
    if (!host_from_narrow(CP_UTF8, 0, game_dir, -1, game, MAX_PATH))
        return;
    scan(root, HOST_T(""), 0);
    if (!s_count)
        return;
    at = host_attributes(root);
    vouch(save_dir, at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_REPARSE_POINT));
    if (!s_count)
        return;
    qsort(s_assets, (size_t)s_count, sizeof *s_assets, cmp_asset);
    for (i = 0; i < s_count; i++) {
        HOST_CHAR rel[MAX_PATH * 2];

        host_from_narrow(CP_UTF8, 0, s_assets[i].rel, -1, rel, MAX_PATH * 2);
        host_snprintf(disc, MAX_PATH * 2, HOST_T("%s\\dvddata\\aid\\%s"), game, rel);
        if (host_attributes(disc) != INVALID_FILE_ATTRIBUTES) {
            s_assets[i].on_disc = 1;
            replaced++;
        }
    }
    fprintf(stderr, "[CAFF] assets: %d files in %" HOST_PRIs, s_count, root);
    if (replaced)
        fprintf(stderr, "; %d of them the disc has too: %s", replaced,
                s_replace ? "served from the cache (RECOMP_ASSETS_REPLACE)"
                          : "the disc's are kept");
    fprintf(stderr, "\n");
}
