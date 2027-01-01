/* The ground players and bots can walk on (nav_grid.h). */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "nav_grid.h"

static void tri_normal(const float *q, float *n)
{
    float a[3] = { q[3] - q[0], q[4] - q[1], q[5] - q[2] }, b[3] = { q[6] - q[0], q[7] - q[1], q[8] - q[2] };
    n[0] = a[1] * b[2] - a[2] * b[1];
    n[1] = a[2] * b[0] - a[0] * b[2];
    n[2] = a[0] * b[1] - a[1] * b[0];
}

int tri_walkable(const float *q)
{
    float n[3], l;
    tri_normal(q, n);
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    return l > 1e-3f && fabsf(n[1]) / l >= 0.7f;    /* within ~45 degrees of flat */
}

static void cb_bounds(void *ctx, const float *q)
{
    NavBounds *b = ctx;
    int k, c;
    for (k = 0; k < 3; k++)
        for (c = 0; c < 3; c++) {
            if (q[k * 3 + c] < b->lo[c]) b->lo[c] = q[k * 3 + c];
            if (q[k * 3 + c] > b->hi[c]) b->hi[c] = q[k * 3 + c];
        }
    b->n++;
    if (tri_walkable(q))
        b->nwalk++;
}

int nav_all_floors;
static void layer_add(NavGrid *g, int cx, int cz, float y)
{
    float *L = &g->fl[((size_t)cz * g->w + cx) * NAV_LAYERS];
    int k, j;
    for (k = 0; k < g->most && L[k] == L[k]; k++)
        if (fabsf(L[k] - y) < 12.0f) {
            if (y > L[k])
                L[k] = y;
            return;
        }
    if (k == g->most) {                 /* full: one floor more over this cell is dropped */
        int low = -1;
        for (j = 0; nav_all_floors && j + 1 < k && low < 0; j++)        /* better one nobody can stand on: the next is too low over it */
            if (L[j + 1] - L[j] >= 30.0f && L[j + 1] - L[j] <= 110.0f)
                low = j;
        if (low < 0) {
            g->dropped++;
            return;
        }
        for (j = low; j + 1 < k; j++)
            L[j] = L[j + 1];
        k--;
    }
    L[k] = y;
    for (j = k; j > 0 && L[j] < L[j - 1]; j--) {
        float t = L[j];
        L[j] = L[j - 1];
        L[j - 1] = t;
    }
}

/* Walkable triangles: a floor height at every cell centre inside them. Steep ones: counted
 * (pass 0) or put in their buckets (pass 1). */
typedef struct { NavGrid *g; int pass; uint32_t *bcount; } NavRast;

static void cb_raster(void *ctx, const float *q)
{
    NavRast *r = ctx;
    NavGrid *g = r->g;
    float mnx = q[0], mxx = q[0], mnz = q[2], mxz = q[2];
    int k, x0, x1, z0, z1, x, z;
    for (k = 1; k < 3; k++) {
        if (q[k * 3] < mnx) mnx = q[k * 3];
        if (q[k * 3] > mxx) mxx = q[k * 3];
        if (q[k * 3 + 2] < mnz) mnz = q[k * 3 + 2];
        if (q[k * 3 + 2] > mxz) mxz = q[k * 3 + 2];
    }
    if (!tri_walkable(q)) {
        int bx0 = (int)((mnx - g->x0) / (g->cell * 8.0f)), bx1 = (int)((mxx - g->x0) / (g->cell * 8.0f));
        int bz0 = (int)((mnz - g->z0) / (g->cell * 8.0f)), bz1 = (int)((mxz - g->z0) / (g->cell * 8.0f));
        if (r->pass == 0)
            g->nwt++;
        else if (g->nwt < 0xFFFFFFF0u) {
            memcpy(g->wt[g->nwt], q, sizeof(float) * 9);
            for (z = bz0; z <= bz1; z++)
                for (x = bx0; x <= bx1; x++)
                    if (x >= 0 && z >= 0 && x < g->bw && z < g->bh) {
                        uint32_t b = (uint32_t)(z * g->bw + x);
                        g->bidx[g->bstart[b] + r->bcount[b]++] = g->nwt;
                    }
            g->nwt++;
        }
        if (r->pass == 0)
            for (z = bz0; z <= bz1; z++)
                for (x = bx0; x <= bx1; x++)
                    if (x >= 0 && z >= 0 && x < g->bw && z < g->bh)
                        r->bcount[z * g->bw + x]++;
        return;
    }
    if (r->pass != 0)
        return;
    x0 = (int)ceilf((mnx - g->x0) / g->cell - 0.5f);
    x1 = (int)floorf((mxx - g->x0) / g->cell - 0.5f);
    z0 = (int)ceilf((mnz - g->z0) / g->cell - 0.5f);
    z1 = (int)floorf((mxz - g->z0) / g->cell - 0.5f);
    for (z = z0 < 0 ? 0 : z0; z <= z1 && z < g->h; z++)
        for (x = x0 < 0 ? 0 : x0; x <= x1 && x < g->w; x++) {
            float px = g->x0 + (x + 0.5f) * g->cell, pz = g->z0 + (z + 0.5f) * g->cell;
            float d = (q[5] - q[8]) * (q[0] - q[6]) + (q[6] - q[3]) * (q[2] - q[8]);
            float a, b, c;
            if (fabsf(d) < 1e-6f)
                continue;
            a = ((q[5] - q[8]) * (px - q[6]) + (q[6] - q[3]) * (pz - q[8])) / d;
            b = ((q[8] - q[2]) * (px - q[6]) + (q[0] - q[6]) * (pz - q[8])) / d;
            c = 1.0f - a - b;
            if (a < -1e-4f || b < -1e-4f || c < -1e-4f)
                continue;
            layer_add(g, x, z, a * q[1] + b * q[4] + c * q[7]);
        }
}

/* Segment p -> q against one triangle (Moller-Trumbore). */
static int seg_hits(const float *p, const float *q, const float *t)
{
    float d[3] = { q[0] - p[0], q[1] - p[1], q[2] - p[2] };
    float e1[3] = { t[3] - t[0], t[4] - t[1], t[5] - t[2] }, e2[3] = { t[6] - t[0], t[7] - t[1], t[8] - t[2] };
    float h[3] = { d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0] };
    float a = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2], f, s[3], u, v, w, qq[3];
    if (fabsf(a) < 1e-6f)
        return 0;
    f = 1.0f / a;
    s[0] = p[0] - t[0]; s[1] = p[1] - t[1]; s[2] = p[2] - t[2];
    u = f * (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]);
    if (u < 0.0f || u > 1.0f)
        return 0;
    qq[0] = s[1] * e1[2] - s[2] * e1[1];
    qq[1] = s[2] * e1[0] - s[0] * e1[2];
    qq[2] = s[0] * e1[1] - s[1] * e1[0];
    v = f * (d[0] * qq[0] + d[1] * qq[1] + d[2] * qq[2]);
    if (v < 0.0f || u + v > 1.0f)
        return 0;
    w = f * (e2[0] * qq[0] + e2[1] * qq[1] + e2[2] * qq[2]);
    return w >= 0.0f && w <= 1.0f;
}

int wall_between(const NavGrid *g, const float *p, const float *q)
{
    int bx[2] = { (int)((p[0] - g->x0) / (g->cell * 8.0f)), (int)((q[0] - g->x0) / (g->cell * 8.0f)) };
    int bz[2] = { (int)((p[2] - g->z0) / (g->cell * 8.0f)), (int)((q[2] - g->z0) / (g->cell * 8.0f)) };
    int k;
    for (k = 0; k < 2; k++) {
        uint32_t b, i;
        if (bx[k] < 0 || bz[k] < 0 || bx[k] >= g->bw || bz[k] >= g->bh || (k == 1 && bx[1] == bx[0] && bz[1] == bz[0]))
            continue;
        b = (uint32_t)(bz[k] * g->bw + bx[k]);
        for (i = g->bstart[b]; i < g->bstart[b + 1]; i++)
            if (seg_hits(p, q, g->wt[g->bidx[i]]))
                return 1;
    }
    return 0;
}

/* A floor is a place to stand when nothing else is 30-110 units above it in that cell. */
int floor_ok(const NavGrid *g, int c, int l)
{
    const float *L = &g->fl[(size_t)c * NAV_LAYERS];
    if (g->deadly && g->deadly[(size_t)c * NAV_LAYERS + l])
        return 0;                       /* a bot standing there would drown */
    return l + 1 >= NAV_LAYERS || L[l + 1] != L[l + 1] || L[l + 1] - L[l] > 110.0f || L[l + 1] - L[l] < 30.0f;
}

/* From (cell c, layer l) to the neighbouring cell n: its layer, or -1. */
int nav_move(const NavGrid *g, int c, int l, int n)
{
    const float *A = &g->fl[(size_t)c * NAV_LAYERS], *B = &g->fl[(size_t)n * NAV_LAYERS];
    float y = A[l], p[3], q[3];
    int k, best = -1;
    float bd = 1e9f;
    for (k = 0; k < NAV_LAYERS && B[k] == B[k]; k++)
        if (fabsf(B[k] - y) <= NAV_STEP && fabsf(B[k] - y) < bd && floor_ok(g, n, k)) {
            bd = fabsf(B[k] - y);
            best = k;
        }
    if (g->upper)
        while (best >= 0 && best + 1 < NAV_LAYERS && B[best + 1] == B[best + 1] && B[best + 1] - B[best] < 30.0f && B[best + 1] - y <= NAV_STEP
               && floor_ok(g, n, best + 1))
            best++;
    if (best < 0)
        return -1;
    p[0] = g->x0 + ((c % g->w) + 0.5f) * g->cell; p[1] = y + NAV_WALL_H; p[2] = g->z0 + ((c / g->w) + 0.5f) * g->cell;
    q[0] = g->x0 + ((n % g->w) + 0.5f) * g->cell; q[1] = B[best] + NAV_WALL_H; q[2] = g->z0 + ((n / g->w) + 0.5f) * g->cell;
    return wall_between(g, p, q) ? -1 : best;
}

/* For RECOMP_CMAP_NAVDUMP: nav_move with the reason it says no. 0..7 = the layer reached; 0x10 = no floor within
 * NAV_STEP; 0x20 = a floor within the step but a ceiling over it (floor_ok); 0x30 = under drowning water; 0x40 | layer =
 * a wall in the way; 0xFE = off the grid. */
int nav_move_why(const NavGrid *g, int c, int l, int n)
{
    const float *A = &g->fl[(size_t)c * NAV_LAYERS], *B = &g->fl[(size_t)n * NAV_LAYERS];
    float y = A[l], p[3], q[3], bd = 1e9f;
    int k, best = -1, why = 0x10;
    for (k = 0; k < NAV_LAYERS && B[k] == B[k]; k++)
        if (fabsf(B[k] - y) <= NAV_STEP && fabsf(B[k] - y) < bd) {
            if (!floor_ok(g, n, k)) {
                if (why == 0x10)
                    why = g->deadly && g->deadly[(size_t)n * NAV_LAYERS + k] ? 0x30 : 0x20;
                continue;
            }
            bd = fabsf(B[k] - y);
            best = k;
        }
    if (g->upper)
        while (best >= 0 && best + 1 < NAV_LAYERS && B[best + 1] == B[best + 1] && B[best + 1] - B[best] < 30.0f && B[best + 1] - y <= NAV_STEP
               && floor_ok(g, n, best + 1))
            best++;
    if (best < 0)
        return why;
    p[0] = g->x0 + ((c % g->w) + 0.5f) * g->cell; p[1] = y + NAV_WALL_H; p[2] = g->z0 + ((c / g->w) + 0.5f) * g->cell;
    q[0] = g->x0 + ((n % g->w) + 0.5f) * g->cell; q[1] = B[best] + NAV_WALL_H; q[2] = g->z0 + ((n / g->w) + 0.5f) * g->cell;
    return wall_between(g, p, q) ? 0x40 | best : best;
}

int nav_cell_of(const NavGrid *g, float x, float z)
{
    int cx = (int)((x - g->x0) / g->cell), cz = (int)((z - g->z0) / g->cell);
    return cx < 0 || cz < 0 || cx >= g->w || cz >= g->h ? -1 : cz * g->w + cx;
}

int nav_layer_at(const NavGrid *g, int cell, float y, float within)
{
    int j, best = -1;
    for (j = 0; j < NAV_LAYERS; j++) {
        const float f = g->fl[(size_t)cell * NAV_LAYERS + j];
        if (f == f && fabsf(f - y) < within) {
            within = fabsf(f - y);
            best = j;
        }
    }
    return best;
}

void nav_grid_bounds(NavBounds *b, NavSource src, void *user)
{
    int c;
    memset(b, 0, sizeof *b);
    for (c = 0; c < 3; c++) {
        b->lo[c] = 1e9f;
        b->hi[c] = -1e9f;
    }
    src(cb_bounds, b, user);
}

#define NAV_CELLS_MOST 2.5e6
static int too_wide(const NavBounds *b, float cell)
{
    return (double)((b->hi[0] - b->lo[0]) / cell + 2) * ((b->hi[2] - b->lo[2]) / cell + 2) > NAV_CELLS_MOST;
}

void nav_bounds_cut(NavBounds *b, float cell, const float (*at)[3], int n)
{
    float lo[3] = { 1e9f, 0, 1e9f }, hi[3] = { -1e9f, 0, -1e9f };
    int i, c;
    if (!n || !too_wide(b, cell))
        return;
    for (i = 0; i < n; i++)
        for (c = 0; c < 3; c += 2) {
            if (at[i][c] < lo[c]) lo[c] = at[i][c];
            if (at[i][c] > hi[c]) hi[c] = at[i][c];
        }
    for (c = 0; c < 3; c += 2) {
        if (b->lo[c] < lo[c] - NAV_ROUND) b->lo[c] = lo[c] - NAV_ROUND;
        if (b->hi[c] > hi[c] + NAV_ROUND) b->hi[c] = hi[c] + NAV_ROUND;
    }
}

/* How many floors a cell keeps: 4, but 8 when that leaves out more than one floor in 400 cells. In a house of rooms, ceilings
 * and galleries (HauntedHouse: one in 5) the floor of a doorway could be the one left out, and with it the rooms behind.
 * The Windmills (one in 520 and less) stay at 4: the bots' ways there were made and tried so. */
int nav_grid_make(NavGrid *g, const NavBounds *b, float cell, NavSource src, void *user)
{
    NavRast r;
    uint32_t *bcount, nb, i, cells;
    memset(g, 0, sizeof *g);
    g->cell = cell;
    while (too_wide(b, g->cell))
        g->cell *= 1.25f;
    g->x0 = b->lo[0] - g->cell;
    g->z0 = b->lo[2] - g->cell;
    g->w = (int)((b->hi[0] - g->x0) / g->cell) + 2;
    g->h = (int)((b->hi[2] - g->z0) / g->cell) + 2;
    cells = (uint32_t)(g->w * g->h);
    g->bw = g->w / 8 + 1;
    g->bh = g->h / 8 + 1;
    nb = (uint32_t)(g->bw * g->bh);
    g->fl = malloc((size_t)cells * NAV_LAYERS * sizeof(float));
    g->reach = calloc((size_t)cells * NAV_LAYERS, 1);
    g->dist = calloc((size_t)cells * NAV_LAYERS, sizeof(uint16_t));
    g->bstart = calloc(nb + 1u, sizeof(uint32_t));
    bcount = calloc(nb, sizeof(uint32_t));
    if (!g->fl || !g->reach || !g->dist || !g->bstart || !bcount) {
        free(bcount);
        return 0;
    }
    r.g = g;
    r.pass = 0;
    r.bcount = bcount;
    for (g->most = nav_all_floors ? NAV_LAYERS : NAV_LAYERS_OPEN;; g->most = NAV_LAYERS) {
        uint32_t floors = 0;
        for (i = 0; i < cells * NAV_LAYERS; i++)
            g->fl[i] = NAN;
        memset(bcount, 0, nb * sizeof(uint32_t));
        g->nwt = g->dropped = 0;
        src(cb_raster, &r, user);       /* floors; count the walls per bucket */
        for (i = 0; i < cells; i++)
            floors += g->fl[(size_t)i * NAV_LAYERS] == g->fl[(size_t)i * NAV_LAYERS];
        if (g->most == NAV_LAYERS || g->dropped <= floors / 400u)
            break;
    }
    for (i = 0; i < nb; i++)
        g->bstart[i + 1] = g->bstart[i] + bcount[i];
    g->bidx = malloc((size_t)(g->bstart[nb] + 1u) * sizeof(uint32_t));
    g->wt = malloc((size_t)(g->nwt + 1u) * sizeof(float[9]));
    if (!g->bidx || !g->wt) {
        free(bcount);
        return 0;
    }
    memset(bcount, 0, nb * sizeof(uint32_t));
    g->nwt = 0;
    r.pass = 1;
    src(cb_raster, &r, user);           /* walls into their buckets */
    free(bcount);
    return 1;
}

void nav_grid_free(NavGrid *g)
{
    free(g->fl); free(g->reach); free(g->deadly); free(g->dist); free(g->bstart); free(g->bidx); free(g->wt);
    memset(g, 0, sizeof *g);
}

uint32_t nav_grid_flood(NavGrid *g, uint32_t *queue, uint32_t qt)
{
    const int cells = g->w * g->h;
    uint32_t qh = 0;
    while (qh < qt) {
        uint32_t s = queue[qh++];
        int c = (int)(s / NAV_LAYERS), l = (int)(s % NAV_LAYERS), d;
        const int nb4[4] = { -1, 1, -g->w, g->w };
        for (d = 0; d < 4; d++) {
            int n = c + nb4[d], nl;
            if (n < 0 || n >= cells || (d < 2 && n / g->w != c / g->w))
                continue;
            nl = nav_move(g, c, l, n);
            if (nl >= 0 && !g->reach[(size_t)n * NAV_LAYERS + nl]) {
                g->reach[(size_t)n * NAV_LAYERS + nl] = 1;
                queue[qt++] = (uint32_t)n * NAV_LAYERS + (uint32_t)nl;
            }
        }
    }
    return qt;
}

/* Per (cell, layer) the nearest water surface above the floor, as the game measures a player in it (drown_frame). */
float *nav_water_begin(NavGrid *g)
{
    const size_t n = (size_t)g->w * g->h * NAV_LAYERS;
    float *above = malloc(n * sizeof(float));
    size_t i;
    g->deadly = calloc(n, 1);
    if (!above || !g->deadly) {
        free(above);
        return NULL;
    }
    for (i = 0; i < n; i++)
        above[i] = 1e9f;
    return above;
}

void nav_water_box(const NavGrid *g, float *above, const float *d)
{
    const int c0 = nav_cell_of(g, d[0], d[1]), c1 = nav_cell_of(g, d[2], d[3]);
    int cx, cz, i;
    if (c0 < 0 || c1 < 0)
        return;
    for (cz = c0 / g->w; cz <= c1 / g->w; cz++)
        for (cx = c0 % g->w; cx <= c1 % g->w; cx++)
            for (i = 0; i < NAV_LAYERS; i++) {
                const size_t s = ((size_t)cz * g->w + cx) * NAV_LAYERS + i;
                if (g->fl[s] == g->fl[s] && d[4] > g->fl[s] && g->fl[s] >= d[5] && d[4] < above[s])
                    above[s] = d[4];
            }
}

void nav_water_tri(const NavGrid *g, float *above, const float *a, const float *b, const float *c)
{
    const float d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
    int cx0 = (int)((fminf(fminf(a[0], b[0]), c[0]) - g->x0) / g->cell), cx1 = (int)((fmaxf(fmaxf(a[0], b[0]), c[0]) - g->x0) / g->cell);
    int cz0 = (int)((fminf(fminf(a[2], b[2]), c[2]) - g->z0) / g->cell), cz1 = (int)((fmaxf(fmaxf(a[2], b[2]), c[2]) - g->z0) / g->cell), cx, cz, i;
    if (fabsf(d) < 1e-6f)
        return;
    for (cz = cz0 < 0 ? 0 : cz0; cz <= cz1 && cz < g->h; cz++)
        for (cx = cx0 < 0 ? 0 : cx0; cx <= cx1 && cx < g->w; cx++) {
            const float x = g->x0 + (cx + 0.5f) * g->cell, z = g->z0 + (cz + 0.5f) * g->cell;
            const float l1 = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d;
            const float l2 = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
            const float l3 = 1.0f - l1 - l2, h = l1 * a[1] + l2 * b[1] + l3 * c[1];
            if (l1 < -1e-4f || l2 < -1e-4f || l3 < -1e-4f)
                continue;
            for (i = 0; i < NAV_LAYERS; i++) {
                const size_t s = ((size_t)cz * g->w + cx) * NAV_LAYERS + i;
                if (g->fl[s] == g->fl[s] && h > g->fl[s] && h < above[s])
                    above[s] = h;
            }
        }
}

uint32_t nav_deadly_tri(NavGrid *g, const float *a, const float *b, const float *c)
{
    const float d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
    const int cx0 = (int)((fminf(fminf(a[0], b[0]), c[0]) - g->x0) / g->cell), cx1 = (int)((fmaxf(fmaxf(a[0], b[0]), c[0]) - g->x0) / g->cell);
    const int cz0 = (int)((fminf(fminf(a[2], b[2]), c[2]) - g->z0) / g->cell), cz1 = (int)((fmaxf(fmaxf(a[2], b[2]), c[2]) - g->z0) / g->cell);
    uint32_t n = 0;
    int cx, cz, i;
    if (fabsf(d) < 1e-6f || (!g->deadly && !(g->deadly = calloc((size_t)g->w * g->h * NAV_LAYERS, 1))))
        return 0;
    for (cz = cz0 < 0 ? 0 : cz0; cz <= cz1 && cz < g->h; cz++)
        for (cx = cx0 < 0 ? 0 : cx0; cx <= cx1 && cx < g->w; cx++) {
            const float x = g->x0 + (cx + 0.5f) * g->cell, z = g->z0 + (cz + 0.5f) * g->cell;
            const float l1 = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d;
            const float l2 = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
            const float l3 = 1.0f - l1 - l2, h = l1 * a[1] + l2 * b[1] + l3 * c[1];
            if (l1 < -1e-4f || l2 < -1e-4f || l3 < -1e-4f)
                continue;
            for (i = 0; i < NAV_LAYERS; i++) {
                const size_t s = ((size_t)cz * g->w + cx) * NAV_LAYERS + i;
                if (g->fl[s] == g->fl[s] && fabsf(h - g->fl[s]) < 12.0f && !g->deadly[s]) {     /* (12: as far as layer_add takes two floors for one; */
                    g->deadly[s] = h > g->fl[s] - 1.0f;                                         /* the higher one is what is stood on) */
                    n += g->deadly[s];
                }
            }
        }
    return n;
}

uint32_t nav_water_end(NavGrid *g, float *above)
{
    const size_t n = (size_t)g->w * g->h * NAV_LAYERS;
    uint32_t r = 0;
    size_t i;
    for (i = 0; i < n; i++)
        if (above[i] < 1e8f && above[i] - g->fl[i] > 30.0f) {
            g->deadly[i] = 1;
            r++;
        }
    free(above);
    return r;
}
