/* Hold Tab: the pause menu's scoreboard in the middle of the screen while a match goes on (to-do 544, tab_board.c). */
#ifndef TAB_BOARD_H
#define TAB_BOARD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void tab_board_hold(int held);          /* mp_keys_poll: the Scoreboard key is held in a match */
int  tab_board_up(void);                /* any thread: the board is on the screen */

/* Game thread, recomp_manual.c's wrappers. */
int  tab_board_begin(void);             /* each frame, last of the 2D: 1 = run the pause pane's draw 0x00204770 now, then _end */
void tab_board_end(void);
int  tab_board_drawing(void);
void tab_board_pause_draw(int on, uint32_t board);     /* round mp_board_draw (its second argument): the pause's own board */
int  tab_board_bars(void);              /* the two bars are ours now: Hold Tab's board or the pause's, never the results' */
void tab_board_heading(int second);     /* a heading's picture just begun (0x00218880): the pause's team score beside it */
void tab_board_pad(int port, int held); /* the controllers' poll: Back held (any local player's) */
void tab_board_mode_bar(uint32_t layout);   /* in place of the team scores 0x002284F0 (esi their places, its arguments on the
                                         * stack): the mode's name, on the pause's board the time left too */
void tab_board_goal_bar(void);          /* in place of the time left: the player's objective, scrolling when too long */
void tab_board_camera(uint32_t rec);    /* after the pane's camera 0x0021F9C0 (cdecl its record): the board to the middle */

#ifdef __cplusplus
}
#endif

#endif
