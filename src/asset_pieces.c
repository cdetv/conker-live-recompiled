/*
 * The pieces of other levels that custom maps bring (asset_pieces.h; docs/berri-editor.md 9): cut on the player's PC from
 * their own game files, one small file per different piece in <save dir>\assets\pieces\, made once and used by every map with
 * that line. Never shipped, never outside that folder (SPEC 3.3).
 *
 *   <key>.piece     key: cut_line_key (level, materials, box, CUT_VERSION); in it the level package's size and date (another
 *                   copy of the game: made again), then cut_pack's block
 *
 * They stand beside the cache's stamp (caff_cache.c), not in it: a new map with a new piece costs its level's unpacking
 * (0.1 to 0.2 s), not a new carve of everything.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asset_pieces.h"
#include "caff.h"
#include "caff_cache.h"
#include "host_path.h"
#include "map_files.h"

extern const char *caff_redirect_dirs(const char **save_dir);                   /* caff_redirect.c */

#define CAP 1024

static void piece_path(const char *save, const CutLine *l, char *out, size_t cap)
{
    snprintf(out, cap, "%s\\assets\\pieces\\%016llx.piece", save, (unsigned long long)cut_line_key(l));
}

/* The level's package and its size and date. */
static int package_of(const char *game, const char *level, char *path, size_t cap, uint64_t id[2])
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    HOST_CHAR w[CAP];
    char name[64];
    snprintf(name, sizeof name, "Level\\%s", level);
    if (!caff_resolve_package(game, name, path, cap) || host_from_narrow(CP_UTF8, 0, path, -1, w, CAP) <= 0
        || !host_attributes_ex(w, GetFileExInfoStandard, &a))
        return 0;
    id[0] = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    id[1] = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    return 1;
}

/* The piece's file, read (out NULL: only looked at). 1 = there and good. */
static int piece_read(const char *game, const char *save, const CutLine *l, CutPiece *out)
{
    char path[CAP], pkg[CAP];
    uint64_t id[2], had[2];
    uint8_t *b;
    size_t n;
    CutPiece p;
    int good = 0;
    piece_path(save, l, path, sizeof path);
    if (!package_of(game, l->level, pkg, sizeof pkg, id) || !caff_file_exists(path) || caff_read_file(path, &b, &n))
        return 0;
    if (n > sizeof had) {
        memcpy(had, b, sizeof had);
        if (had[0] == id[0] && had[1] == id[1] && !cut_unpack(b + sizeof had, n - sizeof had, &p)) {
            good = 1;
            if (out)
                *out = p;
            else
                cut_free(&p);
        }
    }
    free(b);
    return good;
}

/* The missing ones among the lines, each level opened once. How many were made. `begin`: the unpacker for this moment. */
static int pieces_make(const char *game, const char *save, const CutLine *line, int n, int (*begin)(void))
{
    uint8_t *done = (uint8_t *)calloc((size_t)n + 1u, 1);
    int i, j, ready = 0, made = 0, bad = 0;
    const DWORD t0 = GetTickCount();
    for (i = 0; done && i < n; i++) {
        CaffPkg *pkg = NULL;
        CutLevel *L = NULL;
        char path[CAP], why[200];
        uint64_t id[2];
        if (done[i])
            continue;
        if (piece_read(game, save, &line[i], NULL)) {
            done[i] = 1;
            continue;
        }
        snprintf(why, sizeof why, "the game has no level of that name");
        if (package_of(game, line[i].level, path, sizeof path, id)) {
            int rc = ready ? CAFF_OK : begin();
            ready |= rc == CAFF_OK;
            if (rc == CAFF_OK)
                rc = caff_open(path, caff_guest_unpack, &pkg);
            if (rc)
                snprintf(why, sizeof why, "%s", caff_strerror(rc));
            else
                L = cut_open(pkg, line[i].level, why, sizeof why);
        }
        for (j = i; j < n; j++) {
            CutPiece p;
            char out[CAP];
            uint8_t *b, *f;
            size_t len;
            int k, twice = 0;
            if (done[j] || _stricmp(line[j].level, line[i].level))
                continue;
            done[j] = 1;
            for (k = 0; k < j && !twice; k++)
                twice = cut_line_same(&line[k], &line[j]);
            if (twice || (j > i && piece_read(game, save, &line[j], NULL)))
                continue;
            piece_path(save, &line[j], out, sizeof out);
            strncat(out, ".big", sizeof out - strlen(out) - 1u);        /* too large the last time: not worked out again at every start */
            if (L && GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) {
                fprintf(stderr, "[ASSET] a map's piece of %s (%s) is left out: too large\n", line[j].level, line[j].mat);
                bad++;
                continue;
            }
            if (!L || cut_piece(L, &line[j], &p, why, sizeof why)) {
                if (L && !strcmp(why, "too large") && !caff_make_parent_dirs(out))
                    caff_write_file(out, (const uint8_t *)"", 0);
                fprintf(stderr, "[ASSET] a map's piece of %s (%s) can't be made, it is left out: %s\n", line[j].level, line[j].mat, why);
                bad++;
                continue;
            }
            b = cut_pack(&p, &len);
            cut_free(&p);
            f = b ? (uint8_t *)malloc(len + sizeof id) : NULL;
            piece_path(save, &line[j], out, sizeof out);
            if (f) {
                memcpy(f, id, sizeof id);
                memcpy(f + sizeof id, b, len);
            }
            if (!f || caff_make_parent_dirs(out) || caff_write_file(out, f, len + sizeof id)) {
                fprintf(stderr, "[ASSET] can't write %s (no write rights there, or the disk is full)\n", out);
                bad++;
            } else {
                made++;
            }
            free(b);
            free(f);
        }
        cut_close(L);
        caff_close(pkg);
    }
    if (ready)
        caff_guest_end();
    free(done);
    if (made || bad)
        fprintf(stderr, "[ASSET] %d piece(s) of other levels made for the custom maps, %d failed, in %lu ms\n", made, bad, (unsigned long)(GetTickCount() - t0));
    return made;
}

/* Files of pieces no found map has. */
static void sweep(const char *save, const CutLine *line, int n)
{
    HOST_CHAR pat[CAP];
    HOST_FIND_DATA fd;
    HANDLE h;
    char u[CAP], nm[260];
    snprintf(u, sizeof u, "%s\\assets\\pieces\\*", save);
    if (host_from_narrow(CP_UTF8, 0, u, -1, pat, CAP) <= 0 || (h = host_find_first(pat, &fd)) == INVALID_HANDLE_VALUE)
        return;
    do {
        char *e;
        unsigned long long key;
        int i;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !host_to_narrow(CP_UTF8, 0, fd.cFileName, -1, nm, sizeof nm, NULL, NULL))
            continue;
        key = strtoull(nm, &e, 16);
        if (e != nm + 16 || (strcmp(e, ".piece") && strcmp(e, ".piece.tmp")))
            continue;
        for (i = 0; i < n && cut_line_key(&line[i]) != key; i++)
            ;
        if (i < n && !strcmp(e, ".piece"))
            continue;
        snprintf(u, sizeof u, "%s\\assets\\pieces\\%s", save, nm);
        if (host_from_narrow(CP_UTF8, 0, u, -1, pat, CAP) > 0)
            host_delete_file(pat);
    } while (host_find_next(h, &fd));
    FindClose(h);
}

void asset_pieces_start(const char *game, const char *save)
{
    CutLine *line = NULL, l;
    int i, k, n = 0, cap = 0;
    const char *p;
    const int nmp = map_files_scan(), nsp = map_files_single_scan(), nmod = map_files_mods_scan();
    for (i = 0; i < nmp + nsp + nmod; i++) {           /* the single-player maps' pieces too: they were swept away at every start */
        char s[CUT_LINE_MAX], world[40] = "";
        p = i < nmp ? map_files_path(i) : i < nmp + nsp ? map_files_single_path(i - nmp) : map_files_mods_path(i - nmp - nsp);
        if (!p)
            continue;
        MapText t;
        if (!map_text_open(&t, p))
            continue;
        while (map_text_gets(s, sizeof s, &t)) {
            const char *a = strncmp(s, "in ", 3) ? s : strstr(s, " asset "), *b = strncmp(s, "in ", 3) ? s : strstr(s, " levelpart ");    /* (one of some modes only) */
            a = a && a != s ? a + 1 : a;
            b = b && b != s ? b + 1 : b;
            if (!strncmp(s, "world ", 6))
                sscanf(s, "%*s %39s", world);
            if ((!a || strncmp(a, "asset", 5) || !cut_line_read(a, &l)) && (!b || !cut_line_of_part(b, world, 1.0f, &l)))
                continue;
            for (k = 0; k < n && !cut_line_same(&line[k], &l); k++)
                ;
            if (k < n)
                continue;
            if (n == cap) {
                CutLine *q = (CutLine *)realloc(line, (size_t)(cap = cap ? cap * 2 : 64) * sizeof *q);
                if (!q)
                    break;
                line = q;
            }
            line[n++] = l;
        }
        map_text_close(&t);
    }
    sweep(save, line, n);
    if (n)
        pieces_make(game, save, line, n, caff_guest_begin);
    free(line);
}

void asset_pieces_get(const CutLine *line, int n, CutPiece **out)
{
    const char *save, *game = caff_redirect_dirs(&save);
    int i, j, pass, missing = 0;
    for (i = 0; i < n; i++)
        out[i] = NULL;
    if (!game || !save)
        return;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < n; i++) {
            CutPiece *p;
            for (j = 0; j < i && !cut_line_same(&line[j], &line[i]); j++)
                ;
            if (j < i) {
                out[i] = out[j];
                continue;
            }
            if (out[i] || !(p = (CutPiece *)malloc(sizeof *p)))
                continue;
            if (piece_read(game, save, &line[i], p)) {
                out[i] = p;
            } else {
                free(p);
                missing = 1;
            }
        }
        if (!missing || pass || !pieces_make(game, save, line, n, caff_guest_begin_running))
            break;
    }
}
