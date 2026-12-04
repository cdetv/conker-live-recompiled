/*
 * The first-time setup's backdrop and ending (to-do 320; docs/menus-1.0.0.md,
 * docs/research/menus-1.0.0/b-berri-backdrop.md): the drawing side. Berri's
 * dance itself is the game's scene 3 behind the page (first_setup.c, game
 * thread); this file draws over it.
 *
 * The black vignette (report b section 5; the user: "Have a black vignette
 * black out the screen from the outside while it plays"): an ellipse of the
 * picture's shape whose clear middle shrinks from past the corners to
 * nothing, with a soft edge (a mesh of rings, alpha per vertex: smoothstep
 * over BAND of the half-sizes), on ImGui's foreground list so it covers the
 * page too. first_setup.c drives `closed` from the end sound's play position.
 */
#include <math.h>

#include "imgui.h"
#include "first_setup.h"

#define SEGS   96                       /* around */
#define RINGS  16                       /* across the soft edge */
#define BAND   0.6f                     /* the soft edge, in half-sizes */
#define CLEAR  1.45f                    /* the clear middle at the start (corners: 1.414) */
#define OUTER  2.2f                     /* past every corner */

static float smooth01(float x)
{
    x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
    return x * x * (3.0f - 2.0f * x);
}

extern "C" void setup_vignette_draw(float closed, unsigned w, unsigned h)
{
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    const float cx = 0.5f * (float)w, cy = 0.5f * (float)h, hx = cx, hy = cy;
    float radius[RINGS + 2], inner, r0;
    float cs[SEGS], sn[SEGS];
    int i, k, nr;

    if (!(closed > 0.0f))
        return;
    if (closed >= 1.0f) {
        dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2((float)w, (float)h), IM_COL32(0, 0, 0, 255));
        return;
    }
    /* The soft edge's inside: from CLEAR (nothing dark on screen) down to -BAND
     * (its outside at the middle: all black). */
    inner = (1.0f - closed) * (CLEAR + BAND) - BAND;
    r0 = inner > 0.0f ? inner : 0.0f;
    for (k = 0; k <= RINGS; k++)
        radius[k] = r0 + (inner + BAND - r0) * (float)k / (float)RINGS;
    radius[RINGS + 1] = OUTER;
    nr = RINGS + 2;
    for (i = 0; i < SEGS; i++) {
        const float a = 6.2831853f * (float)i / (float)SEGS;
        cs[i] = cosf(a);
        sn[i] = sinf(a);
    }
    {
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        unsigned base;
        dl->PrimReserve((nr - 1) * SEGS * 6, nr * SEGS);
        base = dl->_VtxCurrentIdx;      /* after: a reserve may start a new vertex block */
        for (k = 0; k < nr; k++) {
            const float r = radius[k];
            const float al = k == nr - 1 ? 1.0f : smooth01((r - inner) / BAND);
            const ImU32 col = IM_COL32(0, 0, 0, (int)(al * 255.0f + 0.5f));
            for (i = 0; i < SEGS; i++)
                dl->PrimWriteVtx(ImVec2(cx + cs[i] * r * hx, cy + sn[i] * r * hy), uv, col);
        }
        for (k = 0; k < nr - 1; k++)
            for (i = 0; i < SEGS; i++) {
                const unsigned a = base + (unsigned)(k * SEGS + i);
                const unsigned b = base + (unsigned)(k * SEGS + (i + 1) % SEGS);
                const unsigned c = a + SEGS, d = b + SEGS;
                dl->PrimWriteIdx((ImDrawIdx)a);
                dl->PrimWriteIdx((ImDrawIdx)b);
                dl->PrimWriteIdx((ImDrawIdx)d);
                dl->PrimWriteIdx((ImDrawIdx)a);
                dl->PrimWriteIdx((ImDrawIdx)d);
                dl->PrimWriteIdx((ImDrawIdx)c);
            }
    }
}
