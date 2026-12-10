/**
 * Quick Options in the multiplayer pause (to-do 376; docs/game-style-menus.md
 * 15-17; quick_options.c, quick_options_page.cpp): the pause's "Controller"
 * item reads "Quick Options" and its page is six rows in the pause's own list
 * (Invert Aim, Aim Sensitivity, Kill List Size, Name Tag Size, Vibration, All
 * Options) in place of the game's Inverted / Normal; All Options opens the
 * Advanced menu's multiplayer set. RECOMP_QUICK_OPTIONS=0: the game's
 * Controller page.
 */
#ifndef CONKER_QUICK_OPTIONS_H
#define CONKER_QUICK_OPTIONS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* On (RECOMP_QUICK_OPTIONS is not 0, and the Advanced menu is). */
int quick_options_on(void);

/* Game thread: the pause's Controller page is being drawn (its list from
 * 0x001F8B33). 1 = our rows were drawn in its place (the caller skips the
 * game's); their presses are handled here. */
int quick_options_pause_page(void);

/* Game thread: the pause's pad word was just read (0x001F7F31): while our rows
 * are up, its up / down / left / right / A are taken for them (B stays the
 * game's: it leaves the page and saves the profile). */
void quick_options_pause_input(void);

/* Game thread, the list's draw: 1 while Quick Options' rows are the pause's list (their pickers drawn without the
 * triggers' pictures). */
int quick_options_plain_pickers(void);

/* The text look-up: our rows' labels for their keys (0 = not ours). */
uint32_t quick_options_text(uint32_t key);

/* The picker's draw (0x00233F80) ran for `self` into `item`: our rows' values as words. */
void quick_options_picker_drawn(uint32_t self, uint32_t item);

#ifdef __cplusplus
}
#endif

#endif
