/* The results screen of Free for All and Gun Game: "[NAME] Wins" and the winner's class model (winner_screen.c; the
 * user 2026-12-15, docs/game-modes.md 8). Each call does nothing without a winner of ours. Game thread only. */
#ifndef WINNER_SCREEN_H
#define WINNER_SCREEN_H

#include <stdint.h>

#define WINNER_SIZE     0.76f           /* the model's size in the hologram (1 = class select's) */
#define WINNER_UP       -1050.0f        /* the hologram's place in the glass (class select's is 0, 0) */
#define WINNER_ACROSS   -560.0f
#define WINNER_SHEEN    0xFF000000u     /* what shiny parts mirror there (A8R8G8B8) */
#define WINNER_TITLE_Y  -130.0f         /* the title's place and size in the glass (the game's: -80, 2, 2.5) */
#define WINNER_TITLE_SX 1.1f
#define WINNER_TITLE_SY 1.3f
#define WINNER_TITLE_W  165.0f          /* and the widest it gets (the game's: 204.8) */

void winner_screen_reset(void);                                     /* a new match */
void winner_screen_note(int slot, uint32_t ch, const uint16_t *title);  /* the match's end: the winner */
void winner_screen_match_over(void);                                /* after task_mp_update 0x00369590 */
int  winner_screen_title_begin(uint32_t ret, uint32_t count_at);    /* 0x0020C200, before it */
void winner_screen_title_end(int token);                            /* ... after it */
int  winner_screen_list_begin(void);                                /* 0x0020C870, before it */
void winner_screen_list_end(int token);
void winner_screen_board_drawn(uint32_t which);                     /* mp_board_draw 0x0022AD60, after it */
uint32_t winner_screen_model_wait(uint32_t res);                    /* 0x00086490, after it: a gun's model waited for */
int  winner_screen_level(void);                                     /* 1 = the results level's player is the winner */

#endif
