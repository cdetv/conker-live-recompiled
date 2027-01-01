/*
 * A custom multiplayer map's own picture (to-do 444; docs/berri-exe.md 3).
 *
 * A map file may hold a picture ("picture <file>.png" in its text, the PNG beside it: a shot of the map, 256 x 512 as the
 * original maps' pictures, any other size is fitted). The game draws the map list's picture from a texture package of its
 * own, aid\texture\frontend\MPlevelpictures\<map>\default.rba: the disc's are stored unpacked, one DXT5 picture of 256 x 512
 * without smaller copies, its pixels the file's last 128 KB; its alpha is the soft frame round it (0 at the edges). Ours is
 * the player's own MPFortress file with that alpha, other colours and another name in it, written to <save dir>\assets\mappics\ and served from there (caff_redirect.c). Its folder's name comes
 * from the PNG's bytes, so a changed picture is another file and two maps never meet.
 *
 * Plain C, no Windows picture decoder: the native Linux game shows them too.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "caff.h"
#include "map_files.h"
#include "map_picture.h"

#define PIC_W 256u
#define PIC_H 512u
#define PIC_BYTES (PIC_W * PIC_H)       /* DXT5: a byte a pixel */
#define TEMPLATE "MPFortress"           /* ten letters, as "MP_" + 7 hex */

extern const char *caff_redirect_dirs(const char **save_dir);                   /* caff_redirect.c */
extern int caff_redirect_extra(const char *rel, const char *host);

/* ── PNG ─────────────────────────────────────────────────────────────────────────────────────────────────────────── */

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static int paeth(int a, int b, int c)
{
    const int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

uint8_t *png_read(const uint8_t *png, size_t n, uint32_t *wo, uint32_t *ho)
{
    static const uint8_t magic[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    const uint8_t *pal = NULL, *tr = NULL;
    uint8_t *idat = NULL, *raw = NULL, *out = NULL;
    uint32_t w = 0, h = 0, type = 0, npal = 0, ntr = 0, ch, x, y;
    size_t at = 8, ni = 0, line;

    if (n < 33 || memcmp(png, magic, 8) || memcmp(png + 12, "IHDR", 4))
        return NULL;
    w = be32(png + 16);
    h = be32(png + 20);
    type = png[25];
    if (!w || !h || w > 8192 || h > 8192 || png[24] != 8 || png[28] || (type != 0 && type != 2 && type != 3 && type != 4 && type != 6)
        || !(idat = malloc(n)))
        return NULL;
    while (at + 12 <= n) {
        const uint32_t l = be32(png + at);
        const uint8_t *t = png + at + 4, *d = png + at + 8;
        if (l > n - at - 12)
            break;
        if (!memcmp(t, "IDAT", 4)) {
            memcpy(idat + ni, d, l);
            ni += l;
        } else if (!memcmp(t, "PLTE", 4)) {
            pal = d;
            npal = l / 3;
        } else if (!memcmp(t, "tRNS", 4)) {
            tr = d;
            ntr = l;
        }
        at += 12 + (size_t)l;
    }
    ch = type == 0 || type == 3 ? 1 : type == 4 ? 2 : type == 2 ? 3 : 4;
    line = 1 + (size_t)w * ch;
    raw = malloc(line * h);
    out = malloc((size_t)w * h * 4);
    if (!raw || !out || ni < 6 || (type == 3 && !pal) || zip_inflate(idat + 2, ni - 2, raw, line * h)) {
        free(idat);
        free(raw);
        free(out);
        return NULL;
    }
    for (y = 0; y < h; y++) {
        uint8_t *r = raw + line * y + 1;
        const uint8_t *up = y ? r - line : NULL;
        const int f = r[-1];
        for (x = 0; x < line - 1; x++) {
            const int a = x >= ch ? r[x - ch] : 0, b = up ? up[x] : 0, c = up && x >= ch ? up[x - ch] : 0;
            r[x] = (uint8_t)(r[x] + (f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : f == 4 ? paeth(a, b, c) : 0));
        }
        for (x = 0; x < w; x++) {
            const uint8_t *s = r + (size_t)x * ch;
            uint8_t *o = out + ((size_t)y * w + x) * 4;
            if (type == 3) {
                const uint32_t k = s[0] < npal ? s[0] : 0;
                o[0] = pal[k * 3]; o[1] = pal[k * 3 + 1]; o[2] = pal[k * 3 + 2];
                o[3] = k < ntr ? tr[k] : 255;
            } else {
                o[0] = s[0];
                o[1] = ch >= 3 ? s[1] : s[0];
                o[2] = ch >= 3 ? s[2] : s[0];
                o[3] = ch == 2 ? s[1] : ch == 4 ? s[3] : 255;
            }
        }
    }
    free(idat);
    free(raw);
    *wo = w;
    *ho = h;
    return out;
}

void picture_resize(const uint8_t *in, uint32_t w, uint32_t h, uint8_t *out, uint32_t ow, uint32_t oh)
{
    uint32_t x, y, i, j, c;
    for (y = 0; y < oh; y++) {
        const double y0 = (double)y * h / oh, y1 = (double)(y + 1) * h / oh;
        for (x = 0; x < ow; x++) {
            const double x0 = (double)x * w / ow, x1 = (double)(x + 1) * w / ow;
            double sum[4] = { 0, 0, 0, 0 }, all = 0;
            for (j = (uint32_t)y0; j < h && j < y1; j++) {
                const double ky = (j + 1 < y1 ? j + 1 : y1) - (j > y0 ? j : y0);
                for (i = (uint32_t)x0; i < w && i < x1; i++) {
                    const double k = ky * ((i + 1 < x1 ? i + 1 : x1) - (i > x0 ? i : x0));
                    const uint8_t *s = in + ((size_t)j * w + i) * 4;
                    for (c = 0; c < 4; c++)
                        sum[c] += k * s[c];
                    all += k;
                }
            }
            for (c = 0; c < 4; c++)
                out[((size_t)y * ow + x) * 4 + c] = (uint8_t)(all > 0 ? sum[c] / all + 0.5 : 0);
        }
    }
}

/* ── DXT5 ───────────────────────────────────────────────────────────────────────────────────────────────── */

static uint32_t to565(const float *c)
{
    const int r = (int)(c[0] * 31.0f / 255.0f + 0.5f), g = (int)(c[1] * 63.0f / 255.0f + 0.5f), b = (int)(c[2] * 31.0f / 255.0f + 0.5f);
    return (uint32_t)((r < 0 ? 0 : r > 31 ? 31 : r) << 11 | (g < 0 ? 0 : g > 63 ? 63 : g) << 5 | (b < 0 ? 0 : b > 31 ? 31 : b));
}

static void from565(uint32_t v, float *c)
{
    c[0] = (float)((v >> 11) * 255u) / 31.0f;
    c[1] = (float)((v >> 5 & 63u) * 255u) / 63.0f;
    c[2] = (float)((v & 31u) * 255u) / 31.0f;
}

/* The 16 pixels' nearest of the four colours between a and b: the error, the two bits of each into *bits. */
static float pick(const float px[16][3], uint32_t a, uint32_t b, uint32_t *bits)
{
    float p[4][3], err = 0;
    int i, k, c;
    from565(a, p[0]);
    from565(b, p[1]);
    for (c = 0; c < 3; c++) {
        p[2][c] = (2 * p[0][c] + p[1][c]) / 3;
        p[3][c] = (p[0][c] + 2 * p[1][c]) / 3;
    }
    *bits = 0;
    for (i = 0; i < 16; i++) {
        float best = 1e30f;
        int at = 0;
        for (k = 0; k < 4; k++) {
            const float r = px[i][0] - p[k][0], g = px[i][1] - p[k][1], l = px[i][2] - p[k][2], d = r * r + 2 * g * g + l * l;
            if (d < best) {
                best = d;
                at = k;
            }
        }
        *bits |= (uint32_t)at << (2 * i);
        err += best;
    }
    return err;
}

/* Only the colours: the alpha (the first 8 bytes) stays the original picture's, its soft frame. */
static void block(const uint8_t *rgba, uint32_t w, uint8_t *o)
{
    static const float part[4] = { 1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f };     /* how much of colour a */
    float px[16][3], mean[3] = { 0, 0, 0 }, cov[6] = { 0 }, ax[3] = { 1, 1, 1 }, lo = 1e30f, hi = -1e30f, e0[3], e1[3], err;
    uint32_t a, b, bits;
    int i, c, it;
    for (i = 0; i < 16; i++)
        for (c = 0; c < 3; c++)
            mean[c] += (px[i][c] = rgba[((size_t)(i >> 2) * w + (i & 3)) * 4 + c]) / 16.0f;
    for (i = 0; i < 16; i++) {
        const float r = px[i][0] - mean[0], g = px[i][1] - mean[1], l = px[i][2] - mean[2];
        cov[0] += r * r; cov[1] += r * g; cov[2] += r * l; cov[3] += g * g; cov[4] += g * l; cov[5] += l * l;
    }
    for (it = 0; it < 8; it++) {        /* the direction the colours spread in */
        const float x = cov[0] * ax[0] + cov[1] * ax[1] + cov[2] * ax[2], y = cov[1] * ax[0] + cov[3] * ax[1] + cov[4] * ax[2],
                    z = cov[2] * ax[0] + cov[4] * ax[1] + cov[5] * ax[2];
        const float ar = x < 0 ? -x : x, ag = y < 0 ? -y : y, ab = z < 0 ? -z : z, m = ar > ag ? (ar > ab ? ar : ab) : ag > ab ? ag : ab;
        if (m < 1e-6f)
            break;
        ax[0] = x / m; ax[1] = y / m; ax[2] = z / m;
    }
    {
        const float l2 = ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2];
        for (i = 0; i < 16; i++) {
            const float t = ((px[i][0] - mean[0]) * ax[0] + (px[i][1] - mean[1]) * ax[1] + (px[i][2] - mean[2]) * ax[2]) / l2;
            if (t < lo) lo = t;
            if (t > hi) hi = t;
        }
    }
    for (c = 0; c < 3; c++) {
        e0[c] = mean[c] + ax[c] * hi;
        e1[c] = mean[c] + ax[c] * lo;
    }
    a = to565(e0);
    b = to565(e1);
    err = pick(px, a, b, &bits);
    for (it = 0; it < 3; it++) {        /* the two ends that fit that choice best (least squares), as long as it helps */
        float aa = 0, ab = 0, bb = 0, ra[3] = { 0, 0, 0 }, rb[3] = { 0, 0, 0 }, det, er;
        uint32_t na, nb, nbits;
        for (i = 0; i < 16; i++) {
            const float u = part[bits >> (2 * i) & 3u], v = 1.0f - u;
            aa += u * u; ab += u * v; bb += v * v;
            for (c = 0; c < 3; c++) {
                ra[c] += u * px[i][c];
                rb[c] += v * px[i][c];
            }
        }
        det = aa * bb - ab * ab;
        if (det < 1e-4f)
            break;
        for (c = 0; c < 3; c++) {
            e0[c] = (ra[c] * bb - rb[c] * ab) / det;
            e1[c] = (rb[c] * aa - ra[c] * ab) / det;
        }
        na = to565(e0);
        nb = to565(e1);
        er = pick(px, na, nb, &nbits);
        if (er >= err)
            break;
        err = er;
        a = na;
        b = nb;
        bits = nbits;
    }
    o[8] = (uint8_t)a; o[9] = (uint8_t)(a >> 8); o[10] = (uint8_t)b; o[11] = (uint8_t)(b >> 8);
    for (i = 0; i < 4; i++)
        o[12 + i] = (uint8_t)(bits >> (8 * i));
}

/* ── The game's file ─────────────────────────────────────────────────────────────────────────────────────────────── */

/* The disc's MPFortress picture with ours in it, malloc'd; NULL with *why. */
static uint8_t *build(const char *game, const char *folder, const uint8_t *png, size_t n, size_t *size, const char **why)
{
    char path[MAP_PATH_CAP];
    uint8_t *file = NULL, *rgba, *fit = NULL;
    uint32_t w, h, x, y;
    size_t i, nf;

    *why = "it isn't an 8-bit PNG that can be read";
    if (!(rgba = png_read(png, n, &w, &h)))
        return NULL;
    *why = "the game's own picture " TEMPLATE " isn't as expected";
    snprintf(path, sizeof path, "%s\\dvddata\\aid\\texture\\frontend\\MPlevelpictures\\" TEMPLATE "\\default.rba", game);
    if (caff_read_file(path, &file, &nf) || nf < PIC_BYTES + 0x1C0u || nf > PIC_BYTES + 0x1000u || memcmp(file, "CAFF", 4)
        || file[0x1A0] != 0x0F || file[0x1AC] || file[0x1AD] != 1 || file[0x1AE] || file[0x1AF] != 2
        || !(fit = malloc((size_t)PIC_W * PIC_H * 4))) {
        free(rgba);
        free(file);
        free(fit);
        return NULL;
    }
    for (i = 0x180; i + 10 < nf - PIC_BYTES; i++)       /* its name: the path it was made from */
        if (!memcmp(file + i, TEMPLATE, 10))
            memcpy(file + i, folder, 10);
    /* the pixels: the .gpu section, after the header (0x180) and .data */
    {
        const uint32_t data = file[0x50] | (uint32_t)file[0x51] << 8 | (uint32_t)file[0x52] << 16;
        uint8_t *px = file + 0x180 + data;
        if (0x180 + (size_t)data + PIC_BYTES > nf) {
            free(rgba);
            free(file);
            free(fit);
            return NULL;
        }
        picture_resize(rgba, w, h, fit, PIC_W, PIC_H);
        for (y = 0; y < PIC_H; y += 4)
            for (x = 0; x < PIC_W; x += 4)
                block(fit + ((size_t)y * PIC_W + x) * 4, PIC_W, px + ((size_t)(y / 4) * (PIC_W / 4) + x / 4) * 16);
    }
    free(rgba);
    free(fit);
    *size = nf;
    return file;
}

int map_picture_folder(const char *map_path, const char *name, char out[11])
{
    const char *save, *game = caff_redirect_dirs(&save), *why = "";
    char host[MAP_PATH_CAP], rel[96];   /* ("a": the second way of making them; the first, without the frame, never shipped) */
    static char said[MAP_PATH_CAP];
    uint32_t h = 2166136261u;
    uint8_t *png, *file;
    size_t n, i, nf;

    if (!game || !save)
        return 0;
    if (!(png = map_file_take(map_path, name, &n))) {
        if (strcmp(said, map_path))
            fprintf(stderr, "[CMAP] picture %s of %s: not there\n", name, map_path);
        snprintf(said, sizeof said, "%s", map_path);
        return 0;
    }
    for (i = 0; i < n; i++)
        h = (h ^ png[i]) * 16777619u;
    snprintf(out, 11, "MP_%07X", (h ^ h >> 28) & 0x0FFFFFFFu);
    snprintf(rel, sizeof rel, "texture\\frontend\\MPlevelpictures\\%s\\default.rba", out);
    snprintf(host, sizeof host, "%s\\assets\\mappics\\%sa.rba", save, out);
    if (!caff_file_exists(host)) {
        if (!(file = build(game, out, png, n, &nf, &why)) || caff_make_parent_dirs(host) || caff_write_file(host, file, nf)) {
            if (strcmp(said, map_path))
                fprintf(stderr, "[CMAP] picture %s of %s: %s\n", name, map_path, file ? "can't be written to the cache" : why);
            snprintf(said, sizeof said, "%s", map_path);
            free(file);
            free(png);
            return 0;
        }
        fprintf(stderr, "[CMAP] picture %s: made as %s (%zu bytes)\n", name, out, nf);
        free(file);
    }
    free(png);
    return caff_redirect_extra(rel, host);
}
