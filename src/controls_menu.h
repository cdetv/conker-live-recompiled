/**
 * Controls in the Advanced menu (to-do 356; docs/game-style-menus.md sections
 * 10-11; controls_menu.cpp): the Advanced menu's Controls category, drawn
 * inside the Advanced menu's page (advanced_menu.cpp). Overlay thread.
 */
#ifndef CONKER_CONTROLS_MENU_H
#define CONKER_CONTROLS_MENU_H

#ifdef __cplusplus
extern "C" {
#endif

/* The category chosen: its first page (Singleplayer, Multiplayer, Other,
 * Controller Options). */
void controls_menu_open(void);
/* A frame of it, inside the Advanced menu's builder; 0 = backed out of its
 * first page (the Advanced menu's categories again). */
int controls_menu_page(void);
/* Its first page's titles, for the Advanced menu's description of the
 * category (English, N_; NULL past the last). */
const char *controls_menu_part(int i);
/* To-do 375 (the multiplayer Options set): 1 = the first page lists only Multiplayer and
 * Controller Options (and controls_menu_part only those); 0 = all four. */
void controls_menu_mp_only(int on);

#ifdef __cplusplus
}
#endif

#endif
