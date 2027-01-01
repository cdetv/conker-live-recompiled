/**
 * Better water (to-do 55, 0.8.0; water.c): where the game draws its water,
 * told to the runtime's water passes (toolkit host effects
 * NV_HOST_FX_WATER_COPY = 8 and NV_HOST_FX_WATER_PASS = 9).
 */
#ifndef CONKER_WATER_H
#define CONKER_WATER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WATER_PARAMS 16
/* The copy mark's: p16-p18 the world's up in camera space (step 6). */
#define WATER_COPY_PARAMS 23            /* and p19-p22 the light ripples */
#define WATER_LIGHT_PARAMS 6

/* Mode: 0 original, 1 clear, 3 ultra clear (user 2026-11-28: clear at depth
 * 600, ultra clear at 1500). 2 (clear + ripples) was retired into the
 * "Ripples" switch (user 2026-11-28): asked for, it is clear with the
 * ripples on, and never comes back from conker_GetWater. */
enum { WATER_ORIGINAL, WATER_CLEAR, WATER_RIPPLES, WATER_ULTRA };

/* Clear water's depth scale for each mode (world units). */
#define WATER_DEPTH_CLEAR 600.0f
#define WATER_DEPTH_ULTRA 1500.0f

/* Coloured fluids' values (step 3; water.c's per-level table): depth in
 * world units (as clear water's), least as 0..1 (percent at the console).
 * Ultra Clear multiplies the depth (as clear water's 600 -> 1500), except
 * for the prune juice (as Clear; water.c's table). */
enum { WATER_FLUID_DEPTH, WATER_FLUID_LEAST, WATER_FLUID_VALUES };
#define WATER_FLUID_ULTRA 2.5f

/* 1: this level's water is a coloured fluid (juice, slime, sewage, the
 * green pools; water.c's table), so nobody comes out of it wet (to-do 526)
 * and no light ripples show in it (to-do 525). */
int water_level_fluid(uint32_t level);

/* The world draw of one view (0x002A5AA0): its start and end; the end
 * returns 1 when the water window is still open (close it: mark 9, p0 0). */
void water_world_begin(uint32_t view);
int water_world_end(void);

/* The game's frame copy for its water (0x00064B60): 1 when the runtime
 * should keep its own copy now (mark 8, with the parameters in prm) and the
 * water window opens after the copy (mark 9, p0 1); gpu: a back end that
 * draws host effects. */
int water_copy_mark(int gpu, uint32_t prm[WATER_COPY_PARAMS]);

/* The ripples (step 4), for the view whose copy mark was just made (call
 * them after water_copy_mark said 1, before sending its mark): first the
 * new rings, one mark at a time while this returns 1 (toolkit host effect
 * NV_HOST_FX_WATER_RINGS = 15), then the view's ripples mark if this
 * returns 1 (NV_HOST_FX_WATER_RIPPLES = 14). */
int water_rings_mark(uint32_t prm[WATER_PARAMS]);
int water_ripples_mark(uint32_t prm[WATER_PARAMS]);

/* The game's ring spawn (0x00191B00): the matrix (its translation at
 * +0x30..+0x38 is the ring's spot) and the first four stack arguments
 * (a4 -1: no ring). Called before the game's own body. */
void water_ring_spawn(uint32_t matrix, uint32_t a1, uint32_t a2, uint32_t a3,
                      uint32_t a4);

/* F2 "Ripples" (under "Water", with Clear / Ultra Clear): rings spreading
 * where Conker, other characters and drops meet the water. Values for
 * tuning at the console (WATER_RIP_*): the bend (percent), the shade and
 * the sparkle (percent), the fade (seconds a ring takes to die away), the
 * speed (world units a second) and the size of every ring's dip
 * (percent). */
enum { WATER_RIP_BEND, WATER_RIP_SHADE, WATER_RIP_SPARKLE, WATER_RIP_FADE,
       WATER_RIP_SPEED, WATER_RIP_SIZE, WATER_RIP_VALUES };
void conker_SetWaterRipples(int on);
int conker_GetWaterRipples(void);
/* Value i (WATER_RIP_*) for tuning (bend 0-500, shade 0-100, sparkle 0-255,
 * fade 0.2-5, speed 20-160, size 0-1000); anything else (-1) = the mode's
 * own. */
void conker_SetWaterRippleValue(int i, float v);
/* The values in use; a bit per value set for tuning. */
int conker_GetWaterRippleValues(float out[WATER_RIP_VALUES]);

/* After the level pass (0x00064C20, pass 0 opaque, 1 transparent, 2
 * refraction): 1 when the water window closes here (mark 9, p0 0). */
int water_pass_end(uint32_t pass);

/* Light ripples (to-do 525; F2 "Light ripples" under "Water", with Clear /
 * Ultra Clear): the net of light the waves throw on a pond's bed. */
/* The pass for a camera under water, once a view, after the level's solid
 * scenery and the view's eye mark (sub_000D9950, layer 8): 1 when toolkit
 * host effect NV_HOST_FX_CAUSTICS (20) is to be sent with prm. */
int water_light_mark(int gpu, uint32_t prm[WATER_LIGHT_PARAMS]);
/* Percent, 0 = off, at once; any thread. */
void conker_SetWaterLight(float percent);
float conker_GetWaterLight(void);
/* Value i for tuning at the console: the tile's side in world units
 * (40-2000; a tile holds about 6 x 6 light cells), the speed in percent
 * (0-1000), under water the distance after which they are weakened to a
 * third (50-10000), indoors the share of the strength in percent (0-100);
 * anything else (-1) = our own. */
enum { WATER_LIGHT_SIZE, WATER_LIGHT_SPEED, WATER_LIGHT_REACH,
       WATER_LIGHT_INDOOR, WATER_LIGHT_VALUES };
void conker_SetWaterLightValue(int i, float v);
/* The values in use; returns this level's share (0 a coloured fluid, 1 full,
 * else the indoor share). Game thread. */
float conker_GetWaterLightValues(float out[WATER_LIGHT_VALUES]);

/* A value out of range keeps the current one. */
void conker_SetWater(int mode);
int conker_GetWater(void);

/* The debug view: every water batch tinted by its kind (the console). */
void conker_SetWaterMask(int on);
int conker_GetWaterMask(void);

/* The view from under water (step 6): with a camera below the surface while
 * the game draws as above it (photo mode, the free camera), the water keeps
 * the game's look (on, the default); off for comparing (the console). */
void conker_SetWaterUnder(int on);
int conker_GetWaterUnder(void);

/* F2 "Water detail": 1 the copy of the view at full size, 0 at half (weak
 * graphics cards). */
void conker_SetWaterDetail(int full);
int conker_GetWaterDetail(void);

/* Clear water's tuning (the console): depth, world units for the game's
 * look to reach 63 % over the bed (10-10000; 0 = the mode's own, 600 for
 * clear, 1500 for ultra clear); shore, the least share anywhere in percent
 * (0-100, default 0); view, a debug view (0 off, 1 the share in grey, 2
 * red where the bend reaches above the water, 3 the flow's ripples, 4 the
 * rings' level-space checker, 5 the light ripples alone). Any other value
 * keeps the current one. The
 * getter gives the depth in use. */
void conker_SetWaterTuning(float depth, float shore, int view);
void conker_GetWaterTuning(float *depth, float *shore, int *view);

/* Coloured fluids (sewage, prune juice, slime, pools) with Clear / Ultra
 * Clear: on (default) or left as drawn (the console). */
void conker_SetWaterFluid(int on);
int conker_GetWaterFluid(void);
/* Value i (WATER_FLUID_*) for tuning: depth 10-10000 (world units), least
 * 0-100 (percent); anything else (-1) = the level's own again. */
void conker_SetWaterFluidValue(int i, float v);
/* The values in use in the current level (least as 0..1), its fluid's
 * name; returns a bit per value set for tuning. */
int conker_GetWaterFluidValues(float out[WATER_FLUID_VALUES],
                               const char **name);

/* Clear water's ripples (step 5): fine ripples drifting along the current,
 * which the runtime works out per water mesh from the game's swirl and the
 * mesh (along the banks, downhill, one way round each channel). On by
 * default with Clear / Ultra Clear; each mode's own values (water.c), for
 * tuning at the console: layer A's and B's strength (percent of the swirl's
 * own bend added; B 0 = one layer), their wave lengths (world units), the
 * sparkle on the crests (percent), the speed (percent of the swirl's) and
 * the shade on their slopes (percent lighter / darker: the surface itself,
 * which shows on deep water too). */
enum { WATER_FLOW_A, WATER_FLOW_B, WATER_FLOW_SIZE_A, WATER_FLOW_SIZE_B,
       WATER_FLOW_SPARKLE, WATER_FLOW_SPEED, WATER_FLOW_SHADE,
       WATER_FLOW_VALUES };
void conker_SetWaterFlow(int on);
int conker_GetWaterFlow(void);
/* Value i (WATER_FLOW_*) for tuning (strengths 0-300, sizes 10-2000,
 * sparkle 0-255, speed 0-1000, shade 0-100); anything else (-1) = the
 * mode's own. */
void conker_SetWaterFlowValue(int i, float v);
/* The values in use (strengths and sparkle in percent); a bit per value
 * set for tuning. */
int conker_GetWaterFlowValues(float out[WATER_FLOW_VALUES]);

#ifdef __cplusplus
}
#endif

#endif
