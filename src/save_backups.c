/*
 * Automatic save backups (to-do 487, Claude 2026-12-21, approved the same day: "I basically want everything you
 * listed"; 1.1.1).
 *
 * Before: a copy was kept only when a save was moved (backups\) or changed by a debug tool (edit_save_backups\,
 * cheat_backups\). Now each save keeps its last KEEP states by itself. The moment the game opens anything in
 * saves\<folder> (save_names.c's path redirect: a load, or the first file of a save), the folder's files as they are
 * then are copied to <save dir>\backups\auto\<folder>\<YYYY-MM-DD HHMMSS>\, unless
 *   - the newest copy holds the same files with the same bytes (a load of a state that is kept already), or
 *   - this save was copied less than GAP_MS ago in this run (a save every minute keeps a copy every few minutes).
 * So the copy taken at a save holds the state from before it (the game writes after its open), and older copies are
 * still there when a save goes bad. Copies past KEEP are deleted, oldest first (only ours, in backups\auto\). Menu
 * Layout's save list holds any number of saves: each folder gets its own copies; multiplayer profiles too.
 *
 * Saves are a few KB (conker.bin, SaveMeta.xbx, SaveImage.xbx), so the copy runs at once on the opening thread,
 * before the game writes. The launcher's Files tab restores a copy (launcher/Services/UserFiles.cs).
 * RECOMP_AUTO_BACKUPS=0: off (tests).
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "save_backups.h"

#ifdef _WIN32
#define host_remove_dir RemoveDirectoryW
#else
#define host_remove_dir RemoveDirectoryA
#endif

#define KEEP       5                    /* copies a save keeps */
#define GAP_MS     (3u * 60u * 1000u)   /* at most one copy of a save this often */
#define MAX_FILES  32                   /* files in a save folder (3 today) */
#define MAX_DIRS   64                   /* copies looked at in one save's folder */
#define MAX_TRACK  128                  /* saves copied in this run */
#define MAX_BYTES  (4u << 20)           /* a file larger than this is never a save's */

typedef struct {
    HOST_CHAR name[MAX_PATH];
} Name;

static CRITICAL_SECTION s_lock;
static int s_on;
static HOST_CHAR s_root[MAX_PATH], s_saves[MAX_PATH], s_auto[MAX_PATH];
static struct {
    HOST_CHAR folder[MAX_PATH];
    DWORD at;                           /* GetTickCount of its copy */
} s_track[MAX_TRACK];
static int s_ntrack;
static Name s_src[MAX_FILES], s_old[MAX_FILES], s_dirs[MAX_DIRS];   /* (s_lock held) */

static int name_cmp(const void *a, const void *b)
{
    return host_strcmp(((const Name *)a)->name, ((const Name *)b)->name);
}

/* dir's plain files (dirs 0) or folders (dirs 1), sorted by name; their count, -1 = it can't be listed. */
static int list(const HOST_CHAR *dir, Name *out, int max, int dirs)
{
    HOST_CHAR pattern[MAX_PATH];
    HOST_FIND_DATA fd;
    HANDLE h;
    int n = 0;

    host_snprintf(pattern, MAX_PATH, HOST_T("%s\\*"), dir);
    h = host_find_first(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    do {
        const int is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (!host_strcmp(fd.cFileName, HOST_T(".")) || !host_strcmp(fd.cFileName, HOST_T("..")) || is_dir != dirs)
            continue;
        if (n < max)
            host_strcpy(out[n++].name, MAX_PATH, fd.cFileName);
    } while (host_find_next(h, &fd));
    FindClose(h);
    qsort(out, (size_t)n, sizeof *out, name_cmp);
    return n;
}

static unsigned char *read_all(const HOST_CHAR *path, DWORD *n)
{
    HANDLE h = host_create_file(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD size, got = 0;
    unsigned char *buf;

    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    size = GetFileSize(h, NULL);
    if (size == INVALID_FILE_SIZE || size > MAX_BYTES) {
        CloseHandle(h);
        return NULL;
    }
    buf = (unsigned char *)malloc(size ? size : 1u);
    if (buf && size && (!ReadFile(h, buf, size, &got, NULL) || got != size)) {
        free(buf);
        buf = NULL;
    }
    CloseHandle(h);
    if (buf)
        *n = size;
    return buf;
}

/* 1 = a and b hold the same bytes. */
static int same_file(const HOST_CHAR *a, const HOST_CHAR *b)
{
    DWORD na = 0, nb = 0;
    unsigned char *pa = read_all(a, &na), *pb = pa ? read_all(b, &nb) : NULL;
    const int same = pa && pb && na == nb && !memcmp(pa, pb, na);
    free(pa);
    free(pb);
    return same;
}

/* 1 = the newest copy in backups\auto\<folder> (dir) holds the nsrc files of src_dir, byte for byte. */
static int newest_is_same(const HOST_CHAR *dir, const HOST_CHAR *src_dir, int nsrc)
{
    HOST_CHAR newest[MAX_PATH], a[MAX_PATH], b[MAX_PATH];
    int nd = list(dir, s_dirs, MAX_DIRS, 1), nold, i;

    if (nd <= 0)
        return 0;
    host_snprintf(newest, MAX_PATH, HOST_T("%s\\%s"), dir, s_dirs[nd - 1].name);
    nold = list(newest, s_old, MAX_FILES, 0);
    if (nold != nsrc)
        return 0;
    for (i = 0; i < nsrc; i++) {
        if (host_strcmp(s_src[i].name, s_old[i].name))
            return 0;
        host_snprintf(a, MAX_PATH, HOST_T("%s\\%s"), src_dir, s_src[i].name);
        host_snprintf(b, MAX_PATH, HOST_T("%s\\%s"), newest, s_old[i].name);
        if (!same_file(a, b))
            return 0;
    }
    return 1;
}

/* The copies past KEEP deleted, oldest first (their names are their times). */
static void prune(const HOST_CHAR *dir)
{
    HOST_CHAR copy[MAX_PATH], file[MAX_PATH];
    int nd = list(dir, s_dirs, MAX_DIRS, 1), i, j, nf;

    for (i = 0; i + KEEP < nd; i++) {
        host_snprintf(copy, MAX_PATH, HOST_T("%s\\%s"), dir, s_dirs[i].name);
        nf = list(copy, s_old, MAX_FILES, 0);
        for (j = 0; j < nf; j++) {
            host_snprintf(file, MAX_PATH, HOST_T("%s\\%s"), copy, s_old[j].name);
            host_delete_file(file);
        }
        if (host_remove_dir(copy))
            fprintf(stderr, "[SAVES] auto backup: old copy %" HOST_PRIs "\\%" HOST_PRIs " deleted\n",
                    host_strrchr(dir, HOST_T('\\')) + 1, s_dirs[i].name);
    }
}

void save_backups_init(const HOST_CHAR *save_root, const HOST_CHAR *saves)
{
    const char *e = getenv("RECOMP_AUTO_BACKUPS");
    InitializeCriticalSection(&s_lock);
    host_strcpy(s_root, MAX_PATH, save_root);
    host_strcpy(s_saves, MAX_PATH, saves);
    host_snprintf(s_auto, MAX_PATH, HOST_T("%s\\backups\\auto"), save_root);
    s_on = !(e && *e == '0');
    if (!s_on)
        fprintf(stderr, "[SAVES] auto backups off (RECOMP_AUTO_BACKUPS=0)\n");
}

void save_backups_before_open(const HOST_CHAR *folder)
{
    HOST_CHAR src[MAX_PATH], dir[MAX_PATH], to[MAX_PATH], a[MAX_PATH], b[MAX_PATH];
    SYSTEMTIME t;
    int i, slot = -1, nsrc, copied = 0;
    const DWORD now = GetTickCount();

    if (!s_on || !folder || !*folder || host_strchr(folder, HOST_T('\\')) || host_strchr(folder, HOST_T('/')))
        return;
    EnterCriticalSection(&s_lock);
    for (i = 0; i < s_ntrack; i++)
        if (!host_stricmp(s_track[i].folder, folder)) {
            slot = i;
            break;
        }
    if (slot >= 0 && now - s_track[slot].at < GAP_MS)
        goto out;
    host_snprintf(src, MAX_PATH, HOST_T("%s\\%s"), s_saves, folder);
    nsrc = list(src, s_src, MAX_FILES, 0);
    if (nsrc <= 0)                      /* a new save: nothing to keep yet */
        goto out;
    host_snprintf(dir, MAX_PATH, HOST_T("%s\\%s"), s_auto, folder);
    if (newest_is_same(dir, src, nsrc))
        goto out;
    GetLocalTime(&t);
    host_snprintf(to, MAX_PATH, HOST_T("%s\\backups"), s_root);
    host_create_dir(to, NULL);
    host_create_dir(s_auto, NULL);
    host_create_dir(dir, NULL);
    host_snprintf(to, MAX_PATH, HOST_T("%s\\%04u-%02u-%02u %02u%02u%02u"), dir, t.wYear, t.wMonth, t.wDay, t.wHour,
                  t.wMinute, t.wSecond);
    if (!host_create_dir(to, NULL)) {
        fprintf(stderr, "[SAVES] auto backup: could not make %" HOST_PRIs " (error %lu)\n", to,
                (unsigned long)GetLastError());
        goto out;
    }
    for (i = 0; i < nsrc; i++) {
        host_snprintf(a, MAX_PATH, HOST_T("%s\\%s"), src, s_src[i].name);
        host_snprintf(b, MAX_PATH, HOST_T("%s\\%s"), to, s_src[i].name);
        if (host_copy_file(a, b, TRUE))
            copied++;
        else
            fprintf(stderr, "[SAVES] auto backup: could not copy %" HOST_PRIs " (error %lu)\n", a,
                    (unsigned long)GetLastError());
    }
    fprintf(stderr, "[SAVES] auto backup: saves\\%" HOST_PRIs " -> backups\\auto\\%" HOST_PRIs "\\%" HOST_PRIs
            " (%d of %d files)\n", folder, folder, host_strrchr(to, HOST_T('\\')) + 1, copied, nsrc);
    if (slot < 0 && s_ntrack < MAX_TRACK) {
        slot = s_ntrack++;
        host_strcpy(s_track[slot].folder, MAX_PATH, folder);
    }
    if (slot >= 0)
        s_track[slot].at = now;
    prune(dir);
out:
    LeaveCriticalSection(&s_lock);
}
