/* Native Linux build, the F2 / F3 menu's C++ files only (CONKER_UI_DXVK, root
 * CMakeLists.txt; piece N3.10): the Win32 window, pointer, COM, thread and
 * wide-path calls src/overlay.cpp, menu_mouse.cpp and ui_text.cpp make,
 * answered by src/compat/winui_posix.cpp over the toolkit's SDL3 window
 * (video/fb_present_sdl3.c, "Win32 calls of a host overlay"), so those files
 * stay as they are on Windows. Included by the <windows.h> stand-in.
 *
 * C++ declarations, not extern "C": the wide calls take DXVK's WCHAR (a 32-bit
 * wchar_t here) and must not meet the toolkit's 16-bit C functions of the
 * same names; the rest follow for one rule. Never seen on Windows. */
#ifndef CONKER_WINUI_POSIX_H
#define CONKER_WINUI_POSIX_H
#if defined(__cplusplus) && !defined(_WIN32)

#include <stddef.h>
#include <stdint.h>

/* ---- window messages' and calls' constants ---- */
#define WA_INACTIVE                  0
#define WA_ACTIVE                    1
#define WA_CLICKACTIVE               2
#define SIZE_RESTORED                0
#define SIZE_MINIMIZED               1
#define SIZE_MAXIMIZED               2
#define HTCLIENT                     1
#define MAPVK_VK_TO_VSC              0
#define MAPVK_VSC_TO_VK              1
#define MAPVK_VK_TO_CHAR             2
#ifndef MAKEINTRESOURCEA
#define MAKEINTRESOURCEA(i)          ((LPSTR)(uintptr_t)(WORD)(i))
#endif
#define IDC_ARROW                    MAKEINTRESOURCEA(32512)
#define IDC_IBEAM                    MAKEINTRESOURCEA(32513)
#define IDC_WAIT                     MAKEINTRESOURCEA(32514)
#define IDC_CROSS                    MAKEINTRESOURCEA(32515)
#define IDC_SIZENWSE                 MAKEINTRESOURCEA(32642)
#define IDC_SIZENESW                 MAKEINTRESOURCEA(32643)
#define IDC_SIZEWE                   MAKEINTRESOURCEA(32644)
#define IDC_SIZENS                   MAKEINTRESOURCEA(32645)
#define IDC_SIZEALL                  MAKEINTRESOURCEA(32646)
#define IDC_NO                       MAKEINTRESOURCEA(32648)
#define IDC_HAND                     MAKEINTRESOURCEA(32649)
#define THREAD_QUERY_LIMITED_INFORMATION 0x0800
#define COINIT_MULTITHREADED         0x0
#define COINIT_APARTMENTTHREADED     0x2
#define COINIT_DISABLE_OLE1DDE       0x4

typedef intptr_t (*FARPROC)(void);

/* ---- the game window (the SDL window; hwnd is its SDL_Window *) ---- */
BOOL    PostMessageA(HWND hwnd, UINT msg, WPARAM w, LPARAM l);
HCURSOR LoadCursorA(HINSTANCE inst, LPCSTR id);   /* the id itself */
HCURSOR SetCursor(HCURSOR cursor);                /* NULL hides it */
BOOL    ClipCursor(const RECT *screen);           /* NULL lets it go */
BOOL    GetClipCursor(RECT *screen);
HWND    GetForegroundWindow(void);                /* the game window while it has the focus */
BOOL    GetClientRect(HWND hwnd, RECT *r);
int     MapWindowPoints(HWND from, HWND to, POINT *pts, UINT n);
BOOL    ClientToScreen(HWND hwnd, POINT *p);
BOOL    ScreenToClient(HWND hwnd, POINT *p);
BOOL    GetCursorPos(POINT *p);
BOOL    SetCursorPos(int x, int y);
BOOL    PtInRect(const RECT *r, POINT p);
HWND    SetCapture(HWND hwnd);                    /* SDL holds the mouse while a button is down */
BOOL    ReleaseCapture(void);
LONG    GetMessageTime(void);
FARPROC GetProcAddress(HMODULE module, LPCSTR name);   /* NULL: no Windows DLLs here */
UINT    MapVirtualKeyA(UINT code, UINT type);
int     ToUnicode(UINT vk, UINT scan, const BYTE *keys, LPWSTR out, int n, UINT flags);

/* ---- COM: nothing to set up ---- */
HRESULT CoInitializeEx(void *reserved, DWORD flags);
void    CoUninitialize(void);
void    CoTaskMemFree(void *p);

/* ---- another thread's CPU time (the F1 counter's "what limits", Automatic
 * resolution): OpenThread knows the game thread (conker_GameThreadId);
 * cycles are its CPU time in TSC ticks, as __rdtsc counts. ---- */
HANDLE  OpenThread(DWORD access, BOOL inherit, DWORD id);
BOOL    QueryThreadCycleTime(HANDLE thread, ULONG64 *cycles);

/* ---- wide strings (UTF-32 here) and wide paths ('\' or '/'), UTF-8 on disk;
 * CP_ACP is UTF-8 on Linux ---- */
int   MultiByteToWideChar(UINT cp, DWORD flags, LPCSTR mb, int mb_n, LPWSTR w, int w_n);
int   WideCharToMultiByte(UINT cp, DWORD flags, LPCWSTR w, int w_n, LPSTR mb, int mb_n,
                          LPCSTR def, BOOL *used);
DWORD GetFileAttributesW(LPCWSTR path);
BOOL  DeleteFileW(LPCWSTR path);

/* ---- for overlay.cpp's / ui_text.cpp's Linux branches ---- */
/* A wide path as a UTF-8 one with '/'; its length, 0 when it doesn't fit. */
size_t conker_wpath_utf8(const wchar_t *w, char *out, size_t size);
/* 24-bit BGR rows (top first) as a PNG file (src/png_write.c); 0 = written. */
int    conker_png_write_bgr(const char *path, const BYTE *bgr, unsigned w, unsigned h);
/* A PNG as 32-bit RGBA rows (malloc'd), or NULL (SDL_LoadPNG). */
BYTE  *conker_png_read_rgba(const char *path, UINT *w, UINT *h);
/* The font file fontconfig picks for a pattern ("sans-serif:lang=ja",
 * "serif:bold:italic"); 0 = none. */
int    conker_font_file(const char *pattern, char *out, size_t size);
/* Whether that font's field has token: "lang" one of its languages ("ja"),
 * any other field a part of its text ("style", "Italic"). */
int    conker_font_has(const char *pattern, const char *field, const char *token);
/* The folder dialog (blocks until chosen): 1 chosen, 0 cancelled, -1 none. */
int    conker_pick_folder(const char *start, const char *title, char *out, size_t size);

#endif
#endif
