/*
 * The weapon panel's ability badge on top of the ability's icon (the user 2026-12-25: "the selected ability is
 * overlapping on top of the controller bind, making it hard to read. Can we make it so the bind shows on top").
 *
 * The badge (the X button; a set's Square / Y, the keyboard's key: prompt_set.c) is painted into the panel's
 * picture, and the match HUD draws the selected ability's icon after the panel (0x001CC030), over half of the badge.
 * So right after the icon (the quad 0x001CAAA0 called from 0x001C973C, returning to 0x001C9741) the badge is drawn
 * once more, as a picture of its own on the same spot:
 *  - the picture is the multiplayer B button's, "userInterface\B_BUTT", which is in the multiplayer package and which
 *    nothing of the game's shows (docs/research/button-prompt-uses.md O4): every button set puts its X badge on it
 *    (scripts/make_prompt_pack.py), the keyboard's set the Abilities key (prompt_keys.c). Without a set showing it
 *    would be a B: nothing is drawn then, and the game's own badge stays under the icon;
 *  - looked up by name as the game looks its panel up every frame (0x00075D90: cdecl, the name, esi = where the
 *    record goes; the texture is [rec + 0x1C], or [[rec + 0x1C]] for a record of type 4);
 *  - drawn by the game's textured quad 0x001CAD90 (edi = 3, eax = 0; four corner pointers, the texture, the colour,
 *    2, 4, 0, 2, the shadow flag; the caller pops), with the icon's colour (white, the HUD's fade as its alpha).
 * A first try drew the badge's square of the panel picture again: the panel's ring and its see-through fill came
 * with it, a visible patch on the icon (seen 2026-12-25).
 * One player on the screen: the badge's middle at (437.7, 396.1), 23 across, the icon round (453,415). Split screen's
 * first view: (81.75, 111), three quarters the size, the icon round (95,125). The second view's panel is mirrored:
 * left as it is. RECOMP_BADGE_TOP=0: the game's order.
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "prompt_set.h"

#define RET_ABILITY_ICON 0x001C9741u
#define BADGE_HALF       11.5f          /* half the badge picture's side on the screen (640 x 480), one player */

extern void sub_00075D90(void);
extern void sub_001CAD90(void);

typedef struct {
    float icon_x, icon_y;               /* the ability icon's middle on the screen: tells the layouts apart */
    float x, y, scale;                  /* the badge's middle and its scale */
} Layout;
static const Layout k_layout[] = {
    { 453.0f, 415.0f, 437.7f, 396.1f, 1.0f },       /* one player: invSelectL at (335,340), the badge at (102.7, 56.1) */
    { 95.0f,  125.0f, 81.75f, 111.0f, 0.75f },      /* split screen's first view: invSelectMultiL at (39,102), (57, 12) */
};
static const char k_name[] = "..\\userInterface\\B_BUTT";

static int badge_top_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_BADGE_TOP");
        on = !(e && *e == '0');
    }
    return on;
}

/* esp: the stack as the icon's quad call found it (the return address, then its arguments). After that call. */
void mp_badge_top(uint32_t esp)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_ebp = g_ebp, r_esp = g_esp;
    const Layout *l = NULL;
    uint32_t rec, tex = 0, buf, colour;
    float cx = 0.0f, cy = 0.0f, h;
    static int told;
    int i;

    if (MEM32(esp) != RET_ABILITY_ICON || !badge_top_on() || !prompt_set_shown())
        return;
    for (i = 0; i < 4; i++) {
        const uint32_t p = MEM32(esp + 4u + 4u * (uint32_t)i);
        cx += MEMF(p) * 0.25f;
        cy += MEMF(p + 4u) * 0.25f;
    }
    for (i = 0; i < (int)(sizeof k_layout / sizeof k_layout[0]); i++)
        if (fabsf(cx - k_layout[i].icon_x) < 3.0f && fabsf(cy - k_layout[i].icon_y) < 3.0f)
            l = &k_layout[i];
    if (!l)
        return;
    colour = MEM32(esp + 4u + 5u * 4u);

    /* The badge's picture: its name and the record's place on the stack, above what we push. */
    g_esp = (g_esp - 0xC0u) & ~15u;
    buf = g_esp + 0x40u;
    for (i = 0; i < (int)sizeof k_name; i++)
        MEM8(buf + 0x30u + (uint32_t)i) = (uint8_t)k_name[i];
    MEM32(buf + 0x28u) = 0;
    g_esi = buf + 0x28u;
    g_esp -= 4; MEM32(g_esp) = buf + 0x30u;
    g_esp -= 4; MEM32(g_esp) = 0;
    sub_00075D90();
    g_esp += 4;
    rec = MEM32(buf + 0x28u);
    if (rec >= 0x00010000u) {
        const uint32_t type = MEM32(rec + 4u);
        if (type == 0u || type == 2u || type == 3u)
            tex = MEM32(rec + 0x1Cu);
        else if (type == 4u && MEM32(rec + 0x1Cu))
            tex = MEM32(MEM32(rec + 0x1Cu));
    }
    if (tex) {
        const uint32_t args[11] = { buf, buf + 8u, buf + 0x10u, buf + 0x18u, tex, colour, 2u, 4u, 0u, 2u, 0u };
        h = BADGE_HALF * l->scale;
        MEMF(buf) = l->x - h;          MEMF(buf + 4u) = l->y - h;       /* top left */
        MEMF(buf + 8u) = l->x + h;     MEMF(buf + 0xCu) = l->y - h;     /* top right */
        MEMF(buf + 0x10u) = l->x - h;  MEMF(buf + 0x14u) = l->y + h;    /* bottom left */
        MEMF(buf + 0x18u) = l->x + h;  MEMF(buf + 0x1Cu) = l->y + h;    /* bottom right */
        for (i = 10; i >= 0; i--) {
            g_esp -= 4;
            MEM32(g_esp) = args[i];
        }
        g_esp -= 4; MEM32(g_esp) = 0;
        g_eax = 0;
        g_edi = 3;
        sub_001CAD90();
    }
    if (!told) {
        told = 1;
        if (tex)
            fprintf(stderr, "[MPHUD] the ability's badge is drawn again on top of its icon\n");
        else
            fprintf(stderr, "[MPHUD] no picture %s (record %08X): the ability's badge stays under its icon\n",
                    k_name, rec);
    }
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp;
}
