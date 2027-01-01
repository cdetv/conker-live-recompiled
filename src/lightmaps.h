/**
 * The levels' light maps (lightmaps.c): which textures are light maps, read
 * smoothly (to-do 106) and their baked shadows deeper or lighter (531).
 */
#ifndef CONKER_LIGHTMAPS_H
#define CONKER_LIGHTMAPS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* At start-up, before anything draws (main.c). */
void lightmaps_init(void);

/* "Smooth world shadows", at once: 1 = smooth, 0 = bilinear (the original). */
void conker_SetSmoothLightmaps(int on);
int conker_GetSmoothLightmaps(void);

/* "World shadow depth", at once: 0-200 percent, 100 = the original. */
void conker_SetWorldShadowDepth(float pct);
float conker_GetWorldShadowDepth(void);

/* Swinging lamps' shadows glide from picture to picture (to-do 530), part of
 * "Smooth world shadows": off only for comparing (the console's shadows
 * glide, RECOMP_LIGHTMAP_BLEND=0). */
void conker_SetLightmapGlide(int on);
int conker_GetLightmapGlide(void);

/* Game thread, before a view's world is drawn: 1 = the runtime needs the
 * game's clock for this level's animated light maps (*bits: its float). */
int lightmaps_clock_mark(uint32_t *bits);

/* The level's i-th animated light map in words, for the console (executor
 * thread); 0 past the last. */
int lightmaps_describe(int i, char *buf, size_t n);

#ifdef __cplusplus
}
#endif

#endif
