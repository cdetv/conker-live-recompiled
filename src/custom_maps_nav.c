/*
 * The bot graph of a custom multiplayer map (src/custom_maps.c, to-do 444): made from the level's collision at every
 * load, as the story levels have none for the multiplayer's bots.
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "map_files.h"
#include "custom_maps.h"
#include "custom_maps_int.h"
#include "swim_bots.h"
#include "game_modes.h"
#include "open_fields.h"
#include "attack.h"
#include "nav_grid.h"                   /* the floor grid and its flood fill: the Berri Editor has the same */

void (*cmap_more_walls)(void (*cb)(void *, const float *), void *ctx);
int (*cmap_tri_gone)(const float *q);

/* ── The bot graph (nav_load_graph 0x0034A270's wrapper, after the game's own load) ───────────────────────────────
 * In a custom map's match the game has loaded the graph of the donor (the original multiplayer map whose rules the
 * custom map uses), the lanes of another world, into its 0xE000 block [0x0084B0E0] (1024 nodes of 0x38 bytes). Ours
 * replaces it, then the bands are built again (nav_build_bands 0x0034A4B0). Ours = the map text's "navgen [spacing]":
 * the sampler below, run at every load from the level's collision, so the same text gives the same graph. Without
 * navgen the donor's lanes are taken out (0 nodes): better idle bots than bots walking the donor's lanes through the
 * story level's walls. */

#define NAV_MAXN   1024
/* A node's radius (+0x0C) is its lane's width to the game: a bot aims up to half of it to the side of the node
 * (0x003751C0) and counts itself arrived within half of it (0x003724F0, bot +0x128). With 150 a bot could leave a node
 * 50-75 to its side and then walk a straight line to the next node past a cliff edge the link itself goes round.
 * With 64 (until 2026-12-19; the originals' median is 32-80 per map) a bot could stand for minutes: where the line to
 * its walking point crosses a surface's edge (a notch, a corner, a one-cell gap; our surfaces have more of them than the
 * originals') the point stays 50 ahead of it, and the fixed sideways offset then puts the aim within half the radius:
 * speed 0 for good. 20 cleared every such place (32 of 32 bots set down there left, against 6 of 27). */
#define NAV_NODE_W 20.0f
#define NAV_ROUTE_BEND 16.0f            /* how far a walked route's link may stray from the walk */

#define NAV_CARS 8
static struct { float at[2][3], dir[2]; int c[2], l[2], node[2]; } s_nav_car[NAV_CARS];
static int s_nav_ncar;                  /* the cable cars (below) */
static uint32_t s_patrol_own_tab;       /* ... and the ones the map's own patrol points were looked up on (job_patrol_own) */
static uint32_t s_patrol_tab;           /* the surfaces the patrol of our own was made for (cmap_job_patrol) */
static uint32_t s_front_tab;            /* ... and the places round the middle (job_patrol_front) */
static int s_nav_nodes, s_nav_links;    /* the last graph made (for the log and cmap_nav_nodes) */
static int8_t s_node_surf[NAV_MAXN];    /* each node's own surface (its group's outline holding it), -1 none */
static uint32_t s_nodesurf_tab;         /* the game's node -> surface table we last rewrote with it */
static void gates_links(void);
static uint32_t s_gates_tab;            /* the graph the gates' links were looked for in */
static int s_ngated;
static uint32_t s_guard_tab;            /* ... and the one the guards' areas were made for (cmap_job_areas) */
static uint32_t s_surf_hdr;             /* the bots' surfaces navgen made (guest), and how many */
static int s_surf_n;
static float s_nav_xyz[NAV_MAXN][4];    /* x y z radius */
static uint16_t s_nav_lk[NAV_MAXN][8];
static uint16_t s_nav_id[NAV_MAXN];     /* a "navid" line's id, else 0xFFFF = index + 1000 */
static uint16_t s_nav_lkf[NAV_MAXN][8]; /* each link's flags (8 = a one-way drop, 1 = jump), written at +0x14 + 4k */
#define NAV_RLINK_MAX 2048
static int s_nrlink, s_rlink[NAV_RLINK_MAX][3];  /* the walked routes' links: a, b, 0 / 1 a drop (8 | 1) / 2 a short drop (8) */

static int s_nav_solid;                 /* objects that never move among the last cmap_tris' triangles (the log) */

/* Every collision triangle in world units, through cb. */
void cmap_tris(void (*cb)(void *, const float *), void *ctx)
{
    uint32_t part[CMAP_PARTS_MAX], i;
    const int cnt = cmap_level_parts(part, CMAP_PARTS_MAX);
    float sc = cmap_level_scale();
    /* a multiplayer map's team fields (Spamono's command rooms) let their own side through: no walls to the bots' ground */
    const uint32_t res = cmap_story_level() >= 0x4B ? MEM32(0x0076FE14u) : 0, obj = va_ok(res) ? MEM32(res + 0x10u) : 0;
    const uint32_t rows = va_ok(obj) ? MEM32(obj + 4u) : 0, size = va_ok(rows) ? MEM16(obj + 8u) : 0, nrows = size >= 4u ? MEM16(obj + 0xAu) : 0;
    int j;
    if (!cnt)
        return;
    for (j = 0; j < cnt; j++) {
        uint32_t e = part[j], vtx = MEM32(e), tri = MEM32(e + 0x10u), n = MEM32(e + 0x14u);
        float s = sc / (float)(1 << MEM8(e + 5u));
        if (!va_ok(vtx) || !va_ok(tri) || n > 2000000u)
            continue;
        for (i = 0; i < n; i++) {
            uint32_t t = tri + i * 8u;
            float q[9];
            int k, c;
            if (MEM16(t + 6u) < nrows && open_fields_surface(rows + size * MEM16(t + 6u)))
                continue;
            for (k = 0; k < 3; k++) {
                uint32_t v = vtx + MEM16(t + (uint32_t)k * 2u) * 8u;
                for (c = 0; c < 3; c++)
                    q[k * 3 + c] = (float)(int16_t)MEM16(v + (uint32_t)c * 2u) * s;
            }
            if (cmap_tri_gone && cmap_tri_gone(q))
                continue;               /* a hidden world piece: it is still there only now */
            cb(ctx, q);
        }
    }
    cmap_walls(cb, ctx);                /* the map's invisible walls too: they reach the collision only after the load */
    s_nav_solid = cmap_solid_objects(cb, ctx);  /* shut doors, boards, barbed wire */
    if (cmap_more_walls)
        cmap_more_walls(cb, ctx);
}

/* Links kept off edges. A bot is ~35 across and walks a link straight: one that hugs a ledge, a log or the end of a
 * bridge's beam snags it. With s_nav_minclear > 0 every cell of the walk must be that many cells from an edge (g->dist:
 * 1 = an edge cell), except within that many cells of either end (the nodes themselves). */
static int s_nav_minclear;

/* The straight walk a -> b (cell, layer): 1 when it stays on reachable floor (a diagonal step
 * goes through either side cell). */
static int nav_line(const NavGrid *g, int ca, int la, int cb, int lb)
{
    float ax = (ca % g->w) + 0.5f, az = (ca / g->w) + 0.5f, bx = (cb % g->w) + 0.5f, bz = (cb / g->w) + 0.5f;
    int steps = (int)(sqrtf((bx - ax) * (bx - ax) + (bz - az) * (bz - az)) * 3.0f) + 1, i, c = ca, l = la;
    const int mc = s_nav_minclear;
    for (i = 1; i <= steps; i++) {
        float t = (float)i / steps;
        int n = (int)(az + (bz - az) * t) * g->w + (int)(ax + (bx - ax) * t), nl;
        if (n == c)
            continue;
        if (n % g->w != c % g->w && n / g->w != c / g->w) {     /* diagonal */
            int s1 = (c / g->w) * g->w + n % g->w, s2 = (n / g->w) * g->w + c % g->w, m;
            if ((m = nav_move(g, c, l, s1)) >= 0 && (nl = nav_move(g, s1, m, n)) >= 0) {
            } else if ((m = nav_move(g, c, l, s2)) >= 0 && (nl = nav_move(g, s2, m, n)) >= 0) {
            } else {
                return 0;
            }
        } else if ((nl = nav_move(g, c, l, n)) < 0) {
            return 0;
        }
        if (!g->reach[(size_t)n * NAV_LAYERS + nl])
            return 0;
        if (mc > 0 && g->dist[(size_t)n * NAV_LAYERS + nl] < mc) {
            const int nx = n % g->w, nz = n / g->w;
            const int da = abs(nx - ca % g->w) > abs(nz - ca / g->w) ? abs(nx - ca % g->w) : abs(nz - ca / g->w);
            const int db = abs(nx - cb % g->w) > abs(nz - cb / g->w) ? abs(nx - cb % g->w) : abs(nz - cb / g->w);
            if (da > mc && db > mc)
                return 0;
        }
        c = n;
        l = nl;
    }
    return c == cb && l == lb;
}

/* Every floor under drowning water marked (the map text's "drown" lines, read just before: the water objects exist by
 * the time the bot graph is built), so no node or link goes there: per (cell, layer) the nearest water surface above the
 * floor, as drown_frame measures a player; more than 30 above = deadly. Returns the count. */
static uint32_t nav_water(NavGrid *g)
{
    float *above;
    int k, t;
    if (!cm_ndrown)
        return 0;
    if (!cm_water_state)
        cm_water_load();
    above = nav_water_begin(g);
    if (!above)
        return 0;
    for (k = 0; k < cm_ndrown; k++) {
        if (!cm_drown_name[k][0])
            nav_water_box(g, above, cm_drown[k]);
        else
            for (t = cm_wt_first[k]; t < cm_wt_first[k] + cm_wt_n[k]; t++)
                nav_water_tri(g, above, cm_wt[t].a, cm_wt[t].b, cm_wt[t].c);
    }
    return nav_water_end(g, above);
}

/* The bots' ways out of the water to swim in (swim_bots.c), once the reached ground is known. */
static void nav_swim(const NavGrid *g)
{
    int k, t;
    swim_ways_forget();
    for (k = 0; k < cm_ndrown; k++)
        for (t = cm_wt_first[k]; cm_drown_swim(k) && t < cm_wt_first[k] + cm_wt_n[k]; t++)
            swim_ways_water(g, cm_wt[t].a, cm_wt[t].b, cm_wt[t].c);
    swim_ways_make(g);
}

static uint32_t s_lava_cells;
static void lava_tri(void *g, const float *q) { s_lava_cells += nav_deadly_tri(g, q, q + 3, q + 6); }

/* The graph's pieces: nodes joined by links (union-find); the log names the sizes, largest first. */
static void nav_parts(int nn)
{
    static int up[NAV_MAXN], size[NAV_MAXN];
    int i, j, parts = 0, best[4] = { 0, 0, 0, 0 };
    for (i = 0; i < nn; i++)
        up[i] = i;
    for (i = 0; i < nn; i++)
        for (j = 0; j < 8; j++)
            if (s_nav_lk[i][j] != 0xFFFF) {
                int a = i, b = s_nav_lk[i][j];
                while (up[a] != a)
                    a = up[a] = up[up[a]];
                while (up[b] != b)
                    b = up[b] = up[up[b]];
                if (a != b)
                    up[a] = b;
            }
    memset(size, 0, sizeof size);
    for (i = 0; i < nn; i++) {
        int a = i;
        while (up[a] != a)
            a = up[a];
        if (!size[a]++)
            parts++;
    }
    for (i = 0; i < nn; i++)                /* the four largest */
        for (j = 0; j < 4; j++)
            if (size[i] > best[j]) {
                memmove(&best[j + 1], &best[j], (size_t)(3 - j) * sizeof best[0]);
                best[j] = size[i];
                break;
            }
    fprintf(stderr, "[CMAP] navgen: %d separate parts (largest %d %d %d %d nodes)\n", parts, best[0], best[1], best[2],
            best[3]);
    {                                   /* each multiplayer piece (spawn, flag, ...): the part of its nearest node */
        uint32_t body = MEM32(0x0076FE00u), t = body ? MEM32(body + 0x10u) : 0;
        uint32_t nl = t && va_ok(t) ? MEM32(t) : 0, ent = nl ? MEM32(t + 4u) : 0, k;
        float sc = cmap_level_scale();
        for (k = 0; k < nl && k < 8192u; k++) {
            uint32_t nm = MEM32(ent + k * 12u), ob = MEM32(ent + k * 12u + 8u);
            const char *name, *p;
            float lp[3], bd = 1e12f;
            int bj = -1, a;
            if (!nm || !va_ok(nm) || !ob || !va_ok(ob))
                continue;
            name = (const char *)XBOX_PTR(nm);
            if (!(p = strstr(name, "|MP_")) || strstr(name, "CAMERA"))
                continue;
            lp[0] = MEMF(ob + 0x0Cu) * sc;
            lp[1] = MEMF(ob + 0x10u) * sc;
            lp[2] = MEMF(ob + 0x14u) * sc;
            for (i = 0; i < nn; i++) {
                const float dx = s_nav_xyz[i][0] - lp[0], dy = s_nav_xyz[i][1] - lp[1], dz = s_nav_xyz[i][2] - lp[2];
                const float d = dx * dx + dz * dz + 4.0f * dy * dy;
                if (d < bd) {
                    bd = d;
                    bj = i;
                }
            }
            if (bj < 0)
                continue;
            for (a = bj; up[a] != a; a = up[a])
                ;
            fprintf(stderr, "[CMAP] navgen: %.40s at %.0f %.0f %.0f: part %d (%d nodes), its node %.0f away\n", p + 1,
                    lp[0], lp[1], lp[2], a, size[a], sqrtf(bd));
        }
    }
}

/* The seeds of the last flood fill (for the dump). */
#define NAV_MAXSEED 64
static int s_nseed;
static char s_seed_name[NAV_MAXSEED][48];
static float s_seed_xyz[NAV_MAXSEED][3];
static int s_seed_cl[NAV_MAXSEED][2];

static void nav_seed_note(const char *name, const float *p, int c, int l)
{
    if (s_nseed >= NAV_MAXSEED)
        return;
    snprintf(s_seed_name[s_nseed], sizeof s_seed_name[0], "%s", name);
    memcpy(s_seed_xyz[s_nseed], p, sizeof s_seed_xyz[0]);
    s_seed_cl[s_nseed][0] = c;
    s_seed_cl[s_nseed][1] = l;
    s_nseed++;
}

/* RECOMP_CMAP_NAVDUMP=<file>: the grid as navgen saw it, to see where a graph splits and why. "BNAV", the format 4,
 * the floors a cell has L (int32), w h (int32), cell x0 z0 (float), the floors (w*h*L float, NAN = none), drowning
 * (w*h*L u8), reached (w*h*L u8), the four steps of every floor (w*h*L*4 u8: nav_move_why, 0xFF = no floor; directions -x +x -z +z), the seeds (int32 n;
 * name[48] x y z c l), the nodes (int32 n; x y z r c l), their links (n*8 u16), the surfaces and each node's own
 * (below). */
static void nav_dump(const NavGrid *g, int nn, const int *node_c, const int *node_l)
{
    const char *path = getenv("RECOMP_CMAP_NAVDUMP");
    const uint32_t cells = (uint32_t)(g->w * g->h);
    static const uint8_t zero[4096];
    uint8_t *mv;
    FILE *f;
    uint32_t c;
    int i;
    if (!path || !*path)
        return;
    mv = malloc((size_t)cells * NAV_LAYERS * 4);
    if (!mv || !(f = fopen(path, "wb"))) {
        free(mv);
        fprintf(stderr, "[CMAP] navgen: dump to %s failed\n", path);
        return;
    }
    memset(mv, 0xFF, (size_t)cells * NAV_LAYERS * 4);
    for (c = 0; c < cells; c++) {
        const int nb4[4] = { -1, 1, -g->w, g->w };
        int l, d;
        for (l = 0; l < NAV_LAYERS && g->fl[(size_t)c * NAV_LAYERS + l] == g->fl[(size_t)c * NAV_LAYERS + l]; l++)
            for (d = 0; d < 4; d++) {
                const int n = (int)c + nb4[d];
                mv[((size_t)c * NAV_LAYERS + l) * 4 + d] = (uint8_t)(n < 0 || n >= (int)cells
                    || (d < 2 && n / g->w != (int)c / g->w) ? 0xFE : nav_move_why(g, (int)c, l, n));
            }
    }
    fwrite("BNAV", 1, 4, f);
    i = 4; fwrite(&i, 4, 1, f);
    i = NAV_LAYERS; fwrite(&i, 4, 1, f);
    fwrite(&g->w, 4, 1, f); fwrite(&g->h, 4, 1, f);
    fwrite(&g->cell, 4, 1, f); fwrite(&g->x0, 4, 1, f); fwrite(&g->z0, 4, 1, f);
    fwrite(g->fl, sizeof(float), (size_t)cells * NAV_LAYERS, f);
    if (g->deadly)
        fwrite(g->deadly, 1, (size_t)cells * NAV_LAYERS, f);
    else
        for (c = 0; c < cells * NAV_LAYERS; c += sizeof zero)
            fwrite(zero, 1, cells * NAV_LAYERS - c < sizeof zero ? cells * NAV_LAYERS - c : sizeof zero, f);
    fwrite(g->reach, 1, (size_t)cells * NAV_LAYERS, f);
    fwrite(mv, 1, (size_t)cells * NAV_LAYERS * 4, f);
    fwrite(&s_nseed, 4, 1, f);
    for (i = 0; i < s_nseed; i++) {
        fwrite(s_seed_name[i], 1, 48, f);
        fwrite(s_seed_xyz[i], 4, 3, f);
        fwrite(s_seed_cl[i], 4, 2, f);
    }
    fwrite(&nn, 4, 1, f);
    for (i = 0; i < nn; i++) {
        fwrite(s_nav_xyz[i], 4, 4, f);
        fwrite(&node_c[i], 4, 1, f);
        fwrite(&node_l[i], 4, 1, f);
    }
    fwrite(s_nav_lk, sizeof s_nav_lk[0], (size_t)nn, f);
    {   /* the bots' surfaces, read back from the block: int32 n; each s16 box[6], int32 rings (the outline, then the
         * holes), each int32 points, then x z floats */
        const int ns = s_surf_hdr ? (int)(int16_t)MEM16(s_surf_hdr + 4u) : 0;
        fwrite(&ns, 4, 1, f);
        for (i = 0; i < ns; i++) {
            const uint32_t rec = MEM32(MEM32(s_surf_hdr) + (uint32_t)i * 4u);
            const int nh = (int16_t)MEM16(rec + 0x10u), nr = 1 + nh;
            int r, j;
            for (j = 0; j < 6; j++) {
                const int16_t v = (int16_t)MEM16(rec + 0x1Cu + (uint32_t)j * 2u);
                fwrite(&v, 2, 1, f);
            }
            fwrite(&nr, 4, 1, f);
            for (r = 0; r < nr; r++) {
                const uint32_t ring = r == 0 ? rec + 4u : MEM32(rec + 0x0Cu) + (uint32_t)(r - 1) * 8u;
                const uint32_t pts = MEM32(ring);
                const int np = (int16_t)MEM16(ring + 4u);
                fwrite(&np, 4, 1, f);
                for (j = 0; j < np; j++) {
                    const float xz[2] = { MEMF(pts + (uint32_t)j * 16u), MEMF(pts + (uint32_t)j * 16u + 8u) };
                    fwrite(xz, 4, 2, f);
                }
            }
        }
    }
    fwrite(&nn, 4, 1, f);               /* each node's own surface (s_node_surf), int8 */
    fwrite(s_node_surf, 1, (size_t)nn, f);
    fclose(f);
    free(mv);
    fprintf(stderr, "[CMAP] navgen: grid dumped to %s\n", path);
}

/* Join the graph's parts through the flood fill. The straight-link rule leaves parts the ground joins (the Windmill: 29
 * parts over one reached region; the spiral path up Poo Mountain, lanes between rocks): nodes that stand on floor one
 * flood reached have a walk between them. Every reached floor takes its nearest node (a BFS from all nodes at once);
 * where two floors side by side belong to nodes of different parts, the walk node -> floor | floor -> node joins those
 * parts. The shortest such walks first, one per pair of parts still apart (Kruskal); each walk becomes straight links,
 * with a new node wherever it bends (from each node the farthest point of the walk a straight line reaches both ways, at
 * most 1.2 x spacing). Returns the node count. */
typedef struct { uint32_t cost, s, t; } NavJoin;

static int nav_join_cmp(const void *a, const void *b)
{
    const NavJoin *x = a, *y = b;
    return x->cost < y->cost ? -1 : x->cost > y->cost;
}

static int nav_uf(int *up, int a)
{
    while (up[a] != a)
        a = up[a] = up[up[a]];
    return a;
}

static int nav_nlinks(int a)
{
    int j, n = 0;
    for (j = 0; j < 8; j++)
        n += s_nav_lk[a][j] != 0xFFFF;
    return n;
}

static void nav_link_add(int a, int b)
{
    int la = nav_nlinks(a), lb = nav_nlinks(b), j;
    for (j = 0; j < la; j++)
        if (s_nav_lk[a][j] == b)
            return;
    s_nav_lk[a][la] = (uint16_t)b;
    s_nav_lk[b][lb] = (uint16_t)a;
    s_nav_links++;
}

static int nav_join(const NavGrid *g, int nn, int *node_c, int *node_l, float spacing)
{
    int made = 0;
    const uint32_t cells = (uint32_t)(g->w * g->h), ns = cells * NAV_LAYERS;
    const int nb4[4] = { -1, 1, -g->w, g->w };
    static int up[NAV_MAXN];
    static uint32_t path[16384];
    static int cut[2048];
    int32_t *own = malloc((size_t)ns * 4), *par = malloc((size_t)ns * 4);
    uint16_t *dd = malloc((size_t)ns * 2);
    uint32_t *q = malloc((size_t)ns * 4), qh = 0, qt = 0, e, nj = 0, cap = 0, k;
    NavJoin *jn = NULL;
    int i, j, joins = 0, nn0 = nn, skipped = 0;
    const int K = (int)(spacing * 1.7f / g->cell);
    const float seg2 = spacing * 1.2f * spacing * 1.2f;
    if (!own || !par || !dd || !q)
        goto done;
    for (i = 0; i < nn; i++)
        up[i] = i;
    for (i = 0; i < nn; i++)
        for (j = 0; j < 8; j++)
            if (s_nav_lk[i][j] != 0xFFFF) {
                int a = nav_uf(up, i), b = nav_uf(up, s_nav_lk[i][j]);
                if (a != b)
                    up[a] = b;
            }
    for (i = 0, j = 0; i < nn; i++)
        j += nav_uf(up, i) == i;
    fprintf(stderr, "[CMAP] navgen: %d separate parts from straight links\n", j);
    memset(own, 0xFF, (size_t)ns * 4);
    for (i = 0; i < nn; i++) {
        const uint32_t s = (uint32_t)node_c[i] * NAV_LAYERS + (uint32_t)node_l[i];
        if (own[s] < 0) {
            own[s] = i;
            par[s] = -1;
            dd[s] = 0;
            q[qt++] = s;
        }
    }
    while (qh < qt) {                       /* every reached floor: its nearest node */
        const uint32_t s = q[qh++];
        const int c = (int)(s / NAV_LAYERS), l = (int)(s % NAV_LAYERS);
        int d;
        for (d = 0; d < 4; d++) {
            const int n = c + nb4[d];
            int nl;
            uint32_t t;
            if (n < 0 || n >= (int)cells || (d < 2 && n / g->w != c / g->w))
                continue;
            if ((nl = nav_move(g, c, l, n)) < 0)
                continue;
            t = (uint32_t)n * NAV_LAYERS + (uint32_t)nl;
            if (!g->reach[t] || own[t] >= 0)
                continue;
            own[t] = own[s];
            par[t] = (int32_t)s;
            dd[t] = dd[s] < 0xFFFE ? (uint16_t)(dd[s] + 1) : dd[s];
            q[qt++] = t;
        }
    }
    for (e = 0; e < qt; e++) {              /* the borders between parts */
        const uint32_t s = q[e];
        const int c = (int)(s / NAV_LAYERS), l = (int)(s % NAV_LAYERS);
        int d;
        for (d = 0; d < 4; d++) {
            const int n = c + nb4[d];
            int nl;
            uint32_t t;
            if (n < 0 || n >= (int)cells || (d < 2 && n / g->w != c / g->w))
                continue;
            if ((nl = nav_move(g, c, l, n)) < 0)
                continue;
            t = (uint32_t)n * NAV_LAYERS + (uint32_t)nl;
            if (own[t] < 0 || nav_uf(up, own[s]) == nav_uf(up, own[t]))
                continue;
            if (nj == cap) {
                NavJoin *m = realloc(jn, (size_t)(cap ? cap * 2 : 4096) * sizeof *jn);
                if (!m)
                    goto done;
                jn = m;
                cap = cap ? cap * 2 : 4096;
            }
            jn[nj].cost = (uint32_t)dd[s] + dd[t] + 1u;
            jn[nj].s = s;
            jn[nj].t = t;
            nj++;
        }
    }
    if (nj)
        qsort(jn, nj, sizeof *jn, nav_join_cmp);
    for (k = 0; k < nj && nn < NAV_MAXN; k++) {
        const int na = own[jn[k].s], nb = own[jn[k].t];
        int pa = nav_uf(up, na), pb = nav_uf(up, nb), m = 0, ncut = 0, cur, x, sa = 0, sb = 0;
        if (pa == pb)
            continue;
        for (x = (int)jn[k].s; x >= 0 && m < 8192; x = par[x])
            path[m++] = (uint32_t)x;
        if (x >= 0) {
            skipped++;
            continue;
        }
        for (i = 0; i < m / 2; i++) {        /* node A first */
            const uint32_t t = path[i];
            path[i] = path[m - 1 - i];
            path[m - 1 - i] = t;
        }
        for (x = (int)jn[k].t; x >= 0 && m < 16384; x = par[x])
            path[m++] = (uint32_t)x;
        if (x >= 0 || nav_nlinks(na) >= 8 || nav_nlinks(nb) >= 8) {
            skipped++;
            continue;
        }
        /* the walk as straight pieces: from each point, the farthest one a straight walk reaches both ways */
        for (cur = 0; cur < m - 1 && ncut < 2048;) {
            const int ca = (int)(path[cur] / NAV_LAYERS), la = (int)(path[cur] % NAV_LAYERS);
            int best = cur + 1, jj, pass;
            for (pass = 0; pass < 2 && best == cur + 1; pass++) {   /* off the edges first, then as it goes */
                s_nav_minclear = pass == 0 ? 2 : 0;
                for (jj = cur + K < m - 1 ? cur + K : m - 1; jj > cur + 1; jj--) {
                    const int cb = (int)(path[jj] / NAV_LAYERS), lb = (int)(path[jj] % NAV_LAYERS);
                    const float dx = (float)(cb % g->w - ca % g->w) * g->cell, dz = (float)(cb / g->w - ca / g->w) * g->cell;
                    if (dx * dx + dz * dz > seg2)
                        continue;
                    if (nav_line(g, ca, la, cb, lb) && nav_line(g, cb, lb, ca, la)) {
                        best = jj;
                        break;
                    }
                }
            }
            s_nav_minclear = 0;
            cut[ncut++] = best;
            cur = best;
        }
        if (cur != m - 1 || nn + ncut - 1 > NAV_MAXN) {
            skipped++;
            continue;
        }
        {                                   /* new nodes at the bends (the last cut is node B itself) */
            int last = na, r;
            made = 0;
            for (i = 0; i < ncut; i++) {
                int nd;
                if (i == ncut - 1) {
                    nd = nb;
                } else {
                    const uint32_t s = path[cut[i]];
                    const int c = (int)(s / NAV_LAYERS);
                    for (r = 0; r < nn && !(node_c[r] == c && node_l[r] == (int)(s % NAV_LAYERS) && nav_nlinks(r) <= 6); r++)
                        ;                       /* another walk bends here too: its node, never a second one at the same place (the
                                                 * bots take the nearest, the lower number, and turned back there for ever) */
                    if (r < nn) {
                        nd = r;
                        if (nav_uf(up, nd) != nav_uf(up, nb))
                            up[nav_uf(up, nd)] = nav_uf(up, nb);
                    } else {
                        nd = nn++;
                        made++;
                        s_nav_xyz[nd][0] = g->x0 + ((c % g->w) + 0.5f) * g->cell;
                        s_nav_xyz[nd][1] = g->fl[s] + 10.0f;
                        s_nav_xyz[nd][2] = g->z0 + ((c / g->w) + 0.5f) * g->cell;
                        s_nav_xyz[nd][3] = fminf((float)(g->dist[s] ? g->dist[s] : 1) * g->cell, NAV_NODE_W);
                        node_c[nd] = c;
                        node_l[nd] = (int)(s % NAV_LAYERS);
                        up[nd] = nd;
                    }
                }
                if (nd != last)
                    nav_link_add(last, nd);
                last = nd;
            }
        }
        sa = nav_uf(up, na);
        sb = nav_uf(up, nb);
        for (i = nn - made; i < nn; i++)
            up[i] = sb;
        if (sa != sb)
            up[sa] = sb;
        joins++;
        fprintf(stderr, "[CMAP] navgen: join %d: %.0f %.0f %.0f to %.0f %.0f %.0f, a walk of %d floors, %d new "
                "node(s)\n", joins, s_nav_xyz[na][0], s_nav_xyz[na][1], s_nav_xyz[na][2], s_nav_xyz[nb][0],
                s_nav_xyz[nb][1], s_nav_xyz[nb][2], m, made);
    }
    fprintf(stderr, "[CMAP] navgen: %d join(s) through the flood fill, %d new nodes (%u borders between parts, "
            "%d skipped)\n", joins, nn - nn0, nj, skipped);
done:
    free(jn);
    free(own); free(par); free(dd); free(q);
    return nn;
}

/* The bots' surfaces (cmap_surface_make), one per group of linked nodes (nav_clusters): each is the floor nearest its
 * nodes by walking (a BFS from every node at once; floor only reachable one way, such as the SHC spawn patch, is taken by
 * a neighbour that steps into it), traced round its cells' edges into rings (the outline; rings the other way round =
 * holes), corners in straight runs dropped, then thinned (Douglas-Peucker, 0.6 of a cell). A surface's height band: its
 * floors from 60 under to 120 over. Drowning floor is never reached, so no surface covers water: a bot walks straight
 * only inside one surface, between them it follows the graph. Written into the guest block here (the grid is gone after
 * navgen); cmap_surface_make hands it to the game. */

typedef struct { int x, z; } NavPt;

static int nav_dp(const NavPt *p, int a, int b, float tol, uint8_t *keep)
{
    int i, best = -1;
    float bd = tol, dx = (float)(p[b].x - p[a].x), dz = (float)(p[b].z - p[a].z), l = sqrtf(dx * dx + dz * dz);
    for (i = a + 1; i < b; i++) {
        float d = l > 0.0f ? fabsf((float)(p[i].x - p[a].x) * dz - (float)(p[i].z - p[a].z) * dx) / l
                           : sqrtf((float)((p[i].x - p[a].x) * (p[i].x - p[a].x) + (p[i].z - p[a].z) * (p[i].z - p[a].z)));
        if (d > bd) {
            bd = d;
            best = i;
        }
    }
    if (best < 0)
        return 0;
    keep[best] = 1;
    return nav_dp(p, a, best, tol, keep) + nav_dp(p, best, b, tol, keep) + 1;
}

/* The game keeps each node's surface as a signed byte ([0x0084B330] + 0x8DF8, built by 0x00371630 at the match's start;
 * the mover 0x003751C0 indexes the surface list with it unchecked): at most 127 surfaces. One per node (243 on the
 * Windmill) wraps past 127 and crashes the mover. So nodes are grouped: linked neighbours, k at a time (BFS along the
 * links), a lone node into a linked neighbour's group, k raised until there are at most maxc. */
static int nav_clusters(int nn, int *clu, int maxc)
{
    static int qq[NAV_MAXN], size[NAV_MAXN], map[NAV_MAXN];
    int k, i, j;
    for (k = (nn + maxc - 1) / maxc; k <= nn; k++) {
        int ncl = 0, n = 0;
        for (i = 0; i < nn; i++)
            clu[i] = -1;
        for (i = 0; i < nn; i++) {
            int qh = 0, qt = 0, cnt = 1;
            if (clu[i] >= 0)
                continue;
            clu[i] = ncl;
            qq[qt++] = i;
            while (qh < qt && cnt < k) {
                const int a = qq[qh++];
                for (j = 0; j < 8 && cnt < k; j++) {
                    const int b = s_nav_lk[a][j];
                    if (b == 0xFFFF || clu[b] >= 0)
                        continue;
                    clu[b] = ncl;
                    qq[qt++] = b;
                    cnt++;
                }
            }
            size[ncl++] = cnt;
        }
        for (i = 0; i < nn; i++)
            if (size[clu[i]] == 1)
                for (j = 0; j < 8; j++) {
                    const int b = s_nav_lk[i][j];
                    if (b != 0xFFFF && clu[b] != clu[i]) {
                        size[clu[i]] = 0;
                        size[clu[b]]++;
                        clu[i] = clu[b];
                        break;
                    }
                }
        for (i = 0; i < ncl; i++)
            map[i] = size[i] > 0 ? n++ : -1;
        for (i = 0; i < nn; i++)
            clu[i] = map[clu[i]];
        if (n <= maxc)
            return n;
    }
    return 0;
}

/* Two neighbouring cells' floors (cell, layer) a bot steps between, either way (nav_surfaces' cuts). */
static int nav_cell_link(const NavGrid *g, int ca, int la, int cb, int lb)
{
    return nav_move(g, ca, la, cb) == lb || nav_move(g, cb, lb, ca) == la;
}

/* The flags and the places they are brought to. */
static int nav_flag_places(float (*p)[3], int max)
{
    int n = cm_guard_places(0, p, 8), i, k;
    n += cm_guard_places(1, p + n, 8);
    n += cm_guard_places(2, p + n, 8);
    for (i = 0; i < cm_ntp && n < max; i++, n++)
        for (k = 0; k < 3; k++)
            p[n][k] = (float)cm_tp[i][3 + k];
    return n;
}

/* The same for a place in the ring's own units (cells). */
static int nav_ring_at(const NavPt *p, int n, float x, float z)
{
    int j, in = 0;
    for (j = 0; j < n; j++) {
        const NavPt u = p[j], v = p[(j + 1) % n];
        if (((float)u.z > z) != ((float)v.z > z) && x < (float)(v.x - u.x) * (z - (float)u.z) / (float)(v.z - u.z) + (float)u.x)
            in = !in;
    }
    return in;
}

/* Even-odd: (px, pz) in doubled corner units inside ring p (corner units). */
static int nav_ring_has(const NavPt *p, int n, int px, int pz)
{
    int j, in = 0;
    for (j = 0; j < n; j++) {
        const NavPt u = p[j], v = p[(j + 1) % n];
        if ((2 * u.z > pz) != (2 * v.z > pz)
            && (double)px < (double)(2 * v.x - 2 * u.x) * (double)(pz - 2 * u.z) / (double)(2 * v.z - 2 * u.z) + 2.0 * u.x)
            in = !in;
    }
    return in;
}

/* The floors along a link a -> b (cell, layer each; the reached floor in each cell nearest the line's height, within
 * 60), a side cell at each diagonal step so the strip stays 4-connected, appended to cor[] (cell * NAV_LAYERS +
 * layer). */
static void nav_corridor_cell(const NavGrid *g, int cell, float y, uint32_t *cor, int *ncor);
static void nav_corridor(const NavGrid *g, int ca, int la, int cb, int lb, uint32_t *cor, int *ncor, int cap, int wide)
{
    const float ax = (ca % g->w) + 0.5f, az = (ca / g->w) + 0.5f, bx = (cb % g->w) + 0.5f, bz = (cb / g->w) + 0.5f;
    const float ya = g->fl[(size_t)ca * NAV_LAYERS + la], yb = g->fl[(size_t)cb * NAV_LAYERS + lb];
    const int steps = (int)(sqrtf((bx - ax) * (bx - ax) + (bz - az) * (bz - az)) * 3.0f) + 1;
    int i, prev = -1;
    for (i = 0; i <= steps && *ncor < cap - 2; i++) {
        const float t = (float)i / (float)steps, y = ya + (yb - ya) * t;
        const int n = (int)(az + (bz - az) * t) * g->w + (int)(ax + (bx - ax) * t);
        int pass, cell;
        if (n == prev)
            continue;
        if (wide > 0) {     /* a drop's corridor: every cell within `wide` of the line too (nav_surfaces) */
            int dx, dz;
            for (dz = -wide; dz <= wide && *ncor < cap - 2; dz++)
                for (dx = -wide; dx <= wide && *ncor < cap - 2; dx++) {
                    const int nx = n % g->w + dx, nz = n / g->w + dz;
                    if ((dx || dz) && nx >= 0 && nz >= 0 && nx < g->w && nz < g->h)
                        nav_corridor_cell(g, nz * g->w + nx, y, cor, ncor);
                }
        }
        for (pass = 0; pass < 2; pass++) {
            int k, best = -1;
            float bd = 60.0f;
            if (pass == 0) {
                /* a diagonal step: the side cell first (either one with a floor near the line) */
                if (prev < 0 || n % g->w == prev % g->w || n / g->w == prev / g->w)
                    continue;
                cell = (prev / g->w) * g->w + n % g->w;
                for (k = 0; k < NAV_LAYERS; k++) {
                    const size_t sl = (size_t)cell * NAV_LAYERS + (size_t)k;
                    if (g->reach[sl] && fabsf(g->fl[sl] - y) <= bd)
                        break;
                }
                if (k == NAV_LAYERS)
                    cell = (n / g->w) * g->w + prev % g->w;
            } else {
                cell = n;
            }
            for (k = 0; k < NAV_LAYERS; k++) {
                const size_t sl = (size_t)cell * NAV_LAYERS + (size_t)k;
                if (g->reach[sl] && fabsf(g->fl[sl] - y) <= bd) {
                    bd = fabsf(g->fl[sl] - y);
                    best = k;
                }
            }
            /* no reached floor near the line: any floor there (a walked route crosses ground the flood never took, such
             * as a dip the player jumped), else the link's surface has a gap */
            for (k = 0; best < 0 && k < NAV_LAYERS; k++) {
                const size_t sl = (size_t)cell * NAV_LAYERS + (size_t)k;
                if (g->fl[sl] == g->fl[sl] && fabsf(g->fl[sl] - y) <= 60.0f && (!g->deadly || !g->deadly[sl]))
                    best = k;
            }
            /* no floor at all (a steep face: a walked drop's side, the cells between its ledges): the cell still belongs
             * to the corridor (layer 0, no height), else the surface has a notch there that stops the carrot (the point
             * a bot steers for) of one that landed on a ledge half-way down */
            if (best < 0 && g->fl[(size_t)cell * NAV_LAYERS] != g->fl[(size_t)cell * NAV_LAYERS])
                best = 0;
            if (best >= 0)
                cor[(*ncor)++] = (uint32_t)cell * NAV_LAYERS + (uint32_t)best;
        }
        prev = n;
    }
}

/* One cell of a corridor: the reached floor nearest the line's height y (within 60), else any floor within 60 (not
 * under drowning water), else, when the cell has no floor at all, the cell itself (layer 0). A floor far from the
 * line (ground 100 below a ledge) is not taken. */
static void nav_corridor_cell(const NavGrid *g, int cell, float y, uint32_t *cor, int *ncor)
{
    int k, best = -1;
    float bd = 60.0f;
    for (k = 0; k < NAV_LAYERS; k++) {
        const size_t sl = (size_t)cell * NAV_LAYERS + (size_t)k;
        if (g->reach[sl] && fabsf(g->fl[sl] - y) <= bd) {
            bd = fabsf(g->fl[sl] - y);
            best = k;
        }
    }
    for (k = 0; best < 0 && k < NAV_LAYERS; k++) {
        const size_t sl = (size_t)cell * NAV_LAYERS + (size_t)k;
        if (g->fl[sl] == g->fl[sl] && fabsf(g->fl[sl] - y) <= 60.0f && (!g->deadly || !g->deadly[sl]))
            best = k;
    }
    if (best < 0 && g->fl[(size_t)cell * NAV_LAYERS] != g->fl[(size_t)cell * NAV_LAYERS])
        best = 0;
    if (best >= 0)
        cor[(*ncor)++] = (uint32_t)cell * NAV_LAYERS + (uint32_t)best;
}

/* Corners of a written outline (or hole) nearer than 40 to a link inside its surface go out to 40. The mover (0x003751C0)
 * tests the straight line from the bot, not from the node, to the next node against the outline: a corner that all but
 * touches the link cuts that line for a bot a few units beside it, and the mover sends him back to the node behind; there
 * the way is free again, so he turns round for ever (Spamono's three stands, 2026-12-28). */
#define NAV_LINK_CLEAR 40.0f
static int nav_cars_flood(NavGrid *g, uint32_t *queue, uint32_t *qt);
static int nav_ring_in(const float (*p)[2], int n, float x, float z)
{
    int j, in = 0;
    for (j = 0; j < n; j++) {
        const float *u = p[j], *v = p[(j + 1) % n];
        if ((u[1] > z) != (v[1] > z) && x < (v[0] - u[0]) * (z - u[1]) / (v[1] - u[1]) + u[0])
            in = !in;
    }
    return in;
}
static int nav_ring_clear(uint32_t pts, int n, int hole, int nn, int surf)
{
    float (*src)[2] = malloc((size_t)n * sizeof *src);
    int a, k, v, moved = 0;
    if (!src)
        return 0;
    for (v = 0; v < n; v++) {
        src[v][0] = MEMF(pts + 16u * (uint32_t)v);
        src[v][1] = MEMF(pts + 16u * (uint32_t)v + 8u);
    }
    for (a = 0; a < nn; a++)
        for (k = 0; k < 8 && s_node_surf[a] == surf; k++) {
            const int b = s_nav_lk[a][k];
            float ux, uz, l;
            if (b == 0xFFFF)
                break;
            if (b >= nn || s_node_surf[b] != surf)
                continue;
            ux = s_nav_xyz[b][0] - s_nav_xyz[a][0];
            uz = s_nav_xyz[b][2] - s_nav_xyz[a][2];
            if ((l = sqrtf(ux * ux + uz * uz)) < 1.0f)
                continue;
            ux /= l;
            uz /= l;
            for (v = 0; v < n; v++) {
                const uint32_t q = pts + 16u * (uint32_t)v;
                const float x = MEMF(q), z = MEMF(q + 8u), dx = x - s_nav_xyz[a][0], dz = z - s_nav_xyz[a][2];
                const float along = dx * ux + dz * uz, off = dz * ux - dx * uz;
                int pl, mi;
                float d;
                if (along < -10.0f || along > l + 10.0f || fabsf(off) >= NAV_LINK_CLEAR)
                    continue;
                /* to the side that lies outside the surface (a corner may stand a little over the link) */
                pl = nav_ring_in(src, n, src[v][0] - uz * 6.0f, src[v][1] + ux * 6.0f) != hole;
                mi = nav_ring_in(src, n, src[v][0] + uz * 6.0f, src[v][1] - ux * 6.0f) != hole;
                d = ((pl == mi ? off >= 0.0f : mi) ? NAV_LINK_CLEAR : -NAV_LINK_CLEAR) - off;
                MEMF(q) = x - uz * d;
                MEMF(q + 8u) = z + ux * d;
                moved++;
            }
        }
    free(src);
    return moved;
}

/* A surface's +0x30, bit 0: walls stand in it. Without it the game tests no walls at all for a character (the player too)
 * whose circle lies inside the surface: 0x002E04A0, asked by his collision step 0x002E0640, multiplayer only; the originals'
 * surfaces hold no walls. Ours reach over thin ones (NAV_SURF_GROW): until 2026-12-20 players walked through fences and
 * through the invisible walls of a map wherever bots could get to both sides. */
#define NAV_SURF_WALLS 1u
#define NAV_SURF_GROW 2                 /* surfaces overlap their neighbours by this many cells */
#define NAV_MASK_LAYER 0x0F             /* nav_surfaces' mask byte: the floor's layer + 1 */
#define NAV_MASK_COR   0x40             /* and a link's corridor runs through it */
#define NAV_COR_MAX 65536
static int nav_surfaces(const NavGrid *g, int nn, const int *node_c, const int *node_l)
{
    static float keepp[72][3];
    int nkeep = nav_flag_places(keepp, 72);
    uint32_t *cor = malloc(NAV_COR_MAX * sizeof(uint32_t));
    int ncor = 0, cor_total = 0;
    memset(s_node_surf, 0xFF, sizeof s_node_surf);
    s_nodesurf_tab = 0;
    s_guard_tab = s_gates_tab = 0;
    s_ngated = 0;                       /* (else the last match's shut links would count in the next one) */
    s_patrol_tab = s_patrol_own_tab = s_front_tab = 0;
    static int clu[NAV_MAXN];
    int ncl = 0;
    const uint32_t cells = (uint32_t)(g->w * g->h), ns = cells * NAV_LAYERS;
    const int nb4[4] = { -1, 1, -g->w, g->w };
    int16_t *own = malloc((size_t)ns * 2);
    uint32_t *q = malloc((size_t)ns * 4), qh = 0, qt = 0, e, *start = NULL, *order = NULL;
    int i, rings_total = 0, holes_total = 0, pts_total = 0, nsurf = 0, cleared = 0;
    uint32_t recs[2048], hdr = 0, list = 0;
    s_surf_hdr = 0;
    s_surf_n = 0;
    if (!own || !q || nn <= 0)
        goto done;
    memset(own, 0xFF, (size_t)ns * 2);
    for (i = 0; i < nn; i++) {
        const uint32_t s = (uint32_t)node_c[i] * NAV_LAYERS + (uint32_t)node_l[i];
        if (own[s] < 0) {
            own[s] = (int16_t)i;
            q[qt++] = s;
        }
    }
    while (qh < qt) {                       /* nearest node by walking; then the one-way patches */
        const uint32_t s = q[qh++];
        const int c = (int)(s / NAV_LAYERS), l = (int)(s % NAV_LAYERS);
        int d, k;
        for (d = 0; d < 4; d++) {
            const int n = c + nb4[d];
            int nl;
            if (n < 0 || n >= (int)cells || (d < 2 && n / g->w != c / g->w))
                continue;
            nl = nav_move(g, c, l, n);
            if (nl >= 0 && g->reach[(size_t)n * NAV_LAYERS + nl] && own[(size_t)n * NAV_LAYERS + nl] < 0) {
                own[(size_t)n * NAV_LAYERS + nl] = own[s];
                q[qt++] = (uint32_t)n * NAV_LAYERS + (uint32_t)nl;
                continue;
            }
            for (k = 0; k < NAV_LAYERS; k++) {  /* a floor that steps into this one */
                const size_t t = (size_t)n * NAV_LAYERS + (size_t)k;
                if (g->reach[t] && own[t] < 0 && nav_move(g, n, k, c) == l) {
                    own[t] = own[s];
                    q[qt++] = (uint32_t)t;
                }
            }
        }
    }
    /* the nodes in groups (at most 120 surfaces), and each group's cells in one array (counting sort) */
    if ((ncl = nav_clusters(nn, clu, 120 - 2 * s_nav_ncar)) <= 0)
        goto done;
    start = calloc((size_t)ncl + 1u, sizeof(uint32_t));
    order = malloc((size_t)qt * sizeof(uint32_t));
    if (!start || !order)
        goto done;
    for (e = 0; e < qt; e++)
        start[clu[own[q[e]]] + 1]++;
    for (i = 0; i < ncl; i++)
        start[i + 1] += start[i];
    {
        uint32_t *fill = calloc((size_t)ncl, sizeof(uint32_t));
        if (!fill)
            goto done;
        for (e = 0; e < qt; e++) {
            const int o = clu[own[q[e]]];
            order[start[o] + fill[o]++] = q[e];
        }
        free(fill);
    }
    for (i = 0; i < ncl && nsurf < 127 - 2 * s_nav_ncar; i++) {
        int x0 = 1 << 30, z0 = 1 << 30, x1 = -1, z1 = -1, mw, mh, cw, r;
        float ylo = 1e9f, yhi = -1e9f;
        uint8_t *mask;
        int16_t (*out)[4];                  /* up to 4 edges leave a corner once cuts (below) are edges too */
        uint8_t *used;
        NavPt *ring;
        int nring = 0, ringstart[1024], ringlen[1024], npts = 0, cap;
        if (start[i + 1] == start[i])
            continue;
        /* Every link with an end in this group is painted into this surface along its line. A bot's carrot
         * crosses into the next node's surface only where the carrot and the bot both stand inside it (0x003724F0). A
         * link whose line runs through a third group's ground (the nearest-node split gives the cells along it to
         * whichever node is nearest) would leave the two surfaces apart, and every bot would stop at the first one's
         * edge. Links inside the group too: the follower tests the line to its next carrot against the surface's
         * edges, so a link that leaves its own surface stops bots the same way (12 on the Windmill). */
        ncor = 0;
        if (cor) {
            int a3, j3;
            for (a3 = 0; a3 < nn; a3++)
                for (j3 = 0; j3 < 8; j3++) {
                    const int b3 = s_nav_lk[a3][j3];
                    if (b3 == 0xFFFF)
                        break;
                    /* a drop (flag 8) gets a corridor 5 cells wide, floorless faces included: a bot can land off its
                     * line, on a ledge half-way down, and the faces round the ledge would stop its carrot. Elsewhere
                     * floorless faces stay outside: the mover skips a node only when the line to the next one crosses
                     * no edge of the surface (0x003751C0 -> 0x0035A3C0), and that keeps bots off banks (with every
                     * face inside, a bot goes for a node up a bank instead of the switchback's foot) */
                    if (clu[a3] == i || clu[b3] == i)
                        nav_corridor(g, node_c[a3], node_l[a3], node_c[b3], node_l[b3], cor, &ncor, NAV_COR_MAX,
                                     (s_nav_lkf[a3][j3] & 8u) ? 2 : 0);
                }
            cor_total += ncor;
        }
        for (e = start[i]; e < start[i + 1] + (uint32_t)ncor; e++) {
            const uint32_t sl = e < start[i + 1] ? order[e] : cor[e - start[i + 1]];
            const int c = (int)(sl / NAV_LAYERS), cx = c % g->w, cz = c / g->w;
            const float y = g->fl[sl];
            if (cx < x0) x0 = cx;
            if (cx > x1) x1 = cx;
            if (cz < z0) z0 = cz;
            if (cz > z1) z1 = cz;
            if (y < ylo) ylo = y;
            if (y > yhi) yhi = y;
        }
        /* room for the growth below: NAV_SURF_GROW cells each way */
        x0 = x0 - NAV_SURF_GROW < 0 ? 0 : x0 - NAV_SURF_GROW;
        z0 = z0 - NAV_SURF_GROW < 0 ? 0 : z0 - NAV_SURF_GROW;
        x1 = x1 + NAV_SURF_GROW >= g->w ? g->w - 1 : x1 + NAV_SURF_GROW;
        z1 = z1 + NAV_SURF_GROW >= g->h ? g->h - 1 : z1 + NAV_SURF_GROW;
        mw = x1 - x0 + 1;
        mh = z1 - z0 + 1;
        cw = mw + 1;
        mask = calloc((size_t)mw * (size_t)mh, 1);
        out = malloc((size_t)cw * (size_t)(mh + 1) * sizeof *out);
        used = calloc((size_t)cw * (size_t)(mh + 1), 4);
        cap = 4 * mw * mh + 4 * (mw + mh) + 64;
        ring = malloc((size_t)cap * sizeof *ring);
        if (!mask || !out || !used || !ring) {
            free(mask); free(out); free(used); free(ring);
            continue;
        }
        /* the cell's layer + 1 (the first one seen) in the low bits; NAV_MASK_COR marks a corridor cell */
        for (e = start[i]; e < start[i + 1] + (uint32_t)ncor; e++) {
            const uint32_t sl = e < start[i + 1] ? order[e] : cor[e - start[i + 1]];
            const int c = (int)(sl / NAV_LAYERS);
            uint8_t *mk = &mask[(c / g->w - z0) * mw + (c % g->w - x0)];
            if (!*mk)
                *mk = (uint8_t)(sl % NAV_LAYERS + 1u);
            if (e >= start[i + 1] && (*mk & NAV_MASK_LAYER) == sl % NAV_LAYERS + 1u)
                *mk |= NAV_MASK_COR;
        }
        /* Grown into the neighbours' floor by NAV_SURF_GROW cells (any floor a bot steps onto from the surface), so
         * neighbouring surfaces overlap. The bot follower (0x003724F0) moves its carrot into the next surface only when
         * the carrot and the bot both stand inside it: with outlines meeting edge to edge (and thinned apart) bots stop
         * at every border. */
        {
            int it, x, z;
            uint8_t *prev = malloc((size_t)mw * (size_t)mh);
            for (it = 0; prev && it < NAV_SURF_GROW; it++) {
                memcpy(prev, mask, (size_t)mw * (size_t)mh);
                for (z = 0; z < mh; z++)
                    for (x = 0; x < mw; x++) {
                        int d;
                        if (!prev[z * mw + x])
                            continue;
                        for (d = 0; d < 4; d++) {
                            const int nx = x + (d == 0 ? -1 : d == 1 ? 1 : 0), nz = z + (d == 2 ? -1 : d == 3 ? 1 : 0);
                            const int ca = (z + z0) * g->w + x + x0, cb = (nz + z0) * g->w + nx + x0;
                            int nl;
                            if (nx < 0 || nz < 0 || nx >= mw || nz >= mh || mask[nz * mw + nx])
                                continue;
                            nl = nav_move(g, ca, (prev[z * mw + x] & NAV_MASK_LAYER) - 1, cb);
                            if (nl < 0 || !g->reach[(size_t)cb * NAV_LAYERS + nl])
                                continue;
                            mask[nz * mw + nx] = (uint8_t)(nl + 1);
                            if (g->fl[(size_t)cb * NAV_LAYERS + nl] < ylo) ylo = g->fl[(size_t)cb * NAV_LAYERS + nl];
                            if (g->fl[(size_t)cb * NAV_LAYERS + nl] > yhi) yhi = g->fl[(size_t)cb * NAV_LAYERS + nl];
                        }
                    }
            }
            free(prev);
        }
#define M(x, z) ((x) >= 0 && (z) >= 0 && (x) < mw && (z) < mh && mask[(z) * mw + (x)])
/* Two cells of the surface side by side that a bot can't step between either way (a wall, a rail, a trunk, a ledge
 * between them: the flood fill went round it) get an edge between them too, so the game's straight-walk test inside a
 * surface (its outline and holes) doesn't send a bot through it. Never between two corridor cells: a walked route's link
 * is no straight walk of the grid's steps (a drop of 50, a steep bank the player walked down), and a cut across it would
 * stop the carrot there. */
#define NOFLOOR(xa, za) (g->fl[((size_t)((za) + z0) * g->w + (xa) + x0) * NAV_LAYERS] \
                         != g->fl[((size_t)((za) + z0) * g->w + (xa) + x0) * NAV_LAYERS])
#define CUT(xa, za, xb, zb) (!((mask[(za) * mw + (xa)] & mask[(zb) * mw + (xb)]) & NAV_MASK_COR) \
                             && !NOFLOOR(xa, za) && !NOFLOOR(xb, zb) \
                             && !nav_cell_link(g, ((za) + z0) * g->w + (xa) + x0, (mask[(za) * mw + (xa)] & NAV_MASK_LAYER) - 1, \
                                               ((zb) + z0) * g->w + (xb) + x0, (mask[(zb) * mw + (xb)] & NAV_MASK_LAYER) - 1))
#define NOEDGE INT16_MIN
        for (r = 0; r < cw * (mh + 1); r++)
            out[r][0] = out[r][1] = out[r][2] = out[r][3] = NOEDGE;
        {   /* the cells' outside edges, the region on the left: corner -> next corner (up to four), stored as the
             * step to the next corner (+-1, +-cw) */
            int x, z;
            for (z = 0; z < mh; z++)
                for (x = 0; x < mw; x++) {
                    int a[4][4], k;
                    if (!M(x, z))
                        continue;
                    a[0][0] = x;     a[0][1] = z;     a[0][2] = x + 1; a[0][3] = z;         /* -z side, walking +x */
                    a[1][0] = x + 1; a[1][1] = z;     a[1][2] = x + 1; a[1][3] = z + 1;     /* +x side, walking +z */
                    a[2][0] = x + 1; a[2][1] = z + 1; a[2][2] = x;     a[2][3] = z + 1;     /* +z side, walking -x */
                    a[3][0] = x;     a[3][1] = z + 1; a[3][2] = x;     a[3][3] = z;         /* -x side, walking -z */
                    for (k = 0; k < 4; k++) {
                        const int nx = k == 1 ? x + 1 : k == 3 ? x - 1 : x, nz = k == 0 ? z - 1 : k == 2 ? z + 1 : z;
                        const int open = !M(nx, nz) || CUT(x, z, nx, nz);
                        const int from = a[k][1] * cw + a[k][0], to = a[k][3] * cw + a[k][2];
                        int sl;
                        if (!open)
                            continue;
                        for (sl = 0; sl < 4 && out[from][sl] != NOEDGE; sl++)
                            ;
                        if (sl < 4)
                            out[from][sl] = (int16_t)(to - from);
                    }
                }
        }
#undef M
#undef CUT
#undef NOFLOOR
        /* the rings */
        for (r = 0; r < cw * (mh + 1) && nring < 1024; r++) {
            int k;
            for (k = 0; k < 4; k++) {
                int cur, n0 = npts, steps = 0;
                if (out[r][k] == NOEDGE || used[r * 4 + k])
                    continue;
                cur = r;
                for (;;) {
                    int kk, left = 0;
                    for (kk = 0; kk < 4 && (out[cur][kk] == NOEDGE || used[cur * 4 + kk]); kk++)
                        ;
                    if (kk == 4 || npts >= cap || ++steps > cw * (mh + 1) * 4)
                        break;
                    used[cur * 4 + kk] = 1;
                    ring[npts].x = cur % cw;
                    ring[npts].z = cur / cw;
                    npts++;
                    cur += out[cur][kk];
                    for (kk = 0; kk < 4; kk++)
                        left |= out[r][kk] != NOEDGE && !used[r * 4 + kk];
                    if (cur == r && !left)
                        break;
                }
                if (npts - n0 >= 4) {
                    ringstart[nring] = n0;
                    ringlen[nring] = npts - n0;
                    nring++;
                } else {
                    npts = n0;
                }
            }
        }
        /* straight runs to their ends, then thinned; each ring that goes round the region's way (area > 0) is a
         * surface, with the rings the other way inside it as holes */
        {
            int rr, kept[1024];
            long long area[1024];
            uint8_t *keep = calloc((size_t)npts + 1u, 1);
            NavPt *tmp = malloc(((size_t)npts + 1u) * sizeof *tmp);
            if (!keep || !tmp) {
                free(keep); free(tmp);
                free(mask); free(out); free(used); free(ring);
                continue;
            }
            for (rr = 0; rr < nring; rr++) {
                NavPt *p = ring + ringstart[rr];
                int n = ringlen[rr], m = 0, j;
                for (j = 0; j < n; j++) {           /* drop corners in a straight line (a U-turn stays: cut ends) */
                    const NavPt a = p[(j + n - 1) % n], b = p[j], c = p[(j + 1) % n];
                    if ((b.x - a.x) * (c.z - b.z) - (b.z - a.z) * (c.x - b.x) != 0
                        || (b.x - a.x) * (c.x - b.x) + (b.z - a.z) * (c.z - b.z) < 0)
                        tmp[m++] = b;
                }
                if (m >= 3) {                       /* thin: split at the point farthest from the first */
                    int fi = 0, n2 = 0;
                    long long fd = -1;
                    for (j = 1; j < m; j++) {
                        const long long d = (long long)(tmp[j].x - tmp[0].x) * (tmp[j].x - tmp[0].x)
                                            + (long long)(tmp[j].z - tmp[0].z) * (tmp[j].z - tmp[0].z);
                        if (d > fd) { fd = d; fi = j; }
                    }
                    memset(keep, 0, (size_t)m + 1u);
                    keep[0] = keep[fi] = 1;
                    tmp[m] = tmp[0];
                    nav_dp(tmp, 0, fi, 0.6f, keep);
                    nav_dp(tmp, fi, m, 0.6f, keep);
                    for (j = 0; j < m; j++)
                        if (keep[j])
                            p[n2++] = tmp[j];
                    {   /* thinning must not move a node to the other side of this ring: neither the group's own nor
                         * another group's (its cell cut out above) */
                        int a3, moved = n2 < 3;
                        for (a3 = 0; a3 < nn && !moved; a3++) {
                            int px, pz;
                            if (node_c[a3] % g->w < x0 || node_c[a3] % g->w > x1 || node_c[a3] / g->w < z0
                                || node_c[a3] / g->w > z1)
                                continue;
                            px = 2 * (node_c[a3] % g->w - x0) + 1;
                            pz = 2 * (node_c[a3] / g->w - z0) + 1;
                            moved = nav_ring_has(tmp, m, px, pz) != nav_ring_has(p, n2, px, pz);
                        }
                        /* nor a flag or a place flags are brought to: one 8 outside the outline has no surface, and who fetches it stands still for good
                         * (0x0036F7F0; three bots of Three Towers, 2026-12-28) */
                        for (a3 = 0; a3 < nkeep * 5 && !moved; a3++) {
                            static const float o5[5][2] = { { 0, 0 }, { 8, 0 }, { -8, 0 }, { 0, 8 }, { 0, -8 } };
                            const float fx = (keepp[a3 / 5][0] + o5[a3 % 5][0] - g->x0) / g->cell - (float)x0;
                            const float fz = (keepp[a3 / 5][2] + o5[a3 % 5][1] - g->z0) / g->cell - (float)z0;
                            moved = nav_ring_at(tmp, m, fx, fz) != nav_ring_at(p, n2, fx, fz);
                        }
                        if (moved) {
                            memcpy(p, tmp, (size_t)m * sizeof *p);
                            n2 = m;
                        }
                    }
                    m = n2;
                }
                kept[rr] = m;
                area[rr] = 0;
                for (j = 0; j < m; j++)
                    area[rr] += (long long)p[j].x * p[(j + 1) % m].z - (long long)p[(j + 1) % m].x * p[j].z;
            }
            for (rr = 0; rr < nring && nsurf < 127 - 2 * s_nav_ncar; rr++) {
                const NavPt *p = ring + ringstart[rr];
                int hh, nh = 0, holes[256], j;
                uint32_t rec, pts, hl, hm;
                if (kept[rr] < 3 || area[rr] <= 0)
                    continue;
                for (hh = 0; hh < nring && nh < 256; hh++) { /* holes: the other way round, a corner inside this ring */
                    const NavPt *h = ring + ringstart[hh];
                    int in = 0, a2;
                    if (hh == rr || kept[hh] < 2 || area[hh] > 0)     /* holes and cuts (flat rings) */
                        continue;
                    for (a2 = 0; a2 < kept[rr]; a2++) {
                        const NavPt u = p[a2], v = p[(a2 + 1) % kept[rr]];
                        if ((u.z > h[0].z) != (v.z > h[0].z)
                            && (float)h[0].x < (float)(v.x - u.x) * (float)(h[0].z - u.z) / (float)(v.z - u.z) + (float)u.x)
                            in = !in;
                    }
                    if (in)
                        holes[nh++] = hh;
                }
                rec = cm_blk_alloc(0x40);
                pts = cm_blk_alloc((uint32_t)kept[rr] * 16u);
                hl = cm_blk_alloc((uint32_t)(nh ? nh : 1) * 8u);
                hm = cm_blk_alloc(16);
                if (!rec || !pts || !hl || !hm)
                    break;
                MEM16(rec) = 4;
                MEM16(rec + 2u) = (uint16_t)nsurf;
                MEM32(rec + 4u) = pts;
                MEM16(rec + 8u) = (uint16_t)kept[rr];
                MEM32(rec + 0x0Cu) = hl;
                MEM16(rec + 0x10u) = (uint16_t)nh;
                MEM32(rec + 0x14u) = hm;
                MEM32(rec + 0x30u) = NAV_SURF_WALLS;
                {
                    int bx0 = 1 << 30, bz0 = 1 << 30, bx1 = -(1 << 30), bz1 = -(1 << 30);
                    for (j = 0; j < kept[rr]; j++) {
                        const int wx = (int)(g->x0 + (float)(p[j].x + x0) * g->cell), wz = (int)(g->z0 + (float)(p[j].z + z0) * g->cell);
                        const uint32_t v = pts + (uint32_t)j * 16u;
                        MEMF(v) = (float)wx;
                        MEMF(v + 4u) = 0.5f * (ylo + yhi);
                        MEMF(v + 8u) = (float)wz;
                        MEM16(v + 0x0Cu) = 0;
                        MEM16(v + 0x0Eu) = 0;
                        if (wx < bx0) bx0 = wx;
                        if (wx > bx1) bx1 = wx;
                        if (wz < bz0) bz0 = wz;
                        if (wz > bz1) bz1 = wz;
                    }
                    MEM16(rec + 0x1Cu) = (uint16_t)(int16_t)(bx0 - 60);
                    MEM16(rec + 0x1Eu) = (uint16_t)(int16_t)(ylo - 60.0f);
                    MEM16(rec + 0x20u) = (uint16_t)(int16_t)(bz0 - 60);
                    MEM16(rec + 0x22u) = (uint16_t)(int16_t)(bx1 + 60);
                    MEM16(rec + 0x24u) = (uint16_t)(int16_t)(yhi + 120.0f);
                    MEM16(rec + 0x26u) = (uint16_t)(int16_t)(bz1 + 60);
                }
                for (hh = 0; hh < nh; hh++) {
                    const NavPt *h = ring + ringstart[holes[hh]];
                    const uint32_t hp = cm_blk_alloc((uint32_t)kept[holes[hh]] * 16u);
                    if (!hp)
                        break;
                    MEM32(hl + (uint32_t)hh * 8u) = hp;
                    MEM16(hl + (uint32_t)hh * 8u + 4u) = (uint16_t)kept[holes[hh]];
                    for (j = 0; j < kept[holes[hh]]; j++) {
                        const uint32_t v = hp + (uint32_t)j * 16u;
                        MEMF(v) = g->x0 + (float)(h[j].x + x0) * g->cell;
                        MEMF(v + 4u) = 0.5f * (ylo + yhi);
                        MEMF(v + 8u) = g->z0 + (float)(h[j].z + z0) * g->cell;
                    }
                    pts_total += kept[holes[hh]];
                    holes_total++;
                }
                {   /* the group's nodes inside this outline get it as their surface (cmap_nav_frame) */
                    int a5;
                    for (a5 = 0; a5 < nn; a5++)
                        if (clu[a5] == i && s_node_surf[a5] < 0
                            && nav_ring_has(p, kept[rr], 2 * (node_c[a5] % g->w - x0) + 1, 2 * (node_c[a5] / g->w - z0) + 1))
                            s_node_surf[a5] = (int8_t)nsurf;
                }
                cleared += nav_ring_clear(pts, kept[rr], 0, nn, nsurf);
                for (hh = 0; hh < (int)MEM16(rec + 0x10u); hh++)
                    if (MEM32(hl + (uint32_t)hh * 8u))
                        cleared += nav_ring_clear(MEM32(hl + (uint32_t)hh * 8u), (int)MEM16(hl + (uint32_t)hh * 8u + 4u), 1, nn, nsurf);
                recs[nsurf++] = rec;
                pts_total += kept[rr];
                rings_total++;
            }
            free(keep);
            free(tmp);
        }
#undef NOEDGE
        free(mask); free(out); free(used); free(ring);
    }
    if (nsurf) {
        hdr = cm_blk_alloc(16);
        list = cm_blk_alloc((uint32_t)(nsurf + 2 * s_nav_ncar) * 4u);
        if (hdr && list) {
            for (i = 0; i < nsurf; i++)
                MEM32(list + (uint32_t)i * 4u) = recs[i];
            MEM32(hdr) = list;
            MEM16(hdr + 4u) = (uint16_t)nsurf;
            s_surf_hdr = hdr;
            s_surf_n = nsurf;
        }
    }
    fprintf(stderr, "[CMAP] navgen: %d bot surfaces from %d nodes in %d groups (%d outlines, %d holes, %d points), "
            "block %u KB used; %d floors along links between groups painted in\n", s_surf_n, nn, ncl, rings_total,
            holes_total, pts_total, cm_blk_used / 1024u, cor_total);
    if (cleared)
        fprintf(stderr, "[CMAP] surfaces: %d corners moved off a bots' way\n", cleared);
done:
    free(own); free(q); free(start); free(order); free(cor);
    return s_surf_n;
}

/* The walked routes ("navroute" lines): nodes along each and the links between them (applied after the link builder
 * clears the lists). Returns the node count. */
static int nav_routes(const NavGrid *g, int nn, int *node_c, int *node_l)
{
    static float pt[4096][3];
    static uint8_t dr[4096], bend[4096];
    const uint32_t cells = (uint32_t)(g->w * g->h);
    int r, total = 0, nodes0 = nn;
    s_nrlink = 0;
    for (r = 0; r < cm_nroute; r++) {
        MapText f;
        char ln[160];
        int np = 0, i, prev = -1, kept = 0, pend_drop = 0, drop_kind = 0;
        float since = 0.0f;
        if (!map_text_open(&f, cm_route_path[r])) {
            fprintf(stderr, "[CMAP] navroute: can't read %s\n", cm_route_path[r]);
            continue;
        }
        while (np < 4096 && map_text_gets(ln, sizeof ln, &f)) {
            if (ln[0] == '#' || sscanf(ln, "%f %f %f", &pt[np][0], &pt[np][1], &pt[np][2]) != 3)
                continue;
            dr[np] = strstr(ln, "drop") != NULL;
            np++;
        }
        map_text_close(&f);
        {   /* A node also where the walk bends: the straight line from the last node on to a point may not stray more
             * than NAV_ROUTE_BEND from the walked points between (flat). A node every ~250 alone cuts the corners of Poo
             * Mountain's spiral: a bot walks a link's line into the inner rock and pushes there. Drop runs are left to
             * the drop rule below. */
            int last = 0, k3;
            memset(bend, 0, (size_t)np);
            for (i = 1; i < np; i++) {
                float worst = 0.0f;
                if (dr[i] || dr[last])
                    { last = i; continue; }
                for (k3 = last + 1; k3 < i; k3++) {
                    const float ax = pt[last][0], az = pt[last][2], bx = pt[i][0] - ax, bz = pt[i][2] - az;
                    const float px = pt[k3][0] - ax, pz = pt[k3][2] - az, L2 = bx * bx + bz * bz;
                    const float t = L2 > 0.0f ? fminf(fmaxf((px * bx + pz * bz) / L2, 0.0f), 1.0f) : 0.0f;
                    const float d = sqrtf((px - t * bx) * (px - t * bx) + (pz - t * bz) * (pz - t * bz));
                    if (d > worst)
                        worst = d;
                }
                if (worst > NAV_ROUTE_BEND && i - 1 > last) {
                    bend[i - 1] = 1;
                    last = i - 1;
                }
            }
        }
        for (i = 0; i < np; i++) {
            int keep = i == 0 || i == np - 1 || bend[i], j, run_end = i, best = -1, nd = -1;
            float bd = 1e18f;
            if (i > 0)
                since += sqrtf((pt[i][0] - pt[i - 1][0]) * (pt[i][0] - pt[i - 1][0])
                               + (pt[i][2] - pt[i - 1][2]) * (pt[i][2] - pt[i - 1][2]));
            /* a drop run starting at i + 1 that falls 200 or more: keep i (the edge), skip the run, keep its end. Also a
             * shorter one that falls 100 or more, or has a step steeper than 45 degrees (more down than along): no bot
             * climbs it, and its line crosses cells with no floor, so as an ordinary link the carrot stops at its top */
            if (!pend_drop && i + 1 < np && dr[i + 1]) {     /* (not again inside a run already taken) */
                int steep = 0, k2;
                for (run_end = i + 1; run_end + 1 < np && dr[run_end + 1]; run_end++)
                    ;
                for (k2 = i + 1; k2 <= run_end; k2++)
                    steep |= pt[k2 - 1][1] - pt[k2][1] > sqrtf((pt[k2][0] - pt[k2 - 1][0]) * (pt[k2][0] - pt[k2 - 1][0])
                                                               + (pt[k2][2] - pt[k2 - 1][2]) * (pt[k2][2] - pt[k2 - 1][2]));
                if (pt[i][1] - pt[run_end][1] >= 200.0f) {
                    keep = 1;
                    pend_drop = run_end;
                    drop_kind = 1;
                } else if (pt[i][1] - pt[run_end][1] >= 100.0f || steep) {
                    keep = 1;
                    pend_drop = run_end;
                    drop_kind = 2;
                }
            }
            if (pend_drop && i < pend_drop && i > 0 && dr[i])
                continue;                   /* in the air */
            if (since >= 250.0f || (pend_drop && i == pend_drop))
                keep = 1;
            if (!keep)
                continue;
            since = 0.0f;
            {   /* the reached floor nearest the point (2 cells round it, 80 up or down) */
                const int c0 = nav_cell_of(g, pt[i][0], pt[i][2]);
                int dz, dx;
                for (dz = -2; c0 >= 0 && dz <= 2; dz++)
                    for (dx = -2; dx <= 2; dx++) {
                        const int c = c0 + dz * g->w + dx;
                        int l;
                        if (c < 0 || c >= (int)cells || (c0 % g->w) + dx < 0 || (c0 % g->w) + dx >= g->w)
                            continue;
                        for (l = 0; l < NAV_LAYERS; l++) {
                            const size_t s = (size_t)c * NAV_LAYERS + (size_t)l;
                            const float dy = g->fl[s] - pt[i][1];
                            float d;
                            if (!g->reach[s] || dy > 80.0f || dy < -80.0f)
                                continue;
                            d = (float)(dx * dx + dz * dz) * g->cell * g->cell + 4.0f * dy * dy;
                            if (d < bd) {
                                bd = d;
                                best = (int)s;
                            }
                        }
                    }
            }
            if (best < 0)
                continue;
            for (j = 0; j < nn; j++) {      /* share a node within 120 (another route's, a navid's); a bend's within 48,
                                             * else it snaps off the walk's line again */
                const float ex = s_nav_xyz[j][0] - pt[i][0], ez = s_nav_xyz[j][2] - pt[i][2];
                const float ey = s_nav_xyz[j][1] - pt[i][1], sr = bend[i] ? 48.0f : 120.0f;
                if (ex * ex + ez * ez < sr * sr && ey < 100.0f && ey > -100.0f) {
                    nd = j;
                    break;
                }
            }
            if (nd < 0) {
                const int c = best / NAV_LAYERS;
                if (nn >= NAV_MAXN)
                    break;
                nd = nn++;
                s_nav_xyz[nd][0] = g->x0 + ((c % g->w) + 0.5f) * g->cell;
                s_nav_xyz[nd][1] = g->fl[best] + 10.0f;
                s_nav_xyz[nd][2] = g->z0 + ((c / g->w) + 0.5f) * g->cell;
                s_nav_xyz[nd][3] = fminf(fmaxf((float)g->dist[best], 1.0f) * g->cell, NAV_NODE_W);
                node_c[nd] = c;
                node_l[nd] = best % NAV_LAYERS;
            }
            if (prev >= 0 && prev != nd && s_nrlink < NAV_RLINK_MAX) {
                s_rlink[s_nrlink][0] = prev;
                s_rlink[s_nrlink][1] = nd;
                s_rlink[s_nrlink][2] = pend_drop && i == pend_drop ? drop_kind : 0;
                s_nrlink++;
            }
            if (pend_drop && i == pend_drop) {
                fprintf(stderr, "[CMAP] navroute: a %s, node %d (%.0f %.0f %.0f) down to node %d (%.0f %.0f %.0f), one-way\n",
                        drop_kind == 1 ? "drop (jump first)" : "short drop", prev, prev >= 0 ? s_nav_xyz[prev][0] : 0.0f, prev >= 0 ? s_nav_xyz[prev][1] : 0.0f,
                        prev >= 0 ? s_nav_xyz[prev][2] : 0.0f, nd, s_nav_xyz[nd][0], s_nav_xyz[nd][1], s_nav_xyz[nd][2]);
                pend_drop = 0;
            }
            prev = nd;
            kept++;
        }
        total += kept;
        fprintf(stderr, "[CMAP] navroute: %s: %d points read, %d kept as nodes\n", cm_route_path[r], np, kept);
    }
    if (cm_nroute)
        fprintf(stderr, "[CMAP] navroute: %d new nodes, %d route links\n", nn - nodes0, s_nrlink);
    (void)total;
    return nn;
}

/* The walked routes' links, after the link builder cleared the lists: two-way, a drop one-way with flags 8 | 1 (a short
 * one 8 alone). The user (2026-12-10): "bots should jump shortly before the drop". Link flag 1 makes a bot press jump
 * while it walks the link (the follower 0x003724F0 sets bot +0x98 bit 0x800 from the link's flag, then 0x1000000 each
 * frame; bot_think 0x0036D6D0 presses the pad's jump, pad +0xC4 / +0x70, for it). The originals put 1 on the upward half
 * of a jump-up link; here it rides on the drop: from the drop's top node, where the player's walk starts down the steep
 * slope above the fall (the slope itself is too steep for the grid: no node on it). */
#define NAV_DROP_FLAGS 9u
static void nav_route_links(void)
{
    int k;
    for (k = 0; k < s_nrlink; k++) {
        const int a = s_rlink[k][0], b = s_rlink[k][1], drop = s_rlink[k][2];
        int la = 0, lb = 0, j, have = 0;
        for (j = 0; j < 8; j++) {
            if (s_nav_lk[a][j] == b)
                have = 1;
            la += s_nav_lk[a][j] != 0xFFFF;
            lb += s_nav_lk[b][j] != 0xFFFF;
        }
        if (have || la >= 8 || (!drop && lb >= 8))
            continue;
        s_nav_lk[a][la] = (uint16_t)b;
        s_nav_lkf[a][la] = drop == 1 ? NAV_DROP_FLAGS : drop ? 8u : 0u;
        if (!drop) {
            s_nav_lk[b][lb] = (uint16_t)a;
            s_nav_lkf[b][lb] = 0;
        }
        s_nav_links++;
    }
}

static void nav_source(NavTriFn cb, void *ctx, void *user)
{
    (void)user;
    cmap_tris(cb, ctx);
}

/* ── Warps ──────────────────────────────────────────────────────────────────────────────────────────────────────────
 * Zones of action 26, the level's own (Three Towers' stairs) and the map's: whoever gets into one stands at its exit, so the ground there
 * counts as reached, and the bots' graph has a node in the zone and one at the exit, both of kind 42 ("warp end": a link between two of
 * them costs nothing, and the bot walks right into the zone, 0x00375A30, 0x003751C0), joined one way. */
#define NAV_WARPS 64
static struct { int ca, la, cb, lb, a, b; } s_nav_warp[NAV_WARPS];
static int s_nav_nwarp;
static uint8_t s_nav_kind[NAV_MAXN];

/* Where a warp zone leads: its locator's place, as the game finds it. 0 = nowhere. */
static int nav_warp_exit(uint32_t z, float p[3])
{
    const uint32_t body = MEM32(0x0076FE00u), t = body ? MEM32(body + 0x10u) : 0;
    const uint32_t nl = t && va_ok(t) ? MEM32(t) : 0, ent = nl ? MEM32(t + 4u) : 0;
    const float sc = cmap_level_scale();
    const char *zone = (const char *)XBOX_PTR(z + 0x38u);
    uint32_t k, at = MEM8(z + 0x17u);
    for (k = 1; !at && zone[0] && k < nl && k < 256u; k++) {
        const uint32_t nm = MEM32(ent + k * 12u);
        const char *s = nm && va_ok(nm) ? strstr((const char *)XBOX_PTR(nm), zone) : NULL;
        /* the last that fits, as in 0x003C5280: "<zone> ... WARPTOPOINT" */
        if (s && strstr(s, "WARPTOPOINT")) {
            uint32_t j;
            for (at = k + 1u, j = k + 1u; j < nl && j < 256u; j++) {
                const uint32_t n2 = MEM32(ent + j * 12u);
                const char *s2 = n2 && va_ok(n2) ? strstr((const char *)XBOX_PTR(n2), zone) : NULL;
                if (s2 && strstr(s2, "WARPTOPOINT"))
                    at = j + 1u;
            }
        }
    }
    if (!at || at > nl || !va_ok(k = MEM32(ent + (at - 1u) * 12u + 8u)))
        return 0;
    p[0] = MEMF(k + 0x0Cu) * sc;
    p[1] = MEMF(k + 0x10u) * sc;
    p[2] = MEMF(k + 0x14u) * sc;
    return 1;
}

/* A reached floor in the zone, the nearest to its middle. */
static int nav_warp_floor(const NavGrid *g, uint32_t z, int *cell, int *layer)
{
    const float x = (int16_t)MEM16(z), y = (int16_t)MEM16(z + 2u), zz = (int16_t)MEM16(z + 4u);
    const float w = (int16_t)MEM16(z + 6u), h = (int16_t)MEM16(z + 8u), d = (MEM8(z + 0x15u) & 3) == 2 ? (float)(int16_t)MEM16(z + 0xAu) : w;
    const float yaw = MEMF(z + 0x10u) * 3.14159265f / 180.0f, c = cosf(yaw), s = sinf(yaw), r = w + d;
    const int c0 = nav_cell_of(g, x, zz), n = (int)(r / g->cell) + 1;
    float best = 1e18f;
    int dx, dz, l;
    if (c0 < 0)
        return 0;
    for (dz = -n; dz <= n; dz++)
        for (dx = -n; dx <= n; dx++) {
            const int cx = c0 % g->w + dx, cz = c0 / g->w + dz, at = cz * g->w + cx;
            const float px = g->x0 + (cx + 0.5f) * g->cell - x, pz = g->z0 + (cz + 0.5f) * g->cell - zz;
            const float u = px * c - pz * s, v = px * s + pz * c;       /* along its width, along its depth */
            if (cx < 0 || cz < 0 || cx >= g->w || cz >= g->h || fabsf(u) > w || fabsf(v) > d || px * px + pz * pz >= best)
                continue;
            for (l = 0; l < NAV_LAYERS; l++) {
                const size_t k = (size_t)at * NAV_LAYERS + (size_t)l;
                if (g->reach[k] && g->fl[k] > y - 60.0f && g->fl[k] < y + h) {
                    best = px * px + pz * pz;
                    *cell = at;
                    *layer = l;
                    break;
                }
            }
        }
    return best < 1e17f;
}

/* After the flood: what the reached warps lead to is reached too, until nothing new comes. */
static uint32_t nav_warps_flood(NavGrid *g, uint32_t *queue, uint32_t qt)
{
    const uint32_t arr = MEM32(0x0084B4A0u), n = MEM32(0x00802324u);
    static uint8_t done[512];
    uint32_t i;
    int more = 1;
    s_nav_nwarp = 0;
    memset(done, 0, sizeof done);
    if (!va_ok(arr) || n > 512u)
        return qt;
again:
    while (more)
        for (more = 0, i = 0; i < n; i++) {
            const uint32_t z = arr + i * 0x78u;
            float p[3];
            int ca, la, cb, lb;
            if (done[i] || MEM8(z + 0x15u) >> 2 != 26u || MEM8(z + 0x14u) == 1u || s_nav_nwarp >= NAV_WARPS || !nav_warp_floor(g, z, &ca, &la))
                continue;
            done[i] = 1;
            if (!nav_warp_exit(z, p) || (cb = nav_cell_of(g, p[0], p[2])) < 0 || (lb = nav_layer_at(g, cb, p[1], 150.0f)) < 0) {
                fprintf(stderr, "[CMAP] navgen: the warp %s leads to no floor\n", (const char *)XBOX_PTR(z + 0x38u));
                continue;
            }
            s_nav_warp[s_nav_nwarp].ca = ca;
            s_nav_warp[s_nav_nwarp].la = la;
            s_nav_warp[s_nav_nwarp].cb = cb;
            s_nav_warp[s_nav_nwarp].lb = lb;
            s_nav_warp[s_nav_nwarp].a = s_nav_warp[s_nav_nwarp].b = -1;
            s_nav_nwarp++;
            if (!g->reach[(size_t)cb * NAV_LAYERS + lb]) {
                g->reach[(size_t)cb * NAV_LAYERS + lb] = 1;
                queue[qt++] = (uint32_t)cb * NAV_LAYERS + (uint32_t)lb;
                qt = nav_grid_flood(g, queue, qt);
                more = 1;
            }
        }
    if (nav_cars_flood(g, queue, &qt)) {        /* and what is behind a cable car */
        more = 1;
        goto again;
    }
    if (s_nav_nwarp)
        fprintf(stderr, "[CMAP] navgen: %d warps in the bots' ways\n", s_nav_nwarp);
    return qt;
}

static int nav_warp_node(const NavGrid *g, int c, int l, int nn, int *node_c, int *node_l)
{
    s_nav_xyz[nn][0] = g->x0 + ((c % g->w) + 0.5f) * g->cell;
    s_nav_xyz[nn][1] = g->fl[(size_t)c * NAV_LAYERS + l] + 10.0f;
    s_nav_xyz[nn][2] = g->z0 + ((c / g->w) + 0.5f) * g->cell;
    s_nav_xyz[nn][3] = NAV_NODE_W;
    s_nav_kind[nn] = 42;
    node_c[nn] = c;
    node_l[nn] = l;
    return nn;
}

static int nav_warp_nodes(const NavGrid *g, int nn, int *node_c, int *node_l)
{
    int i;
    for (i = 0; i < s_nav_nwarp && nn + 2 < NAV_MAXN; i++) {
        s_nav_warp[i].a = nav_warp_node(g, s_nav_warp[i].ca, s_nav_warp[i].la, nn++, node_c, node_l);
        s_nav_warp[i].b = nav_warp_node(g, s_nav_warp[i].cb, s_nav_warp[i].lb, nn++, node_c, node_l);
    }
    return nn;
}

/* ── Cable cars ─────────────────────────────────────────────────────────────────────────────────────────────────────
 * The game's bots ride them (states 47 to 49, 0x003403E0): a node of kind 61 on the platform, where they wait, and nodes of kind 62 in the
 * standing car, +0x35 = which car, at both ends; the ride is the link between the two middle ones. The places in the car as in Castle Von's
 * own graph (one pattern at all four stops), along the way it goes and across it; the platform is on its negative side. */
#define CAR_FLOOR 605.0f                /* the cabin's floor under the car's place */
static uint8_t s_nav_par[NAV_MAXN];

static void car_place(int k, int e, float along, float across, float p[3])
{
    const float *d = s_nav_car[k].dir;
    p[0] = s_nav_car[k].at[e][0] + d[0] * along - d[1] * across;
    p[1] = s_nav_car[k].at[e][1] - CAR_FLOOR;
    p[2] = s_nav_car[k].at[e][2] + d[1] * along + d[0] * across;
}

/* The platform's floor beside a stop, reached or not: the nearest to where the original has its node. */
static int car_platform(const NavGrid *g, int k, int e, int reached)
{
    float p[3], best = 1e18f;
    int c0, dx, dz, l;
    car_place(k, e, 0, -255.0f, p);
    if ((c0 = nav_cell_of(g, p[0], p[2])) < 0)
        return 0;
    for (dz = -6; dz <= 6; dz++)
        for (dx = -6; dx <= 6; dx++) {
            const int cx = c0 % g->w + dx, cz = c0 / g->w + dz, c = cz * g->w + cx;
            if (cx < 0 || cz < 0 || cx >= g->w || cz >= g->h || (float)(dx * dx + dz * dz) >= best)
                continue;
            for (l = 0; l < NAV_LAYERS; l++) {
                const size_t s = (size_t)c * NAV_LAYERS + (size_t)l;
                const float ax = g->x0 + (cx + 0.5f) * g->cell - s_nav_car[k].at[e][0], az = g->z0 + (cz + 0.5f) * g->cell - s_nav_car[k].at[e][2];
                if (ax * ax + az * az > 360.0f * 360.0f)
                    continue;           /* (further away he never takes the car) */
                if (g->fl[s] == g->fl[s] && fabsf(g->fl[s] - p[1]) < 60.0f && floor_ok(g, c, l) && (!reached || g->reach[s])) {
                    best = (float)(dx * dx + dz * dz);
                    s_nav_car[k].c[e] = c;
                    s_nav_car[k].l[e] = l;
                    break;
                }
            }
        }
    return best < 1e17f;
}

/* Who gets to one end gets to the other: 1 = new ground. */
static int nav_cars_flood(NavGrid *g, uint32_t *queue, uint32_t *qt)
{
    int k, e, more = 0;
    for (s_nav_ncar = 0; s_nav_ncar < NAV_CARS && cm_cable_car(s_nav_ncar, s_nav_car[s_nav_ncar].at[0], s_nav_car[s_nav_ncar].at[1]); s_nav_ncar++) {
        const float x = s_nav_car[s_nav_ncar].at[1][0] - s_nav_car[s_nav_ncar].at[0][0], z = s_nav_car[s_nav_ncar].at[1][2] - s_nav_car[s_nav_ncar].at[0][2];
        const float l = sqrtf(x * x + z * z);
        s_nav_car[s_nav_ncar].dir[0] = l > 1.0f ? x / l : 1.0f;
        s_nav_car[s_nav_ncar].dir[1] = l > 1.0f ? z / l : 0.0f;
        s_nav_car[s_nav_ncar].c[0] = s_nav_car[s_nav_ncar].c[1] = -1;
    }
    for (k = 0; k < s_nav_ncar; k++)
        for (e = 0; e < 2; e++)
            if (car_platform(g, k, e, 1) && !car_platform(g, k, !e, 1) && car_platform(g, k, !e, 0)) {
                const uint32_t s = (uint32_t)s_nav_car[k].c[!e] * NAV_LAYERS + (uint32_t)s_nav_car[k].l[!e];
                g->reach[s] = 1;
                queue[(*qt)++] = s;
                *qt = nav_grid_flood(g, queue, *qt);
                more = 1;
            }
    return more;
}

static int nav_car_platforms(const NavGrid *g, int nn, int *node_c, int *node_l)
{
    int k, e, i;
    for (k = 0; k < s_nav_ncar; k++)
        for (e = 0; e < 2; e++) {
            float x, z;
            s_nav_car[k].node[e] = -1;
            if (nn >= NAV_MAXN || !car_platform(g, k, e, 1))
                continue;
            x = g->x0 + ((s_nav_car[k].c[e] % g->w) + 0.5f) * g->cell;
            z = g->z0 + ((s_nav_car[k].c[e] / g->w) + 0.5f) * g->cell;
            for (i = 0; i < nn; i++)    /* two cars that stop at one platform share its node */
                if (s_nav_kind[i] == 61 && fabsf(s_nav_xyz[i][0] - x) < 160.0f && fabsf(s_nav_xyz[i][2] - z) < 160.0f && fabsf(s_nav_xyz[i][1] - g->fl[(size_t)s_nav_car[k].c[e] * NAV_LAYERS + s_nav_car[k].l[e]]) < 80.0f)
                    break;
            if (i == nn) {
                nn = nav_warp_node(g, s_nav_car[k].c[e], s_nav_car[k].l[e], nn, node_c, node_l) + 1;
                s_nav_kind[i] = 61;
                s_nav_xyz[i][3] = 40.0f;
            }
            s_nav_car[k].node[e] = i;
        }
    return nn;
}

static void car_link(int a, int b, int flag)
{
    int j;
    for (j = 0; j < 8 && s_nav_lk[a][j] != 0xFFFF; j++)
        if (s_nav_lk[a][j] == b)
            return;
    if (j == 8)
        return;
    s_nav_lk[a][j] = (uint16_t)b;
    s_nav_lkf[a][j] = (uint16_t)flag;
    s_nav_links++;
}

/* The cabin's ground at a stop, a surface of its own as in the original (Castle Von's 21 to 24): priority 1, over the platform's where they
 * overlap at the door. Without it who gets off stands on no surface and walks for his last point, back over the gorge. */
static void nav_car_surface(int k, int e, int first)
{
    static const int16_t o[16][2] = { { -335, -120 }, { -351, -88 }, { -351, 252 }, { -337, 284 }, { -308, 296 }, { 309, 296 }, { 336, 283 }, { 351, 251 },
        { 352, -87 }, { 341, -121 }, { 310, -132 }, { 182, -132 }, { 183, -185 }, { -182, -185 }, { -182, -134 }, { -305, -130 } };
    const float y = s_nav_car[k].at[e][1] - CAR_FLOOR;
    float x0 = 1e9f, z0 = 1e9f, x1 = -1e9f, z1 = -1e9f, p[3];
    uint32_t rec, pts, none, hm;
    int i;
    if (!s_surf_hdr || s_surf_n >= 127)
        return;
    rec = cm_blk_alloc(0x40);
    pts = cm_blk_alloc(16u * 16u);
    none = cm_blk_alloc(8);
    hm = cm_blk_alloc(16);
    if (!rec || !pts || !none || !hm)
        return;
    for (i = 0; i < 16; i++) {
        car_place(k, e, o[i][0], o[i][1], p);
        MEMF(pts + 16u * i) = p[0];
        MEMF(pts + 16u * i + 4u) = y;
        MEMF(pts + 16u * i + 8u) = p[2];
        x0 = fminf(x0, p[0]); x1 = fmaxf(x1, p[0]);
        z0 = fminf(z0, p[2]); z1 = fmaxf(z1, p[2]);
    }
    MEM16(rec) = 4;                             /* as our others */
    MEM16(rec + 2u) = (uint16_t)s_surf_n;
    MEM32(rec + 4u) = pts;
    MEM16(rec + 8u) = 16;
    MEM32(rec + 0x0Cu) = none;
    MEM32(rec + 0x14u) = hm;
    MEM16(rec + 0x1Cu) = (uint16_t)(int16_t)x0;
    MEM16(rec + 0x1Eu) = (uint16_t)(int16_t)(y - 102.0f);
    MEM16(rec + 0x20u) = (uint16_t)(int16_t)z0;
    MEM16(rec + 0x22u) = (uint16_t)(int16_t)x1;
    MEM16(rec + 0x24u) = (uint16_t)(int16_t)(y + 108.0f);
    MEM16(rec + 0x26u) = (uint16_t)(int16_t)z1;
    MEM8(rec + 0x28u) = 1;                      /* the priority */
    MEM32(rec + 0x30u) = NAV_SURF_WALLS;
    MEM32(MEM32(s_surf_hdr) + 4u * (uint32_t)s_surf_n) = rec;
    for (i = 0; i < 8; i++)
        s_node_surf[first + i] = (int8_t)s_surf_n;
    MEM16(s_surf_hdr + 4u) = (uint16_t)++s_surf_n;
}

/* After the surfaces: the places in the cars, with the cabin's own ground. */
static int nav_car_nodes(int nn)
{
    static const float at[8][2] = { { 5, 78 }, { 5, -103 }, { 270, -65 }, { 268, 78 }, { 266, 226 }, { -268, 222 }, { -266, 72 }, { -262, -66 } };
    int k, e, i;
    for (k = 0; k < s_nav_ncar; k++) {
        int mid[2] = { -1, -1 };
        for (e = 0; e < 2; e++) {
            const int first = nn, plat = s_nav_car[k].node[e];
            if (plat < 0 || s_nav_car[k].node[!e] < 0 || nn + 8 > NAV_MAXN)
                continue;
            for (i = 0; i < 8; i++, nn++) {
                car_place(k, e, at[i][0], at[i][1], s_nav_xyz[nn]);
                s_nav_xyz[nn][1] += 10.0f;
                s_nav_xyz[nn][3] = 40.0f;
                s_nav_kind[nn] = 62;
                s_nav_par[nn] = (uint8_t)k;
                s_nav_id[nn] = 0xFFFFu;
                s_node_surf[nn] = s_node_surf[plat];
            }
            nav_car_surface(k, e, first);
            mid[e] = first;
            for (i = 1; i < 8; i++) {
                car_link(first, first + i, 0);
                car_link(first + i, first, 0);
            }
            for (i = 2; i < 8; i++)
                if (i != 4 && i != 5) {
                    car_link(first + 1, first + i, 0);
                    car_link(first + i, first + 1, 0);
                }
            car_link(first + 1, plat, 8);
            car_link(plat, first + 1, 8);
        }
        if (mid[0] >= 0 && mid[1] >= 0) {
            car_link(mid[0], mid[1], 0);
            car_link(mid[1], mid[0], 0);
            fprintf(stderr, "[CMAP] navgen: cable car %d in the bots' ways, nodes %d and %d\n", k + 1, mid[0], mid[1]);
        }
    }
    return nn;
}

/* A pad one can only jump down from (The Ditch's bases, 150 up): its node had no link and who came back there stood on its rim. On multiplayer
 * worlds an unlinked node leads one way down to the nearest linked one below it with nothing between. */
static void nav_pad_links(const NavGrid *g, int nn)
{
    int a, b, n = 0;
    for (a = 0; a < nn; a++) {
        float best = 900.0f * 900.0f;
        int to = -1;
        if (nav_nlinks(a) || s_nav_kind[a])
            continue;
        for (b = 0; b < nn; b++) {
            const float dx = s_nav_xyz[b][0] - s_nav_xyz[a][0], dy = s_nav_xyz[a][1] - s_nav_xyz[b][1], dz = s_nav_xyz[b][2] - s_nav_xyz[a][2], d = dx * dx + dz * dz;
            float p[3], q[3];
            if (b == a || dy < 40.0f || dy > 260.0f || d >= best || !nav_nlinks(b))
                continue;
            p[0] = s_nav_xyz[a][0]; p[1] = s_nav_xyz[a][1] + 60.0f; p[2] = s_nav_xyz[a][2];
            q[0] = s_nav_xyz[b][0]; q[1] = p[1]; q[2] = s_nav_xyz[b][2];
            if (wall_between(g, p, q))
                continue;
            best = d;
            to = b;
        }
        if (to < 0)
            continue;
        s_nav_lk[a][0] = (uint16_t)to;
        s_nav_lkf[a][0] = 8;
        s_nav_links++;
        n++;
    }
    if (n)
        fprintf(stderr, "[CMAP] navgen: %d pads left by a drop\n", n);
}

/* Last, after the surfaces: they grow along the links, and both ends of a warp in one surface would leave the bot's next point behind. */
static void nav_warp_links(void)
{
    int i, j;
    for (i = 0; i < s_nav_nwarp; i++) {
        const int a = s_nav_warp[i].a;
        if (a < 0)
            continue;
        for (j = 0; j < 7 && s_nav_lk[a][j] != 0xFFFF; j++)
            ;
        s_nav_lk[a][j] = (uint16_t)s_nav_warp[i].b;
        s_nav_lkf[a][j] = 0;
        s_nav_links++;
    }
}

/* A wall only one side passes shuts the bots' ground as any wall; a link of that side's leads through it (flag 2: not for the SHC, 4: not for the Tediz, as the
 * originals' force fields have them). After the surfaces: nobody's ground reaches across. */
static void nav_team_links(int nn)
{
    float mid[3], dir[3];
    int k, team, n = 0;
    for (k = 0; k < 64 && cm_team_wall(k, mid, dir, &team); k++) {
        int side, at[2] = { -1, -1 }, i;
        for (side = 0; side < 2; side++) {
            float best = 700.0f * 700.0f;
            for (i = 0; i < nn; i++) {
                const float dx = s_nav_xyz[i][0] - mid[0], dy = s_nav_xyz[i][1] - mid[1], dz = s_nav_xyz[i][2] - mid[2], d = dx * dx + 4.0f * dy * dy + dz * dz, across = dx * dir[0] + dz * dir[2];
                if (d < best && (side ? across > 20.0f : across < -20.0f) && nav_nlinks(i) < 8) {
                    best = d;
                    at[side] = i;
                }
            }
        }
        if (at[0] >= 0 && at[1] >= 0) {
            car_link(at[0], at[1], team ? 2 : 4);
            car_link(at[1], at[0], team ? 2 : 4);
            n++;
        }
    }
    if (n)
        fprintf(stderr, "[CMAP] navgen: %d ways through walls for one side\n", n);
}

/* The places the map's text puts multiplayer pieces at, for nav_bounds_cut. */
static int nav_places(float (*at)[3], int max)
{
    const uint32_t body = MEM32(0x0076FE00u), t = body ? MEM32(body + 0x10u) : 0;
    const uint32_t nl = t && va_ok(t) ? MEM32(t) : 0, ent = nl ? MEM32(t + 4u) : 0;
    const float sc = cmap_level_scale();
    uint32_t k;
    int n = 0;
    for (k = 0; k < nl && k < 8192u && n < max; k++) {
        const uint32_t nm = MEM32(ent + k * 12u), ob = MEM32(ent + k * 12u + 8u);
        if (!nm || !va_ok(nm) || !ob || !va_ok(ob) || !strstr((const char *)XBOX_PTR(nm), "|MP_"))
            continue;
        at[n][0] = MEMF(ob + 0x0Cu) * sc;
        at[n][1] = MEMF(ob + 0x10u) * sc;
        at[n++][2] = MEMF(ob + 0x14u) * sc;
    }
    return n;
}

/* Build the graph. Its seeds: every multiplayer piece among the level's locators and the moved task points. */
static int nav_generate(float spacing)
{
    NavBounds bd;
    NavGrid g;
    uint32_t *queue = NULL, qh = 0, qt = 0, cells = 0, nreached = 0;
    int nn = 0, k, seeds = 0;
    static int cand[1 << 20];
    int ncand = 0;
    static int node_c[NAV_MAXN], node_l[NAV_MAXN];

    memset(&g, 0, sizeof g);
    s_nseed = 0;
    memset(s_nav_id, 0xFF, sizeof s_nav_id);
    memset(s_nav_lkf, 0, sizeof s_nav_lkf);
    memset(s_nav_kind, 0, sizeof s_nav_kind);
    memset(s_nav_par, 0, sizeof s_nav_par);
    nav_grid_bounds(&bd, nav_source, NULL);
    if (!bd.n) {
        fprintf(stderr, "[CMAP] navgen: no collision\n");
        return 0;
    }
    if (cmap_story_level() >= 0x4B) {
        static float at[512][3];
        nav_bounds_cut(&bd, 32.0f, at, nav_places(at, 512));
    }
    nav_all_floors = cmap_story_level() >= 0x4B;
    if (!nav_grid_make(&g, &bd, 32.0f, nav_source, NULL) || (queue = malloc((size_t)g.w * g.h * NAV_LAYERS * sizeof(uint32_t))) == NULL)
        goto out;
    g.upper = cmap_story_level() >= 0x4B;
    cells = (uint32_t)(g.w * g.h);
    {
        const uint32_t wet = nav_water(&g);
        if (cm_ndrown)
            fprintf(stderr, "[CMAP] navgen: %u floor cells under drowning water left out\n", wet);
        s_lava_cells = 0;
        if (cmap_deadly_tris(lava_tri, &g))
            fprintf(stderr, "[CMAP] navgen: %u floor cells of deadly ground (lava) left out\n", s_lava_cells);
    }

    /* flood fill from the seeds: every piece in the level's locator list (its own and the map text's) */
    {
        uint32_t body = MEM32(0x0076FE00u), t = body ? MEM32(body + 0x10u) : 0;
        uint32_t nl = t && va_ok(t) ? MEM32(t) : 0, ent = nl ? MEM32(t + 4u) : 0;
        float sc = cmap_level_scale();
    for (k = 0; k < (int)nl && k < 8192; k++) {
        uint32_t nm = MEM32(ent + (uint32_t)k * 12u), ob = MEM32(ent + (uint32_t)k * 12u + 8u);
        const char *name;
        float lp[3];
        int c, j, best = -1;
        float bdy = 150.0f;
        if (!nm || !va_ok(nm) || !ob || !va_ok(ob))
            continue;
        name = (const char *)XBOX_PTR(nm);
        /* every piece seeds (flags, terminals, orbs...), not only spawns: on the Windmill the flags stand on ground no
         * spawn reaches by steps (Poo Mountain's top, the wasp hive). */
        if (!strstr(name, "|MP_") || strstr(name, "CAMERA"))
            continue;
        lp[0] = MEMF(ob + 0x0Cu) * sc;
        lp[1] = MEMF(ob + 0x10u) * sc;
        lp[2] = MEMF(ob + 0x14u) * sc;
        if ((c = nav_cell_of(&g, lp[0], lp[2])) < 0)
            continue;
        for (j = 0; j < NAV_LAYERS; j++) {
            float y = g.fl[(size_t)c * NAV_LAYERS + j];
            if (y == y && fabsf(y - lp[1]) < bdy) {
                bdy = fabsf(y - lp[1]);
                best = j;
            }
        }
        if (best >= 0)
            nav_seed_note(name, lp, c, best);
        if (best >= 0 && !g.reach[(size_t)c * NAV_LAYERS + best]) {
            g.reach[(size_t)c * NAV_LAYERS + best] = 1;
            queue[qt++] = (uint32_t)c * NAV_LAYERS + (uint32_t)best;
            seeds++;
        }
    }
    /* ... and the task points the map's text moved (capture spots). */
    for (k = 0; k < cm_ntp; k++) {
        int c = nav_cell_of(&g, (float)cm_tp[k][3], (float)cm_tp[k][5]), j, best = -1;
        float bdy = 150.0f;
        if (c < 0)
            continue;
        for (j = 0; j < NAV_LAYERS; j++) {
            float y = g.fl[(size_t)c * NAV_LAYERS + j];
            if (y == y && fabsf(y - (float)cm_tp[k][4]) < bdy) {
                bdy = fabsf(y - (float)cm_tp[k][4]);
                best = j;
            }
        }
        if (best >= 0) {
            char nm[48];
            const float tp[3] = { (float)cm_tp[k][3], (float)cm_tp[k][4], (float)cm_tp[k][5] };
            snprintf(nm, sizeof nm, "taskpoint %d", k + 1);
            nav_seed_note(nm, tp, c, best);
        }
        if (best >= 0 && !g.reach[(size_t)c * NAV_LAYERS + best]) {
            g.reach[(size_t)c * NAV_LAYERS + best] = 1;
            queue[qt++] = (uint32_t)c * NAV_LAYERS + (uint32_t)best;
            seeds++;
        }
    }
    }
    qt = nav_grid_flood(&g, queue, qt);
    if (gm_mode_in_play() >= 2) {       /* Free for All, Gun Game: also from the map's own spots nothing leads to yet (a garden
                                           nobody walks into from the house), after the others so that they change nothing */
        float p[3], h;
        for (k = 0; cmap_ffa_spot(k, p, &h); k++) {
            const int c = nav_cell_of(&g, p[0], p[2]), l = c < 0 ? -1 : nav_layer_at(&g, c, p[1], 150.0f);
            char nm[48];
            if (l < 0)
                continue;
            snprintf(nm, sizeof nm, "ffaspot %d", k + 1);
            nav_seed_note(nm, p, c, l);
            if (!g.reach[(size_t)c * NAV_LAYERS + l]) {
                g.reach[(size_t)c * NAV_LAYERS + l] = 1;
                queue[qt++] = (uint32_t)c * NAV_LAYERS + (uint32_t)l;
                seeds++;
                qt = nav_grid_flood(&g, queue, qt);
            }
        }
    }
    qt = nav_warps_flood(&g, queue, qt);
    if (!seeds) {
        fprintf(stderr, "[CMAP] navgen: no spawn stands on the collision (seeds 0)\n");
        goto out;
    }
    nreached = qt;
    /* clearance: cells to the nearest place a step can't go (BFS from the edge cells) */
    {
        uint32_t reached = qt, e;
        qh = qt = 0;
        for (e = 0; e < reached; e++) {
            uint32_t s = queue[e];
            int c = (int)(s / NAV_LAYERS), l = (int)(s % NAV_LAYERS), d, edge = 0;
            const int nb4[4] = { -1, 1, -g.w, g.w };
            for (d = 0; d < 4 && !edge; d++) {
                int n = c + nb4[d];
                edge = n < 0 || n >= (int)cells || (d < 2 && n / g.w != c / g.w) || nav_move(&g, c, l, n) < 0;
            }
            g.dist[s] = edge ? 1 : 0;
        }
        for (e = 0; e < reached; e++)
            if (g.dist[queue[e]] == 1)
                queue[reached + qt++] = queue[e];
        for (qh = 0; qh < qt; qh++) {
            uint32_t s = queue[reached + qh];
            int c = (int)(s / NAV_LAYERS), l = (int)(s % NAV_LAYERS), d;
            const int nb4[4] = { -1, 1, -g.w, g.w };
            for (d = 0; d < 4; d++) {
                int n = c + nb4[d], nl;
                if (n < 0 || n >= (int)cells || (d < 2 && n / g.w != c / g.w))
                    continue;
                nl = nav_move(&g, c, l, n);
                if (nl >= 0 && g.reach[(size_t)n * NAV_LAYERS + nl] && !g.dist[(size_t)n * NAV_LAYERS + nl]) {
                    g.dist[(size_t)n * NAV_LAYERS + nl] = (uint16_t)(g.dist[s] + 1);
                    queue[reached + qt++] = (uint32_t)n * NAV_LAYERS + (uint32_t)nl;
                }
            }
        }
        /* the "navid" nodes first, on the reached floor nearest each place (within 8 cells) */
        for (k = 0; k < cm_nnavid && nn < NAV_MAXN; k++) {
            const int c0 = nav_cell_of(&g, cm_navid_p[k][0], cm_navid_p[k][2]);
            int dz, dx, best = -1;
            float bd = 1e18f;
            if (c0 < 0)
                continue;
            for (dz = -8; dz <= 8; dz++)
                for (dx = -8; dx <= 8; dx++) {
                    const int c = c0 + dz * g.w + dx;
                    int l;
                    if (c < 0 || c >= (int)cells || (c0 % g.w) + dx < 0 || (c0 % g.w) + dx >= g.w)
                        continue;
                    for (l = 0; l < NAV_LAYERS; l++) {
                        const size_t s = (size_t)c * NAV_LAYERS + (size_t)l;
                        float d;
                        if (!g.reach[s] || !floor_ok(&g, c, l))
                            continue;
                        d = (float)(dx * dx + dz * dz) * g.cell * g.cell
                            + 4.0f * (g.fl[s] - cm_navid_p[k][1]) * (g.fl[s] - cm_navid_p[k][1]);
                        if (d < bd) {
                            bd = d;
                            best = (int)s;
                        }
                    }
                }
            if (best < 0) {
                fprintf(stderr, "[CMAP] navid %d: no reached floor near %.0f %.0f %.0f\n", cm_navid_id[k],
                        cm_navid_p[k][0], cm_navid_p[k][1], cm_navid_p[k][2]);
                continue;
            }
            {
                const int c = best / NAV_LAYERS;
                s_nav_xyz[nn][0] = g.x0 + ((c % g.w) + 0.5f) * g.cell;
                s_nav_xyz[nn][1] = g.fl[best] + 10.0f;
                s_nav_xyz[nn][2] = g.z0 + ((c / g.w) + 0.5f) * g.cell;
                s_nav_xyz[nn][3] = fminf(fmaxf((float)g.dist[best], 1.0f) * g.cell, NAV_NODE_W);
                node_c[nn] = c;
                node_l[nn] = best % NAV_LAYERS;
                s_nav_id[nn] = (uint16_t)cm_navid_id[k];
                fprintf(stderr, "[CMAP] navid %d: node %d at %.0f %.0f %.0f (%.0f from the place)\n", cm_navid_id[k], nn,
                        s_nav_xyz[nn][0], s_nav_xyz[nn][1], s_nav_xyz[nn][2], sqrtf(bd));
                nn++;
            }
        }
        nn = nav_warp_nodes(&g, nn, node_c, node_l);
        nn = nav_car_platforms(&g, nn, node_c, node_l);
        nn = nav_routes(&g, nn, node_c, node_l);     /* the walked routes, before the sampler */
        /* candidates: the most open first (lane middles), then the narrow lanes */
        {
            int pass;
            for (pass = 0; pass < 2; pass++) {
                int minc = pass == 0 ? 3 : 2;
                uint16_t dmax = 0;
                ncand = 0;
                for (e = 0; e < reached && ncand < (int)(sizeof cand / sizeof cand[0]); e++)
                    if (g.dist[queue[e]] >= minc && floor_ok(&g, (int)(queue[e] / NAV_LAYERS), (int)(queue[e] % NAV_LAYERS))) {
                        cand[ncand++] = (int)queue[e];
                        if (g.dist[queue[e]] > dmax)
                            dmax = g.dist[queue[e]];
                    }
                /* by clearance, high first (counting sort) */
                {
                    int dd, ci;
                    for (dd = dmax; dd >= minc && nn < NAV_MAXN; dd--)
                        for (ci = 0; ci < ncand && nn < NAV_MAXN; ci++) {
                            int s = cand[ci], c = s / NAV_LAYERS, l = s % NAV_LAYERS, j, ok = 1;
                            float x, y, z;
                            if (g.dist[s] != dd)
                                continue;
                            x = g.x0 + ((c % g.w) + 0.5f) * g.cell;
                            z = g.z0 + ((c / g.w) + 0.5f) * g.cell;
                            y = g.fl[s];
                            for (j = 0; j < nn && ok; j++) {
                                float dx = s_nav_xyz[j][0] - x, dy = s_nav_xyz[j][1] - y, dz = s_nav_xyz[j][2] - z;
                                ok = fabsf(dy) > 200.0f || dx * dx + dz * dz >= spacing * spacing;
                            }
                            if (!ok)
                                continue;
                            s_nav_xyz[nn][0] = x;
                            s_nav_xyz[nn][1] = y + 10.0f;
                            s_nav_xyz[nn][2] = z;
                            s_nav_xyz[nn][3] = fminf(g.dist[s] * g.cell, NAV_NODE_W);
                            node_c[nn] = c;
                            node_l[nn] = l;
                            nn++;
                        }
                }
            }
        }
    }
    /* links: near pairs whose straight walk stays on the floor, not shadowed by a nearer link */
    s_nav_links = 0;
    memset(s_nav_lk, 0xFF, sizeof s_nav_lk);
    nav_route_links();                  /* the walked routes first */
    {
        int a, b, j;
        float maxd = spacing * 1.7f;
        for (a = 0; a < nn; a++) {
            int order[64], no = 0, oi;
            for (b = 0; b < nn && no < 64; b++) {
                float dx = s_nav_xyz[b][0] - s_nav_xyz[a][0], dz = s_nav_xyz[b][2] - s_nav_xyz[a][2];
                if (b != a && dx * dx + dz * dz <= maxd * maxd && fabsf(s_nav_xyz[b][1] - s_nav_xyz[a][1]) < 400.0f)
                    order[no++] = b;
            }
            for (oi = 1; oi < no; oi++) {           /* nearest first */
                int t = order[oi], p = oi;
                float dt = (s_nav_xyz[t][0] - s_nav_xyz[a][0]) * (s_nav_xyz[t][0] - s_nav_xyz[a][0])
                           + (s_nav_xyz[t][2] - s_nav_xyz[a][2]) * (s_nav_xyz[t][2] - s_nav_xyz[a][2]);
                while (p > 0) {
                    int u = order[p - 1];
                    float du = (s_nav_xyz[u][0] - s_nav_xyz[a][0]) * (s_nav_xyz[u][0] - s_nav_xyz[a][0])
                               + (s_nav_xyz[u][2] - s_nav_xyz[a][2]) * (s_nav_xyz[u][2] - s_nav_xyz[a][2]);
                    if (du <= dt)
                        break;
                    order[p] = u;
                    p--;
                }
                order[p] = t;
            }
            for (oi = 0; oi < no; oi++) {
                int la = 0, lb = 0, shadow = 0, dup = 0;
                float ab[2];
                b = order[oi];
                for (j = 0; j < 8; j++) {
                    if (s_nav_lk[a][j] == b)
                        dup = 1;
                    if (s_nav_lk[a][j] != 0xFFFF)
                        la++;
                    if (s_nav_lk[b][j] != 0xFFFF)
                        lb++;
                }
                if (dup || la >= 8 || lb >= 8)
                    continue;
                ab[0] = s_nav_xyz[b][0] - s_nav_xyz[a][0];
                ab[1] = s_nav_xyz[b][2] - s_nav_xyz[a][2];
                for (j = 0; j < 8 && !shadow && s_nav_lk[a][j] != 0xFFFF; j++) {
                    int c = s_nav_lk[a][j];
                    float ac[2] = { s_nav_xyz[c][0] - s_nav_xyz[a][0], s_nav_xyz[c][2] - s_nav_xyz[a][2] };
                    float lab = sqrtf(ab[0] * ab[0] + ab[1] * ab[1]), lac = sqrtf(ac[0] * ac[0] + ac[1] * ac[1]);
                    shadow = lac < lab && (ab[0] * ac[0] + ab[1] * ac[1]) > 0.866f * lab * lac;   /* within 30 degrees */
                }
                if (shadow || (s_nav_minclear = 2, !nav_line(&g, node_c[a], node_l[a], node_c[b], node_l[b])))
                    continue;
                s_nav_lk[a][la] = (uint16_t)b;
                s_nav_lk[b][lb] = (uint16_t)a;
                s_nav_links++;
            }
        }
    }
    fprintf(stderr, "[CMAP] navgen: %u collision triangles (%u flat), grid %dx%d of %.0f, %d seeds, %u cells reached, "
            "%d nodes, %d links (spacing %.0f), %d shut objects in the way; up to %d floors a cell, %u left out\n", bd.n,
            bd.nwalk, g.w, g.h, g.cell, seeds, nreached, nn, s_nav_links, spacing, s_nav_solid, g.most, g.dropped);
    s_nav_minclear = 0;
    nn = nav_join(&g, nn, node_c, node_l, spacing);
    if (cmap_story_level() >= 0x4B)
        nav_pad_links(&g, nn);
    nav_surfaces(&g, nn, node_c, node_l);
    nav_warp_links();
    nav_team_links(nn);
    nn = nav_car_nodes(nn);
    nav_parts(nn);
    nav_swim(&g);
    nav_dump(&g, nn, node_c, node_l);
out:
    nav_grid_free(&g);
    free(queue);
    return nn;
}

/* Into the game's block, 0x38 bytes a node: +0 x y z, +0x0C the radius, +0x10 the id, +0x12 eight links of 4 bytes (u16
 * the node's index, 0xFFFF none, u16 flags), +0x34 the facing. */
static void nav_write(uint32_t blk, int nn)
{
    int i, j;
    for (i = 0; i < nn; i++) {
        uint32_t o = blk + (uint32_t)i * 0x38u;
        memset((void *)XBOX_PTR(o), 0, 0x38);
        MEMF(o) = s_nav_xyz[i][0];
        MEMF(o + 4u) = s_nav_xyz[i][1];
        MEMF(o + 8u) = s_nav_xyz[i][2];
        MEMF(o + 0x0Cu) = s_nav_xyz[i][3];
        MEM16(o + 0x10u) = s_nav_id[i] != 0xFFFFu ? s_nav_id[i] : (uint16_t)(i + 1000);
        MEM8(o + 0x33u) = s_nav_kind[i];
        MEM8(o + 0x35u) = s_nav_par[i];
        for (j = 0; j < 8; j++) {
            MEM16(o + 0x12u + (uint32_t)j * 4u) = s_nav_lk[i][j];
            MEM16(o + 0x14u + (uint32_t)j * 4u) = s_nav_lkf[i][j];   /* 8 = a drop, 1 = jump */
        }
        MEM8(o + 0x34u) = 204;              /* facing, as the multiplayer maps' nodes */
    }
    MEM32(0x0084B0E4u) = (uint32_t)nn;
}

/* The last graph made, for developer tools: count, and per node x y z r. */
const float *cmap_nav_nodes(int *n, const uint16_t (**links)[8])
{
    *n = s_nav_nodes;
    *links = (const uint16_t (*)[8])s_nav_lk;
    return &s_nav_xyz[0][0];
}

int cmap_nav_after(void)
{
    uint32_t blk = MEM32(0x0084B0E0u), lv = MEM32(0x007FA1F4u);
    int nn = 0;
    /* A story world under the donor's rules, or any multiplayer map whose text says navgen (its own lanes replaced by a
     * generated graph: the sampler's test against the originals). */
    if (!(cm_wm_on && lv == cm_wm_level) && !(cm_nav_spacing > 0.0f && lv >= 0x4Bu && lv <= 0x52u
                                            && (uint32_t)cm_text_level == lv))
        return 0;
    if (!blk || !va_ok(blk)) {
        fprintf(stderr, "[CMAP] bot graph: the donor left no block\n");
        return 0;
    }
    if (cm_nav_spacing > 0.0f) {
        LARGE_INTEGER f, t0, t1;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&t0);
        nn = nav_generate(cm_nav_spacing);
        QueryPerformanceCounter(&t1);
        fprintf(stderr, "[CMAP] navgen took %.0f ms\n", (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart);
    }
    s_nav_nodes = nn;
    nav_write(blk, nn);
    fprintf(stderr, "[CMAP] bot graph: %d nodes of ours in place of the donor's\n", nn);
    return 1;
}

/* The game's node -> surface table ([0x0084B330] + 0x8DF8, a signed byte per node, built once by 0x00371630 from
 * task_mp_init) gives each node the first surface holding it (0x0035A090; all priorities 0). Our surfaces overlap on
 * purpose (the corridors along links, the 2-cell growth), so a node could get a neighbour's surface, whose outline
 * doesn't follow that node's own links: the carrot then stops at its edge. Each frame of a match on our surfaces, once
 * per new table: every node gets its own group's surface (s_node_surf). The bot's surface follows the next node's when
 * its carrot crosses, so this is what the bots steer by. */
void cmap_nav_frame(void)
{
    uint32_t base, tab, n, i, changed = 0;
    if (s_surf_hdr && MEM32(0x0084B264u) == s_surf_hdr && gm_attack())
        gates_links();
    if (!s_surf_hdr || MEM32(0x0084B264u) != s_surf_hdr || !(base = MEM32(0x0084B330u)) || !va_ok(base))
        return;
    tab = MEM32(base + 0x8DF8u);
    n = MEM32(0x0084B0E4u);
    if (!tab || tab == s_nodesurf_tab || !va_ok(tab) || n != (uint32_t)s_nav_nodes || n > NAV_MAXN)
        return;
    for (i = 0; i < n; i++)
        if (s_node_surf[i] >= 0 && (int8_t)MEM8(tab + i) != s_node_surf[i]) {
            MEM8(tab + i) = (uint8_t)s_node_surf[i];
            changed++;
        }
    s_nodesurf_tab = tab;
    fprintf(stderr, "[CMAP] navgen: the game's node surfaces set to their own groups' (%u of %u changed)\n",
            changed, n);
}

/* ── The areas a bot's job names ──────────────────────────────────────────────────────────────────────────────────
 * The rules' task gives jobs with bot surfaces by number (Fortress Deux: guard 6 for the Tediz, 14 for the SHC; patrol 5
 * and 6): on our graph those are whatever ground came out with that number, so on the Windmill 5 of 8 bots a team
 * "guarded" a slope by the Tediz base and a spot by the Poo Cabin (the user's report, 2026-12-27).
 * Type 11 without a node (+0xC = -1; its areas from +0x10, ended by -1, the count + 1 at +0x8C): the ground from which
 * the team's guard places (cm_guard_places) are at most GUARD_WALK to walk, never as the crow flies: what lies under a
 * flag on a hill is a long way off. Type 15, pairs (area, node) from +0xC: each node's own area. */
#define GUARD_WALK  2200.0f
#define GUARD_AREAS 24                  /* the job has room for 31 with the -1 */
/* Attack and Defend's gates. The graph is made with all of them open; a link through one that is still shut is closed for both sides (flags 2 and 4, as a
 * team's wall) until its goal has fallen: bots pressed against the fields before (seen 2026-12-29: six of seven for the first 18 s, eight for a minute). */
static uint8_t s_link_goal[NAV_MAXN][8];        /* the goal that opens a link, 0 = none has to */
static uint32_t s_gates_tab;
static int s_gates_stage = -1, s_ngated;
static int s_comp[NAV_MAXN];                    /* the ground one can walk about on with the gates as they are now */

static int link_shut(int n, int k) { return s_ngated && s_link_goal[n][k] > s_gates_stage; }

static int seg_tri(const float *a, const float *b, const float *q)
{
    float e1[3], e2[3], d[3], p[3], t[3], u[3], det, x, y, z;
    int c;
    for (c = 0; c < 3; c++) {
        e1[c] = q[3 + c] - q[c];
        e2[c] = q[6 + c] - q[c];
        d[c] = b[c] - a[c];
        t[c] = a[c] - q[c];
    }
    p[0] = d[1] * e2[2] - d[2] * e2[1]; p[1] = d[2] * e2[0] - d[0] * e2[2]; p[2] = d[0] * e2[1] - d[1] * e2[0];
    det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
    if (fabsf(det) < 1e-3f)
        return 0;
    x = (t[0] * p[0] + t[1] * p[1] + t[2] * p[2]) / det;
    u[0] = t[1] * e1[2] - t[2] * e1[1]; u[1] = t[2] * e1[0] - t[0] * e1[2]; u[2] = t[0] * e1[1] - t[1] * e1[0];
    y = (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / det;
    z = (e2[0] * u[0] + e2[1] * u[1] + e2[2] * u[2]) / det;
    return x >= 0.0f && y >= 0.0f && x + y <= 1.0f && z >= 0.0f && z <= 1.0f;
}

static void gate_tri(void *ctx, const float *q)
{
    static const float up[3] = { 25.0f, 55.0f, 85.0f };
    const int goal = *(const int *)ctx;
    float lo[3], hi[3];
    int i, k, c, h;
    for (c = 0; c < 3; c++) {
        lo[c] = fminf(q[c], fminf(q[3 + c], q[6 + c]));
        hi[c] = fmaxf(q[c], fmaxf(q[3 + c], q[6 + c]));
    }
    for (i = 0; i < s_nav_nodes; i++)
        for (k = 0; k < 8; k++) {
            const int j = s_nav_lk[i][k];
            const float *a = s_nav_xyz[i], *b = j < s_nav_nodes ? s_nav_xyz[j] : NULL;
            if (!b || s_link_goal[i][k] >= goal)        /* through two gates: the later goal counts */
                continue;
            if (fmaxf(a[0], b[0]) < lo[0] || fminf(a[0], b[0]) > hi[0] || fmaxf(a[2], b[2]) < lo[2] || fminf(a[2], b[2]) > hi[2]
                || fmaxf(a[1], b[1]) + 100.0f < lo[1] || fminf(a[1], b[1]) > hi[1])
                continue;
            for (h = 0; h < 3; h++) {
                const float p[3] = { a[0], a[1] + up[h], a[2] }, r[3] = { b[0], b[1] + up[h], b[2] };
                if (seg_tri(p, r, q)) {
                    s_ngated += !s_link_goal[i][k];
                    s_link_goal[i][k] = (uint8_t)goal;
                    break;
                }
            }
        }
}

static void gates_links(void)
{
    const uint32_t blk = MEM32(0x0084B0E0u);
    const int stage = attack_stage();
    int i, j, k, again;
    if (!va_ok(blk) || MEM32(0x0084B0E4u) != (uint32_t)s_nav_nodes)
        return;
    if (s_gates_tab != s_surf_hdr) {
        const CmapGoal *g;
        const int n = cmap_goals(&g);
        memset(s_link_goal, 0, sizeof s_link_goal);
        s_ngated = 0;
        for (i = 1; i <= n; i++)
            cmap_gate_tris(i, gate_tri, &i);
        s_gates_tab = s_surf_hdr;
        s_gates_stage = -1;
        fprintf(stderr, "[CMAP] gates: %d links of the bots' lead through one\n", s_ngated);
    }
    if (stage == s_gates_stage)
        return;
    s_gates_stage = stage;
    s_guard_tab = 0;
    for (i = 0; i < s_nav_nodes; i++) {
        s_comp[i] = i;
        for (k = 0; k < 8; k++)
            if (s_link_goal[i][k])
                MEM16(blk + (uint32_t)i * 0x38u + 0x14u + (uint32_t)k * 4u) = (uint16_t)(s_nav_lkf[i][k] | (link_shut(i, k) ? 6u : 0u));
    }
    do
        for (again = 0, i = 0; i < s_nav_nodes; i++)
            for (k = 0; k < 8; k++)
                if ((j = s_nav_lk[i][k]) < s_nav_nodes && !link_shut(i, k) && s_comp[i] != s_comp[j]) {
                    s_comp[i] = s_comp[j] = s_comp[i] < s_comp[j] ? s_comp[i] : s_comp[j];
                    again = 1;
                }
    while (again);
}

/* A defender who can't get to the open goal's ground (it lies in front of a gate that is shut, he behind it): the ground of his own side nearest to it. */
static int guard_behind(int comp, int *out)
{
    float near_[128], best;
    const CmapGoal *g;
    const int n = cmap_goals(&g), stage = attack_stage();
    int i, k, at;
    out[0] = -1;
    if (stage >= n)
        return 0;
    for (i = 0; i < 128; i++)
        near_[i] = 1e18f;
    for (i = 0; i < s_nav_nodes; i++) {
        const float dx = s_nav_xyz[i][0] - g[stage].p[0], dy = s_nav_xyz[i][1] - g[stage].p[1], dz = s_nav_xyz[i][2] - g[stage].p[2], d = dx * dx + 4.0f * dy * dy + dz * dz;
        if (s_comp[i] == comp && s_node_surf[i] >= 0 && s_nav_lk[i][0] != 0xFFFF && d < near_[s_node_surf[i]])
            near_[s_node_surf[i]] = d;
    }
    for (k = 0; k < 8; k++) {
        for (best = 1e18f, at = -1, i = 0; i < 128; i++)
            if (near_[i] < best) {
                best = near_[i];
                at = i;
            }
        if (at < 0)
            break;
        out[k] = at;
        near_[at] = 1e18f;
    }
    out[k] = -1;
    return k;
}

#define GUARD_ALONE 8                   /* a flag on fewer linked nodes than this: the nearest bigger ground instead */
static int s_guard_area[2][GUARD_AREAS + 1], s_guard_n[2];

static void guard_areas(int team)
{
    static float walk[NAV_MAXN];
    static int part[NAV_MAXN], size[NAV_MAXN];
    static uint8_t done[NAV_MAXN];
    float near_[128], place[8][3];
    const int np = cm_guard_places(team, place, 8), n = s_nav_nodes;
    int i, j, k, p, again, *out = s_guard_area[team];
    s_guard_n[team] = 0;
    out[0] = -1;
    if (np == 0 || n <= 0)
        return;
    for (i = 0; i < n; i++) {           /* the graph's parts, links taken both ways */
        part[i] = i;
        walk[i] = 1e9f;
        done[i] = 0;
        size[i] = 0;
    }
    do
        for (again = 0, i = 0; i < n; i++)
            for (k = 0; k < 8; k++)
                if ((j = s_nav_lk[i][k]) < n && part[i] != part[j]) {
                    part[i] = part[j] = part[i] < part[j] ? part[i] : part[j];
                    again = 1;
                }
    while (again);
    for (i = 0; i < n; i++)
        size[part[i]]++;
    for (p = 0; p < np; p++)
        for (k = 0; k < 2; k++) {       /* the nearest node on ground of some size, else the nearest of any */
            float best = 1e18f;
            int at = -1;
            for (i = 0; i < n; i++) {
                const float dx = s_nav_xyz[i][0] - place[p][0], dy = s_nav_xyz[i][1] - place[p][1],
                            dz = s_nav_xyz[i][2] - place[p][2], d = dx * dx + 4.0f * dy * dy + dz * dz;
                if (d < best && (k || size[part[i]] >= GUARD_ALONE)) {
                    best = d;
                    at = i;
                }
            }
            if (at >= 0) {
                walk[at] = 0.0f;
                break;
            }
        }
    for (;;) {                          /* Dijkstra against the links: how far a bot walks to the place */
        int at = -1;
        for (i = 0; i < n; i++)
            if (!done[i] && walk[i] <= GUARD_WALK && (at < 0 || walk[i] < walk[at]))
                at = i;
        if (at < 0)
            break;
        done[at] = 1;
        for (i = 0; i < n; i++)
            for (k = 0; k < 8; k++)
                if (s_nav_lk[i][k] == at && !link_shut(i, k)) {
                    const float dx = s_nav_xyz[i][0] - s_nav_xyz[at][0], dy = s_nav_xyz[i][1] - s_nav_xyz[at][1],
                                dz = s_nav_xyz[i][2] - s_nav_xyz[at][2], d = walk[at] + sqrtf(dx * dx + dy * dy + dz * dz);
                    if (d < walk[i])
                        walk[i] = d;
                }
    }
    for (i = 0; i < 128; i++)
        near_[i] = 1e9f;
    for (i = 0; i < n; i++)
        if (done[i] && s_node_surf[i] >= 0 && walk[i] < near_[s_node_surf[i]])
            near_[s_node_surf[i]] = walk[i];
    for (k = 0; k < GUARD_AREAS; k++) { /* the nearest first */
        int at = -1;
        for (i = 0; i < 128; i++)
            if (near_[i] < 1e9f && (at < 0 || near_[i] < near_[at]))
                at = i;
        if (at < 0)
            break;
        out[k] = at;
        near_[at] = 1e9f;
    }
    out[k] = -1;
    s_guard_n[team] = k;
    fprintf(stderr, "[CMAP] guards: the %s guard %d areas round %.0f %.0f %.0f\n", team == 1 ? "Tediz" : "SHC", k,
            place[0][0], place[0][1], place[0][2]);
}

static int s_patrol[12], s_patrol_n;

/* The script's patrol names no place of this map: twelve of ours, spread over the biggest connected part, for both teams, as the originals' own
 * patrols (Castle Von: both sides of the gorge). Without it the bots only roam, and hardly ever further than 2500 (0x0036AB20). */
int cmap_job_patrol(uint32_t job)
{
    int i, k;                                   /* file level: static uint32_t s_patrol_tab; static int s_patrol[12], s_patrol_n; */
    if (!s_surf_hdr || MEM32(0x0084B264u) != s_surf_hdr)
        return 0;
    if (s_patrol_tab != s_surf_hdr) {           /* set to 0 where s_guard_tab is cleared: the next match may get the same address */
        static int part[NAV_MAXN], size[NAV_MAXN];
        int again, big = 0;
        for (i = 0; i < s_nav_nodes; i++) { part[i] = i; size[i] = 0; }
        do
            for (again = 0, i = 0; i < s_nav_nodes; i++)
                for (k = 0; k < 8; k++) {
                    const int j = s_nav_lk[i][k];
                    if (j < s_nav_nodes && part[i] != part[j]) { part[i] = part[j] = part[i] < part[j] ? part[i] : part[j]; again = 1; }
                }
        while (again);
        for (i = 0; i < s_nav_nodes; i++)
            if (++size[part[i]] > size[big]) big = part[i];
        for (s_patrol_n = 0; s_patrol_n < 12; s_patrol_n++) {              /* each the farthest from those before it */
            float far_ = -1.0f;
            int b = -1;
            for (i = 0; i < s_nav_nodes; i++) {
                float d = 1e18f;
                if (part[i] != big || s_nav_kind[i] || s_nav_lk[i][0] == 0xFFFF || s_node_surf[i] < 0)
                    continue;
                for (k = 0; k < s_patrol_n; k++) {
                    const float dx = s_nav_xyz[i][0] - s_nav_xyz[s_patrol[k]][0], dy = s_nav_xyz[i][1] - s_nav_xyz[s_patrol[k]][1], dz = s_nav_xyz[i][2] - s_nav_xyz[s_patrol[k]][2];
                    d = fminf(d, dx * dx + dy * dy + dz * dz);
                }
                if (d > far_) { far_ = d; b = i; }
            }
            if (b < 0 || far_ <= 0.0f)
                break;
            s_patrol[s_patrol_n] = b;
        }
        s_patrol_tab = s_surf_hdr;
    }
    if (s_patrol_n < 2)
        return 0;
    for (i = 0; i < s_patrol_n; i++) {
        MEM32(job + 0x0Cu + 8u * (uint32_t)i) = (uint32_t)s_node_surf[s_patrol[i]];
        MEM32(job + 0x10u + 8u * (uint32_t)i) = (uint32_t)s_patrol[i];
    }
    MEM32(job + 0x8Cu) = 2u * (uint32_t)s_patrol_n;
    return 1;
}

/* From sub_00338E50, before the game reads the job. The task may deal the jobs out again at any time: always looked at.
 * 1 = no job: a guard without ground to guard (no flag in the map, or no graph near it). The script's own area numbers may not
 * even exist, and the game reads past the areas' table with one (0x0036AB20: a crash on a map of four one-point parts, 2026-12-27). */
/* The bots' node nearest a place, of those with a way on and ground of their own; -1 none. */
int cmap_node_near(const float *p)
{
    float best = 1e18f;
    int n, b = -1;
    for (n = 0; n < s_nav_nodes; n++) {
        const float dx = s_nav_xyz[n][0] - p[0], dy = s_nav_xyz[n][1] - p[1], dz = s_nav_xyz[n][2] - p[2], d = dx * dx + 4.0f * dy * dy + dz * dz;
        if (s_nav_lk[n][0] != 0xFFFF && s_node_surf[n] >= 0 && d < best) {
            best = d;
            b = n;
        }
    }
    return b;
}

/* Attack and Defend: whatever the rules' script gives a bot, an attacker goes to the open goal (type 12, a node to stand on), a defender
 * guards the ground round it (type 11, areas: cm_guard_places). */
static void job_attack(uint32_t job, uint32_t bot)
{
    static int stage = -1;
    const uint32_t slot = MEM16(bot + 0x60u);
    const int node = attack_goal_node();
    if (node < 0 || slot >= 16u)
        return;
    if (stage != attack_stage()) {
        stage = attack_stage();
        s_guard_tab = 0;
    }
    if (gm_slot_side((int)slot) == cmap_attackers()) {
        MEM32(job + 4u) = 12u;
        MEM32(job + 0x0Cu) = (uint32_t)node;
        MEM32(job + 0x10u) = 0xFFFFFFFFu;
        MEM32(job + 0x8Cu) = 1u;
    } else {
        MEM32(job + 4u) = 11u;
        MEM32(job + 0x0Cu) = 0xFFFFFFFFu;
    }
}

/* The map's own patrol points for that side, two or more: the nodes nearest to them, worked out once for a set of surfaces. */
static int job_patrol_own(uint32_t job, int team)
{
    static int own[2][16], n[2];
    int i, t;
    if (s_patrol_own_tab != s_surf_hdr) {
        s_patrol_own_tab = s_surf_hdr;
        for (t = 0; t < 2; t++) {
            float p[16][3];
            const int np = cm_patrol_places(t, p, 16);
            for (n[t] = 0, i = 0; i < np; i++) {
                const int b = cmap_node_near(p[i]);
                if (b >= 0)
                    own[t][n[t]++] = b;
            }
            if (np)
                fprintf(stderr, "[CMAP] bots: the %s patrol %d places of the map's own\n", t ? "Tediz" : "SHC", n[t]);
        }
    }
    if (n[team] < 2)
        return 0;
    for (i = 0; i < n[team]; i++) {
        MEM32(job + 0x0Cu + 8u * (uint32_t)i) = (uint32_t)s_node_surf[own[team][i]];
        MEM32(job + 0x10u + 8u * (uint32_t)i) = (uint32_t)own[team][i];
    }
    MEM32(job + 0x8Cu) = 2u * (uint32_t)n[team];
    return 1;
}

/* RECOMP_BOTS_FRONT, for comparing: 0 = as before 2026-12-30, 1 = the places round the middle the same for both sides, 2 = the side with the
 * shorter walk stays on its own side of it, 3 = the script's places, only without those the map lacks. */
#define FRONT_DEFAULT 2
int cmap_bots_front(void)
{
    static int v = -1;
    const char *e;
    if (v < 0)
        v = (e = getenv("RECOMP_BOTS_FRONT")) != NULL && *e >= '0' && *e <= '3' ? *e - '0' : FRONT_DEFAULT;
    return v;
}

static int front_mode(void)             /* Team Deathmatch */
{
    return cmap_bots_front() > 0 && MEM8(0x00862C66u) == 1u && !gm_no_teams() && !gm_infection() && !gm_jug() && !gm_attack();
}

/* How far that side walks to each node from its own starts, 1e9 = it can't. */
static int walk_from_start(int team, float *walk)
{
    static uint8_t done[NAV_MAXN];
    float p[16][3];
    const int np = cm_base_places(team, p, 16), n = s_nav_nodes;
    const uint16_t shut = team == 1 ? 4u : 2u;
    int i, k, got = 0;
    for (i = 0; i < n; i++) {
        walk[i] = 1e9f;
        done[i] = 0;
    }
    for (i = 0; i < np; i++)
        if ((k = cmap_node_near(p[i])) >= 0) {
            walk[k] = 0.0f;
            got = 1;
        }
    for (;;) {
        int at = -1;
        for (i = 0; i < n; i++)
            if (!done[i] && walk[i] < 1e9f && (at < 0 || walk[i] < walk[at]))
                at = i;
        if (at < 0)
            return got;
        done[at] = 1;
        for (k = 0; k < 8; k++) {
            const int j = s_nav_lk[at][k];
            float dx, dy, dz, d;
            if (j >= n || (s_nav_lkf[at][k] & shut))
                continue;
            dx = s_nav_xyz[j][0] - s_nav_xyz[at][0];
            dy = s_nav_xyz[j][1] - s_nav_xyz[at][1];
            dz = s_nav_xyz[j][2] - s_nav_xyz[at][2];
            d = walk[at] + sqrtf(dx * dx + dy * dy + dz * dz);
            if (d < walk[j])
                walk[j] = d;
        }
    }
}

/* Up to most more places with a way of lo to hi, each the farthest from those before it (the first the nearest to at); none nearer than 300. */
static int front_spread(const float *way, float lo, float hi, float at, int *out, int have, int most)
{
    int i, k, n;
    for (n = have; n < have + most; n++) {
        float far_ = -1.0f;
        int b = -1;
        for (i = 0; i < s_nav_nodes; i++) {
            float d = 1e18f;
            if (way[i] < lo || way[i] > hi)
                continue;
            if (n == 0)
                d = 1e6f / (0.001f + fabsf(way[i] - at));
            for (k = 0; k < n; k++) {
                const float dx = s_nav_xyz[i][0] - s_nav_xyz[out[k]][0], dy = s_nav_xyz[i][1] - s_nav_xyz[out[k]][1], dz = s_nav_xyz[i][2] - s_nav_xyz[out[k]][2];
                d = fminf(d, dx * dx + dy * dy + dz * dz);
            }
            if (d > far_) {
                far_ = d;
                b = i;
            }
        }
        if (b < 0 || (n > 0 && far_ < 300.0f * 300.0f))
            break;
        out[n] = b;
    }
    return n;
}

static int way_cmp(const void *a, const void *b)
{
    const float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* Team Deathmatch: the script's twelve places are the rules' map's own, spread over all of it. Here they lie round the front: the ground is cut
 * in two halves by how far each side walks to it (way 0 = the Tediz' start, 1 = the SHC's; the front = the median), eight within FRONT_WIDE of
 * it for both sides and up to three more beyond it, on the enemy's side. The side with the clearly shorter walk (FRONT_EVEN) would stand
 * before the other's door: in variant 2 its places end just past the front, with one beyond. 2026-12-30, _work/n1230/prep/bots.md. */
#define FRONT_WIDE 0.12f
#define FRONT_EVEN 0.06f                /* nearer to half way than this: the front is half way (a mirrored map's ground never comes out quite even) */
static int job_patrol_front(uint32_t job, int team)
{
    static int list[2][12], n[2];
    int i, t;
    if (s_front_tab != s_surf_hdr) {
        static float walk[2][NAV_MAXN], way[NAV_MAXN], sorted[NAV_MAXN];
        float best = 1e9f, front;
        int m = 0;
        s_front_tab = s_surf_hdr;
        n[0] = n[1] = 0;
        if (walk_from_start(0, walk[0]) && walk_from_start(1, walk[1]))
            for (i = 0; i < s_nav_nodes; i++) {
                way[i] = -1.0f;
                if (walk[0][i] >= 1e9f || walk[1][i] >= 1e9f || s_nav_kind[i] || s_nav_lk[i][0] == 0xFFFF || s_node_surf[i] < 0)
                    continue;
                best = fminf(best, walk[0][i] + walk[1][i]);
                sorted[m++] = way[i] = walk[1][i] / fmaxf(1.0f, walk[0][i] + walk[1][i]);
            }
        if (m) {
            int both[12], nb;
            qsort(sorted, m, sizeof sorted[0], way_cmp);
            front = fminf(0.65f, fmaxf(0.35f, sorted[m / 2]));
            if (fabsf(front - 0.5f) < FRONT_EVEN)
                front = 0.5f;
            for (i = 0; i < s_nav_nodes; i++)
                if (way[i] >= 0.0f && walk[0][i] + walk[1][i] > 1.2f * best)
                    way[i] = -1.0f;             /* a dead end off the way between the two */
            nb = front_spread(way, front - FRONT_WIDE, front + FRONT_WIDE, front, both, 0, 8);
            for (t = 0; t < 2; t++) {
                const float s = t ? 1.0f : -1.0f, own = t ? front : 1.0f - front;      /* s: towards the enemy */
                const int hold = cmap_bots_front() == 2 && own < 0.5f;
                const float a = front + s * FRONT_WIDE, b = front + s * (2.0f * FRONT_WIDE + 0.02f), c = front + s * 0.03f, d = front - s * FRONT_WIDE;
                if (hold) {
                    n[t] = front_spread(way, fminf(c, d), fmaxf(c, d), front, list[t], 0, 9);
                } else {
                    memcpy(list[t], both, sizeof both);
                    n[t] = nb;
                }
                n[t] = front_spread(way, fminf(a, b), fmaxf(a, b), front, list[t], n[t], hold ? 1 : 3);
                fprintf(stderr, "[CMAP] bots: the front at %.2f of the way from the Tediz (%.0f to walk between the starts); the %s: %d places%s:", front, best,
                        t ? "Tediz" : "SHC", n[t], hold ? ", on their own side" : "");
                for (i = 0; i < n[t]; i++)
                    fprintf(stderr, " %.0f %.0f %.0f (%.2f)", s_nav_xyz[list[t][i]][0], s_nav_xyz[list[t][i]][1], s_nav_xyz[list[t][i]][2], way[list[t][i]]);
                fprintf(stderr, "\n");
            }
        } else {
            fprintf(stderr, "[CMAP] bots: no ground both sides can walk to from their starts: no places round the middle\n");
        }
    }
    if (n[0] < 3 || n[1] < 3)
        return 0;
    for (i = 0; i < n[team]; i++) {
        MEM32(job + 0x0Cu + 8u * (uint32_t)i) = (uint32_t)s_node_surf[list[team][i]];
        MEM32(job + 0x10u + 8u * (uint32_t)i) = (uint32_t)list[team][i];
    }
    MEM32(job + 0x8Cu) = 2u * (uint32_t)n[team];
    return 1;
}

/* A patrolling bot's place in the job's list (AI +0x19C) may lie past the end of ours. */
static void job_step_ok(uint32_t job, uint32_t slot)
{
    const uint32_t step = MEM32(0x0084B330u) + 0x38u + slot * 0x8CCu + 0x19Cu;
    if ((int32_t)MEM32(step) >= (int32_t)MEM32(job + 0x8Cu))
        MEM32(step) = 0xFFFFFFFFu;
}

/* After the game's own step: a bot at one of its patrol's places walks about for 10 to 19 s (AI +0x1A0, written only as it gets there), most
 * likely back towards the middle of its own side (0x0036AB20). In Team Deathmatch 3 to 5 s, then the next place. */
void cmap_job_after(uint32_t job, uint32_t bot)
{
    uint32_t slot, left;
    if (!s_surf_hdr || MEM32(0x0084B264u) != s_surf_hdr || !va_ok(job) || !va_ok(bot) || MEM32(job + 4u) != 15u || !front_mode())
        return;
    slot = MEM16(bot + 0x60u);
    left = MEM32(0x0084B330u) + 0x38u + slot * 0x8CCu + 0x1A0u;
    if (slot < 16u && MEMF(left) > 5.0f)
        MEMF(left) = 3.0f + (float)(slot % 3u);
}

int cmap_job_areas(uint32_t job, uint32_t bot)
{
    uint32_t type, i, slot;
    int team;
    if (!s_surf_hdr || MEM32(0x0084B264u) != s_surf_hdr || !va_ok(job) || !va_ok(bot))
        return 0;
    if (gm_attack())
        job_attack(job, bot);
    type = MEM32(job + 4u);
    slot = MEM16(bot + 0x60u);
    if (type == 11u && MEM32(job + 0x0Cu) == 0xFFFFFFFFu && slot < 16u) {
        team = MEM32(0x007761A0u + 4u * slot) == 1u;
        if (s_guard_tab != MEM32(0x0084B0E0u)) {
            s_guard_tab = MEM32(0x0084B0E0u);
            guard_areas(0);
            guard_areas(1);
        }
        if (gm_attack() && s_ngated && s_gates_stage >= 0) {
            const int goal = attack_goal_node(), me = cmap_node_near((const float *)XBOX_PTR(MEM32(0x0084A5F8u) + slot * 0x6D0u + 0x78u));
            int own[9], n;
            if (goal >= 0 && me >= 0 && s_comp[goal] != s_comp[me] && (n = guard_behind(s_comp[me], own)) > 0) {
                for (i = 0; i <= (uint32_t)n; i++)
                    MEM32(job + 0x10u + 4u * i) = (uint32_t)own[i];
                MEM32(job + 0x8Cu) = (uint32_t)n + 1u;
                return 0;
            }
        }
        if (s_guard_n[team] == 0)
            return 1;
        for (i = 0; i <= (uint32_t)s_guard_n[team]; i++)
            MEM32(job + 0x10u + 4u * i) = (uint32_t)s_guard_area[team][i];
        MEM32(job + 0x8Cu) = (uint32_t)s_guard_n[team] + 1u;
    } else if (type == 10u && MEM32(job + 0x0Cu) < 0x80u && MEM32(job + 0x10u) != 0xFFFFFFFFu) {     /* attack that character (a core), with its area on the script's map */
        const uint32_t at = MEM32(0x0084A5F8u) + MEM32(job + 0x0Cu) * 0x6D0u + 0x78u;
        float best = 1e18f;
        int n, b = -1;
        for (n = 0; n < s_nav_nodes; n++) {
            const float dx = s_nav_xyz[n][0] - MEMF(at), dy = s_nav_xyz[n][1] - MEMF(at + 4u), dz = s_nav_xyz[n][2] - MEMF(at + 8u), d = dx * dx + 4.0f * dy * dy + dz * dz;
            if (s_nav_lk[n][0] != 0xFFFF && s_node_surf[n] >= 0 && d < best) {
                best = d;
                b = n;
            }
        }
        if (b < 0)
            return 1;
        MEM32(job + 0x10u) = (uint32_t)s_node_surf[b];
        MEM32(job + 0x14u) = 0xFFFFFFFFu;
        MEM32(job + 0x8Cu) = 2u;
    } else if (type == 13u && (int16_t)MEM16(job + 0x1E4u) == -1 && MEM32(job + 0x0Cu) < 0x80u) {     /* fetch a flag that stands on no
                                           surface (in a rock, on a crate): the nearest node's, or he never takes a step */
        const uint32_t at = MEM32(0x0084A5F8u) + MEM32(job + 0x0Cu) * 0x6D0u + 0x78u;
        float best = 1e18f;
        int n, b = -1;
        for (n = 0; n < s_nav_nodes; n++) {
            const float dx = s_nav_xyz[n][0] - MEMF(at), dy = s_nav_xyz[n][1] - MEMF(at + 4u), dz = s_nav_xyz[n][2] - MEMF(at + 8u);
            const float d = dx * dx + 4.0f * dy * dy + dz * dz;
            if (s_nav_lk[n][0] != 0xFFFF && s_node_surf[n] >= 0 && d < best) {
                best = d;
                b = n;
            }
        }
        if (b >= 0) {
            MEM16(job + 0x1E4u) = (uint16_t)(int16_t)s_node_surf[b];
            fprintf(stderr, "[CMAP] fetch: character %u stands on no bot surface, node %d's (%.0f away)\n", MEM32(job + 0x0Cu), b, sqrtf(best));
        }
    } else if (type == 11u && MEM32(job + 0x0Cu) != 0xFFFFFFFFu) {     /* guard a node, with its area's number on the script's own map: ours */
        const uint32_t node = MEM32(job + 0x0Cu);
        if (node >= (uint32_t)s_nav_nodes || s_node_surf[node] < 0)
            return 1;
        MEM32(job + 0x10u) = (uint32_t)s_node_surf[node];
        MEM32(job + 0x14u) = 0xFFFFFFFFu;
        MEM32(job + 0x8Cu) = 2u;
    } else if (type == 15u && slot < 16u && job_patrol_own(job, (int)MEM32(0x007761A0u + 4u * slot) & 1)) {
        job_step_ok(job, slot);
        return 0;
    } else if (type == 15u && slot < 16u && front_mode() && cmap_bots_front() < 3 && job_patrol_front(job, (int)MEM32(0x007761A0u + 4u * slot) & 1)) {
        job_step_ok(job, slot);
        return 0;
    } else if (type == 15u && slot < 16u && cmap_bots_front()) {
        uint32_t w = 0;                 /* a place the map lacks goes out: its area's number is one of ours, and a bot there counts as arrived */
        for (i = 0; i + 1u < MEM32(job + 0x8Cu) && i < 32u; i += 2) {
            const uint32_t node = MEM32(job + 0x10u + 4u * i);
            if (node >= (uint32_t)s_nav_nodes || s_node_surf[node] < 0)
                continue;
            MEM32(job + 0x0Cu + 4u * w) = (uint32_t)s_node_surf[node];
            MEM32(job + 0x10u + 4u * w) = node;
            w += 2;
        }
        if (w >= 4u)
            MEM32(job + 0x8Cu) = w;
        else if (!cmap_job_patrol(job))
            return 1;
        job_step_ok(job, slot);
    } else if (type == 15u) {
        for (i = 0; i + 1u < MEM32(job + 0x8Cu) && i < 32u; i += 2) {
            const uint32_t node = MEM32(job + 0x10u + 4u * i);
            if (node < (uint32_t)s_nav_nodes && s_node_surf[node] >= 0)
                MEM32(job + 0x0Cu + 4u * i) = (uint32_t)s_node_surf[node];
        }
    }
    return 0;
}

/* The bots' "surface" (the level's walkable areas, aid\surface\<map>). The Dumbot brain (0x0033B8F0) takes the enemy
 * flag as its goal only through it: 0x0035A090 finds the surface polygon holding a place (-1 with no surface = the flag
 * dropped as a goal), and the node finder 0x003748D0 looks through that surface's node list ([0x0084B330] + 0x145B4 /
 * 0x145B8, built by task_mp_init -> 0x00374270 from every linked node inside it). A custom map's world has none (the
 * donor's is skipped: it describes the donor's ground), so without ours the bots stand still.
 *
 * Ours are navgen's, one per group of linked nodes (nav_surfaces; at most 127, the game keeps a node's surface in a
 * signed byte). RECOMP_CMAP_SURFACE=rect makes one rectangle over the whole graph instead, every height (one surface =
 * walk straight at the goal, also into a river), =off none. Put in [0x0084B264] right after the game's "no surface"
 * branch (from the sub_00359E10 wrapper; the bot graph exists by then).
 *
 * Layout as the game's files (pointers absolute here; offsets from the data in a file): header u32 list, s16 count; list
 * of record pointers; record +0 s16 type (4: the type most of Fortress Deux's 50 are; the flag search takes types 0, 1,
 * 4, 5), +2 s16 index, +4 u32 outline, +8 s16 its points, +0xC u32 holes, +0x10 s16 their count, +0x14 u32 height map,
 * +0x18 / +0x1A u8 its size (log2 x / z), +0x1C..+0x26 s16 box x0 y0 z0 x1 y1 z1, +0x28 u8 priority; an outline point =
 * f32 x y z, u16 0, u16 its normal index (into [0x0084B274]; 0 there = worked out from the neighbours). A height map of
 * zeros = the whole box's height. */
void cmap_surface_make(void)
{
    const char *e = getenv("RECOMP_CMAP_SURFACE");     /* off, rect, or (unset) navgen's, one per node group */
    float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
    uint32_t hdr, list, rec, pts, hmap;
    short bx[6];
    int i, k;
    if ((e && !strcmp(e, "off")) || s_nav_nodes <= 0)
        return;
    if (s_surf_hdr && !(e && !strcmp(e, "rect"))) {
        MEM32(0x0084B264u) = s_surf_hdr;
        fprintf(stderr, "[CMAP] surface: navgen's %d in place, for the bots' flag goals\n", s_surf_n);
        return;
    }
    for (i = 0; i < s_nav_nodes; i++)
        for (k = 0; k < 3; k++) {
            if (s_nav_xyz[i][k] < lo[k]) lo[k] = s_nav_xyz[i][k];
            if (s_nav_xyz[i][k] > hi[k]) hi[k] = s_nav_xyz[i][k];
        }
    for (k = 0; k < 3; k++) {                   /* room round the graph: flags and spawns stand off the nodes */
        const float m = k == 1 ? 1500.0f : 2000.0f;
        const float a = fmaxf(lo[k] - m, -32000.0f), b = fminf(hi[k] + m, 32000.0f);
        bx[k] = (short)a;
        bx[k + 3] = (short)b;
    }
    hdr = cm_blk_alloc(16);
    list = cm_blk_alloc(16);
    rec = cm_blk_alloc(0x40);
    pts = cm_blk_alloc(4 * 16);
    hmap = cm_blk_alloc(16);                       /* 2 x 2 points of (low, high) bytes: 0 = the box's own heights */
    if (!hdr || !list || !rec || !pts || !hmap) {
        fprintf(stderr, "[CMAP] surface: no room in the block\n");
        return;
    }
    MEM32(hdr) = list;
    MEM16(hdr + 4u) = 1;
    MEM32(list) = rec;
    MEM16(rec) = 4;
    MEM16(rec + 2u) = 0;
    MEM32(rec + 4u) = pts;
    MEM16(rec + 8u) = 4;
    MEM32(rec + 0x0Cu) = hmap + 8u;            /* no holes: a pointer to zeros, count 0 */
    MEM16(rec + 0x10u) = 0;
    MEM32(rec + 0x14u) = hmap;
    MEM8(rec + 0x18u) = 0;
    MEM8(rec + 0x1Au) = 0;
    MEM32(rec + 0x30u) = NAV_SURF_WALLS;
    for (k = 0; k < 6; k++)
        MEM16(rec + 0x1Cu + (uint32_t)k * 2u) = (uint16_t)bx[k];
    MEM8(rec + 0x28u) = 0;
    {
        const float cx[4] = { bx[0], bx[3], bx[3], bx[0] }, cz[4] = { bx[2], bx[2], bx[5], bx[5] };
        for (i = 0; i < 4; i++) {
            const uint32_t p = pts + (uint32_t)i * 16u;
            MEMF(p) = cx[i];
            MEMF(p + 4u) = 0.5f * ((float)bx[1] + (float)bx[4]);
            MEMF(p + 8u) = cz[i];
            MEM16(p + 0x0Cu) = 0;
            MEM16(p + 0x0Eu) = 0;
        }
    }
    MEM32(0x0084B264u) = hdr;
    fprintf(stderr, "[CMAP] surface: 1 of ours (type 4) over x %d..%d, y %d..%d, z %d..%d, for the bots' flag goals\n",
            bx[0], bx[3], bx[1], bx[4], bx[2], bx[5]);
}

