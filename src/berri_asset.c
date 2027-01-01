/*
 * A piece of one level standing in another: the game's side (the Berri Editor's asset library; docs/berri-editor.md 9).
 *
 *   asset <Level> <material[+material..]|*> <x0 y0 z0 x1 y1 z1> <x> <y> <z> <yaw> <scale> [surface [r g b [tilt lean]]] [solid ..] [cut ..]
 *
 * (all words: asset_cut.h; surface: what the solid part is made of, -1 = as in its own level; r g b: its baked light times these; tilt, lean: its turns about x and z,
 * degrees, as levelbit's)
 *
 * The map holds only these words: which level, which materials' things have their middle in which box (that level's units), and
 * where the piece's foot stands here. The piece itself is cut out of the player's own game files (asset_cut.c), once, into the
 * asset cache (asset_pieces.c).
 *
 * Drawn: the pieces' corners, pictures and commands go into blocks of ours outside the game's fixed heap, as one command list
 * for each of the world's two passes, and the game's own RunPushBuffer plays it just before the level's own list. That list sets
 * everything up again for itself, so nothing has to be put back. Camera, ambient light, the level's lights and fog are
 * constants the game has set by then: the piece gets this level's.
 * Solid: each place brings parts of its own to the level's collision (map_pieces.c says how that is built).
 * Limits: CUT_PLACES_MAX lines, CUT_MEMORY_MAX for all of them together; what doesn't fit is left out whole, on every PC the
 * same, with a line in the log.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "asset_pieces.h"
#include "berri_asset.h"
#include "custom_maps.h"
#include "recomp_types.h"

extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);
extern uint32_t xbox_ContiguousAllocEx(uint32_t size, uint32_t alignment, uint32_t low, uint32_t high);
extern uint32_t xbox_ContiguousAllocatedBytes(void);
extern void sub_0053AE30(void);                 /* D3DDevice_RunPushBuffer(push buffer, fix-up) */
float berri_level_scale(void);

static CutLine s_pl[CUT_PLACES_MAX];
static int s_npl, s_over;                       /* the map's lines; how many more than that it has */
static CutPiece *s_got[CUT_PLACES_MAX];         /* each line's piece; lines of the same piece share one */
static uint8_t s_gate[CUT_PLACES_MAX], s_after[CUT_PLACES_MAX];       /* Attack and Defend: there until that goal has fallen; from then on (0 = always) */
static int s_gates_at = -1;             /* the goals fallen when they were set last */
static uint8_t s_fits[CUT_PLACES_MAX];
static uint32_t s_need;                         /* what the ones that fit take (cut_memory) */

/* Where each line's own part of the lists and of the collision is, so that one can go and come back while the level runs (berri_asset_show). */
typedef struct { int line; uint32_t at, n; uint8_t *kept; } Own;       /* kept: the bytes while it is away */
static Own *s_own;
static int s_nown, s_cown;
static uint32_t s_obj[2], s_list[2];            /* our two command lists' D3DPushBuffer; the level's lists they go before */
static unsigned s_runs[2];

static void own_add(int line, uint32_t at, uint32_t n)
{
    if (s_nown == s_cown) {
        Own *q = (Own *)realloc(s_own, (size_t)(s_cown + 256) * sizeof *q);
        if (!q)
            return;
        s_own = q;
        s_cown += 256;
    }
    s_own[s_nown].line = line;
    s_own[s_nown].at = at;
    s_own[s_nown].n = n;
    s_own[s_nown++].kept = NULL;
}

static void own_clear(void)
{
    while (s_nown > 0)
        free(s_own[--s_nown].kept);
}

/* Line `line` (from 0, in the map's order) there or away: its triangles' commands become empty ones, its solid parts get no triangles and no box.
 * 0 = it isn't built (yet). */
int berri_asset_show(int line, int on)
{
    int i, found = 0;
    for (i = 0; i < s_nown; i++) {
        Own *o = &s_own[i];
        if (o->line != line)
            continue;
        found = 1;
        if (!on && !o->kept && (o->kept = (uint8_t *)malloc(o->n)) != NULL) {
            memcpy(o->kept, (const void *)XBOX_PTR(o->at), o->n);
            memset((void *)XBOX_PTR(o->at), 0, o->n);
        } else if (on && o->kept) {
            memcpy((void *)XBOX_PTR(o->at), o->kept, o->n);
            free(o->kept);
            o->kept = NULL;
        }
    }
    return found;
}

/* ── The map's lines ─────────────────────────────────────────────────────────────────────────────────────────────── */

static int line_gates(const char *line);
int berri_asset_part(const char *line, const char *world, float big)
{
    CutLine l;
    if (!cut_line_of_part(line, world, big, &l))
        return 0;
    if (s_npl >= CUT_PLACES_MAX) {
        s_over++;
        return 0;
    }
    s_pl[s_npl] = l;
    return line_gates(line);
}

int berri_asset_line(const char *line)
{
    if (s_npl >= CUT_PLACES_MAX) {
        s_over++;
        return 0;
    }
    if (!cut_line_read(line, &s_pl[s_npl])) {
        fprintf(stderr, "[ASSET] not understood, left out: %.200s\n", line);
        return 0;
    }
    return line_gates(line);
}

static int line_gates(const char *line)
{
    {
        const char *g = strstr(line, " gate "), *a = strstr(line, " after ");
        s_gate[s_npl] = (uint8_t)(g ? atoi(g + 6) : 0);
        s_after[s_npl] = (uint8_t)(a ? atoi(a + 7) : 0);
    }
    s_npl++;
    return 1;
}

/* The gates after `stage` goals; other modes have them as after the last one (99), which is also what the bots' ways are made for. */
void berri_asset_gates(int stage)
{
    int i, all = 1;
    if (stage == s_gates_at || !s_nown)
        return;
    for (i = 0; i < s_npl; i++)
        if ((s_gate[i] || s_after[i]) && s_fits[i] && s_got[i])
            all &= berri_asset_show(i, (!s_gate[i] || stage < s_gate[i]) && (!s_after[i] || stage >= s_after[i]));
    if (all)
        s_gates_at = stage;
}

void berri_asset_reset(void)
{
    int i, j;
    for (i = 0; i < s_npl; i++) {
        CutPiece *a = s_got[i];
        if (!a)
            continue;
        for (j = i; j < s_npl; j++)
            if (s_got[j] == a)
                s_got[j] = NULL;
        cut_free(a);
        free(a);
    }
    own_clear();
    s_gates_at = -1;
    s_npl = s_over = 0;
    s_obj[0] = s_obj[1] = 0;
}

void berri_asset_ready(void)
{
    uint32_t all;
    int i, left = 0;
    if (s_over)
        fprintf(stderr, "[ASSET] the map has more than %d pieces of other levels: the last %d are left out\n", CUT_PLACES_MAX, s_over);
    if (!s_npl)
        return;
    asset_pieces_get(s_pl, s_npl, s_got);
    s_need = cut_memory(s_pl, (const CutPiece *const *)s_got, s_npl, s_fits, &all);
    for (i = 0; i < s_npl; i++)
        if (s_got[i] && !s_fits[i])
            left++;
    if (left)
        fprintf(stderr, "[ASSET] the map's pieces of other levels need %u KB, there is room for %u: %d of %d are left out\n", all / 1024u,
                CUT_MEMORY_MAX / 1024u, left, s_npl);
}

int berri_asset_solid(void (*tri)(void *ctx, const float *t, unsigned surface), void *ctx)
{
    int i, k, c, n = 0;
    for (i = 0; i < s_npl; i++) {
        const CutPiece *a = s_fits[i] && !s_gate[i] ? s_got[i] : NULL;
        for (k = 0; a && k < a->nht; k++, n++) {
            float r[9];
            for (c = 0; c < 3; c++)
                cut_stand(&s_pl[i], a, a->hv[a->ht[k][c]], r + c * 3);
            tri(ctx, r, s_pl[i].surface >= 0 ? (unsigned)s_pl[i].surface : a->hs[k]);
        }
    }
    return n;
}

/* The solid triangles of the pieces that are gone once that goal has fallen. */
int berri_asset_gate_tris(int goal, void (*cb)(void *ctx, const float *t), void *ctx)
{
    int i, k, c, n = 0;
    for (i = 0; i < s_npl; i++) {
        const CutPiece *a = s_fits[i] && s_gate[i] == goal ? s_got[i] : NULL;
        for (k = 0; a && k < a->nht; k++, n++) {
            float r[9];
            for (c = 0; c < 3; c++)
                cut_stand(&s_pl[i], a, a->hv[a->ht[k][c]], r + c * 3);
            cb(ctx, r);
        }
    }
    return n;
}

/* ── Our memory ──────────────────────────────────────────────────────────────────────────────────────────────────── */

/* One block of the console's contiguous memory, beside the game's own heap, taken with the first map that has pieces and kept. It lies where nothing
 * else is: the game takes the first 10 MB of its 64 at the start, gives them back before it makes its heap and later uses two pages below 8 MB again (the
 * graphics chip's reports; more-game-memory.md 3). IDLE_LOW to IDLE_HIGH is what is left below those. Should that not be free one day: as much as the map
 * needs from the end of the 64 MB, as before 2026-12-30; there are about 4.5 MB, and map_pieces.c takes 2 of them when a map changes the world itself. */
#define BLOCKS_MAX (CUT_MEMORY_MAX + 512u * 1024u)
#define IDLE_LOW   0x00100000u
#define IDLE_HIGH  0x007BFFFFu
static struct { uint32_t at, size, used; } s_blk[32];
static int s_nblk, s_full;

static int block_add(uint32_t n)
{
    uint32_t total = 0;
    int i;
    n = (n + 0xFFFFu) & ~0xFFFFu;
    if (!s_nblk && n <= BLOCKS_MAX && (s_blk[0].at = xbox_ContiguousAllocEx(BLOCKS_MAX, 4096, IDLE_LOW, IDLE_HIGH)) != 0) {
        fprintf(stderr, "[ASSET] %u KB for pieces of other levels at %08X\n", BLOCKS_MAX / 1024u, s_blk[0].at);
        s_blk[0].size = BLOCKS_MAX;
        s_blk[0].used = 0;
        s_nblk = 1;
        return 1;
    }
    for (i = 0; i < s_nblk; i++)
        total += s_blk[i].size;
    if (s_nblk >= 32 || total + n > BLOCKS_MAX || !(s_blk[s_nblk].at = xbox_ContiguousAlloc(n, 4096)))
        return 0;
    s_blk[s_nblk].size = n;
    s_blk[s_nblk++].used = 0;
    return 1;
}

static uint32_t take(uint32_t n, uint32_t align)
{
    int i;
    for (i = 0; i < s_nblk || block_add(n); i++) {
        const uint32_t a = (s_blk[i].used + align - 1u) & ~(align - 1u);
        if (a + n <= s_blk[i].size) {
            s_blk[i].used = a + n;
            return s_blk[i].at + a;
        }
    }
    s_full = 1;
    return 0;
}

static void to_guest(uint32_t at, const void *p, size_t n) { memcpy((void *)XBOX_PTR(at), p, n); }

/* ── What is drawn ───────────────────────────────────────────────────────────────────────────────────────────────── */

/* a packed normal (11, 11, 10 bits) turned */
static uint32_t nrm_turn(uint32_t w, const float r[9])
{
    const float x = (float)((int32_t)(w << 21) >> 21) / 1023.0f, y = (float)((int32_t)(w << 10) >> 21) / 1023.0f, z = (float)((int32_t)w >> 22) / 511.0f;
    const float rx = r[0] * x + r[1] * y + r[2] * z, ry = r[3] * x + r[4] * y + r[5] * z, rz = r[6] * x + r[7] * y + r[8] * z;
    return ((uint32_t)(int32_t)lroundf(fmaxf(-1, fminf(1, rx)) * 1023.0f) & 0x7FFu) | ((uint32_t)(int32_t)lroundf(fmaxf(-1, fminf(1, ry)) * 1023.0f) & 0x7FFu) << 11
         | ((uint32_t)(int32_t)lroundf(fmaxf(-1, fminf(1, rz)) * 511.0f) & 0x3FFu) << 22;
}

/* The level's own list for each pass: the biggest one of the world's scene graph. */
static void find_lists(void)
{
    uint32_t sg = MEM32(0x0076FE00u) - 0x20u, st[512], best[2] = { 0, 0 };
    int sp = 0, n = 0, k;
    s_list[0] = s_list[1] = 0;
    if (MEM32(sg + 0x28))
        st[sp++] = MEM32(MEM32(sg + 0x28));
    while (sp > 0 && n++ < 40000) {
        const uint32_t o = st[--sp];
        if (!o || o >= 0x04000000u)
            continue;
        if (!strcmp((const char *)XBOX_PTR(MEM32(o)), "ndStaticPushBuffer"))
            for (k = 0; k < 2; k++) {
                const uint32_t pb = MEM32(o + 0x30u + 4u * (uint32_t)k);
                if (pb && MEM32(pb + 0xC) > best[k]) {
                    best[k] = MEM32(pb + 0xC);
                    s_list[k] = o;
                }
            }
        if (sp < 510) {
            st[sp++] = MEM32(o + 0x18);
            st[sp++] = MEM32(o + 0x14);
        }
    }
}

typedef struct { const uint8_t *b; uint32_t size, at; int light; float tint[3]; } Pic;     /* the pictures already in our memory */
static Pic *s_pic;
static int s_npic, s_cpic;

static uint32_t picture(const CutPiece *a, int t, const float *tint)
{
    const CutPicture *p = &a->t[t];
    uint32_t at;
    int i, light = 0;
    for (i = 0; i < a->ng; i++)
        light |= a->g[i].light == t;
    light = light && p->format == 0x0C && (tint[0] != 1.0f || tint[1] != 1.0f || tint[2] != 1.0f);
    for (i = 0; i < s_npic; i++)
        if (s_pic[i].size == p->size && s_pic[i].light == light && (!light || !memcmp(s_pic[i].tint, tint, 12)) && !memcmp(s_pic[i].b, p->b, p->size))
            return s_pic[i].at;
    if (s_npic == s_cpic) {
        Pic *q = (Pic *)realloc(s_pic, (size_t)(s_cpic + 64) * sizeof *q);
        if (!q)
            return 0;
        s_pic = q;
        s_cpic += 64;
    }
    if (!(at = take(p->size, 128)))
        return 0;
    to_guest(at, p->b, p->size);
    if (light)
        cut_tint_dxt1((uint8_t *)XBOX_PTR(at), p->size, tint);
    s_pic[s_npic].b = p->b;
    s_pic[s_npic].size = p->size;
    s_pic[s_npic].at = at;
    s_pic[s_npic].light = light;
    memcpy(s_pic[s_npic++].tint, tint, 12);
    return at;
}

/* One material of a piece at `np` places (its corners at all of them together below 65536) into its pass's list. */
static uint32_t build_run(const CutPiece *a, const CutGroup *g, const uint32_t *tex, const int *place, uint32_t np, float ps, uint32_t w)
{
    const float level = berri_level_scale();
    uint32_t arr[16] = { 0 }, i, k, v;
    int j, s;
    for (s = 0; s < 16; s++) {
        const uint32_t stride = g->fmt[s] >> 8, type = g->fmt[s] & 15u;
        uint32_t dst;
        if (!((g->fmt[s] >> 4) & 15u))
            continue;
        if (!(dst = take(g->nv * np * stride, 16)))
            return 0;
        arr[s] = dst & 0x0FFFFFFFu;
        for (k = 0; k < np; k++) {
            const CutLine *p = &s_pl[place[k]];
            float turn[9];
            cut_turn(p, turn);
            to_guest(dst + k * g->nv * stride, g->attr[s], (size_t)g->nv * stride);
            if (s == g->col && g->light < 0 && !strncmp(p->mat, "block:", 6))       /* a block's light is in its corners when the material has no baked one */
                for (i = 0; i < g->nv * 4u; i++)
                    if ((i & 3u) != 3u)
                        MEM8(dst + k * g->nv * stride + i) = (uint8_t)fminf(255.0f, (float)g->attr[s][i] * p->tint[i & 3u]);
            for (i = 0; i < g->nv && (s == g->pos || (type == 6u && stride == 4u)); i++) {
                const uint32_t at = dst + (k * g->nv + i) * stride;
                float f[3], r[3];
                if (s != g->pos) {
                    MEM32(at) = nrm_turn(MEM32(at), turn);
                    continue;
                }
                cut_corner(a, g, i, f, NULL, NULL);
                cut_stand(p, a, f, r);
                for (j = 0; j < 3; j++)
                    MEM16(at + 2u * (uint32_t)j) = (uint16_t)(int16_t)lroundf(fmaxf(-32767.0f, fminf(32767.0f, r[j] / (ps * level))));
            }
        }
    }
    for (s = 0; s < 16; s++)
        if (!arr[s])
            arr[s] = arr[g->pos];
    to_guest(w, g->w, (size_t)g->nw * 4u);
    to_guest(w + g->arr_at * 4u, arr, 64);
    if (g->ps_at)
        MEMF(w + g->ps_at * 4u) = ps;
    for (j = 0; j < g->ntex; j++)
        MEM32(w + g->tex[j].at * 4u) = tex[j] & 0x0FFFFFFFu;
    w += g->nw * 4u;
    MEM32(w) = 0x000417FCu;
    MEM32(w + 4) = 5;
    w += 8;
    for (k = 0; k < np; k++) {
        const uint32_t add = k * g->nv, from = w;
        uint32_t at = 0;
        while (at < g->nidx) {                      /* whole triangles, an even number of corners a command */
            uint32_t m = g->nidx - at > 4092u ? 4092u : g->nidx - at, x;
            const uint32_t pairs = m / 2u;
            if (pairs) {
                MEM32(w) = 0x40000000u | pairs << 18 | 0x1800u;
                w += 4;
            }
            for (x = 0; x < pairs; x++, at += 2, w += 4)
                MEM32(w) = (g->idx[at] + add) | (g->idx[at + 1] + add) << 16;
            if (m & 1u) {
                MEM32(w) = 0x00041808u;
                v = g->idx[at++] + add;
                MEM32(w + 4) = v;
                w += 8;
            }
        }
        own_add(place[k], from, w - from);
    }
    MEM32(w) = 0x000417FCu;
    MEM32(w + 4) = 0;
    return w + 8;
}

/* The lines of the same piece in the same light as line i, from i on: they are built together. 0 = line i isn't the first. */
static int together(int i, int *place)
{
    int j, n = 0;
    for (j = 0; j < s_npl; j++)
        if (s_fits[j] && s_got[j] == s_got[i] && !memcmp(s_pl[j].tint, s_pl[i].tint, sizeof s_pl[i].tint)) {
            if (j < i)
                return 0;
            place[n++] = j;
        }
    return n;
}

void berri_asset_place(void)
{
    static int place[CUT_PLACES_MAX];
    uint32_t list[2] = { 0, 0 }, at[2], size[2] = { 0, 0 }, none = 0, tris = 0, solid = 0, total = 0, have = 0;
    float far_ = 0.0f, ps;
    int i, j, k, m, n, slot, stood = 0, kinds = 0;
    s_obj[0] = s_obj[1] = 0;
    for (i = 0; i < s_nblk; i++) {
        s_blk[i].used = 0;
        have += s_blk[i].size;
    }
    s_npic = s_full = 0;
    own_clear();
    for (i = 0; i < s_npl; i++) {
        if (!s_fits[i] || !s_got[i])
            continue;
        stood++;
        solid += (uint32_t)s_got[i]->nht;
        for (k = 0; k < 3; k++)
            far_ = fmaxf(far_, fabsf(s_pl[i].p[k]) + s_pl[i].scale * (s_got[i]->hi[k] - s_got[i]->lo[k]));
        if (!(n = together(i, place)))
            continue;
        kinds++;
        for (k = 0; k < s_got[i]->ng; k++) {
            const CutGroup *g = &s_got[i]->g[k];
            const uint32_t fit = 65535u / g->nv, runs = ((uint32_t)n + fit - 1u) / fit;
            size[g->slot] += runs * (g->nw + 4u) * 4u + (uint32_t)n * (g->nidx * 2u + (g->nidx / 4092u + 1u) * 16u);
            for (m = 0; m < g->ntex; m++)
                none |= g->tex[m].tex < 0;
        }
    }
    if (!stood)
        return;
    if (s_need > have)
        block_add(s_need - have);
    find_lists();
    for (slot = 0; slot < 2; slot++)
        at[slot] = list[slot] = size[slot] ? take(size[slot] + 64u, 64) : 0;
    if (none && (none = take(65536, 128)) != 0)     /* an empty picture, for one the game makes while it runs (a reflection) */
        memset((void *)XBOX_PTR(none), 0, 65536);
    far_ /= berri_level_scale();                    /* the positions as fine as this level's size allows */
    ps = far_ < 8191.0f ? 0.25f : far_ < 16383.0f ? 0.5f : 1.0f;
    for (i = 0; i < s_npl && !s_full; i++) {
        const CutPiece *a = s_got[i];
        if (!a || !s_fits[i] || !(n = together(i, place)))
            continue;
        for (k = 0; k < a->ng && !s_full; k++) {
            const CutGroup *g = &a->g[k];
            const int fit = (int)(65535u / g->nv);
            uint32_t tex[8];
            for (m = 0; m < g->ntex; m++)
                tex[m] = g->tex[m].tex < 0 ? none : picture(a, g->tex[m].tex, s_pl[i].tint);
            for (j = 0; j < n && !s_full; j += fit) {
                const uint32_t w = build_run(a, g, tex, place + j, (uint32_t)(n - j < fit ? n - j : fit), g->ps_at ? ps : g->ps, at[g->slot]);
                if (w)
                    at[g->slot] = w;
            }
            tris += g->nidx / 3u * (uint32_t)n;
        }
    }
    for (slot = 0; slot < 2 && !s_full; slot++) {
        const uint32_t own = s_list[slot] ? MEM32(s_list[slot] + 0x30u + 4u * (uint32_t)slot) : 0;
        uint32_t o;
        if (at[slot] == list[slot] || !own || !(o = take(0x20, 16)))
            continue;
        MEM32(at[slot]) = 0;                        /* the jump back goes here at every run */
        MEM32(o) = MEM32(own);                      /* its kind, as the level's own list has it */
        MEM32(o + 4) = list[slot];
        MEM32(o + 8) = 0;
        MEM32(o + 0xC) = at[slot] + 4u - list[slot];
        MEM32(o + 0x10) = at[slot] + 4u - list[slot];
        s_obj[slot] = o;
    }
    s_runs[0] = s_runs[1] = 0;
    for (i = 0; i < s_nblk; i++)
        total += s_blk[i].used;
    if (s_full) {
        s_obj[0] = s_obj[1] = 0;
        fprintf(stderr, "[ASSET] no memory for the map's pieces of other levels (%u KB of the console's contiguous memory in use): none stand here\n",
                xbox_ContiguousAllocatedBytes() / 1024u);
        return;
    }
    fprintf(stderr, "[ASSET] %d of %d pieces of other levels stand here (%d kinds): %u triangles drawn, %u solid, %d pictures; %u KB of the %u a map may use"
            " (%u KB taken from the console's memory)\n", stood, s_npl, kinds, tris, solid, s_npic, total / 1024u, CUT_MEMORY_MAX / 1024u,
            xbox_ContiguousAllocatedBytes() / 1024u);
    fflush(stderr);
}

/* The walk of a static list starts (0x003F3410, its entry): the world's? Then ours plays first. */
void berri_asset_draw(uint32_t child, uint32_t mask)
{
    const int slot = (int)((mask >> 1) & 1u);
    uint32_t a, c, d, b, si, di, bp, sp;
    if (!s_obj[slot] || !child || MEM32(child + 0x1C) != s_list[slot])
        return;
    a = g_eax; c = g_ecx; d = g_edx; b = g_ebx; si = g_esi; di = g_edi; bp = g_ebp; sp = g_esp;
    g_esp -= 4; MEM32(g_esp) = 0;                   /* no fix-ups */
    g_esp -= 4; MEM32(g_esp) = s_obj[slot];
    g_esp -= 4; MEM32(g_esp) = 0;                   /* the return address, popped by its ret */
    sub_0053AE30();
    g_eax = a; g_ecx = c; g_edx = d; g_ebx = b; g_esi = si; g_edi = di; g_ebp = bp; g_esp = sp;
    if (!s_runs[slot]++)
        fprintf(stderr, "[ASSET] pass %d drawn (mask %X)\n", slot, mask);
}

/* ── What is solid ───────────────────────────────────────────────────────────────────────────────────────────────── */

/* What the pieces are made of: records of our own behind the level's list of surfaces (the collision object's +4 -> it, +8 u16 a
 * record's size, +0xA how many): kind and flags as in the piece's own level, the rest (+4, the light on who stands there) from
 * the ground under its foot. */
#define KINDS_MAX 256
static struct { uint32_t kind, light; } s_kind[KINDS_MAX];
static int s_nkind;
static uint32_t s_first;                        /* the number of our first one */

static int kind_number(uint32_t kind, uint32_t light)
{
    int i;
    for (i = 0; i < s_nkind; i++)
        if (s_kind[i].kind == kind && s_kind[i].light == light)
            return (int)s_first + i;
    if (s_nkind >= KINDS_MAX)
        return (int)s_first;
    s_kind[s_nkind].kind = kind;
    s_kind[s_nkind].light = light;
    return (int)s_first + s_nkind++;
}

/* The level's own list: where, how long, and the object that names it. */
static int kind_list(uint32_t *obj, uint32_t *list, uint32_t *size, uint32_t *n)
{
    const uint32_t res = MEM32(0x0076FE14u);
    if (!res || !(*obj = MEM32(res + 0x10u)))
        return 0;
    *list = MEM32(*obj + 4u);
    *size = MEM16(*obj + 8u);
    *n = MEM16(*obj + 0xAu);
    return *list && *size >= 8u && *n > 0u;
}

/* The second half of the record of the ground below a place (the highest that isn't above its foot by more than a step). */
static uint32_t light_under(const float *p, uint32_t list, uint32_t size, uint32_t n)
{
    uint32_t part[CMAP_PARTS_MAX], i, best = 0xFFFFFFFFu;
    const int np = cmap_level_parts(part, CMAP_PARTS_MAX);
    const float sc = berri_level_scale();
    float top = -1e9f;
    int j, k, c;
    for (j = 0; j < np; j++) {
        const uint32_t vtx = MEM32(part[j]), tri = MEM32(part[j] + 0x10u), nt = MEM32(part[j] + 0x14u);
        const float s = sc / (float)(1 << MEM8(part[j] + 5u));
        for (i = 0; i < nt; i++) {
            float q[3][3], d, a, b, y;
            for (k = 0; k < 3; k++)
                for (c = 0; c < 3; c++)
                    q[k][c] = (float)(int16_t)MEM16(vtx + MEM16(tri + i * 8u + 2u * (uint32_t)k) * 8u + 2u * (uint32_t)c) * s;
            d = (q[1][2] - q[2][2]) * (q[0][0] - q[2][0]) + (q[2][0] - q[1][0]) * (q[0][2] - q[2][2]);
            if (fabsf(d) < 1e-3f)
                continue;
            a = ((q[1][2] - q[2][2]) * (p[0] - q[2][0]) + (q[2][0] - q[1][0]) * (p[2] - q[2][2])) / d;
            b = ((q[2][2] - q[0][2]) * (p[0] - q[2][0]) + (q[0][0] - q[2][0]) * (p[2] - q[2][2])) / d;
            y = a * q[0][1] + b * q[1][1] + (1.0f - a - b) * q[2][1];
            if (a >= 0.0f && b >= 0.0f && a + b <= 1.0f && y <= p[1] + 50.0f && y > top && MEM16(tri + i * 8u + 6u) < n) {
                top = y;
                best = MEM16(tri + i * 8u + 6u);
            }
        }
    }
    return best == 0xFFFFFFFFu ? 0 : MEM32(list + best * size + 4u);
}

/* The game's own search tree for a part of the collision (read in its two walks, 0x003DBE40 and 0x003DD180): nodes of 12 bytes. A leaf: +0 bit 0, +2 how many,
 * +4 -> the numbers of its triangles. Else +0 bits 1-2 the axis it is cut along, bit 3 both halves' ends are given: +9 / +8 where the near half begins and
 * how far from the end it stops, +0xA / +0xB the far one's, in 255ths of the node's box; the near half is the next node, the far one +4 -> it. The near one's
 * begin and the far one's end also stand for the whole node. Without it (a leaf a part, hundreds of parts) each of the bots' looks and steps asked every part
 * of every piece: 94 pieces took a match with 15 bots from 85 to 60 pictures a second (2026-12-30). */
#define LEAF_MAX 8
static const float (*s_tbox)[6];                /* each triangle's box, while a tree is built */
static uint16_t *s_tnum;
static uint32_t s_node, s_nodes_end, s_numbers; /* the next node; where the numbers lie in the game */
static int s_axis;

static int by_middle(const void *a, const void *b)
{
    const float *x = s_tbox[*(const uint16_t *)a], *y = s_tbox[*(const uint16_t *)b];
    const float d = x[s_axis] + x[s_axis + 3] - y[s_axis] - y[s_axis + 3];
    return d < 0 ? -1 : d > 0 ? 1 : (int)*(const uint16_t *)a - (int)*(const uint16_t *)b;
}

static uint32_t cut_byte(float away, float size)    /* 255ths, never too many */
{
    const float v = floorf((away - 1.0f) / size * 255.0f - 0.01f);
    return v <= 0.0f ? 0u : v >= 255.0f ? 255u : (uint32_t)v;
}

static int tree_make(int from, int to, const float *lo, const float *hi)
{
    const uint32_t me = s_node;
    float a[2][6], lo2[3], hi2[3], size;
    uint32_t b8, b9, ba, bb;
    int i, k, c, mid = (from + to) / 2;
    if (me + 12u > s_nodes_end)
        return 0;
    s_node += 12u;
    for (k = 0; k < 2; k++)
        for (c = 0; c < 6; c++)
            a[k][c] = c < 3 ? 1e30f : -1e30f;
    for (i = from; i < to; i++)                 /* a[0]: the middles' box */
        for (c = 0; c < 3; c++) {
            const float *q = s_tbox[s_tnum[i]], m = (q[c] + q[c + 3]) * 0.5f;
            a[0][c] = fminf(a[0][c], m);
            a[0][c + 3] = fmaxf(a[0][c + 3], m);
        }
    for (s_axis = 0, c = 1; c < 3; c++)
        if (a[0][c + 3] - a[0][c] > a[0][s_axis + 3] - a[0][s_axis])
            s_axis = c;
    size = hi[s_axis] - lo[s_axis];
    if (to - from <= LEAF_MAX || size < 4.0f) {
        MEM16(me) = 1;
        MEM16(me + 2u) = (uint16_t)(to - from);
        MEM32(me + 4u) = s_numbers + 2u * (uint32_t)from;
        MEM32(me + 8u) = 0;
        return 1;
    }
    qsort(s_tnum + from, (size_t)(to - from), sizeof *s_tnum, by_middle);
    c = s_axis;
    for (k = 0; k < 2; k++) {
        a[k][0] = 1e30f;
        a[k][1] = -1e30f;
        for (i = k ? mid : from; i < (k ? to : mid); i++) {
            a[k][0] = fminf(a[k][0], s_tbox[s_tnum[i]][c]);
            a[k][1] = fmaxf(a[k][1], s_tbox[s_tnum[i]][c + 3]);
        }
    }
    b9 = cut_byte(fminf(a[0][0], a[1][0]) - lo[c], size);
    b8 = cut_byte(hi[c] - a[0][1], size);
    ba = cut_byte(a[1][0] - lo[c], size);
    bb = cut_byte(hi[c] - fmaxf(a[0][1], a[1][1]), size);
    MEM16(me) = (uint16_t)(c << 1 | 8);
    MEM16(me + 2u) = 0;
    MEM32(me + 8u) = b8 | b9 << 8 | ba << 16 | bb << 24;
    size *= 0.003921569f;
    memcpy(lo2, lo, sizeof lo2);
    memcpy(hi2, hi, sizeof hi2);
    lo2[c] = lo[c] + (float)b9 * size;
    hi2[c] = hi[c] - (float)b8 * size;
    if (!tree_make(from, mid, lo2, hi2))
        return 0;
    MEM32(me + 4u) = s_node;
    lo2[c] = lo[c] + (float)ba * size;
    hi2[c] = hi[c] - (float)bb * size;
    return tree_make(mid, to, lo2, hi2);
}

/* A piece that never goes away is part of the one tree: in a match all but those of Attack and Defend's goals (a single-player map's come and go by its
 * own rules, and there are no bots). */
static int stays(int i)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_ASSET_TREE");    /* 0: a part a leaf, as before (A/B) */
        on = !(e && *e == '0');
    }
    return on && MEM8(0x007819D5u) && !s_gate[i] && !s_after[i];
}

/* Every place's parts join the level's collision mesh (+0x18 how many parts, +0x1C -> them, 0x4C bytes each: +0 corners s16 x y z
 * and one more, +5 the shift of their fixed point, +0x10 triangles u16 x 3 and the surface, +0x14 how many, +0x18 a tree, here one
 * leaf, +0x1C on two boxes). The game's queries walk every part whose box they touch. */
void berri_asset_hits(uint32_t mesh)
{
    uint32_t cnt = MEM32(mesh + 0x18), old = MEM32(mesh + 0x1C), arr, e, first, nparts = 0;
    const int shift = MEM8(old + 5);
    const float unit = 1.0f / (float)(1 << shift), inv = (float)(1 << shift) / berri_level_scale();
    uint32_t obj = 0, list = 0, size = 0, nlist = 0;
    const int own = kind_list(&obj, &list, &size, &nlist);
    int i, k, c, part, onev = 0, onet = 0;
    uint32_t vone = 0, tone = 0, nv1 = 0, nt1 = 0;      /* the one part's corners and triangles, and how many are in */
    if (s_full || !s_npl)
        return;
    for (i = 0; i < s_npl; i++)
        if (s_fits[i] && s_got[i] && stays(i) && onev + s_got[i]->nhv < 65000 && onet + s_got[i]->nht < 65000) {
            onev += s_got[i]->nhv;
            onet += s_got[i]->nht;
        }
    if (onet && (!(vone = take((uint32_t)onev * 8u, 16)) || !(tone = take((uint32_t)onet * 8u, 16))))
        return;
    s_nkind = 0;
    s_first = nlist;
    for (i = 0; i < s_npl; i++)
        if (s_fits[i] && s_got[i])
            nparts += (uint32_t)s_got[i]->nparts;
    if (!nparts || !(arr = take((cnt + nparts + 1u) * 0x4Cu, 16)) || !(first = take(256u * 2u, 4))) {
        if (nparts)
            fprintf(stderr, "[ASSET] no memory for the pieces' solid parts: you can walk through them\n");
        return;
    }
    for (i = 0; i < 256; i++)
        MEM16(first + 2u * (uint32_t)i) = (uint16_t)i;      /* a leaf's list: all of its part's triangles */
    memcpy((void *)XBOX_PTR(arr), (const void *)XBOX_PTR(old), cnt * 0x4Cu);
    e = arr + cnt * 0x4Cu;
    for (i = 0; i < s_npl && !s_full; i++) {
        const CutPiece *a = s_fits[i] ? s_got[i] : NULL;
        uint32_t vs, ts, ls = 0, light, kind = 0;
        int number = -1, one;
        if (!a || !a->nparts)
            continue;
        light = own && s_pl[i].surface < 0 ? light_under(s_pl[i].p, list, size, nlist) : 0;
        one = stays(i) && nv1 + (uint32_t)a->nhv <= (uint32_t)onev && nt1 + (uint32_t)a->nht <= (uint32_t)onet;
        vs = one ? vone + nv1 * 8u : take((uint32_t)a->nhv * 8u, 16);
        ts = one ? tone + nt1 * 8u : take((uint32_t)a->nht * 8u, 16);
        if (!one)
            ls = take((uint32_t)a->nparts * 12u, 4);
        if (!vs || !ts || (!one && !ls))
            break;
        for (k = 0; k < a->nhv; k++) {
            float r[3];
            cut_stand(&s_pl[i], a, a->hv[k], r);
            for (c = 0; c < 3; c++)
                MEM16(vs + 8u * (uint32_t)k + 2u * (uint32_t)c) = (uint16_t)(int16_t)lroundf(fmaxf(-32767.0f, fminf(32767.0f, r[c] * inv)));
            MEM16(vs + 8u * (uint32_t)k + 6u) = 0;
        }
        for (part = 0; part < a->nparts; part++) {
            const int from = a->part[part], n = a->part[part + 1] - from;
            float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
            for (k = from; k < from + n; k++) {
                const uint32_t t = ts + 8u * (uint32_t)k;
                int q;
                for (q = 0; q < 3; q++) {
                    MEM16(t + 2u * (uint32_t)q) = (uint16_t)(a->ht[k][q] + (one ? nv1 : 0u));
                    for (c = 0; c < 3; c++) {
                        const float v = (float)(int16_t)MEM16(vs + 8u * a->ht[k][q] + 2u * (uint32_t)c) * unit;
                        lo[c] = fminf(lo[c], v);
                        hi[c] = fmaxf(hi[c], v);
                    }
                }
                if (own && s_pl[i].surface < 0 && (number < 0 || a->hk[k] != kind))
                    number = kind_number(kind = a->hk[k], light);
                MEM16(t + 6) = (uint16_t)(s_pl[i].surface >= 0 ? s_pl[i].surface : number >= 0 ? number : 0);
            }
            if (one)
                continue;
            MEM16(ls) = 1;                          /* a leaf */
            MEM16(ls + 2) = (uint16_t)n;
            MEM32(ls + 4) = first;
            MEM32(ls + 8) = 0;
            memcpy((void *)XBOX_PTR(e), (const void *)XBOX_PTR(old), 0x4C);
            MEM32(e) = vs;
            MEM32(e + 0x10) = ts + 8u * (uint32_t)from;
            MEM32(e + 0x14) = (uint32_t)n;
            MEM32(e + 0x18) = ls;
            for (k = 0; k < 3; k++) {
                MEMF(e + 0x1Cu + 4u * (uint32_t)k) = MEMF(e + 0x34u + 4u * (uint32_t)k) = lo[k] - 1.0f;
                MEMF(e + 0x28u + 4u * (uint32_t)k) = MEMF(e + 0x40u + 4u * (uint32_t)k) = hi[k] + 1.0f;
            }
            own_add(i, e + 0x14u, 4u);              /* its number of triangles, its leaf's list, its two boxes */
            own_add(i, ls + 2u, 2u);
            own_add(i, e + 0x1Cu, 0x30u);
            e += 0x4Cu;
            cnt++;
            ls += 12u;
        }
        if (one) {
            nv1 += (uint32_t)a->nhv;
            nt1 += (uint32_t)a->nht;
        }
    }
    if (nt1) {                                      /* the one part of all that stays, with the tree over it */
        float (*box)[6] = (float (*)[6])malloc(nt1 * sizeof *box), lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
        uint16_t *num = (uint16_t *)malloc(nt1 * sizeof *num);
        const uint32_t room = (nt1 / 2u + 8u) * 12u, nodes = take(room, 4), list1 = take(nt1 * 2u, 4);
        uint32_t j;
        int good = box && num && nodes && list1;
        for (j = 0; good && j < nt1; j++) {
            num[j] = (uint16_t)j;
            for (c = 0; c < 6; c++)
                box[j][c] = c < 3 ? 1e9f : -1e9f;
            for (k = 0; k < 3; k++)
                for (c = 0; c < 3; c++) {
                    const float v = (float)(int16_t)MEM16(vone + 8u * MEM16(tone + 8u * j + 2u * (uint32_t)k) + 2u * (uint32_t)c) * unit;
                    box[j][c] = fminf(box[j][c], v);
                    box[j][c + 3] = fmaxf(box[j][c + 3], v);
                    lo[c] = fminf(lo[c], v - 2.0f);
                    hi[c] = fmaxf(hi[c], v + 2.0f);
                }
        }
        if (good) {
            s_tbox = (const float (*)[6])box;
            s_tnum = num;
            s_node = nodes;
            s_nodes_end = nodes + room;
            s_numbers = list1;
            good = tree_make(0, (int)nt1, lo, hi);
        }
        if (good) {
            to_guest(list1, num, nt1 * 2u);
            memcpy((void *)XBOX_PTR(e), (const void *)XBOX_PTR(old), 0x4C);
            MEM32(e) = vone;
            MEM32(e + 0x10) = tone;
            MEM32(e + 0x14) = nt1;
            MEM32(e + 0x18) = nodes;
            for (k = 0; k < 3; k++) {
                MEMF(e + 0x1Cu + 4u * (uint32_t)k) = MEMF(e + 0x34u + 4u * (uint32_t)k) = lo[k];
                MEMF(e + 0x28u + 4u * (uint32_t)k) = MEMF(e + 0x40u + 4u * (uint32_t)k) = hi[k];
            }
            cnt++;
            fprintf(stderr, "[ASSET] one search tree over %u solid triangles: %u nodes\n", nt1, (s_node - nodes) / 12u);
        } else {
            fprintf(stderr, "[ASSET] no memory for the solid parts' search tree: you can walk through the pieces\n");
        }
        free(box);
        free(num);
    }
    if (i < s_npl)
        fprintf(stderr, "[ASSET] no memory for the solid parts of pieces %d to %d: you can walk through them\n", i + 1, s_npl);
    if (s_nkind) {
        const uint32_t to = take((nlist + (uint32_t)s_nkind) * size, 16);
        if (to) {
            memcpy((void *)XBOX_PTR(to), (const void *)XBOX_PTR(list), nlist * size);
            for (i = 0; i < s_nkind; i++) {
                memset((void *)XBOX_PTR(to + (nlist + (uint32_t)i) * size), 0, size);
                MEM32(to + (nlist + (uint32_t)i) * size) = s_kind[i].kind;
                MEM32(to + (nlist + (uint32_t)i) * size + 4u) = s_kind[i].light;
            }
            MEM32(obj + 4u) = to;
            MEM16(obj + 0xAu) = (uint16_t)(nlist + (uint32_t)s_nkind);
            fprintf(stderr, "[ASSET] %d kinds of surface added to the level's %u\n", s_nkind, nlist);
        } else {
            fprintf(stderr, "[ASSET] no memory for the pieces' surfaces: you can walk through them\n");
            return;
        }
    }
    cmap_parts_adding(MEM32(mesh + 0x18));
    MEM32(mesh + 0x1C) = arr;
    MEM32(mesh + 0x18) = cnt;
    s_gates_at = -1;
    berri_asset_gates(99);
}
