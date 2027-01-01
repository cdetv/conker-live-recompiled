/*
 * Bots in water "To swim in" find the way out (branch worktree-berri-research only; docs/research/berri/plans/swimming.md, "Bots").
 *
 * The user, 2026-12-31: "bots don't seem to know what to do if they land in swimable water [...] They kind of just jump in one place without
 * moving if they fall in. Can we teach them how to swim and exit the water in levels properly (find a lower spot they can jump out at)?"
 * The bots' graph stays out of the water (they never go in by choice), so one that fell in had no way anywhere: the game's own "stuck for
 * 0.2 s" pressed jump, which at the surface is the leap out of the water, and he came down where he was.
 *
 *   The ways    (swim_ways_make, with the graph): the water's surface as cells of the ground's grid, and from every cell the next one on the
 *               cheapest way to a bank: ground the bots know, from a little under the surface (he wades out) to SWIM_JUMP over it (he leaps).
 *               A low bank is worth a longer swim (HIGH_COST). Over a fall's edge the way only goes down.
 *   The bot     (swim_bot_think, after the game's own thinking 0x0036D6D0): where he is on it, the place to swim to, jump only at the bank.
 *   The walk    (swim_bot_aim, in the place of 0x003724F0, "which point does he walk to"): that place. Also for a moment after he left the water,
 *               until he stands on the bank: his own way may begin somewhere else.
 *
 * Who gets no nearer for STUCK_MS tries another bank. Who is still in after MOST_MS dies as before (cmap_drown, custom_maps.c), and so does one with no way
 * out after 5 s.
 * RECOMP_SWIM_BOTS=0 = as before; RECOMP_SWIM_DUMP=<file> = the ways as text. Log: [SWIMBOT].
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "nav_grid.h"
#include "swim_bots.h"

#define UNDER       30.0f                       /* a floor so far under the surface is no place to stand (drown_frame's, nav_water_end's) */
#define FLOAT_AT    42.0f                       /* a swimmer's height under the surface */
#define SWIM_JUMP   85.0f                       /* a bank so far over the surface can be leapt onto (a leap lifts him 135 from 42 under it: measured) */
#define BANK        4                           /* cells from the last water to the bank */
#define HIGH_COST   0.15f                       /* what a unit of a bank's height costs, in units of 2 a cell */
#define THIN_COST   70.0f                       /* a ledge one cell wide, or a slope he slides down again: only when nothing better is within 35 cells */
#define STUCK_MS    4000u                       /* no nearer for so long: another bank */
#define DEEP_MS     2500u                       /* stands so long deeper than UNDER, too shallow to swim: led out as well (after 5 s he would drown) */
#define MOST_MS     40000u                      /* so long in the water at most */
#define LAND_MS     2500u                       /* so long after the leap he is still led to the bank */
#define BAD_COST    120                         /* a bank where BAD_AT leaps failed: only when there is no other within that (60 cells) */
#define BAD_AT      2
#define SPEED       38.0f                       /* a bot's run (0x003724F0 gives it when he has none) */

typedef struct { int cell, next, bank, cost, own; float top; int to[8]; uint8_t dear[8]; } Swim;       /* next: the way's next cell, -1 at the bank; bank: there, else -1; own: its
                                                   own bank if it has one; to: where one swims from here (-1), dear: what that costs */
typedef struct { float p[3], in[3], over; int cost, bad; } Bank;            /* in: a little further from the water, where he is led; bad: leaps that ended in the water again */
static Swim *s_sw;
static Bank *s_bank;
static int *s_first;                            /* per cell its first Swim, -1 none (a cell's lie one after the other) */
static int s_n, s_nbank, s_w, s_h;
static float s_x0, s_z0, s_cell;
typedef struct { int cell; float top; } Wet;      /* the surface's cells while the ways are made */
static Wet *s_wet;
static int s_nwet, s_wetroom;

static struct { int on, best, bank; int leapt, stood; float top, peak, was[2]; ULONGLONG still, deep; ULONGLONG since, better, wet; float aim[3]; ULONGLONG at; } s_b[16];

static int on(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("RECOMP_SWIM_BOTS");
        v = !(e && *e == '0');
    }
    return v;
}

void swim_ways_forget(void)
{
    free(s_sw);
    free(s_bank);
    free(s_first);
    s_sw = NULL;
    s_bank = NULL;
    s_first = NULL;
    s_n = s_nbank = 0;
    free(s_wet);
    s_wet = NULL;
    s_nwet = s_wetroom = 0;
    memset(s_b, 0, sizeof s_b);
}

static float mid(float from, int k) { return from + (k + 0.5f) * s_cell; }

/* The swim cell of that cell with its surface nearest to top; -1 none within `within`. */
static int swim_in(int cell, float top, float within)
{
    int k, best = -1;
    if (cell < 0 || cell >= s_w * s_h)
        return -1;
    for (k = s_first[cell]; k >= 0 && k < s_n && s_sw[k].cell == cell; k++)
        if (fabsf(s_sw[k].top - top) < within) {
            within = fabsf(s_sw[k].top - top);
            best = k;
        }
    return best;
}

/* The surface itself, by its own triangles (what the ground under it is like doesn't matter: a steep bed is no floor in the grid). */

void swim_ways_water(const NavGrid *g, const float *a, const float *b, const float *c)
{
    const float d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
    const float x0 = fminf(fminf(a[0], b[0]), c[0]), x1 = fmaxf(fmaxf(a[0], b[0]), c[0]), z0 = fminf(fminf(a[2], b[2]), c[2]), z1 = fmaxf(fmaxf(a[2], b[2]), c[2]);
    int cx0 = (int)((x0 - g->x0) / g->cell), cx1 = (int)((x1 - g->x0) / g->cell), cz0 = (int)((z0 - g->z0) / g->cell), cz1 = (int)((z1 - g->z0) / g->cell), cx, cz;
    if (fabsf(d) < 1e-6f || !on())
        return;
    for (cz = cz0 < 0 ? 0 : cz0; cz <= cz1 && cz < g->h; cz++)
        for (cx = cx0 < 0 ? 0 : cx0; cx <= cx1 && cx < g->w; cx++) {
            const float x = g->x0 + (cx + 0.5f) * g->cell, z = g->z0 + (cz + 0.5f) * g->cell;
            const float l1 = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d, l2 = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
            const float l3 = 1.0f - l1 - l2;
            if (l1 < -1e-4f || l2 < -1e-4f || l3 < -1e-4f)
                continue;
            if (s_nwet == s_wetroom) {
                Wet *more = realloc(s_wet, (size_t)(s_wetroom + 65536) * sizeof *more);
                if (!more)
                    return;
                s_wet = more;
                s_wetroom += 65536;
            }
            s_wet[s_nwet].cell = cz * g->w + cx;
            s_wet[s_nwet++].top = l1 * a[1] + l2 * b[1] + l3 * c[1];
        }
}

static int wet_cmp(const void *a, const void *b)
{
    const Wet *p = a, *q = b;
    return p->cell != q->cell ? (p->cell < q->cell ? -1 : 1) : p->top < q->top ? 1 : p->top > q->top ? -1 : 0;
}

/* Outwards from the banks, the cheapest first: every cell's cost and next cell. Again when a bank turned out bad. */
static void ways_spread(void)
{
    int *head = malloc((size_t)(s_n + 1) * sizeof *head), *from = malloc((size_t)(s_n + 1) * 8u * sizeof *from), *link = malloc((size_t)(s_n + 1) * 8u * sizeof *link);
    int *bucket = malloc(65536u * sizeof *bucket), *node = malloc((size_t)(s_n + 1) * 9u * sizeof *node), *after = malloc((size_t)(s_n + 1) * 9u * sizeof *after);
    const int room = s_n * 9;
    int i, d, k, e = 0, used = 0;
    if (head && from && link && bucket && node && after) {
        for (i = 0; i < s_n; i++)
            head[i] = -1;
        for (i = 0; i < s_n; i++)               /* who swims to each cell */
            for (d = 0; d < 8; d++)
                if (s_sw[i].to[d] >= 0) {
                    from[e] = i * 8 + d;
                    link[e] = head[s_sw[i].to[d]];
                    head[s_sw[i].to[d]] = e++;
                }
        for (k = 0; k < 65536; k++)
            bucket[k] = -1;
        for (i = 0; i < s_n; i++) {
            const int b = s_sw[i].own;
            s_sw[i].next = s_sw[i].bank = -1;
            s_sw[i].cost = -1;
            if (b >= 0) {
                s_sw[i].bank = b;
                s_sw[i].cost = s_bank[b].cost + (s_bank[b].bad >= BAD_AT ? BAD_COST : 0);
                node[used] = i;
                after[used] = bucket[s_sw[i].cost];
                bucket[s_sw[i].cost] = used++;
            }
        }
        for (k = 0; k < 65536; k++)
            while (bucket[k] >= 0) {
                const int u = bucket[k], to = node[u];
                bucket[k] = after[u];
                if (s_sw[to].cost != k)
                    continue;                   /* a cheaper way was found since */
                for (e = head[to]; e >= 0; e = link[e]) {
                    const int at = from[e] >> 3, cost = k + s_sw[at].dear[from[e] & 7];
                    if ((s_sw[at].cost >= 0 && s_sw[at].cost <= cost) || used >= room || cost >= 65536)
                        continue;
                    s_sw[at].cost = cost;
                    s_sw[at].next = to;
                    s_sw[at].bank = -1;
                    node[used] = at;
                    after[used] = bucket[cost];
                    bucket[cost] = used++;
                }
            }
    }
    free(head); free(from); free(link); free(bucket); free(node); free(after);
}

/* From the ground's grid, once the reached ground and all the water are known. */
void swim_ways_make(const NavGrid *g)
{
    static const int DX[8] = { -1, 1, 0, 0, -1, -1, 1, 1 }, DZ[8] = { 0, 0, -1, 1, -1, 1, -1, 1 };
    const int cells = g->w * g->h;
    int c, l, k, i, d, n = s_nwet, wades = 0, out = 0, most = 0;
    uint8_t *tight = NULL;
    if (!on() || !n)
        return;
    s_w = g->w; s_h = g->h; s_x0 = g->x0; s_z0 = g->z0; s_cell = g->cell;
    s_first = malloc((size_t)cells * sizeof *s_first);
    s_sw = malloc((size_t)(n + 1) * sizeof *s_sw);
    s_bank = malloc((size_t)(n + 1) * sizeof *s_bank);
    tight = calloc((size_t)n + 1u, 1);
    if (!s_first || !s_sw || !s_bank || !tight) {
        free(tight);
        swim_ways_forget();
        return;
    }
    for (c = 0; c < cells; c++)
        s_first[c] = -1;
    /* its cells, the topmost first: nothing to stand on or to bump into where the swimmer's body is */
    qsort(s_wet, (size_t)s_nwet, sizeof *s_wet, wet_cmp);
    for (i = 0; i < s_nwet; i++) {
        const float top = s_wet[i].top, *L = &g->fl[(size_t)s_wet[i].cell * NAV_LAYERS];
        int shut = s_n > 0 && s_sw[s_n - 1].cell == s_wet[i].cell && s_sw[s_n - 1].top - top < 40.0f;
        for (k = 0; !shut && k < NAV_LAYERS && L[k] == L[k]; k++)
            shut = L[k] > top - UNDER && L[k] < top + 70.0f;
        if (shut)
            continue;
        if (s_first[s_wet[i].cell] < 0)
            s_first[s_wet[i].cell] = s_n;
        s_sw[s_n].cell = s_wet[i].cell;
        s_sw[s_n].top = top;
        s_sw[s_n].next = s_sw[s_n].bank = s_sw[s_n].own = -1;
        s_sw[s_n++].cost = -1;
    }
    free(s_wet);
    s_wet = NULL;
    s_nwet = s_wetroom = 0;
    /* the banks: the best ground near each cell that the bots know */
    for (i = 0; i < s_n; i++) {
        const int cx = s_sw[i].cell % s_w, cz = s_sw[i].cell / s_w;
        const float top = s_sw[i].top, x = mid(s_x0, cx), z = mid(s_z0, cz);
        float best = 1e9f;
        int dx, dz, lone = 0;
        for (d = 0; d < 8; d++)
            lone += cx + DX[d] < 0 || cz + DZ[d] < 0 || cx + DX[d] >= s_w || cz + DZ[d] >= s_h || swim_in((cz + DZ[d]) * s_w + cx + DX[d], top, 60.0f) < 0;
        tight[i] = (uint8_t)(lone > 0);
        if (!lone)
            continue;                           /* open water all round: no bank here */
        for (dz = -BANK; dz <= BANK; dz++)
            for (dx = -BANK; dx <= BANK; dx++) {
                const int nx = cx + dx, nz = cz + dz, m = nz * s_w + nx;
                if (nx < 0 || nz < 0 || nx >= s_w || nz >= s_h || (!dx && !dz) || dx * dx + dz * dz > BANK * BANK)
                    continue;
                for (l = 0; l < NAV_LAYERS; l++) {
                    const size_t s = (size_t)m * NAV_LAYERS + (size_t)l;
                    const float f = g->fl[s], over = f - top;
                    float cost, p[3], q[3];
                    if (!g->reach[s] || over < -UNDER - 6.0f || over > SWIM_JUMP)
                        continue;
                    cost = 2.0f * sqrtf((float)(dx * dx + dz * dz)) + HIGH_COST * fmaxf(0.0f, over + 20.0f) + (g->dist[s] < 2 ? THIN_COST : g->dist[s] < 3 ? 6.0f : 0.0f);
                    if (cost >= best)
                        continue;
                    p[0] = x; p[2] = z;
                    q[0] = mid(s_x0, nx); q[2] = mid(s_z0, nz);
                    p[1] = q[1] = fmaxf(f, top) + NAV_WALL_H;           /* over the edge, as he leaps; low banks: as he wades */
                    if (wall_between(g, p, q))
                        continue;
                    best = cost;
                    s_bank[s_nbank].p[0] = q[0];
                    s_bank[s_nbank].p[1] = f;
                    s_bank[s_nbank].p[2] = q[2];
                    s_bank[s_nbank].over = over;
                }
            }
        if (best < 1e8f) {
            wades += s_bank[s_nbank].over < -10.0f;
            {                                   /* further in: the roomiest ground he can walk to straight from the bank */
                const Bank *b = &s_bank[s_nbank];
                const int bc = nav_cell_of(g, b->p[0], b->p[2]), bl = nav_layer_at(g, bc, b->p[1], 20.0f);
                float most_ = 0.0f;
                memcpy(s_bank[s_nbank].in, b->p, sizeof b->p);
                for (dz = -5; dz <= 5 && bl >= 0; dz++)
                    for (dx = -5; dx <= 5; dx++) {
                        const int nx = bc % s_w + dx, nz = bc / s_w + dz, steps = 2 * (abs(dx) > abs(dz) ? abs(dx) : abs(dz));
                        int at = bc, al = bl, e;
                        float worth;
                        if (nx < 0 || nz < 0 || nx >= s_w || nz >= s_h || !steps)
                            continue;
                        for (e = 1; e <= steps && al >= 0; e++) {
                            const int m = (int)((bc / s_w) + 0.5f + (float)(dz * e) / (float)steps) * s_w + (int)((bc % s_w) + 0.5f + (float)(dx * e) / (float)steps);
                            if (m != at) {
                                al = nav_move(g, at, al, m);
                                at = m;
                                if (al >= 0 && !g->reach[(size_t)at * NAV_LAYERS + (size_t)al])
                                    al = -1;
                            }
                        }
                        if (al < 0 || at != nz * s_w + nx)
                            continue;
                        worth = 3.0f * fminf(4.0f, (float)g->dist[(size_t)at * NAV_LAYERS + (size_t)al]) - 0.5f * sqrtf((float)(dx * dx + dz * dz));
                        if (worth > most_) {
                            most_ = worth;
                            s_bank[s_nbank].in[0] = mid(s_x0, nx);
                            s_bank[s_nbank].in[1] = g->fl[(size_t)at * NAV_LAYERS + (size_t)al];
                            s_bank[s_nbank].in[2] = mid(s_z0, nz);
                        }
                    }
            }
            s_bank[s_nbank].cost = (int)best;
            s_bank[s_nbank].bad = 0;
            s_sw[i].own = s_nbank++;
        }
    }
    /* where one swims from each cell */
    for (k = 0; k < s_n; k++) {
        const int cx = s_sw[k].cell % s_w, cz = s_sw[k].cell / s_w;
        const float top = s_sw[k].top;
        for (d = 0; d < 8; d++) {
            const int nx = cx + DX[d], nz = cz + DZ[d], m = nz * s_w + nx;
            int e, to = -1;
            float p[3], q[3], fall;
            s_sw[k].to[d] = -1;
            if (nx < 0 || nz < 0 || nx >= s_w || nz >= s_h)
                continue;
            for (e = s_first[m]; e >= 0 && e < s_n && s_sw[e].cell == m; e++)       /* the highest surface there that isn't over his head */
                if (to < 0 && s_sw[e].top < top + 30.0f)
                    to = e;
            if (to < 0 || (d >= 4 && (swim_in(cz * s_w + nx, top, 60.0f) < 0 || swim_in(nz * s_w + cx, top, 60.0f) < 0)))      /* (not round a corner) */
                continue;
            fall = top - s_sw[to].top;
            p[0] = mid(s_x0, cx); p[2] = mid(s_z0, cz);
            q[0] = mid(s_x0, nx); q[2] = mid(s_z0, nz);
            p[1] = top - 10.0f;
            q[1] = fall > 40.0f ? p[1] : s_sw[to].top - 10.0f;
            if (wall_between(g, p, q))
                continue;
            s_sw[k].to[d] = to;
            s_sw[k].dear[d] = (uint8_t)((d < 4 ? 2 : 3) + (tight[to] ? 3 : 0) + (fall > 40.0f ? 20 : 0));
        }
    }
    free(tight);
    ways_spread();
    for (i = 0; i < s_n; i++) {
        out += s_sw[i].cost >= 0;
        most = s_sw[i].cost > most ? s_sw[i].cost : most;
    }
    fprintf(stderr, "[SWIMBOT] water to swim in: %d cells, %d lead to a bank (%d at one, %d of them to wade out), the longest way about %.0f\n", s_n, out, s_nbank, wades,
            (double)((float)most * s_cell * 0.5f));
    {                                           /* for scripts/test/berri/bot_swim.py: x z, the surface, the way's cost (-1 none), the bank x y z */
        const char *path = getenv("RECOMP_SWIM_DUMP");
        FILE *f = path && *path ? fopen(path, "w") : NULL;
        for (i = 0; f && i < s_n; i++) {
            for (k = i; s_sw[k].next >= 0; k = s_sw[k].next)
                ;
            fprintf(f, "%.0f %.0f %.1f %d", (double)mid(s_x0, s_sw[i].cell % s_w), (double)mid(s_z0, s_sw[i].cell / s_w), (double)s_sw[i].top, s_sw[i].cost);
            if (s_sw[k].bank >= 0)
                fprintf(f, " %.0f %.0f %.0f", (double)s_bank[s_sw[k].bank].p[0], (double)s_bank[s_sw[k].bank].p[1], (double)s_bank[s_sw[k].bank].p[2]);
            fputc('\n', f);
        }
        if (f)
            fclose(f);
    }
}

/* The swim cell over (or right under) a place in the water, so deep at most; -1 none. */
static int swim_at(float x, float y, float z, float deep)
{
    const int cx = (int)((x - s_x0) / s_cell), cz = (int)((z - s_z0) / s_cell);
    float bd = 1e9f;
    int dx, dz, best = -1;
    if (!s_n || cx < 0 || cz < 0 || cx >= s_w || cz >= s_h)
        return -1;
    for (dz = -2; dz <= 2; dz++)
        for (dx = -2; dx <= 2; dx++) {
            int k;
            if (cx + dx < 0 || cz + dz < 0 || cx + dx >= s_w || cz + dz >= s_h)
                continue;
            k = swim_in((cz + dz) * s_w + cx + dx, y + FLOAT_AT, 160.0f);
            if (k < 0 && deep > 160.0f && (k = swim_in((cz + dz) * s_w + cx + dx, y + FLOAT_AT, deep)) >= 0 && s_sw[k].top < y)
                k = -1;
            if (k >= 0 && s_sw[k].cost >= 0 && (float)(dx * dx + dz * dz) < bd) {
                bd = (float)(dx * dx + dz * dz);
                best = k;
            }
        }
    return best;
}

/* A straight swim from a place to that cell: over cells of the water with a way, all of the same height. */
static int straight(float x, float z, int to)
{
    const float tx = mid(s_x0, s_sw[to].cell % s_w), tz = mid(s_z0, s_sw[to].cell / s_w), len = sqrtf((tx - x) * (tx - x) + (tz - z) * (tz - z));
    const int steps = (int)(len / (s_cell * 0.5f)) + 1;
    int i;
    for (i = 1; i < steps; i++) {
        const float t = (float)i / (float)steps;
        const int cx = (int)((x + (tx - x) * t - s_x0) / s_cell), cz = (int)((z + (tz - z) * t - s_z0) / s_cell);
        if (cx < 0 || cz < 0 || cx >= s_w || cz >= s_h || swim_in(cz * s_w + cx, s_sw[to].top, 60.0f) < 0)
            return 0;
    }
    return 1;
}

/* since when he has stood still */
static void moved(uint32_t slot, float x, float z, ULONGLONG now)
{
    const float dx = x - s_b[slot].was[0], dz = z - s_b[slot].was[1];
    if (dx * dx + dz * dz > 15.0f * 15.0f) {
        s_b[slot].was[0] = x;
        s_b[slot].was[1] = z;
        s_b[slot].still = now;
    }
}

/* Nobody gets out there: that bank and those right beside it count as bad. */
static void bank_bad(const Bank *at)
{
    const float x = at->p[0], z = at->p[2];
    int i;
    for (i = 0; i < s_nbank; i++)
        if ((s_bank[i].p[0] - x) * (s_bank[i].p[0] - x) + (s_bank[i].p[2] - z) * (s_bank[i].p[2] - z) < 100.0f * 100.0f)
            s_bank[i].bad = BAD_AT;
    fprintf(stderr, "[SWIMBOT] the bank at %.0f %.0f %.0f is no good: another one\n", (double)x, (double)at->p[1], (double)z);
    ways_spread();
}

/* After the game's own thinking of bot `slot`: c his character, ai his record. wet = he swims in water "To swim in". */
void swim_bot_think(uint32_t slot, uint32_t c, uint32_t ai, int wet)
{
    const ULONGLONG now = GetTickCount64();
    const uint32_t ctl = MEM32(c + 0x568u), pad = MEM32(ai + 0x88u);
    const float x = MEMF(c + 0x78u), y = MEMF(c + 0x7Cu), z = MEMF(c + 0x80u);
    int k, j, i, jump = 0;
    if (slot >= 16u || !on() || !s_n)
        return;
    if (!MEM16(c + 0x3AEu) || MEM8(c + 0x135u)) {       /* dead, or in a vehicle */
        s_b[slot].on = 0;
        return;
    }
    if (!wet && !s_b[slot].on) {
        k = swim_at(x, y, z, 160.0f);
        if (k < 0 || y > s_sw[k].top - UNDER)
            s_b[slot].deep = 0;
        else if (!s_b[slot].deep)
            s_b[slot].deep = now;
        else if (now - s_b[slot].deep > DEEP_MS)
            wet = 1;
    }
    if (!wet) {
        const int bk = s_b[slot].on && s_b[slot].bank < s_nbank ? s_b[slot].bank : -1;
        const float *b = bk >= 0 ? s_bank[bk].p : NULL;
        if (!s_b[slot].on)
            return;
        if (now - s_b[slot].wet > 3000u) {              /* died and came back */
            s_b[slot].on = 0;
            return;
        }
        s_b[slot].peak = fmaxf(s_b[slot].peak, y - s_b[slot].top);
        moved(slot, x, z, now);
        k = b && now - s_b[slot].wet < LAND_MS ? -1 : swim_at(x, y, z, 160.0f);
        if (b && MEMF(c + 0xDCu) < 12.0f && y > b[1] - 20.0f)
            s_b[slot].stood = 1;                        /* on the bank: now further in */
        if (b && s_b[slot].stood)
            b = s_bank[bk].in;
        if (k >= 0 && y < s_sw[k].top - UNDER)
            wet = 1;                                    /* not swimming, but not out either: on a ledge under the water, or down again after a leap */
        else if (k >= 0 && b && now - s_b[slot].since < MOST_MS && now - s_b[slot].wet > LAND_MS && now - s_b[slot].still > 700u && y < s_bank[bk].in[1] - 25.0f) {
            bank_bad(&s_bank[bk]);                      /* he stands on a rock below the bank, and gets no further: back in, to another one */
            s_b[slot].best = 1 << 30;
            wet = 1;
        }
        else if (!b || now - s_b[slot].wet > LAND_MS || (s_b[slot].stood && (b[0] - x) * (b[0] - x) + (b[2] - z) * (b[2] - z) < 45.0f * 45.0f)) {
            if (!b && now - s_b[slot].wet < 600u)
                return;
            fprintf(stderr, "[SWIMBOT] bot %u is out of the water after %.1f s at %.0f %.0f %.0f, %.0f over the surface, the leap's top %.0f, the bank %.0f\n", slot,
                    (double)(now - s_b[slot].since) / 1000.0, (double)x, (double)y, (double)z, (double)(y - s_b[slot].top), (double)s_b[slot].peak, b ? (double)(b[1] - s_b[slot].top) : 0.0);
            s_b[slot].on = 0;
            MEMF(ai + 0x14Cu) = -1000000.0f;            /* his own way: worked out anew from here (0x003724F0's own word for it) */
            return;
        } else {                                        /* led on to the bank until he stands on it */
            const float dx = b[0] - x, dz = b[2] - z, far_ = sqrtf(dx * dx + dz * dz);
            s_b[slot].aim[0] = b[0] + (far_ > 1.0f ? dx / far_ * 60.0f : 0.0f);
            s_b[slot].aim[1] = b[1];
            s_b[slot].aim[2] = b[2] + (far_ > 1.0f ? dz / far_ * 60.0f : 0.0f);
            s_b[slot].at = now;
            MEM32(pad + 0x70u) = MEMF(c + 0xD0u) > 0.0f;        /* jump held: the whole height */
            MEM32(pad + 0xC4u) = 0;
        }
    }
    if (wet) {
        k = swim_at(x, y, z, 2500.0f);
        if (!s_b[slot].on) {
            s_b[slot].on = 1;
            s_b[slot].since = s_b[slot].better = now;
            s_b[slot].best = 1 << 30;
            s_b[slot].peak = -1e9f;
            s_b[slot].leapt = -1;
            s_b[slot].still = now;
            fprintf(stderr, "[SWIMBOT] bot %u is in the water at %.0f %.0f %.0f: %s\n", slot, (double)x, (double)y, (double)z, k < 0 ? "no way out from here" : "swims for a bank");
        }
        if (s_b[slot].leapt >= 0 && s_b[slot].leapt < s_nbank && now - s_b[slot].wet > 300u) {      /* he leapt, and here he is again */
            Bank *b = &s_bank[s_b[slot].leapt];
            if (++b->bad == BAD_AT)
                bank_bad(b);
            s_b[slot].best = 1 << 30;
            k = swim_at(x, y, z, 2500.0f);
        }
        if (now - s_b[slot].wet > 300u)
            s_b[slot].still = now;
        moved(slot, x, z, now);
        s_b[slot].leapt = -1;
        s_b[slot].stood = 0;
        s_b[slot].wet = now;
        s_b[slot].bank = -1;
        if (k < 0) {
            s_b[slot].at = 0;
            return;
        }
        if (now - s_b[slot].better > STUCK_MS) {
            for (j = k; s_sw[j].next >= 0; j = s_sw[j].next)
                ;
            if (s_sw[j].bank >= 0 && s_bank[s_sw[j].bank].bad < BAD_AT)
                bank_bad(&s_bank[s_sw[j].bank]);
            s_b[slot].best = 1 << 30;
        }
        if (y < MEMF(c + 0x294u) + 17.0f && y < s_sw[k].top - 80.0f) {      /* on the bed: he rises less than the 15 in a frame that count as standing */
            MEMF(c + 0x7Cu) = MEMF(c + 0x294u) + 20.0f;
            MEMF(c + 0xD0u) = 0.0f;
        }
        if (y < s_sw[k].top - (MEM8(c + 0x1B5u) ? 100.0f : 65.0f) && MEMF(c + 0xD0u) <= 0.0f) {
            MEMF(c + 0xD0u) = MEMF(c + 0xD4u) = 0.0f;   /* the water takes nobody who falls faster than 5 (0x002E2F30), and deep down a fall goes on: he stayed at the bed */
            MEMF(c + 0x7Cu) += 8.0f * MEMF(0x007FDB8Cu);        /* (as fast as a swimmer rises) */
        }
        s_b[slot].top = s_sw[k].top;
        if (y < s_sw[k].top - 110.0f && getenv("RECOMP_SWIM_DUMP")) {
            static ULONGLONG said;
            if (now - said > 500u)
                fprintf(stderr, "[SWIMBOT] bot %u deep at %.0f %.0f %.0f: %.0f under the surface, bed %.0f, +2C %02X +2D %02X, up %.1f / %.1f, line %.0f, clip %X\n", slot, (double)x, (double)y, (double)z, (double)(s_sw[k].top - y),
                        (double)MEMF(c + 0x294u), MEM8(ctl + 0x2Cu), MEM8(ctl + 0x2Du), (double)MEMF(c + 0xD0u), (double)MEMF(ctl + 0x28u), (double)MEMF(c + 0x228u), MEM32(c + 0xA4u)), said = now;
        }
        if (s_sw[k].cost < s_b[slot].best) {
            s_b[slot].best = s_sw[k].cost;
            s_b[slot].better = now;
        }
        for (j = k, i = 0; s_sw[j].next >= 0; i++) {    /* as far along the way as he sees it straight ahead */
            const int n = s_sw[j].next;
            if (i >= 3 && (i > 12 || !straight(x, z, n)))
                break;
            j = n;
        }
        if (s_sw[j].next < 0 && s_sw[j].bank >= 0) {
            const Bank *b = &s_bank[s_sw[j].bank];
            const float dx = b->p[0] - x, dz = b->p[2] - z, far_ = sqrtf(dx * dx + dz * dz);
            s_b[slot].bank = s_sw[j].bank;
            memcpy(s_b[slot].aim, b->p, sizeof b->p);
            if (far_ > 1.0f) {                          /* a little beyond its edge */
                s_b[slot].aim[0] += dx / far_ * 60.0f;
                s_b[slot].aim[2] += dz / far_ * 60.0f;
            }
            /* he leaps right before the bank, or where the slope stops him; one to wade out only if he is stopped */
            jump = far_ < 260.0f && y > s_sw[j].top - 85.0f && ((far_ < 60.0f && b->over > -10.0f) || now - s_b[slot].still > 350u) && now - s_b[slot].since > 400u;
            if (jump)
                s_b[slot].leapt = s_sw[j].bank;
        } else {
            s_b[slot].aim[0] = mid(s_x0, s_sw[j].cell % s_w);
            s_b[slot].aim[1] = s_sw[j].top - FLOAT_AT;
            s_b[slot].aim[2] = mid(s_z0, s_sw[j].cell / s_w);
        }
        s_b[slot].at = now;
        MEM32(pad + 0xC4u) = MEM32(pad + 0x70u) = (uint32_t)jump;
    }
    MEMF(ctl + 0x4CCu) = SPEED;                         /* he walks (0x003719F0), without a pause */
    MEMF(ai + 0xC8u) = 0.0f;
    MEMF(ai + 0x178u) = 0.0f;                           /* not "stuck": no jumps of the game's own */
}

/* 1 = that bot is led: the point he goes to. */
int swim_bot_aim(uint32_t slot, float p[3])
{
    if (slot >= 16u || !s_b[slot].on || !s_b[slot].at || GetTickCount64() - s_b[slot].at > 250u)
        return 0;
    memcpy(p, s_b[slot].aim, sizeof s_b[slot].aim);
    return 1;
}

int swim_bot_top(uint32_t slot, float *top)
{
    if (slot >= 16u || !s_b[slot].on || !s_b[slot].at || GetTickCount64() - s_b[slot].wet > 250u)
        return 0;
    *top = s_b[slot].top;
    return 1;
}

/* Is he on his way out (drown_frame leaves him alive)? */
int swim_bot_lives(uint32_t slot)
{
    const ULONGLONG now = GetTickCount64();
    if (slot >= 16u || !s_b[slot].on || !s_b[slot].at || now - s_b[slot].at > 1000u)
        return 0;
    if (now - s_b[slot].since <= MOST_MS)
        return 1;
    fprintf(stderr, "[SWIMBOT] bot %u found no way out in %u s\n", slot, MOST_MS / 1000u);
    s_b[slot].on = 0;
    return 0;
}
