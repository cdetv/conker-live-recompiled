/* Native Linux build, piece N3.10: the Win32 calls the F2 / F3 menu's C++
 * files make (src/compat/posix/winui_posix.h says which and why), over the
 * toolkit's SDL3 window (video/fb_present_sdl3.c, "Win32 calls of a host
 * overlay"), /proc and fontconfig. Built with the GPU renderer only, as the
 * menu (root CMakeLists.txt); never on Windows. */
#if !defined(_WIN32)

#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>

#include <errno.h>
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <x86intrin.h>

#include <SDL3/SDL.h>

#ifndef ERROR_NO_UNICODE_TRANSLATION
#define ERROR_NO_UNICODE_TRANSLATION 1113u
#endif
#ifndef ERROR_BAD_PATHNAME
#define ERROR_BAD_PATHNAME 161
#endif

extern "C" {
#include "png_write.h"

extern char **environ;

/* fb_present_sdl3.c */
void *xbox_FramebufferWindowHandle(void);
int   xbox_FramebufferWindowPost(void *hwnd, unsigned msg, uintptr_t w, intptr_t l);
void  xbox_FramebufferWindowSetCursor(int idc);
void  xbox_FramebufferWindowClip(int on, int x, int y, int w, int h);
void  xbox_FramebufferWindowWarp(int x, int y);
int   xbox_FramebufferWindowOrigin(void *hwnd, int *x, int *y);
int   xbox_FramebufferWindowCursorPos(int *x, int *y);
int   xbox_FramebufferWindowClientSize(void *hwnd, int *w, int *h);
int   xbox_FramebufferWindowFocus(void *hwnd);
int   xbox_FramebufferWindowPickFolder(const char *start, const char *title,
                                       char *out, size_t size);
/* recomp_manual.c */
unsigned long conker_GameThreadId(void);
long conker_GameThreadKernelId(void);
}

/* ---- the game window ------------------------------------------------------ */

static HWND game_window(HWND hwnd)
{
    void *w = xbox_FramebufferWindowHandle();
    return w && (!hwnd || hwnd == (HWND)w) ? (HWND)w : NULL;
}

BOOL PostMessageA(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    if (!hwnd || !xbox_FramebufferWindowPost(hwnd, msg, (uintptr_t)w, (intptr_t)l)) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TRUE;
}

HCURSOR LoadCursorA(HINSTANCE inst, LPCSTR id)
{
    (void)inst;
    return (HCURSOR)id;             /* MAKEINTRESOURCE ids: the shape itself */
}

static HCURSOR s_cursor;

HCURSOR SetCursor(HCURSOR cursor)
{
    HCURSOR was = s_cursor;
    s_cursor = cursor;
    xbox_FramebufferWindowSetCursor((int)(uintptr_t)cursor);
    return was;
}

/* The clip as last set, in screen pixels (GetClipCursor). */
static pthread_mutex_t s_clip_lock = PTHREAD_MUTEX_INITIALIZER;
static bool s_clipped;
static RECT s_clip;

BOOL ClipCursor(const RECT *screen)
{
    int ox = 0, oy = 0;
    HWND h = game_window(NULL);

    pthread_mutex_lock(&s_clip_lock);
    s_clipped = screen != NULL;
    if (screen)
        s_clip = *screen;
    pthread_mutex_unlock(&s_clip_lock);
    if (!h)
        return screen == NULL;
    if (!screen) {
        xbox_FramebufferWindowClip(0, 0, 0, 0, 0);
        return TRUE;
    }
    xbox_FramebufferWindowOrigin(h, &ox, &oy);
    xbox_FramebufferWindowClip(1, screen->left - ox, screen->top - oy,
                               screen->right - screen->left, screen->bottom - screen->top);
    return TRUE;
}

/* Unclipped: Windows answers the whole desktop; here a rectangle no window
 * fills (menu_mouse.cpp compares it with the picture's). */
BOOL GetClipCursor(RECT *screen)
{
    if (!screen)
        return FALSE;
    pthread_mutex_lock(&s_clip_lock);
    if (s_clipped) {
        *screen = s_clip;
    } else {
        screen->left = screen->top = -32768;
        screen->right = screen->bottom = 32767;
    }
    pthread_mutex_unlock(&s_clip_lock);
    return TRUE;
}

HWND GetForegroundWindow(void)
{
    HWND h = game_window(NULL);
    return h && xbox_FramebufferWindowFocus(h) ? h : NULL;
}

BOOL GetClientRect(HWND hwnd, RECT *r)
{
    int w = 0, h = 0;
    if (!r || !game_window(hwnd) || !xbox_FramebufferWindowClientSize(hwnd, &w, &h))
        return FALSE;
    r->left = r->top = 0;
    r->right = w;
    r->bottom = h;
    return TRUE;
}

/* Client <-> screen of the game window only (the only window there is). */
int MapWindowPoints(HWND from, HWND to, POINT *pts, UINT n)
{
    int ox = 0, oy = 0, sign;
    HWND win = from ? from : to;

    if (!pts || (from && to) || !game_window(win) || !xbox_FramebufferWindowOrigin(win, &ox, &oy))
        return 0;
    sign = from ? 1 : -1;
    for (UINT i = 0; i < n; i++) {
        pts[i].x += sign * ox;
        pts[i].y += sign * oy;
    }
    return (int)(((unsigned)(sign * oy) & 0xFFFF) << 16 | ((unsigned)(sign * ox) & 0xFFFF));
}

BOOL ClientToScreen(HWND hwnd, POINT *p)
{
    int ox, oy;
    if (!p || !game_window(hwnd) || !xbox_FramebufferWindowOrigin(hwnd, &ox, &oy))
        return FALSE;
    p->x += ox;
    p->y += oy;
    return TRUE;
}

BOOL ScreenToClient(HWND hwnd, POINT *p)
{
    int ox, oy;
    if (!p || !game_window(hwnd) || !xbox_FramebufferWindowOrigin(hwnd, &ox, &oy))
        return FALSE;
    p->x -= ox;
    p->y -= oy;
    return TRUE;
}

BOOL GetCursorPos(POINT *p)
{
    int x, y;
    if (!p || !xbox_FramebufferWindowCursorPos(&x, &y))
        return FALSE;
    p->x = x;
    p->y = y;
    return TRUE;
}

BOOL SetCursorPos(int x, int y)
{
    int ox, oy;
    HWND h = game_window(NULL);
    if (!h || !xbox_FramebufferWindowOrigin(h, &ox, &oy))
        return FALSE;
    xbox_FramebufferWindowWarp(x - ox, y - oy);
    return TRUE;
}

BOOL PtInRect(const RECT *r, POINT p)
{
    return r && p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom;
}

/* SDL keeps the mouse to the window while a button is held (its auto
 * capture), which is what the menu's SetCapture is for. */
static HWND s_capture;

HWND SetCapture(HWND hwnd)
{
    HWND was = s_capture;
    s_capture = hwnd;
    return was;
}

BOOL ReleaseCapture(void)
{
    s_capture = NULL;
    return TRUE;
}

LONG GetMessageTime(void)
{
    return (LONG)GetTickCount();
}

FARPROC GetProcAddress(HMODULE module, LPCSTR name)
{
    (void)module;
    (void)name;
    return NULL;
}

/* The unshifted character a key types, on a US layout (letters capitals as
 * Windows gives them); 0 = none. The SDL window sends typed text as WM_CHAR
 * itself; this only tells keys that type from keys that don't. */
UINT MapVirtualKeyA(UINT code, UINT type)
{
    if (type == MAPVK_VK_TO_VSC)
        return code == VK_SPACE ? 0x39u : 0u;
    if (type != MAPVK_VK_TO_CHAR)
        return 0;
    if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9'))
        return code;
    if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9)
        return '0' + (code - VK_NUMPAD0);
    switch (code) {
    case VK_SPACE:      return ' ';
    case VK_RETURN:     return '\r';
    case VK_BACK:       return '\b';
    case VK_TAB:        return '\t';
    case VK_ESCAPE:     return 0x1B;
    case VK_MULTIPLY:   return '*';
    case VK_ADD:        return '+';
    case VK_SUBTRACT:   return '-';
    case VK_DECIMAL:    return '.';
    case VK_DIVIDE:     return '/';
    case VK_OEM_1:      return ';';
    case VK_OEM_PLUS:   return '=';
    case VK_OEM_COMMA:  return ',';
    case VK_OEM_MINUS:  return '-';
    case VK_OEM_PERIOD: return '.';
    case VK_OEM_2:      return '/';
    case VK_OEM_3:      return '`';
    case VK_OEM_4:      return '[';
    case VK_OEM_5:      return '\\';
    case VK_OEM_6:      return ']';
    case VK_OEM_7:      return '\'';
    case VK_OEM_102:    return '\\';
    default:            return 0;
    }
}

/* No dead-key state to clear here: SDL's text input comes composed. */
int ToUnicode(UINT vk, UINT scan, const BYTE *keys, LPWSTR out, int n, UINT flags)
{
    (void)vk; (void)scan; (void)keys; (void)out; (void)n; (void)flags;
    return 0;
}

/* ---- COM ------------------------------------------------------------------ */

HRESULT CoInitializeEx(void *reserved, DWORD flags)
{
    (void)reserved;
    (void)flags;
    return S_OK;
}

void CoUninitialize(void)
{
}

void CoTaskMemFree(void *p)
{
    free(p);
}

/* ---- another thread's CPU time ------------------------------------------- */

/* A thread handle that is no toolkit object: the kernel's thread id with a
 * tag (the toolkit's CloseHandle refuses it harmlessly). */
#define THREAD_REF_TAG (1ull << 40)

HANDLE OpenThread(DWORD access, BOOL inherit, DWORD id)
{
    long k;
    (void)access;
    (void)inherit;
    if (id && id == (DWORD)conker_GameThreadId() && (k = conker_GameThreadKernelId()) > 0)
        return (HANDLE)(uintptr_t)(THREAD_REF_TAG | (unsigned long long)k);
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

/* TSC ticks per nanosecond, measured once (5 ms). */
static double tsc_per_ns(void)
{
    static double rate;
    if (rate <= 0.0) {
        struct timespec a, b, nap = { 0, 5000000 };
        unsigned long long t0, t1;
        double ns;
        clock_gettime(CLOCK_MONOTONIC, &a);
        t0 = __rdtsc();
        nanosleep(&nap, NULL);
        t1 = __rdtsc();
        clock_gettime(CLOCK_MONOTONIC, &b);
        ns = (double)(b.tv_sec - a.tv_sec) * 1e9 + (double)(b.tv_nsec - a.tv_nsec);
        rate = ns > 0.0 ? (double)(t1 - t0) / ns : 1.0;
    }
    return rate;
}

BOOL QueryThreadCycleTime(HANDLE thread, ULONG64 *cycles)
{
    uintptr_t v = (uintptr_t)thread;
    clockid_t clk = CLOCK_THREAD_CPUTIME_ID;
    struct timespec ts;

    if (!cycles)
        return FALSE;
    if ((v & ~0xFFFFFFFFull) == THREAD_REF_TAG) {
        /* Another thread's CPU clock by its kernel id (what glibc's
         * pthread_getcpuclockid makes: per thread, scheduler time). */
        pid_t tid = (pid_t)(v & 0xFFFFFFFFu);
        clk = (clockid_t)((~(unsigned)tid << 3) | 6);
    }
    if (clock_gettime(clk, &ts) != 0)
        return FALSE;
    *cycles = (ULONG64)(((double)ts.tv_sec * 1e9 + (double)ts.tv_nsec) * tsc_per_ns());
    return TRUE;
}

/* ---- memory (psapi.h) ----------------------------------------------------- */

BOOL GetProcessMemoryInfo(HANDLE process, PROCESS_MEMORY_COUNTERS *pmc, DWORD size)
{
    unsigned long pages = 0, resident = 0;
    FILE *f;
    (void)process;
    if (!pmc || size < sizeof *pmc)
        return FALSE;
    memset(pmc, 0, sizeof *pmc);
    pmc->cb = sizeof *pmc;
    f = fopen("/proc/self/statm", "r");
    if (!f)
        return FALSE;
    if (fscanf(f, "%lu %lu", &pages, &resident) != 2)
        resident = 0;
    fclose(f);
    pmc->WorkingSetSize = (SIZE_T)resident * (SIZE_T)sysconf(_SC_PAGESIZE);
    pmc->PeakWorkingSetSize = pmc->WorkingSetSize;
    return resident != 0;
}

/* ---- wide strings ------------------------------------------------------------ */

/* One UTF-8 sequence at s[*i] (n bytes in all); false = not valid UTF-8. */
static bool utf8_next(const unsigned char *s, size_t n, size_t *i, unsigned *cp)
{
    unsigned c = s[(*i)++], need, min;
    if (c < 0x80) {
        *cp = c;
        return true;
    }
    if ((c & 0xE0) == 0xC0)      { c &= 0x1F; need = 1; min = 0x80; }
    else if ((c & 0xF0) == 0xE0) { c &= 0x0F; need = 2; min = 0x800; }
    else if ((c & 0xF8) == 0xF0) { c &= 0x07; need = 3; min = 0x10000; }
    else                         return false;
    while (need--) {
        if (*i >= n || (s[*i] & 0xC0) != 0x80)
            return false;
        c = (c << 6) | (s[(*i)++] & 0x3F);
    }
    if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
        return false;
    *cp = c;
    return true;
}

/* CP_ACP and CP_UTF8 are UTF-8 on Linux; any other code page is taken as
 * Latin-1 (its byte is its character). */
int MultiByteToWideChar(UINT cp, DWORD flags, LPCSTR mb, int mb_n, LPWSTR w, int w_n)
{
    const unsigned char *s = (const unsigned char *)mb;
    size_t n, i = 0;
    int out = 0;
    bool utf8 = cp == CP_UTF8 || cp == CP_ACP;

    if (!mb || w_n < 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    n = mb_n < 0 ? strlen(mb) + 1 : (size_t)mb_n;
    while (i < n) {
        unsigned c;
        if (!utf8) {
            c = s[i++];
        } else if (!utf8_next(s, n, &i, &c)) {
            if (flags & MB_ERR_INVALID_CHARS) {
                SetLastError(ERROR_NO_UNICODE_TRANSLATION);
                return 0;
            }
            c = 0xFFFD;
        }
        if (w_n) {
            if (out >= w_n) {
                SetLastError(ERROR_INSUFFICIENT_BUFFER);
                return 0;
            }
            w[out] = (wchar_t)c;
        }
        out++;
    }
    return out;
}

int WideCharToMultiByte(UINT cp, DWORD flags, LPCWSTR w, int w_n, LPSTR mb, int mb_n,
                        LPCSTR def, BOOL *used)
{
    size_t n;
    int out = 0;
    bool utf8 = cp == CP_UTF8 || cp == CP_ACP;

    (void)flags;
    if (used)
        *used = FALSE;
    if (!w || mb_n < 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    n = w_n < 0 ? wcslen(w) + 1 : (size_t)w_n;
    for (size_t i = 0; i < n; i++) {
        unsigned c = (unsigned)w[i];
        unsigned char b[4];
        int k;
        if (!utf8) {
            if (c > 0xFF) {
                c = def && *def ? (unsigned char)*def : '?';
                if (used)
                    *used = TRUE;
            }
            b[0] = (unsigned char)c;
            k = 1;
        } else {
            if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
                c = 0xFFFD;
            if (c < 0x80) {
                b[0] = (unsigned char)c; k = 1;
            } else if (c < 0x800) {
                b[0] = (unsigned char)(0xC0 | (c >> 6));
                b[1] = (unsigned char)(0x80 | (c & 0x3F)); k = 2;
            } else if (c < 0x10000) {
                b[0] = (unsigned char)(0xE0 | (c >> 12));
                b[1] = (unsigned char)(0x80 | ((c >> 6) & 0x3F));
                b[2] = (unsigned char)(0x80 | (c & 0x3F)); k = 3;
            } else {
                b[0] = (unsigned char)(0xF0 | (c >> 18));
                b[1] = (unsigned char)(0x80 | ((c >> 12) & 0x3F));
                b[2] = (unsigned char)(0x80 | ((c >> 6) & 0x3F));
                b[3] = (unsigned char)(0x80 | (c & 0x3F)); k = 4;
            }
        }
        if (mb_n) {
            if (out + k > mb_n) {
                SetLastError(ERROR_INSUFFICIENT_BUFFER);
                return 0;
            }
            memcpy(mb + out, b, (size_t)k);
        }
        out += k;
    }
    return out;
}

size_t conker_wpath_utf8(const wchar_t *w, char *out, size_t size)
{
    int n;
    if (!w || !out || !size || size > 0x7FFFFFFF)
        return 0;
    n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL);
    if (n <= 0) {
        out[0] = '\0';
        return 0;
    }
    for (char *c = out; *c; c++)
        if (*c == '\\')
            *c = '/';
    return (size_t)n - 1;
}

DWORD GetFileAttributesW(LPCWSTR path)
{
    char p[MAX_PATH * 4];
    if (!conker_wpath_utf8(path, p, sizeof p))
        return INVALID_FILE_ATTRIBUTES;
    return GetFileAttributesA(p);
}

BOOL DeleteFileW(LPCWSTR path)
{
    char p[MAX_PATH * 4];
    if (!conker_wpath_utf8(path, p, sizeof p))
        return FALSE;
    return DeleteFileA(p);
}

int SHCreateDirectoryExW(HWND hwnd, LPCWSTR path, const void *sa)
{
    char p[MAX_PATH * 4];
    if (!conker_wpath_utf8(path, p, sizeof p))
        return ERROR_BAD_PATHNAME;
    return SHCreateDirectoryExA(hwnd, p, sa);
}

/* ---- the desktop: open a folder or a link ---------------------------------- */

/* xdg-open on a thread of its own that waits for it (no zombie), as
 * bug_report.c's Linux half does. */
static void *xdg_job(void *arg)
{
    char *what = (char *)arg, *argv[] = { (char *)"xdg-open", what, NULL };
    pid_t pid;
    int st = 0, rc = posix_spawnp(&pid, "xdg-open", NULL, NULL, argv, environ);

    if (rc == 0)
        waitpid(pid, &st, 0);
    fprintf(stderr, "[UI] xdg-open %s: %s\n", what,
            rc ? "not started" : WIFEXITED(st) && !WEXITSTATUS(st) ? "ok" : "failed");
    free(what);
    return NULL;
}

HINSTANCE ShellExecuteW(HWND hwnd, LPCWSTR verb, LPCWSTR file, LPCWSTR params,
                        LPCWSTR dir, int show)
{
    char p[MAX_PATH * 4], *copy;
    pthread_t t;
    (void)hwnd; (void)params; (void)dir; (void)show;

    if ((verb && wcscmp(verb, L"open") != 0) || !file)
        return (HINSTANCE)(uintptr_t)31;            /* SE_ERR_NOASSOC */
    if (wcsstr(file, L"://")) {
        if (WideCharToMultiByte(CP_UTF8, 0, file, -1, p, sizeof p, NULL, NULL) <= 0)
            return (HINSTANCE)(uintptr_t)2;
    } else if (!conker_wpath_utf8(file, p, sizeof p)) {
        return (HINSTANCE)(uintptr_t)2;             /* SE_ERR_FNF */
    }
    copy = strdup(p);
    if (!copy || pthread_create(&t, NULL, xdg_job, copy)) {
        free(copy);
        return (HINSTANCE)(uintptr_t)8;             /* SE_ERR_OOM */
    }
    pthread_detach(t);
    return (HINSTANCE)(uintptr_t)42;                /* started */
}

/* ---- overlay.cpp's Linux branches ------------------------------------------ */

int conker_png_write_bgr(const char *path, const BYTE *bgr, unsigned w, unsigned h)
{
    size_t px = (size_t)w * h, n = 0;
    uint8_t *rgb, *png = NULL;
    FILE *f;
    int rc;

    if (!path || !bgr || !w || !h)
        return -1;
    rgb = (uint8_t *)malloc(px * 3);
    if (!rgb)
        return -1;
    for (size_t i = 0; i < px; i++) {
        rgb[i * 3 + 0] = bgr[i * 3 + 2];
        rgb[i * 3 + 1] = bgr[i * 3 + 1];
        rgb[i * 3 + 2] = bgr[i * 3 + 0];
    }
    rc = png_encode(w, h, 3, rgb, &png, &n);
    free(rgb);
    if (rc != 0)
        return -1;
    f = fopen(path, "wb");
    rc = f && fwrite(png, 1, n, f) == n ? 0 : -1;
    if (f && fclose(f) != 0)
        rc = -1;
    if (rc != 0 && f)
        remove(path);           /* no half-written file */
    free(png);
    return rc;
}

BYTE *conker_png_read_rgba(const char *path, UINT *w, UINT *h)
{
    SDL_Surface *s = path ? SDL_LoadPNG(path) : NULL, *c;
    BYTE *px = NULL;

    if (!s)
        return NULL;
    c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);      /* R, G, B, A in memory */
    SDL_DestroySurface(s);
    if (!c)
        return NULL;
    px = (BYTE *)malloc((size_t)c->w * c->h * 4);
    if (px) {
        for (int y = 0; y < c->h; y++)
            memcpy(px + (size_t)y * c->w * 4, (const BYTE *)c->pixels + (size_t)y * c->pitch,
                   (size_t)c->w * 4);
        *w = (UINT)c->w;
        *h = (UINT)c->h;
    }
    SDL_DestroySurface(c);
    return px;
}

/* One field of fc-match's answer for a pattern ("file", "lang", "style").
 * Run a few times at the menu's start; no fontconfig library to link. */
static size_t fc_field(const char *pattern, const char *field, char *out, size_t size)
{
    char cmd[300];
    FILE *p;
    size_t n;

    if (!pattern || !field || !out || size < 2 || strpbrk(pattern, "'\"`$\\;&|<>")
        || strpbrk(field, "'\"`$\\;&|<>{}% "))
        return 0;
    snprintf(cmd, sizeof cmd, "fc-match -f '%%{%s}' '%s' 2>/dev/null", field, pattern);
    p = popen(cmd, "r");
    if (!p)
        return 0;
    n = fread(out, 1, size - 1, p);
    pclose(p);
    out[n] = '\0';
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r'))
        out[--n] = '\0';
    return n;
}

int conker_font_file(const char *pattern, char *out, size_t size)
{
    return fc_field(pattern, "file", out, size) > 0 && access(out, R_OK) == 0;
}

int conker_font_has(const char *pattern, const char *field, const char *token)
{
    char v[4096];
    size_t t = token ? strlen(token) : 0;

    if (!t || !fc_field(pattern, field, v, sizeof v))
        return 0;
    if (strcmp(field, "lang") == 0) {           /* "aa|af|...|ja|..." */
        for (const char *s = v; *s; ) {
            const char *bar = strchr(s, '|');
            size_t len = bar ? (size_t)(bar - s) : strlen(s);
            if (len == t && strncmp(s, token, t) == 0)
                return 1;
            s += len + (bar ? 1 : 0);
        }
        return 0;
    }
    return strcasestr(v, token) != NULL;
}

int conker_pick_folder(const char *start, const char *title, char *out, size_t size)
{
    char s[MAX_PATH * 4];
    snprintf(s, sizeof s, "%s", start ? start : "");
    for (char *c = s; *c; c++)
        if (*c == '\\')
            *c = '/';
    return xbox_FramebufferWindowPickFolder(s, title, out, size);
}

#endif /* !_WIN32 */
