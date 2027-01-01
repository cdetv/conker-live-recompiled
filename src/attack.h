/* Attack and Defend (Berri night of 2026-12-28; docs/game-modes.md "Attack and Defend"): goals in a row, on custom maps only. What it shares with
 * the other modes is in game_modes.c, the map's lines (goal, goalpart, gate, after) in custom_maps.c. */
#ifndef ATTACK_H
#define ATTACK_H

#include <stdint.h>

/* All on the game thread. */
void attack_reset(void);                /* gm_match_setup: a new match */
void attack_frame(void);                /* gm_mp_frame: every frame of such a match that is not decided yet */
int  attack_over(int time_up);          /* gm_end_check, host or local: -1 it goes on, else the side that wins */
int  attack_changed(void);              /* 1 = tell the joiners now (once) */
int  attack_stage(void);                /* how many goals have fallen */
int  attack_goal_node(void);            /* the bots' node (its index) nearest the open goal, -1 none */
int  attack_next(void);                 /* the console's "goal next": the open one falls */
void attack_fill(uint8_t *b);           /* the host's mode block, and it on a joiner */
void attack_heard(const uint8_t *b);

#define ATTACK_RING 32
/* What a view shows, worked out once a frame (gm_standing copies it for the overlay's thread). */
typedef struct {
    int goal, goals, attacking, contested, fuse;        /* goal 1.., fuse: seconds left of the charge, 0 none */
    int blow, here;                     /* the open goal is blown up; this view's player stands in it */
    float progress, p[3], r;
    char name[40];
    float at[3], ring[ATTACK_RING][3];  /* where the marker and the ring's points are in the picture: x, y from -1 to 1 (up), [2] 1 = in front of the
                                         * camera, 0 behind it */
    float dist;                         /* from the camera */
} AttackView;
int  attack_view(int slot, int view, AttackView *v);

#endif
