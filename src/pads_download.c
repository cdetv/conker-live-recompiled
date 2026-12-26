/*
 * The context pads' download from inside the game (to-do 464; the user
 * 2026-12-24: "offer both as a download option in both the launcher and as
 * an option during the in game first time user setup").
 *
 * The pads are never in the release's zip. They are two files attached to a
 * GitHub release, pads.berri (full colour) and pads-256.berri (256 colours);
 * either is installed as <textures>/pads.berri (src/pad3d.c reads it, its
 * manifest says which it is). They are attached only to the release that
 * changes them, so the list of releases is read newest first and the first
 * one that has a file of that name counts, as the launcher does
 * (launcher\Services\PadsPackage.cs). RECOMP_PADS_FEED: another address
 * answering in GitHub's "list releases" format (tests).
 *
 * One worker thread at a time does the asking and the download; the setup's
 * page (the overlay's thread) reads the state. A download goes to
 * pads.download.berri beside its place, is checked (the size the list gave,
 * and that it opens as a package with a manifest; each file's own checksum
 * is checked by the zip reader whenever one is read), then takes the place.
 * [PADS] lines in the log.
 */
#ifndef _WIN32
#define _FILE_OFFSET_BITS 64
#include <sys/stat.h>
#include <sys/types.h>
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pads_download.h"
#include "net_fetch.h"
#include "berri_pack.h"
#include "tex_packs.h"
#include "pad3d.h"

#define PADS_REPO  "cdetv/conker-live-recompiled"
#define FEED_MAX   (8u << 20)

static volatile LONG s_state = PADS_DL_IDLE;
static char s_url[2][700];              /* 0 full colour, 1 256 colours; "" = no release has it */
static long long s_size[2];
static int s_want;                      /* the one being downloaded */
static NetFetch s_fetch;
static char s_error[160];

static int final_path(char *out, size_t n, const char *name)
{
    const char *root = tex_packs_root();
    return root && *root && snprintf(out, n, "%s/%s", root, name) < (int)n;
}

int pads_download_installed(void)
{
    char path[1024];
    return final_path(path, sizeof path, "pads.berri/berri.json") && berri_has(path);
}

/* The text of the JSON value after key's colon at p (a number or a word), spaces skipped. */
static const char *value_at(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ':')
        p++;
    return p;
}

/* The last place before end where key starts, or NULL. */
static const char *last_before(const char *text, const char *end, const char *key)
{
    const size_t n = strlen(key);
    const char *p;
    if ((size_t)(end - text) < n)
        return NULL;
    for (p = end - n; ; p--) {
        if (!memcmp(p, key, n))
            return p;
        if (p == text)
            return NULL;
    }
}

/* The newest release's download whose address ends in /<name>: its address and size. */
static void find_one(const char *text, const char *name, char *url, size_t nurl, long long *size)
{
    static const char key[] = "\"browser_download_url\"";
    const size_t nn = strlen(name);
    const char *p = text;

    url[0] = 0;
    *size = 0;
    while ((p = strstr(p, key)) != NULL) {
        const char *v = value_at(p + sizeof key - 1), *e, *q;
        p += sizeof key - 1;
        if (*v != '"' || !(e = strchr(v + 1, '"')))
            continue;
        v++;
        if ((size_t)(e - v) <= nn || (size_t)(e - v) >= nurl || e[-(int)nn - 1] != '/' || memcmp(e - nn, name, nn))
            continue;
        if ((q = last_before(text, v, "\"prerelease\"")) != NULL
            && !strncmp(value_at(q + sizeof "\"prerelease\"" - 1), "true", 4))
            continue;                   /* a test release's: the launcher leaves those out too */
        memcpy(url, v, (size_t)(e - v));
        url[e - v] = 0;
        if ((q = last_before(text, v, "\"size\"")) != NULL)
            *size = strtoll(value_at(q + sizeof "\"size\"" - 1), NULL, 10);
        return;
    }
}

static void do_find(void)
{
    const char *feed = getenv("RECOMP_PADS_FEED");
    char why[120], *text = NULL;

    if (!net_fetch_text(feed && *feed ? feed : "https://api.github.com/repos/" PADS_REPO "/releases?per_page=100",
                        &text, FEED_MAX, NULL, why, sizeof why)) {
        fprintf(stderr, "[PADS] the list of releases: %s; the setup doesn't offer the context pads\n", why);
        InterlockedExchange(&s_state, PADS_DL_NONE);
        return;
    }
    find_one(text, "pads.berri", s_url[0], sizeof s_url[0], &s_size[0]);
    find_one(text, "pads-256.berri", s_url[1], sizeof s_url[1], &s_size[1]);
    free(text);
    fprintf(stderr, "[PADS] the downloads: full colour %s (%.0f MB), 256 colours %s (%.0f MB)\n",
            s_url[0][0] ? "found" : "in no release", (double)s_size[0] / 1e6,
            s_url[1][0] ? "found" : "in no release", (double)s_size[1] / 1e6);
    InterlockedExchange(&s_state, s_url[0][0] ? PADS_DL_FOUND : PADS_DL_NONE);
}

static void fail(const char *why)
{
    snprintf(s_error, sizeof s_error, "%s", why);
    fprintf(stderr, "[PADS] the download failed: %s\n", why);
    InterlockedExchange(&s_state, PADS_DL_FAILED);
}

static long long file_size(const char *path)
{
    FILE *f = fopen(path, "rb");
    long long n = -1;
    if (f) {
#ifdef _WIN32
        if (!_fseeki64(f, 0, SEEK_END))
            n = _ftelli64(f);
#else
        if (!fseeko(f, 0, SEEK_END))
            n = (long long)ftello(f);
#endif
        fclose(f);
    }
    return n;
}

static void do_get(void)
{
    char tmp[1024], dst[1024], why[120], format[16];
    const int k = s_want;

    if (!final_path(tmp, sizeof tmp, "pads.download.berri") || !final_path(dst, sizeof dst, "pads.berri")) {
        fail("the textures folder is off");
        return;
    }
#ifdef _WIN32
    CreateDirectoryA(tex_packs_root(), NULL);
#else
    mkdir(tex_packs_root(), 0755);
#endif
    fprintf(stderr, "[PADS] downloading the %s pads (%.0f MB)\n", k ? "256-colour" : "full-colour",
            (double)s_size[k] / 1e6);
    if (!net_fetch_file(s_url[k], tmp, &s_fetch, why, sizeof why)) {
        fail(why);
        return;
    }
    if (s_size[k] > 0 && file_size(tmp) != s_size[k]) {
        remove(tmp);
        fail("the download is incomplete");
        return;
    }
    if (!berri_info(tmp, "format", format, sizeof format)) {
        berri_forget();
        remove(tmp);
        fail("the download is not a pads package");
        return;
    }
    berri_forget();                     /* both files closed: the old one goes, the new one takes its place */
    remove(dst);
    if (rename(tmp, dst) != 0) {
        remove(tmp);
        fail("the package can't be put in place");
        return;
    }
    pad3d_pack_changed();
    fprintf(stderr, "[PADS] installed: %s\n", dst);
    InterlockedExchange(&s_state, PADS_DL_DONE);
}

static DWORD WINAPI worker(LPVOID arg)
{
    if (arg)
        do_get();
    else
        do_find();
    return 0;
}

void pads_download_find(void)
{
    if (InterlockedCompareExchange(&s_state, PADS_DL_FINDING, PADS_DL_IDLE) == PADS_DL_IDLE)
        CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
}

int pads_download_state(void)
{
    return (int)s_state;
}

long long pads_download_size(int small)
{
    return s_url[small != 0][0] ? s_size[small != 0] : 0;
}

void pads_download_start(int small)
{
    if (!s_url[small != 0][0])
        small = 0;
    s_want = small != 0;
    s_fetch.cancel = 0;
    s_fetch.done = 0;
    if (InterlockedCompareExchange(&s_state, PADS_DL_GETTING, PADS_DL_FOUND) == PADS_DL_FOUND)
        CloseHandle(CreateThread(NULL, 0, worker, (LPVOID)1, 0, NULL));
}

void pads_download_progress(long long *done, long long *total)
{
    *done = s_fetch.done;
    *total = s_size[s_want];
}

void pads_download_cancel(void)
{
    s_fetch.cancel = 1;
}

const char *pads_download_error(void)
{
    return s_error;
}

void pads_download_again(void)
{
    InterlockedCompareExchange(&s_state, PADS_DL_FOUND, PADS_DL_FAILED);
}
