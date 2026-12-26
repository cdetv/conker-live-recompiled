/* The context pads by the player's bind (to-do 464; RECOMP_PADS_DIR: the 3D pads' shapes and every pad's pictures)
 * and the 3D pads' test switch (RECOMP_PAD3D=<shape file>): pad3d.c. */
#ifndef PAD3D_H
#define PAD3D_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* From RunPushBuffer's entry (pb = the D3DPushBuffer): swaps the pad's letter when this is its recording. */
void pad3d_run(uint32_t pb);
/* 1 when va lies in our block (the recording walker's jump check). */
int pad3d_block(uint32_t va);
/* What it shows now, for the console's pad3d (a static line). */
const char *pad3d_state(void);
/* <textures>/pads.berri was put in place or replaced (the setup's download): looked for again. Any thread. */
void pad3d_pack_changed(void);

#ifdef __cplusplus
}
#endif

#endif
