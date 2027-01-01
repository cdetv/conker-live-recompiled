/*
 * The footprints the game's disc lacks (to-do 444; the user 2026-12-31: on the Windmill's hive "the characters footprints
 * don't show up properly, they instead show up as white squares").
 *
 * The game names a footprint by the ground (gravel, honey, mud, sand, snot, snow) and the foot (a shoe, a boot, a paw).
 * No multiplayer map has honey or snot, so of those only the story's boot was ever made: a paw or a shoe on them asks for
 * a file that is in no package, and the game draws the white square of a missing picture.
 *
 * So the player's PC makes them from the mud ones: the same print, each brightness given the colour the story's boot has
 * there. The pictures are DXT5 (128 x 128, no mips), whose colour blocks always have four steps between two colours,
 * so changing those two colours changes the picture; the see-through part stays as it is.
 */
#include <stdlib.h>
#include <string.h>

#include "foot_print.h"

#define PIXELS 16384u                   /* 128 x 128, a byte a pixel */
#define STOPS  10

/* From the darkest to the brightest: the first and last are the ends, those between the middles of eight equal parts. */
static const uint8_t k_honey[STOPS][3] = { { 167, 97, 0 }, { 219, 133, 1 }, { 249, 163, 1 }, { 253, 176, 1 }, { 254, 185, 1 },
                                           { 255, 192, 2 }, { 255, 200, 7 }, { 255, 220, 20 }, { 255, 251, 92 }, { 255, 255, 189 } };
static const uint8_t k_snot[STOPS][3] = { { 0, 91, 0 }, { 0, 114, 0 }, { 0, 137, 0 }, { 2, 150, 1 }, { 2, 161, 0 },
                                          { 3, 170, 1 }, { 3, 180, 1 }, { 5, 191, 3 }, { 61, 220, 55 }, { 157, 254, 152 } };

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* A 5:6:5 colour's brightness, 0 to 255. */
static int bright(uint32_t c)
{
    const int r = (int)(c >> 11 & 31u) * 255 / 31, g = (int)(c >> 5 & 63u) * 255 / 63, b = (int)(c & 31u) * 255 / 31;
    return (r * 299 + g * 587 + b * 114) / 1000;
}

/* The alpha of pixel i (0 to 15) of a DXT5 block. */
static int alpha_of(const uint8_t *b, int i)
{
    const int a0 = b[0], a1 = b[1], bit = i * 3;
    const uint32_t bits = b[2 + bit / 8] | (bit / 8 < 5 ? (uint32_t)b[3 + bit / 8] << 8 : 0u);
    const int k = (int)(bits >> (bit % 8) & 7u);
    if (k < 2)
        return k ? a1 : a0;
    if (a0 > a1)
        return ((8 - k) * a0 + (k - 1) * a1) / 7;
    return k == 6 ? 0 : k == 7 ? 255 : ((6 - k) * a0 + (k - 1) * a1) / 5;
}

static uint32_t coloured(const uint8_t (*k)[3], double rank)
{
    double at = rank * (STOPS - 2) + 0.5, f, v[3];
    int i, c;
    if (at < 1.0)                       /* the end parts are half as wide */
        at = (at - 0.5) * 2.0;
    else if (at > STOPS - 2)
        at = STOPS - 2 + (at - (STOPS - 2)) * 2.0;
    i = (int)at;
    if (i > STOPS - 2)
        i = STOPS - 2;
    f = at - i;
    for (c = 0; c < 3; c++)
        v[c] = k[i][c] + (k[i + 1][c] - k[i][c]) * f;
    return (uint32_t)(v[0] * 31.0 / 255.0 + 0.5) << 11 | (uint32_t)(v[1] * 63.0 / 255.0 + 0.5) << 5 | (uint32_t)(v[2] * 31.0 / 255.0 + 0.5);
}

int foot_print_make(uint8_t *file, size_t size, const char *out)
{
    const uint8_t (*k)[3] = strstr(out, "_honey") ? k_honey : strstr(out, "_snot") ? k_snot : NULL;
    uint32_t at, n[256] = { 0 }, all = 0, b;
    double rank[256];
    uint8_t *px;
    int i;

    /* two sections, the second (.gpu) the picture alone */
    if (!k || size < 0x180u || file[0x3D] != 2 || rd32(file + 0x40 + 0x28 + 0x10) != PIXELS || rd32(file + 0x40 + 0x28 + 0x24) != PIXELS)
        return 0;
    at = rd32(file + 0x38) + rd32(file + 0x40 + 0x24);
    if (at > size || size - at < PIXELS)
        return 0;
    px = file + at;
    for (b = 0; b < PIXELS; b += 16) {  /* how bright the print's pixels are */
        const int l0 = bright(rd32(px + b + 8) & 0xFFFFu), l1 = bright(rd32(px + b + 8) >> 16);
        const int step[4] = { l0, l1, (2 * l0 + l1) / 3, (l0 + 2 * l1) / 3 };
        const uint32_t pick = rd32(px + b + 12);
        for (i = 0; i < 16; i++)
            if (alpha_of(px + b, i) > 60) {
                n[step[pick >> (2 * i) & 3u]]++;
                all++;
            }
    }
    if (!all)
        return 0;
    for (i = 0, b = 0; i < 256; b += n[i++])
        rank[i] = (b + n[i] * 0.5) / all;
    for (b = 0; b < PIXELS; b += 16) {
        const uint32_t two = rd32(px + b + 8);
        const uint32_t c0 = coloured(k, rank[bright(two & 0xFFFFu)]), c1 = coloured(k, rank[bright(two >> 16)]);
        px[b + 8] = (uint8_t)c0;
        px[b + 9] = (uint8_t)(c0 >> 8);
        px[b + 10] = (uint8_t)c1;
        px[b + 11] = (uint8_t)(c1 >> 8);
    }
    return 1;
}
