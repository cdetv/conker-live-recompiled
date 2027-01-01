/* The map list's heading, "Original >" / "< Berri", and the slide between the two lists (map_list.c; to-do 444). Game thread. */
#ifndef MAP_LIST_H
#define MAP_LIST_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* custom_maps.c, once a frame while the list runs: its menu id, which side it is on (0 the originals, 1 ours), whether there is another. */
void  map_list_run(uint32_t id, int side, int both);

/* recomp_manual.c, round the glass's draw 0x0020C870: 1 = it is the map list with a heading. */
int   map_list_draw_begin(void);
void  map_list_draw_end(void);
float map_list_hint_up(void);           /* the "Configure" line over the list: how far up it goes, 0 = where the game has it */
int   map_list_sliding(void);           /* the mouse waits */
/* A row's text (guest, wide) is about to be drawn: the first one of a frame brings the heading and, in a slide, the other list. */
void  map_list_row_begin(uint32_t text, int first_line);
void  map_list_row_end(void);
int   map_list_head_dir(float box[4]);  /* where a click on the heading goes: 1 right, -1 left, 0 there is none; its letters' box */

/* recomp_manual.c: a text of ours on the glass (texture units, -128..128, y down), in the middle and `dx` beside it. box may be NULL. */
void  conker_GlassText(uint32_t text, float dx, float y, float sx, float sy, uint32_t rgba, float box[4]);
/* menu_mouse.cpp: the pointer is on the heading (any thread). */
void  conker_MapListHeadLit(int on);

#ifdef __cplusplus
}
#endif

#endif
