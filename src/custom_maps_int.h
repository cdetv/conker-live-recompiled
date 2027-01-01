/* Shared by custom_maps.c and custom_maps_nav.c only (to-do 444); the rest of the game's interface: custom_maps.h. */
#ifndef CUSTOM_MAPS_INT_H
#define CUSTOM_MAPS_INT_H

#include <stdint.h>

extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);

static __inline int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

/* The map's text for this load (cmap_line). */
#define TP_MAX       16
#define DROWN_MAX    16
#define NAVID_MAX    40
#define NAVROUTE_MAX 24
extern int cm_text_level;                        /* its "level" line, -1 none */
extern int16_t cm_tp[TP_MAX][6];                 /* "taskpoint" / "towerpoint": x y z, the new x y z */
extern int cm_ntp;
extern float cm_nav_spacing;                     /* "navgen <spacing>", <= 0 none */
extern int cm_nnavid, cm_navid_id[NAVID_MAX];     /* "navid <id> x y z" */
extern float cm_navid_p[NAVID_MAX][3];
extern int cm_nroute;                            /* "navroute <file>" */
extern char cm_route_path[NAVROUTE_MAX][1024];      /* MAP_PATH_CAP */
extern float cm_drown[DROWN_MAX][6];             /* "drown": a box, its surface, its floor, or */
extern char cm_drown_name[DROWN_MAX][48];        /* a water piece's name */
extern int cm_ndrown;
int cm_drown_swim(int k);                         /* that line's water is to swim in */

/* The named water pieces' triangles. */
typedef struct {
    float x0, z0, x1, z1;               /* its x / z bounds */
    float a[3], b[3], c[3];             /* corners, world x y z */
} WaterTri;
extern WaterTri *cm_wt;
extern int cm_wt_first[DROWN_MAX], cm_wt_n[DROWN_MAX];    /* each "drown <name>" line's */
extern int cm_water_state;                       /* 0 = not read yet */
void cm_water_load(void);

/* Where a team's guards (1 Tediz, else SHC) belong: up to max places, world x y z; how many. Today its own flags'; a guard
 * area drawn by the map's maker would come in here (docs/research/berri/plans/bot-jobs.md). */
int cm_guard_places(int team, float p[][3], int max);
/* The k-th cable car of the map's text (from 0): where it starts, where it goes; 0 = there are no more. */
int cmap_job_patrol(uint32_t job);                 /* (custom_maps_nav.c) a patrol whose places the map lacks gets ones of ours; 0 = none here */
int cm_cable_car(int k, float a[3], float b[3]);
int cm_patrol_places(int team, float p[][3], int max);   /* the map's own patrol points for that side (0 SHC, 1 Tediz) */
int cm_base_places(int team, float p[][3], int max);     /* where that side starts */
int cmap_bots_front(void);                         /* (custom_maps_nav.c) RECOMP_BOTS_FRONT */
int cm_team_wall(int k, float mid[3], float dir[3], int *team);        /* the k-th upright wall only one side passes: its middle at the bottom, across it, that side */

int cmap_deadly_tris(void (*cb)(void *, const float *), void *ctx);     /* the level's own ground that kills (surface kind 8), in world units; how many */
extern int cm_wm_on;                             /* a story world under the rules of an original map (the donor) */
extern uint32_t cm_wm_level;                     /* the donor's level number */

extern uint32_t cm_blk_used;
uint32_t cm_blk_alloc(uint32_t n);                 /* guest memory for this level, zeroed */

#endif
