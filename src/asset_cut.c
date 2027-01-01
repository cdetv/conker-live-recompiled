/*
 * Pieces cut out of a level's world (asset_cut.h; docs/berri-editor.md 9). Needs only caff.h: the game and the Berri Editor
 * both compile it.
 *
 * How a piece can stand in any level: a level's world is one ready-made command list for the graphics chip, and every material
 * in it starts with a complete set-up of its own: vertex program and constants (per vertex buffer), combiners, texture stages.
 * So the cut takes those commands as they are, the piece's corners and the pictures' bytes. berri_asset.c puts them into the
 * game's memory and has the game play them just before the level's own list.
 *
 * The world's scene graph (one node: +4 its kind, +0x14 / +0x18 child and next, +0x1C the parent): N_LIST holds the command
 * list (+0x38 its two passes, +0x40 their sizes), under it the vertex buffers (N_VB: +0x30 the arrays' rows, +0x38 the
 * scales' block, +0x48 its set-up), the materials (N_MAT: +0x30 its pictures, +0x5C its set-up) and the pieces (N_PIECE:
 * +0x58 bounds, +0x70 / +0x74 its commands).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asset_cut.h"

#ifndef _WIN32
#include <strings.h>
#define _strnicmp strncasecmp
#define _stricmp strcasecmp
#endif

/* ── The map's line ──────────────────────────────────────────────────────────────────────────────────────────────── */

static const char *const SOLID_WORD[] = { "own", "box", "round", "none" };

/* "cut <n>,<x>,..": 1 = read, 0 = there is none, -1 = there is one that can't be right (then the whole line isn't: the piece without its cut could be half a level) */
static int ring_read(const char *line, CutRing *r)
{
    const char *s = line;
    char *e;
    long v[7 + CUT_RING_MAX * 2];
    static const long most[7] = { CUT_RING_MAX, 9999999, 9999999, 9999999, 36000, 9000, 9999999 };
    double area = 0;
    int i, n = 7;
    memset(r, 0, sizeof *r);
    do
        s = strstr(s, " cut ");
    while (s && *(s += 5) != '-' && (*s < '0' || *s > '9'));
    if (!s)
        return 0;
    for (i = 0; i < n; i++, s = e + 1) {
        v[i] = strtol(s, &e, 10);
        if (e == s || labs(v[i]) > (i < 7 ? most[i] : 99999L))
            return -1;
        if (!i && v[0] < 3)
            return -1;
        if (!i)
            n = 7 + 2 * (int)v[0];
        if (i + 1 < n ? *e != ',' : *e && *e != ' ' && *e != 13 && *e != 10)
            return -1;
    }
    if (v[6] < 0)
        return -1;
    r->n = (int)v[0];
    for (i = 0; i < 3; i++)
        r->eye[i] = (int)v[1 + i];
    r->yaw = (int)v[4];
    r->pitch = (int)v[5];
    r->deep = (int)v[6];
    for (i = 0; i < r->n * 2; i++)
        r->at[i / 2][i % 2] = (int)v[7 + i];
    for (i = 0; i < r->n; i++)
        area += (double)r->at[i][0] * r->at[(i + 1) % r->n][1] - (double)r->at[(i + 1) % r->n][0] * r->at[i][1];
    return area > 1 || area < -1 ? 1 : -1;
}

int cut_ring_write(const CutRing *r, char *buf, size_t cap)
{
    int i, n;
    if (cap)
        *buf = 0;
    if (r->n < 3 || r->n > CUT_RING_MAX)
        return 1;
    n = snprintf(buf, cap, " cut %d,%d,%d,%d,%d,%d,%d", r->n, r->eye[0], r->eye[1], r->eye[2], r->yaw, r->pitch, r->deep);
    for (i = 0; i < r->n && n > 0 && (size_t)n < cap; i++)
        n += snprintf(buf + n, cap - (size_t)n, ",%d,%d", r->at[i][0], r->at[i][1]);
    return n > 0 && (size_t)n < cap;
}

static int ring_same(const CutRing *a, const CutRing *b)
{
    return a->n == b->n && (!a->n || (!memcmp(a->eye, b->eye, sizeof a->eye) && a->yaw == b->yaw && a->pitch == b->pitch && a->deep == b->deep
                                      && !memcmp(a->at, b->at, (size_t)a->n * sizeof a->at[0])));
}

int cut_line_read(const char *line, CutLine *q)
{
    const char *s = strstr(line, " solid ");
    char kw[16];
    int i;
    memset(q, 0, sizeof *q);
    q->surface = -1;
    q->tint[0] = q->tint[1] = q->tint[2] = 1.0f;
    for (i = 1; s && i < 4; i++)
        if (!strncmp(s + 7, SOLID_WORD[i], strlen(SOLID_WORD[i])))
            q->solid = i;
    if (ring_read(line, &q->ring) < 0)
        return 0;
    return sscanf(line, "%15s %39s %759s %f %f %f %f %f %f %f %f %f %f %f %d %f %f %f %f %f", kw, q->level, q->mat, &q->box[0], &q->box[1], &q->box[2],
                  &q->box[3], &q->box[4], &q->box[5], &q->p[0], &q->p[1], &q->p[2], &q->yaw, &q->scale, &q->surface, &q->tint[0],
                  &q->tint[1], &q->tint[2], &q->tilt, &q->lean) >= 14 && !strcmp(kw, "asset") && !strpbrk(q->level, "\\/:.*?") && q->scale > 0.0f;
}

int cut_line_of_part(const char *line, const char *world, float big, CutLine *q)
{
    char kw[16], name[96], without[32] = "-", buf[256], *w, *at;
    float solid = 0.0f, scale = 1.0f;
    memset(q, 0, sizeof *q);
    q->surface = -1;
    q->tint[0] = q->tint[1] = q->tint[2] = 1.0f;
    snprintf(buf, sizeof buf, "%s", line);
    if (sscanf(buf, "%15s", kw) != 1 || strcmp(kw, "levelpart") || strstr(buf, " opens ") || strstr(buf, " deck "))
        return 0;
    if ((w = strstr(buf, " solid ")) != NULL)
        solid = (float)atof(w + 7);
    if ((w = strstr(buf, " without ")) != NULL)
        sscanf(w + 9, "%31s", without);
    for (w = strstr(buf, "levelpart"); w && *w; w++)        /* only the numbers: up to the first word behind the model */
        if (!strncmp(w, " solid ", 7) || !strncmp(w, " without ", 9) || !strncmp(w, " gate ", 6) || !strncmp(w, " after ", 7) || !strncmp(w, " still", 6))
            *w-- = 0;
    if (sscanf(buf, "%*s %95s %f %f %f %f %f %f %f", name, &q->p[0], &q->p[1], &q->p[2], &q->yaw, &scale, &q->tilt, &q->lean) < 4 || strstr(name, ".."))
        return 0;
    if ((at = strchr(name, '@')) != NULL)
        *at++ = 0;
    snprintf(q->level, sizeof q->level, "%s", at ? at : world ? world : "");
    q->scale = (solid > 0.0f ? solid : scale) * big;
    if (!q->level[0] || strpbrk(q->level, "\\/:.*?") || !(q->scale > 0.0f) || strchr(name, ':') || strchr(without, ':'))
        return 0;
    return snprintf(q->mat, sizeof q->mat, "part:%s:%s", name, without) < (int)sizeof q->mat;
}

int cut_line_write(const CutLine *q, char *buf, size_t cap)
{
    int n = snprintf(buf, cap, "asset %s %s %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.2f %.3f %d %.2f %.2f %.2f", q->level, q->mat,
                           (double)q->box[0], (double)q->box[1], (double)q->box[2], (double)q->box[3], (double)q->box[4], (double)q->box[5],
                           (double)q->p[0], (double)q->p[1], (double)q->p[2], (double)q->yaw, (double)q->scale, q->surface,
                           (double)q->tint[0], (double)q->tint[1], (double)q->tint[2]);
    if (n > 0 && (size_t)n < cap && (q->tilt != 0.0f || q->lean != 0.0f))
        n += snprintf(buf + n, cap - (size_t)n, " %.1f %.1f", (double)q->tilt, (double)q->lean);
    if (n > 0 && (size_t)n < cap && q->solid > 0 && q->solid < 4)
        n += snprintf(buf + n, cap - (size_t)n, " solid %s", SOLID_WORD[q->solid]);
    return n > 0 && (size_t)n < cap && cut_ring_write(&q->ring, buf + n, cap - (size_t)n);
}

static long tenth(float v) { return lroundf(v * 10.0f); }

int cut_line_same(const CutLine *a, const CutLine *b)
{
    int i;
    for (i = 0; i < 6; i++)
        if (tenth(a->box[i]) != tenth(b->box[i]))
            return 0;
    return a->solid == b->solid && !_stricmp(a->level, b->level) && !_stricmp(a->mat, b->mat) && ring_same(&a->ring, &b->ring);
}

uint64_t cut_line_key(const CutLine *l)
{
    char s[CUT_LINE_MAX];
    uint64_t h = 0xCBF29CE484222325ull;
    const char *c;
    snprintf(s, sizeof s, "%d %s %s %ld %ld %ld %ld %ld %ld", CUT_VERSION, l->level, l->mat, tenth(l->box[0]), tenth(l->box[1]), tenth(l->box[2]),
             tenth(l->box[3]), tenth(l->box[4]), tenth(l->box[5]));
    if (l->solid && strlen(s) + 10u < sizeof s)         /* (nothing for its own shape: the pieces kept before 2026-12-29 stay right) */
        snprintf(s + strlen(s), sizeof s - strlen(s), " solid%d", l->solid);
    for (c = s; *c; c++)
        h = (h ^ (uint8_t)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c)) * 0x100000001B3ull;
    if (l->ring.n) {                                    /* (nothing without one, for the same reason; by itself: `s` can be full) */
        char r[CUT_RING_TEXT];
        cut_ring_write(&l->ring, r, sizeof r);
        h = (h ^ 2u) * 0x100000001B3ull;                /* (2: solid from both sides; raise it when the same ring gives another piece) */
        for (c = r; *c; c++)
            h = (h ^ (uint8_t)*c) * 0x100000001B3ull;
    }
    return h;
}

/* ── A package as one address space ──────────────────────────────────────────────────────────────────────────────── */

typedef struct {
    uint8_t  *b;
    size_t   n;
    uint32_t *part_at, *part_end;
    uint32_t parts;
    const CaffPkg *pkg;
    uint32_t sg, names, nname;      /* the world's scene graph; its table of names (12 bytes each) */
} Img;

static int ok(const Img *I, uint32_t a, uint32_t n) { return a > 0 && (uint64_t)a + n <= I->n; }
static uint32_t rd32(const Img *I, uint32_t a) { uint32_t v = 0; if (ok(I, a, 4)) memcpy(&v, I->b + a, 4); return v; }
static uint16_t rd16(const Img *I, uint32_t a) { uint16_t v = 0; if (ok(I, a, 2)) memcpy(&v, I->b + a, 2); return v; }
static float rdf(const Img *I, uint32_t a) { float v = 0; if (ok(I, a, 4)) memcpy(&v, I->b + a, 4); return v; }
static const char *rds(const Img *I, uint32_t a) { return ok(I, a, 1) && memchr(I->b + a, 0, I->n - a) ? (const char *)I->b + a : ""; }

static void img_close(Img *I) { free(I->b); free(I->part_at); free(I->part_end); memset(I, 0, sizeof *I); }

static int img_open(Img *I, const CaffPkg *pkg)
{
    CaffInfo in;
    size_t n;
    const uint8_t *raw = caff_bytes(pkg, &n);
    uint32_t i, k;
    memset(I, 0, sizeof *I);
    caff_info(pkg, &in);
    I->b = (uint8_t *)malloc(n);
    I->part_at = (uint32_t *)calloc(in.parts + 1u, 4);
    I->part_end = (uint32_t *)calloc(in.parts + 1u, 4);
    if (!I->b || !I->part_at || !I->part_end) {
        img_close(I);
        return 0;
    }
    memcpy(I->b, raw, n);
    I->n = n;
    I->pkg = pkg;
    I->parts = in.parts;
    for (i = 1; i <= in.parts; i++) {
        CaffPart p;
        if (!caff_part(pkg, i, &p)) {
            I->part_at[i] = (uint32_t)(p.bytes - raw);
            I->part_end[i] = I->part_at[i] + p.size;
        }
    }
    for (i = 0; i < in.relocs; i++) {
        uint32_t src, dst, cnt;
        const uint8_t *o;
        if (caff_reloc(pkg, i, &src, &dst, &cnt, &o) || src > in.parts || dst > in.parts)
            continue;
        for (k = 0; k < cnt; k++) {
            uint32_t off, v;
            memcpy(&off, o + 4u * k, 4);
            if (!ok(I, I->part_at[src] + off, 4))
                continue;
            v = rd32(I, I->part_at[src] + off) + I->part_at[dst];
            memcpy(I->b + I->part_at[src] + off, &v, 4);
        }
    }
    return 1;
}

static uint32_t img_find(const Img *I, const char *name)
{
    CaffDirEntry e;
    int i = caff_find(I->pkg, name);
    return i >= 0 && !caff_dir_entry(I->pkg, i, &e) && e.part && e.part <= I->parts ? I->part_at[e.part] + e.offset : 0;
}

static uint32_t part_end_of(const Img *I, uint32_t a)
{
    uint32_t i;
    for (i = 1; i <= I->parts; i++)
        if (a >= I->part_at[i] && a < I->part_end[i])
            return I->part_end[i];
    return 0;
}

/* ── The level: its pieces of world and their materials ──────────────────────────────────────────────────────────── */

enum { N_VB = 1, N_PIECE = 4, N_MAT = 0x0A, N_MATVIS = 0x0B, N_VB2 = 0x10, N_LIST = 0x14 };

typedef struct { uint32_t node, mat, list; const char *name; float lo[3], hi[3]; } Ref;

struct CutLevel {
    Img   I;
    char  level[40];
    float scale;
    Ref   *ref;
    int   nref;
};

static uint32_t up_to(const Img *I, uint32_t o, uint16_t a, uint16_t b)
{
    int i;
    for (i = 0; i < 60; i++) {
        o = rd32(I, o + 0x1C);
        if (!ok(I, o, 0x20))
            return 0;
        if (rd16(I, o + 4) == a || rd16(I, o + 4) == b)
            return o;
    }
    return 0;
}

static uint32_t *nodes_of(const Img *I, uint32_t sg, int *count)
{
    uint8_t *seen = (uint8_t *)calloc(I->n / 4 + 1, 1);
    uint32_t *st = (uint32_t *)malloc(65536u * 4u), *out = (uint32_t *)malloc(60000u * 4u);
    int sp = 0, n = 0;
    if (seen && st && out) {
        st[sp++] = rd32(I, sg + 0x50);
        while (sp > 0 && n < 60000) {
            uint32_t o = st[--sp];
            if (!ok(I, o, 0x50) || seen[o / 4])
                continue;
            seen[o / 4] = 1;
            out[n++] = o;
            if (sp < 65530) {
                st[sp++] = rd32(I, o + 0x14);
                st[sp++] = rd32(I, o + 0x18);
            }
        }
    }
    free(seen);
    free(st);
    *count = n;
    return out;
}

CutLevel *cut_open(const CaffPkg *pkg, const char *level, char *why, size_t cap)
{
    CutLevel *L = (CutLevel *)calloc(1, sizeof *L);
    Img *I;
    char name[200];
    uint32_t e, toc, *nodes = NULL, *shader = NULL, nsh = 0, i;
    int n = 0, k, c;
    snprintf(why, cap, "out of memory");
    if (!L || !img_open(&L->I, pkg)) {
        free(L);
        return NULL;
    }
    I = &L->I;
    snprintf(L->level, sizeof L->level, "%s", level);
    snprintf(name, sizeof name, "aid\\level\\%s\\default.rbm", level);
    e = img_find(I, name);
    if (!e || !ok(I, e, 0x54)) {
        snprintf(why, cap, "%s has no world", level);
        goto bad;
    }
    L->scale = rdf(I, e + 0x24);
    if (!(L->scale > 0.01f && L->scale < 100.0f))
        L->scale = 1.0f;
    I->sg = rd32(I, e + 8) == e + 0x50u ? e : rd32(I, e + 0xC) ? rd32(I, e + 0xC) : rd32(I, e + 0x10);
    toc = rd32(I, I->sg + 0x10);
    I->nname = rd32(I, toc);
    if (I->nname > 20000u)
        I->nname = 20000u;
    I->names = rd32(I, toc + 4);
    nodes = nodes_of(I, I->sg, &n);
    shader = (uint32_t *)malloc((I->nname + 1u) * 4u);
    L->ref = (Ref *)calloc((size_t)n + 1u, sizeof *L->ref);
    if (!nodes || !shader || !L->ref)
        goto bad;
    for (i = 0; i < I->nname; i++)
        if (!strncmp(rds(I, rd32(I, I->names + 12u * i)), "shader_", 7))
            shader[nsh++] = i;
    for (k = 0; k < n; k++) {
        Ref *r = &L->ref[L->nref];
        if (rd16(I, nodes[k] + 4) != N_PIECE || !(r->mat = up_to(I, nodes[k], N_MAT, N_MATVIS)))
            continue;
        r->node = nodes[k];
        r->list = up_to(I, r->node, N_LIST, N_LIST);        /* (0 = its list stands beside it: not known how to cut those) */
        r->name = "";
        for (i = 0; i < nsh; i++)
            if (rd32(I, I->names + 12u * shader[i] + 8u) == r->mat)
                r->name = rds(I, rd32(I, I->names + 12u * shader[i])) + 7;
        for (c = 0; c < 3; c++) {
            r->lo[c] = rdf(I, r->node + 0x58 + 4u * (uint32_t)c) * L->scale;
            r->hi[c] = rdf(I, r->node + 0x64 + 4u * (uint32_t)c) * L->scale;
        }
        L->nref++;
    }
    free(nodes);
    free(shader);
    return L;
bad:
    free(nodes);
    free(shader);
    cut_close(L);
    return NULL;
}

void cut_close(CutLevel *L)
{
    if (!L)
        return;
    img_close(&L->I);
    free(L->ref);
    free(L);
}

/* ── A material's set-up ─────────────────────────────────────────────────────────────────────────────────────────── */

static int put_word(CutGroup *g, uint32_t v)
{
    if (!(g->nw & 255u)) {
        uint32_t *w = (uint32_t *)realloc(g->w, (g->nw + 256u) * 4u);
        if (!w)
            return 0;
        g->w = w;
    }
    g->w[g->nw++] = v;
    return 1;
}

/* The bytes of a picture by its format word, its smaller ones included; 0 = not a kind this knows. */
static uint32_t picture_bytes(uint32_t f, int *w, int *h, int *mips, int *format)
{
    const uint32_t c = f >> 8 & 0x7Fu;
    uint32_t n = 0, i, x = 1u << (f >> 20 & 15u), y = 1u << (f >> 24 & 15u), bits;
    *w = (int)x;
    *h = (int)y;
    *mips = (int)(f >> 16 & 15u);
    *format = (int)c;
    if ((f & 4u) || (f >> 4 & 15u) != 2u || (f >> 28) || !*mips)       /* (a cube's six sides, a volume) */
        return 0;
    bits = c == 0x0Cu ? 4u : c == 0x0Eu || c == 0x0Fu ? 8u : c == 6u || c == 7u || c == 0x3Au ? 32u
         : c == 4u || c == 5u || c == 2u || c == 3u || c == 0x1Au || c == 0x28u ? 16u : c == 0u || c == 1u || c == 0x19u ? 8u : 0u;
    if (!bits)
        return 0;
    for (i = 0; i < (uint32_t)*mips; i++) {
        const uint32_t a = c >= 0x0Cu && c <= 0x0Fu ? (x + 3u) & ~3u : x, b = c >= 0x0Cu && c <= 0x0Fu ? (y + 3u) & ~3u : y;
        n += a * b * bits / 8u;
        x = x > 1u ? x / 2u : 1u;
        y = y > 1u ? y / 2u : 1u;
    }
    return n;
}

static uint32_t log2_of(uint32_t v) { uint32_t i = 0; while (v >> i > 1u) i++; return i; }

/* The format word a picture is really drawn with. The one in the package's commands can name a bigger picture than the package has, or
 * another format (a quarter of Beach Dead's materials): the game doesn't use it, it makes the word anew from the picture's own header
 * when the level loads (0x003FA320). So does this; only a flat picture's (a cube's and a volume's are right as they are). */
static uint32_t format_word(const Img *I, uint32_t header, uint32_t f)
{
    const uint32_t kind = rd32(I, header + 4), c = rd32(I, header), x = rd16(I, header + 0xC), y = rd16(I, header + 0xE), m = rd32(I, header + 0x18);
    const uint32_t at = rd32(I, header + 0x14), end = part_end_of(I, at), lx = log2_of(x), ly = log2_of(y);
    uint32_t n, r;
    int w, h, mips, format;
    if (!header || end <= at || !(f >> 20) || (kind != 0u && kind != 4u) || c > 0x7Fu || m > 15u || !x || !y || x != 1u << lx || y != 1u << ly)
        return f;
    r = (f & 0xF00000FFu) | c << 8 | (m ? m : 1u) << 16 | lx << 20 | ly << 24;
    n = picture_bytes(r, &w, &h, &mips, &format);
    return n && n <= end - at ? r : f;
}

/* A picture of the material (its header in the package) among the piece's; -1 = none. */
static int picture_of(const Img *I, CutPiece *a, uint32_t header, uint32_t f)
{
    const uint32_t at = rd32(I, header + 0x14), end = part_end_of(I, at);
    CutPicture *t;
    uint32_t n;
    int i;
    if (!header || !at || end <= at)
        return -1;
    for (i = 0; i < a->nt; i++)
        if (a->t[i].key == header)
            return i;
    t = (CutPicture *)realloc(a->t, (size_t)(a->nt + 1) * sizeof *t);
    if (!t)
        return -1;
    a->t = t;
    t += a->nt;
    memset(t, 0, sizeof *t);
    t->key = header;
    n = picture_bytes(f, &t->w, &t->h, &t->mips, &t->format);
    t->size = n && n < end - at ? n : end - at;             /* (a part can hold more than this picture) */
    t->b = (uint8_t *)malloc(t->size);
    if (!t->b)
        return -1;
    memcpy(t->b, I->b + at, t->size);
    return a->nt++;
}

/* The header of the material's picture number t: the world's own, or one of the package's shared ones by its file's name. */
static uint32_t header_of(const Img *I, uint32_t t)
{
    const uint32_t h = t < 4096u ? rd32(I, rd32(I, I->sg + 0x38) + 4u * t) : 0;
    char key[32], name[300], leaf[100];
    uint32_t i, k;
    if (h || t >= 4096u)
        return h;
    snprintf(key, sizeof key, "texturefile%u", t);
    for (i = 0; i < I->nname; i++) {
        const char *f, *c;
        if (strcmp(rds(I, rd32(I, I->names + 12u * i)), key))
            continue;
        f = rds(I, rd32(I, I->names + 12u * i + 8u));
        for (c = f; *c; c++)
            if (*c == '/' || *c == 92)
                f = c + 1;
        snprintf(leaf, sizeof leaf, "%s", f);
        if (strrchr(leaf, '.'))
            *strrchr(leaf, '.') = 0;
        for (k = 0; k < 2; k++) {
            uint32_t e, o;
            snprintf(name, sizeof name, "aid%ctexture%c%s%c%s%cdefault.rba", 92, 92, k ? "shared_character" : "shared_background", 92, leaf, 92);
            if (!leaf[0] || !(e = img_find(I, name)))
                continue;
            for (o = 0; o <= 0x20u; o += 0x10u)         /* the header stands a little into its part */
                if (rd32(I, e + o) < 0x40u && rd16(I, e + o + 0xC) && part_end_of(I, rd32(I, e + o + 0x14)) > rd32(I, e + o + 0x14)
                    && rd32(I, e + o + 0x14) > e)
                    return e + o;
        }
    }
    return 0;
}

/* Is the material's picture row i its baked light? By the artists' name of the parameter ("colourfile1016light"). */
static int row_is_light(const Img *I, uint32_t mat, uint32_t row)
{
    const uint32_t cfg = rd32(I, mat + 0x30), list = rd32(I, cfg + 0x28), n = rd32(I, cfg + 0x2C);
    uint32_t i;
    for (i = 0; i < n && i < 200u; i++) {
        const uint32_t e = list + 16u * i;
        const char *s = rds(I, rd32(I, e));
        size_t len = strlen(s);
        if (rd32(I, e + 12u) != 3u || rd32(I, e + 8u) != row)
            continue;
        while (len && ((s[len - 1] >= '0' && s[len - 1] <= '9') || s[len - 1] == '_'))
            len--;
        if (len >= 3 && !_strnicmp(s + len - 3, "tga", 3))
            len -= 3;
        while (len && ((s[len - 1] >= '0' && s[len - 1] <= '9') || s[len - 1] == '_'))
            len--;
        if (len >= 5 && !_strnicmp(s + len - 5, "light", 5))
            return 1;
        for (; len >= 8; len--)                     /* (or "..._256_normal_lightmap") */
            if (!_strnicmp(s + len - 8, "lightmap", 8))
                return 1;
    }
    return 0;
}

/* The commands from `from` up to the next jump slot (a NOP): copied, the texture and array addresses noted (a NULL: without
 * the pictures). Returns where the slot stands, 0 = something that isn't a plain command. */
static uint32_t copy_block(const Img *I, uint32_t pb, uint32_t from, uint32_t end, uint32_t mat, CutPiece *a, CutGroup *g,
                           uint32_t *arr)
{
    uint32_t cfg = mat ? rd32(I, mat + 0x30) : 0, rows = cfg ? rd32(I, cfg + 8) : 0, nrow = cfg ? rd32(I, cfg + 12) : 0;
    uint32_t va = from, k;
    while (va + 4 <= end) {
        const uint32_t h = rd32(I, va), m = h & 0x1FFCu, c = (h >> 18) & 0x7FFu;
        uint32_t format = c > 1u ? rd32(I, va + 8u) : 0;            /* (only for the commands that name a picture) */
        if ((h & 0x00030003u) || va + 4u + c * 4u > end)
            return 0;
        if (m == 0x100u)
            return va;
        if (!put_word(g, h))
            return 0;
        if (m == 0x1720u && c == 16u) {
            g->arr_at = g->nw;
            for (k = 0; k < 16; k++)
                arr[k] = rd32(I, va + 4u + k * 4u);
        }
        if (m == 0x1760u && c == 16u)
            for (k = 0; k < 16; k++)
                g->fmt[k] = rd32(I, va + 4u + k * 4u);
        if (a && m >= 0x1B00u && m < 0x1C00u && !(m & 0x3Fu)) {
            const uint32_t off = va - pb;
            uint32_t i;
            for (i = 0; i < nrow && i < 8u; i++) {
                const uint32_t row = rows + 0x2Cu * i;
                uint32_t header;
                if (rd32(I, row + 0x24) != off || g->ntex >= 8)
                    continue;
                header = header_of(I, rd32(I, row));
                if (c > 1u)
                    format = format_word(I, header, format);
                g->tex[g->ntex].at = g->nw;
                g->tex[g->ntex].uv = (int)i;
                g->tex[g->ntex].tex = picture_of(I, a, header, format);
                if (row_is_light(I, mat, i))
                    g->light = g->tex[g->ntex].tex;
                g->ntex++;
                break;
            }
        }
        for (k = 0; k < c; k++)
            if (!put_word(g, k == 1u ? format : rd32(I, va + 4u + k * 4u)))
                return 0;
        va += 4u + c * 4u;
    }
    return 0;
}

typedef struct { char name[24]; uint32_t gpu, at, size; } Chan;
typedef struct { uint32_t mat, *map; uint32_t cap_v, cap_i; Chan ch[16]; uint32_t arr[16]; int uv[4], bad, both; } Work;      /* both: seen from its back too */

static void group_free(CutGroup *g)
{
    int s;
    for (s = 0; s < 16; s++)
        free(g->attr[s]);
    free(g->w);
    free(g->idx);
    memset(g, 0, sizeof *g);
}

/* Ten story levels mix a second fog, lying low, into their materials: a combiner step (0x34C3CC14 or 0x35C3CC15) takes how much the height
 * leaves clear from the vertex program, whose constant for it is 0 0 0 0 in the file. The game fills it in (0x003EEBC0) in the level's own
 * lists only, so a cut piece was one flat patch in the fog's colour, white in most maps. 0 1 0 0 = always clear. There is exactly one such
 * constant in the vertex buffer's block (the first `own` words) wherever a material has the step (read in UBend, BeeCavern, VolcanoInside,
 * BankEntrance). */
static void low_fog_off(CutGroup *g, uint32_t own)
{
    static const float clear[4] = { 0.0f, 1.0f, 0.0f, 0.0f };
    uint32_t i, k, c, m;
    int step = 0;
    for (i = 0; i < g->nw; i += 1u + c) {
        m = g->w[i] & 0x1FFCu;
        c = (g->w[i] >> 18) & 0x7FFu;
        for (k = 0; k < c && i + 1u + k < g->nw; k++)
            if (m + 4u * k >= 0xAC0u && m + 4u * k < 0xAE0u && (g->w[i + 1u + k] == 0x34C3CC14u || g->w[i + 1u + k] == 0x35C3CC15u))
                step = 1;
    }
    for (i = 0; step && i < own; i += 1u + c) {
        m = g->w[i] & 0x1FFCu;
        c = (g->w[i] >> 18) & 0x7FFu;
        for (k = 0; m >= 0xB80u && m < 0xC00u && k + 4u <= c && i + 5u + k <= own; k += 4)
            if (!(g->w[i + 1u + k] | g->w[i + 2u + k] | g->w[i + 3u + k] | g->w[i + 4u + k]))
                memcpy(&g->w[i + 1u + k], clear, sizeof clear);
    }
}

/* -- Where a stage's place on its picture comes from ----------------------------------------------------------------------------------- */

/* The material's vertex program, run for one corner: which array a stage takes its place from, and what it multiplies it with, is written nowhere but
 * in there (the names and numbers of the arrays don't tell where a material has three pictures or a reflection: 700 of the game's 6100 materials,
 * their blocks had one dark spot of the level's baked light all over, 2026-12-30). As vsh_run in editor/model.cpp. */
typedef struct { float v[4]; } Vec;

static float vp_nan(void) { const uint32_t w = 0x7FC00000u; float f; memcpy(&f, &w, 4); return f; }

static void vp_run(const uint32_t *w, uint32_t n, const Vec *in, const Vec *c, Vec *out)
{
    Vec r[16];
    uint32_t i;
    int k;
    memset(r, 0, sizeof r);
    for (i = 0; i < n; i++, w += 4) {
        const uint32_t mac = w[1] >> 21 & 15u, ilu = w[1] >> 25 & 7u, vi = w[1] >> 9 & 15u, ci = w[1] >> 13 & 255u;
        const uint32_t mux[3] = { w[2] >> 26 & 3u, w[2] >> 11 & 3u, w[3] >> 28 & 3u }, reg[3] = { w[2] >> 28 & 15u, w[2] >> 13 & 15u, (w[2] & 3u) << 2 | (w[3] >> 30 & 3u) };
        const uint32_t neg[3] = { w[1] >> 8 & 1u, w[2] >> 25 & 1u, w[2] >> 10 & 1u }, sw[3] = { w[1] & 255u, w[2] >> 17 & 255u, w[2] >> 2 & 255u };
        const uint32_t om = w[3] >> 24 & 15u, oi = w[3] >> 16 & 15u, oo = w[3] >> 12 & 15u, rd = w[3] >> 20 & 15u, oad = w[3] >> 3 & 255u;
        Vec s[3], m, u;
        float x;
        int j;
        for (j = 0; j < 3; j++) {
            const Vec *q = mux[j] == 1u ? (reg[j] == 12u ? &out[0] : &r[reg[j]]) : mux[j] == 2u ? &in[vi] : &c[ci < 192u ? ci : 0u];
            for (k = 0; k < 4; k++)
                s[j].v[k] = neg[j] ? -q->v[sw[j] >> (6 - 2 * k) & 3u] : q->v[sw[j] >> (6 - 2 * k) & 3u];
        }
        memset(&m, 0, sizeof m);
        memset(&u, 0, sizeof u);
        x = s[2].v[0];
        for (k = 0; k < 4; k++) {
            const float a = s[0].v[k], b = s[1].v[k], e = s[2].v[k], *A = s[0].v, *B = s[1].v;
            switch (mac) {
            case 1: m.v[k] = a; break;
            case 2: m.v[k] = a * b; break;
            case 3: m.v[k] = a + e; break;
            case 4: m.v[k] = a * b + e; break;
            case 5: m.v[k] = A[0] * B[0] + A[1] * B[1] + A[2] * B[2]; break;
            case 6: m.v[k] = A[0] * B[0] + A[1] * B[1] + A[2] * B[2] + B[3]; break;
            case 7: m.v[k] = A[0] * B[0] + A[1] * B[1] + A[2] * B[2] + A[3] * B[3]; break;
            case 8: m.v[k] = k == 0 ? 1.0f : k == 1 ? a * b : k == 2 ? a : b; break;
            case 9: m.v[k] = a != a || b != b ? vp_nan() : fminf(a, b); break;
            case 10: m.v[k] = a != a || b != b ? vp_nan() : fmaxf(a, b); break;
            case 11: m.v[k] = a < b ? 1.0f : 0.0f; break;
            case 12: m.v[k] = a >= b ? 1.0f : 0.0f; break;
            default: break;
            }
            switch (ilu) {                      /* (5 to 7, powers and lights: no picture's place is made of them) */
            case 0: break;
            case 1: u.v[k] = e; break;
            case 2: case 3: u.v[k] = 1.0f / x; break;
            case 4: u.v[k] = 1.0f / sqrtf(fabsf(x)); break;
            default: u.v[k] = vp_nan(); break;
            }
        }
        for (k = 0; k < 4; k++) {
            const uint32_t bit = 8u >> k;
            if ((oo & bit) && (w[3] >> 11 & 1u) && oad < 13u)
                out[oad].v[k] = w[3] & 4u ? u.v[k] : m.v[k];
        }
        for (k = 0; k < 4; k++) {
            const uint32_t bit = 8u >> k;
            if ((om & bit) && mac)
                (rd == 12u ? &out[0] : &r[rd])->v[k] = m.v[k];
            if ((oi & bit) && ilu)
                (mac ? &r[1] : rd == 12u ? &out[0] : &r[rd])->v[k] = u.v[k];
        }
        if (w[3] & 1u)
            break;
    }
}

typedef struct { int arr; float by[2], add[2]; } Place;    /* the array (-1: none, the way the corner faces or something only the running game has); place = value * by + add */

/* 0 = no program there. */
static int vp_places(const CutGroup *g, Place pl[4])
{
    Vec *c = (Vec *)malloc(192u * sizeof *c), in[16], out[13], base[4];
    uint32_t *prog = (uint32_t *)calloc(136u * 4u, 4), i, k, n, load = 0, ploa = 0, np = 0;
    int s, t, j, way, got;
    for (t = 0; t < 4; t++) {
        pl[t].arr = -1;
        pl[t].by[0] = pl[t].by[1] = pl[t].add[0] = pl[t].add[1] = 0.0f;
    }
    for (i = 0; c && i < 192u; i++)
        for (j = 0; j < 4; j++)
            c[i].v[j] = vp_nan();
    for (i = 0; c && prog && i < g->nw; i += 1u + n) {
        const uint32_t m = g->w[i] & 0x1FFCu;
        n = g->w[i] >> 18 & 0x7FFu;
        for (k = 0; k < n && i + 1u + k < g->nw; k++) {
            const uint32_t v = g->w[i + 1u + k];
            if (m == 0x1E9Cu) ploa = v * 4u;
            else if (m >= 0xB00u && m < 0xB80u) { if (ploa < 136u * 4u) prog[ploa++] = v; if (ploa > np) np = ploa; }
            else if (m == 0x1EA4u && !k) load = v * 4u;
            else if (m >= 0xB80u && m < 0xC00u) { if (load < 192u * 4u) memcpy(&c[load / 4u].v[load & 3u], &v, 4); load++; }
        }
    }
    for (s = -1; c && prog && np && s < 16; s++) {
        float f[2][4][2];
        if (s >= 0 && g->fmt[s] != 0x425u)
            continue;
        for (way = 0; way < (s < 0 ? 1 : 2); way++) {
            for (i = 0; i < 16u; i++) {
                in[i].v[0] = in[i].v[1] = in[i].v[2] = 0.0f;
                in[i].v[3] = 1.0f;
            }
            if (s >= 0)
                in[s].v[way] = 1024.0f;
            for (i = 0; i < 13u; i++)
                for (j = 0; j < 4; j++)
                    out[i].v[j] = i ? vp_nan() : 0.0f;
            vp_run(prog, np / 4u, in, c, out);
            for (t = 0; t < 4; t++)
                for (j = 0; j < 2; j++)
                    f[way][t][j] = out[9 + t].v[j];
        }
        for (t = 0; t < 4; t++) {
            if (s < 0) {
                base[t].v[0] = f[0][t][0];
                base[t].v[1] = f[0][t][1];
                continue;
            }
            if (!(fabsf(base[t].v[0]) < 1e6f && fabsf(base[t].v[1]) < 1e6f) || (f[0][t][0] == base[t].v[0] && f[1][t][1] == base[t].v[1]))
                continue;
            pl[t].arr = s;
            for (j = 0; j < 2; j++) {
                pl[t].by[j] = (f[j][t][j] - base[t].v[j]) / 1024.0f;
                pl[t].add[j] = base[t].v[j];
            }
        }
    }
    got = c && prog && np;
    free(c);
    free(prog);
    return got;
}

/* Which stage a picture's command is for. */
static int tex_stage(const CutGroup *g, int k)
{
    const uint32_t at = g->tex[k].at;
    return at ? (int)((g->w[at - 1u] & 0x1FFCu) - 0x1B00u) / 0x40 & 3 : 0;
}

/* a NULL: only what its triangles need (cut_things, cut_light_at) */
static int group_open(const Img *I, const Ref *r, CutPiece *a, CutGroup *g, Work *wk, char *why, size_t cap)
{
    const uint32_t mat = r->mat, vb = up_to(I, mat, N_VB, N_VB2), rows = rd32(I, vb + 0x30), blk = rd32(I, vb + 0x38), nch = rd32(I, vb + 0x3C);
    const uint32_t k = ok(I, blk, 1) ? I->b[blk] : 0;
    uint32_t pb, end, at, i, j, k2, own;
    int rank[8], short_of = 0;
    memset(g, 0, sizeof *g);
    memset(wk, 0, sizeof *wk);
    snprintf(g->name, sizeof g->name, "%s", r->name);
    wk->mat = mat;
    g->light = g->colour = g->pos = g->col = -1;
    for (i = 0; i < 4; i++)
        wk->uv[i] = -1;
    g->slot = rd16(I, mat + 6) & 2u ? 1 : 0;
    if (!r->list) {
        snprintf(why, cap, "%s: its commands stand somewhere else in the level", g->name);
        return 0;
    }
    pb = rd32(I, r->list + 0x38 + 4u * (uint32_t)g->slot);
    end = pb + rd32(I, r->list + 0x40 + 4u * (uint32_t)g->slot);
    if (!vb || !pb || !ok(I, pb, 4) || !ok(I, end - 4u, 4) || nch > 16u) {
        snprintf(why, cap, "%s: its commands aren't where this expects them", g->name);
        return 0;
    }
    g->ps = rdf(I, blk + 192u + 4u * k);
    if (!(g->ps > 0.0f && g->ps <= 64.0f))
        g->ps = 1.0f;
    g->us = rdf(I, blk + 200u + 4u * k);
    for (i = 0; i < nch; i++) {
        const uint32_t w = rows + 28u * i;
        snprintf(wk->ch[i].name, sizeof wk->ch[i].name, "%s", rds(I, rd32(I, w + 4)));
        wk->ch[i].gpu = rd32(I, w + 12);
        wk->ch[i].at = rd32(I, w + 20);
        wk->ch[i].size = rd32(I, w + 24);
        if (!ok(I, wk->ch[i].at, wk->ch[i].size))
            wk->ch[i].size = 0;
    }
    /* the vertex buffer's own set-up: arrays, program, constants (its first way of drawing; a multiplayer level has a second) */
    if (!copy_block(I, pb, pb + rd32(I, vb + 0x48), end, 0, a, g, wk->arr) || !g->arr_at) {
        snprintf(why, cap, "%s: its vertex buffer has no set-up of its own", g->name);
        return 0;
    }
    for (i = 0; i + 4 < g->nw; i++)                 /* the constant that scales the positions */
        if (g->w[i] == ((4u << 18) | 0xB80u)) {
            float x, w1;
            memcpy(&x, &g->w[i + 1], 4);
            memcpy(&w1, &g->w[i + 4], 4);
            if (x == g->ps && w1 == 1.0f)
                g->ps_at = i + 1;
        }
    own = g->nw;
    /* the material's: jump slot, "stage 0 off", jump slot, the set-up, jump slot */
    at = pb + rd32(I, mat + 0x5C);
    for (i = 0, j = 0; i < 64 && j < 2; i++) {
        const uint32_t h = rd32(I, at);
        j += (h & 0x1FFCu) == 0x100u;
        at += 4u + ((h >> 18) & 0x7FFu) * 4u;
    }
    for (i = at, j = 0; i + 8u <= end && j < 2000; j++) {       /* 0x308 = 0: its back isn't left out */
        const uint32_t h = rd32(I, i), m = h & 0x1FFCu, c = (h >> 18) & 0x7FFu;
        if (m == 0x100u || (h & 0x00030003u))
            break;
        if (m <= 0x308u && m + 4u * c > 0x308u)
            wk->both = !rd32(I, i + 4u + 0x308u - m);
        i += 4u + c * 4u;
    }
    if (a && !copy_block(I, pb, at, end, mat, a, g, wk->arr)) {
        snprintf(why, cap, "%s: its set-up can't be read", g->name);
        return 0;
    }
    if (a)
        low_fog_off(g, own);
    for (i = 0; i < 16; i++) {
        if (!((g->fmt[i] >> 4) & 15u))
            continue;
        for (j = 0; j < nch; j++)
            if (wk->ch[j].gpu == wk->arr[i] && wk->ch[j].size)
                break;
        if (j == nch) {
            snprintf(why, cap, "%s: vertex array %u isn't in the package", g->name, i);
            return 0;
        }
        if (!strcmp(wk->ch[j].name, "v:position"))
            g->pos = (int)i;
        else if (!strcmp(wk->ch[j].name, "v:colour0") && g->fmt[i] == 0x444u)
            g->col = (int)i;
        else if (!strncmp(wk->ch[j].name, "v:tex", 5) && wk->ch[j].name[5] >= '0' && wk->ch[j].name[5] <= '3' && !wk->ch[j].name[6]
                 && g->fmt[i] == 0x425u)
            wk->uv[wk->ch[j].name[5] - '0'] = (int)i;     /* (numbered as the material's pictures) */
    }
    if (g->pos < 0 || (g->fmt[g->pos] & 0xFFu) != 0x35u) {
        snprintf(why, cap, "%s: its positions are in a form this doesn't know", g->name);
        return 0;
    }
    for (j = 0; j < (uint32_t)g->ntex; j++)
        short_of |= g->tex[j].tex >= 0 && (g->tex[j].uv > 3 || wk->uv[g->tex[j].uv] < 0);
    /* The places are numbered as the material's pictures; a picture the game makes (a reflection) has none, and where the
     * numbers don't reach, it isn't counted. */
    for (j = 0; j < (uint32_t)g->ntex; j++) {
        int row = g->tex[j].uv, before = 0;
        for (k2 = 0; k2 < (uint32_t)g->ntex; k2++)
            before += g->tex[k2].tex < 0 && g->tex[k2].uv < row;
        if (g->tex[j].tex < 0)
            before = 8;
        else if (!short_of)
            before = 0;
        row -= before;
        rank[j] = row >= 0 && row < 4 ? wk->uv[row] : -1;
    }
    for (j = 0; j < (uint32_t)g->ntex; j++)
        g->tex[j].uv = rank[j];
    {                                               /* (all of that a guess by numbers: the vertex program knows) */
        Place pl[4];
        if (vp_places(g, pl)) {
            for (j = 0; j < (uint32_t)g->ntex; j++)
                g->tex[j].uv = g->tex[j].tex >= 0 ? pl[tex_stage(g, (int)j)].arr : -1;
            for (j = 0; !a && j < 4u; j++)          /* (a picture's row is its stage: cut_light_at) */
                wk->uv[j] = pl[j].arr;
        }
    }
    for (j = 0; j < (uint32_t)g->ntex; j++)
        if (g->colour < 0 && g->tex[j].tex >= 0 && g->tex[j].tex != g->light)
            g->colour = g->tex[j].tex;
    if (a && !(wk->map = (uint32_t *)calloc(65536, 4))) {
        snprintf(why, cap, "out of memory");
        return 0;
    }
    return 1;
}

static uint32_t array_at(const Work *wk, const CutGroup *g, int slot, uint32_t v)
{
    int j;
    for (j = 0; j < 16; j++)
        if (wk->ch[j].gpu == wk->arr[slot] && wk->ch[j].size) {
            const uint32_t stride = g->fmt[slot] >> 8;
            return (uint64_t)v * stride + stride <= wk->ch[j].size ? wk->ch[j].at + v * stride : 0;
        }
    return 0;
}

/* ── Triangles and things ────────────────────────────────────────────────────────────────────────────────────────── */

typedef struct { uint32_t (*t)[3]; float (*q)[9]; int n, cap; } Tris;

static void tris_free(Tris *l) { free(l->t); free(l->q); memset(l, 0, sizeof *l); }

static int tris_add(Tris *l, uint32_t a, uint32_t b, uint32_t c, const float *q)
{
    if (l->n >= l->cap) {
        const int cap = l->cap ? l->cap * 2 : 1024;
        void *t = realloc(l->t, (size_t)cap * sizeof *l->t), *p;
        if (t)
            l->t = (uint32_t (*)[3])t;
        p = realloc(l->q, (size_t)cap * sizeof *l->q);
        if (p)
            l->q = (float (*)[9])p;
        if (!t || !p)
            return 0;
        l->cap = cap;
    }
    l->t[l->n][0] = a; l->t[l->n][1] = b; l->t[l->n][2] = c;
    memcpy(l->q[l->n++], q, 36);
    return 1;
}

/* One world piece's triangles: corner numbers and places (world units). */
static int read_tris(const CutLevel *L, const Ref *r, const Work *wk, const CutGroup *g, Tris *l)
{
    const Img *I = &L->I;
    const uint32_t pb = rd32(I, r->list + 0x38 + 4u * (uint32_t)g->slot), to = pb + rd32(I, r->node + 0x74);
    uint32_t va = pb + rd32(I, r->node + 0x70), n = 0, prim = 0, i, *ix = (uint32_t *)malloc(65536u * 4u);
    int good = ix != NULL;
    while (good && va + 4 <= to) {
        const uint32_t h = rd32(I, va), m = h & 0x1FFCu, c = (h >> 18) & 0x7FFu;
        if (h & 0x00030003u)
            break;
        if (m == 0x17FCu && c == 1u) {
            const uint32_t v = rd32(I, va + 4);
            if (v) {
                prim = v;
                n = 0;
            } else if (prim) {
                const uint32_t step = prim == 5u ? 3u : prim == 8u ? 4u : prim == 9u ? 2u : 1u;
                for (i = 0; i + 2 < n; i += step) {
                    uint32_t t[2][3], k, two = 0;
                    if (prim == 6u) {
                        t[0][0] = ix[i];
                        t[0][1] = ix[i + 1 + (i & 1u)];
                        t[0][2] = ix[i + 2 - (i & 1u)];
                    } else if (prim == 7u || prim == 10u) {
                        t[0][0] = ix[0]; t[0][1] = ix[i + 1]; t[0][2] = ix[i + 2];
                    } else if ((prim == 8u || prim == 9u) && i + 3 < n) {
                        const uint32_t c2 = prim == 8u ? ix[i + 2] : ix[i + 3], d = prim == 8u ? ix[i + 3] : ix[i + 2];
                        t[0][0] = ix[i]; t[0][1] = ix[i + 1]; t[0][2] = c2;
                        t[1][0] = ix[i]; t[1][1] = c2; t[1][2] = d;
                        two = 1;
                    } else {
                        t[0][0] = ix[i]; t[0][1] = ix[i + 1]; t[0][2] = ix[i + 2];
                    }
                    for (k = 0; k <= two && good; k++) {
                        const uint32_t *q = t[k];
                        float p[9];
                        int j, e;
                        if (q[0] == q[1] || q[1] == q[2] || q[0] == q[2])
                            continue;
                        for (j = 0; j < 3; j++) {
                            const uint32_t at = array_at(wk, g, g->pos, q[j]);
                            for (e = 0; e < 3; e++)
                                p[j * 3 + e] = (float)(int16_t)rd16(I, at + 2u * (uint32_t)e) * g->ps * L->scale;
                        }
                        good = tris_add(l, q[0], q[1], q[2], p);
                    }
                }
                prim = 0;
            }
        } else if (m == 0x1800u && prim) {
            for (i = 0; i < c && n + 2 <= 65536u; i++) {
                const uint32_t v = rd32(I, va + 4u + i * 4u);
                ix[n++] = v & 0xFFFFu;
                ix[n++] = v >> 16;
            }
        } else if (m == 0x1808u && prim) {
            for (i = 0; i < c && n < 65536u; i++)
                ix[n++] = rd32(I, va + 4u + i * 4u) & 0xFFFFu;
        }
        va += 4u + c * 4u;
    }
    free(ix);
    return good;
}

/* ── A ring: what is outside of it is cut off ────────────────────────────────────────────────────────────────────── */

/* The cut asks two kinds of question only: on which side of a plane through the camera and two of the ring's corners a corner of the level lies, and
 * on which side of a triangle's edge a corner of the ring is seen. Each is asked the same way by both triangles at an edge (its ends in a fixed
 * order), so they get the same new corner there: no gaps. No help lines either: a triangle inside stays whole, one that is cut gets only the corners
 * it needs. */

typedef struct { uint32_t i[3], made; double w[3]; } Extra;         /* a corner the cut made: how much of which corners of the level; made: its number in the piece + 1 */
typedef struct { Extra *v; int n, cap; } Extras;
#define EXTRA 65536u                                /* corner numbers from here on are Extras' */

typedef struct {
    double eye[3], m[9], deep;                      /* (deep: 1e30 = no end) */
    int    n;
    double p[CUT_RING_MAX][3], side[CUT_RING_MAX][3];       /* the corners' ways, against the clock; the planes through each and the next, + = inside */
    double lo[2], hi[2];
    int    ear[CUT_RING_MAX][3], nears;             /* the ring as triangles */
} Ring;

enum { RING_SEEN, RING_BEHIND, RING_SOLID };        /* the piece's part; only what faces the camera behind `deep`; all of it, parted at `deep` */

typedef struct { double v[3], w[3], t; int a, b; } Cor;     /* as the camera sees it; of the triangle's corners; on the edge a b (a first) at t. a < 0: in the middle, b < 0: a itself */
typedef struct { const float *q; double v[3][3]; } Src;
typedef struct { int j, k, in, used; double s, u; Cor c; } Cross;   /* the ring's edge j and the triangle's side k */

void cut_ring_turn(const CutRing *r, double m[9])
{
    const double y = r->yaw * 0.01 * 0.017453292519943295, p = r->pitch * 0.01 * 0.017453292519943295, f[3] = { sin(y) * cos(p), sin(p), cos(y) * cos(p) };
    m[0] = -cos(y); m[1] = 0; m[2] = sin(y);        /* (looking along +z, +x is on the left) */
    m[3] = m[1] * f[2] - m[2] * f[1]; m[4] = m[2] * f[0] - m[0] * f[2]; m[5] = m[0] * f[1] - m[1] * f[0];
    m[6] = f[0]; m[7] = f[1]; m[8] = f[2];
}

static double dot3(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross3(const double *a, const double *b, double *r)
{
    r[0] = a[1] * b[2] - a[2] * b[1];
    r[1] = a[2] * b[0] - a[0] * b[2];
    r[2] = a[0] * b[1] - a[1] * b[0];
}
static double det3(const double *a, const double *b, const double *c) { double n[3]; cross3(a, b, n); return dot3(n, c); }
static double turn2(const double *a, const double *b, const double *c) { return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]); }

/* A shape without holes, its corners p against the clock, as triangles (short new sides first, measured between `at`). How many. */
static int ears_of(const double (*p)[2], const double (*at)[3], int n, int (*out)[3])
{
    int v[CUT_RING_MAX * 4 + 32], m = n, i, k, got = 0;
    for (i = 0; i < n; i++)
        v[i] = i;
    while (m >= 3) {
        int best = -1, any = 0;
        double len = 0, most = -1e300;
        for (i = 0; i < m; i++) {
            const int a = v[(i + m - 1) % m], b = v[i], c = v[(i + 1) % m];
            const double area = turn2(p[a], p[b], p[c]), d[3] = { at[a][0] - at[c][0], at[a][1] - at[c][1], at[a][2] - at[c][2] };
            int free_ = area > 0;
            if (area > most) {
                most = area;
                any = i;
            }
            for (k = 0; k < m && free_; k++) {
                const double *o = p[v[k]];
                if (v[k] == a || v[k] == b || v[k] == c || (o[0] == p[a][0] && o[1] == p[a][1]) || (o[0] == p[b][0] && o[1] == p[b][1]) || (o[0] == p[c][0] && o[1] == p[c][1]))
                    continue;
                free_ = !(turn2(p[a], p[b], o) >= 0 && turn2(p[b], p[c], o) >= 0 && turn2(p[c], p[a], o) >= 0);
            }
            if (free_ && (best < 0 || dot3(d, d) < len)) {
                best = i;
                len = dot3(d, d);
            }
        }
        if (best < 0)
            best = any;                             /* (a crossed ring, corners on one line: something, never for ever) */
        {
            const int a = v[(best + m - 1) % m], b = v[best], c = v[(best + 1) % m];
            if (turn2(p[a], p[b], p[c]) > 0) {
                out[got][0] = a;
                out[got][1] = b;
                out[got++][2] = c;
            }
        }
        for (m--, i = best; i < m; i++)
            v[i] = v[i + 1];
    }
    return got;
}

static int ring_open(Ring *R, const CutRing *r)
{
    double area = 0, p2[CUT_RING_MAX][2];
    int i, c, n = r->n;
    memset(R, 0, sizeof *R);
    if (n < 3 || n > CUT_RING_MAX)
        return 0;
    R->n = n;
    R->deep = r->deep > 0 ? (double)r->deep : 1e30;
    for (c = 0; c < 3; c++)
        R->eye[c] = r->eye[c] * 0.1;
    cut_ring_turn(r, R->m);
    for (i = 0; i < n; i++)
        area += (double)r->at[i][0] * r->at[(i + 1) % n][1] - (double)r->at[(i + 1) % n][0] * r->at[i][1];
    R->lo[0] = R->lo[1] = 1e9;
    R->hi[0] = R->hi[1] = -1e9;
    for (i = 0; i < n; i++) {
        const int *a = r->at[area > 0 ? i : n - 1 - i];
        for (c = 0; c < 2; c++) {
            R->p[i][c] = p2[i][c] = a[c] * 0.0001;
            R->lo[c] = fmin(R->lo[c], p2[i][c]);
            R->hi[c] = fmax(R->hi[c], p2[i][c]);
        }
        R->p[i][2] = 1;
    }
    for (i = 0; i < n; i++)
        cross3(R->p[i], R->p[(i + 1) % n], R->side[i]);
    R->nears = ears_of((const double (*)[2])p2, (const double (*)[3])R->p, n, R->ear);
    return R->nears > 0;
}

static int before(const float *a, const float *b)   /* two places in a fixed order */
{
    int c;
    for (c = 0; c < 3; c++)
        if (a[c] != b[c])
            return a[c] < b[c];
    return 1;
}

static void cor_place(const Src *S, const Cor *c, float *r)
{
    int k;
    for (k = 0; k < 3; k++)
        r[k] = c->a < 0 ? (float)(S->q[k] * c->w[0] + S->q[k + 3] * c->w[1] + S->q[k + 6] * c->w[2])
             : c->b < 0 ? S->q[c->a * 3 + k] : (float)(S->q[c->a * 3 + k] + ((double)S->q[c->b * 3 + k] - S->q[c->a * 3 + k]) * c->t);
}

/* Where the side from A to B meets a plane; da, db: their ways from it. e: the triangle's own side they lie on (0 1, 1 2, 2 0; its ends' ways ea, eb), -1 none. */
static Cor cor_cut(const Src *S, int e, double ea, double eb, const Cor *A, const Cor *B, double da, double db)
{
    Cor r;
    int c;
    memset(&r, 0, sizeof r);
    if (e >= 0 && (ea < 0) != (eb < 0)) {
        int a = e, b = (e + 1) % 3;
        if (!before(S->q + a * 3, S->q + b * 3)) {
            const double x = ea;
            const int i = a;
            ea = eb; eb = x;
            a = b; b = i;
        }
        r.a = a;
        r.b = b;
        r.t = ea / (ea - eb);
        r.w[a] = 1 - r.t;
        r.w[b] = r.t;
    } else {
        const double t = da == db ? 0.5 : fmin(1, fmax(0, da / (da - db)));
        r.a = r.b = -1;
        for (c = 0; c < 3; c++)
            r.w[c] = A->w[c] + (B->w[c] - A->w[c]) * t;
    }
    for (c = 0; c < 3; c++)
        r.v[c] = S->v[0][c] * r.w[0] + S->v[1][c] * r.w[1] + S->v[2][c] * r.w[2];
    return r;
}

/* What lies on the + side of a plane (n . v = d) of a shape without dents; lab: which of the triangle's own sides follows corner k. How many corners. */
static int cor_clip(const Src *S, Cor *c, int *lab, int n, const double *pl, double d)
{
    Cor o[16];
    int l[16], m = 0, k;
    double e[3];
    for (k = 0; k < 3; k++)
        e[k] = dot3(pl, S->v[k]) - d;
    for (k = 0; k < n && m < 14; k++) {
        const Cor *A = &c[k], *B = &c[(k + 1) % n];
        const double da = dot3(pl, A->v) - d, db = dot3(pl, B->v) - d;
        const int L = lab[k];
        if (da >= 0) {
            o[m] = *A;
            l[m++] = L;
        }
        if ((da >= 0) != (db >= 0)) {
            o[m] = cor_cut(S, L, L < 0 ? 0 : e[L], L < 0 ? 0 : e[(L + 1) % 3], A, B, da, db);
            l[m++] = da >= 0 ? -1 : L;
        }
    }
    memcpy(c, o, (size_t)m * sizeof *c);
    memcpy(lab, l, (size_t)m * sizeof *lab);
    return m;
}

static uint32_t extra_of(Extras *x, const uint32_t *idx, const Cor *c)
{
    Extra e;
    int k;
    if (c->a >= 0 && c->b < 0)
        return idx[c->a];
    memset(&e, 0, sizeof e);
    if (c->a >= 0) {
        e.i[0] = e.i[2] = idx[c->a];
        e.i[1] = idx[c->b];
        e.w[0] = 1 - c->t;
        e.w[1] = c->t;
        for (k = x->n - 1; k >= 0 && k > x->n - 3000; k--)      /* the triangle on the other side of this edge made it already */
            if (x->v[k].i[0] == e.i[0] && x->v[k].i[1] == e.i[1] && x->v[k].w[1] == e.w[1])
                return EXTRA + (uint32_t)k;
    } else {
        memcpy(e.i, idx, sizeof e.i);
        memcpy(e.w, c->w, sizeof e.w);
    }
    if (x->n == x->cap) {
        Extra *v = (Extra *)realloc(x->v, (size_t)(x->cap = x->cap ? x->cap * 2 : 256) * sizeof *v);
        if (!v)
            return 0xFFFFFFFFu;
        x->v = v;
    }
    x->v[x->n] = e;
    return EXTRA + (uint32_t)x->n++;
}

/* A shape of corners c, against the clock for the camera, as triangles into `out`; back = the triangle itself goes with the clock. x NULL: a solid one, t[0] its surface. */
static int ring_store(const Src *S, const uint32_t *t, const Cor *c, int n, int back, Tris *out, Extras *x)
{
    double p[CUT_RING_MAX * 4 + 32][2], at[CUT_RING_MAX * 4 + 32][3];
    int tri[CUT_RING_MAX * 4 + 32][3], i, k, m;
    for (i = 0; i < n; i++) {
        p[i][0] = c[i].v[0] / c[i].v[2];
        p[i][1] = c[i].v[1] / c[i].v[2];
        memcpy(at[i], c[i].v, 24);
    }
    m = ears_of((const double (*)[2])p, (const double (*)[3])at, n, tri);
    for (i = 0; i < m; i++) {
        uint32_t v[3] = { t[0], 0, 0 };
        float q[9];
        if (back) {
            k = tri[i][1];
            tri[i][1] = tri[i][2];
            tri[i][2] = k;
        }
        for (k = 0; k < 3; k++)
            cor_place(S, &c[tri[i][k]], q + k * 3);
        if (!memcmp(q, q + 3, 12) || !memcmp(q, q + 6, 12) || !memcmp(q + 3, q + 6, 12))
            continue;
        for (k = 0; k < 3 && x; k++)
            if ((v[k] = extra_of(x, t, &c[tri[i][k]])) == 0xFFFFFFFFu)
                return 0;
        if (!tris_add(out, v[0], v[1], v[2], q))
            return 0;
    }
    return 1;
}

/* Triangle by triangle of the ring: for one seen from its edge, or when the way round doesn't close (never seen, but a file can bring anything). */
static int ring_ears(const Ring *R, const Src *S, const uint32_t *t, const Cor *c, const int *lab, int n, int back, int flat, Tris *out, Extras *x)
{
    int e, k, good = 1;
    for (e = 0; e < R->nears && good; e++) {
        Cor o[16];
        int l[16], m = n;
        memcpy(o, c, (size_t)n * sizeof *o);
        memcpy(l, lab, (size_t)n * sizeof *l);
        for (k = 0; k < 3 && m >= 3; k++) {
            double pl[3];
            cross3(R->p[R->ear[e][k]], R->p[R->ear[e][(k + 1) % 3]], pl);
            m = cor_clip(S, o, l, m, pl, 0);
        }
        if (m < 3)
            continue;
        if (!flat) {
            good = ring_store(S, t, o, m, back, out, x);
            continue;
        }
        for (k = 1; k + 1 < m && good; k++) {       /* (seen from its edge it has no area to part by) */
            const Cor *f[3] = { &o[0], &o[back ? k + 1 : k], &o[back ? k : k + 1] };
            uint32_t v[3] = { t[0], 0, 0 };
            float q[9];
            int i;
            for (i = 0; i < 3; i++)
                cor_place(S, f[i], q + i * 3);
            if (!memcmp(q, q + 3, 12) || !memcmp(q, q + 6, 12) || !memcmp(q + 3, q + 6, 12))
                continue;
            for (i = 0; i < 3 && x; i++)
                good &= (v[i] = extra_of(x, t, f[i])) != 0xFFFFFFFFu;
            good = good && tris_add(out, v[0], v[1], v[2], q);
        }
    }
    return good;
}

/* What of a triangle lies in the ring, from z0 to z1 ahead of the camera. */
static int ring_tri(const Ring *R, const float *q, const uint32_t *t, double z0, double z1, Tris *out, Extras *x)
{
    enum { C = 8, X = 64 };
    static const double AHEAD[3] = { 0, 0, 1 }, BACK[3] = { 0, 0, -1 };
    Src S;
    Cor c[16], loop[CUT_RING_MAX * 4 + 32];
    Cross cr[X];
    double ds[C][CUT_RING_MAX], o[C][CUT_RING_MAX], n0[3], a[3], b[3], d;
    uint8_t si[C][CUT_RING_MAX], oi[C][CUT_RING_MAX];
    int lab[16] = { 0, 1, 2 }, byr[X], byc[X], n = 3, i, j, k, m = 0, back, whole = 1, guard;
    const int had = out->n;
    S.q = q;
    for (i = 0; i < 3; i++) {
        const double w[3] = { q[i * 3] - R->eye[0], q[i * 3 + 1] - R->eye[1], q[i * 3 + 2] - R->eye[2] };
        for (k = 0; k < 3; k++)
            S.v[i][k] = dot3(R->m + k * 3, w);
    }
    for (k = 0; k < 6; k++) {                       /* all of it beside the ring's box, too near, too far */
        int off = 0;
        for (i = 0; i < 3; i++) {
            const double *v = S.v[i];
            off += (k == 0 ? v[0] - R->lo[0] * v[2] : k == 1 ? R->hi[0] * v[2] - v[0] : k == 2 ? v[1] - R->lo[1] * v[2] : k == 3 ? R->hi[1] * v[2] - v[1] : k == 4 ? v[2] - z0 : z1 - v[2]) < 0;
        }
        if (off == 3)
            return 1;
    }
    for (k = 0; k < 3; k++) {
        a[k] = S.v[1][k] - S.v[0][k];
        b[k] = S.v[2][k] - S.v[0][k];
    }
    cross3(a, b, n0);
    if (dot3(n0, n0) < 1e-12)
        return 1;
    memset(c, 0, sizeof c[0] * 3);
    for (i = 0; i < 3; i++) {
        memcpy(c[i].v, S.v[i], 24);
        c[i].w[i] = 1;
        c[i].a = i;
        c[i].b = -1;
        whole &= S.v[i][2] >= z0 && S.v[i][2] <= z1;
    }
    if (!whole) {
        n = cor_clip(&S, c, lab, n, AHEAD, z0);
        n = n >= 3 && z1 < 1e29 ? cor_clip(&S, c, lab, n, BACK, -z1) : n;
        if (n < 3)
            return 1;
    }
    d = dot3(n0, S.v[0]) / sqrt(dot3(n0, n0) * dot3(S.v[0], S.v[0]) + 1e-30);
    back = d < 0;
    if (back) {                                     /* against the clock from here on */
        for (i = 0; i < n / 2; i++) {
            const Cor h = c[i];
            c[i] = c[n - 1 - i];
            c[n - 1 - i] = h;
        }
        for (i = 0; i < n; i++)
            byr[i] = lab[(2 * n - 2 - i) % n];
        memcpy(lab, byr, (size_t)n * sizeof *lab);
    }
    if (fabs(d) < 1e-7)
        return ring_ears(R, &S, t, c, lab, n, back, 1, out, x);
    for (k = 0; k < n; k++)
        for (j = 0; j < R->n; j++) {
            ds[k][j] = dot3(R->side[j], c[k].v);
            si[k][j] = ds[k][j] >= 0;
        }
    for (k = 0; k < n; k++) {
        float A[3], B[3];
        int turned;
        double pl[3];
        cor_place(&S, &c[k], A);
        cor_place(&S, &c[(k + 1) % n], B);
        turned = !before(A, B);
        cross3(c[turned ? (k + 1) % n : k].v, c[turned ? k : (k + 1) % n].v, pl);
        for (j = 0; j < R->n; j++) {
            const double w = dot3(pl, R->p[j]);
            o[k][j] = turned ? -w : w;
            oi[k][j] = (uint8_t)((w >= 0) != turned);
        }
    }
    for (k = 0; k < n; k++)
        for (j = 0; j < R->n; j++) {
            const int k1 = (k + 1) % n, j1 = (j + 1) % R->n, L = lab[k];
            Cross *w = &cr[m];
            if (si[k][j] == si[k1][j] || oi[k][j] == oi[k][j1])
                continue;
            if (m == X)
                goto ears;
            w->j = j;
            w->k = k;
            w->in = oi[k][j1];
            w->used = 0;
            w->s = o[k][j] / (o[k][j] - o[k][j1]);
            w->u = ds[k][j] / (ds[k][j] - ds[k1][j]);
            w->c = cor_cut(&S, L, L < 0 ? 0 : dot3(R->side[j], S.v[L]), L < 0 ? 0 : dot3(R->side[j], S.v[(L + 1) % 3]), &c[k], &c[k1], ds[k][j], ds[k1][j]);
            m++;
        }
    if (!m) {
        int in = 1;
        for (k = 0; k < n; k++)
            in &= oi[k][0];
        if (!in) {                                  /* not a corner of the ring in it: all of it inside, or all outside */
            const double x0 = (c[0].v[0] / c[0].v[2] + c[1].v[0] / c[1].v[2] + c[2].v[0] / c[2].v[2]) / 3, y0 = (c[0].v[1] / c[0].v[2] + c[1].v[1] / c[1].v[2] + c[2].v[1] / c[2].v[2]) / 3;
            for (j = 0, i = R->n - 1; j < R->n; i = j++)
                if ((R->p[j][1] > y0) != (R->p[i][1] > y0) && x0 < (R->p[i][0] - R->p[j][0]) * (y0 - R->p[j][1]) / (R->p[i][1] - R->p[j][1]) + R->p[j][0])
                    in = !in;
            if (!in)
                return 1;
            if (whole)
                return tris_add(out, t[0], t[1], t[2], q);
            return ring_store(&S, t, c, n, back, out, x);
        }
    }
    for (i = 0; i < m; i++)
        byr[i] = byc[i] = i;
    for (i = 1; i < m; i++)
        for (k = i; k > 0; k--) {
            const Cross *p = &cr[byr[k - 1]], *w = &cr[byr[k]];
            if (p->j < w->j || (p->j == w->j && p->s <= w->s))
                break;
            j = byr[k]; byr[k] = byr[k - 1]; byr[k - 1] = j;
        }
    for (i = 1; i < m; i++)
        for (k = i; k > 0; k--) {
            const Cross *p = &cr[byc[k - 1]], *w = &cr[byc[k]];
            if (p->k < w->k || (p->k == w->k && p->u <= w->u))
                break;
            j = byc[k]; byc[k] = byc[k - 1]; byc[k - 1] = j;
        }
    for (i = 0; i < (m ? m : 1); i++) {
        int len = 0, cur = i;
        if (m && (cr[i].used || !cr[i].in))
            continue;
#define PUT_RING(J) do { Cor *w = &loop[len++]; const double *p = R->p[J], w0 = det3(S.v[1], S.v[2], p), w1 = det3(S.v[2], S.v[0], p), w2 = det3(S.v[0], S.v[1], p), \
                             sum = w0 + w1 + w2; \
                         w->w[0] = w0 / sum; w->w[1] = w1 / sum; w->w[2] = w2 / sum; w->a = w->b = -1; w->t = 0; \
                         for (j = 0; j < 3; j++) w->v[j] = S.v[0][j] * w->w[0] + S.v[1][j] * w->w[1] + S.v[2][j] * w->w[2]; } while (0)
        if (!m)
            for (k = 0; k < R->n; k++)
                PUT_RING(k);
        for (guard = 0; m && guard <= m; guard++) { /* along the ring to where it leaves, along the triangle's sides to where it comes in again */
            int at = 0, nx;
            while (byr[at] != cur)
                at++;
            nx = byr[(at + 1) % m];
            if (cr[nx].in || cr[nx].used || len + R->n + n + 4 > (int)(sizeof loop / sizeof *loop))
                goto ears;
            cr[cur].used = cr[nx].used = 1;
            loop[len++] = cr[cur].c;
            for (k = cr[cur].j; k != cr[nx].j || (at == m - 1 && k == cr[cur].j);) {
                k = (k + 1) % R->n;
                PUT_RING(k);
                if (k == cr[nx].j)
                    break;
            }
            loop[len++] = cr[nx].c;
            for (at = 0; byc[at] != nx; at++)
                ;
            cur = byc[(at + 1) % m];
            if (!cr[cur].in)
                goto ears;
            for (k = cr[nx].k; k != cr[cur].k || (at == m - 1 && k == cr[nx].k);) {
                k = (k + 1) % n;
                loop[len++] = c[k];
                if (k == cr[cur].k)
                    break;
            }
            if (cur == i)
                break;
            if (cr[cur].used)
                goto ears;
        }
#undef PUT_RING
        if (len >= 3 && !ring_store(&S, t, loop, len, back, out, x))
            return 0;
    }
    return 1;
ears:
    out->n = had;
    return ring_ears(R, &S, t, c, lab, n, back, 0, out, x);
}

/* The triangles, cut. both = the material is seen from its back too. */
static int ring_cut(const Ring *R, Tris *l, int both, int how, Extras *x)
{
    Tris o;
    int i, c, good = 1;
    memset(&o, 0, sizeof o);
    for (i = 0; i < l->n && good; i++) {
        const float *q = l->q[i];
        double a[3], b[3], e[3], n[3];
        int front = both;
        if (how == RING_SOLID) {                    /* (which way a solid triangle looks says nothing: whose it is, is asked later, part by part) */
            good = ring_tri(R, q, l->t[i], 1, R->deep, &o, x) && (R->deep > 1e29 || ring_tri(R, q, l->t[i], R->deep, 1e30, &o, x));
            continue;
        }
        for (c = 0; c < 3; c++) {
            a[c] = (double)q[c + 3] - q[c];
            b[c] = (double)q[c + 6] - q[c];
            e[c] = q[c] - R->eye[c];
        }
        cross3(a, b, n);
        front |= dot3(n, e) <= 0;
        if (how == RING_SEEN)
            good = ring_tri(R, q, l->t[i], 1, front ? R->deep : 1e30, &o, x);
        else if (front && R->deep < 1e29)
            good = ring_tri(R, q, l->t[i], R->deep, 1e30, &o, x);
    }
    tris_free(l);
    *l = o;
    return good;
}

/* One world piece's triangles, cut when there is a ring; x: the new corners. */
static int ref_tris(const CutLevel *L, const Ref *r, const Work *wk, const CutGroup *g, const Ring *R, int how, Tris *l, Extras *x)
{
    memset(l, 0, sizeof *l);
    return read_tris(L, r, wk, g, l) && (!R || ring_cut(R, l, wk->both, how, x));
}

static int root_of(int *p, int v)
{
    while (p[v] != v)
        v = p[v] = p[p[v]];
    return v;
}

/* Different places among n (3 floats each): of[i] = the number of place i (0, 1, ..). How many, -1 = no memory. */
static int places_of(const float (*q)[3], int n, int *of)
{
    int size = 64, i, k = 0, *tab, *first;
    while (size < n * 2)
        size *= 2;
    tab = (int *)calloc((size_t)size, sizeof *tab);
    first = (int *)malloc((size_t)(n + 1) * sizeof *first);
    if (!tab || !first)
        k = -1;
    for (i = 0; k >= 0 && i < n; i++) {
        uint32_t w[3], h;
        int c;
        float p[3];
        for (c = 0; c < 3; c++)
            p[c] = q[i][c] + 0.0f;                  /* (-0 is 0) */
        memcpy(w, p, 12);
        h = (w[0] * 0x9E3779B1u) ^ (w[1] * 0x85EBCA77u) ^ (w[2] * 0xC2B2AE3Du);
        h ^= h >> 15;
        for (h &= (uint32_t)size - 1u; tab[h]; h = (h + 1u) & ((uint32_t)size - 1u)) {
            const float *o = q[first[tab[h] - 1]];
            if (o[0] == p[0] && o[1] == p[1] && o[2] == p[2])
                break;
        }
        if (!tab[h]) {
            first[k] = i;
            tab[h] = ++k;
        }
        of[i] = tab[h] - 1;
    }
    free(tab);
    free(first);
    return k;
}

typedef struct { float lo[3], hi[3], mid[3]; int n; } Comp;

/* Triangles that share corners are one thing: of[i] = triangle i's. How many things (*out malloc'd), -1 = no memory. */
static int comps(const float (*q)[9], int n, int *of, Comp **out)
{
    int *at = (int *)malloc((size_t)n * 3u * sizeof *at + 4u), *p, m, i, k, c, r = 0;
    *out = NULL;
    m = at ? places_of((const float (*)[3])q, n * 3, at) : -1;
    p = m >= 0 ? (int *)malloc((size_t)(m + 1) * 2u * sizeof *p) : NULL;
    if (p) {
        int *num = p + m + 1;
        for (i = 0; i < m; i++) {
            p[i] = i;
            num[i] = -1;
        }
        for (i = 0; i < n; i++) {
            const int a = root_of(p, at[i * 3]);
            p[root_of(p, at[i * 3 + 1])] = a;
            p[root_of(p, at[i * 3 + 2])] = root_of(p, a);
        }
        for (i = 0; i < n; i++) {
            const int a = root_of(p, at[i * 3]);
            if (num[a] < 0)
                num[a] = r++;
            of[i] = num[a];
        }
        *out = (Comp *)calloc((size_t)r + 1u, sizeof **out);
    }
    if (!*out)
        r = -1;
    for (i = 0; i < n && r > 0; i++) {
        Comp *o = &(*out)[of[i]];
        for (k = 0; k < 3; k++)
            for (c = 0; c < 3; c++) {
                const float v = q[i][k * 3 + c];
                if ((!o->n && !k) || v < o->lo[c]) o->lo[c] = v;
                if ((!o->n && !k) || v > o->hi[c]) o->hi[c] = v;
                o->mid[c] += v / 3.0f;
            }
        o->n++;
    }
    for (i = 0; i < r; i++)
        for (c = 0; c < 3; c++)
            (*out)[i].mid[c] /= (float)(*out)[i].n;
    free(at);
    free(p);
    return r;
}

static int inside(const float *box, const float *p)
{
    return p[0] >= box[0] && p[0] <= box[3] && p[1] >= box[1] && p[1] <= box[4] && p[2] >= box[2] && p[2] <= box[5];
}

#define SLACK 5.0f                                  /* the level's own bounds of its pieces are this good */

int cut_things(CutLevel *L, CutThing **out) { return cut_things_in(L, NULL, out, NULL, NULL, NULL); }

int cut_things_in(CutLevel *L, const CutRing *ring, CutThing **out, float (**tri)[9], int **tri_of, int *ntri)
{
    CutThing *th = NULL;
    Ring R;
    float (*tq)[9] = NULL;                  /* the triangles for the caller, their things */
    int *to = NULL, nt = 0, capt = 0;
    float (*all)[3] = NULL;                 /* every thing's corners (quarter units), to see which things touch */
    int *owner = NULL, n = 0, cap = 0, na = 0, capa = 0, i, k, c, good = 1;
    CutGroup g;
    Work wk;
    char why[200];
    int have = -1, gok = 0;
    memset(&g, 0, sizeof g);
    *out = NULL;
    if (tri) {
        *tri = NULL;
        *tri_of = NULL;
        *ntri = 0;
    }
    if (ring && !ring_open(&R, ring))
        return 0;
    for (i = 0; i < L->nref && good; i++) {
        const Ref *r = &L->ref[i];
        Tris l;
        Comp *co = NULL;
        int *of, m;
        if (have < 0 || L->ref[have].mat != r->mat) {
            group_free(&g);
            gok = group_open(&L->I, r, NULL, &g, &wk, why, sizeof why);
            have = i;
        }
        if (!gok)
            continue;
        memset(&l, 0, sizeof l);
        good = read_tris(L, r, &wk, &g, &l);
        of = (int *)malloc((size_t)(l.n + 1) * sizeof *of);
        m = good && of ? comps((const float (*)[9])l.q, l.n, of, &co) : -1;
        good = m >= 0;
        for (k = 0; k < m; k++) {                   /* a part that moves has its corners round 0 0 0, its bounds where it is: not a thing */
            int here = 1;
            for (c = 0; c < 3; c++)
                here &= r->lo[c] <= co[k].mid[c] + SLACK && r->hi[c] >= co[k].mid[c] - SLACK;
            if (!here)
                m = -2;
        }
        if (m == -2) {
            free(co);
            free(of);
            tris_free(&l);
            continue;
        }
        if (good && ring) {                         /* what the ring leaves of it are other things */
            Extras x;
            memset(&x, 0, sizeof x);
            free(co);
            free(of);
            co = NULL;
            of = NULL;
            good = ring_cut(&R, &l, wk.both, RING_SEEN, &x) && (of = (int *)malloc((size_t)(l.n + 1) * sizeof *of)) != NULL;
            free(x.v);
            m = good ? comps((const float (*)[9])l.q, l.n, of, &co) : -1;
            good = m >= 0;
        }
        if (good && n + m > cap) {
            void *p = realloc(th, (size_t)(cap = (n + m) * 2) * sizeof *th);
            if (p)
                th = (CutThing *)p;
            good = p != NULL;
        }
        if (good && na + l.n * 3 > capa) {
            void *p = realloc(all, (size_t)(capa = (na + l.n * 3) * 2) * sizeof *all), *o;
            if (p)
                all = (float (*)[3])p;
            o = realloc(owner, (size_t)capa * sizeof *owner);
            if (o)
                owner = (int *)o;
            good = p && o;
        }
        if (good && tri && nt + l.n > capt) {
            void *p = realloc(tq, (size_t)(capt = (nt + l.n) * 2) * sizeof *tq), *o;
            if (p)
                tq = (float (*)[9])p;
            o = realloc(to, (size_t)capt * sizeof *to);
            if (o)
                to = (int *)o;
            good = p && o;
        }
        for (k = 0; k < l.n && good && tri; k++, nt++) {
            memcpy(tq[nt], l.q[k], 36);
            to[nt] = n + of[k];
        }
        for (k = 0; k < l.n * 3 && good; k++, na++) {
            for (c = 0; c < 3; c++)
                all[na][c] = floorf(l.q[k / 3][k % 3 * 3 + c] * 4.0f + 0.5f);
            owner[na] = n + of[k / 3];
        }
        for (k = 0; k < m && good; k++, n++) {
            CutThing *t = &th[n];
            memset(t, 0, sizeof *t);
            snprintf(t->material, sizeof t->material, "%s", r->name);
            t->through = g.slot;
            t->tris = co[k].n;
            memcpy(t->lo, co[k].lo, 12);
            memcpy(t->hi, co[k].hi, 12);
            memcpy(t->mid, co[k].mid, 12);
        }
        free(co);
        free(of);
        tris_free(&l);
    }
    group_free(&g);
    if (good && n) {
        int *at = (int *)malloc((size_t)na * sizeof *at), *p = (int *)malloc((size_t)n * sizeof *p), m;
        m = at && p ? places_of((const float (*)[3])all, na, at) : -1;
        if (m >= 0) {
            int *first = (int *)malloc((size_t)(m + 1) * sizeof *first);
            good = first != NULL;
            for (i = 0; i < n; i++)
                p[i] = i;
            for (i = 0; i < m && good; i++)
                first[i] = -1;
            for (i = 0; i < na && good; i++) {
                if (first[at[i]] < 0)
                    first[at[i]] = owner[i];
                else
                    p[root_of(p, owner[i])] = root_of(p, first[at[i]]);
            }
            for (i = 0; i < n && good; i++)
                th[i].object = root_of(p, i);
            free(first);
        } else {
            good = 0;
        }
        free(at);
        free(p);
    }
    free(all);
    free(owner);
    if (!good) {
        free(th);
        free(tq);
        free(to);
        return -1;
    }
    if (tri) {
        *tri = tq;
        *tri_of = to;
        *ntri = nt;
    }
    *out = th;
    return n;
}

/* list: "*", or names with '+' between them */
static int material_in(const char *list, const char *name)
{
    const size_t n = strlen(name);
    const char *p;
    if (!strcmp(list, "*"))
        return 1;
    for (p = list; p && *p; p = strchr(p, '+') ? strchr(p, '+') + 1 : NULL)
        if (n && !_strnicmp(p, name, n) && (p[n] == 0 || p[n] == '+'))
            return 1;
    return 0;
}

int cut_choose(const CutLevel *L, const CutThing *t, int n, const uint8_t *chosen, CutLine *o)
{
    int i, c, any = 0, all = 0, extra = 0, pass;
    memset(o, 0, sizeof *o);
    snprintf(o->level, sizeof o->level, "%s", L->level);
    o->scale = 1.0f;
    o->surface = -1;
    o->tint[0] = o->tint[1] = o->tint[2] = 1.0f;
    for (i = 0; i < n; i++) {
        if (!chosen[i])
            continue;
        for (c = 0; c < 3; c++) {
            if (!any || t[i].mid[c] < o->box[c]) o->box[c] = t[i].mid[c];
            if (!any || t[i].mid[c] > o->box[c + 3]) o->box[c + 3] = t[i].mid[c];
        }
        any = 1;
        if (!t[i].material[0] || strlen(o->mat) + strlen(t[i].material) + 2 > sizeof o->mat)
            all = 1;
        else if (!o->mat[0] || !material_in(o->mat, t[i].material))
            snprintf(o->mat + strlen(o->mat), sizeof o->mat - strlen(o->mat), "%s%s", o->mat[0] ? "+" : "", t[i].material);
    }
    if (!any)
        return -1;
    if (all)
        strcpy(o->mat, "*");
    for (pass = 0; pass < 2; pass++) {              /* some room round it, less when that brings something else along */
        CutLine l = *o;
        const float room = pass ? 0.6f : 5.0f;
        for (c = 0; c < 3; c++) {
            l.box[c] = floorf((o->box[c] - room) * 10.0f) / 10.0f;
            l.box[c + 3] = ceilf((o->box[c + 3] + room) * 10.0f) / 10.0f;
        }
        for (extra = 0, i = 0; i < n; i++)
            extra += !chosen[i] && material_in(l.mat, t[i].material) && inside(l.box, t[i].mid);
        if (pass || !extra) {
            *o = l;
            break;
        }
    }
    return extra;
}

static uint32_t pack_normal(const float *n);

/* ── The cut ─────────────────────────────────────────────────────────────────────────────────────────────────────── */

/* The baked light is one picture for much of the level: only the spots the piece uses, packed into a small picture of their own
 * (whole 4 x 4 blocks, so nothing is compressed again), and its corners' places on it anew. */
typedef struct { int x0, y0, w, h, x, y; float shift[2]; } Spot;       /* blocks: where in the old one, how big, where in the new one */

static int spot_cmp(const void *a, const void *b)
{
    const Spot *p = *(Spot *const *)a, *q = *(Spot *const *)b;
    return q->h != p->h ? q->h - p->h : q->w != p->w ? q->w - p->w : p < q ? -1 : p > q;
}

/* Rows of spots, the highest first, in a picture `w` blocks wide: how high it gets. */
static int spots_lay(Spot **s, int n, int w)
{
    int i, x = 0, y = 0, row = 0;
    for (i = 0; i < n; i++) {
        if (x + s[i]->w > w) {
            x = 0;
            y += row;
            row = 0;
        }
        s[i]->x = x;
        s[i]->y = y;
        x += s[i]->w;
        if (s[i]->h > row)
            row = s[i]->h;
    }
    return y + row;
}

static void light_crop(CutPiece *a, CutGroup *g)
{
    uint32_t *f = NULL, i;
    int j, k, s = -1, W, H, n = 0, best = 0, bw = 0, bh = 0, w, most = 1, *p = NULL, *num = NULL;
    float us = 0.0f;
    CutPicture *t, *nt;
    Spot *sp = NULL, **order = NULL;
    for (j = 0; j < g->ntex; j++)
        if (g->light >= 0 && g->tex[j].tex == g->light && g->tex[j].at + 1u < g->nw) {
            s = g->tex[j].uv;
            f = &g->w[g->tex[j].at + 1u];
        }
    if (!f || !g->nv || a->t[g->light].format != 0x0C)
        return;
    for (i = 0; i + 4 < g->nw && i < g->arr_at + 700u; i++)     /* the constant that scales the picture places: c[108] */
        if (g->w[i] == ((1u << 18) | 0x1EA4u) && g->w[i + 1] == 108u && g->w[i + 2] == ((4u << 18) | 0xB80u))
            memcpy(&us, &g->w[i + 3], 4);
    for (j = 0; j < g->ntex; j++)                   /* another picture lies by the same places: they can't be moved */
        if (g->tex[j].uv == s && g->tex[j].tex != g->light)
            return;
    if (s < 0 || !(us > 0.0f && us < 0.1f))
        return;
    W = a->t[g->light].w;
    H = a->t[g->light].h;
    p = (int *)malloc((size_t)g->nv * sizeof *p);
    num = (int *)malloc((size_t)g->nv * sizeof *num);
    sp = (Spot *)calloc(g->nv, sizeof *sp);
    order = (Spot **)malloc(g->nv * sizeof *order);
    if (!p || !num || !sp || !order || W < 8 || H < 8 || (uint32_t)(W * H / 2) > a->t[g->light].size)
        goto out;
    for (i = 0; i < g->nv; i++) {
        p[i] = (int)i;
        num[i] = -1;
    }
    for (i = 0; i + 2 < g->nidx; i += 3)
        for (k = 1; k < 3; k++)
            p[root_of(p, (int)g->idx[i + (uint32_t)k])] = root_of(p, (int)g->idx[i]);
    for (i = 0; i < g->nv; i++)
        if (num[root_of(p, (int)i)] < 0)
            num[root_of(p, (int)i)] = n++;
    for (k = 0; k < n; k++) {
        float lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
        int b[4];
        for (i = 0; i < g->nv; i++) {
            int16_t q[2];
            if (num[root_of(p, (int)i)] != k)
                continue;
            memcpy(q, g->attr[s] + (size_t)i * 4u, 4);
            for (j = 0; j < 2; j++) {
                lo[j] = fminf(lo[j], (float)q[j] * us);
                hi[j] = fmaxf(hi[j], (float)q[j] * us);
            }
        }
        for (j = 0; j < 2; j++) {
            const int size = j ? H : W;
            sp[k].shift[j] = floorf(lo[j] + 0.002f);
            lo[j] -= sp[k].shift[j];
            hi[j] -= sp[k].shift[j];
            if (hi[j] > 1.002f)
                goto out;                           /* it goes over the picture's edge: left as it is */
            b[j] = (int)floorf((lo[j] * (float)size - 1.0f) / 4.0f);
            b[j + 2] = (int)floorf((hi[j] * (float)size + 1.0f) / 4.0f);
            if (b[j] < 0) b[j] = 0;
            if (b[j + 2] > size / 4 - 1) b[j + 2] = size / 4 - 1;
            if (b[j] > b[j + 2]) b[j] = b[j + 2];
        }
        sp[k].x0 = b[0];
        sp[k].y0 = b[1];
        sp[k].w = b[2] - b[0] + 1;
        sp[k].h = b[3] - b[1] + 1;
        if (sp[k].w > most)
            most = sp[k].w;
        order[k] = &sp[k];
    }
    qsort(order, (size_t)n, sizeof *order, spot_cmp);
    for (w = 2; w <= 256; w *= 2) {
        int h = 2, want;
        if (w < most)
            continue;
        want = spots_lay(order, n, w);
        while (h < want)
            h *= 2;
        if (h <= 256 && (!best || w * h < best || (w * h == best && (w > h ? w : h) < (bw > bh ? bw : bh)))) {
            best = w * h;
            bw = w;
            bh = h;
        }
    }
    if (!best || best * 8 >= (int)a->t[g->light].size || !(nt = (CutPicture *)realloc(a->t, (size_t)(a->nt + 1) * sizeof *nt)))
        goto out;
    spots_lay(order, n, bw);
    a->t = nt;
    t = &a->t[g->light];
    nt += a->nt;
    memset(nt, 0, sizeof *nt);
    if (!(nt->b = (uint8_t *)calloc((size_t)best, 8)))
        goto out;
    nt->size = (uint32_t)best * 8u;
    nt->key = 0xFFFF0000u + (uint32_t)a->nt;
    nt->w = bw * 4;
    nt->h = bh * 4;
    nt->mips = 1;
    nt->format = 0x0C;
    for (k = 0; k < n; k++)
        for (j = 0; j < sp[k].h; j++)
            memcpy(nt->b + (size_t)((sp[k].y + j) * bw + sp[k].x) * 8u, t->b + (size_t)((sp[k].y0 + j) * (W / 4) + sp[k].x0) * 8u, (size_t)sp[k].w * 8u);
    for (i = 0; i < g->nv; i++) {
        const Spot *o = &sp[num[root_of(p, (int)i)]];
        int16_t q[2];
        memcpy(q, g->attr[s] + (size_t)i * 4u, 4);
        q[0] = (int16_t)lroundf((((float)q[0] * us - o->shift[0]) * (float)W + (float)((o->x - o->x0) * 4)) / (float)nt->w / us);
        q[1] = (int16_t)lroundf((((float)q[1] * us - o->shift[1]) * (float)H + (float)((o->y - o->y0) * 4)) / (float)nt->h / us);
        memcpy(g->attr[s] + (size_t)i * 4u, q, 4);
    }
    for (j = 0; (1 << j) < nt->w; j++)
        ;
    for (k = 0; (1 << k) < nt->h; k++)
        ;
    *f = (*f & 0xF000FFFFu) | 1u << 16 | (uint32_t)j << 20 | (uint32_t)k << 24;
    for (j = 0; j < g->ntex; j++)
        if (g->tex[j].tex == g->light)
            g->tex[j].tex = a->nt;
    g->light = a->nt++;
out:
    free(p);
    free(num);
    free(sp);
    free(order);
}

static int vertex_room(Work *wk, CutGroup *g)
{
    int s;
    if (g->nv >= wk->cap_v) {
        const uint32_t cap = wk->cap_v ? wk->cap_v * 2u : 1024u;
        for (s = 0; s < 16; s++)
            if ((g->fmt[s] >> 4) & 15u) {
                uint8_t *p = (uint8_t *)realloc(g->attr[s], (size_t)cap * (g->fmt[s] >> 8) + 1u);
                if (!p) {
                    wk->bad = 1;
                    return 0;
                }
                g->attr[s] = p;
            }
        wk->cap_v = cap;
    }
    return 1;
}

static uint32_t vertex_of(const Img *I, Work *wk, CutGroup *g, uint32_t v)
{
    int s;
    v &= 0xFFFFu;
    if (wk->map[v])
        return wk->map[v] - 1u;
    if (!vertex_room(wk, g))
        return 0;
    for (s = 0; s < 16; s++)
        if ((g->fmt[s] >> 4) & 15u) {
            const uint32_t stride = g->fmt[s] >> 8, from = array_at(wk, g, s, v);
            if (from)
                memcpy(g->attr[s] + (size_t)g->nv * stride, I->b + from, stride);
            else
                memset(g->attr[s] + (size_t)g->nv * stride, 0, stride);
        }
    wk->map[v] = ++g->nv;
    return g->nv - 1u;
}

/* A corner the ring made: everything it has (place, direction, places on the pictures, colour) between that of the level's corners round it. */
static uint32_t vertex_new(const Img *I, Work *wk, CutGroup *g, Extra *e)
{
    int s, k, n, most = e->w[1] > e->w[0] ? 1 : 0;
    if (e->made)
        return e->made - 1u;
    if (e->w[2] > e->w[most])
        most = 2;
    if (!vertex_room(wk, g))
        return 0;
    for (s = 0; s < 16; s++) {
        const uint32_t stride = g->fmt[s] >> 8, type = g->fmt[s] & 15u;
        const int cnt = (int)(g->fmt[s] >> 4 & 15u), size = type == 2u ? 4 : type == 1u || type == 5u ? 2 : 1;
        uint8_t *to = g->attr[s] + (size_t)g->nv * stride;
        uint32_t at[3];
        if (!cnt)
            continue;
        for (k = 0; k < 3; k++)
            at[k] = array_at(wk, g, s, e->i[k] & 0xFFFFu);
        if (!at[0] || !at[1] || !at[2]) {
            memset(to, 0, stride);
            continue;
        }
        memcpy(to, I->b + at[most], stride);
        if (type == 6u) {
            double r[3] = { 0, 0, 0 }, len = 0, had = 0;
            float f[3];
            uint32_t w;
            for (k = 0; k < 3; k++) {
                w = rd32(I, at[k]);
                const double v[3] = { ((int32_t)(w << 21) >> 21) / 1023.0, ((int32_t)(w << 10) >> 21) / 1023.0, ((int32_t)w >> 22) / 511.0 };
                for (n = 0; n < 3; n++)
                    r[n] += v[n] * e->w[k];
                had += sqrt(dot3(v, v)) * e->w[k];
            }
            len = sqrt(dot3(r, r));
            for (n = 0; n < 3; n++)
                f[n] = len > 1e-6 ? (float)fmax(-1, fmin(1, r[n] * had / len)) : 0.0f;
            w = pack_normal(f);
            if (len > 1e-6)
                memcpy(to, &w, 4);
            continue;
        }
        for (n = 0; n < cnt && (uint32_t)((n + 1) * size) <= stride; n++) {
            double v = 0;
            for (k = 0; k < 3; k++)
                v += e->w[k] * (size == 4 ? rdf(I, at[k] + 4u * (uint32_t)n) : size == 2 ? (int16_t)rd16(I, at[k] + 2u * (uint32_t)n) : I->b[at[k] + (uint32_t)n]);
            if (size == 4) {
                const float f = (float)v;
                memcpy(to + n * 4, &f, 4);
            } else if (size == 2) {
                const int16_t h = (int16_t)lround(fmax(-32768, fmin(32767, v)));
                memcpy(to + n * 2, &h, 2);
            } else {
                to[n] = (uint8_t)lround(fmax(0, fmin(255, v)));
            }
        }
    }
    e->made = ++g->nv;
    return g->nv - 1u;
}

/* One world piece's things that stand in the box. */
static int ref_cut(const CutLevel *L, const Ref *r, const float *box, const Ring *R, Work *wk, CutGroup *g)
{
    Tris l;
    Extras x;
    Comp *co = NULL;
    int *of, m, i, k, good;
    memset(&x, 0, sizeof x);
    good = ref_tris(L, r, wk, g, R, RING_SEEN, &l, &x);
    of = (int *)malloc((size_t)(l.n + 1) * sizeof *of);
    m = good && of ? comps((const float (*)[9])l.q, l.n, of, &co) : -1;
    good = m >= 0;
    for (i = 0; good && i < l.n; i++) {
        if (!inside(box, co[of[i]].mid))
            continue;
        if (g->nidx + 3u > wk->cap_i) {
            const uint32_t cap = wk->cap_i ? wk->cap_i * 2u : 3072u;
            uint32_t *p = (uint32_t *)realloc(g->idx, (size_t)cap * 4u);
            if (!p) {
                good = 0;
                break;
            }
            wk->cap_i = cap;
            g->idx = p;
        }
        for (k = 0; k < 3; k++)
            g->idx[g->nidx++] = l.t[i][k] >= EXTRA ? vertex_new(&L->I, wk, g, &x.v[l.t[i][k] - EXTRA]) : vertex_of(&L->I, wk, g, l.t[i][k]);
    }
    free(x.v);
    free(co);
    free(of);
    tris_free(&l);
    return good && !wk->bad;
}

/* -- What is solid of the piece: a level's solid shape is mostly its drawn triangles again, but nothing in it says whose --------------- */

typedef struct { float lo[3], hi[3]; int from, to, next; } Node;        /* its first half is the node after it, its second `next` (0: a leaf) */
typedef struct { const float (*q)[9]; int *of, n; Node *node; int nodes; } Tree;

static int tree_split(Tree *t, int from, int to)
{
    const int me = t->nodes++;
    Node *n = &t->node[me];
    float lo[3], hi[3];
    int i, k, c, axis = 0, a = from, b;
    n->from = from;
    n->to = to;
    n->next = 0;
    for (c = 0; c < 3; c++) {
        n->lo[c] = lo[c] = 1e30f;
        n->hi[c] = hi[c] = -1e30f;
        for (i = from; i < to; i++) {
            const float *q = t->q[t->of[i]], v = q[c] + q[c + 3] + q[c + 6];
            for (k = 0; k < 9; k += 3) {
                n->lo[c] = fminf(n->lo[c], q[c + k]);
                n->hi[c] = fmaxf(n->hi[c], q[c + k]);
            }
            lo[c] = fminf(lo[c], v);
            hi[c] = fmaxf(hi[c], v);
        }
        if (hi[c] - lo[c] > hi[axis] - lo[axis])
            axis = c;
    }
    if (to - from <= 6)
        return me;
    for (k = 0; k < 8; k++) {                       /* halve the longest side where both halves get enough */
        const float mid = (lo[axis] + hi[axis]) * 0.5f;
        for (a = from, b = to - 1; a <= b;) {
            const float *q = t->q[t->of[a]];
            if (q[axis] + q[axis + 3] + q[axis + 6] < mid) {
                a++;
            } else {
                const int x = t->of[a];
                t->of[a] = t->of[b];
                t->of[b--] = x;
            }
        }
        if (a - from < (to - from) / 5)
            lo[axis] = mid;
        else if (to - a < (to - from) / 5)
            hi[axis] = mid;
        else
            break;
    }
    if (a - from < (to - from) / 8 || to - a < (to - from) / 8)
        a = (from + to) / 2;
    tree_split(t, from, a);
    i = tree_split(t, a, to);
    t->node[me].next = i;
    return me;
}

static int tree_open(Tree *t, const Tris *l)
{
    int i;
    memset(t, 0, sizeof *t);
    t->q = (const float (*)[9])l->q;
    t->n = l->n;
    t->of = (int *)malloc((size_t)(l->n + 1) * sizeof *t->of);
    t->node = (Node *)malloc((size_t)(l->n * 2 + 1) * sizeof *t->node);
    if (!t->of || !t->node)
        return 0;
    for (i = 0; i < l->n; i++)
        t->of[i] = i;
    if (l->n)
        tree_split(t, 0, l->n);
    return 1;
}

static void tree_free(Tree *t) { free(t->of); free(t->node); memset(t, 0, sizeof *t); }

/* The square of the way from p to a triangle. */
static float to_tri(const float *p, const float *q)
{
    float ab[3], ac[3], ap[3], d1 = 0, d2 = 0, d3, d4, d5, d6, bb = 0, cc = 0, bc = 0, u = 0, v = 0, va, vb, vc, r = 0;
    int i;
    for (i = 0; i < 3; i++) {
        ab[i] = q[i + 3] - q[i];
        ac[i] = q[i + 6] - q[i];
        ap[i] = p[i] - q[i];
        d1 += ab[i] * ap[i];
        d2 += ac[i] * ap[i];
        bb += ab[i] * ab[i];
        cc += ac[i] * ac[i];
        bc += ab[i] * ac[i];
    }
    d3 = d1 - bb; d4 = d2 - bc; d5 = d1 - bc; d6 = d2 - cc;
    vc = d1 * d4 - d3 * d2; vb = d5 * d2 - d1 * d6; va = d3 * d6 - d5 * d4;
    if (d1 <= 0 && d2 <= 0) {
        ;                                           /* nearest to its corner a, to b, to the side ab, to c, to ac, to bc, to its inside */
    } else if (d3 >= 0 && d4 <= d3) {
        u = 1;
    } else if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        u = d1 / (d1 - d3);
    } else if (d6 >= 0 && d5 <= d6) {
        v = 1;
    } else if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        v = d2 / (d2 - d6);
    } else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
        v = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        u = 1 - v;
    } else if (va + vb + vc != 0) {
        u = vb / (va + vb + vc);
        v = vc / (va + vb + vc);
    }
    for (i = 0; i < 3; i++) {
        const float d = ap[i] - ab[i] * u - ac[i] * v;
        r += d * d;
    }
    return r;
}

static void normal_of(const float *q, float *n)
{
    const float a[3] = { q[3] - q[0], q[4] - q[1], q[5] - q[2] }, b[3] = { q[6] - q[0], q[7] - q[1], q[8] - q[2] };
    n[0] = a[1] * b[2] - a[2] * b[1];
    n[1] = a[2] * b[0] - a[0] * b[2];
    n[2] = a[0] * b[1] - a[1] * b[0];
}

static float to_node(const float *p, const Node *n)
{
    float r = 0;
    int c;
    for (c = 0; c < 3; c++) {
        const float d = fmaxf(0.0f, fmaxf(n->lo[c] - p[c], p[c] - n->hi[c]));
        r += d * d;
    }
    return r;
}

/* *best: the square of the way from p to the nearest triangle, if that is less. nrm: only triangles that lie about as that one does. */
static void tree_near(const Tree *t, int i, const float *p, const float *nrm, float *best)
{
    const Node *n = &t->node[i];
    if (!t->n || to_node(p, n) >= *best)
        return;
    if (n->next) {
        const int second = to_node(p, &t->node[n->next]) < to_node(p, n + 1);
        tree_near(t, second ? n->next : i + 1, p, nrm, best);
        tree_near(t, second ? i + 1 : n->next, p, nrm, best);
        return;
    }
    for (i = n->from; i < n->to; i++) {
        const float *q = t->q[t->of[i]], d = to_tri(p, q);
        if (d >= *best)
            continue;
        if (nrm) {
            float m[3], dot;
            normal_of(q, m);
            dot = m[0] * nrm[0] + m[1] * nrm[1] + m[2] * nrm[2];
            if (dot * dot < 0.09f * (m[0] * m[0] + m[1] * m[1] + m[2] * m[2]) * (nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]))
                continue;
        }
        *best = d;
    }
}

typedef struct { Tris own, other; Tree to, tx; float room[6], most; } Round;        /* the drawn triangles of the piece, and the others round it; how far (squared) from the piece
                                                                                      what is solid of it can lie */

#define ROOM 60.0f

static void round_close(Round *R) { tris_free(&R->own); tris_free(&R->other); tree_free(&R->to); tree_free(&R->tx); }

static int round_open(const CutLevel *L, const CutLine *line, const Ring *ring, const CutPiece *a, Round *R)
{
    int k, c, g, i, good = 1;
    memset(R, 0, sizeof *R);
    R->most = ring ? ROOM * ROOM : 1e18f;
    for (c = 0; c < 3; c++) {
        R->room[c] = a->lo[c] - ROOM;
        R->room[c + 3] = a->hi[c] + ROOM;
    }
    for (g = 0; g < a->ng; g++)
        for (i = 0; good && i + 2 < (int)a->g[g].nidx; i += 3) {
            float q[9];
            for (k = 0; k < 3; k++)
                cut_corner(a, &a->g[g], a->g[g].idx[i + k], q + k * 3, NULL, NULL);
            good = tris_add(&R->own, 0, 0, 0, q);
        }
    for (k = 0; good && k < L->nref; k++) {
        const Ref *r = &L->ref[k];
        CutGroup gr;
        Work wk;
        Tris l;
        Extras x;
        Comp *co = NULL;
        int *of = NULL, in = 1;
        char why[8];
        for (c = 0; c < 3; c++)
            in &= r->lo[c] <= R->room[c + 3] + SLACK && r->hi[c] >= R->room[c] - SLACK;
        if (!in || !group_open(&L->I, r, NULL, &gr, &wk, why, sizeof why))
            continue;
        for (g = 0; g < a->ng && strcmp(a->g[g].name, r->name); g++)
            ;
        memset(&l, 0, sizeof l);
        memset(&x, 0, sizeof x);
        if (ring && g < a->ng) {                    /* what stood hidden behind the piece is the level's */
            good = ref_tris(L, r, &wk, &gr, ring, RING_BEHIND, &l, &x);
            for (i = 0; good && i < l.n; i++)
                good = tris_add(&R->other, 0, 0, 0, l.q[i]);
            tris_free(&l);
        }
        good = good && ref_tris(L, r, &wk, &gr, g < a->ng ? ring : NULL, RING_SEEN, &l, &x);
        free(x.v);
        if (good && g < a->ng) {                    /* one of the piece's materials: its things in the box are the piece */
            of = (int *)malloc((size_t)(l.n + 1) * sizeof *of);
            good = of && comps((const float (*)[9])l.q, l.n, of, &co) >= 0;
        }
        for (i = 0; good && i < l.n; i++) {
            const float *q = l.q[i];
            if (co && inside(line->box, co[of[i]].mid))
                continue;
            for (c = 0, in = 1; c < 3; c++)
                in &= fminf(q[c], fminf(q[c + 3], q[c + 6])) <= R->room[c + 3] && fmaxf(q[c], fmaxf(q[c + 3], q[c + 6])) >= R->room[c];
            if (in)
                good = tris_add(&R->other, 0, 0, 0, q);
        }
        group_free(&gr);
        free(co);
        free(of);
        tris_free(&l);
    }
    return good && tree_open(&R->to, &R->own) && tree_open(&R->tx, &R->other);
}

/* How much of a solid triangle (*area) is the piece's: seven points of it (a small one: its middle), each nearer to the piece than to
 * anything else drawn there that lies the same way. */
static float mine_of(const Round *R, const float *q, float *area)
{
    static const float at[7][3] = { { .34f, .33f, .33f }, { .8f, .1f, .1f }, { .1f, .8f, .1f }, { .1f, .1f, .8f }, { .45f, .45f, .1f }, { .45f, .1f, .45f }, { .1f, .45f, .45f } };
    float n[3], mine = 0;
    int i, c;
    int points = 1;
    for (c = 0; c < 9; c++)
        if (fabsf(q[c] - q[(c + 3) % 9]) > 40.0f)
            points = 7;
    normal_of(q, n);
    *area = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) * 0.5f + 0.001f;
    for (i = 0; i < points; i++) {
        float p[3], own = 1.0f, other = 1e18f, limit;
        for (c = 0; c < 3; c++)
            p[c] = q[c] * at[i][0] + q[c + 3] * at[i][1] + q[c + 6] * at[i][2];
        if (!inside(R->room, p))
            continue;
        tree_near(&R->to, 0, p, NULL, &own);        /* most lie on something drawn, here ... */
        if (own >= 1.0f) {
            tree_near(&R->tx, 0, p, n, &other);     /* ... or there */
            own = limit = (sqrtf(other) + 1.0f) * (sqrtf(other) + 1.0f);
            tree_near(&R->to, 0, p, NULL, &own);
            if (own >= limit || own > R->most)
                continue;
        }
        mine += *area / (float)points;
    }
    return mine;
}

/* The solid triangles of the piece. Whole things with their middle in the box, if a third of them is the piece's (a rough shape round some
 * bins is, a beam that leans on a wall of sandbags is another thing's); of the rest, such as a solid shape that hangs together with the
 * ground, the triangles in the box that are the piece's. */
static int hits_cut(const CutLevel *L, uint32_t e, const float *box, const Ring *ring, const Round *R, Tris *got, uint16_t **surf)
{
    const Img *I = &L->I;
    uint32_t st[512];
    int sp = 0, guard = 0, good = 1;
    if (e)
        st[sp++] = rd32(I, rd32(I, e));
    while (sp > 0 && guard++ < 20000 && good) {
        const uint32_t n = st[--sp];
        uint32_t j, cnt, arr;
        if (!ok(I, n, 0x24))
            continue;
        if (sp < 510) {
            st[sp++] = rd32(I, n + 0xC);
            st[sp++] = rd32(I, n + 4);
        }
        if (rd32(I, n + 0x10) != 6u)
            continue;
        cnt = rd32(I, n + 0x18);
        arr = rd32(I, n + 0x1C);
        for (j = 0; j < cnt && j < 64u && good; j++) {
            const uint32_t p = arr + j * 0x4Cu, vt = rd32(I, p), tr = rd32(I, p + 0x10), nt = rd32(I, p + 0x14);
            const float s = ok(I, p, 0x4C) ? L->scale / (float)(1 << (I->b[p + 5] & 15)) : 1.0f;
            Tris l;
            Comp *co = NULL;
            float (*sum)[2] = NULL, *mine = NULL;   /* each thing's area, and how much of it is the piece's; each triangle's part */
            int *of = NULL, m = 0, i, k, c;
            memset(&l, 0, sizeof l);
            if (nt >= 2000000u || !ok(I, tr, nt * 8u))
                continue;
            for (i = 0; i < (int)nt && good; i++) {
                float q[9];
                for (k = 0; k < 3; k++)
                    for (c = 0; c < 3; c++)
                        q[k * 3 + c] = (float)(int16_t)rd16(I, vt + 8u * rd16(I, tr + (uint32_t)i * 8u + 2u * (uint32_t)k) + 2u * (uint32_t)c) * s;
                good = tris_add(&l, rd16(I, tr + (uint32_t)i * 8u + 6u), 0, 0, q);
            }
            good = good && (!ring || ring_cut(ring, &l, 1, RING_SOLID, NULL));
            of = (int *)malloc((size_t)(l.n + 1) * sizeof *of);
            m = good && of ? comps((const float (*)[9])l.q, l.n, of, &co) : -1;
            sum = m >= 0 ? (float (*)[2])calloc((size_t)m + 1u, sizeof *sum) : NULL;
            mine = (float *)calloc((size_t)l.n + 1u, sizeof *mine);
            good = sum && mine;
            for (i = 0; i < l.n && good; i++) {
                const float *q = l.q[i];
                const int whole = inside(box, co[of[i]].mid);
                float area;
                if (!whole && !(inside(box, q) && inside(box, q + 3) && inside(box, q + 6)))
                    continue;
                mine[i] = mine_of(R, q, &area) / area;
                if (whole) {
                    sum[of[i]][0] += area;
                    sum[of[i]][1] += area * mine[i];
                }
            }
            for (i = 0; i < l.n && good; i++) {
                const float *q = l.q[i], *w = sum[of[i]];
                if (!(w[0] > 0 && w[1] > w[0] * (ring ? 0.9f : 0.35f))      /* (what the ring left of the ground goes on behind a rock: triangle by triangle) */
                    && !(mine[i] > 0.5f && inside(box, q) && inside(box, q + 3) && inside(box, q + 6)))
                    continue;
                if (got->n >= 60000)
                    break;
                good = tris_add(got, l.t[i][0], 0, 0, q);
            }
            free(sum);
            free(mine);
            free(co);
            free(of);
            tris_free(&l);
        }
    }
    *surf = (uint16_t *)malloc((size_t)(got->n + 1) * 2u);
    for (sp = 0; *surf && sp < got->n; sp++)
        (*surf)[sp] = (uint16_t)got->t[sp][0];
    return good && *surf;
}

#define PART_MAX 128                                /* solid triangles in a part: the game tests all of a part's at once */

static void part_split(const float (*q)[9], int *of, int from, int to, int *part, int *np, int cap)
{
    float lo[3], hi[3], mid;
    int i, c, axis = 0, a, b, tries;
    if (to - from <= PART_MAX || *np + 1 >= cap) {
        part[(*np)++] = from;
        return;
    }
    for (c = 0; c < 3; c++) {
        lo[c] = 1e30f;
        hi[c] = -1e30f;
        for (i = from; i < to; i++) {
            const float v = q[of[i]][c] + q[of[i]][c + 3] + q[of[i]][c + 6];
            if (v < lo[c]) lo[c] = v;
            if (v > hi[c]) hi[c] = v;
        }
        if (hi[c] - lo[c] > hi[axis] - lo[axis])
            axis = c;
    }
    a = from;
    for (tries = 0; tries < 8; tries++) {           /* halve the longest side where both halves get enough */
        mid = (lo[axis] + hi[axis]) * 0.5f;
        for (a = from, b = to - 1; a <= b;) {
            const float *t = q[of[a]];
            if (t[axis] + t[axis + 3] + t[axis + 6] < mid) {
                a++;
            } else {
                const int x = of[a];
                of[a] = of[b];
                of[b--] = x;
            }
        }
        if (a - from < (to - from) / 5)
            lo[axis] = mid;
        else if (to - a < (to - from) / 5)
            hi[axis] = mid;
        else
            break;
    }
    if (a <= from || a >= to)
        a = (from + to) / 2;
    part_split(q, of, from, a, part, np, cap);
    part_split(q, of, a, to, part, np, cap);
}

static int hits_store(CutPiece *a, const Tris *l, const uint16_t *surf)
{
    const int n = l->n;
    int *of = (int *)malloc((size_t)(n + 1) * sizeof *of), *at = (int *)malloc((size_t)(n * 3 + 1) * sizeof *at), i, k, m = -1;
    a->ht = (uint16_t (*)[3])malloc((size_t)(n + 1) * sizeof *a->ht);
    a->hs = (uint16_t *)malloc((size_t)(n + 1) * 2u);
    a->part = (int *)malloc((size_t)(n + 2) * sizeof *a->part);
    if (of && at && a->ht && a->hs && a->part)
        m = places_of((const float (*)[3])l->q, n * 3, at);
    if (m >= 0)
        a->hv = (float (*)[3])malloc((size_t)(m + 1) * sizeof *a->hv);
    if (a->hv && m <= 65535) {
        for (i = 0; i < n; i++)
            of[i] = i;
        a->nparts = 0;
        if (n)
            part_split((const float (*)[9])l->q, of, 0, n, a->part, &a->nparts, n + 1);
        a->part[a->nparts] = n;
        for (i = 0; i < n; i++) {
            for (k = 0; k < 3; k++) {
                a->ht[i][k] = (uint16_t)at[of[i] * 3 + k];
                memcpy(a->hv[a->ht[i][k]], l->q[of[i]] + k * 3, 12);
            }
            a->hs[i] = surf[of[i]];
        }
        a->nhv = m;
        a->nht = n;
    }
    free(of);
    free(at);
    return a->hv && m <= 65535;
}

/* A surface number is a place in its level's own list (collision +4 -> records, +8 u16 a record's size, +0xA how many): 48 is the
 * cloth of MPBeach's sandbags and the grinder's blades in HauntedHouse, where they killed who stood on them (2026-12-21). So a
 * piece keeps what its surfaces are. */
static int hits_kinds(CutPiece *a, const Img *I, uint32_t e)
{
    const uint32_t col = e ? rd32(I, e) : 0, list = col ? rd32(I, col + 4u) : 0, size = col ? rd16(I, col + 8u) : 0,
                   n = col ? rd16(I, col + 0xAu) : 0;
    int i;
    if (!(a->hk = (uint32_t *)malloc((size_t)(a->nht + 1) * 4u)))
        return 0;
    for (i = 0; i < a->nht; i++)
        a->hk[i] = list && size >= 4u && a->hs[i] < n && ok(I, list + a->hs[i] * size, 4) ? rd32(I, list + a->hs[i] * size) : CUT_SURFACE_PLAIN;
    return 1;
}

/* -- Blocks: shapes of our own, covered with a material of the level (docs/research/berri/plans/blocks-and-terrain.md) -------------------- */

/* "block:<shape>:<picture size in %>:<material>" in the line's place for the materials, its box is 0 0 0 and the size. */
int cut_block_read(const char *mat, char *shape, size_t cap, int *tile, const char **material)
{
    const char *p, *q;
    if (_strnicmp(mat, "block:", 6) || !(p = strchr(mat + 6, ':')) || !(q = strchr(p + 1, ':')) || !q[1] || (size_t)(p - mat - 6) >= cap)
        return 0;
    memcpy(shape, mat + 6, (size_t)(p - mat - 6));
    shape[p - mat - 6] = 0;
    *tile = atoi(p + 1);
    if (*tile < 10 || *tile > 1000)
        *tile = 100;
    *material = q + 1;
    if (!strcmp(shape, "ground")) {     /* (its heights stand first) */
        if (!(q = strchr(q + 1, ':')) || !q[1])
            return 0;
        *material = q + 1;
    }
    return 1;
}

int cut_ground_read(const char *mat, float h[(CUT_GROUND + 1) * (CUT_GROUND + 1)])
{
    const char *p;
    int i, k;
    if (_strnicmp(mat, "block:ground:", 13) || !(p = strchr(mat + 13, ':')) || strlen(++p) <= CUT_GROUND_TEXT || (p[CUT_GROUND_TEXT] != ':' && p[CUT_GROUND_TEXT] != '/'))
        return 0;
    for (i = 0; i < CUT_GROUND_TEXT / 2; i++) {
        int v = 0;
        for (k = 0; k < 2; k++, p++) {
            const char c = *p >= 'A' && *p <= 'V' ? (char)(*p + 32) : *p;
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'v')))
                return 0;
            v = v * 32 + (c <= '9' ? c - '0' : c - 'a' + 10);
        }
        h[i] = (float)v / 1023.0f;
    }
    return 1;
}

int cut_ground_mask(const char *mat, uint8_t mask[CUT_GROUND * CUT_GROUND / 8])
{
    const char *p = !_strnicmp(mat, "block:ground:", 13) ? strchr(mat + 13, ':') : NULL;
    int i;
    memset(mask, 0, CUT_GROUND * CUT_GROUND / 8);
    if (!p || strlen(++p) <= CUT_GROUND_TEXT + 1u + CUT_GROUND * CUT_GROUND / 4 || p[CUT_GROUND_TEXT] != '/')
        return 0;
    for (p += CUT_GROUND_TEXT + 1, i = 0; i < CUT_GROUND * CUT_GROUND / 4; i++) {
        const char c = p[i] >= 'A' && p[i] <= 'F' ? (char)(p[i] + 32) : p[i];
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0)
            return 0;
        mask[i / 2] |= (uint8_t)(v << (i % 2 * 4));
    }
    return 1;
}

void cut_ground_write(const float h[(CUT_GROUND + 1) * (CUT_GROUND + 1)], char out[CUT_GROUND_TEXT + 1])
{
    static const char d[] = "0123456789abcdefghijklmnopqrstuv";
    int i;
    for (i = 0; i < CUT_GROUND_TEXT / 2; i++) {
        const long v = lroundf(fmaxf(0.0f, fminf(1.0f, h[i])) * 1023.0f);
        out[2 * i] = d[v >> 5];
        out[2 * i + 1] = d[v & 31];
    }
    out[CUT_GROUND_TEXT] = 0;
}

typedef struct {
    CutPiece *a;
    CutGroup *g;
    uint32_t cap_v, cap_i;
    const uint8_t *like[16];    /* one corner of the material's own: what isn't known here stays as there */
    int      uvs[4], nrm, front;/* the arrays with picture places, with the normals; 1 = a corner order against the clock faces out */
    float    raw[4][2], turn_at[4][2];  /* a picture's two ways: its array's steps a world unit; a whole picture in units */
    int      once[4];           /* the picture of one thing, not made to repeat: its middle on the middle of the side */
    float    far_, rgb[3];      /* so far one face may go before those steps are too many for 16 bits; the corners' colour */
    int      dim, alpha;        /* dim: the brightness of a side goes into the corners' colour; their alpha, -1 = as the pattern's */
    float    unit;              /* a position's step in world units */
    int      light;             /* the array with the places on the baked light, -1 none */
    float    lus[2], ladd[2];   /* ... its scale and shift */
    float    patch[3];          /* (soft) a corner of the patch being made: its pictures are counted from there, so that its faces share corners */
    float    fit[2];            /* a ground: its picture this much larger or smaller each way, so that whole ones fit and neighbours match */
    int      bad, soft;         /* soft: a hill: its picture lies on it from above, the light follows each corner's own slope */
    Tris     hit;
} Maker;

#define LIGHT_STEPS 16          /* the little light picture: so many squares from 1.0 down to LIGHT_LOW, a corner anywhere between */
#define LIGHT_LOW   0.40f

static uint32_t pack_normal(const float *n)
{
    return ((uint32_t)(int32_t)lroundf(n[0] * 1023.0f) & 0x7FFu) | ((uint32_t)(int32_t)lroundf(n[1] * 1023.0f) & 0x7FFu) << 11
         | ((uint32_t)(int32_t)lroundf(n[2] * 511.0f) & 0x3FFu) << 22;
}

/* uv: its place in units along the face, from: where the face begins there (whole pictures before that are left off, each picture's own) */
static uint32_t mk_corner(Maker *m, const float *p, const float *n, const float *along, const float *uv, const float *from, float bright)
{
    CutGroup *g = m->g;
    uint32_t v0;
    int s, k;
    if (g->nv > 65000u) {               /* more than a piece can have: no need to go on (a map from somebody else may ask for millions) */
        m->bad = 2;
        return 0;
    }
    if (g->nv >= m->cap_v) {
        const uint32_t cap = m->cap_v ? m->cap_v * 2u : 256u;
        for (s = 0; s < 16; s++)
            if ((g->fmt[s] >> 4) & 15u) {
                uint8_t *q = (uint8_t *)realloc(g->attr[s], (size_t)cap * (g->fmt[s] >> 8) + 1u);
                if (!q) {
                    m->bad = 1;
                    return 0;
                }
                g->attr[s] = q;
            }
        m->cap_v = cap;
    }
    for (s = 0; s < 16; s++) {
        const uint32_t stride = g->fmt[s] >> 8;
        uint8_t *to = g->attr[s] + (size_t)g->nv * stride;
        int16_t w[3];
        uint32_t v;
        if (!((g->fmt[s] >> 4) & 15u))
            continue;
        if (m->like[s])
            memcpy(to, m->like[s], stride);
        else
            memset(to, 0, stride);
        if (s == g->pos) {
            for (k = 0; k < 3; k++)
                w[k] = (int16_t)lroundf(fmaxf(-32767.0f, fminf(32767.0f, p[k] / m->unit)));
            memcpy(to, w, 6);
        } else if (stride == 4u && (g->fmt[s] & 15u) == 6u) {
            v = pack_normal(s == m->nrm ? n : along);
            memcpy(to, &v, 4);
        } else if (s == m->light) {             /* its brightness, a place along the little light picture */
            w[0] = (int16_t)lroundf((((1.0f - bright) / (1.0f - LIGHT_LOW) * (float)(LIGHT_STEPS - 1) * 4.0f + 2.0f) / (float)(LIGHT_STEPS * 4) - m->ladd[0]) / m->lus[0]);
            w[1] = (int16_t)lroundf((0.5f - m->ladd[1]) / m->lus[1]);
            memcpy(to, w, 4);
        } else if (s == g->col) {
            for (k = 0; k < 3; k++)             /* without a baked light the corners' colour is the light */
                to[k] = (uint8_t)(m->rgb[k] * (m->dim ? bright : 1.0f));
            if (m->alpha >= 0)
                to[3] = (uint8_t)m->alpha;
        } else
            for (k = 0; k < 4; k++)
                if (m->uvs[k] == s) {
                    int c;
                    for (c = 0; c < 2; c++) {
                        const float whole = m->turn_at[k][c] > 0.0f ? floorf(from[c] / m->turn_at[k][c]) * m->turn_at[k][c] : 0.0f;
                        const float half = m->once[k] && (!c || fabsf(n[1]) > 0.98f) ? 0.5f * m->turn_at[k][c] : 0.0f;       /* (up a wall it stands on the foot) */
                        w[c] = (int16_t)lroundf(fmaxf(-32767.0f, fminf(32767.0f, (uv[c] - whole + half) * m->raw[k][c])));
                    }
                    memcpy(to, w, 4);
                }
    }
    for (v0 = g->nv; v0-- > 0 && g->nv - v0 < 200u;) {          /* one like it is there already: that one */
        int same = 1;
        for (s = 0; s < 16 && same; s++) {
            const uint32_t stride = g->fmt[s] >> 8;
            if ((g->fmt[s] >> 4) & 15u)
                same = !memcmp(g->attr[s] + (size_t)g->nv * stride, g->attr[s] + (size_t)v0 * stride, stride);
        }
        if (same)
            return v0;
    }
    return g->nv++;
}

/* A flat face of 3 or 4 corners, against the clock seen from outside. A large one in squares, so that the picture's places stay small numbers and the fog
 * falls on it evenly. */
static void mk_face_lit(Maker *m, const float (*q)[3], int nq, int solid, int drawn, const float *lit)
{
    static const float dim[4] = { 1.0f, 0.80f, 0.66f, 0.42f };
    float e1[3], e2[3], n[3], along[3], up[3], len, lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f }, p2[4][2];
    int k, c, shade, cu, cv, iu, iv;
    for (c = 0; c < 3; c++) {
        e1[c] = q[1][c] - q[0][c];
        e2[c] = q[nq - 1][c] - q[0][c];
    }
    n[0] = e1[1] * e2[2] - e1[2] * e2[1];
    n[1] = e1[2] * e2[0] - e1[0] * e2[2];
    n[2] = e1[0] * e2[1] - e1[1] * e2[0];
    len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(len > 0.0001f))
        return;
    for (c = 0; c < 3; c++)
        n[c] /= len;
    if (solid)
        for (k = 1; k + 1 < nq; k++) {
            float t[9];
            memcpy(t, q[0], 12);
            memcpy(t + 3, q[k], 12);
            memcpy(t + 6, q[k + 1], 12);
            m->bad |= !tris_add(&m->hit, 0, 0, 0, t);
        }
    if (!drawn)
        return;
    shade = n[1] > 0.5f ? 0 : n[1] < -0.5f ? 3 : fabsf(n[0]) > fabsf(n[2]) ? 1 : 2;
    if (m->soft || fabsf(n[1]) > 0.98f) {                  /* the picture's two ways on it: level along the wall, up it; on the ground x and z */
        along[0] = 1; along[1] = 0; along[2] = 0;
    } else {
        len = sqrtf(n[0] * n[0] + n[2] * n[2]);
        along[0] = n[2] / len; along[1] = 0; along[2] = -n[0] / len;
    }
    if (m->soft)
        n[0] = n[2] = 0.0f, n[1] = 1.0f;
    up[0] = n[1] * along[2] - n[2] * along[1];
    up[1] = n[2] * along[0] - n[0] * along[2];
    up[2] = n[0] * along[1] - n[1] * along[0];
    for (k = 0; k < nq; k++) {
        p2[k][0] = q[k][0] * along[0] + q[k][1] * along[1] + q[k][2] * along[2];
        p2[k][1] = -(q[k][0] * up[0] + q[k][1] * up[1] + q[k][2] * up[2]);
        for (c = 0; c < 2; c++) {
            lo[c] = fminf(lo[c], p2[k][c]);
            hi[c] = fmaxf(hi[c], p2[k][c]);
        }
    }
    {
        const float cell = fminf(800.0f, m->far_);
        const int most = cell < 800.0f ? 60 : 24;
        if (m->bad)
            return;
        if (nq == 3 && fmaxf(hi[0] - lo[0], hi[1] - lo[1]) > fmaxf(m->far_, 20.0f)) {      /* a fine picture: in four */
            float h[3][3], lh[3];
            for (k = 0; k < 3; k++) {
                for (c = 0; c < 3; c++)
                    h[k][c] = (q[k][c] + q[(k + 1) % 3][c]) * 0.5f;
                lh[k] = lit ? (lit[k] + lit[(k + 1) % 3]) * 0.5f : 0.0f;
            }
            for (k = 0; k < 4; k++) {
                float t[3][3], lt[3] = { 0, 0, 0 };
                for (c = 0; c < 3; c++) {
                    memcpy(t[c], k == 3 ? h[c] : c == 0 ? q[k] : c == 1 ? h[k] : h[(k + 2) % 3], 12);
                    if (lit)
                        lt[c] = k == 3 ? lh[c] : c == 0 ? lit[k] : c == 1 ? lh[k] : lh[(k + 2) % 3];
                }
                mk_face_lit(m, (const float (*)[3])t, 3, 0, 1, lit ? lt : NULL);
            }
            return;
        }
        cu = nq == 4 ? (int)ceilf((hi[0] - lo[0]) / cell) : 1;
        cv = nq == 4 ? (int)ceilf((hi[1] - lo[1]) / cell) : 1;
        cu = cu < 1 ? 1 : cu > most ? most : cu;
        cv = cv < 1 ? 1 : cv > most ? most : cv;
    }
    for (iv = 0; iv < cv && !m->bad; iv++)
        for (iu = 0; iu < cu && !m->bad; iu++) {
            uint32_t at[4];
            float base[2], w[4][3], uv[4][2];
            for (k = 0; k < nq; k++) {
                const float fu = (float)(iu + (k == 1 || k == 2)) / (float)cu, fv = (float)(iv + (k >= 2)) / (float)cv;
                for (c = 0; c < 3; c++)
                    w[k][c] = nq == 3 ? q[k][c] : (q[0][c] * (1 - fu) + q[1][c] * fu) * (1 - fv) + (q[3][c] * (1 - fu) + q[2][c] * fu) * fv;
                uv[k][0] = (w[k][0] * along[0] + w[k][1] * along[1] + w[k][2] * along[2]) * m->fit[0];
                uv[k][1] = -(w[k][0] * up[0] + w[k][1] * up[1] + w[k][2] * up[2]) * m->fit[1];
            }
            for (c = 0; c < 2; c++) {           /* where it begins: whole pictures before that are left off */
                base[c] = fminf(fminf(uv[0][c], uv[1][c]), nq == 4 ? fminf(uv[2][c], uv[3][c]) : uv[2][c]);
                if (m->soft)
                    base[c] = (c ? -(m->patch[0] * up[0] + m->patch[1] * up[1] + m->patch[2] * up[2]) : m->patch[0] * along[0] + m->patch[2] * along[2]) * m->fit[c];
            }
            for (k = 0; k < nq; k++)
                at[k] = mk_corner(m, w[k], n, along, uv[k], base, lit ? lit[k] : dim[shade]);
            for (k = 1; k + 1 < nq && !m->bad; k++) {
                CutGroup *g = m->g;
                if (g->nidx + 3u > m->cap_i) {
                    const uint32_t cap = m->cap_i ? m->cap_i * 2u : 1024u;
                    uint32_t *x = (uint32_t *)realloc(g->idx, (size_t)cap * 4u);
                    if (!x) {
                        m->bad = 1;
                        return;
                    }
                    g->idx = x;
                    m->cap_i = cap;
                }
                g->idx[g->nidx++] = at[0];
                g->idx[g->nidx++] = at[m->front ? k : k + 1];
                g->idx[g->nidx++] = at[m->front ? k + 1 : k];
            }
        }
}

static void mk_face(Maker *m, const float (*q)[3], int nq, int solid, int drawn)
{
    mk_face_lit(m, q, nq, solid, drawn, NULL);
}

/* A block of eight corners: bottom 0 to 3, top 4 to 7, each against the clock seen from above (x right, z towards you: 0 = -x +z, 1 = +x +z, 2 = +x -z, 3 = -x -z). */
static void mk_hexa(Maker *m, const float (*v)[3], int solid, int drawn)
{
    static const int f[6][4] = { { 4, 5, 6, 7 }, { 3, 2, 1, 0 }, { 0, 1, 5, 4 }, { 1, 2, 6, 5 }, { 2, 3, 7, 6 }, { 3, 0, 4, 7 } };
    int i, k;
    for (i = 0; i < 6; i++) {
        float q[4][3];
        int n = 0;
        for (k = 0; k < 4; k++) {               /* (a ramp's low edge: corners that fell together) */
            const float *c = v[f[i][k]], *l = n ? q[n - 1] : NULL;
            if (l && fabsf(l[0] - c[0]) + fabsf(l[1] - c[1]) + fabsf(l[2] - c[2]) < 0.01f)
                continue;
            memcpy(q[n++], c, 12);
        }
        if (n > 1 && fabsf(q[0][0] - q[n - 1][0]) + fabsf(q[0][1] - q[n - 1][1]) + fabsf(q[0][2] - q[n - 1][2]) < 0.01f)
            n--;
        if (n >= 3)
            mk_face(m, (const float (*)[3])q, n, solid, drawn);
    }
}

static void mk_box(Maker *m, float x0, float y0, float z0, float x1, float y1, float z1, int solid, int drawn)
{
    const float v[8][3] = { { x0, y0, z1 }, { x1, y0, z1 }, { x1, y0, z0 }, { x0, y0, z0 }, { x0, y1, z1 }, { x1, y1, z1 }, { x1, y1, z0 }, { x0, y1, z0 } };
    mk_hexa(m, v, solid, drawn);
}

/* Its shape, x and z about the middle, y from 0: a ramp and stairs rise towards +z. */
static int mk_shape(Maker *m, const CutLine *line, const char *shape, float sx, float sy, float sz)
{
    const float x = sx * 0.5f, z = sz * 0.5f;
    int i, n;
    if (!strcmp(shape, "box"))
        mk_box(m, -x, 0, -z, x, sy, z, 1, 1);
    else if (!strcmp(shape, "ramp") || !strncmp(shape, "stairs", 6)) {
        const float v[8][3] = { { -x, 0, z }, { x, 0, z }, { x, 0, -z }, { -x, 0, -z }, { -x, sy, z }, { x, sy, z }, { x, 0, -z }, { -x, 0, -z } };
        const int stairs = shape[0] == 's';
        mk_hexa(m, v, 1, !stairs);              /* (stairs are walked as a ramp: the user's pick) */
        n = atoi(shape + (stairs ? 6 : 0));
        if (n < 2)
            n = (int)lroundf(sy / 25.0f);
        n = n < 2 ? 2 : n > 60 ? 60 : n;
        for (i = 0; stairs && i < n; i++)
        {                                       /* (only what one sees: front, top, sides; the back and the underside once) */
            const float y0 = sy * (float)i / (float)n, y1 = sy * (float)(i + 1) / (float)n, z0 = -z + sz * (float)i / (float)n, z1 = -z + sz * (float)(i + 1) / (float)n;
            const float front[4][3] = { { x, y0, z0 }, { -x, y0, z0 }, { -x, y1, z0 }, { x, y1, z0 } }, top[4][3] = { { -x, y1, z1 }, { x, y1, z1 }, { x, y1, z0 }, { -x, y1, z0 } };
            const float one[4][3] = { { x, 0, z1 }, { x, 0, z0 }, { x, y1, z0 }, { x, y1, z1 } }, two[4][3] = { { -x, 0, z0 }, { -x, 0, z1 }, { -x, y1, z1 }, { -x, y1, z0 } };
            mk_face(m, front, 4, 0, 1);
            mk_face(m, top, 4, 0, 1);
            mk_face(m, one, 4, 0, 1);
            mk_face(m, two, 4, 0, 1);
        }
        if (stairs) {
            const float back[4][3] = { { -x, 0, z }, { x, 0, z }, { x, sy, z }, { -x, sy, z } }, low[4][3] = { { -x, 0, -z }, { x, 0, -z }, { x, 0, z }, { -x, 0, z } };
            mk_face(m, back, 4, 0, 1);
            mk_face(m, low, 4, 0, 1);
        }
    } else if (!strncmp(shape, "cylinder", 8)) {
        n = atoi(shape + 8);
        n = n < 3 ? 16 : n > 48 ? 48 : n;
        for (i = 0; i < n; i++) {
            const float a = 6.2831853f * (float)i / (float)n, b = 6.2831853f * (float)(i + 1) / (float)n;
            const float p[2] = { sinf(a) * x, cosf(a) * z }, q[2] = { sinf(b) * x, cosf(b) * z };
            const float side[4][3] = { { p[0], 0, p[1] }, { q[0], 0, q[1] }, { q[0], sy, q[1] }, { p[0], sy, p[1] } };
            const float top[3][3] = { { 0, sy, 0 }, { p[0], sy, p[1] }, { q[0], sy, q[1] } }, low[3][3] = { { 0, 0, 0 }, { q[0], 0, q[1] }, { p[0], 0, p[1] } };
            mk_face(m, side, 4, 1, 1);
            mk_face(m, top, 3, 1, 1);
            mk_face(m, low, 3, 1, 1);
        }
    } else if (!strcmp(shape, "roof")) {        /* its ridge along z */
        const float v[8][3] = { { -x, 0, z }, { x, 0, z }, { x, 0, -z }, { -x, 0, -z }, { 0, sy, z }, { 0, sy, z }, { 0, sy, -z }, { 0, sy, -z } };
        mk_hexa(m, v, 1, 1);
    } else if (!strcmp(shape, "arch")) {        /* a wall with a round gate, to walk through along z */
        const float in = x * 0.62f, foot = sy * 0.86f > in ? sy * 0.86f - in : sy * 0.3f, rise = sy * 0.86f - foot;
        mk_box(m, -x, 0, -z, -in, sy, z, 1, 1);
        mk_box(m, in, 0, -z, x, sy, z, 1, 1);
        for (i = 0; i < 8; i++) {
            const float a = 3.14159265f * (float)i / 8.0f, b = 3.14159265f * (float)(i + 1) / 8.0f;
            const float xa = -cosf(a) * in, ya = foot + sinf(a) * rise, xb = -cosf(b) * in, yb = foot + sinf(b) * rise;
            const float v[8][3] = { { xa, ya, z }, { xb, yb, z }, { xb, yb, -z }, { xa, ya, -z }, { xa, sy, z }, { xb, sy, z }, { xb, sy, -z }, { xa, sy, -z } };
            mk_hexa(m, v, 1, 1);
        }
    } else if (!strcmp(shape, "ground")) {      /* drawn by hand: a height at every corner of its squares, sides down to its foot where it ends higher */
        enum { N = CUT_GROUND, W = CUT_GROUND + 1 };
        static const int at[4][2] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } };    /* a square's corners against the clock from above: x, z */
        const float dx = 2.0f * x / N, dz = 2.0f * z / N;
        float h[W * W];
        uint8_t mask[N * N / 8];
        int j, k, c;
        const int paint = cut_ground_mask(line->mat, mask);
        if (!cut_ground_read(line->mat, h))
            return 0;
        m->soft = 1;
        for (k = 0; k < 2; k++) {
            const float n = m->turn_at[0][k] > 0.0f ? (k ? sz : sx) / m->turn_at[0][k] : 1.0f;       /* pictures across */
            m->fit[k] = n > 0.5f ? roundf(n) / n : 1.0f;
        }
        for (j = 0; j < N; j++)
            for (i = 0; i < N; i++) {
                float q[4][3], l[4];
                int flat;
                if (paint && !(mask[(j * N + i) >> 3] >> ((j * N + i) & 7) & 1))
                    continue;
                for (k = 0; k < 4; k++) {
                    const int cx = i + at[k][0], cz = j + at[k][1], l0 = cx ? cx - 1 : cx, l1 = cx < N ? cx + 1 : cx, b0 = cz ? cz - 1 : cz, b1 = cz < N ? cz + 1 : cz;
                    const float nx = -(h[cz * W + l1] - h[cz * W + l0]) * sy / ((float)(l1 - l0) * dx), nz = -(h[b1 * W + cx] - h[b0 * W + cx]) * sy / ((float)(b1 - b0) * dz);
                    q[k][0] = -x + (float)cx * dx;
                    q[k][1] = h[cz * W + cx] * sy + (paint ? 1.5f : 0.0f);
                    q[k][2] = -z + (float)cz * dz;
                    l[k] = fmaxf(LIGHT_LOW, fminf(1.0f, 0.30f + 0.70f * (nx * 0.25f + 0.92f + nz * 0.30f) / sqrtf(nx * nx + 1.0f + nz * nz)));
                }
                m->patch[0] = -x + (float)(i / 5 * 5) * dx;
                m->patch[2] = -z + (float)(j / 5 * 5) * dz;
                flat = fabsf(q[0][1] - q[2][1]) <= fabsf(q[1][1] - q[3][1]);     /* the shorter fold: no sawtooth on a ridge */
                for (c = 0; c < 2; c++) {
                    static const int way[2][2][3] = { { { 0, 1, 3 }, { 1, 2, 3 } }, { { 0, 1, 2 }, { 0, 2, 3 } } };
                    const int *w = way[flat][c];
                    const float t[3][3] = { { q[w[0]][0], q[w[0]][1], q[w[0]][2] }, { q[w[1]][0], q[w[1]][1], q[w[1]][2] }, { q[w[2]][0], q[w[2]][1], q[w[2]][2] } };
                    const float lt[3] = { l[w[0]], l[w[1]], l[w[2]] };
                    mk_face_lit(m, t, 3, !paint, 1, lt);
                }
            }
        m->soft = 0;
        m->fit[0] = m->fit[1] = 1.0f;
        for (k = 0; k < 4 && !paint; k++)
            for (i = 0; i < N; i++) {           /* the sides: front (+z), right (+x), back, left, each from its left end */
                const int a[2] = { k == 0 ? i : k == 1 ? N : k == 2 ? N - i : 0, k == 0 ? N : k == 1 ? N - i : k == 2 ? 0 : i };
                const int b[2] = { k == 0 ? i + 1 : k == 1 ? N : k == 2 ? N - i - 1 : 0, k == 0 ? N : k == 1 ? N - i - 1 : k == 2 ? 0 : i + 1 };
                const float ya = h[a[1] * W + a[0]] * sy, yb = h[b[1] * W + b[0]] * sy;
                const float q[4][3] = { { -x + (float)a[0] * dx, 0, -z + (float)a[1] * dz }, { -x + (float)b[0] * dx, 0, -z + (float)b[1] * dz },
                                        { -x + (float)b[0] * dx, yb, -z + (float)b[1] * dz }, { -x + (float)a[0] * dx, ya, -z + (float)a[1] * dz } };
                const float t[3][3] = { { q[0][0], q[0][1], q[0][2] }, { q[1][0], q[1][1], q[1][2] }, { q[2][0], q[2][1], q[2][2] } };
                const float u[3][3] = { { q[0][0], q[0][1], q[0][2] }, { q[2][0], q[2][1], q[2][2] }, { q[3][0], q[3][1], q[3][2] } };
                if (yb > 1.0f)
                    mk_face(m, t, 3, 1, 1);
                if (ya > 1.0f)
                    mk_face(m, u, 3, 1, 1);
            }
    } else if (!strcmp(shape, "hill")) {        /* round and soft: 0 at the rim, all of its height in the middle */
        enum { N = 14 };
        int j, k;
        m->soft = 1;
        for (i = 0; i < N; i++)
            for (j = 0; j < N; j++) {
                float q[4][3], l[4];
                for (k = 0; k < 4; k++) {
                    const float u = 2.0f * (float)(i + (k == 1 || k == 2)) / N - 1.0f, v = 1.0f - 2.0f * (float)(j + (k >= 2)) / N, d = sqrtf(u * u + v * v);
                    const float h = d < 1.0f ? 0.5f + 0.5f * cosf(3.14159265f * d) : 0.0f, dh = d < 1.0f && d > 0.001f ? -1.5707963f * sinf(3.14159265f * d) / d : 0.0f;
                    float n[3] = { -dh * u * sy / x, 1.0f, -dh * v * sy / z };
                    const float len = sqrtf(n[0] * n[0] + 1.0f + n[2] * n[2]);
                    q[k][0] = u * x;
                    q[k][1] = h * sy;
                    q[k][2] = v * z;
                    l[k] = fmaxf(LIGHT_LOW, fminf(1.0f, 0.30f + 0.70f * (n[0] * 0.25f + 0.92f + n[2] * 0.30f) / len));
                }
                if (q[0][1] + q[1][1] + q[2][1] + q[3][1] < 0.01f * sy)
                    continue;                   /* (outside the rim) */
                {
                    m->patch[0] = (2.0f * (float)(i / 5 * 5) / N - 1.0f) * x;
                    m->patch[2] = (1.0f - 2.0f * (float)(j / 5 * 5) / N) * z;
                }
                {
                    const float a[3][3] = { { q[0][0], q[0][1], q[0][2] }, { q[1][0], q[1][1], q[1][2] }, { q[2][0], q[2][1], q[2][2] } }, la[3] = { l[0], l[1], l[2] };
                    const float b[3][3] = { { q[0][0], q[0][1], q[0][2] }, { q[2][0], q[2][1], q[2][2] }, { q[3][0], q[3][1], q[3][2] } }, lb[3] = { l[0], l[2], l[3] };
                    mk_face_lit(m, a, 3, 1, 1, la);
                    mk_face_lit(m, b, 3, 1, 1, lb);
                }
            }
    } else
        return 0;
    return 1;
}

/* The last value the material's commands give a register of the chip. */
static uint32_t reg_of(const CutGroup *g, uint32_t reg, uint32_t none)
{
    uint32_t i, n;
    for (i = 0; i < g->nw; i += 1u + n) {
        const uint32_t m = g->w[i] & 0x1FFCu;
        n = g->w[i] >> 18 & 0x7FFu;
        if (m <= reg && reg < m + 4u * n && !(g->w[i] >> 30) && i + 1u + (reg - m) / 4u < g->nw)
            none = g->w[i + 1u + (reg - m) / 4u];
    }
    return none;
}

/* A picture that ends at its edge (it is seen once on its thing: a barrel's staves, a plank) was one smeared row of its last pixels on a block: here every
 * picture repeats; one that repeats mirrored stays so. 1 = it did end there. */
static int repeat_it(CutGroup *g, int stage)
{
    int once = 0;
    const uint32_t reg = 0x1B08u + 0x40u * (uint32_t)stage;
    uint32_t i, n;
    for (i = 0; i < g->nw; i += 1u + n) {
        const uint32_t m = g->w[i] & 0x1FFCu;
        n = g->w[i] >> 18 & 0x7FFu;
        if (m <= reg && reg < m + 4u * n && !(g->w[i] >> 30) && i + 1u + (reg - m) / 4u < g->nw) {
            uint32_t *w = &g->w[i + 1u + (reg - m) / 4u];
            once = (*w & 15u) > 2u || (*w >> 8 & 15u) > 2u;
            if ((*w & 15u) > 2u) *w = (*w & ~15u) | 1u;
            if ((*w >> 8 & 15u) > 2u) *w = (*w & ~0xF00u) | 0x100u;
        }
    }
    return once;
}

int cut_glow(const CutGroup *g) { return (int)(reg_of(g, 0x368u, 0) & 0xFFu); }

/* What the combiners do with the pictures and the corners. */
typedef struct {
    int twice;                  /* bit s: stage s's picture is multiplied in at double strength, as baked light is */
    int opacity;                /* the corners' alpha says how much is seen of it (and doesn't mix two pictures) */
} Mixer;

static void mixer_of(const CutGroup *g, Mixer *x)
{
    const int n = (int)(reg_of(g, 0x1E60u, 1) & 15u);
    int i, k, from = 0, mixes = 0, alone = 0;   /* from: r0's alpha comes from the corners'; alone: r0 is this stage's picture and nothing else (a bit) */
    x->twice = 0;
    for (i = 0; i < n && i < 8; i++) {
        const uint32_t in = reg_of(g, 0xAC0u + 4u * (uint32_t)i, 0), out = reg_of(g, 0x1E40u + 4u * (uint32_t)i, 0);
        const uint32_t ain = reg_of(g, 0x260u + 4u * (uint32_t)i, 0), aout = reg_of(g, 0xAA0u + 4u * (uint32_t)i, 0);
        int own = 0;
        for (k = 2; k < 4 && (out >> 15 & 7u) == 2u; k++) {     /* (one times the other, times 2: either of them can be the light) */
            const uint32_t b = in >> 8 * k & 15u;
            x->twice |= b >= 8u && b < 12u ? 1 << (b - 8u) : b == 12u ? alone : 0;
        }
        if ((out & 15u) == 12u || (out >> 4 & 15u) == 12u || (out >> 8 & 15u) == 12u)
            alone = (in & 0xFFFFFFu) == 0x200000u && (in >> 24 & 15u) >= 8u && (in >> 24 & 15u) < 12u ? 1 << ((in >> 24 & 15u) - 8u) : 0;
        for (k = 0; k < 4; k++) {
            const uint32_t b = in >> 8 * k & 0x1Fu, q = ain >> 8 * k & 0x1Fu;
            mixes |= b == 0x14u || (b == 0x1Cu && from);
            own |= q == 0x14u || (q == 0x1Cu && from);
        }
        if ((aout & 15u) == 12u || (aout >> 4 & 15u) == 12u || (aout >> 8 & 15u) == 12u)
            from = own;
    }
    x->opacity = from && !mixes;
}

/* Is row `row` the material's uppermost layer ("colour0")? */
static int row_is_top(const Img *I, uint32_t mat, uint32_t row)
{
    const uint32_t cfg = rd32(I, mat + 0x30), list = rd32(I, cfg + 0x28), n = rd32(I, cfg + 0x2C);
    uint32_t i;
    for (i = 0; i < n && i < 200u; i++)
        if (rd32(I, list + 16u * i + 12u) == 3u && rd32(I, list + 16u * i + 8u) == row && !strcmp(rds(I, rd32(I, list + 16u * i)), "colour0"))
            return 1;
    return 0;
}

static int float_cmp(const void *a, const void *b)
{
    const float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* How large the picture is on the material's triangles: pictures a world unit, the middle one of them all (by their size). 0 = not known. */
static float picture_scale(const Img *I, const Work *wk, const CutGroup *g, const Tris *t, const Place *pl)
{
    float (*z)[2] = (float (*)[2])malloc((size_t)(t->n + 1) * sizeof *z), all = 0.0f, sum = 0.0f, r = 0.0f;
    int i, c, k, n = 0;
    for (i = 0; z && i < t->n; i++) {
        const float *q = t->q[i];
        float d[2][3], uv[3][2], x, y, w, area, on;
        for (c = 0; c < 3; c++) {
            const uint32_t from = array_at(wk, g, pl->arr, t->t[i][c]);
            d[0][c] = q[3 + c] - q[c];
            d[1][c] = q[6 + c] - q[c];
            for (k = 0; k < 2; k++)
                uv[c][k] = (float)(int16_t)rd16(I, from + 2u * (uint32_t)k) * pl->by[k];
        }
        x = d[0][1] * d[1][2] - d[0][2] * d[1][1];
        y = d[0][2] * d[1][0] - d[0][0] * d[1][2];
        w = d[0][0] * d[1][1] - d[0][1] * d[1][0];
        area = sqrtf(x * x + y * y + w * w);
        on = fabsf((uv[1][0] - uv[0][0]) * (uv[2][1] - uv[0][1]) - (uv[1][1] - uv[0][1]) * (uv[2][0] - uv[0][0]));
        if (area > 0.01f && on > 0.0f) {
            z[n][0] = sqrtf(on / area);
            z[n++][1] = area;
            all += area;
        }
    }
    if (n)
        qsort(z, (size_t)n, sizeof *z, float_cmp);
    for (i = 0; i < n && sum * 2.0f <= all; i++) {
        r = z[i][0];
        sum += z[i][1];
    }
    free(z);
    return r;
}

/* The block of a line, as cut_piece's groups and solid part. */
static int block_make(CutLevel *L, const CutLine *line, const char *shape, int tile, const char *material, CutPiece *a, char *why, size_t cap)
{
    const Img *I = &L->I;
    const float sx = line->box[3] - line->box[0], sy = line->box[4] - line->box[1], sz = line->box[5] - line->box[2];
    Work wk;
    Maker m;
    Tris t;
    CutPicture *pic;
    const Ref *use = NULL;
    Place pl[4];
    Mixer mix;
    float best = 0.0f, facing = 0.0f, up = 0.0f;
    uint32_t like;
    int k, i, c, at = -1, rc = 0, solid, twice = 1, seen = 0;
    memset(&m, 0, sizeof m);
    memset(&t, 0, sizeof t);
    memset(&wk, 0, sizeof wk);
    if (!(sx >= 1.0f && sy >= 1.0f && sz >= 1.0f && sx <= 20000.0f && sy <= 20000.0f && sz <= 20000.0f)) {
        snprintf(why, cap, "a block is 1 to 20000 long on each side");
        return 0;
    }
    if (!(a->g = (CutGroup *)calloc(1, sizeof *a->g)))
        return 0;
    snprintf(why, cap, "%s has no material %s", L->level, material);
    for (solid = 1; solid >= 0 && !use; solid--)
    for (k = 0; k < L->nref && !use; k++) {     /* the material's first piece of world that can be read; a solid one, when it has both */
        const Ref *r = &L->ref[k];
        if (_stricmp(r->name, material) || !(rd16(I, r->mat + 6) & 2u) != solid)
            continue;
        a->ng = 1;
        if (group_open(I, r, a, &a->g[0], &wk, why, cap) && read_tris(L, r, &wk, &a->g[0], &t) && t.n)
            use = r;
        else {
            free(wk.map);
            memset(&wk, 0, sizeof wk);
            group_free(&a->g[0]);
            memset(&a->g[0], 0, sizeof a->g[0]);
            tris_free(&t);
        }
    }
    if (!use) {
        a->ng = 0;
        goto out;
    }
    m.a = a;
    m.g = &a->g[0];
    m.unit = m.g->ps * a->scale;
    m.light = m.nrm = m.alpha = -1;
    vp_places(m.g, pl);
    mixer_of(m.g, &mix);
    for (i = 0; i < m.g->ntex; i++)
        seen += m.g->tex[i].tex >= 0;
    /* Its baked light, where no name tells: the uppermost layer, multiplied in at double strength (213 materials: their blocks were nearly black). */
    for (i = 0; i < m.g->ntex && m.g->light < 0 && seen > 1; i++)
        if (m.g->tex[i].tex >= 0 && (mix.twice >> tex_stage(m.g, i) & 1) && row_is_top(I, use->mat, (uint32_t)tex_stage(m.g, i)))
            m.g->light = m.g->tex[i].tex;
    for (i = 0, m.g->colour = -1; i < m.g->ntex; i++)
        if (m.g->colour < 0 && m.g->tex[i].tex >= 0 && m.g->tex[i].tex != m.g->light)
            m.g->colour = m.g->tex[i].tex;
    m.fit[0] = m.fit[1] = 1.0f;
    if (fmaxf(sy, fmaxf(sx, sz) * 0.5f) / m.unit > 32767.0f) {
        snprintf(why, cap, "%s: its corners are numbers too fine for a block of this size", material);
        goto out;
    }
    for (i = 0; i < 16; i++)
        for (k = 0; k < 16; k++)
            if (((m.g->fmt[i] >> 4) & 15u) && wk.ch[k].gpu == wk.arr[i] && wk.ch[k].size && !strcmp(wk.ch[k].name, "v:normal"))
                m.nrm = i;
    for (i = 0; i < t.n; i++) {                 /* its largest triangle is the pattern; how triangles face, from all of them */
        const float *q = t.q[i];
        float n[3], len;
        for (c = 0; c < 3; c++) {
            const int d = (c + 1) % 3, e = (c + 2) % 3;
            n[c] = (q[3 + d] - q[d]) * (q[6 + e] - q[e]) - (q[3 + e] - q[e]) * (q[6 + d] - q[d]);
        }
        len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        up += n[1];
        if (m.nrm >= 0 && (m.g->fmt[m.nrm] >> 8) == 4u) {
            const uint32_t w = rd32(I, array_at(&wk, m.g, m.nrm, t.t[i][0]));
            facing += n[0] * (float)((int32_t)(w << 21) >> 21) / 1023.0f + n[1] * (float)((int32_t)(w << 10) >> 21) / 1023.0f + n[2] * (float)((int32_t)w >> 22) / 511.0f;
        }
        if (len > best) {
            best = len;
            at = i;
        }
    }
    if (at < 0)
        goto out;
    m.front = facing != 0.0f ? facing > 0.0f : up >= 0.0f;
    like = t.t[at][0];
    for (i = 0, k = -1; m.g->col >= 0 && i < t.n * 3; i++) {    /* the corners' colours often are a shadow: the brightest one is the material itself */
        const uint32_t v = t.t[i / 3][i % 3], from = array_at(&wk, m.g, m.g->col, v);
        const int sum = from ? I->b[from] + I->b[from + 1u] + I->b[from + 2u] : 0;
        if (sum > k) {
            k = sum;
            like = v;
        }
    }
    for (i = 0; i < 16; i++) {
        const uint32_t from = ((m.g->fmt[i] >> 4) & 15u) ? array_at(&wk, m.g, i, like) : 0;
        m.like[i] = from ? I->b + from : NULL;
    }
    if (mix.opacity)                            /* how much is seen of it: as much as anywhere of it (a soft edge's outer corners are clear) */
        for (i = 0; m.g->col >= 0 && i < t.n * 3; i++) {
            const uint32_t from = array_at(&wk, m.g, m.g->col, t.t[i / 3][i % 3]);
            if (from && I->b[from + 3u] > m.alpha)
                m.alpha = I->b[from + 3u];
        }
    for (i = 0; i < m.g->ntex; i++)             /* the light's places: an array of its own, or there is none to put the block's into */
        if (m.g->light >= 0 && m.g->tex[i].tex == m.g->light) {
            const Place *p = &pl[tex_stage(m.g, i)];
            m.light = p->arr >= 0 && p->by[0] != 0.0f && p->by[1] != 0.0f ? p->arr : -1;
            memcpy(m.lus, p->by, sizeof m.lus);
            memcpy(m.ladd, p->add, sizeof m.ladd);
            twice = mix.twice >> tex_stage(m.g, i) & 1;
        }
    for (i = 0; i < m.g->ntex; i++)
        if (m.g->tex[i].tex >= 0 && m.g->tex[i].tex != m.g->light && m.g->tex[i].uv == m.light)
            m.light = -1;
    m.dim = m.g->light < 0 || m.light < 0;
    /* The corners' colour: white where it stands for the baked light; a tint (as bright as can be) beside one; the material's own where it has no picture. */
    for (c = 0; c < 3; c++)
        m.rgb[c] = 255.0f;
    if (m.g->col >= 0 && m.like[m.g->col] && (m.g->light >= 0 || !seen)) {
        const uint8_t *q = m.like[m.g->col];
        const float top = fmaxf(q[0], fmaxf(q[1], q[2]));
        for (c = 0; c < 3; c++)
            m.rgb[c] = !(top > 0.0f) ? 255.0f : seen ? (float)q[c] * 255.0f / top : (float)q[c];     /* (black corners: a thing without light, not a black one) */
    }
    m.far_ = 1e9f;
    for (i = 0; i < 4; i++)
        m.uvs[i] = -1;
    for (k = 0, i = 0; i < m.g->ntex; i++) {
        const int s = m.g->tex[i].uv;
        const Place *p = &pl[tex_stage(m.g, i)];
        const CutPicture *q = m.g->tex[i].tex >= 0 ? &a->t[m.g->tex[i].tex] : NULL;
        int16_t w[3][2];
        int once;
        float on, usual;
        if (s < 0 || !q || s != p->arr || m.g->tex[i].tex == m.g->light || p->by[0] == 0.0f || p->by[1] == 0.0f)
            continue;
        once = repeat_it(m.g, tex_stage(m.g, i));
        for (c = 0; c < k; c++)
            if (m.uvs[c] == s)
                break;
        if (c < k) {                            /* several pictures by the same places: the one that repeats least counts */
            int e;
            for (e = 0; e < 2; e++)
                m.turn_at[c][e] = fmaxf(m.turn_at[c][e], 1.0f / fabsf(p->by[e]) / m.raw[c][e]);
            continue;
        }
        if (k == 4)
            continue;
        for (c = 0; c < 3; c++) {
            const uint32_t from = array_at(&wk, m.g, s, t.t[at][c]);
            w[c][0] = (int16_t)rd16(I, from);
            w[c][1] = (int16_t)rd16(I, from + 2u);
        }
        on = fabsf((float)(w[1][0] - w[0][0]) * (float)(w[2][1] - w[0][1]) - (float)(w[1][1] - w[0][1]) * (float)(w[2][0] - w[0][0])) * fabsf(p->by[0] * p->by[1]);
        on = sqrtf(on / best);                  /* pictures a unit on that largest triangle, unless it is one of a kind */
        usual = picture_scale(I, &wk, m.g, &t, p);
        if (usual > 0.0f && !(on > usual * 0.25f && on < usual * 4.0f))
            on = usual;
        if (!(on > 0.0f))
            on = 1.0f / 256.0f;
        {                                       /* a picture over a whole valley (up to 100000 units): a block would show a few of its dots */
            const float side = (float)(q->w > q->h ? q->w : q->h), across = sqrtf(side / (float)(q->w > q->h ? q->h : q->w)) / on;
            if (across > 5000.0f)
                on *= across / fmaxf(1024.0f, 2.0f * side);
        }
        on = fminf(on, 0.2f) * 100.0f / (float)tile;
        m.uvs[k] = s;
        m.once[k] = once;
        for (c = 0; c < 2; c++) {               /* a picture twice as wide as high covers twice as much along as up */
            m.raw[k][c] = on * sqrtf(c ? (float)q->w / (float)q->h : (float)q->h / (float)q->w) / fabsf(p->by[c]);
            m.turn_at[k][c] = 1.0f / fabsf(p->by[c]) / m.raw[k][c];
            m.far_ = fminf(m.far_, 32000.0f / m.raw[k][c] - 1.5f * m.turn_at[k][c]);
        }
        k++;
    }
    m.far_ = fmaxf(m.far_, 20.0f);
    if (m.g->light >= 0) {
        /* A little baked light of its own, from bright to dark: a corner takes its place on it by how it faces (top, sides, underside), as bright as the ground there; the line's
         * tint makes it the light of the place it is put (cut_tint, from CutPiece.light). Without places of its own it is one brightness all over. */
        uint32_t *f = NULL;
        float l[3] = { 0.5f, 0.5f, 0.5f }, v1 = twice ? 1.0f : 2.0f;        /* (0.5 is as it is, at double strength) */
        for (i = 0; i < m.g->ntex; i++)
            if (m.g->tex[i].tex == m.g->light && m.g->tex[i].at + 1u < m.g->nw)
                f = &m.g->w[m.g->tex[i].at + 1u];
        if (!f) {
            snprintf(why, cap, "%s: its baked light is in a form this doesn't know", material);
            goto out;
        }
        if (!(pic = (CutPicture *)realloc(a->t, (size_t)(a->nt + 1) * sizeof *pic)))
            goto out;
        a->t = pic;
        pic += a->nt;
        memset(pic, 0, sizeof *pic);
        if (!(pic->b = (uint8_t *)calloc(LIGHT_STEPS, 8)))
            goto out;
        for (i = 0; i < LIGHT_STEPS; i++) {
            const float d = v1 * (m.light < 0 ? 1.0f : 1.0f - (1.0f - LIGHT_LOW) * (float)i / (float)(LIGHT_STEPS - 1));
            const uint16_t v = (uint16_t)((uint32_t)lroundf(l[0] * d * 31.0f) << 11 | (uint32_t)lroundf(l[1] * d * 63.0f) << 5 | (uint32_t)lroundf(l[2] * d * 31.0f));
            memcpy(pic->b + 8 * i, &v, 2);
            memcpy(pic->b + 8 * i + 2, &v, 2);
        }
        pic->size = 8u * LIGHT_STEPS;
        pic->key = 0xFFFE0000u + (uint32_t)a->nt;
        pic->w = 4 * LIGHT_STEPS;
        pic->h = 4;
        pic->mips = 1;
        pic->format = 0x0C;
        *f = (*f & 0x000000FFu) | 0x0Cu << 8 | 1u << 16 | 6u << 20 | 2u << 24;
        for (i = 0; i < m.g->ntex; i++)
            if (m.g->tex[i].tex == m.g->light)
                m.g->tex[i].tex = a->nt;
        m.g->light = a->nt++;
        memcpy(a->light, l, sizeof l);
    }
    if (m.g->light < 0)                         /* (its light in the corners' colours: tinted by who draws it) */
        a->light[0] = a->light[1] = a->light[2] = 0.5f;
    if (!mk_shape(&m, line, shape, sx, sy, sz)) {
        snprintf(why, cap, "no shape is called %s", shape);
        goto out;
    }
    if (m.bad || !m.g->nidx || m.g->nv > 65000u) {
        snprintf(why, cap, m.bad == 1 ? "out of memory" : "too large");
        goto out;
    }
    {
        uint16_t *surf = (uint16_t *)calloc((size_t)m.hit.n + 1u, 2);
        rc = surf && hits_store(a, &m.hit, surf) && (a->hk = (uint32_t *)malloc((size_t)(a->nht + 1) * 4u)) != NULL;
        free(surf);
        for (i = 0; rc && i < a->nht; i++)
            a->hk[i] = CUT_SURFACE_PLAIN;
    }
out:
    free(wk.map);
    tris_free(&t);
    tris_free(&m.hit);
    return rc;
}

/* Pictures nothing uses any more go; the piece's bounds and its foot. */
static void piece_close(CutPiece *a)
{
    int k, g, c;
    uint32_t i;
    for (k = 0; k < a->nt; k++) {
        int used = 0;
        for (g = 0; g < a->ng; g++)
            for (c = 0; c < a->g[g].ntex; c++)
                used |= a->g[g].tex[c].tex == k;
        if (used)
            continue;
        free(a->t[k].b);
        memmove(&a->t[k], &a->t[k + 1], (size_t)(a->nt - k - 1) * sizeof a->t[0]);
        a->nt--;
        for (g = 0; g < a->ng; g++) {
            CutGroup *q = &a->g[g];
            for (c = 0; c < q->ntex; c++)
                q->tex[c].tex -= q->tex[c].tex > k;
            q->light -= q->light > k;
            q->colour -= q->colour > k;
        }
        k--;
    }
    for (c = 0; c < 3; c++) {
        a->lo[c] = 1e9f;
        a->hi[c] = -1e9f;
    }
    for (g = 0; g < a->ng; g++)
        for (i = 0; i < a->g[g].nv; i++) {
            float q[3];
            cut_corner(a, &a->g[g], i, q, NULL, NULL);
            for (c = 0; c < 3; c++) {
                if (q[c] < a->lo[c]) a->lo[c] = q[c];
                if (q[c] > a->hi[c]) a->hi[c] = q[c];
            }
        }
    a->base[0] = (a->lo[0] + a->hi[0]) * 0.5f;
    a->base[1] = a->lo[1];
    a->base[2] = (a->lo[2] + a->hi[2]) * 0.5f;
}

/* Another solid part than its own: a plain shape round what is drawn, or nothing. */
static int solid_as(CutPiece *a, int how)
{
    const float x = (a->lo[0] + a->hi[0]) * 0.5f, z = (a->lo[2] + a->hi[2]) * 0.5f;          /* (at least 2 thick: a flat thing's sides would have no area) */
    const float rx = fmaxf(1.0f, (a->hi[0] - a->lo[0]) * 0.5f), rz = fmaxf(1.0f, (a->hi[2] - a->lo[2]) * 0.5f), top = fmaxf(a->hi[1], a->lo[1] + 2.0f);
    const int n = how == CUT_SOLID_BOX ? 4 : 8;
    float ring[8][2];
    uint16_t none[64] = { 0 };          /* (at most 8 sides of 2 and two lids of 6) */
    Tris l;
    int i, k, good = 1;
    memset(&l, 0, sizeof l);
    for (i = 0; i < n; i++) {           /* its flat sides touch the drawn thing's bounds */
        const float w = 3.14159265f * 2.0f * ((float)i + 0.5f) / (float)n, out = 1.0f / cosf(3.14159265f / (float)n);
        ring[i][0] = x + rx * out * cosf(w);
        ring[i][1] = z + rz * out * sinf(w);
    }
    for (i = 0; i < n && how != CUT_SOLID_NONE; i++) {
        const float *p = ring[i], *q = ring[(i + 1) % n], *o = ring[0], lo = a->lo[1], hi = top;
        const float side[2][9] = { { p[0], lo, p[1], p[0], hi, p[1], q[0], hi, q[1] }, { p[0], lo, p[1], q[0], hi, q[1], q[0], lo, q[1] } };
        const float lid[2][9] = { { o[0], hi, o[1], q[0], hi, q[1], p[0], hi, p[1] }, { o[0], lo, o[1], p[0], lo, p[1], q[0], lo, q[1] } };
        for (k = 0; k < 2; k++) {
            good &= tris_add(&l, 0, 0, 0, side[k]);
            if (i && i < n - 1)
                good &= tris_add(&l, 0, 0, 0, lid[k]);
        }
    }
    free(a->hv); free(a->ht); free(a->hs); free(a->hk); free(a->part);
    a->hv = NULL; a->ht = NULL; a->hs = NULL; a->hk = NULL; a->part = NULL;
    a->nhv = a->nht = a->nparts = 0;
    good = good && hits_store(a, &l, none) && (a->hk = (uint32_t *)malloc((size_t)(a->nht + 1) * 4u)) != NULL;
    for (i = 0; good && i < a->nht; i++)
        a->hk[i] = CUT_SURFACE_PLAIN;
    tris_free(&l);
    return good;
}

static int cut_piece_own(CutLevel *L, const CutLine *line, CutPiece *a, char *why, size_t cap);
int cut_piece(CutLevel *L, const CutLine *line, CutPiece *a, char *why, size_t cap)
{
    int g;
    if (cut_piece_own(L, line, a, why, cap))
        return -1;
    if (line->solid > CUT_SOLID_OWN && line->solid <= CUT_SOLID_NONE && !solid_as(a, line->solid)) {
        snprintf(why, cap, "out of memory");
        cut_free(a);
        return -1;
    }
    for (g = 0; g < a->ng; g++)                     /* (the game numbers a piece's corners with 16 bits) */
        if (a->g[g].nv > 65535u) {
            snprintf(why, cap, "it is too big: it has %u corners of one material, a piece can have 65535. Choose less at once", a->g[g].nv);
            cut_free(a);
            return -1;
        }
    if (line->ring.n) {
        const CutPiece *one = a;
        uint32_t all = 0;
        cut_memory(line, &one, 1, NULL, &all);
        if (all > CUT_MEMORY_MAX) {
            snprintf(why, cap, "it is too big: it would take %u KB, all pieces of a map together can take %u. Draw a smaller ring", all / 1024u, CUT_MEMORY_MAX / 1024u);
            cut_free(a);
            return -1;
        }
    }
    return 0;
}

/* "part:<model>:<left out>": the model's collision (at +0x14 of its file's start), without what hangs under the switch of that name. */
static int part_make(CutLevel *L, const char *mat, CutPiece *a, char *why, size_t cap)
{
    const Img *I = &L->I;
    char model[96], without[32], name[200];
    uint32_t st[512], skip[16], e, col, t, k;
    uint16_t *surf = NULL;
    int sp = 0, guard = 0, nskip = 0, good = 1, i, c;
    Tris l;
    memset(&l, 0, sizeof l);
    a->scale = 1.0f;
    a->light[0] = -1.0f;
    if (sscanf(mat, "%*[^:]:%95[^:]:%31s", model, without) != 2)
        return 0;
    snprintf(name, sizeof name, "aid\\bfdmodel\\%s\\default.rbm", model);
    if (!(e = img_find(I, name))) {
        snprintf(why, cap, "%s isn't in %s", model, L->level);
        return 0;
    }
    col = rd32(I, e + 0x14u);
    t = rd32(I, col + 0x10u);
    for (k = 0; strcmp(without, "-") && ok(I, t, 16) && k < rd32(I, t) && k < 256u && nskip < 16; k++) {
        const uint32_t r = rd32(I, rd32(I, t + 0xCu) + 12u * k + 8u);
        if (!strcmp(rds(I, rd32(I, r)), without) || !strcmp(rds(I, rd32(I, r + 4u)), without))
            skip[nskip++] = rd32(I, r + 8u);
    }
    if (ok(I, col, 4))
        st[sp++] = rd32(I, col);
    while (sp > 0 && guard++ < 20000 && good) {
        const uint32_t n = st[--sp];
        uint32_t j, cnt, arr;
        if (!ok(I, n, 0x24))
            continue;
        for (i = 0; i < nskip && skip[i] != n; i++)
            ;
        if (sp < 510) {
            st[sp++] = rd32(I, n + 0xCu);
            if (i == nskip)
                st[sp++] = rd32(I, n + 4u);
        }
        if (rd32(I, n + 0x10u) != 6u)
            continue;
        cnt = rd32(I, n + 0x18u);
        arr = rd32(I, n + 0x1Cu);
        for (j = 0; j < cnt && j < 64u && good; j++) {
            const uint32_t p = arr + j * 0x4Cu, vt = rd32(I, p), tr = rd32(I, p + 0x10u), nt = rd32(I, p + 0x14u);
            const float s = ok(I, p, 0x4C) ? 1.0f / (float)(1 << (I->b[p + 5u] & 15)) : 1.0f;
            if (nt >= 60000u || !ok(I, tr, nt * 8u))
                continue;
            for (k = 0; k < nt && good && l.n < 60000; k++) {
                float q[9];
                for (i = 0; i < 3; i++)
                    for (c = 0; c < 3; c++)
                        q[i * 3 + c] = (float)(int16_t)rd16(I, vt + 8u * rd16(I, tr + k * 8u + 2u * (uint32_t)i) + 2u * (uint32_t)c) * s;
                good = tris_add(&l, 0, 0, 0, q);
            }
        }
    }
    for (c = 0; c < 3; c++) {
        a->lo[c] = l.n ? 1e9f : 0.0f;
        a->hi[c] = l.n ? -1e9f : 0.0f;
        for (i = 0; i < l.n * 3; i++) {
            const float v = l.q[i / 3][i % 3 * 3 + c];
            a->lo[c] = fminf(a->lo[c], v);
            a->hi[c] = fmaxf(a->hi[c], v);
        }
    }
    surf = (uint16_t *)calloc((size_t)l.n + 1u, 2);
    good = good && surf && hits_store(a, &l, surf) && (a->hk = (uint32_t *)malloc((size_t)(a->nht + 1) * 4u)) != NULL;
    for (i = 0; good && i < a->nht; i++)
        a->hk[i] = CUT_SURFACE_PLAIN;
    free(surf);
    tris_free(&l);
    return good;
}

/* Every triangle once more, the other way round, unless the material is seen from both sides anyway. */
static int both_sides(CutGroup *g)
{
    uint32_t i, k, c, m, n = g->nidx, *p;
    int both = 0;
    for (i = 0; i < g->nw; i += 1u + c) {
        m = g->w[i] & 0x1FFCu;
        c = (g->w[i] >> 18) & 0x7FFu;
        if (m <= 0x308u && m + 4u * c > 0x308u && i + 1u + (0x308u - m) / 4u < g->nw)
            both = !g->w[i + 1u + (0x308u - m) / 4u];
    }
    if (both)
        return 1;
    if (!(p = (uint32_t *)realloc(g->idx, (size_t)n * 2u * 4u + 4u)))
        return 0;
    g->idx = p;
    for (i = 0; i + 2u < n; i += 3)
        for (k = 0; k < 3; k++)
            p[n + i + k] = p[i + (3u - k) % 3u];
    g->nidx = n * 2u;
    return 1;
}

/* The solid ones too: the game holds nobody who comes from a solid triangle's back, and a cut piece shows its inside (a rock lying on its side, 2026-12-30). */
static int hits_both(Tris *l, uint16_t **surf)
{
    const int n = l->n;
    uint16_t *s = (uint16_t *)realloc(*surf, (size_t)(n * 2 + 1) * 2u);
    int i;
    if (!s)
        return 0;
    *surf = s;
    for (i = 0; i < n; i++) {
        float q[9];
        memcpy(q, l->q[i], 12);
        memcpy(q + 3, l->q[i] + 6, 12);
        memcpy(q + 6, l->q[i] + 3, 12);
        if (!tris_add(l, l->t[i][0], 0, 0, q))
            return 0;
        s[n + i] = s[i];
    }
    return 1;
}

static int cut_piece_own(CutLevel *L, const CutLine *line, CutPiece *a, char *why, size_t cap)
{
    const Img *I = &L->I;
    Work *wk = NULL;
    Ring ring;
    const Ring *R = line->ring.n ? &ring : NULL;
    Tris hit;
    Round about;
    uint16_t *surf = NULL;
    char name[200];
    int k, c, g, rc = -1;
    memset(a, 0, sizeof *a);
    memset(&hit, 0, sizeof hit);
    memset(&about, 0, sizeof about);
    snprintf(why, cap, "out of memory");
    a->scale = L->scale;
    a->light[0] = a->light[1] = a->light[2] = -1.0f;
    if (!strncmp(line->mat, "part:", 5)) {
        if (part_make(L, line->mat, a, why, cap))
            return 0;
        cut_free(a);
        return -1;
    }
    {
        char shape[24];
        const char *material;
        int tile;
        if (cut_block_read(line->mat, shape, sizeof shape, &tile, &material)) {
            if (!block_make(L, line, shape, tile, material, a, why, cap)) {
                cut_free(a);
                return -1;
            }
            piece_close(a);
            if (!strcmp(shape, "ground"))       /* (whatever of it is there: its middle, its foot) */
                a->base[0] = a->base[1] = a->base[2] = 0.0f;
            return 0;
        }
    }
    if (R && !ring_open(&ring, &line->ring)) {
        snprintf(why, cap, "the ring it is cut along can't be read");
        return -1;
    }
    for (k = 0; k < L->nref; k++) {
        const Ref *r = &L->ref[k];
        int in = 1;
        for (c = 0; c < 3; c++)
            in &= r->lo[c] <= line->box[c + 3] + SLACK && r->hi[c] >= line->box[c] - SLACK;
        if (!in || !material_in(line->mat, r->name))
            continue;
        for (g = 0; g < a->ng && wk[g].mat != r->mat; g++)
            ;
        if (g == a->ng) {
            CutGroup *ng = (CutGroup *)realloc(a->g, (size_t)(a->ng + 1) * sizeof *ng);
            Work *nw;
            if (ng)
                a->g = ng;
            nw = (Work *)realloc(wk, (size_t)(a->ng + 1) * sizeof *nw);
            if (nw)
                wk = nw;
            if (!ng || !nw)
                goto out;
            a->ng++;
            if (!group_open(I, r, a, &a->g[g], &wk[g], why, cap)) {
                if (strcmp(line->mat, "*"))
                    goto out;
                free(wk[g].map);                    /* ("*": what can be cut) */
                group_free(&a->g[g]);
                a->ng--;
                continue;
            }
        }
        if (!ref_cut(L, r, line->box, R, &wk[g], &a->g[g])) {
            snprintf(why, cap, "out of memory");
            goto out;
        }
    }
    for (g = 0, k = 0; g < a->ng; g++) {            /* a material whose pieces reach into the box without a thing in it */
        free(wk[g].map);
        wk[g].map = NULL;
        if (!a->g[g].nidx) {
            group_free(&a->g[g]);
            continue;
        }
        if (k != g) {
            a->g[k] = a->g[g];
            memset(&a->g[g], 0, sizeof a->g[g]);
        }
        k++;
    }
    a->ng = k;
    free(wk);
    wk = NULL;
    for (g = 0; g < a->ng; g++)
        light_crop(a, &a->g[g]);
    piece_close(a);
    if (a->hi[0] < a->lo[0]) {
        snprintf(why, cap, "nothing of %s in that box of %s", line->mat, line->level);
        goto out;
    }
    snprintf(name, sizeof name, "aid\\level\\%s\\default.hits.bin", L->level);
    {
        float hb[6];                                /* (the solid shape can be a little bigger than the drawn one) */
        for (c = 0; c < 3; c++) {
            hb[c] = a->lo[c] - (R ? ROOM : 5.0f);
            hb[c + 3] = a->hi[c] + (R ? ROOM : 5.0f);
        }
        if (!round_open(L, line, R, a, &about) || !hits_cut(L, img_find(I, name), hb, R, &about, &hit, &surf) || (R && !hits_both(&hit, &surf)) || !hits_store(a, &hit, surf)
            || !hits_kinds(a, I, img_find(I, name))) {
            snprintf(why, cap, R && hit.n > 42000 ? "it is too big to stand on: choose less at once" : "out of memory");
            goto out;
        }
    }
    {
        const float half = fmaxf(a->hi[0] - a->lo[0], a->hi[2] - a->lo[2]) * 0.5f;
        float at[3];
        memcpy(at, a->base, 12);
        at[1] += 15.0f;
        if (!cut_light_at(L, at, half + 100.0f, a->light))
            a->light[0] = -1.0f;
    }
    for (g = 0; R && g < a->ng; g++)                /* open where it was cut: one sees its inside there, so that is drawn too */
        if (!both_sides(&a->g[g])) {
            snprintf(why, cap, "out of memory");
            goto out;
        }
    rc = 0;
out:
    for (g = 0; wk && g < a->ng; g++)
        free(wk[g].map);
    free(wk);
    free(surf);
    tris_free(&hit);
    round_close(&about);
    if (rc)
        cut_free(a);
    return rc;
}

void cut_free(CutPiece *a)
{
    int g;
    for (g = 0; g < a->ng; g++)
        group_free(&a->g[g]);
    for (g = 0; g < a->nt; g++)
        free(a->t[g].b);
    free(a->g);
    free(a->t);
    free(a->hv);
    free(a->ht);
    free(a->hs);
    free(a->hk);
    free(a->part);
    memset(a, 0, sizeof *a);
}

void cut_corner(const CutPiece *p, const CutGroup *g, uint32_t i, float *pos, float *uv, float *rgba)
{
    int k, s = -1;
    if (pos) {
        int16_t v[3];
        memcpy(v, g->attr[g->pos] + (size_t)i * (g->fmt[g->pos] >> 8), 6);
        for (k = 0; k < 3; k++)
            pos[k] = (float)v[k] * g->ps * p->scale;
    }
    if (uv) {
        for (k = 0; k < g->ntex; k++)
            if (g->tex[k].tex == g->colour && g->colour >= 0)
                s = g->tex[k].uv;
        uv[0] = uv[1] = 0.0f;
        if (s >= 0) {
            int16_t v[2];
            memcpy(v, g->attr[s] + (size_t)i * 4u, 4);
            uv[0] = (float)v[0] * g->us;
            uv[1] = (float)v[1] * g->us;
        }
    }
    if (rgba) {
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 1.0f;
        if (g->col >= 0) {
            const uint8_t *c = g->attr[g->col] + (size_t)i * 4u;
            rgba[0] = c[0] / 255.0f;
            rgba[1] = c[1] / 255.0f;
            rgba[2] = c[2] / 255.0f;
            rgba[3] = c[3] / 255.0f;
        }
    }
}

void cut_turn(const CutLine *l, float r[9])
{
    const float cy = cosf(l->yaw * 0.01745329252f), sy = sinf(l->yaw * 0.01745329252f), cx = cosf(l->tilt * 0.01745329252f), sx = sinf(l->tilt * 0.01745329252f);
    const float cz = cosf(l->lean * 0.01745329252f), sz = sinf(l->lean * 0.01745329252f);
    r[0] = cy * cz + sy * sx * sz;
    r[1] = -cy * sz + sy * sx * cz;
    r[2] = sy * cx;
    r[3] = cx * sz;
    r[4] = cx * cz;
    r[5] = -sx;
    r[6] = -sy * cz + cy * sx * sz;
    r[7] = sy * sz + cy * sx * cz;
    r[8] = cy * cx;
}

void cut_stand(const CutLine *l, const CutPiece *a, const float *q, float *r)
{
    float m[9];
    const float x = (q[0] - a->base[0]) * l->scale, y = (q[1] - a->base[1]) * l->scale, z = (q[2] - a->base[2]) * l->scale;
    cut_turn(l, m);
    r[0] = m[0] * x + m[1] * y + m[2] * z + l->p[0];
    r[1] = m[3] * x + m[4] * y + m[5] * z + l->p[1];
    r[2] = m[6] * x + m[7] * y + m[8] * z + l->p[2];
}

/* ── Light ───────────────────────────────────────────────────────────────────────────────────────────────────────── */

static void dxt1_at(const uint8_t *b, int w, int x, int y, float *rgb)
{
    static const int sh[3] = { 11, 5, 0 }, mx[3] = { 31, 63, 31 };
    const uint8_t *q = b + (size_t)((y / 4) * (w / 4) + x / 4) * 8u;
    uint16_t c[2];
    uint32_t ix;
    int k, i;
    memcpy(c, q, 4);
    memcpy(&ix, q + 4, 4);
    i = (int)(ix >> (2 * ((y & 3) * 4 + (x & 3))) & 3u);
    for (k = 0; k < 3; k++) {
        const float u = (float)(c[0] >> sh[k] & mx[k]) / (float)mx[k], v = (float)(c[1] >> sh[k] & mx[k]) / (float)mx[k];
        rgb[k] = i == 0 ? u : i == 1 ? v : c[0] > c[1] ? (i == 2 ? (2 * u + v) / 3 : (u + 2 * v) / 3) : i == 2 ? (u + v) / 2 : 0.0f;
    }
}

/* ... on ground up to `high` above or below the point */
static int light_near(const CutLevel *L, const float *at, float radius, float high, float *rgb)
{
    const Img *I = &L->I;
    double sum[3] = { 0, 0, 0 };
    int n = 0, k, i, c;
    for (k = 0; k < L->nref; k++) {
        const Ref *r = &L->ref[k];
        CutGroup g;
        Work wk;
        Tris l;
        char why[100];
        uint32_t row, h = 0, w, hh;
        if (!(r->lo[0] < at[0] + radius && r->hi[0] > at[0] - radius && r->lo[2] < at[2] + radius && r->hi[2] > at[2] - radius
              && r->lo[1] < at[1] + high && r->hi[1] > at[1] - high))
            continue;
        for (row = 0; row < 4u; row++)
            if (row_is_light(I, r->mat, row))
                break;
        if (row < 4u)
            h = header_of(I, rd32(I, rd32(I, rd32(I, r->mat + 0x30) + 8u) + 0x2Cu * row));
        if (!h || rd32(I, h) != 0x0Cu)
            continue;
        w = rd16(I, h + 0xC);
        hh = rd16(I, h + 0xE);
        h = rd32(I, h + 0x14);
        memset(&l, 0, sizeof l);
        memset(&g, 0, sizeof g);
        if (w >= 4u && hh >= 4u && ok(I, h, w * hh / 2u) && group_open(I, r, NULL, &g, &wk, why, sizeof why) && wk.uv[row] >= 0 && g.col >= 0
            && read_tris(L, r, &wk, &g, &l))
            for (i = 0; i < l.n; i++) {
                const float *q = l.q[i];
                const float a[3] = { q[3] - q[0], q[4] - q[1], q[5] - q[2] }, b[3] = { q[6] - q[0], q[7] - q[1], q[8] - q[2] };
                const float nx = a[1] * b[2] - a[2] * b[1], ny = a[2] * b[0] - a[0] * b[2], nz = a[0] * b[1] - a[1] * b[0];
                float uv[3][2], col[3][3], s, t;
                if (fabsf(ny) < 0.7f * sqrtf(nx * nx + ny * ny + nz * nz) || (nx == 0.0f && ny == 0.0f && nz == 0.0f))
                    continue;
                for (c = 0; c < 3; c++) {
                    const uint32_t at_uv = array_at(&wk, &g, wk.uv[row], l.t[i][c]), at_col = array_at(&wk, &g, g.col, l.t[i][c]);
                    uv[c][0] = (float)(int16_t)rd16(I, at_uv) * g.us;
                    uv[c][1] = (float)(int16_t)rd16(I, at_uv + 2u) * g.us;
                    col[c][0] = (float)(rd32(I, at_col) & 255u) / 255.0f;
                    col[c][1] = (float)(rd32(I, at_col) >> 8 & 255u) / 255.0f;
                    col[c][2] = (float)(rd32(I, at_col) >> 16 & 255u) / 255.0f;
                }
                for (s = 0.05f; s < 0.95f; s += 0.15f)
                    for (t = 0.05f; s + t <= 0.98f; t += 0.15f) {
                        const float x = q[0] + s * a[0] + t * b[0] - at[0], y = q[1] + s * a[1] + t * b[1] - at[1], z = q[2] + s * a[2] + t * b[2] - at[2];
                        float px[3], u, v;
                        if (x * x + z * z > radius * radius || fabsf(y) > high)
                            continue;
                        u = uv[0][0] + s * (uv[1][0] - uv[0][0]) + t * (uv[2][0] - uv[0][0]);
                        v = uv[0][1] + s * (uv[1][1] - uv[0][1]) + t * (uv[2][1] - uv[0][1]);
                        dxt1_at(I->b + h, (int)w, (int)((u - floorf(u)) * (float)w) & (int)(w - 1u), (int)((v - floorf(v)) * (float)hh) & (int)(hh - 1u), px);
                        for (c = 0; c < 3; c++)
                            sum[c] += px[c] * (col[0][c] + s * (col[1][c] - col[0][c]) + t * (col[2][c] - col[0][c]));
                        n++;
                    }
            }
        tris_free(&l);
        group_free(&g);
    }
    for (c = 0; c < 3 && n; c++)
        rgb[c] = (float)(sum[c] / n);
    return n > 0;
}

int cut_light_at(CutLevel *L, const float *at, float radius, float *rgb)
{
    return light_near(L, at, radius, 80.0f, rgb) || light_near(L, at, radius * 1.5f, 160.0f, rgb);
}

void cut_tint(const float *there, const float *here, float strength, float *tint)
{
    int c;
    for (c = 0; c < 3; c++) {
        float r = there[0] < 0.0f || here[0] < 0.0f ? 1.0f : here[c] / fmaxf(0.016f, there[c]);
        r = fmaxf(0.25f, fminf(4.0f, r));
        tint[c] = fminf(1.6f, powf(r, strength));               /* (more than 1.6 washes the picture out) */
    }
}

/* Only each block's two end colours change (and their order, which means something). */
void cut_tint_dxt1(uint8_t *b, uint32_t n, const float *c)
{
    static const int sh[3] = { 11, 5, 0 }, mx[3] = { 31, 63, 31 };
    uint32_t i;
    int k, e;
    for (i = 0; i + 8 <= n; i += 8) {
        uint16_t v[2], w[2];
        uint32_t ix;
        memcpy(v, b + i, 4);
        memcpy(&ix, b + i + 4, 4);
        for (e = 0; e < 2; e++)
            for (w[e] = 0, k = 0; k < 3; k++) {
                const int q = (int)lroundf((float)(v[e] >> sh[k] & mx[k]) * c[k]);
                w[e] = (uint16_t)(w[e] | (q < 0 ? 0 : q > mx[k] ? mx[k] : q) << sh[k]);
            }
        if (v[0] > v[1] && w[0] == w[1]) {
            ix = 0;
        } else if ((v[0] > v[1]) != (w[0] > w[1])) {
            const uint16_t t = w[0];
            w[0] = w[1];
            w[1] = t;
            ix ^= v[0] > v[1] ? 0x55555555u : (~ix >> 1) & 0x55555555u;
        }
        memcpy(b + i, w, 4);
        memcpy(b + i + 4, &ix, 4);
    }
}

/* ── Memory ──────────────────────────────────────────────────────────────────────────────────────────────────────── */

static int tint_same(const CutLine *a, const CutLine *b) { return !memcmp(a->tint, b->tint, sizeof a->tint); }
static int is_light(const CutPiece *p, int t)
{
    int g;
    for (g = 0; g < p->ng; g++)
        if (p->g[g].light == t)
            return 1;
    return 0;
}

uint32_t cut_memory(const CutLine *line, const CutPiece *const *p, int n, uint8_t *fits, uint32_t *all)
{
    uint8_t in[CUT_PLACES_MAX], done[CUT_PLACES_MAX];
    uint32_t got = 0, every = 0;
    int i, j, k, m, s;
    memset(in, 0, sizeof in);
    memset(done, 0, sizeof done);
    if (n > CUT_PLACES_MAX)
        n = CUT_PLACES_MAX;
    for (i = 0; i < n; i++) {
        const CutPiece *a = p[i];
        uint32_t need = 256, places = 0, twice = 0;         /* twice: what an earlier piece that didn't fit would have brought already */
        int none = 0, none2;
        if (!a || done[i])
            continue;
        for (j = i; j < n; j++)
            if (p[j] == a && tint_same(&line[i], &line[j])) {
                done[j] = 1;
                places++;
            }
        for (k = 0; k < a->nt; k++) {               /* the pictures no piece before it brings already */
            int have = 0, out_ = 0;
            for (j = 0; j < i && !have; j++)
                for (m = 0; p[j] && (in[j] || !out_) && m < p[j]->nt && !have; m++)
                    if (p[j]->t[m].size == a->t[k].size && !memcmp(p[j]->t[m].b, a->t[k].b, a->t[k].size)
                        && ((!is_light(a, k) && !is_light(p[j], m)) || tint_same(&line[i], &line[j]))) {
                        have = in[j];
                        out_ = 1;
                    }
            if (!have)
                need += a->t[k].size + 128u;
            if (!have && out_)
                twice += a->t[k].size + 128u;
        }
        for (k = 0; k < a->ng; k++) {
            const CutGroup *g = &a->g[k];
            const uint32_t fit = g->nv ? 65535u / g->nv : 1u, runs = (places + fit - 1u) / (fit ? fit : 1u);
            for (s = 0; s < 16; s++)
                if ((g->fmt[s] >> 4) & 15u)
                    need += places * g->nv * (g->fmt[s] >> 8) + runs * 16u;
            need += runs * (g->nw + 8u) * 4u + places * (g->nidx * 2u + (g->nidx / 4092u + 1u) * 16u);
            for (m = 0; m < g->ntex; m++)
                none |= g->tex[m].tex < 0;
        }
        need += places * ((uint32_t)a->nhv * 8u + (uint32_t)a->nht * 10u + (uint32_t)a->nparts * (0x4Cu + 16u) + 64u);
        none2 = none;
        for (j = 0; j < i && none2; j++)
            for (k = 0; p[j] && k < p[j]->ng; k++)
                for (m = 0; m < p[j]->g[k].ntex; m++)
                    none2 &= p[j]->g[k].tex[m].tex >= 0;
        for (j = 0; j < i && none; j++)             /* the empty picture for one the game makes: once */
            for (k = 0; in[j] && k < p[j]->ng; k++)
                for (m = 0; m < p[j]->g[k].ntex; m++)
                    none &= p[j]->g[k].tex[m].tex >= 0;
        need += none ? 65536u + 128u : 0u;
        every += need - twice - (none && !none2 ? 65536u + 128u : 0u);
        if (got + need > CUT_MEMORY_MAX)
            continue;
        got += need;
        for (j = i; j < n; j++)
            if (p[j] == a && tint_same(&line[i], &line[j]))
                in[j] = 1;
    }
    if (fits)
        memcpy(fits, in, (size_t)(n > 0 ? n : 0));
    if (all)
        *all = every;
    return got;
}

/* ── As one block of bytes ───────────────────────────────────────────────────────────────────────────────────────── */

typedef struct { uint8_t *b; size_t n, cap; int bad; } Buf;             /* writing */
typedef struct { const uint8_t *b; size_t n, at; int bad; } Rd;         /* reading */

static void out(Buf *o, const void *p, size_t n)
{
    if (o->n + n > o->cap) {
        const size_t cap = (o->n + n) * 2 + 4096;
        uint8_t *q = o->bad ? NULL : (uint8_t *)realloc(o->b, cap);
        if (!q) {
            o->bad = 1;
            return;
        }
        o->b = q;
        o->cap = cap;
    }
    if (n)
        memcpy(o->b + o->n, p, n);
    o->n += n;
}
static void out32(Buf *o, uint32_t v) { out(o, &v, 4); }

static void in(Rd *r, void *p, size_t n)
{
    if (r->bad || n > r->n - r->at) {
        r->bad = 1;
        memset(p, 0, n);
        return;
    }
    memcpy(p, r->b + r->at, n);
    r->at += n;
}
static uint32_t in32(Rd *r) { uint32_t v; in(r, &v, 4); return v; }
/* n things of `size` bytes, malloc'd; NULL = more than the block holds, or none */
static void *in_all(Rd *r, uint32_t n, size_t size)
{
    void *p;
    if (r->bad || (uint64_t)n * size > r->n - r->at || !(p = malloc((size_t)n * size + 1u))) {
        r->bad = 1;
        return NULL;
    }
    in(r, p, (size_t)n * size);
    return p;
}

#define PACK_MAGIC 0x31545543u      /* "CUT1" */

uint8_t *cut_pack(const CutPiece *a, size_t *n)
{
    Buf o;
    int i, k;
    memset(&o, 0, sizeof o);
    out32(&o, PACK_MAGIC);
    out32(&o, CUT_VERSION);
    out(&o, &a->scale, 4);
    out(&o, a->lo, 12);
    out(&o, a->hi, 12);
    out(&o, a->base, 12);
    out(&o, a->light, 12);
    out32(&o, (uint32_t)a->nt);
    for (i = 0; i < a->nt; i++) {
        const CutPicture *t = &a->t[i];
        out32(&o, t->size);
        out32(&o, (uint32_t)t->w);
        out32(&o, (uint32_t)t->h);
        out32(&o, (uint32_t)t->mips);
        out32(&o, (uint32_t)t->format);
        out(&o, t->b, t->size);
    }
    out32(&o, (uint32_t)a->ng);
    for (i = 0; i < a->ng; i++) {
        const CutGroup *g = &a->g[i];
        out(&o, g->name, sizeof g->name);
        out32(&o, (uint32_t)g->slot);
        out32(&o, (uint32_t)g->light);
        out32(&o, (uint32_t)g->colour);
        out32(&o, (uint32_t)g->ntex);
        for (k = 0; k < g->ntex; k++) {
            out32(&o, g->tex[k].at);
            out32(&o, (uint32_t)g->tex[k].tex);
            out32(&o, (uint32_t)g->tex[k].uv);
        }
        out32(&o, g->arr_at);
        out(&o, g->fmt, sizeof g->fmt);
        out32(&o, (uint32_t)g->pos);
        out32(&o, (uint32_t)g->col);
        out32(&o, g->ps_at);
        out(&o, &g->ps, 4);
        out(&o, &g->us, 4);
        out32(&o, g->nw);
        out(&o, g->w, (size_t)g->nw * 4u);
        out32(&o, g->nv);
        for (k = 0; k < 16; k++)
            if ((g->fmt[k] >> 4) & 15u)
                out(&o, g->attr[k], (size_t)g->nv * (g->fmt[k] >> 8));
        out32(&o, g->nidx);
        out(&o, g->idx, (size_t)g->nidx * 4u);
    }
    out32(&o, (uint32_t)a->nhv);
    out(&o, a->hv, (size_t)a->nhv * 12u);
    out32(&o, (uint32_t)a->nht);
    out(&o, a->ht, (size_t)a->nht * 6u);
    out(&o, a->hs, (size_t)a->nht * 2u);
    out(&o, a->hk, (size_t)a->nht * 4u);
    out32(&o, (uint32_t)a->nparts);
    out(&o, a->part, (size_t)a->nparts * 4u);
    if (o.bad) {
        free(o.b);
        return NULL;
    }
    *n = o.n;
    return o.b;
}

int cut_unpack(const uint8_t *b, size_t n, CutPiece *a)
{
    Rd r;
    uint32_t i, m;
    int k, j;
    memset(a, 0, sizeof *a);
    memset(&r, 0, sizeof r);
    r.b = b;
    r.n = n;
    if (in32(&r) != PACK_MAGIC || in32(&r) != CUT_VERSION)
        return -1;
    in(&r, &a->scale, 4);
    in(&r, a->lo, 12);
    in(&r, a->hi, 12);
    in(&r, a->base, 12);
    in(&r, a->light, 12);
    m = in32(&r);
    if (r.bad || m > 256u || !(a->t = (CutPicture *)calloc(m + 1u, sizeof *a->t)))
        goto bad;
    a->nt = (int)m;
    for (k = 0; k < a->nt && !r.bad; k++) {
        CutPicture *t = &a->t[k];
        t->size = in32(&r);
        t->w = (int)in32(&r);
        t->h = (int)in32(&r);
        t->mips = (int)in32(&r);
        t->format = (int)in32(&r);
        t->b = (uint8_t *)in_all(&r, t->size, 1);
    }
    m = in32(&r);
    if (r.bad || m > 256u || !(a->g = (CutGroup *)calloc(m + 1u, sizeof *a->g)))
        goto bad;
    a->ng = (int)m;
    for (k = 0; k < a->ng && !r.bad; k++) {
        CutGroup *g = &a->g[k];
        in(&r, g->name, sizeof g->name);
        g->name[sizeof g->name - 1] = 0;
        g->slot = in32(&r) ? 1 : 0;
        g->light = (int)in32(&r);
        g->colour = (int)in32(&r);
        m = in32(&r);
        if (m > 8u || g->light >= a->nt || g->colour >= a->nt)
            goto bad;
        g->ntex = (int)m;
        for (j = 0; j < g->ntex; j++) {
            g->tex[j].at = in32(&r);
            g->tex[j].tex = (int)in32(&r);
            g->tex[j].uv = (int)in32(&r);
            if (g->tex[j].tex >= a->nt || g->tex[j].tex < -1)
                goto bad;
        }
        g->arr_at = in32(&r);
        in(&r, g->fmt, sizeof g->fmt);
        g->pos = (int)in32(&r);
        g->col = (int)in32(&r);
        for (j = 0; j < g->ntex; j++)
            if (g->tex[j].uv < -1 || g->tex[j].uv > 15 || (g->tex[j].uv >= 0 && g->fmt[g->tex[j].uv] != 0x425u))
                goto bad;
        if (g->pos < 0 || g->pos > 15 || (g->fmt[g->pos] & 0xFFu) != 0x35u || (g->fmt[g->pos] >> 8) < 6u || g->col < -1 || g->col > 15
            || (g->col >= 0 && g->fmt[g->col] != 0x444u))
            goto bad;
        g->ps_at = in32(&r);
        in(&r, &g->ps, 4);
        in(&r, &g->us, 4);
        g->nw = in32(&r);
        g->w = (uint32_t *)in_all(&r, g->nw, 4);
        g->nv = in32(&r);
        if (!g->nv || g->nv > 65535u || g->arr_at + 16u > g->nw || g->ps_at >= g->nw)
            goto bad;
        for (j = 0; j < g->ntex; j++)
            if (g->tex[j].at + 1u >= g->nw)
                goto bad;
        for (j = 0; j < 16; j++)
            if ((g->fmt[j] >> 4) & 15u)
                g->attr[j] = (uint8_t *)in_all(&r, g->nv, g->fmt[j] >> 8);
        g->nidx = in32(&r);
        g->idx = (uint32_t *)in_all(&r, g->nidx, 4);
        for (i = 0; !r.bad && i < g->nidx; i++)
            if (g->idx[i] >= g->nv)
                goto bad;
    }
    a->nhv = (int)in32(&r);
    if (a->nhv < 0 || a->nhv > 65535)
        goto bad;
    a->hv = (float (*)[3])in_all(&r, (uint32_t)a->nhv, 12);
    a->nht = (int)in32(&r);
    a->ht = (uint16_t (*)[3])in_all(&r, (uint32_t)a->nht, 6);
    a->hs = (uint16_t *)in_all(&r, (uint32_t)a->nht, 2);
    a->hk = (uint32_t *)in_all(&r, (uint32_t)a->nht, 4);
    for (k = 0; !r.bad && k < a->nht; k++)
        for (j = 0; j < 3; j++)
            if (a->ht[k][j] >= a->nhv)
                goto bad;
    a->nparts = (int)in32(&r);
    if (r.bad || a->nparts < 0 || a->nparts > a->nht || !(a->part = (int *)malloc(((size_t)a->nparts + 1u) * sizeof *a->part)))
        goto bad;
    in(&r, a->part, (size_t)a->nparts * 4u);
    a->part[a->nparts] = a->nht;
    for (k = 0; k < a->nparts; k++)
        if (a->part[k] < 0 || a->part[k] > a->part[k + 1] || a->part[k + 1] - a->part[k] > 2 * PART_MAX)
            goto bad;
    if (!r.bad)
        return 0;
bad:
    cut_free(a);
    return -1;
}
