/* What a custom map changes in its level's world: map_pieces.c (to-do 444). */
#ifndef MAP_PIECES_H
#define MAP_PIECES_H

#include <stdint.h>

void  map_pieces_level_loading(void);           /* the start of a level load, after cmap_level_loading */
void  map_pieces_level_loaded(void);            /* its end */
void  map_pieces_frame(void);                   /* every frame, on the game thread */
void  map_pieces_vis(uint32_t mask);            /* the walk of a static push buffer starts (0x003F3410) */
float berri_level_scale(void);                  /* the loaded level's own scale, 1 for most */

#endif
