/*
 * G held in a multiplayer match: our grenade-kind picker (to-do 416; the input and the pick are
 * mp_keys.c's). The user (2026-12-10): "Holding G should select what grenade is used for the G
 * Quick-throw grenade key, but it should not actively switch to/equip it", and their answer the same
 * night: a small grenade-kind picker we draw while G is held (the game's font, mouse / keys steer it),
 * the weapon stays in hand; letting go picks the kind G's tap throws.
 *
 * The game's own mode wheel can't do it: it lists and sets the modes of the slot in hand
 * (0x0032E6F0 builds the list from [inv+0x34], the pick 0x0032FAB0 writes that slot's +8), so opening
 * it for the grenade would take the grenade out first.
 *
 * Drawn with the 1.0.0 page kit (game_page.h gp_hud_begin: the game's page font and backdrop) as a row
 * of the class's open kinds a little below the crosshair: the one pointed at bright and gold-white with
 * a soft glow under it, the others dim; the kind G throws now underlined.
 *
 * Since the user's look of 2026-12-10 ("mimic the games actual grenade wheel") the picker is the game's own
 * grenade wheel in the match HUD (mp_keys.c mp_keys_gpick_hud / _list); this row is only drawn when that wheel
 * wasn't (RECOMP_GPICK_GAME=0, or the HUD didn't draw it for a quarter of a second).
 */
#include <string.h>

#include "imgui.h"
#include "game_page.h"
#include "mp_keys.h"

#define ROW_Y        (-150.0f)     /* page units: below the crosshair (0 = the picture's middle) */
#define NAME_SIZE      26.0f
#define GAP            46.0f

static GpText style(float size, float r, float g, float b, float a)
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

static ImU32 col(float r, float g, float b, float a)
{
    const int A = (int)(a * 255.0f + 0.5f);
    return IM_COL32((int)(r * 255.0f + 0.5f), (int)(g * 255.0f + 0.5f), (int)(b * 255.0f + 0.5f),
                    A < 0 ? 0 : A > 255 ? 255 : A);
}

extern "C" void grenade_picker_draw(void *dev, unsigned w, unsigned h)
{
    MpGrenadePick v;
    float widths[MP_GPICK_MAX], total = 0.0f;

    if (!mp_keys_gpick_view(&v) || v.n <= 0 || !gp_hud_begin(dev, w, h))
        return;
    const float fade = v.fade;
    ImDrawList *dl = (ImDrawList *)gp_draw_list();
    const float k = gp_px_per_unit();
    for (int i = 0; i < v.n; i++) {
        const GpText t = style(i == v.hot ? NAME_SIZE * 1.12f : NAME_SIZE, 1, 1, 1, 1);
        widths[i] = gp_text_width(gp_tr(mp_keys_gpick_name(v.kind[i])), &t);
        total += widths[i];
    }
    total += GAP * (float)(v.n - 1);
    gp_backdrop_box(-0.5f * total - 40.0f, ROW_Y - 18.0f, 0.5f * total + 40.0f, ROW_Y + NAME_SIZE + 30.0f, 60.0f,
                    0.85f * fade);
    float x = -0.5f * total;
    for (int i = 0; i < v.n; i++) {
        const bool hot = i == v.hot, cur = i == v.cur;
        const float cx = x + 0.5f * widths[i];
        const char *name = gp_tr(mp_keys_gpick_name(v.kind[i]));
        if (hot) {
            /* a soft warm light under the name (the Weapon Selector's W-15 look, flat) */
            float px0, py0, px1, py1;
            gp_to_px(cx - 0.5f * widths[i] - 14.0f, ROW_Y + NAME_SIZE + 14.0f, &px0, &py0);
            gp_to_px(cx + 0.5f * widths[i] + 14.0f, ROW_Y - 10.0f, &px1, &py1);
            for (int s = 0; s < 6; s++) {
                const float grow = (float)s * 4.0f * k;
                dl->AddRectFilled(ImVec2(px0 - grow, py0 - grow), ImVec2(px1 + grow, py1 + grow),
                                  col(1.0f, 0.86f, 0.55f, 0.06f * fade), 10.0f * k + grow);
            }
        }
        const GpText t = hot ? style(NAME_SIZE * 1.12f, 1.0f, 0.95f, 0.78f, fade)
                             : style(NAME_SIZE, 0.78f, 0.78f, 0.74f, 0.75f * fade);
        gp_text(cx, ROW_Y + NAME_SIZE, name, &t);
        if (cur) {                      /* the kind G throws now */
            float px0, py, px1, py2;
            gp_to_px(cx - 0.5f * widths[i], ROW_Y - 6.0f, &px0, &py);
            gp_to_px(cx + 0.5f * widths[i], ROW_Y - 6.0f, &px1, &py2);
            dl->AddLine(ImVec2(px0, py), ImVec2(px1, py2), col(1.0f, 0.82f, 0.32f, 0.9f * fade), 3.0f * k);
        }
        x += widths[i] + GAP;
    }
    gp_hud_end();
}
