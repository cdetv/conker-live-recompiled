/* Bots in water "To swim in" find the way out (swim_bots.c). Game thread. */
#ifndef SWIM_BOTS_H
#define SWIM_BOTS_H
#include <stdint.h>
#include "nav_grid.h"

void swim_ways_forget(void);
void swim_ways_water(const NavGrid *g, const float *a, const float *b, const float *c);        /* each triangle of such water's surface, then */
void swim_ways_make(const NavGrid *g);                          /* ... the ways, once the ground the bots reach is known */
void swim_bot_think(uint32_t slot, uint32_t c, uint32_t ai, int wet);        /* after 0x0036D6D0 */
int  swim_bot_aim(uint32_t slot, float p[3]);                   /* 1 = the point he goes to, in the place of 0x003724F0's */
int  swim_bot_top(uint32_t slot, float *top);                   /* 1 = he is in the water: its surface over him (the game finds none from deeper than 85) */
int  swim_bot_lives(uint32_t slot);                             /* 1 = he is on his way out: no drowning */

#endif
