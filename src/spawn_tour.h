/* The console's `spawns` (--debug; to-do 474): steps through every spawn spot of a multiplayer map. spawn_tour.c. */
#ifndef CONKER_SPAWN_TOUR_H
#define CONKER_SPAWN_TOUR_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int loading;                /* 1 = the map is on its way (title only) */
    int marked;                 /* this spot is marked as broken */
    int bad;                    /* it looks wrong: no ground under it, or far above it */
    char title[96];             /* "Spot 5 of 41   A Bridge Too Narrow" */
    char kind[128];             /* "Ours, number 4 (ffaspots go 4)" / "The map's own: ..." */
    char where[128];            /* the place, the facing, the ground under it */
    char note[128];             /* "BROKEN: <the user's note>", or what looks wrong */
    char keys[320];
} SpawnTourView;

/* Any thread: asked here, done by spawn_tour_frame. */
enum { TOUR_START, TOUR_STOP, TOUR_NEXT, TOUR_PREV, TOUR_BACK, TOUR_GO, TOUR_MARK, TOUR_MAP, TOUR_MAP_STEP, TOUR_TURN };
void spawn_tour_ask(int what, int n, const char *note);
const char *spawn_tour_refused(int what, int n);    /* why it can't be done now, NULL = it can */
int  spawn_tour_on(void);                           /* 1 = stepping (or its map loading) */
int  spawn_tour_list(int i, char *out, size_t size);    /* line i of this map's spots; 0 = past the end */
int  spawn_tour_marks(int i, char *out, size_t size);   /* line i of every marked spot, all maps; 0 = past the end */
int  spawn_tour_view(SpawnTourView *v);             /* the panel (overlay.cpp); 0 = none */

int  spawn_tour_key(int vk);                        /* the window's thread: 1 = its key, taken */
void spawn_tour_pad(unsigned short *buttons);       /* player 1's D-pad (the pad filter): its presses taken */
void spawn_tour_frame(void);                        /* the game thread, every frame (debug_tools_frame) */

#ifdef __cplusplus
}
#endif
#endif
