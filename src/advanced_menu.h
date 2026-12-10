/*
 * The Advanced menu (to-do 321; docs/menus-1.0.0.md sections 1-3, 7): F2's
 * settings in the game's own menus, drawn with the game-style page kit
 * (game_page.h). Its two ways in are the game's: an "Advanced" row on the main
 * menu's Options page (under Invert Aim, above Cheats) and an "X Advanced"
 * prompt at the top right of the single player pause screen; both are built
 * in recomp_manual.c (section "The Advanced menu's two ways in"). Behind
 * settings_preview (on since 0.9.0).
 */
#ifndef ADVANCED_MENU_H
#define ADVANCED_MENU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Any thread: the Advanced menu is offered (settings_preview: since 0.9.0). */
int advanced_menu_ok(void);

/* Any thread: show the Advanced menu's first page (the categories). `from` is
 * for the log. Nonzero when asked; 0 when not offered or another menu of
 * ours is up. */
int advanced_menu_open(const char *from);

/* To-dos 375 / 376: the multiplayer Options set (the user 2026-12-05 night): "Options" with Display,
 * Graphics, Sound, Controls (Multiplayer and Controller Options only) and Multiplayer, without the
 * rows the user left out (Hide HUD, Pause Screen, the speech bubbles, the speedrun timer, Cutscenes in
 * 4:3, Cutscene blur; Claude's, accepted: Time cutscenes, Poo Tint, Cutscene volume, Silence sound
 * while paused). Any thread, as advanced_menu_open. */
int advanced_menu_open_mp(const char *from);
/* To-do 375: one category of that set alone (0 Display, 1 Graphics, 2 Sound, 3 Controls, 4 Multiplayer, as
 * mp_options_menu.h's MPO_CAT_*); its Back closes the menu. */
int advanced_menu_open_mp_cat(int cat, const char *from);

/* "Advanced" in the game's language (XGetLanguage: 1 English, 2 Japanese,
 * 3 German, 4 French, 5 Spanish, 6 Italian) as UTF-16 for the game's own row
 * and prompt: at most max units written, no terminator; returns the count.
 * Any thread. */
int advanced_menu_word16(int game_lang, uint16_t *out, int max);

#ifdef __cplusplus
}
#endif

#endif /* ADVANCED_MENU_H */
