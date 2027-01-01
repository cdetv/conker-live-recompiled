/* The multiplayer HUD's colour (to-do 545; hud_colour.h). The game's HUD pictures are all painted in shades of one blue,
 * 66CCFF (measured 2026-12-28 on RADAR, invSelectL / R, healthMarker, energy_bar_surround). recomp_manual.c puts the
 * toolkit's NV_HOST_FX_TINT round the HUD's own draws and texts; it turns that blue, in all its shades, into the colour
 * wanted and leaves everything else as it is: the team colours, white, the weapon and class pictures. */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hud_colour.h"
#include "settings.h"

static volatile LONG s_live = -1;       /* 0xRRGGBB while the picker is up (told every frame), -1 none */
static volatile LONG s_live_at;

static int hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static long packed_of(const char *s)
{
    long v = 0;
    int i;
    if (s && *s == '#')
        s++;
    for (i = 0; s && i < 6; i++) {
        const int d = hex(s[i]);
        if (d < 0)
            return -1;
        v = v << 4 | d;
    }
    return s && !s[6] ? v : -1;
}

static void unpack(long v, float rgb[3])
{
    rgb[0] = (float)(v >> 16 & 255) / 255.0f;
    rgb[1] = (float)(v >> 8 & 255) / 255.0f;
    rgb[2] = (float)(v & 255) / 255.0f;
}

static long pack(const float rgb[3])
{
    long v = 0;
    int i;
    for (i = 0; i < 3; i++) {
        const float c = rgb[i] < 0.0f ? 0.0f : rgb[i] > 1.0f ? 1.0f : rgb[i];
        v = v << 8 | (long)(c * 255.0f + 0.5f);
    }
    return v;
}

int hud_colour_parse(const char *s, float rgb[3])
{
    const long v = packed_of(s);
    unpack(v < 0 ? packed_of(HUD_COLOUR_DEFAULT) : v, rgb);
    return v >= 0;
}

void hud_colour_text(const float rgb[3], char out[8])
{
    snprintf(out, 8, "%06lx", (unsigned long)pack(rgb));
}

int hud_colour_now(float rgb[3])
{
    long v = s_live;
    if (v >= 0 && GetTickCount() - (DWORD)s_live_at > 500u)
        v = -1;                         /* the screen went another way (F2, a load): the saved colour */
    if (v < 0)
        v = packed_of(settings_live(HUD_COLOUR_KEY));
    if (v < 0)
        v = packed_of(HUD_COLOUR_DEFAULT);
    unpack(v, rgb);
    return v != packed_of(HUD_COLOUR_DEFAULT);
}

void hud_colour_live(const float *rgb)
{
    InterlockedExchange(&s_live_at, (LONG)GetTickCount());
    InterlockedExchange(&s_live, rgb ? (LONG)pack(rgb) : -1);
}

static float sat(float v)
{
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

void hud_colour_map(const float c[3], const float to[3], float out[3])
{
    static const float base[3] = { 0.4f, 0.8f, 1.0f };
    const float d = c[2] > c[0] ? c[2] - c[0] : 0.0f, q = d > 0.0001f ? d : 0.0001f;
    /* more colour in it than 66CCFF has at any shade: something else's blue (the X button painted into the weapon panel) */
    const float own = sat(1.0f - ((c[2] > 0.0001f ? d / c[2] : 0.0f) - 0.66f) / 0.12f);
    const float a = own * d * sat(1.0f - (c[1] > c[2] ? c[1] - c[2] : 0.0f) / q) * sat(1.0f - (c[0] > c[1] ? c[0] - c[1] : 0.0f) / q)
                  / (base[2] - base[0]);
    int i;
    for (i = 0; i < 3; i++)
        out[i] = sat(c[i] + a * (to[i] - base[i]));
}
