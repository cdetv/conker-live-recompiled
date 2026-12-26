/*
 * .berri packages (the user 2026-12-23 / 24): "a simple and efficient way to
 * share the files needed for game modifications / texture changes". One
 * file instead of some 1,800 loose ones.
 *
 * A package is a zip (the user: "do zip"; read with miniz) that anyone can
 * open:
 *   berri.json            the manifest: format, name, version, variant,
 *                         kinds (which of the folders below it has)
 *   textures/...          PNGs
 *   shapes/...            the context pads' shape files (.pad3)
 * The PNGs are stored without compression (they are compressed already), so
 * a picture is one read out of the file.
 *
 * A file inside is named as a path that goes through the package:
 * "<folders>/pads.berri/textures/Windmill/patch.png". Anything that opens
 * files by path (pad3d.c, the toolkit's replacement textures through its
 * source hook) reads such a path here and every other path from the disk,
 * so a loose folder still works where a package would (test kits,
 * RECOMP_PADS_PACK=<folder>). Names inside are matched without regard to
 * upper / lower case, as the loose files were on Windows.
 *
 * A few packages stay open (their file lists in memory); one lock, since the
 * game's thread (pad3d.c) and the renderer's (the pictures) both read.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "miniz.h"

#include "berri_pack.h"

/* The toolkit's tex_replace.h (not on the game's include path). */
typedef struct {
    int (*read)(const char *path, void **data, size_t *size, void *ctx);
    int (*list)(const char *dir, void (*each)(const char *rel, void *each_ctx), void *each_ctx, void *ctx);
    void *ctx;
} TexReplaceSource;
extern void tex_replace_set_source(const TexReplaceSource *src);

#define BERRI_OPEN   6
#define BERRI_PATH   1024
#define BERRI_ENDING ".berri"

typedef struct {
    char        *name;          /* lower case, '/' between the parts */
    mz_uint      index;
} Entry;

typedef struct {
    char            path[BERRI_PATH];
    FILE           *f;
    mz_zip_archive  zip;
    Entry          *entry;      /* sorted by name */
    int             entries;
    unsigned        used;       /* the last use, for the one to close */
} Package;

static Package  s_pkg[BERRI_OPEN];
static unsigned s_clock;
static SRWLOCK  s_lock = SRWLOCK_INIT;

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static int same_nocase(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (lower(a[i]) != lower(b[i]) || !a[i])
            return 0;
    return 1;
}

/* Where the path leaves the package's own name: just after ".berri" when a
 * separator follows; NULL when the path goes into no package. */
static const char *split(const char *path)
{
    const size_t n = sizeof BERRI_ENDING - 1;
    const char *p;

    for (p = path; *p; p++)
        if (*p == '.' && same_nocase(p, BERRI_ENDING, n) && (p[n] == '/' || p[n] == '\\'))
            return p + n;
    return NULL;
}

int berri_inside(const char *path)
{
    return path && split(path) != NULL;
}

static FILE *open_file(const char *path)
{
#ifdef _WIN32
    WCHAR w[BERRI_PATH];
    FILE *f = NULL;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, BERRI_PATH))
        f = _wfopen(w, L"rb");
    return f ? f : fopen(path, "rb");   /* a path in the PC's own code page */
#else
    char p[BERRI_PATH];
    size_t i;
    for (i = 0; path[i] && i + 1 < sizeof p; i++)
        p[i] = path[i] == '\\' ? '/' : path[i];
    p[i] = 0;
    return fopen(p, "rb");
#endif
}

static int cmp_entry(const void *a, const void *b)
{
    return strcmp(((const Entry *)a)->name, ((const Entry *)b)->name);
}

static void close_pkg(Package *k)
{
    int i;
    if (!k->path[0])
        return;
    mz_zip_reader_end(&k->zip);
    if (k->f)
        fclose(k->f);
    for (i = 0; i < k->entries; i++)
        free(k->entry[i].name);
    free(k->entry);
    memset(k, 0, sizeof *k);
}

/* The package at path (n bytes of it), opened when it is not: NULL when
 * there is no such file or it is no zip. Under the lock. */
static Package *package(const char *path, size_t n)
{
    Package *k = NULL, *old = &s_pkg[0];
    mz_uint i, count;
    int j;

    if (!n || n >= BERRI_PATH)
        return NULL;
    for (j = 0; j < BERRI_OPEN; j++) {
        Package *q = &s_pkg[j];
        if (q->path[0] && strlen(q->path) == n && same_nocase(q->path, path, n)) {
            q->used = ++s_clock;
            return q;
        }
        if (!q->path[0] && !k)
            k = q;
        if (q->used < old->used)
            old = q;
    }
    if (!k) {
        close_pkg(old);
        k = old;
    }
    memcpy(k->path, path, n);
    k->path[n] = 0;
    if (!(k->f = open_file(k->path))) {
        k->path[0] = 0;                 /* not there: asked again next time (it may be downloaded meanwhile) */
        return NULL;
    }
    if (!mz_zip_reader_init_cfile(&k->zip, k->f, 0, 0)) {
        fprintf(stderr, "[BERRI] %s: not a package (%s)\n", k->path,
                mz_zip_get_error_string(mz_zip_get_last_error(&k->zip)));
        fclose(k->f);
        memset(k, 0, sizeof *k);
        return NULL;
    }
    count = mz_zip_reader_get_num_files(&k->zip);
    k->entry = (Entry *)calloc(count ? count : 1, sizeof *k->entry);
    for (i = 0; k->entry && i < count; i++) {
        char name[BERRI_PATH];
        mz_uint len = mz_zip_reader_get_filename(&k->zip, i, name, sizeof name);
        char *q;
        if (!len || len >= sizeof name || mz_zip_reader_is_file_a_directory(&k->zip, i))
            continue;
        for (q = name; *q; q++)
            *q = *q == '\\' ? '/' : lower(*q);
        if (!(k->entry[k->entries].name = (char *)malloc(len)))
            break;
        memcpy(k->entry[k->entries].name, name, len);
        k->entry[k->entries++].index = i;
    }
    if (k->entry)
        qsort(k->entry, (size_t)k->entries, sizeof *k->entry, cmp_entry);
    k->used = ++s_clock;
    fprintf(stderr, "[BERRI] %s: %d files\n", k->path, k->entries);
    return k;
}

/* The path inside a package as its entries are named. 0 when too long. */
static int inner_name(const char *inner, char *out, size_t out_size)
{
    size_t n = 0;

    while (*inner == '/' || *inner == '\\')
        inner++;
    for (; *inner; inner++) {
        if (n + 1 >= out_size)
            return 0;
        out[n++] = *inner == '\\' ? '/' : lower(*inner);
    }
    while (n && out[n - 1] == '/')
        n--;
    out[n] = 0;
    return 1;
}

static const Entry *find(const Package *k, const char *name)
{
    Entry key;
    key.name = (char *)name;
    key.index = 0;
    return k->entries ? (const Entry *)bsearch(&key, k->entry, (size_t)k->entries, sizeof key, cmp_entry) : NULL;
}

/* 1 when path goes into a package (then *data is the file or NULL). */
static int read_inside(const char *path, void **data, size_t *size, int only_look)
{
    const char *in = split(path);
    char name[BERRI_PATH];
    Package *k;
    const Entry *e;

    *data = NULL;
    *size = 0;
    if (!in)
        return 0;
    if (!inner_name(in, name, sizeof name))
        return 1;
    AcquireSRWLockExclusive(&s_lock);
    if ((k = package(path, (size_t)(in - path))) != NULL && (e = find(k, name)) != NULL) {
        if (only_look)
            *size = 1;
        else
            *data = mz_zip_reader_extract_to_heap(&k->zip, e->index, size, 0);
    }
    ReleaseSRWLockExclusive(&s_lock);
    return 1;
}

void *berri_slurp(const char *path, size_t *size)
{
    void *data = NULL;
    FILE *f;
    long n;

    *size = 0;
    if (read_inside(path, &data, size, 0))
        return data;
    if (!(f = open_file(path)))
        return NULL;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && !fseek(f, 0, SEEK_SET)
        && (data = malloc((size_t)n)) != NULL) {
        if (fread(data, 1, (size_t)n, f) == (size_t)n) {
            *size = (size_t)n;
        } else {
            free(data);
            data = NULL;
        }
    }
    fclose(f);
    return data;
}

int berri_has(const char *path)
{
    void *data;
    size_t size;
    FILE *f;

    if (read_inside(path, &data, &size, 1))
        return size != 0;
    if (!(f = open_file(path)))
        return 0;
    fclose(f);
    return 1;
}

/* The toolkit's source (tex_replace.h). */
static int src_read(const char *path, void **data, size_t *size, void *ctx)
{
    (void)ctx;
    return read_inside(path, data, size, 0);
}

static int src_list(const char *dir, void (*each)(const char *rel, void *each_ctx), void *each_ctx, void *ctx)
{
    const char *in = split(dir);
    char name[BERRI_PATH], (*rel)[BERRI_PATH] = NULL;
    Package *k;
    size_t n;
    int i, count = 0;

    (void)ctx;
    if (!in)
        return 0;
    if (!inner_name(in, name, sizeof name - 1))
        return 1;
    n = strlen(name);
    if (n)
        name[n++] = '/';                /* the folder's own files only, not a name that starts the same */
    /* The names are copied out under the lock and handed over after it: each() may read a file. */
    AcquireSRWLockExclusive(&s_lock);
    if ((k = package(dir, (size_t)(in - dir))) != NULL && k->entries
        && (rel = malloc((size_t)k->entries * sizeof *rel)) != NULL) {
        for (i = 0; i < k->entries; i++)
            if (!strncmp(k->entry[i].name, name, n) && k->entry[i].name[n]) {
                /* the stored name, with its own upper / lower case, for a namer */
                char full[BERRI_PATH];
                mz_uint len = mz_zip_reader_get_filename(&k->zip, k->entry[i].index, full, sizeof full);
                if (len > n && len <= sizeof full)
                    strcpy(rel[count++], full + n);
            }
    }
    ReleaseSRWLockExclusive(&s_lock);
    for (i = 0; i < count; i++)
        each(rel[i], each_ctx);
    free(rel);
    return 1;
}

void berri_start(void)
{
    static const TexReplaceSource src = { src_read, src_list, NULL };
    tex_replace_set_source(&src);
}

void berri_forget(void)
{
    int i;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < BERRI_OPEN; i++)
        close_pkg(&s_pkg[i]);
    ReleaseSRWLockExclusive(&s_lock);
}

/* The manifest is our own packer's JSON, one "key": value per line at its
 * top level: found by its quoted key, no JSON reader for that. */
int berri_info(const char *package_path, const char *key, char *out, size_t out_size)
{
    char path[BERRI_PATH], want[80];
    size_t size = 0, n = 0;
    char *text, *p;

    if (out_size)
        out[0] = 0;
    if (!out_size || snprintf(path, sizeof path, "%s/berri.json", package_path) >= (int)sizeof path
        || snprintf(want, sizeof want, "\"%s\"", key) >= (int)sizeof want
        || !(text = (char *)berri_slurp(path, &size)))
        return 0;
    if ((p = (char *)realloc(text, size + 1)) == NULL) {
        free(text);
        return 0;
    }
    text = p;
    text[size] = 0;
    if ((p = strstr(text, want)) != NULL && (p = strchr(p + strlen(want), ':')) != NULL) {
        for (p++; *p == ' ' || *p == '\t'; p++)
            ;
        if (*p == '"') {
            for (p++; *p && *p != '"' && n + 1 < out_size; p++)
                out[n++] = *p;
        } else {
            for (; *p && *p != ',' && *p != '\r' && *p != '\n' && *p != '}' && n + 1 < out_size; p++)
                out[n++] = *p;
        }
        out[n] = 0;
    }
    free(text);
    return n != 0;
}
