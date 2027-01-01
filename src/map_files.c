/*
 * The custom multiplayer maps' files (map_files.h; to-do 444, docs/berri-exe.md 3).
 *
 * A .berrimp is one finished map: a zip with the map's text (a *.mpmap), its routes and an info file. A .berri holds
 * several .berrimp. Both hold only our own words and numbers. maps\mp.berri beside the program is built from the
 * .berrimp files in maps/ (cmake/make_mp_berri.cmake); the Berri Editor exports into addons\maps\multi\.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "caff.h"
#include "host_path.h"
#include "map_files.h"

/* ── Inflate (RFC 1951), plain C ─────────────────────────────────────────────────────────────────────────────────── */

typedef struct { const uint8_t *in; size_t n, at; uint32_t bits; int have; int bad; } Bits;
typedef struct { uint16_t count[16], sym[288]; } Huff;

static int bit_get(Bits *b, int n)
{
    int v;
    while (b->have < n) {
        if (b->at >= b->n) {
            b->bad = 1;
            return 0;
        }
        b->bits |= (uint32_t)b->in[b->at++] << b->have;
        b->have += 8;
    }
    v = (int)(b->bits & ((1u << n) - 1u));
    b->bits >>= n;
    b->have -= n;
    return v;
}

static void huff_make(Huff *h, const uint8_t *len, int n)
{
    uint16_t offs[16];
    int i;
    memset(h, 0, sizeof *h);
    for (i = 0; i < n; i++)
        h->count[len[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (i = 1; i < 15; i++)
        offs[i + 1] = (uint16_t)(offs[i] + h->count[i]);
    for (i = 0; i < n; i++)
        if (len[i])
            h->sym[offs[len[i]]++] = (uint16_t)i;
}

static int huff_get(Bits *b, const Huff *h)
{
    int code = 0, first = 0, index = 0, l;
    for (l = 1; l <= 15; l++) {
        code |= bit_get(b, 1);
        if (b->bad)
            return -1;
        if (code - h->count[l] < first)
            return h->sym[index + (code - first)];
        index += h->count[l];
        first = (first + h->count[l]) << 1;
        code <<= 1;
    }
    b->bad = 1;
    return -1;
}

/* Exactly n_out bytes into out; 0 = fine. */
int zip_inflate(const uint8_t *in, size_t n, uint8_t *out, size_t n_out)
{
    static const uint16_t lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115,
                                        131, 163, 195, 227, 258 };
    static const uint8_t lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537,
                                        2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const uint8_t dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    Bits b;
    size_t o = 0;
    int last;

    memset(&b, 0, sizeof b);
    b.in = in;
    b.n = n;
    do {
        int type;
        last = bit_get(&b, 1);
        type = bit_get(&b, 2);
        if (b.bad)
            return -1;
        if (type == 0) {
            size_t len;
            b.bits = 0;
            b.have = 0;
            if (b.at + 4 > n)
                return -1;
            len = in[b.at] | (size_t)in[b.at + 1] << 8;
            b.at += 4;
            if (b.at + len > n || o + len > n_out)
                return -1;
            memcpy(out + o, in + b.at, len);
            b.at += len;
            o += len;
        } else if (type == 1 || type == 2) {
            Huff lit, dist;
            uint8_t len[320];
            int i;
            if (type == 1) {
                for (i = 0; i < 288; i++)
                    len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                huff_make(&lit, len, 288);
                memset(len, 5, 30);
                huff_make(&dist, len, 30);
            } else {
                const int nl = bit_get(&b, 5) + 257, nd = bit_get(&b, 5) + 1, nc = bit_get(&b, 4) + 4;
                if (b.bad || nl > 286 || nd > 30)
                    return -1;
                memset(len, 0, 19);
                for (i = 0; i < nc; i++)
                    len[order[i]] = (uint8_t)bit_get(&b, 3);
                huff_make(&lit, len, 19);
                for (i = 0; i < nl + nd;) {
                    int s = huff_get(&b, &lit), rep = 1, v = s;
                    if (s < 0)
                        return -1;
                    if (s == 16) {
                        if (!i)
                            return -1;
                        v = len[i - 1];
                        rep = 3 + bit_get(&b, 2);
                    } else if (s > 16) {
                        v = 0;
                        rep = s == 17 ? 3 + bit_get(&b, 3) : 11 + bit_get(&b, 7);
                    }
                    if (i + rep > nl + nd)
                        return -1;
                    while (rep--)
                        len[i++] = (uint8_t)v;
                }
                huff_make(&lit, len, nl);
                huff_make(&dist, len + nl, nd);
            }
            for (;;) {
                int s = huff_get(&b, &lit);
                if (s < 0)
                    return -1;
                if (s < 256) {
                    if (o >= n_out)
                        return -1;
                    out[o++] = (uint8_t)s;
                } else if (s == 256) {
                    break;
                } else {
                    size_t l, d;
                    if (s > 285)
                        return -1;
                    l = lbase[s - 257] + (size_t)bit_get(&b, lext[s - 257]);
                    if ((s = huff_get(&b, &dist)) < 0 || s > 29)
                        return -1;
                    d = dbase[s] + (size_t)bit_get(&b, dext[s]);
                    if (b.bad || d > o || o + l > n_out)
                        return -1;
                    for (; l; l--, o++)
                        out[o] = out[o - d];
                }
            }
        } else {
            return -1;
        }
    } while (!last);
    return o == n_out ? 0 : -1;
}

/* ── Zips ────────────────────────────────────────────────────────────────────────────────────────────────────────── */

#define ZIP_FILE_MAX (64u * 1024u * 1024u)

static uint32_t z16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t z32(const uint8_t *p) { return z16(p) | z16(p + 2) << 16; }

/* The list's entry i, NULL = none: its 46 bytes, the name after them. */
static const uint8_t *zip_entry(const uint8_t *z, size_t n, int i)
{
    size_t e, at;
    int count, k;
    if (n < 22)
        return NULL;
    for (e = n - 22; z32(z + e) != 0x06054B50u; e--)
        if (!e || n - e > 66000)
            return NULL;
    count = (int)z16(z + e + 10);
    at = z32(z + e + 16);
    for (k = 0; k < count; k++) {
        size_t len;
        if (at + 46 > n || z32(z + at) != 0x02014B50u)
            return NULL;
        len = 46 + z16(z + at + 28) + z16(z + at + 30) + z16(z + at + 32);
        if (at + len > n)
            return NULL;
        if (k == i)
            return z + at;
        at += len;
    }
    return NULL;
}

int zip_name(const uint8_t *zip, size_t n, int i, char *out, size_t cap)
{
    const uint8_t *e = zip_entry(zip, n, i);
    size_t l;
    if (!e || !cap)
        return 0;
    l = z16(e + 28);
    if (l >= cap)
        l = cap - 1;
    memcpy(out, e + 46, l);
    out[l] = 0;
    return 1;
}

static int ends(const char *s, const char *end)
{
    const size_t n = strlen(s), m = strlen(end);
    return n >= m && !_stricmp(s + n - m, end);
}

uint8_t *zip_take(const uint8_t *zip, size_t n, const char *name, const char *ending, size_t *n_out)
{
    const uint8_t *e;
    char nm[260];
    int i;
    for (i = 0; (e = zip_entry(zip, n, i)) != NULL; i++) {
        const uint32_t how = z16(e + 10), stored = z32(e + 20), size = z32(e + 24), at = z32(e + 42);
        size_t body;
        uint8_t *out;
        zip_name(zip, n, i, nm, sizeof nm);
        if (name[0] ? _stricmp(nm, name) != 0 : !ends(nm, ending))
            continue;
        if ((uint64_t)at + 30 > n || z32(zip + at) != 0x04034B50u || size > ZIP_FILE_MAX || (how != 0 && how != 8))
            return NULL;
        body = (size_t)at + 30 + z16(zip + at + 26) + z16(zip + at + 28);
        if (body + stored > n || (!how && stored != size) || !(out = (uint8_t *)malloc((size_t)size + 1)))
            return NULL;
        if (!how)
            memcpy(out, zip + body, size);
        else if (zip_inflate(zip + body, stored, out, size)) {
            free(out);
            return NULL;
        }
        out[size] = 0;
        if (n_out)
            *n_out = size;
        return out;
    }
    return NULL;
}

/* ── A map's text ────────────────────────────────────────────────────────────────────────────────────────────────── */

/* The whole file, a 0 after it; NULL = not there. */
static uint8_t *take_path(const char *path, size_t *n_out)
{
    uint8_t *b = NULL;
    size_t n = 0;

    if (!path || !*path)
        return NULL;
    if (!strncmp(path, "pack:", 5)) {
        char pack[MAP_PATH_CAP];
        char *in, *file;
        uint8_t *z, *inner = NULL;
        size_t zn, inner_n;
        snprintf(pack, sizeof pack, "%s", path + 5);
        if (!(in = strchr(pack, '|')) || !(file = strchr(in + 1, '|')))
            return NULL;
        *in++ = 0;
        *file++ = 0;
        if (*file == '/')
            file++;
        if (caff_read_file(pack, &z, &zn))
            return NULL;
        if (*in)
            inner = zip_take(z, zn, in, "", &inner_n);
        if (!*in || inner)
            b = zip_take(inner ? inner : z, inner ? inner_n : zn, file, "", &n);
        free(inner);
        free(z);
    } else {
        uint8_t *f;
        if (caff_read_file(path, &f, &n))
            return NULL;
        if ((b = (uint8_t *)malloc(n + 1)) != NULL) {
            memcpy(b, f, n);
            b[n] = 0;
        }
        free(f);
    }
    if (n_out)
        *n_out = n;
    return b;
}

int map_text_open(MapText *t, const char *path)
{
    t->text = (char *)take_path(path, NULL);
    t->p = t->text;
    return t->text != NULL;
}

uint8_t *map_file_take(const char *map_path, const char *name, size_t *n)
{
    const char *a = strrchr(map_path, '/'), *b = strrchr(map_path, '\\'), *cut = b > a ? b : a;
    char p[MAP_PATH_CAP];
    if (!*name || strpbrk(name, "\\/:"))
        return NULL;                    /* beside the map only */
    snprintf(p, sizeof p, "%.*s/%s", (int)(cut ? cut - map_path : 0), map_path, name);
    return take_path(p, n);
}

char *map_text_gets(char *buf, int n, MapText *t)
{
    while (t->p && *t->p && n >= 2) {
        const char *e = strchr(t->p, '\n'), *s = t->p;
        size_t l = e ? (size_t)(e - s) + 1 : strlen(s), c;
        t->p = s + l;
        while (*s == ' ' || *s == '\t') {
            s++;
            l--;
        }
        if (*s == '@')                  /* the editor's own lines */
            continue;
        c = l < (size_t)n - 1 ? l : (size_t)n - 1;
        memcpy(buf, s, c);
        buf[c] = 0;
        return buf;
    }
    return NULL;
}

void map_text_close(MapText *t)
{
    free(t->text);
    t->text = NULL;
    t->p = NULL;
}

/* ── Finding them ────────────────────────────────────────────────────────────────────────────────────────────────── */

#define FOUND_MAX 64
/* The kinds, each with a list of its own (a single-player map in the multiplayer list would be offered for a match). */
static const struct { const char *pack, *text, *folder, *tag; } KIND[3] = {
    { ".berrimp", ".mpmap", "maps\\multi", "[CMAP]" },
    { ".berrisp", ".spmap", "maps\\single", "[STORY]" },
    { ".berrimod", ".spedit", "mods", "[MODS]" },
};
static char s_found[3][FOUND_MAX][MAP_PATH_CAP];
static int s_nfound[3], s_kind;                 /* s_kind: the one being looked for */

static void found(const char *path)
{
    if (s_nfound[s_kind] < FOUND_MAX)
        snprintf(s_found[s_kind][s_nfound[s_kind]++], MAP_PATH_CAP, "%s", path);
}

/* A .berrimp in memory: its map's text, or why not. `outer` = the file on the disk, `inner` = its name in a .berri. */
static void one_berrimp(const uint8_t *z, size_t n, const char *outer, const char *inner)
{
    char nm[260], path[MAP_PATH_CAP];
    int i;
    for (i = 0; zip_name(z, n, i, nm, sizeof nm); i++)
        if (ends(nm, KIND[s_kind].text)) {
            uint8_t *t = zip_take(z, n, nm, "", NULL);
            if (!t)
                break;
            free(t);
            snprintf(path, sizeof path, "pack:%s|%s|/%s", outer, inner, nm);
            found(path);
            return;
        }
    fprintf(stderr, "%s %s%s%s left out: %s\n", KIND[s_kind].tag, outer, *inner ? ", " : "", inner,
            i ? "no map text in it that can be read" : "not a map package (a zip)");
}

static void one_file(const char *path)
{
    uint8_t *z;
    size_t n;
    if (ends(path, KIND[s_kind].text) || ends(path, ".berriproj") || ends(path, ".recipe")) {
        found(path);
        return;
    }
    if (caff_read_file(path, &z, &n)) {
        fprintf(stderr, "%s %s left out: can't be read\n", KIND[s_kind].tag, path);
        return;
    }
    if (ends(path, KIND[s_kind].pack)) {
        one_berrimp(z, n, path, "");
    } else {
        char nm[260];
        int i, any = 0;
        for (i = 0; zip_name(z, n, i, nm, sizeof nm); i++)
            if (ends(nm, KIND[s_kind].pack)) {
                size_t m;
                uint8_t *in = zip_take(z, n, nm, "", &m);
                any = 1;
                if (in)
                    one_berrimp(in, m, path, nm);
                else
                    fprintf(stderr, "%s %s, %s left out: damaged\n", KIND[s_kind].tag, path, nm);
                free(in);
            }
        if (!any)
            fprintf(stderr, "%s %s left out: %s\n", KIND[s_kind].tag, path, i ? "no map of this kind in it" : "not a map package (a zip)");
    }
    free(z);
}

static int cmp_name(const void *a, const void *b) { return _stricmp(*(char *const *)a, *(char *const *)b); }

static void folder(const char *dir, int depth, int dev)
{
    HOST_CHAR pat[MAP_PATH_CAP];
    char u[MAP_PATH_CAP], *names[256];
    HOST_FIND_DATA fd;
    HANDLE h;
    int n = 0, i;
    snprintf(u, sizeof u, "%s\\*", dir);
    if (!host_from_narrow(CP_UTF8, 0, u, -1, pat, MAP_PATH_CAP))
        return;
    h = host_find_first(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        char nm[260];
        if (!host_to_narrow(CP_UTF8, 0, fd.cFileName, -1, nm, sizeof nm, NULL, NULL) || nm[0] == '.')
            continue;
        if (n < 256 && (names[n] = (char *)malloc(MAP_PATH_CAP)) != NULL) {
            snprintf(names[n], MAP_PATH_CAP, "%c%s\\%s", fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? 'd' : 'f', dir, nm);
            n++;
        }
    } while (host_find_next(h, &fd));
    FindClose(h);
    qsort(names, (size_t)n, sizeof names[0], cmp_name);
    for (i = 0; i < n; i++) {
        const char *p = names[i] + 1;
        if (names[i][0] == 'd') {
            if (dev && !depth)
                folder(p, 1, dev);
        } else if (ends(p, KIND[s_kind].pack) || ends(p, ".berri")
                   || (dev && (ends(p, ".berriproj") || ends(p, KIND[s_kind].text) || ends(p, ".recipe")))) {
            one_file(p);
        }
        free(names[i]);
    }
}

static int scan(int kind)
{
    const char *e = getenv(kind == 2 ? "RECOMP_USER_MODS" : kind ? "RECOMP_USER_MAPS" : "RECOMP_CUSTOM_MAPS");
    HOST_CHAR exe[MAP_PATH_CAP], *sep;
    char base[MAP_PATH_CAP], p[MAP_PATH_CAP];
    s_kind = kind;
    s_nfound[kind] = 0;
    if (host_module_name(NULL, exe, MAP_PATH_CAP) && (sep = host_last_sep(exe)) != NULL) {
        *sep = 0;
        if (host_to_narrow(CP_UTF8, 0, exe, -1, base, sizeof base, NULL, NULL)) {
            snprintf(p, sizeof p, "%s\\maps\\mp.berri", base);
            if (kind)
                ;
            else if (caff_file_exists(p))
                one_file(p);
            else
                fprintf(stderr, "[CMAP] no %s: the official custom maps are missing\n", p);
#ifdef CONKER_ANY_MAPS
            snprintf(p, sizeof p, "%s\\addons\\%s", base, KIND[kind].folder);
            folder(p, 0, 0);
#endif
        }
    }
#ifndef CONKER_ANY_MAPS
    e = NULL;                           /* only ours until the editor is out (the user 2026-12-25: "No, only our official maps until the editor is released.") */
#endif
    while (e && *e) {
        const char *s = strchr(e, ';');
        const size_t l = s ? (size_t)(s - e) : strlen(e);
        if (l && l < sizeof p) {
            memcpy(p, e, l);
            p[l] = 0;
            folder(p, 0, 1);
        }
        e = s ? s + 1 : NULL;
    }
    s_kind = 0;
    return s_nfound[kind];
}

int map_files_scan(void) { return scan(0); }
int map_files_single_scan(void) { return scan(1); }
int map_files_mods_scan(void) { return scan(2); }
const char *map_files_mods_path(int i)
{
    return i >= 0 && i < s_nfound[2] ? s_found[2][i] : NULL;
}

const char *map_files_path(int i)
{
    return i >= 0 && i < s_nfound[0] ? s_found[0][i] : NULL;
}
const char *map_files_single_path(int i)
{
    return i >= 0 && i < s_nfound[1] ? s_found[1][i] : NULL;
}

int map_files_worlds(char (*names)[32], int max)
{
    const char *p;
    int i, k, n = 0;
    for (i = 0; (p = map_files_path(i)) != NULL; i++) {
        char line[512], w[32];
        MapText t;
        if (!map_text_open(&t, p))
            continue;
        while (map_text_gets(line, sizeof line, &t)) {
            if (sscanf(line, "world %31s", w) != 1)
                continue;
            for (k = 0; k < n && _stricmp(names[k], w); k++)
                ;
            if (k == n && n < max && !strpbrk(w, "\\/:.*?"))
                snprintf(names[n++], 32, "%s", w);
            break;
        }
        map_text_close(&t);
    }
    return n;
}

int map_files_rules(const char *world)
{
    const char *p;
    int i, r = 0;
    for (i = 0; (p = map_files_path(i)) != NULL; i++) {
        char line[512], w[32] = "";
        int has = 0;
        MapText t;
        if (!map_text_open(&t, p))
            continue;
        while (map_text_gets(line, sizeof line, &t)) {
            if (!strncmp(line, "modes ", 6))
                has |= (strstr(line, " oneflag") ? 1 : 0) | (strstr(line, " tower") ? 2 : 0) | (strstr(line, " pads") ? 4 : 0) | (strstr(line, " threetowers") ? 8 : 0);
            else if (!strncmp(line, "world ", 6))
                sscanf(line, "world %31s", w);
        }
        map_text_close(&t);
        if (!world || !_stricmp(world, w))
            r |= has;
    }
    return r;
}
