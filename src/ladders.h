/* Ladders of a custom map in a match (ladders.c; docs/research/berri/plans/ladders.md). */
#ifndef LADDERS_H
#define LADDERS_H

#include <stdint.h>

#define LADDER_MAX 16
typedef struct { float p[3], half_w, high, half_d, heading; int stop; } Ladder;   /* the box's bottom middle, its size, degrees; stop: nobody gets off at the top */

/* The map's text (custom_maps.c). */
void ladders_reset(void);
int  ladders_line(const char *line);    /* "ladder <x y z> <half width> <height> <half depth> <heading> [stop]" */
int  ladders_count(void);
int  ladders_loaded(int zones_before);  /* the level is made: their zones stand from that number on in the zones' list; 0 = the animations are missing, none then */
void ladders_zone(uint32_t zone, int i);        /* its zone record, 0x78 bytes */

/* Around the game's climbing step 0x002DFB70 (c = the character, stick = forward / back) and its landing step 0x002E0640. */
void ladders_step(uint32_t c, int stick);
void ladders_camera(int on);
void ladders_remote(void);              /* once a frame: people at other PCs who climb */

#endif
