/*
 * The ground players and bots can walk on (nav_grid.c): a grid of floor heights out of any source of triangles, its walls,
 * and the flood fill over it. Plain C without the game's memory: the game builds a custom map's bot graph on it
 * (custom_maps_nav.c), the Berri Editor draws the ground players can reach with it (editor/reach.cpp).
 */
#ifndef NAV_GRID_H
#define NAV_GRID_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define NAV_LAYERS 12                   /* floors over one cell, ceilings count too */
#define NAV_LAYERS_OPEN 4               /* ... in an open level (nav_grid_make) */
#define NAV_STEP   40.0f                /* step up / down between neighbouring cells */
#define NAV_WALL_H 50.0f                /* the wall test's height above the floor */

typedef struct {
    float cell, x0, z0;
    int w, h;
    int most;                           /* floors a cell of this level keeps */
    uint32_t dropped;                   /* ... and how many found it full */
    int upper;                          /* a step goes onto the upper of two floors less than 30 apart (a ramp's end lying on the ground: Spamono).
                                         * Multiplayer worlds only: the story levels' graphs stay as they are */
    float *fl;                          /* w*h*NAV_LAYERS floor heights (NAN = none), sorted up */
    uint8_t *reach;                     /* per (cell, layer): 1 = reached from a seed */
    uint8_t *deadly;                    /* per (cell, layer): 1 = under drowning water (the "drown" lines) */
    uint16_t *dist;                     /* per (cell, layer): cells to the nearest edge */
    /* steep triangles (walls) in buckets of 8x8 cells */
    int bw, bh;
    uint32_t *bstart, *bidx;
    float (*wt)[9];
    uint32_t nwt;
} NavGrid;

typedef struct { float lo[3], hi[3]; uint32_t n, nwalk; } NavBounds;

typedef void (*NavTriFn)(void *ctx, const float *q);                       /* one triangle, 9 floats */
typedef void (*NavSource)(NavTriFn cb, void *ctx, void *user);             /* gives every triangle to cb */

void nav_grid_bounds(NavBounds *b, NavSource src, void *user);
/* A backdrop's walls far outside (The Ditch's reach 53,000 out, its arena 5,000) would make the cells too wide for its ramps: the bounds cut to
 * the box round the places people start at and NAV_ROUND more, when the whole would need cells wider than `cell`. */
#define NAV_ROUND 10000.0f
void nav_bounds_cut(NavBounds *b, float cell, const float (*at)[3], int n);
/* The grid of cells `cell` wide (wider when the place is too big): floors, walls, nothing reached yet. 0 = no memory (free it
 * all the same). */
int nav_grid_make(NavGrid *g, const NavBounds *b, float cell, NavSource src, void *user);
extern int nav_all_floors;             /* 1 = every cell keeps all its floors, also in an open level (the multiplayer worlds: Beach Dead's hall behind the gate lies under eight others) */
void nav_grid_free(NavGrid *g);
/* Everything the first qt entries of queue (cell * NAV_LAYERS + layer, already marked in g->reach) lead to: marked and put
 * into the queue too; how many there are then. */
uint32_t nav_grid_flood(NavGrid *g, uint32_t *queue, uint32_t qt);
int nav_layer_at(const NavGrid *g, int cell, float y, float within);       /* the floor nearest to y, -1 none that near */

/* Floors more than 30 under drowning water are nowhere to stand: begin, every water surface, end (frees `above`; how many). */
float *nav_water_begin(NavGrid *g);
void nav_water_box(const NavGrid *g, float *above, const float *d);        /* x0 z0 x1 z1, the surface's height, its floor's */
void nav_water_tri(const NavGrid *g, float *above, const float *a, const float *b, const float *c);
uint32_t nav_water_end(NavGrid *g, float *above);
uint32_t nav_deadly_tri(NavGrid *g, const float *a, const float *b, const float *c);       /* ground that kills (lava): its floors; after the water */

int tri_walkable(const float *q);
int wall_between(const NavGrid *g, const float *p, const float *q);
int floor_ok(const NavGrid *g, int c, int l);
int nav_move(const NavGrid *g, int c, int l, int n);
int nav_move_why(const NavGrid *g, int c, int l, int n);
int nav_cell_of(const NavGrid *g, float x, float z);

#ifdef __cplusplus
}
#endif
#endif
