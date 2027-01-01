/* What the player has to do in this match, in a line (to-do 544: Hold Tab's scoreboard shows it; mp_objectives.c). */
#ifndef MP_OBJECTIVES_H
#define MP_OBJECTIVES_H

#ifdef __cplusplus
extern "C" {
#endif

/* Game thread, in a match: the first local player's objective in the game's language, good until the next call; never
 * NULL, "" = none written. */
const char *mp_objective(void);

#ifdef __cplusplus
}
#endif

#endif
