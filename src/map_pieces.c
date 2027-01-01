/*
 * What a custom map changes in its level's world (to-do 444; docs/berri-exe.md 5.3): pieces drawn elsewhere, hidden or cut,
 * their collision, and pieces of other levels (berri_asset.c). The lines of the map's text it reads (world units; a box is
 * x0 y0 z0 x1 y1 z1, a triangle is chosen when all three corners are inside it):
 *   m a b c d e f g h i j k l   the transform for what follows: x' = ax+by+cz+d ...
 *   caps 1 | caps 0             cut ends covered for the draws that follow
 *   clip <n> <a b c d> x n      clip planes for what follows: only what has a x + b y + c z + d >= 0 for every plane; clip 0 ends
 *   draw <piece hex> <box>      copy the piece's triangles in the box, transformed
 *   hide <piece hex> <box>      stop drawing them
 *   hits <box> [min [max]]      copy collision triangles in the box, transformed
 *   nohits <box> [min [max]]    remove them (min, max: their longest edge)
 *   asset, levelpart            berri_asset.c
 * custom_maps.c reads everything else.
 *
 * Nothing here holds game data: a line says what to take from the level the player has loaded. A world piece is NOP slot,
 * BEGIN_END(strip), index words, BEGIN_END(0) in the buffer of the ndStaticPushBuffer above it. Its indices are read once,
 * into a cache, before any change.
 *   draw: the closing BEGIN_END(0) becomes a JUMP to a block of ours that ends the strip, points the vertex arrays at our
 *         transformed copies, draws them as a triangle list, puts the arrays back and goes on (to an earlier block's work, or
 *         home). So the copy has the piece's material.
 *   hide: the opening BEGIN_END(strip) becomes a JUMP to a triangle list of what stays; it jumps to the closing word.
 * hits adds one sub-mesh to the level's mesh node: its own vertices, triangles and a tree of one leaf; the game's queries walk
 * every sub-mesh.
 *
 * Moved out of the Berri Editor's src/berri_edit.c (2026-12-31), which uses the same code through map_pieces_int.h and three
 * hooks that stay NULL without it.
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"

#include "map_files.h"
#include "asset_cut.h"
#include "berri_asset.h"
#include "custom_maps.h"
#include "map_pieces.h"
#include "map_pieces_int.h"

extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);

void (*mpc_log)(uint8_t kind, int pc, uint32_t a, uint32_t oldv, uint32_t newv);
void (*mpc_ed_op)(uint32_t sg, const Op *o);
void (*mpc_ed_applied)(void);

static void recipe_tris(void (*cb)(void *, const float *), void *ctx);
static int recipe_tri_gone(const float *q);
static int s_tris_inside;

static void j_add(uint8_t kind, int pc, uint32_t a, uint32_t oldv, uint32_t newv)
{
    if (mpc_log)
        mpc_log(kind, pc, a, oldv, newv);
}

const float mpc_identity[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };

Op mpc_ops[MAX_OPS];
int mpc_nops, mpc_level = -1;
uint32_t mpc_block, mpc_used;
int mpc_block_ready(void)
{
    if (!mpc_block)
        mpc_block = xbox_ContiguousAlloc(BLOCK_BYTES, 4096);
    if (!mpc_block)
        fprintf(stderr, "[BERRI] no memory for a block\n");
    return mpc_block != 0;
}

uint32_t mpc_b_alloc(uint32_t n, uint32_t align)
{
    uint32_t a = (mpc_used + align - 1) & ~(align - 1);
    if (a + n > BLOCK_BYTES) {
        fprintf(stderr, "[BERRI] block full\n");
        return 0;
    }
    mpc_used = a + n;
    return mpc_block + a;
}

/* The world changes of the custom map that loads (custom_maps.c reads everything else of its text): draw, hide, hits,
 * nohits with their m, clip and caps (docs/berri-exe.md 5.3, the Berri Editor's world pieces). */
static void load_custom_map(void)
{
    const char *path = cmap_armed_path();
    float m[12], clip[CLIP_MAX][4];
    int nclip = 0, caps = 0, n = 0, pieces = 0;
    char line[CUT_LINE_MAX], kw[16], world[40] = "";
    MapText t;
    if (!path || !map_text_open(&t, path))
        return;
    memcpy(m, mpc_identity, sizeof m);
    while (map_text_gets(line, sizeof line, &t) && mpc_nops < MAX_OPS) {
        Op *o = &mpc_ops[mpc_nops];
        float *b = o->box;
        if (sscanf(line, "%15s", kw) != 1)
            continue;
        if (!strcmp(kw, "in")) {            /* only in some modes (the editor's Modes ticks): all of a piece's lines say so */
            const char *r = cmap_in_mode(line, kw);
            if (!r)
                continue;
            memmove(line, r, strlen(r) + 1);
        }
        if (!strcmp(kw, "level")) {
            sscanf(line, "%*s %x", (unsigned *)&mpc_level);
            continue;
        }
        if (!strcmp(kw, "caps")) {
            sscanf(line, "%*s %d", &caps);
            continue;
        }
        if (!strcmp(kw, "m")) {
            sscanf(line, "%*s %f %f %f %f %f %f %f %f %f %f %f %f", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &m[6], &m[7],
                   &m[8], &m[9], &m[10], &m[11]);
            continue;
        }
        if (!strcmp(kw, "clip")) {
            char *w = strtok(line, " \t\r\n");
            int k = 0, want = (w = strtok(NULL, " \t\r\n")) ? atoi(w) : 0;
            if (want > CLIP_MAX)
                want = CLIP_MAX;
            while (k < want * 4 && (w = strtok(NULL, " \t\r\n")) != NULL) {
                clip[k / 4][k % 4] = (float)atof(w);
                k++;
            }
            nclip = k / 4;
            continue;
        }
        if (!strcmp(kw, "draw") || !strcmp(kw, "hide")) {
            if (sscanf(line, "%*s %x %f %f %f %f %f %f", &o->piece, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 7)
                continue;
            o->kind = kw[0] == 'd' ? OP_DRAW : OP_HIDE;
        } else if (!strcmp(kw, "hits") || !strcmp(kw, "nohits")) {
            if (sscanf(line, "%*s %f %f %f %f %f %f", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6)
                continue;
            o->minlen = 0.0f;
            o->maxlen = 1e9f;
            sscanf(line, "%*s %*f %*f %*f %*f %*f %*f %f %f", &o->minlen, &o->maxlen);
            o->kind = kw[0] == 'h' ? OP_HITS : OP_NOHITS;
        } else if (!strcmp(kw, "world")) {
            sscanf(line, "%*s %39s", world);
            continue;
        } else if (!strcmp(kw, "asset") || !strcmp(kw, "levelpart")) {      /* a piece of another level: berri_asset.c keeps the lines itself; what is solid of a model that stands still */
            if (!(kw[0] == 'a' ? berri_asset_line(line) : berri_asset_part(line, world, cmap_big())) || pieces++)
                continue;
            o->kind = OP_ASSET;
        } else {
            continue;
        }
        memcpy(o->m, m, sizeof m);
        memcpy(o->clip, clip, sizeof clip);
        o->nclip = nclip;
        o->caps = caps;
        mpc_nops++;
        n++;
    }
    map_text_close(&t);
    berri_asset_ready();
    if (n)
        fprintf(stderr, "[BERRI] the custom map changes the world: %d lines\n", n + (pieces ? pieces - 1 : 0));
}

static int in_box(const float *b, const float *p)
{
    return p[0] >= b[0] && p[1] >= b[1] && p[2] >= b[2]
        && p[0] <= b[3] && p[1] <= b[4] && p[2] <= b[5];
}

void mpc_xform(const float *m, const float *p, float *q)
{
    q[0] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
    q[1] = m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7];
    q[2] = m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11];
}

int16_t mpc_s16_of(float v)
{
    long r = lroundf(v);
    return (int16_t)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
}

void mpc_w32(uint32_t a, uint32_t v)
{
    j_add(J_W32, -1, a, MEM32(a), v);
    MEM32(a) = v;
}

static void w16(uint32_t a, uint32_t v)
{
    j_add(J_W16, -1, a, MEM16(a), v & 0xFFFFu);
    MEM16(a) = (uint16_t)v;
}

/* ── The piece cache: a piece's indices, read before anything changes them ─── */


Piece *mpc_pc;
int mpc_npc;
int mpc_all_read;

static void cache_clear(void)
{
    int i;
    for (i = 0; i < mpc_npc; i++) {
        free(mpc_pc[i].idx);
        free(mpc_pc[i].hid);
        free(mpc_pc[i].sel);
        free(mpc_pc[i].tf);
    }
    mpc_npc = 0;
    mpc_all_read = 0;
}

/* A static push buffer's data: it has two slots, one per pass of the walk ([0x0081BD24] bit 1;
 * +0x30 / +0x34 the D3DPushBuffer objects, +0x38 / +0x3C their data, +0x40 / +0x44 sizes); a
 * buffer fills one of them. Night 5: the Windmill's second-pass buffers (its see-through leaves
 * among them) sit in slot 1, which nothing here read before. HauntedHouse, BarnOutside and Canyon have one buffer
 * for all, both slots filled (2026-12-21: read from slot 0, their see-through pieces, 201 in the house, had "no strip"):
 * a piece's flags (+6) say its pass, bit 0 the first, bit 1 the second. */
int mpc_piece_slot(uint32_t node)
{
    return (MEM16(node + 6) & 3u) == 2u;
}

uint32_t mpc_spb_data(uint32_t spb, int slot)
{
    const uint32_t d = MEM32(spb + 0x38 + 4u * (uint32_t)slot);
    return d ? d : MEM32(spb + 0x38 + 4u * (uint32_t)!slot);
}

int mpc_node_is(uint32_t node, const char *name)
{
    uint32_t s = MEM32(node);
    return s && !strcmp((const char *)XBOX_PTR(s), name);
}

/* The vertex arrays in force at a place in a static buffer: the last method 0x1720 x16 and
 * 0x1760 x16 before it (one buffer can hold several vertex buffers). The walk is linear: a jump
 * word here is a slot of 8 bytes (the game's visibility jumps, and our splices). */
int mpc_pb_arrays(uint32_t pb, uint32_t upto, uint32_t *arr, uint32_t *fmt)
{
    uint32_t va = pb;
    int got = 0;

    while (va < upto) {
        uint32_t w = MEM32(va), m, c, i;
        if ((w & 3u) == 1u) {
            va += 8;
            continue;
        }
        if (w & 0x00030003u)
            return 0;
        m = w & 0x1FFCu;
        c = (w >> 18) & 0x7FFu;
        if (m == 0x1720u && c == 16u) {
            for (i = 0; i < 16; i++)
                arr[i] = MEM32(va + 4 + i * 4);
            got |= 1;
        } else if (m == 0x1760u && c == 16u) {
            for (i = 0; i < 16; i++)
                fmt[i] = MEM32(va + 4 + i * 4);
            got |= 2;
        }
        va += 4 + c * 4;
    }
    return got == 3;
}

/* An ndVertexBuffer2's streams (night 5): +0x30 -> { count, then records of 7 words: name ("v:position",
 * "v:normal", "v:colour0", "v:tex0", "v:tex1"), 1, the array's address, ?, its GPU address, its size in
 * bytes, ? }. Read live in the Windmill: the opaque pass sets the arrays from these (slot by name:
 * position 0, normal 1, colour0 2, tex0 3, tex1 4 there). Returns the count of records read. */
#define VB_RECS 8
static int vb_streams(uint32_t vb, char names[VB_RECS][16], uint32_t *addr)
{
    uint32_t t = MEM32(vb + 0x30);
    int i, n = 0;
    if (!t || t >= 0x04000000u)
        return 0;
    for (i = 0; i < VB_RECS; i++) {
        uint32_t r = t + 4u + (uint32_t)i * 28u, nm = MEM32(r);
        if (nm < 0x10000u || nm >= 0x04000000u)
            break;
        snprintf(names[i], 16, "%s", (const char *)XBOX_PTR(nm));
        if (strncmp(names[i], "v:", 2))
            break;
        addr[i] = MEM32(r + 8);
        n++;
    }
    return n;
}

static uint32_t vb_of(uint32_t node)
{
    int h;
    for (h = 0; h < 8 && node && !mpc_node_is(node, "ndVertexBuffer2"); h++)
        node = MEM32(node + 0x1C);
    return h < 8 ? node : 0;
}

/* An ndVertexBuffer2's declaration (night 5, read live in the Windmill): +0x34 -> { table, record
 * count, ... }; the table: five words, then a byte per record = its array slot (+0x14), a byte per
 * record = its stride (+0x1C), then a word per record = its format, size << 4 | type (+0x24). The
 * slot follows the record's order, not its name: the field and the Windmill's ground have position
 * in slot 0, the Windmill's leaves have tex0 there and position in slot 1. Fills arr / fmt as the
 * game's 0x1720 / 0x1760 words would be (unused slots: format 0x402, as the game writes them) and
 * returns the slot of v:position, or -1 when the table doesn't read. */
static int vb_decl(uint32_t vb, uint32_t *arr, uint32_t *fmt)
{
    char names[VB_RECS][16];
    uint32_t addr[VB_RECS], d = MEM32(vb + 0x34), tab, nrec;
    int n, i, ps = -1;
    if (!d || d >= 0x04000000u || (n = vb_streams(vb, names, addr)) <= 0)
        return -1;
    tab = MEM32(d);
    nrec = MEM32(d + 4);
    if (!tab || tab >= 0x04000000u || nrec != (uint32_t)n || nrec > 16u)
        return -1;
    for (i = 0; i < 16; i++) {
        arr[i] = addr[0];
        fmt[i] = 0x402u;
    }
    for (i = 0; i < n; i++) {
        uint32_t slot = MEM8(tab + 0x14u + (uint32_t)i), stride = MEM8(tab + 0x1Cu + (uint32_t)i);
        uint32_t f = MEM32(tab + 0x24u + (uint32_t)i * 4u);
        if (slot > 15u || f > 0xFFu)
            return -1;
        arr[slot] = addr[i];
        fmt[slot] = stride << 8 | f;
        if (!strcmp(names[i], "v:position"))
            ps = (int)slot;
    }
    return ps;
}

/* A piece whose buffer sets no arrays (the second pass: the Windmill's leaves): its arrays from its
 * vertex buffer's declaration. 1 when it read. */
static int arrays_from_vb(uint32_t node, uint32_t sg, uint32_t *arr, uint32_t *fmt, uint32_t *from)
{
    uint32_t vb = vb_of(MEM32(node + 0x1C));
    (void)sg;
    *from = vb;
    return vb && vb_decl(vb, arr, fmt) >= 0;
}

/* The piece's Piece, read on first use. quiet: a scan of every piece, not a recipe's choice. */
Piece *mpc_piece_get(uint32_t sg, uint32_t off, int quiet)
{
    uint32_t node = sg + off, spb = node, va, end, cap = 0;
    Piece *p;
    int hops, i, side = 0, slot;
    /* Where each strip starts and ends in idx: a piece can hold several, and each restarts the
     * winding (night 4: the fence copy's rails lost their near faces when they were read as one). */
    static uint32_t s_ss[4096], s_se[4096];
    static uint8_t s_sl[4096];              /* night 5: 1 = that run is a triangle list */
    int ns = 0, open = 0;
    uint32_t seg_prim = 0;

    for (i = 0; i < mpc_npc; i++)
        if (mpc_pc[i].off == off)
            return &mpc_pc[i];
    if (!mpc_pc)
        mpc_pc = (Piece *)calloc(MAX_PIECES, sizeof(Piece));
    if (mpc_npc >= MAX_PIECES)
        return NULL;
    if (!mpc_node_is(node, "ndBGPushBuffer")) {
        if (!quiet)
            fprintf(stderr, "[BERRI] %X is not a world piece\n", off);
        return NULL;
    }
    slot = mpc_piece_slot(node);
    for (hops = 0; hops < 8 && !mpc_node_is(spb, "ndStaticPushBuffer"); hops++) {
        spb = MEM32(spb + 0x1C);
        if (!spb)
            break;
    }
    if (hops == 8 || !spb) {
        /* Night 5: a piece can sit beside its buffer: the Windmill's leaves are children of an
         * ndShaderParam2WithVisibility whose other child is the ndStaticPushBuffer holding their
         * commands. Look among each ancestor's children for one whose data reaches the piece's end. */
        uint32_t up = MEM32(node + 0x1C), need = MEM32(node + 0x74);
        int h2;
        spb = 0;
        for (h2 = 0; h2 < 8 && up && !spb; h2++, up = MEM32(up + 0x1C)) {
            uint32_t ch = MEM32(up + 0x14);
            int n2 = 0;
            for (; ch && n2 < 256 && !spb; ch = MEM32(ch + 0x18), n2++) {
                uint32_t sz;
                if (!mpc_node_is(ch, "ndStaticPushBuffer"))
                    continue;
                sz = MEM32(ch + 0x40 + 4u * (uint32_t)(MEM32(ch + 0x38 + 4u * (uint32_t)slot) ? slot : !slot));
                if (mpc_spb_data(ch, slot) && need <= sz)
                    spb = ch;
            }
        }
        if (spb)
            hops = 0;
        side = spb != 0;
    }
    if (hops == 8 || !spb) {
        if (!quiet)
            fprintf(stderr, "[BERRI] %X: no static push buffer above it\n", off);
        return NULL;
    }
    p = &mpc_pc[mpc_npc];
    memset(p, 0, sizeof *p);
    p->off = off;
    p->spb = spb;
    p->spb_side = side;
    p->slot = slot;
    p->pb = mpc_spb_data(spb, slot);
    if (p->pb && !mpc_pb_arrays(p->pb, p->pb + MEM32(node + 0x70), p->arr, p->fmt)) {
        /* Night 5: a buffer of the second pass (the Windmill's leaves) sets no arrays: its pieces
         * use their ndVertexBuffer2's, as every piece under it does. Borrow them from a piece
         * already read under the same ndVertexBuffer2. */
        uint32_t vb = MEM32(node + 0x1C), from = 0;
        int h3, j;
        for (h3 = 0; h3 < 8 && vb && !mpc_node_is(vb, "ndVertexBuffer2"); h3++)
            vb = MEM32(vb + 0x1C);
        if (vb && h3 < 8 && arrays_from_vb(node, sg, p->arr, p->fmt, &from)) {
            if (!quiet)
                fprintf(stderr, "[BERRI] %X: vertex arrays from its vertex buffer's declaration (node %X)\n", off, from - sg);
            vb = 0;                         /* done: skip the borrowing below */
            h3 = 0;
            j = 0;
        } else
        for (j = 0; vb && h3 < 8 && j < mpc_npc; j++) {
            uint32_t v2 = MEM32(sg + mpc_pc[j].off + 0x1C);
            int h4;
            for (h4 = 0; h4 < 8 && v2 && !mpc_node_is(v2, "ndVertexBuffer2"); h4++)
                v2 = MEM32(v2 + 0x1C);
            if (v2 == vb) {
                memcpy(p->arr, mpc_pc[j].arr, sizeof p->arr);
                memcpy(p->fmt, mpc_pc[j].fmt, sizeof p->fmt);
                if (!quiet)
                    fprintf(stderr, "[BERRI] %X: vertex arrays borrowed from %X (same vertex buffer)\n", off, mpc_pc[j].off);
                break;
            }
        }
        if (!from && !(vb && h3 < 8 && j < mpc_npc))   /* neither way found them */
            p->pb = 0;
    }
    if (!p->pb) {
        if (!quiet)
            fprintf(stderr, "[BERRI] %X: no vertex arrays found\n", off);
        return NULL;
    }
    for (i = 0; i < 6; i++)
        p->box[i] = MEMF(node + 0x58 + i * 4);
    va = p->pb + MEM32(node + 0x70);
    end = p->pb + MEM32(node + 0x74);
    while (va < end) {
        uint32_t w = MEM32(va), m, c, k;
        if ((w & 3u) == 1u) {
            if (va == p->pb + MEM32(node + 0x70)) {     /* the game's visibility jump */
                va += 8;
                continue;
            }
            free(p->idx);
            if (!quiet)
                fprintf(stderr, "[BERRI] %X: a jump inside it\n", off);
            return NULL;
        }
        if (w & 0x00030003u)
            break;
        m = w & 0x1FFCu;
        c = (w >> 18) & 0x7FFu;
        if (m == 0x17FCu && c == 1u) {
            uint32_t prim = MEM32(va + 4);
            /* Night 5: Windy's tree leaves are not strips; every polygon kind is read, the others
             * turned into triangle lists (5 triangles, 7 fan, 8 quads, 9 quad strip, 10 polygon). */
            if (prim >= 5u && prim <= 10u) {
                if (!p->begin)
                    p->begin = va;
                seg_prim = prim;
                if (ns < 4096) {
                    s_ss[ns] = s_se[ns] = p->n;
                    s_sl[ns] = prim != 6u;
                    open = 1;
                }
            } else if (prim == 0u) {
                p->tail = va;
                if (open && seg_prim != 6u && ns < 4096) {   /* the run as a triangle list */
                    uint32_t a0 = s_ss[ns], m0 = p->n - a0, nt = 0, q, *r;
                    r = (uint32_t *)malloc((m0 + 1u) * sizeof(uint32_t));
                    if (r) {
                        memcpy(r, p->idx + a0, m0 * sizeof(uint32_t));
                        if (seg_prim == 5u)
                            nt = m0 / 3u;
                        else if (seg_prim == 7u || seg_prim == 10u)
                            nt = m0 >= 3u ? m0 - 2u : 0u;
                        else if (seg_prim == 8u)
                            nt = (m0 / 4u) * 2u;
                        else if (seg_prim == 9u)
                            nt = m0 >= 4u ? ((m0 - 2u) / 2u) * 2u : 0u;
                        if (a0 + nt * 3u > cap) {
                            cap = a0 + nt * 3u + 16u;
                            p->idx = (uint32_t *)realloc(p->idx, cap * sizeof(uint32_t));
                        }
                        p->n = a0;
                        for (q = 0; q < nt; q++) {
                            uint32_t t0, t1, t2;
                            if (seg_prim == 5u) {
                                t0 = r[q * 3]; t1 = r[q * 3 + 1]; t2 = r[q * 3 + 2];
                            } else if (seg_prim == 7u || seg_prim == 10u) {
                                t0 = r[0]; t1 = r[q + 1]; t2 = r[q + 2];
                            } else if (seg_prim == 8u) {
                                uint32_t b = (q / 2u) * 4u;
                                t0 = r[b]; t1 = r[b + 1 + (q & 1u)]; t2 = r[b + 2 + (q & 1u)];
                            } else {                /* quad strip: quads i, i+1, i+3, i+2 */
                                uint32_t b = (q / 2u) * 2u;
                                t0 = r[b];
                                t1 = (q & 1u) ? r[b + 3] : r[b + 1];
                                t2 = (q & 1u) ? r[b + 2] : r[b + 3];
                            }
                            p->idx[p->n++] = t0;
                            p->idx[p->n++] = t1;
                            p->idx[p->n++] = t2;
                        }
                        free(r);
                    }
                }
                if (open) {
                    s_se[ns++] = p->n;
                    open = 0;
                }
            } else {
                free(p->idx);
                if (!quiet)
                    fprintf(stderr, "[BERRI] %X: primitive %u, not a strip\n", off, prim);
                return NULL;
            }
        } else if (m == 0x1800u || m == 0x1808u) {
            uint32_t need = p->n + c * 2u;
            if (need > cap) {
                cap = need * 2u;
                p->idx = (uint32_t *)realloc(p->idx, cap * sizeof(uint32_t));
            }
            for (k = 0; k < c; k++) {
                uint32_t d = MEM32(va + 4 + k * 4);
                if (m == 0x1800u) {
                    p->idx[p->n++] = d & 0xFFFFu;
                    p->idx[p->n++] = d >> 16;
                } else {
                    p->idx[p->n++] = d;
                }
            }
        }
        va += 4 + c * 4;
    }
    if (!p->begin || !p->tail || p->n < 3) {
        free(p->idx);
        if (!quiet)
            fprintf(stderr, "[BERRI] %X: no strip found\n", off);
        return NULL;
    }
    {
        uint32_t da[16], df[16], vb = vb_of(MEM32(node + 0x1C));
        int ps = vb ? vb_decl(vb, da, df) : -1;
        p->ps = ps > 0 && ((p->fmt[ps] >> 4) & 0xFu) == 3u && (p->fmt[ps] & 0xFu) == 5u ? ps : 0;
    }
    p->after = p->tail + 8;
    p->hid = (uint8_t *)calloc(p->n, 1);
    p->sel = (uint8_t *)calloc(p->n, 1);
    p->tf = (uint8_t *)malloc(p->n);
    memset(p->tf, 2, p->n);
    for (i = 0; i < ns; i++) {
        uint32_t k;
        for (k = s_ss[i]; k < s_se[i]; k++)
            p->tf[k] = s_sl[i] ? (uint8_t)(((k - s_ss[i]) % 3u == 0u && k + 2u < s_se[i]) ? 0u : 2u)
                               : (uint8_t)(((k - s_ss[i]) & 1u) | (k + 2u >= s_se[i] ? 2u : 0u));
    }
    p->nstrips = ns;
    {
        /* The piece's box is in world units; its positions are that, times some power of 2. */
        static const float scales[4] = { 1.0f, 0.5f, 0.25f, 0.125f };
        float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f }, best = 1e9f;
        uint32_t k;
        int c, q;
        for (k = 0; k < p->n; k++) {
            uint32_t a = 0x80000000u + p->arr[p->ps] + p->idx[k] * 6;
            for (c = 0; c < 3; c++) {
                float v = (float)(int16_t)MEM16(a + c * 2);
                if (v < lo[c]) lo[c] = v;
                if (v > hi[c]) hi[c] = v;
            }
        }
        p->pscale = 0.25f;
        for (q = 0; q < 4; q++) {
            float err = 0.0f;
            for (c = 0; c < 3; c++)
                err += fabsf(lo[c] * scales[q] - p->box[c]) + fabsf(hi[c] * scales[q] - p->box[c + 3]);
            if (err < best) {
                best = err;
                p->pscale = scales[q];
            }
        }
        if (best > 60.0f)
            p->skip = 1;
        /* The box and the positions are in the level's own units; the camera, the recipe and
         * the tool work in world units (x the level's scale, 2 in Harbour; Guess from a pick
         * that missed there, checked by the next one). */
        p->pscale *= berri_level_scale();
    }
    mpc_npc++;
    return p;
}

static void set_hid(Piece *p, uint32_t i, uint8_t v)
{
    j_add(J_HID, (int)(p - mpc_pc), i, p->hid[i], v);
    p->hid[i] = v;
}

void mpc_set_after(Piece *p, uint32_t v)
{
    j_add(J_AFTER, (int)(p - mpc_pc), 0, p->after, v);
    p->after = v;
}

/* Streams live in GPU memory: read them through the mirror (their low address reads zeros). */
void mpc_pos_of(const Piece *p, uint32_t v, float *q)
{
    uint32_t a = 0x80000000u + p->arr[p->ps] + v * 6;
    q[0] = (float)(int16_t)MEM16(a) * p->pscale;
    q[1] = (float)(int16_t)MEM16(a + 2) * p->pscale;
    q[2] = (float)(int16_t)MEM16(a + 4) * p->pscale;
}

/* The triangle at strip position i, wound as drawn; 0 if degenerate. */
int mpc_tri_at(const Piece *p, uint32_t i, uint32_t *t)
{
    uint32_t a = p->idx[i], b = p->idx[i + 1], c = p->idx[i + 2];
    if ((p->tf[i] & 2u) || a == b || b == c || a == c)
        return 0;
    t[0] = a;
    t[1] = (p->tf[i] & 1u) ? c : b;
    t[2] = (p->tf[i] & 1u) ? b : c;
    return 1;
}

int mpc_tri_in_box(const Piece *p, const uint32_t *t, const float *box)
{
    int k;
    for (k = 0; k < 3; k++) {
        float q[3];
        mpc_pos_of(p, t[k], q);
        if (!in_box(box, q))
            return 0;
    }
    return 1;
}

/* ── Writing commands into our block ──────────────────────────────────────── */

uint32_t mpc_w;                        /* where the next command word goes */

void mpc_put(uint32_t v)
{
    MEM32(mpc_w) = v;
    mpc_w += 4;
}

static void put_arrays(const uint32_t *arr)
{
    int i;
    mpc_put((16u << 18) | 0x1720u);
    for (i = 0; i < 16; i++)
        mpc_put(arr[i]);
}

void mpc_put_indices(const uint32_t *ix, uint32_t n)
{
    uint32_t i = 0;
    while (n - i >= 2) {
        uint32_t words = (n - i) / 2;
        if (words > 2047u)
            words = 2047u;
        mpc_put(0x40000000u | (words << 18) | 0x1800u);
        for (uint32_t k = 0; k < words; k++, i += 2)
            mpc_put(ix[i] | ix[i + 1] << 16);
    }
    if (i < n) {
        mpc_put((1u << 18) | 0x1808u);
        mpc_put(ix[i]);
    }
}

uint32_t mpc_jump_to(uint32_t va)
{
    return (va & 0x0FFFFFFCu) | 1u;
}

/* ── Clip planes (night 4) ────────────────────────────────────────────────── */
/* A box cut trims the triangles it crosses instead of keeping only whole ones: the field fence's
 * rails have long triangles over several panels on one side, and a copy without them showed
 * through from that side (the user saw it 2026-11-11). A plane is n.x n.y n.z d in world units;
 * what has n.p + d >= 0 is inside. Recipe: "clip <n> <4n numbers>" for the ops that follow,
 * "clip 0" ends it. A corner made by a cut is a point of its triangle: three weights on the
 * triangle's corners, and every vertex attribute is the same blend (texture and light-map
 * coordinates, colour, normal). */

float mpc_clip[CLIP_MAX][4];
int mpc_nclip;
int mpc_caps;                  /* cover the cut ends of the next draws (night 5) */

static float bary_dist(const Bary *b, const float (*q)[3], const float *pl)
{
    float p[3];
    int c;
    for (c = 0; c < 3; c++)
        p[c] = b->w[0] * q[0][c] + b->w[1] * q[1][c] + b->w[2] * q[2][c];
    return pl[0] * p[0] + pl[1] * p[1] + pl[2] * p[2] + pl[3];
}

/* One polygon against one plane: sgn 1 keeps the inside, -1 the outside. */
static int clip_poly(const Bary *in, int n, const float (*q)[3], const float *pl, float sgn, Bary *out)
{
    int i, m = 0, c;
    for (i = 0; i < n && m < POLY_MAX - 1; i++) {
        const Bary *a = &in[i], *b = &in[(i + 1) % n];
        float da = sgn * bary_dist(a, q, pl), db = sgn * bary_dist(b, q, pl);
        if (da >= 0.0f)
            out[m++] = *a;
        if ((da >= 0.0f) != (db >= 0.0f)) {
            float t = da / (da - db);
            for (c = 0; c < 3; c++)
                out[m].w[c] = a->w[c] + (b->w[c] - a->w[c]) * t;
            m++;
        }
    }
    return m;
}

/* The part of triangle q inside the planes (outside 0), or the parts outside them (outside 1: a
 * move's rest, up to s_nclip convex pieces). polys: CLIP_MAX x POLY_MAX corners; cnt: corners per
 * polygon. Returns the number of polygons (the whole triangle when there are no planes). */
int mpc_clip_tri(const float (*q)[3], int outside, Bary *polys, int *cnt)
{
    Bary cur[POLY_MAX], tmp[POLY_MAX];
    int n = 3, i, np = 0;
    memset(cur, 0, sizeof cur);
    cur[0].w[0] = cur[1].w[1] = cur[2].w[2] = 1.0f;
    for (i = 0; i < mpc_nclip && n >= 3; i++) {
        if (outside) {
            int m = clip_poly(cur, n, q, mpc_clip[i], -1.0f, &polys[np * POLY_MAX]);
            if (m >= 3)
                cnt[np++] = m;
        }
        n = clip_poly(cur, n, q, mpc_clip[i], 1.0f, tmp);
        memcpy(cur, tmp, sizeof(Bary) * (size_t)n);
    }
    if (!outside && n >= 3) {
        memcpy(polys, cur, sizeof(Bary) * (size_t)n);
        cnt[np++] = n;
    }
    return np;
}

/* Does anything of triangle q lie inside the planes (more than an edge)? */
int mpc_tri_touches(const float (*q)[3])
{
    Bary polys[CLIP_MAX * POLY_MAX];
    int cnt[CLIP_MAX], i, c;
    if (!mpc_clip_tri(q, 0, polys, cnt))
        return 0;
    for (i = 1; i + 1 < cnt[0]; i++) {
        float a[3], b[3], x[3], e1[3], e2[3];
        for (c = 0; c < 3; c++) {
            a[c] = polys[0].w[0] * q[0][c] + polys[0].w[1] * q[1][c] + polys[0].w[2] * q[2][c];
            b[c] = polys[i].w[0] * q[0][c] + polys[i].w[1] * q[1][c] + polys[i].w[2] * q[2][c];
            x[c] = polys[i + 1].w[0] * q[0][c] + polys[i + 1].w[1] * q[1][c] + polys[i + 1].w[2] * q[2][c];
            e1[c] = b[c] - a[c];
            e2[c] = x[c] - a[c];
        }
        {
            float cx = e1[1] * e2[2] - e1[2] * e2[1], cy = e1[2] * e2[0] - e1[0] * e2[2],
                  cz = e1[0] * e2[1] - e1[1] * e2[0];
            if (cx * cx + cy * cy + cz * cz > 1e-4f)
                return 1;
        }
    }
    return 0;
}

/* ── draw: a transformed copy after the piece ─────────────────────────────── */

static uint16_t s_remap[0x10000];
static uint32_t s_tri[MAX_TRIS * 3];
static OV s_ov[MAX_TRIS * 3];
static uint32_t s_ovn;

static void nrm_dec(uint32_t w, float *n)
{
    int32_t x = (int32_t)(w << 21) >> 21, y = (int32_t)(w << 10) >> 21, z = (int32_t)w >> 22;
    n[0] = (float)x / 1023.0f;
    n[1] = (float)y / 1023.0f;
    n[2] = (float)z / 511.0f;
}

static uint32_t nrm_enc(const float *r)
{
    float l = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    int32_t ox, oy, oz;
    if (l < 1e-6f)
        l = 1.0f;
    ox = lroundf(r[0] / l * 1023.0f);
    oy = lroundf(r[1] / l * 1023.0f);
    oz = lroundf(r[2] / l * 511.0f);
    return ((uint32_t)ox & 0x7FFu) | ((uint32_t)oy & 0x7FFu) << 11 | ((uint32_t)oz & 0x3FFu) << 22;
}

void mpc_normal_xform(const float *m, uint32_t w, uint32_t *out)
{
    float n[3], r[3];
    nrm_dec(w, n);
    r[0] = m[0] * n[0] + m[1] * n[1] + m[2] * n[2];
    r[1] = m[4] * n[0] + m[5] * n[1] + m[6] * n[2];
    r[2] = m[8] * n[0] + m[9] * n[1] + m[10] * n[2];
    *out = nrm_enc(r);
}

static int ov_plain(const OV *o)
{
    return o->w[0] == 1.0f && o->v[1] == o->v[0] && o->v[2] == o->v[0];
}

/* An output vertex's untransformed world position. */
void mpc_ov_pos(const Piece *p, const OV *o, float *q)
{
    float a[3];
    int k, c;
    if (ov_plain(o)) {
        mpc_pos_of(p, o->v[0], q);
        return;
    }
    q[0] = q[1] = q[2] = 0.0f;
    for (k = 0; k < 3; k++) {
        mpc_pos_of(p, o->v[k], a);
        for (c = 0; c < 3; c++)
            q[c] += o->w[k] * a[c];
    }
}

/* An output vertex's packed normal before the transform (base: the source's array). */
uint32_t mpc_ov_nrm(uint32_t base, uint32_t stride, const OV *o)
{
    float n[3], s[3] = { 0.0f, 0.0f, 0.0f };
    int k, c;
    if (ov_plain(o))
        return MEM32(base + o->v[0] * stride);
    for (k = 0; k < 3; k++) {
        nrm_dec(MEM32(base + o->v[k] * stride), n);
        for (c = 0; c < 3; c++)
            s[c] += o->w[k] * n[c];
    }
    return nrm_enc(s);
}

/* Any other attribute of a blended vertex, by its NV2A type: 0 / 4 bytes, 1 / 5 shorts, 2 floats,
 * 6 a packed normal; anything else is the nearest corner's. */
static void attr_blend(uint32_t fmt, uint32_t base, const OV *o, uint32_t to)
{
    uint32_t stride = fmt >> 8, size = (fmt >> 4) & 0xFu, type = fmt & 0xFu, k, s[3];
    int j, dom = o->w[1] > o->w[0] ? (o->w[2] > o->w[1] ? 2 : 1) : (o->w[2] > o->w[0] ? 2 : 0);

    for (j = 0; j < 3; j++)
        s[j] = base + o->v[j] * stride;
    for (k = 0; k < stride; k++)
        MEM8(to + k) = MEM8(s[dom] + k);
    if (type == 0u || type == 4u) {
        for (k = 0; k < size && k < stride; k++) {
            float f = 0.0f;
            for (j = 0; j < 3; j++)
                f += o->w[j] * (float)MEM8(s[j] + k);
            MEM8(to + k) = (uint8_t)(f < 0.0f ? 0 : f > 255.0f ? 255 : lroundf(f));
        }
    } else if (type == 1u || type == 5u) {
        for (k = 0; k < size && k * 2u + 2u <= stride; k++) {
            float f = 0.0f;
            for (j = 0; j < 3; j++)
                f += o->w[j] * (float)(int16_t)MEM16(s[j] + k * 2u);
            MEM16(to + k * 2u) = (uint16_t)mpc_s16_of(f);
        }
    } else if (type == 2u) {
        for (k = 0; k < size && k * 4u + 4u <= stride; k++) {
            float f = 0.0f;
            for (j = 0; j < 3; j++)
                f += o->w[j] * MEMF(s[j] + k * 4u);
            MEMF(to + k * 4u) = f;
        }
    } else if (type == 6u && stride >= 4u) {
        MEM32(to) = mpc_ov_nrm(base, stride, o);
    }
}

/* The output vertex for source vertex v (one each), or a new blended one. ~0u: full. */
static uint32_t ov_get(const uint32_t *t, const Bary *b)
{
    int k;
    for (k = 0; k < 3; k++)
        if (b->w[k] >= 0.9999f) {
            uint32_t v = t[k] & 0xFFFFu;
            if (!s_remap[v]) {
                if (s_ovn >= MAX_TRIS * 3)
                    return ~0u;
                s_ov[s_ovn].v[0] = s_ov[s_ovn].v[1] = s_ov[s_ovn].v[2] = (uint16_t)v;
                s_ov[s_ovn].w[0] = 1.0f;
                s_ov[s_ovn].w[1] = s_ov[s_ovn].w[2] = 0.0f;
                s_remap[v] = (uint16_t)++s_ovn;
            }
            return s_remap[v] - 1u;
        }
    if (s_ovn >= MAX_TRIS * 3)
        return ~0u;
    for (k = 0; k < 3; k++) {
        s_ov[s_ovn].v[k] = (uint16_t)t[k];
        s_ov[s_ovn].w[k] = b->w[k];
    }
    return s_ovn++;
}


EdPart *mpc_draw_out;          /* set: op_draw fills it */

/* outside 0: the piece's triangles in the box, clipped to the planes (if any), transformed by m;
 * outside 1: of the box's triangles that reach inside the planes, the parts outside them (a move's
 * rest, drawn where they are). */
/* Cut edges for the caps: two output vertices on clip plane pl (night 5). */
#define CUT_MAX 2048
static uint32_t s_cut[CUT_MAX][2];
static int s_cutpl[CUT_MAX], s_ncut;

/* The cut ends covered: per plane, the cut edges chained into loops (corners at the same place),
 * each loop filled as a fan from its first corner, both windings (no guess at which side is the
 * front). The cap's corners are the cut's own blended corners: the cut face's look. Returns the
 * triangles added. */
static uint32_t caps_add(const Piece *p, uint32_t nt)
{
    static uint32_t loop[512];
    static uint8_t used[CUT_MAX];
    uint32_t added = 0;
    int pl, i, k;
    memset(used, 0, sizeof used);
    for (pl = 0; pl < mpc_nclip; pl++) {
        for (i = 0; i < s_ncut; i++) {
            int n = 0, grew = 1;
            float a[3], b[3];
            if (used[i] || s_cutpl[i] != pl)
                continue;
            used[i] = 1;
            loop[n++] = s_cut[i][0];
            loop[n++] = s_cut[i][1];
            while (grew && n < 511) {          /* the next edge that starts where the loop ends */
                grew = 0;
                mpc_ov_pos(p, &s_ov[loop[n - 1]], a);
                for (k = 0; k < s_ncut; k++) {
                    int e;
                    if (used[k] || s_cutpl[k] != pl)
                        continue;
                    for (e = 0; e < 2; e++) {
                        mpc_ov_pos(p, &s_ov[s_cut[k][e]], b);
                        if (fabsf(a[0] - b[0]) + fabsf(a[1] - b[1]) + fabsf(a[2] - b[2]) < 0.05f) {
                            used[k] = 1;
                            loop[n++] = s_cut[k][1 - e];
                            grew = 1;
                            break;
                        }
                    }
                    if (grew)
                        break;
                }
            }
            if (n >= 4) {                       /* closed: the last corner is the first again */
                mpc_ov_pos(p, &s_ov[loop[0]], a);
                mpc_ov_pos(p, &s_ov[loop[n - 1]], b);
                if (fabsf(a[0] - b[0]) + fabsf(a[1] - b[1]) + fabsf(a[2] - b[2]) < 0.05f)
                    n--;
            }
            for (k = 1; k + 1 < n && nt + 2 <= MAX_TRIS; k++) {
                s_tri[nt * 3] = loop[0];
                s_tri[nt * 3 + 1] = loop[k];
                s_tri[nt * 3 + 2] = loop[k + 1];
                nt++;
                s_tri[nt * 3] = loop[0];
                s_tri[nt * 3 + 1] = loop[k + 1];
                s_tri[nt * 3 + 2] = loop[k];
                nt++;
                added += 2;
            }
        }
    }
    return added;
}

static void op_draw2(uint32_t sg, uint32_t off, const float *box, const float *m, int outside)
{
    Piece *p = mpc_piece_get(sg, off, 0);
    uint32_t nt = 0, nv, i, arr[16], b, clipped = 0, ncap = 0;
    /* a mirroring matrix (a filled hole's bits of ground, the Berri Editor) turns the corners' order round: put right */
    const int mirror = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8])
                       + m[2] * (m[4] * m[9] - m[5] * m[8]) < 0.0f;
    int a;
    EdPart *out = mpc_draw_out;
    static Bary polys[CLIP_MAX * POLY_MAX];
    int cnt[CLIP_MAX];

    if (!p || !mpc_block_ready())
        return;
    memset(s_remap, 0, sizeof s_remap);
    s_ovn = 0;
    s_ncut = 0;
    for (i = 0; i + 2 < p->n && nt < MAX_TRIS; i++) {
        uint32_t t[3];
        float q[3][3];
        int np, j, k, f;
        if (!mpc_tri_at(p, i, t) || !mpc_tri_in_box(p, t, box))
            continue;
        for (k = 0; k < 3; k++)
            mpc_pos_of(p, t[k], q[k]);
        if (outside && !mpc_tri_touches((const float (*)[3])q))
            continue;
        np = mpc_clip_tri((const float (*)[3])q, outside, polys, cnt);
        if (mpc_nclip && !(np == 1 && cnt[0] == 3 && polys[0].w[0] == 1.0f && polys[1].w[1] == 1.0f))
            clipped++;
        for (j = 0; j < np; j++) {
            const Bary *pg = &polys[j * POLY_MAX];
            if (mpc_caps && !outside && mpc_nclip) {   /* edges lying on a plane: the cut's rim */
                int e, pl;
                for (e = 0; e < cnt[j]; e++) {
                    const Bary *ea = &pg[e], *eb = &pg[(e + 1) % cnt[j]];
                    for (pl = 0; pl < mpc_nclip; pl++)
                        if (fabsf(bary_dist(ea, (const float (*)[3])q, mpc_clip[pl])) < 0.01f
                            && fabsf(bary_dist(eb, (const float (*)[3])q, mpc_clip[pl])) < 0.01f
                            && s_ncut < CUT_MAX) {
                            uint32_t ua = ov_get(t, ea), ub = ov_get(t, eb);
                            if (ua != ~0u && ub != ~0u && ua != ub) {
                                s_cut[s_ncut][0] = ua;
                                s_cut[s_ncut][1] = ub;
                                s_cutpl[s_ncut++] = pl;
                            }
                        }
                }
            }
            for (f = 1; f + 1 < cnt[j] && nt < MAX_TRIS; f++) {
                uint32_t ia = ov_get(t, &pg[0]), ib = ov_get(t, &pg[f]), ic = ov_get(t, &pg[f + 1]);
                if (ia == ~0u || ib == ~0u || ic == ~0u || ia == ib || ib == ic || ia == ic)
                    continue;
                s_tri[nt * 3] = ia;
                s_tri[nt * 3 + 1] = mirror ? ic : ib;
                s_tri[nt * 3 + 2] = mirror ? ib : ic;
                nt++;
            }
        }
    }
    if (!nt) {
        if (!outside)
            fprintf(stderr, "[BERRI] draw %X: no triangles in the box\n", off);
        return;
    }
    if (mpc_caps && !outside && s_ncut) {
        ncap = caps_add(p, nt);
        nt += ncap;
        fprintf(stderr, "[BERRI] caps %X: %u triangles over %d cut edges\n", off, ncap, s_ncut);
    }
    nv = s_ovn;
    /* Each attribute's values for our vertices, in the source's format. */
    memcpy(arr, p->arr, sizeof arr);
    for (a = 0; a < 16; a++) {
        uint32_t stride = p->fmt[a] >> 8, size = (p->fmt[a] >> 4) & 0xFu, type = p->fmt[a] & 0xFu;
        uint32_t dst, v, k, base = 0x80000000u + p->arr[a];
        if (!size)
            continue;
        dst = mpc_b_alloc(nv * stride, 16);
        if (!dst)
            return;
        arr[a] = dst & 0x0FFFFFFFu;
        if (out && a == (uint32_t)p->ps)
            out->pos = dst;
        for (v = 0; v < nv; v++) {
            const OV *o = &s_ov[v];
            uint32_t to = dst + v * stride;
            if (a == (uint32_t)p->ps) {     /* the position (its slot: night 5): s16 x, y, z, scaled */
                float q[3], r[3];
                mpc_ov_pos(p, o, q);
                mpc_xform(m, q, r);
                for (k = 0; k < 3; k++)
                    MEM16(to + k * 2) = (uint16_t)mpc_s16_of(r[k] / p->pscale);
            } else if (type == 6u && size == 1u && stride == 4u) {  /* packed normal */
                uint32_t n;
                mpc_normal_xform(m, mpc_ov_nrm(base, stride, o), &n);
                MEM32(to) = n;
                if (out) {
                    out->nrm = dst;
                    out->nrm_stride = stride;
                    out->nrm_src = base;
                }
            } else if (ov_plain(o)) {
                for (k = 0; k < stride; k++)
                    MEM8(to + k) = MEM8(base + o->v[0] * stride + k);
            } else {
                attr_blend(p->fmt[a], base, o, to);
            }
        }
    }
    mpc_w = b = mpc_b_alloc(((16u + 1u) * 2u + 8u + nt * 2u + 64u) * 4u, 16);
    if (!b)
        return;
    mpc_put(0x000417FCu);                       /* end the piece's strip */
    mpc_put(0);
    put_arrays(arr);
    if (out)
        out->tri_word = mpc_w;
    mpc_put(0x000417FCu);                       /* triangles */
    mpc_put(5);
    mpc_put_indices(s_tri, nt * 3);
    mpc_put(0x000417FCu);
    mpc_put(0);
    if (out)
        out->restore_word = mpc_w;
    put_arrays(p->arr);
    if (out) {
        out->pc = (int)(p - mpc_pc);
        out->nv = nv;
        out->ov = (OV *)malloc(nv * sizeof(OV));
        if (out->ov)
            memcpy(out->ov, s_ov, nv * sizeof(OV));
        out->nt = nt;
        out->tri = (uint32_t *)malloc(nt * 3u * sizeof(uint32_t));
        if (out->tri)
            memcpy(out->tri, s_tri, nt * 3u * sizeof(uint32_t));
        memcpy(out->box, box, sizeof out->box);
    }
    mpc_put(mpc_jump_to(p->after));                 /* the next block's work, or home */
    mpc_set_after(p, b + 8);                    /* a later block skips our closing word */
    mpc_w32(p->tail, mpc_jump_to(b));
    fprintf(stderr, "[BERRI] draw %X%s: %u triangles, %u vertices (%u triangles cut at %d planes; %d strips in the piece)\n",
            off, outside ? " (the rest of a move)" : "", nt, nv, clipped, mpc_nclip, p->nstrips);
}

void mpc_op_draw(uint32_t sg, uint32_t off, const float *box, const float *m)
{
    op_draw2(sg, off, box, m, 0);
}

/* ── hide: the piece without some triangles ───────────────────────────────── */

static void piece_rebuild(Piece *p)
{
    uint32_t nt = 0, i, b;

    if (!mpc_block_ready())
        return;
    for (i = 0; i + 2 < p->n && nt < MAX_TRIS; i++) {
        uint32_t t[3];
        if (!p->hid[i] && mpc_tri_at(p, i, t)) {
            memcpy(&s_tri[nt * 3], t, sizeof t);
            nt++;
        }
    }
    mpc_w = b = mpc_b_alloc((8u + nt * 2u + 64u) * 4u, 16);
    if (!b)
        return;
    mpc_put(0x000417FCu);
    mpc_put(5);
    mpc_put_indices(s_tri, nt * 3);
    mpc_put(mpc_jump_to(p->tail));                  /* the piece's own closing word */
    mpc_w32(p->begin, mpc_jump_to(b));
}

void mpc_op_hide(uint32_t sg, uint32_t off, const float *box)
{
    Piece *p = mpc_piece_get(sg, off, 0);
    uint32_t i, gone = 0;

    if (!p)
        return;
    for (i = 0; i + 2 < p->n; i++) {
        uint32_t t[3];
        if (!p->hid[i] && mpc_tri_at(p, i, t) && mpc_tri_in_box(p, t, box)) {
            if (mpc_nclip) {                  /* only what reaches inside the planes */
                float q[3][3];
                int k;
                for (k = 0; k < 3; k++)
                    mpc_pos_of(p, t[k], q[k]);
                if (!mpc_tri_touches((const float (*)[3])q))
                    continue;
            }
            set_hid(p, i, 1);
            gone++;
        }
    }
    if (!gone) {
        fprintf(stderr, "[BERRI] hide %X: no triangles in the box\n", off);
        return;
    }
    piece_rebuild(p);
    fprintf(stderr, "[BERRI] hide %X: %u triangles hidden\n", off, gone);
    if (mpc_nclip) {                          /* what lies outside the planes is drawn again */
        EdPart *keep = mpc_draw_out;
        mpc_draw_out = NULL;
        op_draw2(sg, off, box, mpc_identity, 1);
        mpc_draw_out = keep;
    }
}

/* ── Collision ────────────────────────────────────────────────────────────── */

static int len_ok(float minlen, float maxlen, float q[3][3])
{
    float best = 0.0f;
    int k, c;
    for (k = 0; k < 3; k++) {
        float d = 0.0f;
        for (c = 0; c < 3; c++) {
            float e = q[k][c] - q[(k + 1) % 3][c];
            d += e * e;
        }
        if (d > best)
            best = d;
    }
    best = sqrtf(best);
    return best >= minlen && best <= maxlen;
}

uint32_t mpc_level_mesh(void)        /* the collision mesh that takes what we add (custom_maps.c) */
{
    return cmap_level_mesh();
}

/* The level's own scale (docs/research/berri/r-berri-mp.md): level_db_setup 0x000745B0 puts the
 * level resource's +0x24 (0 = 1) on the diagonal of the matrix at 0x0076FE20. 2 in five MP maps,
 * Frontend, Harbour, VolcanoRace, WarBoss; 3.33 in BeachRunup; 1 elsewhere. World = collision
 * vertex / 2^shift x this. */
float berri_level_scale(void)
{
    float v = MEMF(0x0076FE20u);
    return v > 0.01f && v < 100.0f ? v : 1.0f;
}

/* New triangles gather here until hits_finish makes them a sub-mesh. */
static int16_t s_hv[MAX_TRIS * 3][4];
static uint16_t s_hs[MAX_TRIS];
uint32_t mpc_ntri, mpc_lost;         /* how many; how many didn't fit any more */
float (*mpc_cap)[9];           /* set: op_hits keeps each copied triangle's corners here */
uint32_t mpc_capn, mpc_capmax;
int mpc_quiet;                 /* the collision preview's dry runs: no log */

/* Collision triangles with all corners in the box (and the edge rule). With clip planes, a copy
 * (outside 0) takes the parts inside them; outside 1 takes, of the triangles that reach inside,
 * the parts outside (a move's rest, where it is). */
static void part_hits(uint32_t e, float inv, const float *box, float minlen, float maxlen, const float *m, int outside,
                      uint32_t *all_added, uint32_t *all_cut)
{
    uint32_t vtx = MEM32(e), tri = MEM32(e + 0x10), n = MEM32(e + 0x14);
    float scale = level_scale() / (float)(1 << MEM8(e + 5));
    uint32_t i, added = 0, cut = 0;
    int k, c;
    static Bary polys[CLIP_MAX * POLY_MAX];
    int cnt[CLIP_MAX];

    for (i = 0; i < n; i++) {
        uint32_t t = tri + i * 8;
        float q[3][3];
        int all = 1, np, j, f;
        if (MEM16(t) == MEM16(t + 2) && MEM16(t) == MEM16(t + 4))
            continue;
        for (k = 0; k < 3 && all; k++) {
            uint32_t v = vtx + MEM16(t + k * 2) * 8u;
            for (c = 0; c < 3; c++)
                q[k][c] = (float)(int16_t)MEM16(v + c * 2) * scale;
            all = in_box(box, q[k]);
        }
        if (!all || !len_ok(minlen, maxlen, q))
            continue;
        if (outside && !mpc_tri_touches((const float (*)[3])q))
            continue;
        np = mpc_clip_tri((const float (*)[3])q, outside, polys, cnt);
        if (mpc_nclip && !(np == 1 && cnt[0] == 3 && polys[0].w[0] == 1.0f && polys[1].w[1] == 1.0f))
            cut++;
        for (j = 0; j < np; j++) {
            const Bary *pg = &polys[j * POLY_MAX];
            for (f = 1; f + 1 < cnt[j]; f++) {
                const Bary *cb[3] = { &pg[0], &pg[f], &pg[f + 1] };
                float w[3][3];
                if (mpc_ntri >= MAX_TRIS) {
                    mpc_lost++;
                    continue;
                }
                for (k = 0; k < 3; k++) {
                    float r[3];
                    for (c = 0; c < 3; c++)
                        w[k][c] = cb[k]->w[0] * q[0][c] + cb[k]->w[1] * q[1][c] + cb[k]->w[2] * q[2][c];
                    mpc_xform(m, w[k], r);
                    for (c = 0; c < 3; c++)
                        s_hv[mpc_ntri * 3 + k][c] = mpc_s16_of(r[c] * inv);
                    /* the fourth value, unknown: the first corner's */
                    s_hv[mpc_ntri * 3 + k][3] = (int16_t)MEM16(vtx + MEM16(t) * 8u + 6u);
                }
                s_hs[mpc_ntri] = MEM16(t + 6);    /* surface */
                if (mpc_cap && mpc_capn < mpc_capmax) {
                    for (k = 0; k < 3; k++)
                        for (c = 0; c < 3; c++)
                            mpc_cap[mpc_capn][k * 3 + c] = w[k][c];
                    mpc_capn++;
                }
                mpc_ntri++;
                added++;
            }
        }
    }
    *all_added += added;
    *all_cut += cut;
}

/* ... from all parts of the level's own collision (HauntedHouse: 12 meshes), for the mesh that takes ours: the corners
 * in its units. */
void mpc_op_hits2(uint32_t mesh, const float *box, float minlen, float maxlen, const float *m, int outside)
{
    const float inv = (float)(1 << MEM8(MEM32(mesh + 0x1C) + 5)) / level_scale();
    uint32_t part[CMAP_PARTS_MAX], added = 0, cut = 0;
    const int np = cmap_level_parts(part, CMAP_PARTS_MAX);
    int j;
    for (j = 0; j < np; j++)
        part_hits(part[j], inv, box, minlen, maxlen, m, outside, &added, &cut);
    if (!mpc_quiet)
        fprintf(stderr, "[BERRI] hits%s: %u collision triangles copied (%u cut at %d planes)\n",
                outside ? " (the rest of a move)" : "", added, cut, mpc_nclip);
}

void mpc_op_hits(uint32_t mesh, const float *box, float minlen, float maxlen, const float *m)
{
    mpc_op_hits2(mesh, box, minlen, maxlen, m, 0);
}

static uint32_t part_nohits(uint32_t e, const float *box, float minlen, float maxlen)
{
    uint32_t vtx = MEM32(e), tri = MEM32(e + 0x10), n = MEM32(e + 0x14);
    float scale = level_scale() / (float)(1 << MEM8(e + 5));
    uint32_t i, cut = 0;
    int k, c;

    for (i = 0; i < n; i++) {
        uint32_t t = tri + i * 8;
        float q[3][3];
        int all = 1;
        if (MEM16(t) == MEM16(t + 2) && MEM16(t) == MEM16(t + 4))
            continue;
        for (k = 0; k < 3 && all; k++) {
            uint32_t v = vtx + MEM16(t + k * 2) * 8u;
            for (c = 0; c < 3; c++)
                q[k][c] = (float)(int16_t)MEM16(v + c * 2) * scale;
            all = in_box(box, q[k]);
        }
        if (all && len_ok(minlen, maxlen, q) && (!mpc_nclip || mpc_tri_touches((const float (*)[3])q))) {
            w16(t + 2, MEM16(t));
            w16(t + 4, MEM16(t));
            cut++;
        }
    }
    return cut;
}

void mpc_op_nohits(uint32_t mesh, const float *box, float minlen, float maxlen)
{
    uint32_t part[CMAP_PARTS_MAX], cut = 0;
    const int np = cmap_level_parts(part, CMAP_PARTS_MAX);
    int j;

    /* With clip planes the parts outside them stay: gathered before the triangles go. */
    if (mpc_nclip) {
        float (*keep)[9] = mpc_cap;
        mpc_cap = NULL;
        mpc_op_hits2(mesh, box, minlen, maxlen, mpc_identity, 1);
        mpc_cap = keep;
    }
    for (j = 0; j < np; j++)
        cut += part_nohits(part[j], box, minlen, maxlen);
    fprintf(stderr, "[BERRI] nohits: %u collision triangles removed\n", cut);
}

/* An explicit triangle (a hole's fill, an invisible wall). */
/* Session 11: the recipe's "tri" walls in world units, for the bot graph (berri_mp.c nav_tris): they join the
 * collision (hits_finish) after navgen has built the graph, so it never saw them and linked straight through five of
 * the Windmill's invisible walls (an SHC bot stood 150 s at the boss entrance's). */
typedef struct { void (*cb)(void *, const float *); void *ctx; } MoreTris;

static int tri_all_in(const Op *o, const float *q)
{
    return in_box(o->box, q) && in_box(o->box, q + 3) && in_box(o->box, q + 6);
}

/* The copied world pieces' collision (the copies are made later in the load than the bot graph). */
static void copied_tri(void *ctx, const float *q)
{
    const MoreTris *t = ctx;
    int i, k;
    for (i = 0; i < mpc_nops; i++)
        if (mpc_ops[i].kind == OP_HITS && tri_all_in(&mpc_ops[i], q)) {
            float r[9];
            for (k = 0; k < 3; k++)
                mpc_xform(mpc_ops[i].m, q + k * 3, r + k * 3);
            t->cb(t->ctx, r);
        }
}

static int recipe_tri_gone(const float *q)
{
    int i;
    for (i = 0; i < mpc_nops; i++)
        if (mpc_ops[i].kind == OP_NOHITS && tri_all_in(&mpc_ops[i], q))
            return 1;
    return 0;
}

static void asset_wall(void *ctx, const float *t, unsigned surface)
{
    const MoreTris *m = ctx;
    (void)surface;
    m->cb(m->ctx, t);
}

static void recipe_tris(void (*cb)(void *, const float *), void *ctx)
{
    int i, copies = 0;
    if (!s_tris_inside) {
        MoreTris t = { cb, ctx };
        berri_asset_solid(asset_wall, &t);
    }
    for (i = 0; i < mpc_nops; i++) {
        if (mpc_ops[i].kind == OP_TRI)
            cb(ctx, mpc_ops[i].tri);
        copies |= mpc_ops[i].kind == OP_HITS;
    }
    if (copies && !s_tris_inside) {
        MoreTris t = { cb, ctx };
        int (*gone)(const float *) = cmap_tri_gone;
        s_tris_inside = 1;              /* (cmap_tris calls this again: only the level's own triangles this time) */
        cmap_tri_gone = NULL;           /* a moved piece is hidden at its old place, but that is where it is copied from */
        cmap_tris(copied_tri, &t);
        cmap_tri_gone = gone;
        s_tris_inside = 0;
    }
}

static void op_tri(uint32_t mesh, const Op *o)
{
    uint32_t e = MEM32(mesh + 0x1C);
    float inv = (float)(1 << MEM8(e + 5)) / level_scale();
    int k, c;

    if (mpc_ntri >= MAX_TRIS) {
        mpc_lost++;
        return;
    }
    for (k = 0; k < 3; k++) {
        for (c = 0; c < 3; c++)
            s_hv[mpc_ntri * 3 + k][c] = mpc_s16_of(o->tri[k * 3 + c] * inv);
        s_hv[mpc_ntri * 3 + k][3] = 0;
    }
    s_hs[mpc_ntri] = (uint16_t)o->surface;
    mpc_ntri++;
}

void mpc_hits_finish(uint32_t mesh)
{
    uint32_t cnt = MEM32(mesh + 0x18), old = MEM32(mesh + 0x1C), scale_e = old;
    uint32_t vs, ts, ls, leaf, arr, e, i, k;
    float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
    /* The sub-mesh's box in the collision's own units (before the level's scale), like its
     * vertices: the queries work in those (Guess; the same where the scale is 1). */
    float scale = 1.0f / (float)(1 << MEM8(scale_e + 5));

    if (mpc_lost)
        fprintf(stderr, "[BERRI] hits: %u solid triangles too many (there is room for %d): they are missing in the match\n", mpc_lost, MAX_TRIS);
    mpc_lost = 0;
    if (!mpc_ntri || !mpc_block_ready())
        return;
    vs = mpc_b_alloc(mpc_ntri * 3u * 8u, 16);
    ts = mpc_b_alloc(mpc_ntri * 8u, 16);
    ls = mpc_b_alloc(mpc_ntri * 2u, 4);
    leaf = mpc_b_alloc(12, 4);
    arr = mpc_b_alloc((cnt + 1) * 0x4Cu, 16);
    if (!vs || !ts || !ls || !leaf || !arr)
        return;
    for (i = 0; i < mpc_ntri; i++) {
        for (k = 0; k < 3; k++) {
            uint32_t to = vs + (i * 3 + k) * 8u, c;
            for (c = 0; c < 4; c++)
                MEM16(to + c * 2) = (uint16_t)s_hv[i * 3 + k][c];
            for (c = 0; c < 3; c++) {
                float r = (float)s_hv[i * 3 + k][c] * scale;
                if (r < lo[c]) lo[c] = r;
                if (r > hi[c]) hi[c] = r;
            }
        }
        MEM16(ts + i * 8) = (uint16_t)(i * 3);
        MEM16(ts + i * 8 + 2) = (uint16_t)(i * 3 + 1);
        MEM16(ts + i * 8 + 4) = (uint16_t)(i * 3 + 2);
        MEM16(ts + i * 8 + 6) = s_hs[i];
        MEM16(ls + i * 2) = (uint16_t)i;
    }
    MEM16(leaf) = 1;                        /* a leaf */
    MEM16(leaf + 2) = (uint16_t)mpc_ntri;
    MEM32(leaf + 4) = ls;
    MEM32(leaf + 8) = 0;
    for (i = 0; i < cnt * 0x4Cu + 0x4Cu; i++)
        MEM8(arr + i) = MEM8(old + (i < cnt * 0x4Cu ? i : i - cnt * 0x4Cu));
    e = arr + cnt * 0x4Cu;
    MEM32(e) = vs;
    MEM32(e + 0x10) = ts;
    MEM32(e + 0x14) = mpc_ntri;
    MEM32(e + 0x18) = leaf;
    for (k = 0; k < 3; k++) {
        MEMF(e + 0x1C + k * 4) = lo[k] - 1.0f;
        MEMF(e + 0x28 + k * 4) = hi[k] + 1.0f;
        MEMF(e + 0x34 + k * 4) = lo[k] - 1.0f;
        MEMF(e + 0x40 + k * 4) = hi[k] + 1.0f;
    }
    cmap_parts_adding(cnt);
    mpc_w32(mesh + 0x1C, arr);
    mpc_w32(mesh + 0x18, cnt + 1);
    fprintf(stderr, "[BERRI] hits: sub-mesh %u added, %u triangles, box %.0f %.0f %.0f - %.0f %.0f %.0f\n",
            cnt, mpc_ntri, lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
    mpc_ntri = 0;
}

/* fn(a), and 1 when it read where nothing is mapped (POSIX has no __try: the toolkit's own, platform/veh_posix.c). */
#ifndef _WIN32
extern int xbox_seh_try(int (*fn)(void *), void *a, int *result);
#endif
static int guarded(int (*fn)(void *), void *a, int *result)
{
#ifdef _WIN32
    __try {
        *result = fn(a);
    } __except (1) {
        return 1;
    }
    return 0;
#else
    return xbox_seh_try(fn, a, result);
#endif
}

/* A shade-only recipe names no piece: ready when the first world piece whose static buffer
 * reads (the walk from the root) holds real vertex array addresses. 0 while not, or when the
 * graph can't be read yet. */
static int shade_ready_walk(void *a)
{
    const uint32_t sgp = *(uint32_t *)a;
    uint32_t stack[512], root;
    int sp = 0, n = 0, tried = 0, ready = 0;
    root = MEM32(sgp + 0x28) ? MEM32(MEM32(sgp + 0x28)) : 0;
    if (root)
        stack[sp++] = root;
    while (sp > 0 && n++ < 40000 && tried < 64) {
        uint32_t node = stack[--sp], child = MEM32(node + 0x14), sib = MEM32(node + 0x18);
        if (mpc_node_is(node, "ndBGPushBuffer")) {
            uint32_t spb = node, arr[16], fmt[16], pb;
            int hops;
            for (hops = 0; hops < 8 && spb && !mpc_node_is(spb, "ndStaticPushBuffer"); hops++)
                spb = MEM32(spb + 0x1C);
            pb = hops < 8 && spb ? mpc_spb_data(spb, mpc_piece_slot(node)) : 0;
            tried++;
            if (pb && mpc_pb_arrays(pb, pb + MEM32(node + 0x70), arr, fmt)) {
                ready = arr[0] < 0x04000000u;
                break;
            }
        }
        if (sib && sp < 511)
            stack[sp++] = sib;
        if (child && sp < 511)
            stack[sp++] = child;
    }
    return ready;
}

static int shade_level_ready(uint32_t sgp)
{
    int ready = 0;
    return guarded(shade_ready_walk, &sgp, &ready) ? 0 : ready;
}

static int vis_marks(void *a)
{
    const uint32_t mask = *(uint32_t *)a;
    uint32_t part, bits;
    int i, n = 0;
    part = MEM32(0x0076FE00u) - 0x20u;
    bits = MEM32(0x0081BE58u);
    for (i = 0; i < mpc_npc; i++) {
        const Piece *p = &mpc_pc[i];
        uint32_t w = p->tail ? MEM32(p->tail) : 0, node, idx;
        int hops;
        if ((w & 3u) != 1u || (w & ~3u) < (mpc_block & 0x0FFFFFFCu)
            || (w & ~3u) >= ((mpc_block + BLOCK_BYTES) & 0x0FFFFFFCu))
            continue;                   /* not one of our jumps */
        node = part + p->off;
        if (!mpc_node_is(node, "ndBGPushBuffer"))
            continue;
        /* Only in its own pass (mask bit 1 = the pass): marking the Windmill's leaves (a second-pass
         * buffer) in the first pass ran an empty buffer and crashed (night 5). */
        if (!p->spb || p->slot != (int)((mask >> 1) & 1u) || !MEM32(p->spb + 0x30u + ((mask >> 1) & 1u) * 4u))
            continue;
        idx = MEM32(node + 0x78);
        if (bits && idx < 0x100000u)
            MEM8(bits + (idx >> 3)) |= (uint8_t)(0x80u >> (idx & 7u));
        for (hops = 0; hops < 8 && node; hops++) {
            if (p->spb_side && node == MEM32(p->spb + 0x1C))
                break;                  /* beside its buffer: up to the shared parent, no further */
            MEM16(node + 6) |= (uint16_t)mask;
            if (node == p->spb)
                break;
            node = MEM32(node + 0x1C);
        }
        n++;
    }
    return n;
}

/* Copies keep their own visibility (night 5, the user's cone report). A copy is drawn from its
 * source piece's closing word, so it went whenever the game culled that piece. The walk that
 * draws a static push buffer (0x003F3410, from 0x003F3510) takes a node only when its flags
 * (+6) hold every bit of the frame's mask (its second argument, [0x0081BD24]); a skipped node
 * takes its children with it. A piece's own handler (0x003F2FF0) then draws it only when its
 * bit (+0x78) is set in the bit array at [0x0081BE58] (else it jumps past the piece). So, from
 * the walk's entry: every piece whose closing word leads to one of our blocks, and its parents,
 * get the mask's bits and the piece its bit: a source piece and its copies are always drawn
 * (the GPU clips what is off screen; a handful of pieces). Undo puts the closing word back,
 * and the piece is culled again. */
void map_pieces_vis(uint32_t mask)
{
    static int logged;
    int n = 0;

    static int s_off = -1;
    berri_asset_draw(MEM32(g_esp + 4), mask);   /* (the walk's first argument; its entry hook calls this) */
    if (s_off < 0) {                        /* RECOMP_BERRI_OWNVIS=0: the old way (A/B) */
        const char *e = getenv("RECOMP_BERRI_OWNVIS");
        s_off = e && *e == '0';
    }
    if (s_off || !mpc_block || mpc_npc <= 0 || !mask)
        return;
    if (guarded(vis_marks, &mask, &n))
        return;
    if (n && !logged) {
        logged = 1;
        fprintf(stderr, "[BERRI] copies keep their own visibility: %d source pieces always drawn (mask %X)\n", n, mask);
    }
}

/* ── Applying it ──────────────────────────────────────────────────────────── */

static uint32_t s_wait_res;
int mpc_pending;

static void apply(int level)
{
    uint32_t sg = MEM32(0x0076FE00u) - 0x20u, mesh = mpc_level_mesh();
    int i;

    fprintf(stderr, "[BERRI] recipe on level %02X: scene graph %08X, mesh %08X\n", level, sg, mesh);
    mpc_ntri = mpc_lost = 0;
    for (i = 0; i < mpc_nops; i++) {
        const Op *o = &mpc_ops[i];
        mpc_nclip = o->nclip;
        memcpy(mpc_clip, o->clip, sizeof mpc_clip);
        mpc_caps = o->caps;
        switch (o->kind) {
        case OP_DRAW: mpc_op_draw(sg, o->piece, o->box, o->m); break;
        case OP_HIDE: mpc_op_hide(sg, o->piece, o->box); break;
        case OP_HITS: if (mesh) mpc_op_hits(mesh, o->box, o->minlen, o->maxlen, o->m); break;
        case OP_NOHITS: if (mesh) mpc_op_nohits(mesh, o->box, o->minlen, o->maxlen); break;
        case OP_TRI: if (mesh) op_tri(mesh, o); break;
        default:
            if (mpc_ed_op)
                mpc_ed_op(sg, o);
            break;
        }
    }
    mpc_nclip = 0;
    mpc_caps = 0;
    if (mesh)
        mpc_hits_finish(mesh);
    berri_asset_place();
    if (mesh)
        berri_asset_hits(mesh);
    fflush(stderr);
}

/* ── Entries from the game ────────────────────────────────────────────────── */

/* From the start of the level load, after cmap_level_loading. */
void map_pieces_level_loading(void)
{
    mpc_nops = 0;
    mpc_level = -1;
    berri_asset_reset();
    cmap_more_walls = recipe_tris;
    cmap_tri_gone = recipe_tri_gone;
    if (cmap_armed())                   /* a custom map picked in the map list reads its own text (custom_maps.c); */
        load_custom_map();              /* only what it changes in the world is ours */
    else
        cmap_text_reset();
    fflush(stderr);
}

/* From the end of the level load: its data isn't in place yet ([0x0076FE14] still leads to the
 * previous level, seen 2026-11-09), so the frame hook waits for it. */
void map_pieces_level_loaded(void)
{
    int i;
    cache_clear();
    mpc_used = 0;
    s_wait_res = MEM32(0x0076FE14u);
    mpc_pending = 0;
    for (i = 0; i < mpc_nops; i++)
        if (mpc_ops[i].kind < OP_CHARPOS || mpc_ops[i].kind == OP_SAY)
            mpc_pending = 1;
}

/* Every frame, on the game thread. */
void map_pieces_frame(void)
{
    if (mpc_pending && (int)MEM32(0x007FA1F8u) == mpc_level) {
        uint32_t res = MEM32(0x0076FE14u), sg = MEM32(0x0076FE00u);
        int i, ready = res && res != s_wait_res && sg;
        /* Ready when the first piece's static buffer holds real vertex array addresses
         * (authoring values until the vertex buffer's loader has run). */
        for (i = 0; ready && i < mpc_nops; i++) {
            if (mpc_ops[i].kind == OP_DRAW || mpc_ops[i].kind == OP_HIDE) {
                uint32_t node = sg - 0x20u + mpc_ops[i].piece, spb = node, arr[16], fmt[16], pb;
                int hops;
                if (!mpc_node_is(node, "ndBGPushBuffer")) {
                    ready = 0;
                    break;
                }
                for (hops = 0; hops < 8 && spb && !mpc_node_is(spb, "ndStaticPushBuffer"); hops++)
                    spb = MEM32(spb + 0x1C);
                if (hops == 8 || !spb) {    /* it stands beside its buffer (the Windmill's leaves) */
                    ready = shade_level_ready(sg - 0x20u);
                    break;
                }
                pb = mpc_spb_data(spb, mpc_piece_slot(node));
                if (!pb || !mpc_pb_arrays(pb, pb + MEM32(node + 0x70), arr, fmt)
                    || arr[0] >= 0x04000000u)
                    ready = 0;
                break;
            }
        }
        if (ready && i == mpc_nops) {            /* no draw or hide: a shade's own check */
            for (i = 0; i < mpc_nops && mpc_ops[i].kind != OP_SHADE; i++)
                ;
            if (i < mpc_nops)
                ready = shade_level_ready(sg - 0x20u);
        }
        if (ready) {
            mpc_pending = 0;
            apply((int)MEM32(0x007FA1F8u));
            if (mpc_ed_applied)
                mpc_ed_applied();
        }
    }
}
