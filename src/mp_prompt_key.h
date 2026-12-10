/* Keyboard keys on the multiplayer use prompts (to-do 402; mp_prompt_key.c). */
#ifndef MP_PROMPT_KEY_H
#define MP_PROMPT_KEY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 0x001CAAA0's wrapper (recomp_manual.c, the game thread; esp = its return address): 1 = it was the use prompt's A
 * picture and the key's name was drawn in its place (skip the picture). */
int mp_prompt_key_draw(uint32_t esp);

/* To-do 422: 0x0021D4B0's wrapper (a button picture into a prompt's texture; the game thread, the call's registers
 * as it got them) while a multiplayer menu prompt of button 1 A, 2 B, 3 X, 4 Y is drawn: 1 = the keyboard and mouse
 * were used last and the menus' key for that button (E, Q, Tab, B) was written there in the game's font instead
 * (skip the picture). */
int mp_prompt_key_menu_picture(int button, int hint, int own);
/* The hint line over a list ("X Configure": the picture covers its button's letter): its words about to be drawn
 * (the current text size); while the keys show, a guest text to draw instead (the letter turned into blanks as wide
 * as the key's name) and *dx, how far left to start it so the longer line stays centred; else 0. */
uint32_t mp_prompt_key_menu_hint_words(int button, uint32_t text, float *dx);
/* 1 while the menus' prompts show the keys in place of the pictures (the keyboard and mouse used last). */
int mp_prompt_key_menu_on(void);

/* To-do 422, the results board's footer ("Press * to Continue", the "*" where the game draws the A picture): while the
 * keys show, a guest copy of that text with the "*" turned into the menus' A key ("Press E to Continue"), else 0. */
uint32_t mp_prompt_key_results_text(uint32_t text);

#ifdef __cplusplus
}
#endif

#endif
