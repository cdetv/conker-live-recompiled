/* disk_full.c -- the drive with the save folder is full: say so (to-do 560).
 *
 * The game copies its sound banks to the Xbox's cache drive (Cache\ in the
 * save folder, up to ~380 MB) while it loads, and waits for good for a copy
 * whose write failed: with a full drive it stayed on "loading" without a word.
 * The toolkit asks here (g_xbox_disk_full, kernel_file.c) before it tells the
 * game that a write, a longer file or a new file failed for want of room: a box
 * says it, Retry does the same write again (the game never knew), Cancel ends
 * the game. The write waits meanwhile, so nothing of a save is lost either.
 * Any thread of the game's; one box at a time. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "disk_full.h"
#include "ui_text.h"
#ifndef _WIN32
#include "gpu_check.h"
#endif

extern int (*g_xbox_disk_full)(const char *doing, unsigned long long bytes);
#ifdef _WIN32
extern void *xbox_FramebufferWindowHandle(void);
extern int  xbox_FramebufferWindowExclusive(void);
extern void xbox_FramebufferWindowSetDisplayMode(int mode);
extern void xbox_InputStopRumble(void);
#endif

static char s_folder[1024];             /* the save folder, UTF-8 */

#ifdef _WIN32
/* A test game's box is shown but never made the active window. */
static LRESULT CALLBACK no_focus(int code, WPARAM w, LPARAM l)
{
    return code == HCBT_ACTIVATE ? 1 : CallNextHookEx(NULL, code, w, l);
}
#endif

/* 1 = try again, 0 = close the game. */
static int ask(const char *text)
{
#ifdef _WIN32
    static WCHAR w[4096];
    const char *pipe = getenv("RECOMP_CMD_PIPE");
    /* A test game (a command pipe of its own) never takes the focus. */
    int test = pipe && *pipe && strcmp(pipe, "conker-console") && strncmp(pipe, "berri-play-", 11);
    int exclusive = xbox_FramebufferWindowExclusive();
    HHOOK hook;
    int answer;

    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, w, (int)(sizeof w / sizeof *w)))
        return 0;
    if (exclusive)                      /* no box shows over exclusive full screen */
        xbox_FramebufferWindowSetDisplayMode(1);
    hook = test ? SetWindowsHookExW(WH_CBT, no_focus, NULL, GetCurrentThreadId()) : NULL;
    /* The game's window owns it: it comes up on the game's screen, above it. */
    answer = MessageBoxW((HWND)xbox_FramebufferWindowHandle(), w, L"Conker: Live & Recompiled",
                         MB_RETRYCANCEL | MB_ICONWARNING | (test ? 0 : MB_SETFOREGROUND));
    if (hook)
        UnhookWindowsHookEx(hook);
    if (exclusive)
        xbox_FramebufferWindowSetDisplayMode(2);
    return answer == IDRETRY;
#else
    const char *code = ui_text_wanted();
    int answer = gpu_check_ask(text, ui_text_in(code, N_("Try again")), ui_text_in(code, N_("Cancel")));

    if (answer < 0) {                   /* no box could be shown: look again until there is room */
        Sleep(2000);
        return 1;
    }
    return answer == 0;
#endif
}

static int on_disk_full(const char *doing, unsigned long long bytes)
{
    static SRWLOCK lock = SRWLOCK_INIT;
    static volatile LONG answers;
    LONG seen = answers;
    char text[2048];

    AcquireSRWLockExclusive(&lock);
    if (answers != seen) {              /* another thread's box was answered while this one waited */
        ReleaseSRWLockExclusive(&lock);
        return 1;
    }
    fprintf(stderr, "[DISK] the drive is full (%s, %llu bytes): %s\n", doing, bytes, s_folder);
    fflush(stderr);
    snprintf(text, sizeof text,
             ui_text_in(ui_text_wanted(),
                        N_("The drive with your save folder is full:\n%s\n\nThe game needs room there for its "
                           "files, so it is waiting. Free up some space (1 GB is plenty), then try again: the "
                           "game goes on where it stopped.\n\nIf you cancel, the game closes and everything "
                           "since your last save is lost.")),
             s_folder);
    if (!ask(text)) {
        fprintf(stderr, "[EXIT] closed at the full drive message\n");
        fflush(stderr);
#ifdef _WIN32
        xbox_InputStopRumble();
        TerminateProcess(GetCurrentProcess(), 0);   /* as the window's X button (fb_present.c) */
#else
        ExitProcess(0);
#endif
    }
    fprintf(stderr, "[DISK] trying again\n");
    fflush(stderr);
    InterlockedIncrement(&answers);
    ReleaseSRWLockExclusive(&lock);
    return 1;
}

void disk_full_init(const char *save_dir)
{
    snprintf(s_folder, sizeof s_folder, "%s", save_dir ? save_dir : "");
    g_xbox_disk_full = on_disk_full;
}
