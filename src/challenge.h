/*
 * The story challenge options (to-do 508; F2 Extras > Challenge; the user's answers of 2026-12-25 in
 * docs/research/plans-after-1.2.0/508-story-challenge-options.md): switches usable at any time, all off by
 * default. challenge.c.
 */
#ifndef CONKER_CHALLENGE_H
#define CONKER_CHALLENGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { CHALLENGE_HARD, CHALLENGE_NO_CHOCOLATE, CHALLENGE_ONE_LIFE, CHALLENGE_N };

/* The option is on and applies now: in the story only, not on the main menu, in multiplayer or in a Boss Rush (it
 * has its own difficulties). Game thread. */
int challenge_on(int which);
/* Once a frame (cheats_frame): the log, and No Chocolate once a second. */
void challenge_frame(void);

/* The level start's last steps: No Chocolate before the first picture. */
void challenge_level_started(void);

/* Every chocolate of the level into the game's own "picked up, coming back" state with a countdown that never ends
 * (hidden, no health from it); seen = how many the level has. Returns how many it hid. Also the Boss Rush's Hard and
 * One Shot. Show: those it hid come back at once. */
int chocolates_hide(int *seen);
int chocolates_show(void);

/* Hard: round the generated hit code (char_take_hit 0x002EDDD0): begin returns what end puts back. */
uint32_t challenge_hit_begin(uint32_t victim, uint32_t attacker);
void challenge_hit_end(uint32_t before);
/* The damage 0x002F7D20 is asked for: as it is, or doubled. */
uint32_t challenge_damage(uint32_t victim, uint32_t damage);

#ifdef __cplusplus
}
#endif

#endif
