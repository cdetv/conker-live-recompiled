/* The cheat menu in the game's style (to-do 355, docs/game-style-menus.md; SPEC 10.3):
 * a game-style page (game_page.h) in the top left corner, the description line at its
 * top, Enter Cheat and an Off \ On row per unlocked cheat under it; Enter Cheat opens an
 * on-screen keyboard of letters in the same place. cheat_menu.c. */
#ifndef CHEAT_MENU_H
#define CHEAT_MENU_H

#ifdef __cplusplus
extern "C" {
#endif

/* Any thread: opens it (0 when the cheats are locked or another menu of ours is up).
 * `from` names the way in for the log. */
int  cheat_menu_open(const char *from);
/* Overlay thread: in place of a menu of ours that gives way to it (the Debug menu's
 * button) or of the page that is up (the Back + Start list's Cheats row). */
int  cheat_menu_open_over(const char *from);
/* The same, straight at its Spawn page (to-do 61; the console's `spawn menu`). */
int  cheat_menu_open_spawn(const char *from);
/* Any thread: it is the page up. */
int  cheat_menu_up(void);
/* Any thread: closes it if it is up. */
void cheat_menu_close(void);

#ifdef __cplusplus
}
#endif

#endif /* CHEAT_MENU_H */
