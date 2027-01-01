/**
 * The eye (to-do 529 step 1): where the view being drawn is seen from.
 *
 * The runtime's shaders know a pixel's spot on the screen and, for lit
 * things, its normal in the world, but not where the camera is. The rim
 * light needs the direction to it; a wet shine and light ripples on a
 * pond's bed will need the same or the pixel's place. So for each view the
 * game draws, this puts the camera in the pushbuffer (toolkit host effect
 * NV_HOST_FX_EYE = 18; the shaders' side is hostfx_eye.h), from the
 * draw-layer call for layer 8: the place where the ambient occlusion reads
 * the same values, after the level's solid scenery and before every
 * character, fur and water, with the view's own rectangle set (split
 * screen: once per view). It is taken back when the view's world is done
 * (p16 = 0), so menus' and pictures' characters never use a stale one.
 *
 * The render camera [0x0084B868]: +0x10 its view matrix (row vectors: view
 * = world x V + T), +0x40 T, +0x90 m00, +0xA4 m11 (they carry the field of
 * view and our widened aspect), +0xBC the projection's w column. Photo
 * mode and the free camera move this camera, so they are right too. Near /
 * far: [0x0076F7AC] / [0x0076F7B0], as the ambient occlusion's.
 */
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "recomp_types.h"
#include "view_eye.h"

static volatile int s_want[VIEW_EYE_USERS];

void view_eye_want(int user, int on)
{
    if (user >= 0 && user < VIEW_EYE_USERS)
        s_want[user] = on != 0;
}

/* The matrix inverted into the rows from a camera-space point as
 * hostfx_view.h's (x right, y up, z the distance, from the projection's x /
 * y scale without signs): the signs of m00, m11 and the projection's w
 * column folded in. (Moved here from water.c, whose ripples used it first.) */
int view_eye_rows(float rx[4], float ry[4], float rz[4])
{
    const uint32_t cam = MEM32(0x0084B868u);
    float *const out[3] = { rx, ry, rz };
    double m[3][3], t[3], inv[3][3], det, s[3];
    int i, j;

    if (!cam)
        return 0;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++)
            m[i][j] = MEMF(cam + 0x10u + 16u * (uint32_t)i + 4u * (uint32_t)j);
        t[i] = MEMF(cam + 0x40u + 4u * (uint32_t)i);
    }
    inv[0][0] = m[1][1] * m[2][2] - m[1][2] * m[2][1];
    inv[0][1] = m[0][2] * m[2][1] - m[0][1] * m[2][2];
    inv[0][2] = m[0][1] * m[1][2] - m[0][2] * m[1][1];
    inv[1][0] = m[1][2] * m[2][0] - m[1][0] * m[2][2];
    inv[1][1] = m[0][0] * m[2][2] - m[0][2] * m[2][0];
    inv[1][2] = m[0][2] * m[1][0] - m[0][0] * m[1][2];
    inv[2][0] = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    inv[2][1] = m[0][1] * m[2][0] - m[0][0] * m[2][1];
    inv[2][2] = m[0][0] * m[1][1] - m[0][1] * m[1][0];
    det = m[0][0] * inv[0][0] + m[0][1] * inv[1][0] + m[0][2] * inv[2][0];
    if (!(fabs(det) > 1e-9))
        return 0;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            inv[i][j] /= det;
    s[0] = MEMF(cam + 0x90u) < 0.0f ? -1.0 : 1.0;      /* m00 */
    s[1] = MEMF(cam + 0xA4u) < 0.0f ? -1.0 : 1.0;      /* m11 */
    s[2] = MEMF(cam + 0xBCu) < 0.0f ? -1.0 : 1.0;      /* w = z x P[2][3] */
    for (j = 0; j < 3; j++) {
        if (!out[j])
            continue;
        for (i = 0; i < 3; i++)
            out[j][i] = (float)(s[i] * inv[i][j]);
        out[j][3] = (float)-(t[0] * inv[0][j] + t[1] * inv[1][j]
                             + t[2] * inv[2][j]);
        if (!(out[j][0] == out[j][0] && out[j][3] == out[j][3]))
            return 0;                   /* not a number */
    }
    return 1;
}

int view_eye_mark(uint32_t prm[VIEW_EYE_PARAMS])
{
    const uint32_t cam = MEM32(0x0084B868u);
    float r[3][4];
    int i, on = 0;

    for (i = 0; i < VIEW_EYE_USERS; i++)
        on |= s_want[i];
    if (!on || !cam || !view_eye_rows(r[0], r[1], r[2]))
        return 0;
    memcpy(prm, r, sizeof r);
    prm[12] = MEM32(0x0076F7ACu);       /* near */
    prm[13] = MEM32(0x0076F7B0u);       /* far */
    prm[14] = MEM32(cam + 0x90u);       /* m00 */
    prm[15] = MEM32(cam + 0xA4u);       /* m11 */
    prm[16] = 1u;
    return 1;
}
