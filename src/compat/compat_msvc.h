/*
 * compat_msvc.h -- the MSVC runtime names the game's sources use, for the
 * native Linux build (to-do 113, N3.5). Force-included into every game source
 * on POSIX only (root CMakeLists.txt); the Windows build never sees it.
 *
 * Plain mappings where the semantics match (_stricmp -> strcasecmp ...),
 * small wrappers where they do not (localtime_s has its arguments the other
 * way round; the *_s copies truncate or fail where MSVC would; scanf_s takes a
 * size after every %s / %c / %[ pointer: compat_msvc.c). One trap stays:
 * swprintf_s maps to swprintf, whose %s means a narrow string on Linux (MSVC:
 * wide); host paths are spelled with src/host_path.h instead (UTF-8 here).
 */
#ifndef CONKER_COMPAT_MSVC_H
#define CONKER_COMPAT_MSVC_H
#if !defined(_WIN32)

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wchar.h>
#include <wctype.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sys/random.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int errno_t;
#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif
#ifndef __declspec
#define __declspec(x)
#endif
#ifndef __forceinline
#define __forceinline inline __attribute__((always_inline))
#endif
#ifndef __int64
#define __int64 long long          /* "unsigned __int64" too */
#endif

/* ---- names that only differ ---- */
#define _stricmp   strcasecmp
#define _strnicmp  strncasecmp
#define _wcsicmp   wcscasecmp
#define _wcsnicmp  wcsncasecmp
#define _strdup    strdup
#define _wcsdup    wcsdup
#define _fileno    fileno
#define _dup2      compat_dup2      /* below: MSVC's returns 0 */
#define _strtoui64 strtoull
#define _strtoi64  strtoll
#define _fseeki64  fseeko
#define _ftelli64  ftello
#define strtok_s   strtok_r
#define _get_osfhandle(fd) ((intptr_t)(fd))

/* MSVC's _dup2 gives 0 on success, POSIX dup2 the new descriptor (2 for
 * stderr): every log the game wrote itself (launcher, Steam) began with
 * "[LOG] stderr not captured: _dup2 failed" although it was (session 12). */
static inline int compat_dup2(int from, int to)
{
    return dup2(from, to) < 0 ? -1 : 0;
}

/* ---- stdio opens: the game builds its paths with '\' (code shared with
 * Windows, where either separator works), so '\' becomes '/' first. C only:
 * C++'s <cstdio> names ::fopen (no C++ game file builds on Linux yet). ---- */
static inline const char *compat_path(const char *in, char *buf, size_t n)
{
    snprintf(buf, n, "%s", in);
    for (char *c = buf; *c; c++)
        if (*c == '\\')
            *c = '/';
    return buf;
}
static inline FILE *compat_fopen(const char *path, const char *mode)
{
    char p[4096];
    return fopen(path ? compat_path(path, p, sizeof p) : path, mode);
}
static inline FILE *compat_freopen(const char *path, const char *mode, FILE *s)
{
    char p[4096];
    return freopen(path ? compat_path(path, p, sizeof p) : path, mode, s);
}
#ifndef __cplusplus
#define fopen(path, mode)       compat_fopen((path), (mode))
#define freopen(path, mode, s)  compat_freopen((path), (mode), (s))
#endif
#define _fsopen(path, mode, share) compat_fopen((path), (mode))

/* The length vsnprintf would write (MSVC's _vscprintf). */
static inline int _vscprintf(const char *fmt, va_list ap)
{
    va_list c;
    int n;
    va_copy(c, ap);
    n = vsnprintf(NULL, 0, fmt, c);
    va_end(c);
    return n;
}

/* ---- printf family: MSVC's take the buffer size first ---- */
#define sprintf_s(buf, n, ...)            snprintf((buf), (n), __VA_ARGS__)
#define vsprintf_s(buf, n, fmt, ap)       vsnprintf((buf), (n), (fmt), (ap))
#define _snprintf_s(buf, n, cnt, ...)     snprintf((buf), (n), __VA_ARGS__)
#define swprintf_s(buf, n, ...)           swprintf((buf), (n), __VA_ARGS__)

/* ---- copies: truncate rather than overflow (MSVC would fail the call) ---- */
static inline errno_t strcpy_s(char *d, size_t n, const char *s)
{
    if (!d || !n) return EINVAL;
    if (!s) { d[0] = 0; return EINVAL; }
    size_t l = strlen(s);
    if (l >= n) { d[0] = 0; return ERANGE; }
    memcpy(d, s, l + 1);
    return 0;
}
static inline errno_t strncpy_s(char *d, size_t n, const char *s, size_t count)
{
    if (!d || !n) return EINVAL;
    if (!s) { d[0] = 0; return EINVAL; }
    size_t l = strnlen(s, count == _TRUNCATE ? n - 1 : count);
    if (l >= n) {
        if (count != _TRUNCATE) { d[0] = 0; return ERANGE; }
        l = n - 1;
    }
    memcpy(d, s, l);
    d[l] = 0;
    return 0;
}
static inline errno_t strcat_s(char *d, size_t n, const char *s)
{
    if (!d || !n || !s) return EINVAL;
    size_t dl = strnlen(d, n);
    if (dl >= n) return EINVAL;
    return strcpy_s(d + dl, n - dl, s);
}
static inline errno_t strncat_s(char *d, size_t n, const char *s, size_t count)
{
    if (!d || !n || !s) return EINVAL;
    size_t dl = strnlen(d, n);
    if (dl >= n) return EINVAL;
    return strncpy_s(d + dl, n - dl, s, count);
}
static inline errno_t wcscpy_s(wchar_t *d, size_t n, const wchar_t *s)
{
    if (!d || !n) return EINVAL;
    if (!s) { d[0] = 0; return EINVAL; }
    size_t l = wcslen(s);
    if (l >= n) { d[0] = 0; return ERANGE; }
    wmemcpy(d, s, l + 1);
    return 0;
}
static inline errno_t wcsncpy_s(wchar_t *d, size_t n, const wchar_t *s, size_t count)
{
    if (!d || !n) return EINVAL;
    if (!s) { d[0] = 0; return EINVAL; }
    size_t l = wcsnlen(s, count == _TRUNCATE ? n - 1 : count);
    if (l >= n) {
        if (count != _TRUNCATE) { d[0] = 0; return ERANGE; }
        l = n - 1;
    }
    wmemcpy(d, s, l);
    d[l] = 0;
    return 0;
}
static inline errno_t wcscat_s(wchar_t *d, size_t n, const wchar_t *s)
{
    if (!d || !n || !s) return EINVAL;
    size_t dl = wcsnlen(d, n);
    if (dl >= n) return EINVAL;
    return wcscpy_s(d + dl, n - dl, s);
}
static inline errno_t _strupr_s(char *s, size_t n)
{
    for (size_t i = 0; s && i < n && s[i]; i++) s[i] = (char)toupper((unsigned char)s[i]);
    return 0;
}
static inline errno_t _strlwr_s(char *s, size_t n)
{
    for (size_t i = 0; s && i < n && s[i]; i++) s[i] = (char)tolower((unsigned char)s[i]);
    return 0;
}
static inline char *_strlwr(char *s)
{
    for (char *p = s; p && *p; p++) *p = (char)tolower((unsigned char)*p);
    return s;
}
static inline char *_strupr(char *s)
{
    for (char *p = s; p && *p; p++) *p = (char)toupper((unsigned char)*p);
    return s;
}
/* _putenv("NAME=value"); "NAME=" removes it (MSVC) */
static inline int _putenv(const char *kv)
{
    const char *eq = kv ? strchr(kv, '=') : NULL;
    char name[256];
    size_t n;
    if (!eq || (n = (size_t)(eq - kv)) >= sizeof name) return -1;
    memcpy(name, kv, n);
    name[n] = 0;
    return eq[1] ? setenv(name, eq + 1, 1) : unsetenv(name);
}

/* ---- files, environment, time ---- */
/* compat_fopen by name: the fopen macro is C's only (the F2 menu's C++ files
 * open their '\' paths through these too). */
static inline errno_t fopen_s(FILE **f, const char *path, const char *mode)
{
    if (!f) return EINVAL;
    *f = compat_fopen(path, mode);
    return *f ? 0 : errno;
}
static inline errno_t freopen_s(FILE **f, const char *path, const char *mode, FILE *stream)
{
    /* "NUL" is Windows' null device */
    if (path && strcmp(path, "NUL") == 0) path = "/dev/null";
    FILE *r = compat_freopen(path, mode, stream);
    if (f) *f = r;
    return r ? 0 : errno;
}
errno_t _wfopen_s(FILE **f, const wchar_t *path, const wchar_t *mode);  /* compat_msvc.c */
static inline errno_t _putenv_s(const char *name, const char *value)
{
    /* MSVC: an empty value removes the variable */
    if (!value || !value[0]) return unsetenv(name) ? errno : 0;
    return setenv(name, value, 1) ? errno : 0;
}
static inline errno_t localtime_s(struct tm *out, const time_t *t)
{
    return localtime_r(t, out) ? 0 : EINVAL;
}
static inline errno_t gmtime_s(struct tm *out, const time_t *t)
{
    return gmtime_r(t, out) ? 0 : EINVAL;
}
/* rand_s: the system's random numbers (MSVC's comes from RtlGenRandom;
 * src/net_xnet.c's peer ids; to-do 390; <sys/random.h> above) */
static inline errno_t rand_s(unsigned int *v)
{
    if (!v) return EINVAL;
    return getrandom(v, sizeof *v, 0) == (ssize_t)sizeof *v ? 0 : EINVAL;
}

/* scanf_s: a size (unsigned) follows each %s / %c / %[ pointer. */
int compat_sscanf_s(const char *str, const char *fmt, ...);
int compat_fscanf_s(FILE *f, const char *fmt, ...);
#define sscanf_s compat_sscanf_s
#define fscanf_s compat_fscanf_s

/* wchar_t (32-bit here) <-> UTF-8, for the few wide host paths. */
size_t compat_wcs_to_utf8(const wchar_t *w, char *out, size_t out_size);

/* ---- process ---- */
/* MSVC's argument globals; main() sets them on POSIX (compat_msvc.c). */
extern int __argc;
extern char **__argv;
#ifndef _O_BINARY
#define _O_BINARY 0x8000
#define _O_TEXT   0x4000
#endif
#define _setmode(fd, mode) ((void)(fd), (void)(mode), 0)   /* no text mode on POSIX */
/* The game's wide message boxes (L"..." is wchar_t here): to stderr / the log
 * until the SDL3 message box (piece N3.11). Returns IDOK, or IDNO for a
 * yes / no question, so nothing destructive is chosen unseen. */
int MessageBoxW(void *hwnd, const wchar_t *text, const wchar_t *title, unsigned type);

/* ---- CPU ---- */
static inline void compat_cpuid(int r[4], int leaf)
{
    unsigned a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(leaf), "c"(0));
    r[0] = (int)a; r[1] = (int)b; r[2] = (int)c; r[3] = (int)d;
}
#define __cpuid(r, leaf) compat_cpuid((r), (leaf))

#ifdef __cplusplus
}
#endif

#endif /* !_WIN32 */
#endif /* CONKER_COMPAT_MSVC_H */
