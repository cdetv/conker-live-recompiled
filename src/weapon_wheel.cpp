/*
 * The Weapon Selector's wheel (to-do 192, docs/weapon-selector.md; the input and the
 * pick are weapon_select.c's): drawn by the overlay while D-pad left or Tab is held,
 * with the 1.0.0 page kit's font and backdrop (game_page.h gp_hud_begin), behind our
 * menus.
 *
 * One slot a weapon round the middle in the wheel's order (weapon_select.h, top first, then
 * clockwise), as the multiplayer weapon wheel lays its pictures out: the one pointed at
 * grows and lights with a soft glow round it (W-15; or the multiplayer wheel's green sight,
 * Extras' Wheel Highlight); the weapon in effect has a gold ring. Its name in the middle. Stage 4 (2026-12-08): each
 * slot shows its weapon's own model turning (the game has no flat pictures of the story
 * weapons), drawn by the game into the toolkit's offscreen picture (weapon_models.c,
 * NV_HOST_FX_OFFSCREEN) and laid over the slots here, between the dark slots and the
 * names; a slot whose model didn't come keeps its name.
 */
#include <math.h>
#include <string.h>

#include "imgui.h"
#include "game_page.h"
#include "settings.h"
#include "weapon_select.h"

#define WHEEL_R        300.0f       /* page units from the middle to a slot's middle (twelve slots) */
#define SLOT_R          68.0f       /* a slot's radius: the pointed-at one grown still clears its neighbours */
#define HOT_GROW         1.15f
#define NAME_SIZE       22.0f
#define MIDDLE_SIZE     40.0f
#define CENTRE_Y        20.0f       /* a little above the picture's middle (Conker stays clear below) */

/* The toolkit (nv2a_draw_d3d11.c): the offscreen picture the frame shown drew, where
 * it goes; where the frame lies on our target. */
extern "C" int xbox_GpuOffscreenImage(void **srv, float uv[4], float dst[4]);
extern "C" int xbox_GpuShownRect(float dst[4]);

static ImU32 col(float r, float g, float b, float a)
{
    const int A = (int)(a * 255.0f + 0.5f);
    return IM_COL32((int)(r * 255.0f + 0.5f), (int)(g * 255.0f + 0.5f), (int)(b * 255.0f + 0.5f),
                    A < 0 ? 0 : A > 255 ? 255 : A);
}

static GpText text_style(float size, float r, float g, float b, float a)
{
    GpText t = {};
    t.font = GP_FONT_PAGE;
    t.size = size;
    t.r = r;
    t.g = g;
    t.b = b;
    t.a = a;
    t.shadow = 0.9f;
    t.align = GP_ALIGN_CENTRE;
    return t;
}

/* The multiplayer wheel's green sight: a ring with four ticks across it. */
static void sight(ImDrawList *dl, float px, float py, float r, float a)
{
    const ImU32 green = col(0.35f, 1.0f, 0.35f, a);
    const float tick = r * 0.28f, w = r * 0.06f;
    dl->AddCircle(ImVec2(px, py), r, green, 48, w);
    dl->AddLine(ImVec2(px - r - tick, py), ImVec2(px - r + tick, py), green, w);
    dl->AddLine(ImVec2(px + r - tick, py), ImVec2(px + r + tick, py), green, w);
    dl->AddLine(ImVec2(px, py - r - tick), ImVec2(px, py - r + tick), green, w);
    dl->AddLine(ImVec2(px, py + r - tick), ImVec2(px, py + r + tick), green, w);
}

/* W-15 (the user 2026-12-08: "a glow around the highlighted item instead of a crosshair ...
 * with the glow being the default"): a soft warm light fading out from the slot's edge,
 * breathing a little, and a bright rim. Warmer-white than the gold ring of the weapon in
 * effect, so the two don't read alike. */
static void glow(ImDrawList *dl, float px, float py, float r, float k, float a)
{
    const float breathe = 0.85f + 0.15f * sinf((float)ImGui::GetTime() * 4.0f);
    const float reach = 30.0f * k;
    const int steps = 16;

    for (int i = 0; i < steps; i++) {
        const float f = ((float)i + 0.5f) / (float)steps;      /* 0 at the rim, 1 at the far edge */
        const float alpha = (1.0f - f) * (1.0f - f) * 0.5f * breathe * a;
        dl->AddCircle(ImVec2(px, py), r + f * reach, col(1.0f, 0.93f, 0.72f, alpha), 64,
                      reach / (float)steps * 1.4f);
    }
    dl->AddCircle(ImVec2(px, py), r, col(1.0f, 0.96f, 0.84f, 0.95f * a), 64, 3.0f * k);
}

extern "C" void weapon_wheel_draw(void *dev, unsigned w, unsigned h)
{
    int hot, pick;
    float fade;

    if (!weapon_wheel_view(&hot, &pick, &fade) || !gp_hud_begin(dev, w, h))
        return;
    /* W-15: Extras' Wheel Highlight (wheel_highlight): glow (default) or the crosshair. */
    const char *hl = settings_get("wheel_highlight");
    const bool crosshair = hl && !strcmp(hl, "crosshair");
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    const float k = gp_px_per_unit();
    /* The pages' soft dark backdrop round the whole wheel. */
    gp_backdrop_box(-WHEEL_R - SLOT_R - 40.0f, CENTRE_Y - WHEEL_R - SLOT_R - 30.0f,
                    WHEEL_R + SLOT_R + 40.0f, CENTRE_Y + WHEEL_R + SLOT_R + 30.0f, 110.0f, 0.85f * fade);
    float shown[4], img_uv[4], img_dst[4];
    void *img = NULL;
    const bool have_shown = xbox_GpuShownRect(shown) && shown[2] - shown[0] > 1.0f && shown[3] - shown[1] > 1.0f;
    const bool have_img = xbox_GpuOffscreenImage(&img, img_uv, img_dst) != 0;
    for (int i = 0; i < WSEL_COUNT; i++) {
        const float a = (float)i * (6.2831853f / (float)WSEL_COUNT);   /* 0 = up, clockwise */
        const float x = WHEEL_R * sinf(a), y = CENTRE_Y + WHEEL_R * cosf(a);
        const bool is_hot = i == hot, is_pick = i == pick;
        const float r = SLOT_R * (is_hot ? HOT_GROW : 1.0f);
        float px, py;
        gp_to_px(x, y, &px, &py);
        if (have_shown) {
            /* The slot for the game thread's models: its middle on the frame (-1..1, y up)
             * and its radius in the frame's half height. */
            const float fw = shown[2] - shown[0], fh = shown[3] - shown[1];
            weapon_models_layout(i, (px - shown[0]) / fw * 2.0f - 1.0f, 1.0f - (py - shown[1]) / fh * 2.0f,
                                 SLOT_R * k / (0.5f * fh));
        }
        dl->AddCircleFilled(ImVec2(px, py), r * k, col(0.0f, 0.0f, 0.0f, (is_hot ? 0.62f : 0.45f) * fade), 48);
        if (is_pick)
            dl->AddCircle(ImVec2(px, py), r * k, col(1.0f, 0.82f, 0.32f, 0.95f * fade), 48, 4.0f * k);
        else
            dl->AddCircle(ImVec2(px, py), r * k, col(1.0f, 1.0f, 1.0f, 0.28f * fade), 48, 2.0f * k);
        if (is_hot) {
            if (crosshair)
                sight(dl, px, py, (r + 16.0f) * k, 0.95f * fade);
            else
                glow(dl, px, py, r * k, k, fade);
        }
    }
    /* The models, over the slots (the frame's own place: they were drawn with its camera). */
    if (have_img)
        dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)img), ImVec2(img_dst[0], img_dst[1]),
                     ImVec2(img_dst[2], img_dst[3]), ImVec2(img_uv[0], img_uv[1]), ImVec2(img_uv[2], img_uv[3]),
                     col(1.0f, 1.0f, 1.0f, fade));
    for (int i = 0; i < WSEL_COUNT; i++) {
        const float a = (float)i * (6.2831853f / (float)WSEL_COUNT);
        const float x = WHEEL_R * sinf(a), y = CENTRE_Y + WHEEL_R * cosf(a);
        const bool is_hot = i == hot;
        const float r = SLOT_R * (is_hot ? HOT_GROW : 1.0f);
        if (have_img && weapon_models_ready(i))
            continue;                   /* its model shows; the name is in the middle when pointed at */
        const GpText t = is_hot ? text_style(NAME_SIZE * 1.08f, 1.0f, 0.88f, 0.5f, fade)
                                : text_style(NAME_SIZE, 0.92f, 0.92f, 0.88f, 0.9f * fade);
        const char *name = gp_tr(weapon_select_name(i));
        /* one line when it fits the slot, else two */
        if (gp_text_lines(2.0f * r - 18.0f, name, &t) <= 1)
            gp_text(x, y + 0.42f * t.size, name, &t);
        else
            gp_text_wrapped(x, y + 0.42f * t.size + 0.5f * t.size, 2.0f * r - 18.0f, name, &t, 0.85f);
    }
    /* The middle: the weapon pointed at (none: the one in effect, dim). */
    {
        const int show = hot >= 0 ? hot : pick;
        if (show >= 0 && show < WSEL_COUNT) {
            const GpText t = hot >= 0 ? text_style(MIDDLE_SIZE, 1.0f, 0.85f, 0.45f, fade)
                                      : text_style(MIDDLE_SIZE * 0.85f, 0.85f, 0.85f, 0.8f, 0.6f * fade);
            /* Inside the ring: two lines when one would reach the slots (with models in
             * them a long name ran over the side slots, 4:3 most). */
            const float inner = 2.0f * (WHEEL_R - SLOT_R * HOT_GROW) - 40.0f;
            const char *name = gp_tr(weapon_select_name(show));
            if (gp_text_lines(inner, name, &t) <= 1)
                gp_text(0.0f, CENTRE_Y + 0.42f * t.size, name, &t);
            else
                gp_text_wrapped(0.0f, CENTRE_Y + 0.42f * t.size + 0.5f * t.size, inner, name, &t, 0.85f);
        }
    }
    gp_hud_end();
}
