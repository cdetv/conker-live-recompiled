/**
 * Mouse in menus (to-do 40, SPEC 10.1; menu_mouse.cpp): the pointer over the
 * game's own menus while keyboard and mouse are on, its clicks, wheel and
 * drags turned into the game's own button presses, and the arrows of ours
 * drawn over the main menu. Called from overlay.cpp only.
 */
#ifndef CONKER_MENU_MOUSE_H
#define CONKER_MENU_MOUSE_H

#include <windows.h>

/* Window thread, from the overlay's message hook: every message while the
 * hook is in charge. x, y = a mouse message's position in back-buffer
 * pixels; touch = a touchscreen made it (to-do 270: no pointer for it
 * unless touch_cursor = 1). Nonzero = taken (*result set). */
int menu_mouse_message(HWND hwnd, UINT m, WPARAM w, LPARAM l, float x, float y,
                       int touch, LRESULT *result);

/* Executor thread, once a present, before the keyboard and mouse are handed
 * out: blocked = a menu of ours, the pause key or photo mode has the input.
 * Returns nonzero while something of ours is to be drawn (menu_mouse_draw). */
int menu_mouse_frame(unsigned w, unsigned h, int blocked);
/* The pointer is the menus' now: the mouse is not the game's (keys only). */
int menu_mouse_on(void);
/* Inside the overlay's ImGui frame: the arrows. */
void menu_mouse_draw(unsigned w, unsigned h);
/* To-do 545: the splotch of the HUD's colour beside its row on the multiplayer Options' list (no mouse needed). */
int  menu_mouse_splotch_up(void);
void menu_mouse_splotch_draw(unsigned w, unsigned h);
/* A controller button was pressed: the pointer hides until the mouse moves. */
void menu_mouse_pad_used(void);
/* The last press or move was a controller's (not a key, the mouse or a touch). */
int menu_mouse_pad_last(void);
/* To-do 377: 1 while the menus' pointer shows, with where it is (back-buffer px; overlay thread). */
int menu_mouse_pointer(float *x, float *y);
/* Window thread, from the overlay's message hook while no menu of ours has
 * the keys: the profile name keyboard (step 5d) takes typing keys (letters
 * and every key that makes a character, Backspace, Enter, Esc, left / right)
 * while it is up, and their repeats until let go. Nonzero = taken. */
int menu_mouse_name_key(HWND hwnd, UINT m, WPARAM w, LPARAM l);

/* overlay.cpp: the quit question, as Esc on the main menu's boards. C linkage:
 * menu_layout.c's Exit board opens it too (to-do 322). */
extern "C" void overlay_open_quit(void);
/* overlay.cpp: a bold italic serif for our Back (to-do 291), NULL if Windows
 * has none. */
struct ImFont;
ImFont *overlay_title_font(void);

#endif
