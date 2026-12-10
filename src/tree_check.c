/**
 * Collision tree check (the online crash at 120 fps, to-do 66; branch mp2-systemlink, progress
 * item 42; the trees' layout: conker-notes 2026-12-03 "the collision sphere trees"). Off unless
 * RECOMP_TREE_CHECK=1.
 *
 * The characters' sphere tree [0x00870ED4] is walked whole before and after each outermost call of
 * the tree's own functions (wrappers in recomp_manual.c: insert 0x003560A0, move 0x00356170, remove
 * 0x00356290, pending flush 0x00355B40) and at a few fixed points of the frame (tree_check_point).
 *
 * Structure (every check): each group the walk reaches lies in the pool, is reached once, and its
 * +0x100 names the entry that holds it; an entry holds 1-8 children one level below it; each leaf
 * has a cell in the cell array that holds the leaf back and no other leaf shares; pending entries
 * the same; the free group / free cell lists hold no group or cell in use and none twice.
 * Links (before a call and at the points, not after one: insert's caller stores the cell and
 * char_free clears it only after the call returns): a leaf's character holds the leaf's cell at
 * +0x5DC, and each character in use with a cell has a leaf of its own there.
 *
 * The first structure fault logs [TREE] BAD with what is wrong, where (the call or point and its
 * return address: 0 = a call from our own code), the last good check, the bad group's words that
 * changed since that check, the characters in it, and the last calls and points; the next two in
 * full too, then one line each (a broken tree fails every check after). Link faults ([TREE] LINK)
 * are logged, the first few in full. Every pointer is range-checked before it is read.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "tree_check.h"

#define TREE_GP     0x00870ED4u     /* the characters' tree (room 0x80) */
#define CHARS_GP    0x0084A5F8u     /* -> characters, 0x6D0 each, 0x80 of them */
#define CHAR_SIZE   0x6D0u
#define CHAR_COUNT  0x80u
#define CHAR_CELL   0x5DCu          /* a character's cell in the characters' tree */
#define SLOT_KIND   0x00849894u     /* u8 a player slot: FF free, 0-3 local, F6 remote, FD bot */
#define FRAME_COUNT 0x007F9F60u
#define GROUP_SIZE  0x130u
#define ENTRY_SIZE  0x20u

#define MAX_GROUPS  600
#define MAX_CELLS   1100
#define RING        256

typedef struct {
    uint32_t seq, fc, ret, a, b, c, d;     /* d: a move through 0x00055700: that helper's caller */
    uint8_t fn, depth;
    const char *where;
} Ev;

typedef struct {
    uint32_t t, room, levels;
    uint32_t pool, ngroups;
    uint32_t cells, ncells;
    uint32_t pend, npend, pendroom;
    uint32_t fgs, nfg, fgroom;
    uint32_t fcs, nfc, fcroom;
} Tr;

static int s_on = -1;
static int s_depth;
static unsigned s_bads;             /* structure faults seen */
static unsigned s_links, s_nocell, s_thread, s_inside;
static int s_outer_fn;
static uint32_t s_outer_ret;
static uint32_t s_seq;
static unsigned long s_tid;
static Ev s_ring[RING];
static unsigned s_ring_n;

/* The last good check and a copy of the tree as it was then. */
static struct {
    uint32_t seq, fc, ret, t, pool, pend;
    char phase;
    const char *what;
    int have;
} s_good;
static uint8_t s_snap_pool[MAX_GROUPS * GROUP_SIZE];
static uint8_t s_snap_pend[MAX_CELLS * ENTRY_SIZE];
static uint8_t s_snap_root[0x64];

/* One check's marks. */
static uint8_t s_gvis[MAX_GROUPS];  /* 1 reached, 2 free */
static uint8_t s_cvis[MAX_CELLS];   /* 1 a leaf's, 2 free */
static uint32_t s_cleaf[MAX_CELLS];
static char s_why[320];
static uint32_t s_bad_e, s_bad_g;
static int s_failed, s_link_failed;

static const char *fn_name(int fn)
{
    switch (fn) {
    case TC_INSERT: return "insert";
    case TC_MOVE: return "move";
    case TC_REMOVE: return "remove";
    case TC_FLUSH: return "flush";
    case 5: return "char_free";
    case 6: return "point";
    default: return "?";
    }
}

static int on(void)
{
    if (s_on < 0) {
        const char *e = getenv("RECOMP_TREE_CHECK");
        s_on = e && *e && *e != '0';
        if (s_on)
            fprintf(stderr, "[TREE] the characters' tree is checked at every tree call (RECOMP_TREE_CHECK)\n");
    }
    return s_on;
}

static int vp(uint32_t a, uint32_t len)
{
    return a >= 0x00010000u && a < 0x84000000u && len < 0x01000000u && a + len <= 0x84000000u;
}

static void note(int fn, uint32_t ret, uint32_t a, uint32_t b, uint32_t c, const char *where)
{
    Ev *e = &s_ring[s_ring_n++ % RING];
    e->seq = ++s_seq;
    e->fc = MEM32(FRAME_COUNT);
    e->fn = (uint8_t)fn;
    e->depth = (uint8_t)s_depth;
    e->ret = ret;
    e->a = a;
    e->b = b;
    e->c = c;
    e->d = 0;
    e->where = where;
}

static void fail(int link, uint32_t e, uint32_t g, const char *fmt, ...)
{
    va_list ap;
    if (s_failed || (link && s_link_failed))
        return;
    va_start(ap, fmt);
    vsnprintf(s_why, sizeof s_why, fmt, ap);
    va_end(ap);
    s_bad_e = e;
    s_bad_g = g;
    if (link)
        s_link_failed = 1;
    else
        s_failed = 1;
}

static int read_tree(Tr *r)
{
    uint32_t t = MEM32(TREE_GP);
    memset(r, 0, sizeof *r);
    if (!vp(t, 0x64))
        return 0;
    r->t = t;
    r->room = MEM32(t + 0x54);
    if (r->room == 0 || r->room > 1024)
        return 0;
    r->levels = MEM32(t + 0x4C);
    r->pool = MEM32(t + 0x3C);
    r->ngroups = r->room / 2u + 2u;
    r->cells = MEM32(t + 0x2C);
    r->ncells = r->room + 1u;
    r->pend = MEM32(t + 0x30);
    r->npend = MEM32(t + 0x34);
    r->pendroom = MEM32(t + 0x38);
    r->fgs = MEM32(t + 0x40);
    r->nfg = MEM32(t + 0x44);
    r->fgroom = MEM32(t + 0x48);
    r->fcs = MEM32(t + 0x20);
    r->nfc = MEM32(t + 0x24);
    r->fcroom = MEM32(t + 0x28);
    if (r->ngroups > MAX_GROUPS || r->ncells > MAX_CELLS || r->pendroom > MAX_CELLS)
        return 0;
    if (!vp(r->pool, r->ngroups * GROUP_SIZE) || !vp(r->cells, r->ncells * 4u)
        || !vp(r->pend, r->pendroom * ENTRY_SIZE) || !vp(r->fgs, r->fgroom * 4u)
        || !vp(r->fcs, r->fcroom * 4u))
        return 0;
    return 1;
}

/* A coordinate the tree cannot use: NaN, infinite, or so far out (the maps are within ~20000) that
 * the nearest-child pick 0x00354610 (squared distances against FLT_MAX) may find no child. */
static int bad_f(float f)
{
    return !(f > -1.0e6f && f < 1.0e6f);
}

static int sphere_bad(uint32_t s)
{
    return vp(s, 16) && (bad_f(MEMF(s)) || bad_f(MEMF(s + 4)) || bad_f(MEMF(s + 8)) || bad_f(MEMF(s + 12)));
}

static int group_ix(const Tr *r, uint32_t g)
{
    if (g < r->pool || g >= r->pool + r->ngroups * GROUP_SIZE || (g - r->pool) % GROUP_SIZE)
        return -1;
    return (int)((g - r->pool) / GROUP_SIZE);
}

static int cell_ix(const Tr *r, uint32_t c)
{
    if (c < r->cells || c >= r->cells + r->ncells * 4u || (c - r->cells) % 4u)
        return -1;
    return (int)((c - r->cells) / 4u);
}

static int char_ix(uint32_t chars, uint32_t o)
{
    if (!chars || o < chars || o >= chars + CHAR_COUNT * CHAR_SIZE || (o - chars) % CHAR_SIZE)
        return -1;
    return (int)((o - chars) / CHAR_SIZE);
}

static void leaf(const Tr *r, uint32_t C, int strict, uint32_t chars)
{
    uint32_t cell = MEM32(C + 0x1C), obj = MEM32(C + 0x10);
    int ci = cell_ix(r, cell), oi;
    if (!cell) {
        fail(0, C, 0, "leaf %08X has no cell (object %08X)", C, obj);
        return;
    }
    if (ci < 0) {
        fail(0, C, 0, "leaf %08X's cell %08X is outside the cell array", C, cell);
        return;
    }
    if (s_cvis[ci] == 1) {
        fail(0, C, 0, "cell %08X is held by two leaves: %08X and %08X", cell, s_cleaf[ci], C);
        return;
    }
    s_cvis[ci] = 1;
    s_cleaf[ci] = C;
    if (sphere_bad(C)) {
        fail(0, C, 0, "leaf %08X's sphere is %g %g %g r %g", C, MEMF(C), MEMF(C + 4), MEMF(C + 8),
             MEMF(C + 12));
        return;
    }
    if (MEM32(cell) != C) {
        fail(0, C, 0, "cell %08X holds %08X, not its leaf %08X", cell, MEM32(cell), C);
        return;
    }
    if (!strict)
        return;
    oi = char_ix(chars, obj);
    if (oi < 0)
        return;     /* not a character: noted in the dump if it matters */
    if (MEM32(obj + CHAR_CELL) != cell)
        fail(1, C, 0, "leaf %08X's character %d (%08X) holds cell %08X, not the leaf's %08X", C, oi,
             obj, MEM32(obj + CHAR_CELL), cell);
}

static void walk(const Tr *r, uint32_t E, uint32_t L, int depth, int strict, uint32_t chars)
{
    uint32_t G, n, i;
    int gi;
    if (s_failed)
        return;
    if (depth > 16) {
        fail(0, E, 0, "deeper than 16 levels at entry %08X", E);
        return;
    }
    G = MEM32(E + 0x10);
    gi = group_ix(r, G);
    if (gi < 0) {
        fail(0, E, G, "entry %08X (level %u) names group %08X, outside the pool", E, L, G);
        return;
    }
    if (s_gvis[gi]) {
        fail(0, E, G, "group %08X is reached twice (now from entry %08X)", G, E);
        return;
    }
    s_gvis[gi] = 1;
    if (sphere_bad(E)) {
        fail(0, E, G, "entry %08X's sphere (level %u) is %g %g %g r %g", E, L, MEMF(E), MEMF(E + 4),
             MEMF(E + 8), MEMF(E + 12));
        return;
    }
    if (MEM32(G + 0x100) != E) {
        fail(0, E, G, "group %08X's owner is %08X, not its entry %08X (level %u)", G,
             MEM32(G + 0x100), E, L);
        return;
    }
    n = MEM8(E + 0x14);
    if (n < 1 || n > 8) {
        fail(0, E, G, "entry %08X (level %u) holds %u children", E, L, n);
        return;
    }
    for (i = 0; i < n && !s_failed; i++) {
        uint32_t C = G + i * ENTRY_SIZE, lv = MEM8(C + 0x15);
        if (lv != L - 1u) {
            fail(0, C, G, "child %u (%08X) of entry %08X: level %u, not %u", i, C, E, lv, L - 1u);
            return;
        }
        if (lv >= 1)
            walk(r, C, lv, depth + 1, strict, chars);
        else
            leaf(r, C, strict, chars);
    }
}

static void snapshot(const Tr *r)
{
    memcpy(s_snap_pool, (const void *)XBOX_PTR(r->pool), r->ngroups * GROUP_SIZE);
    memcpy(s_snap_pend, (const void *)XBOX_PTR(r->pend), r->pendroom * ENTRY_SIZE);
    memcpy(s_snap_root, (const void *)XBOX_PTR(r->t), 0x64);
    s_good.t = r->t;
    s_good.pool = r->pool;
    s_good.pend = r->pend;
    s_good.have = 1;
}

/* The words of [a, a + len) that changed since the last good check. */
static void diff(const Tr *r, const char *what, uint32_t a, uint32_t len)
{
    const uint8_t *old = NULL;
    uint32_t off, shown = 0;
    if (!s_good.have || !vp(a, len))
        return;
    if (s_good.t != r->t || s_good.pool != r->pool || s_good.pend != r->pend) {
        fprintf(stderr, "[TREE]   %s %08X: the tree was made again since the last good check\n", what, a);
        return;
    }
    if (a >= s_good.pool && a + len <= s_good.pool + MAX_GROUPS * GROUP_SIZE)
        old = s_snap_pool + (a - s_good.pool);
    else if (a >= s_good.pend && a + len <= s_good.pend + MAX_CELLS * ENTRY_SIZE)
        old = s_snap_pend + (a - s_good.pend);
    else if (a >= s_good.t && a + len <= s_good.t + 0x64)
        old = s_snap_root + (a - s_good.t);
    if (!old) {
        fprintf(stderr, "[TREE]   %s %08X: no copy from the last good check\n", what, a);
        return;
    }
    for (off = 0; off + 4 <= len; off += 4) {
        uint32_t was, now = MEM32(a + off);
        memcpy(&was, old + off, 4);
        if (was != now && shown++ < 40)
            fprintf(stderr, "[TREE]   %s %08X +0x%03X: %08X -> %08X\n", what, a, off, was, now);
    }
    if (!shown)
        fprintf(stderr, "[TREE]   %s %08X: unchanged since the last good check\n", what, a);
}

static void show_entry(const Tr *r, const char *what, uint32_t e, uint32_t chars)
{
    uint32_t o;
    int oi;
    if (!vp(e, ENTRY_SIZE))
        return;
    o = MEM32(e + 0x10);
    oi = char_ix(chars, o);
    fprintf(stderr, "[TREE]   %s %08X: sphere %.1f %.1f %.1f r %.1f, +0x10 %08X, children %u, level %u,"
            " stamp %08X, cell %08X", what, e, MEMF(e), MEMF(e + 4), MEMF(e + 8), MEMF(e + 12), o,
            MEM8(e + 0x14), MEM8(e + 0x15), MEM32(e + 0x18), MEM32(e + 0x1C));
    if (oi >= 0 && MEM8(e + 0x15) == 0)
        fprintf(stderr, " = character %d (type %08X, slot kind %02X, its cell %08X)", oi,
                MEM32(o + 0x68), oi < 16 ? MEM8(SLOT_KIND + (uint32_t)oi) : 0xEEu,
                MEM32(o + CHAR_CELL));
    fputc('\n', stderr);
    (void)r;
}

static void dump_ring(unsigned count)
{
    unsigned n = s_ring_n < count ? s_ring_n : count, i;
    fprintf(stderr, "[TREE]   the last %u calls and points (oldest first):\n", n);
    for (i = s_ring_n - n; i < s_ring_n; i++) {
        const Ev *e = &s_ring[i % RING];
        fprintf(stderr, "[TREE]     #%u f%u %s%s%s ret %08X a %08X b %08X c %08X%s", e->seq, e->fc,
                fn_name(e->fn), e->where ? " " : "", e->where ? e->where : "", e->ret, e->a, e->b,
                e->c, e->d ? "" : "\n");
        if (e->d)
            fprintf(stderr, " (from %08X)\n", e->d);
    }
}

static void report(int link, char phase, const char *what, uint32_t ret, const Tr *r)
{
    uint32_t chars = MEM32(CHARS_GP), g = s_bad_g, i;
    fprintf(stderr, "[TREE] %s: %s | at %c %s ret %08X, frame %u, #%u\n", link ? "LINK" : "BAD", s_why,
            phase, what, ret, MEM32(FRAME_COUNT), s_seq);
    if (s_good.what)
        fprintf(stderr, "[TREE]   last good: %c %s ret %08X, frame %u, #%u\n", s_good.phase, s_good.what,
                s_good.ret, s_good.fc, s_good.seq);
    fprintf(stderr, "[TREE]   tree %08X: levels %u (root's +0x15 %u), pending %u/%u, free groups %u/%u,"
            " free cells %u/%u, pool %08X, cells %08X\n", r->t, r->levels, MEM8(r->t + 0x15), r->npend,
            r->pendroom, r->nfg, r->fgroom, r->nfc, r->fcroom, r->pool, r->cells);
    if (s_bad_e)
        show_entry(r, "entry", s_bad_e, chars);
    if (!g && vp(s_bad_e, ENTRY_SIZE) && MEM8(s_bad_e + 0x15) != 0)
        g = MEM32(s_bad_e + 0x10);
    if (group_ix(r, g) >= 0) {
        uint32_t own = MEM32(g + 0x100), n = vp(own, ENTRY_SIZE) ? MEM8(own + 0x14) : 0;
        fprintf(stderr, "[TREE]   group %08X (pool index %d), owner %08X\n", g, group_ix(r, g), own);
        for (i = 0; i < 8; i++) {
            char nm[24];
            snprintf(nm, sizeof nm, "%s %u", i < n ? "child" : "slot", i);
            show_entry(r, nm, g + i * ENTRY_SIZE, chars);
        }
        diff(r, "group", g, GROUP_SIZE);
    }
    if (s_bad_e && group_ix(r, s_bad_e - (s_bad_e - r->pool) % GROUP_SIZE) < 0)
        diff(r, "entry", s_bad_e, ENTRY_SIZE);
    dump_ring(link ? 24u : 60u);
}

static int check(char phase, const char *what, uint32_t ret)
{
    Tr r;
    uint32_t chars = MEM32(CHARS_GP), k;
    int strict = phase != 'A';
    if (!read_tree(&r))
        return 1;
    memset(s_gvis, 0, r.ngroups);
    memset(s_cvis, 0, r.ncells);
    s_failed = 0;
    s_link_failed = 0;
    s_bad_e = s_bad_g = 0;
    if (r.npend > r.pendroom)
        fail(0, 0, 0, "%u pending entries, room for %u", r.npend, r.pendroom);
    if (r.nfg > r.fgroom)
        fail(0, 0, 0, "%u free groups, room for %u", r.nfg, r.fgroom);
    if (r.nfc > r.fcroom)
        fail(0, 0, 0, "%u free cells, room for %u", r.nfc, r.fcroom);
    if (!s_failed && r.levels)
        walk(&r, r.t, r.levels, 0, strict, chars);
    for (k = 0; k < r.npend && !s_failed; k++) {
        uint32_t P = r.pend + k * ENTRY_SIZE, lv = MEM8(P + 0x15);
        if (lv >= 1)
            walk(&r, P, lv, 0, strict, chars);
        else
            leaf(&r, P, strict, chars);
    }
    for (k = 0; k < r.nfg && !s_failed; k++) {
        uint32_t G = MEM32(r.fgs + k * 4u);
        int gi = group_ix(&r, G);
        if (gi < 0)
            fail(0, 0, 0, "the free group list holds %08X (#%u), outside the pool", G, k);
        else if (s_gvis[gi] == 1)
            fail(0, 0, G, "group %08X is free (#%u) and in use", G, k);
        else if (s_gvis[gi] == 2)
            fail(0, 0, G, "group %08X is twice in the free list", G);
        else
            s_gvis[gi] = 2;
    }
    for (k = 0; k < r.nfc && !s_failed; k++) {
        uint32_t c = MEM32(r.fcs + k * 4u);
        int ci = cell_ix(&r, c);
        if (ci < 0)
            fail(0, 0, 0, "the free cell list holds %08X (#%u), outside the cell array", c, k);
        else if (s_cvis[ci] == 1)
            fail(0, s_cleaf[ci], 0, "cell %08X is free (#%u) and held by leaf %08X", c, k, s_cleaf[ci]);
        else if (s_cvis[ci] == 2)
            fail(0, 0, 0, "cell %08X is twice in the free list", c);
        else
            s_cvis[ci] = 2;
    }
    if (!s_failed && strict && vp(chars, CHAR_COUNT * CHAR_SIZE)) {
        for (k = 0; k < CHAR_COUNT; k++) {
            uint32_t c = chars + k * CHAR_SIZE, cell = MEM32(c + CHAR_CELL);
            int ci;
            if (!cell || !MEM32(c + 0x64))
                continue;
            ci = cell_ix(&r, cell);
            if (ci < 0)
                fail(1, 0, 0, "character %u (%08X) holds cell %08X, outside the cell array", k, c, cell);
            else if (s_cvis[ci] != 1)
                fail(1, 0, 0, "character %u (%08X) holds cell %08X, which no leaf holds (%s)", k, c, cell,
                     s_cvis[ci] == 2 ? "it is free" : "not free either");
            else if (MEM32(s_cleaf[ci] + 0x10) != c)
                fail(1, s_cleaf[ci], 0, "character %u (%08X) holds cell %08X, whose leaf %08X is %08X's",
                     k, c, cell, s_cleaf[ci], MEM32(s_cleaf[ci] + 0x10));
        }
    }
    if (s_failed) {
        if (s_bads++ < 3)
            report(0, phase, what, ret, &r);
        else if (s_bads < 40)
            fprintf(stderr, "[TREE] BAD again: %s | at %c %s ret %08X, frame %u, #%u\n", s_why, phase, what,
                    ret, MEM32(FRAME_COUNT), s_seq);
        else if (s_bads == 40)
            fprintf(stderr, "[TREE] 40 faults: no more lines\n");
        return 0;
    }
    if (s_link_failed && s_links++ < 6)
        report(1, phase, what, ret, &r);
    s_good.seq = s_seq;
    s_good.fc = MEM32(FRAME_COUNT);
    s_good.ret = ret;
    s_good.phase = phase;
    s_good.what = what;
    snapshot(&r);
    return 1;
}

/* A character's place: position +0x78, the copy at +0x84, the tree sphere +0x90 (r +0x9C). */
static void show_char(const char *tag, int k, uint32_t c)
{
    if (!vp(c, CHAR_SIZE))
        return;
    fprintf(stderr, "[TREE]   %s character %d (%08X): type %08X, +0x64 %08X, slot kind %02X, ctl %08X,"
            " position %g %g %g, +0x84 %g %g %g, sphere %g %g %g r %g, cell %08X\n", tag, k, c,
            MEM32(c + 0x68), MEM32(c + 0x64), k >= 0 && k < 16 ? MEM8(SLOT_KIND + (uint32_t)k) : 0xEEu,
            MEM32(c + 0x568), MEMF(c + 0x78), MEMF(c + 0x7C), MEMF(c + 0x80), MEMF(c + 0x84),
            MEMF(c + 0x88), MEMF(c + 0x8C), MEMF(c + 0x90), MEMF(c + 0x94), MEMF(c + 0x98),
            MEMF(c + 0x9C), MEM32(c + CHAR_CELL));
}

static unsigned s_sph, s_charbad;
static uint8_t s_char_bad[CHAR_COUNT];
static const char *s_last_point;

/* The first object (not a player slot) found outside any map (|x|, |y| or |z| over 40000): its whole
 * record once, and RECOMP_WATCH armed on its x (the toolkit's write watch names every writer). */
static int s_far_armed;

static void far_object(uint32_t k, uint32_t c, const char *where)
{
    extern void xbox_WatchInit(void);
    char env[64];
    uint32_t off;
    s_far_armed = 1;
    fprintf(stderr, "[TREE] FAR: object %u is outside the map at %s (frame %u, #%u); its record:\n", k, where,
            MEM32(FRAME_COUNT), s_seq);
    show_char("far", (int)k, c);
    for (off = 0; off < CHAR_SIZE; off += 32) {
        fprintf(stderr, "[TREE]   +%03X:", off);
        for (uint32_t w = 0; w < 32; w += 4) {
            uint32_t u = MEM32(c + off + w);
            float f;
            memcpy(&f, &u, 4);
            if ((u & 0x7F800000u) && (u & 0x7F800000u) != 0x7F800000u && f > -1e9f && f < 1e9f
                && (f > 1e-3f || f < -1e-3f))
                fprintf(stderr, " %10.3f", f);
            else
                fprintf(stderr, "   %08X", u);
        }
        fputc('\n', stderr);
    }
    snprintf(env, sizeof env, "RECOMP_WATCH=0x%08X", c + 0x78u);
    _putenv(env);
    fprintf(stderr, "[TREE] FAR: arming %s\n", env);
    xbox_WatchInit();
}

/* Each character in use whose position or tree sphere turned unusable since the last point. */
static void char_scan(const char *where)
{
    uint32_t chars = MEM32(CHARS_GP), k;
    if (!vp(chars, CHAR_COUNT * CHAR_SIZE))
        return;
    for (k = 0; k < CHAR_COUNT; k++) {
        uint32_t c = chars + k * CHAR_SIZE;
        int bad = MEM32(c + 0x64) && (bad_f(MEMF(c + 0x78)) || bad_f(MEMF(c + 0x7C)) || bad_f(MEMF(c + 0x80))
                                      || sphere_bad(c + 0x90));
        if (!s_far_armed && k >= 16 && MEM32(c + 0x64)
            && (!(MEMF(c + 0x78) > -40000.0f && MEMF(c + 0x78) < 40000.0f)
                || !(MEMF(c + 0x7C) > -40000.0f && MEMF(c + 0x7C) < 40000.0f)
                || !(MEMF(c + 0x80) > -40000.0f && MEMF(c + 0x80) < 40000.0f)))
            far_object(k, c, where);
        if (bad && !s_char_bad[k]) {
            s_char_bad[k] = 1;
            if (s_charbad++ < 12) {
                fprintf(stderr, "[TREE] CHAR %u went bad between %s and %s (frame %u, #%u)\n", k,
                        s_last_point ? s_last_point : "?", where, MEM32(FRAME_COUNT), s_seq);
                show_char("bad", (int)k, c);
                if (s_charbad <= 3)
                    dump_ring(40);
            }
        } else if (!bad && s_char_bad[k]) {
            s_char_bad[k] = 0;
            if (s_charbad < 12)
                fprintf(stderr, "[TREE] CHAR %u is good again at %s (frame %u)\n", k, where,
                        MEM32(FRAME_COUNT));
        }
    }
    s_last_point = where;
}

static void thread_check(const char *what)
{
    unsigned long tid = GetCurrentThreadId();
    if (!s_tid)
        return;
    if (tid != s_tid && s_thread++ < 8)
        fprintf(stderr, "[TREE] %s on thread %lu, not the game thread %lu (frame %u)\n", what, tid, s_tid,
                MEM32(FRAME_COUNT));
}

int tree_check_enter(int fn, uint32_t tree, uint32_t ret, uint32_t a, uint32_t sphere)
{
    uint32_t b = 0, c = 0;
    if (!on() || !tree || tree != MEM32(TREE_GP))
        return -1;
    if (sphere && sphere_bad(sphere) && s_sph++ < 10) {
        uint32_t chars = MEM32(CHARS_GP), obj = 0;
        if (fn == TC_INSERT)
            obj = a;
        else if (fn == TC_MOVE && vp(a, 4) && vp(MEM32(a), ENTRY_SIZE))
            obj = MEM32(MEM32(a) + 0x10);
        fprintf(stderr, "[TREE] SPHERE: %s (depth %d) with sphere %g %g %g r %g from ret %08X, frame %u, #%u\n",
                fn_name(fn), s_depth, MEMF(sphere), MEMF(sphere + 4), MEMF(sphere + 8), MEMF(sphere + 12),
                ret, MEM32(FRAME_COUNT), s_seq);
        show_char("its", char_ix(chars, obj), obj);
        if (s_sph <= 3)
            dump_ring(40);
    }
    s_depth++;
    if (s_depth != 1)
        return s_depth;
    thread_check(fn_name(fn));
    switch (fn) {
    case TC_MOVE:       /* a = the cell: b = its entry, c = the entry's object */
        if (vp(a, 4)) {
            b = MEM32(a);
            c = vp(b, ENTRY_SIZE) ? MEM32(b + 0x10) : 0;
        }
        break;
    case TC_REMOVE:     /* a = the entry: b = its object or group, c = its level */
        if (vp(a, ENTRY_SIZE)) {
            b = MEM32(a + 0x10);
            c = MEM8(a + 0x15);
        }
        break;
    case TC_INSERT:     /* a = the object: c = its cell before */
        if (vp(a, CHAR_CELL + 4))
            c = MEM32(a + CHAR_CELL);
        break;
    case TC_FLUSH:      /* b = how many pending */
        b = MEM32(tree + 0x34);
        break;
    }
    s_outer_fn = fn;
    s_outer_ret = ret;
    note(fn, ret, a, b, c, NULL);
    if (fn == TC_MOVE && ret == 0x00055747u)    /* 0x00055700's frame: 3 pushes + 0x10 locals, then its return */
        s_ring[(s_ring_n - 1) % RING].d = MEM32(g_esp + 0x20u);
    check('B', fn_name(fn), ret);
    return 1;
}

void tree_check_leave(int token, uint32_t result)
{
    if (token < 0)
        return;
    if (token == 1) {
        if (s_outer_fn == TC_INSERT && s_ring_n && s_ring[(s_ring_n - 1) % RING].fn == TC_INSERT)
            s_ring[(s_ring_n - 1) % RING].b = result;      /* the new cell */
        check('A', fn_name(s_outer_fn), s_outer_ret);
    }
    if (s_depth > 0)
        s_depth--;
}

void tree_check_point(const char *where, uint32_t arg)
{
    if (!on())
        return;
    if (!s_tid && where && !strcmp(where, "frame start"))
        s_tid = GetCurrentThreadId();
    if (s_depth) {
        if (s_inside++ < 8)
            fprintf(stderr, "[TREE] point %s inside a tree call (depth %d)\n", where, s_depth);
        return;
    }
    note(6, 0, arg, 0, 0, where);
    char_scan(where);
    check('P', where, 0);
}

int tree_guard_move(uint32_t tree, uint32_t cell, uint32_t sphere, uint32_t ret)
{
    static int guard = -1;
    static unsigned skips;
    uint32_t obj = 0, chars;
    if (!sphere_bad(sphere))
        return 0;
    if (guard < 0) {
        const char *e = getenv("RECOMP_TREE_GUARD");
        guard = !(e && *e == '0');
    }
    if (!guard)
        return 0;
    skips++;
    if (skips <= 8 || skips % 1000 == 0) {
        if (vp(cell, 4) && vp(MEM32(cell), ENTRY_SIZE))
            obj = MEM32(MEM32(cell) + 0x10);
        chars = MEM32(CHARS_GP);
        fprintf(stderr, "[TREE] guard: move %u skipped (tree %08X%s, ret %08X, frame %u): sphere %g %g %g r %g"
                " is outside every map\n", skips, tree, tree == MEM32(TREE_GP) ? ", the characters'" : "", ret,
                MEM32(FRAME_COUNT), MEMF(sphere), MEMF(sphere + 4), MEMF(sphere + 8), MEMF(sphere + 12));
        if (tree == MEM32(TREE_GP))
            show_char("its", char_ix(chars, obj), obj);
    }
    return 1;
}

void tree_check_char_free(uint32_t ch, uint32_t ret)
{
    uint32_t chars, cell, e = 0;
    int oi;
    if (!on())
        return;
    chars = MEM32(CHARS_GP);
    oi = char_ix(chars, ch);
    cell = vp(ch, CHAR_CELL + 4) ? MEM32(ch + CHAR_CELL) : 0;
    if (vp(cell, 4))
        e = MEM32(cell);
    thread_check("char_free");
    note(5, ret, ch, cell, e, NULL);
    if (!cell && s_nocell++ < 20)
        fprintf(stderr, "[TREE] char_free of character %d (%08X, type %08X) with no cell: it removes"
                " [0] from the tree (ret %08X, frame %u)\n", oi, ch, vp(ch, 0x6C) ? MEM32(ch + 0x68) : 0,
                ret, MEM32(FRAME_COUNT));
}
