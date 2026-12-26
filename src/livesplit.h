/* LiveSplit support (to-do 506): the speedrun timer drives LiveSplit through its named pipe. See livesplit.c. */
#ifndef CONKER_LIVESPLIT_H
#define CONKER_LIVESPLIT_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 = F2's LiveSplit switch is on (starts the sender the first time). */
int livesplit_on(void);
/* A new game from the start: reset, start, game time paused at 0. */
void livesplit_new_game(void);
/* The timer's total (ms), every counted frame: sent ten times a second at most. */
void livesplit_time(double total_ms);
/* A chapter part finished: the time, then split. */
void livesplit_split(double total_ms);

#ifdef __cplusplus
}
#endif

#endif
