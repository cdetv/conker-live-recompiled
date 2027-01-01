/* Infection (to-do 439; docs/game-modes.md 6g): the round itself. What it shares with the other modes is in game_modes.c. */
#ifndef INFECTION_H
#define INFECTION_H

#include <stdint.h>

/* All on the game thread. */
void infection_reset(void);             /* gm_match_setup: a new match */
void infection_frame(void);             /* gm_mp_frame: every frame of an Infection match that is not decided yet */
/* gm_end_check, on the host or in a local game: -1 it goes on, 0 the time ran out, the SHC win (*winner = the one left, or -1:
 * several), 1 the Tediz win. */
int  infection_over(int time_up, int *winner);
int  infection_running(void);           /* the first ones are infected */
int  infection_class_locked(void);      /* no class change any more: the ten seconds are over */
int  infection_left(void);              /* the SHC left, as this machine sees it */
int  infection_side(int p);             /* 0 a survivor, 1 infected, or dead and about to turn */
int  infection_seen_from(int p);        /* the side whose colours player p sees: a survivor's still from his death to his respawn */
int  infection_ended(void);             /* it is decided (on a joiner: heard) */
void infection_end_draw(int winner);    /* the end's words, while the match stands still at its end; the last survivor or -1 */
/* The host's mode block (GM_MODE_BLOCK bytes, [0] is the mode's number and not ours), and it on a joiner. */
void infection_fill(uint8_t *b);
void infection_heard(const uint8_t *b);

#endif
