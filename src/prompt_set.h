/* Button prompts per controller (to-do 292; prompt_set.c). */
#ifndef PROMPT_SET_H
#define PROMPT_SET_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Every frame, any thread (one at a time): looks at the controller player 1
 * used last a few times a second and puts its button set above the sharper
 * text and buttons. Off when there are no sets. */
void prompt_set_poll(void);

/* To-do 292, O5 (the user 2026-12-21: "Yes, do it that way"): a menu text's places filled in: {A} {B} {X} {Y} {LB} {RB}
 * {LT} {RT} {Start} {Back} = that button as the controller used last names it (Circle, ZR ...; the Button Prompts pick
 * first), {<row>} = the keys of that F3 row now ({bat_key}). Any other brace stays. A text without one comes back as it
 * is; the pointer lasts a few dozen calls. The overlay's thread. english = 1: Xbox names (the launcher's list). */
const char *prompt_words(const char *text, int english);

/* The same now, whatever the time since the last look or change (a screen
 * that draws its pictures once: a loading tip). The game's thread. */
void prompt_set_now(void);

/* Does a set show now (a controller's or the keyboard's; not the game's own
 * pictures)? Any thread. */
int prompt_set_shown(void);

/* For our own menus' button pictures (game_page_list.cpp, the Pub Menu's X):
 * the file of one button's picture in the controller set that shows now
 * (name: the picture's name in a set, "C6BBCBD6733AA0EE_A_BUTT"), as a path
 * on the disk (a package's picture is copied out once); 0 when no
 * controller set shows or it has no such picture (the caller's own picture
 * then). generation: another number after every change of set, so a menu
 * knows to read its pictures again. Any thread. */
int prompt_set_file(const char *name, char *out, size_t size);
int prompt_set_generation(void);

/* The player's pick, for prompts our own menus draw: 1 a controller's set
 * (pictures whatever was used last), 0 the keyboard's (key names), -1
 * automatic (the device used last decides). */
int prompt_set_pick(void);

/* Do player 1's prompts show a controller's buttons (1) or keys (0) now: the
 * pick, else the device used last. For the prompts drawn as letters or codes
 * by us: the multiplayer menus, the use prompt, the spectator hint, the
 * lobby's room-code line (the user 2026-12-25: they followed the device
 * whatever was picked). */
int prompt_set_pad_prompts(void);

/* The console's "prompts": a set's name (Xbox, PlayStation, Switch,
 * Generic), "off" (the game's own and the sharper set), "auto". 0 for any
 * other word. */
int prompt_set_force(const char *word);

/* One line for the console. */
const char *prompt_set_state(void);

#ifdef __cplusplus
}
#endif

#endif
