/**
 * The eye (to-do 529 step 1, view_eye.c): the view's camera for the
 * runtime's shaders that need a pixel's place or view direction in the
 * world. Used by the rim light (529); meant for wet Conker (526) and the
 * caustics (525) too.
 */
#ifndef CONKER_VIEW_EYE_H
#define CONKER_VIEW_EYE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The render camera ([0x0084B868]) as rows from a camera-space point (x
 * right, y up, z the distance) to world x, y, z; [3] = the camera's own
 * place. Any may be NULL. Game thread. 0: no camera, or not invertible. */
int view_eye_rows(float rx[4], float ry[4], float rz[4]);

/* Who wants the eye sent: each switches only its own. Any thread. Nobody
 * (the default): nothing is put in the pushbuffer. */
enum { VIEW_EYE_RIM, VIEW_EYE_DEBUG, VIEW_EYE_WET, VIEW_EYE_CAUSTICS,
       VIEW_EYE_USERS };
void view_eye_want(int user, int on);

/* The parameters of NV_HOST_FX_EYE for the view being drawn; 0: nobody
 * wants it, or no camera. Game thread (recomp_manual.c, sub_000D9950). */
#define VIEW_EYE_PARAMS 17
int view_eye_mark(uint32_t prm[VIEW_EYE_PARAMS]);

#ifdef __cplusplus
}
#endif

#endif
