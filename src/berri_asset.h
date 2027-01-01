/* A piece of one level standing in another, in the game (berri_asset.c); the cutting: asset_cut.h. */
#ifndef BERRI_ASSET_H
#define BERRI_ASSET_H

#include <stdint.h>

int  berri_asset_line(const char *line);        /* a map's "asset" line; 1 = read */
int  berri_asset_part(const char *line, const char *world, float big);    /* a "levelpart" line: what is solid of it stands as such a piece */
void berri_asset_reset(void);                   /* a new level loads: before its map's lines */
void berri_asset_ready(void);                   /* ... and after them: the pieces are there, what fits is known */
void berri_asset_place(void);                   /* the level is in: what is drawn is built */
void berri_asset_hits(uint32_t mesh);           /* ... and what is solid, as parts of the level's own collision */
int  berri_asset_gate_tris(int goal, void (*cb)(void *ctx, const float *t), void *ctx);      /* those of the pieces that goal takes away */
int  berri_asset_solid(void (*tri)(void *ctx, const float *t, unsigned surface), void *ctx);    /* every solid triangle, where it stands */
int  berri_asset_show(int line, int on);        /* the n-th "asset" line there or away while the level runs; 0 = not built */
void berri_asset_gates(int stage);              /* Attack and Defend: " gate <n>" / " after <n>" at a line's end */
void berri_asset_draw(uint32_t child, uint32_t mask);   /* the walk of a static buffer starts */

#endif
