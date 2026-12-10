/**
 * "Profile" in the multiplayer Welcome menu (to-do 374; docs/game-style-menus.md
 * 15-16; mp_profile_menu.c): the Welcome menu's "Profiles" reads "Profile" and
 * opens the active profile's Profile Options page, its rows in the user's order
 * with "Change Profile" (the profile list) on top. RECOMP_PROFILE_MENU=0: the
 * game's way.
 */
#ifndef CONKER_MP_PROFILE_MENU_H
#define CONKER_MP_PROFILE_MENU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The multiplayer menus' dispatcher wrapper (sub_00235450), before and after the game's body. */
void mp_profile_menu_before(void);
void mp_profile_menu_after(void);

/* sub_00240570 (a menu's table list: table, &cursor, ...), return address ret: the table to use instead
 * (Profile Options' new order), 0 = the game's. */
uint32_t mp_profile_menu_table(uint32_t ret, uint32_t table);

/* The text look-up wrapper: our word for this key (Change Profile's), 0 = the game's. */
uint32_t mp_profile_menu_text(uint32_t key);

/* To-do 378: Controller Options' Aim Assist row. The page 0x00273FF0's wrapper calls the first two around the
 * game's body; the list 0x0020C570's wrapper calls the third before it (it adds the row when called from there). */
void mp_profile_ctrl_before(void);
void mp_profile_ctrl_after(void);
void mp_profile_ctrl_list(void);

#ifdef __cplusplus
}
#endif

#endif
