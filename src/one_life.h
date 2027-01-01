/*
 * One Life (to-do 508; F2 Extras > Challenge): a death puts Conker back at the start of the chapter with the health,
 * cash and progress he had when that chapter began; the save's own lives stay as they are. one_life.c.
 * Everything but one_life_shown is called on the game thread. viewer = the cutscene viewer is up: it holds the game's
 * state aside, so nothing is looked at or changed.
 */
#ifndef CONKER_ONE_LIFE_H
#define CONKER_ONE_LIFE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Once a frame, at its end, before warp_frame: follows the progress; a death's way back starts here. */
void one_life_frame(int viewer);
/* A level load begins (0x002AA0C0), before the load's own save. */
void one_life_level_load(int viewer);
/* The level start's last steps, after the load's own save. */
void one_life_level_started(int viewer);
/* The game wrote the slot record rec to its file (its save, vtable +8); ok = it said so. */
void one_life_saved(uint32_t rec, int ok);
/* player_died for the story's player: 1 = ours, leave the game's death out. */
int one_life_player_died(void);
/* The pause board shows one life. */
int one_life_shown(void);

#ifdef __cplusplus
}
#endif

#endif
