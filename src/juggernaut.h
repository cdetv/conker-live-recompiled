/* Juggernaut (to-do 523; docs/game-modes.md 6h): the role itself. What it shares with the other modes is in game_modes.c. */
#ifndef JUGGERNAUT_H
#define JUGGERNAUT_H

#include <stdint.h>

/* All on the game thread. */
void juggernaut_reset(void);            /* gm_match_setup: a new match */
void juggernaut_frame(void);            /* gm_mp_frame: every frame of a Juggernaut match that is not decided yet */
int  juggernaut_slot(void);             /* who it is, -1 nobody (yet) */
int  juggernaut_changed(void);          /* the host: 1 once after each change (the rules go out at once) */
int  juggernaut_points(int p);          /* a player's points, as the boards show them */
/* mp_score_event on the scorer's machine, after it: kills = his kills went up (not for a suicide or a team kill). */
void juggernaut_score(int p, int kills);
/* The host's mode block (GM_MODE_BLOCK bytes, [0] is the mode's number and not ours), and it on a joiner. */
void juggernaut_fill(uint8_t *b);
void juggernaut_heard(const uint8_t *b);

#endif
