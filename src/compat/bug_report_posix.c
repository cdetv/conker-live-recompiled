/* Report Bug's window on native Linux (piece N3.11; bug_report.h): what
 * `conker --bug-report --crash | --freeze` shows there instead of
 * bug_report_win.c's Win32 window. A process of its own, as on Windows:
 * main.c starts it when the game crashed or froze, and it outlives the game.
 *
 * Crash, step 2 (open question 7, the user's pick), and a freeze too since
 * session 13: when `conker-launcher` sits next to this program (the release
 * folder), it opens straight on its Report Bug pop-up (`conker-launcher
 * --report-crash | --report-freeze --save-dir <folder>`): Windows' crash or
 * freeze wording, a description, the saves tick box, the same zip (the
 * launcher runs `conker --bug-report --desc-file ... --after-crash |
 * --after-freeze`), Open Folder / Open GitHub Issue (with "keep this window
 * open until the text is pasted": Linux's clipboard ends with the program
 * that set it unless a clipboard manager runs, as in Game Mode); the
 * launcher ends when it is closed. It
 * gets this process's environment as is: Steam's (LD_LIBRARY_PATH, the
 * overlay's LD_PRELOAD, SteamGameId) is what a Steam shortcut gives the
 * launcher anyway, and Game Mode may need it to show the window; only
 * CONKER_LAUNCHER_DIR goes, so the launcher's `conker` is this file.
 *
 * Without the launcher, or when it ends with anything but 0 (no display,
 * not runnable), step 1's SDL message boxes: crash: "Conker crashed. Create
 * a bug report?" (Windows' words) with Yes / No; freeze: Create Report /
 * Close. Yes writes the report zip (bug_report.c, saves included, no
 * description: a message box takes no text), then a second box names the
 * zip and the game's log folder, with Open GitHub Issue (the prefilled page
 * in the browser, its text on the clipboard first, as Windows' button) and
 * Close. Where no message box can be shown (no display: SDL's dummy video, a
 * terminal) the same lines go to stderr and the report is still written for
 * a crash.
 *
 * English only, as bug_report_win.c (its texts are not in the lang files). */
#if !defined(_WIN32)

#include <SDL3/SDL.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "bug_report.h"

/* Windows' report window's (bug_report_win.c; the user, 2026-12-01: "change
 * it to recompiled"). */
#define APP_TITLE "Conker: Live & Recompiled"

extern char **environ;

/* The launcher's Report Bug pop-up for a crash (step 2) or, since session 13
 * (the user: "--report-freeze" wanted), a freeze. 0 = it came up and was
 * closed; -1 = no launcher here, or it did not get that far: the message
 * boxes then. */
static int launcher_window(const char *save_dir, int kind)
{
    static const char drop[] = "CONKER_LAUNCHER_DIR=";
    char dir[PATH_MAX], launcher[PATH_MAX + 32];
    char *args[5], **env, *slash;
    size_t count = 0, i, k = 0;
    ssize_t n;
    pid_t pid;
    int st;

    n = readlink("/proc/self/exe", dir, sizeof dir - 1);
    if (n <= 0)
        return -1;
    dir[n] = '\0';
    slash = strrchr(dir, '/');
    if (!slash)
        return -1;
    *slash = '\0';
    snprintf(launcher, sizeof launcher, "%s/conker-launcher", dir);
    if (access(launcher, X_OK) != 0)
        return -1;

    /* Made before fork: the child only changes folder and starts it. */
    while (environ && environ[count])
        count++;
    env = (char **)calloc(count + 1, sizeof *env);
    if (!env)
        return -1;
    for (i = 0; i < count; i++)
        if (strncmp(environ[i], drop, sizeof drop - 1) != 0)
            env[k++] = environ[i];
    env[k] = NULL;
    args[0] = launcher;
    args[1] = (char *)(kind == BUG_WINDOW_CRASH ? "--report-crash" : "--report-freeze");
    args[2] = (char *)"--save-dir";
    args[3] = (char *)save_dir;
    args[4] = NULL;

    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        /* Its own folder, as a desktop or Steam starts it (it would find
         * its files from anywhere). */
        if (chdir(dir) != 0)
            _exit(127);
        execve(launcher, args, env);
        _exit(127);
    }
    free(env);
    if (pid < 0)
        return -1;
    fprintf(stderr, "[REPORT] the launcher's report window (process %d)\n", (int)pid);
    while (waitpid(pid, &st, 0) < 0)
        if (errno != EINTR)
            return -1;
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0)
        return 0;
    if (WIFEXITED(st))
        fprintf(stderr, "[REPORT] the launcher ended with %d: message boxes instead\n",
                WEXITSTATUS(st));
    else
        fprintf(stderr, "[REPORT] the launcher ended by signal %d: message boxes instead\n",
                WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    return -1;
}

enum { BTN_NO = 0, BTN_YES = 1 };

/* Two buttons (yes is the default, Esc the other); -1 when no box could be
 * shown. */
static int ask(SDL_MessageBoxFlags kind, const char *text, const char *yes, const char *no)
{
    SDL_MessageBoxButtonData b[2];
    SDL_MessageBoxData d;
    int hit = -1;

    memset(b, 0, sizeof b);
    b[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    b[0].buttonID = BTN_YES;
    b[0].text = yes;
    b[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
    b[1].buttonID = BTN_NO;
    b[1].text = no;
    memset(&d, 0, sizeof d);
    d.flags = kind;
    d.title = APP_TITLE;
    d.message = text;
    d.numbuttons = 2;
    d.buttons = b;
    if (!SDL_ShowMessageBox(&d, &hit)) {
        fprintf(stderr, "[REPORT] no message box (%s): %s\n", SDL_GetError(), text);
        return -1;
    }
    return hit;
}

int bug_report_window(const char *save_dir, int kind)
{
    BugReport r;
    char zip[4096], text[8192];
    char *url = NULL, *body = NULL;
    int a;

    if (launcher_window(save_dir, kind) == 0)
        return 0;
    a = ask(SDL_MESSAGEBOX_ERROR,
            kind == BUG_WINDOW_CRASH
                ? "Conker crashed. Create a bug report?"
                : "Conker stopped drawing new pictures. Create a bug report?",
            kind == BUG_WINDOW_CRASH ? "Yes" : "Create Report",
            kind == BUG_WINDOW_CRASH ? "No" : "Close");
    if (a == BTN_NO || (a < 0 && kind != BUG_WINDOW_CRASH))
        return 0;

    memset(&r, 0, sizeof r);
    r.save_dir = save_dir;
    r.include_saves = 1;
    r.origin = kind == BUG_WINDOW_CRASH ? "after a crash" : "in a freeze";
    if (bug_report_write(&r, zip, sizeof zip)) {
        snprintf(text, sizeof text, "The bug report could not be written: %s\n\n"
                 "The game's logs are in %s/logs.", zip, save_dir);
        fprintf(stderr, "[REPORT] %s\n", text);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_TITLE, text, NULL);
        return 1;
    }
    {
        /* The game's paths use Windows' '\' (the file calls turn them into
         * '/'); shown to the player as Linux writes them. */
        char *q;
        for (q = zip; *q; q++)
            if (*q == '\\')
                *q = '/';
    }
    fprintf(stderr, "[REPORT] %s\n", zip);
    /* Line breaks of our own: SDL's X11 box does not wrap (one line ran off
     * a 1280-wide screen). */
    snprintf(text, sizeof text, "The bug report is ready:\n%s\n\n"
             "Attach it to a new issue on GitHub (Open GitHub Issue:\n"
             "the page opens in your browser, its text is on the clipboard).\n"
             "The game's logs are in %s/logs.", zip, save_dir);
    if (ask(SDL_MESSAGEBOX_INFORMATION, text, "Open GitHub Issue", "Close") == BTN_YES
        && bug_report_issue(NULL, zip, &url, &body) == 0) {
        /* The clipboard is SDL video's; on X11 its text lives only as long
         * as this process, so a last box keeps it open until it is pasted. */
        int clip = body && SDL_InitSubSystem(SDL_INIT_VIDEO) && SDL_SetClipboardText(body);
        if (url && !SDL_OpenURL(url))
            fprintf(stderr, "[REPORT] could not open %s (%s)\n", url, SDL_GetError());
        snprintf(text, sizeof text, "%s\n\nAttach %s to the issue.%s",
                 clip ? "The issue's text is on the clipboard: paste it into the page."
                      : "Describe what happened on the page.",
                 zip, clip ? "\n\nClose this box once it is pasted." : "");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, APP_TITLE, text, NULL);
        if (clip)
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    free(url);
    free(body);
    return 0;
}

#endif /* !_WIN32 */
