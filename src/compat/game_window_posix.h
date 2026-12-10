/* Native Linux (to-do 390): the toolkit's SDL3 window calls (video/
 * fb_present_sdl3.c) the online play's C files use where Windows code calls
 * its own clipboard and focus functions: the console's roomcode / replycode,
 * the lobby's Copy and Paste Reply, Ctrl+V on the Join keypad, Ctrl+C / V in
 * the lobby. (The F2 menu's C++ files get these through winui_posix.h's Win32
 * names instead; C++ declarations, so C cannot call those.) Without a game
 * window (a headless run) each does nothing and returns 0 / NULL. Text is
 * UTF-8. Never seen on Windows. */
#ifndef CONKER_GAME_WINDOW_POSIX_H
#define CONKER_GAME_WINDOW_POSIX_H
#if !defined(_WIN32)
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The clipboard. Set: 1 = set (or asked of the window thread), 0 = no window.
 * Get: 1 = text got (cut to n - 1 bytes), 0 = no window, empty or no answer
 * within 500 ms. */
int   xbox_FramebufferWindowSetClipboard(const char *utf8);
int   xbox_FramebufferWindowGetClipboard(char *buf, size_t n);
/* The game window (NULL: none) and whether it has the keyboard focus. */
void *xbox_FramebufferWindowHandle(void);
int   xbox_FramebufferWindowFocus(void *hwnd);
#ifdef __cplusplus
}
#endif
#endif
#endif
