/* The server browser's pages (to-do 367; src/server_browser.cpp): the Servers page (the public games, a pick
 * joins, a password box first when the game has one), opened from the Online menu, and the Server Name and Password
 * keyboards of Configure Game's Server part (online_menus.c; to-do 367 round 3, the Host Game page went). */
#ifndef SERVER_BROWSER_H
#define SERVER_BROWSER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Any thread: open the page (0 = another menu of ours is up). quick 1 = Quick Match (to-do 240): the page joins the
 * best public game by itself, and stays as the Servers page when there is none. */
int server_browser_open_list(int quick);
/* To-do 367 round 4: the same page on the game's Join page (online_menus.c pressed Join for it): drawn on the Join
 * page's pane, B the Join page's own way back to the Online menu, a refused join stays on the Join page. */
int server_browser_open_list_join(int quick);
/* Any thread: the Servers page is up and was opened on the Join page. */
int server_browser_on_join(void);
/* Configure Game's Server Name row (to-do 367 round 3): the name keyboard (Done: online_menus_name_typed). */
int server_browser_open_name(void);
/* X Configure's Password row (to-do 367): the password keyboard over Configure (Done: online_menus_password_typed). */
int server_browser_open_password(void);
/* Configure Game's Presets, Save Current Settings (to-do 512): the name keyboard (Done: online_menus_preset_typed). */
int server_browser_open_preset(void);
/* Any thread: one of our pages is up. */
int server_browser_up(void);
/* The console (tests, --debug): text into the keyboard that is up (the characters taken; -1 = none up) and its
 * Done; the Servers page's rows as text; pick row n (0 first) as A would (1 = asked). */
int server_browser_type(const char *text);
int server_browser_enter(void);
int server_browser_info(char *out, size_t n);
int server_browser_pick(int row);
/* The game thread, every frame (online_menus_tick): the list stops being fetched once the page is gone. */
void server_browser_tick(void);

#ifdef __cplusplus
}
#endif

#endif
