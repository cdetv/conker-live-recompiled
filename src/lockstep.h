/* Lockstep test runs (lockstep.c; to-do 488): RECOMP_LOCKSTEP, tests only. */
#ifndef CONKER_LOCKSTEP_H
#define CONKER_LOCKSTEP_H

int lockstep_vblanks(void);     /* the ticks every frame counts as; 0 = off */
void lockstep_frame(void);      /* the game thread, at every frame's start */

#endif
