/**
 * Smoother world shadows (to-do 106; SPEC 10.1 item 9), and their depth
 * (to-do 531, below).
 *
 * The shadows of fences, plants and buildings are not drawn at run time:
 * they are baked into each level's light maps, low-resolution pictures of
 * the light stretched over the level (the field's island: 512 x 512
 * greyscale, about 256 texels across it), multiplied onto the textures.
 * Read bilinear, every light-map texel shows, and a shadow edge is a
 * staircase of blocks. The toolkit can read chosen textures as a cubic
 * B-spline instead (xbox_SetLightmaps: four bilinear reads, a smooth
 * rounded edge); this file chooses the light maps.
 *
 * Which textures are light maps (conker-notes 2026-11-06): the artists
 * named them, and the level's shaders keep the names.
 *   - [0x0076FE00] is the level's scene graph ("bfdlevel"): +0x08 the root
 *     node, +0x34 the number of its textures, +0x38 their table of records
 *     (+0x00 D3DFMT code, +0x14 the data, +0x04 kind: 4 = animated, with
 *     +0x20 frames and +0x1C an array of their D3DTextures).
 *   - A node: +0x10 its type (registry [0x00822670] + n x 0x54), +0x14 its
 *     first child, +0x18 its next sibling. Types 10 and 11
 *     (ndShaderParam2[WithVisibility]) hold a shader at +0x30 and at +0x38
 *     {count, array of 0x28-byte entries starting with a shader}.
 *   - A shader: +0x08 its texture slots (0x2C bytes; +0x00 the index in the
 *     level's texture table, as FUN_003f4ce0 binds it), +0x0C how many,
 *     +0x28 its parameters ({name, 0, slot, kind}, 16 bytes), +0x2C how
 *     many. Each slot has a parameter named "colour" + its texture's name,
 *     kind 3, and the light maps' names say so ("colourfile430light",
 *     "colourbits_test_file186light", "..._lightmap1"; lm_light_name).
 *   So: every texture a light-map parameter's slot points at. Plus the
 *   characters' own top-down light map, [0x0084720C] (FUN_00083de0 binds
 *   it; it alternates with a 4x4 default as characters draw, so it adds).
 * The walk runs when the level changes and once more 2 s later (a level
 * still loading at its first draw); the toolkit asks per draw and stage,
 * on the executor thread, with the stage's texture address. Guest reads
 * are guarded: a half-built graph can point anywhere.
 *
 * How deep the baked shadows are (to-do 531; world_shadow_depth, F2 "World
 * shadow depth", RECOMP_WORLD_SHADOW_DEPTH, 0-200 %, 100 = the original):
 * the level's shaders draw picture x light map x 2, so 128 is neutral,
 * below it shade and above it lamp light. The toolkit bends only the shade:
 * 0.5 x (2 v) ^ d, d = 2 ^ ((percent - 100) / 100), so half at 0 % and
 * double at 200 %. Characters standing in such a shadow change too (user
 * 2026-12-25): their light map ([0x0084720C]) is white where the key light
 * reaches them, so its neutral is white and the ambient goes with it. One
 * value for the whole game. Works with smoothing off too. Pieces without a
 * light map (their shade is in the vertex colours) stay as they are.
 *
 * Swinging lamps (to-do 530): the field's lantern has a light map of 20
 * pictures, 0 to 19 and back, 0.048 s each (measured 2026-12-25), and at 60
 * frames a second its shadows stepped from one to the next. The game says
 * only which whole picture a draw shows (one byte), so the place between two
 * is worked out here, on the game's own clock (sent in the pushbuffer,
 * NV_HOST_FX_CLOCK: the executor runs behind the game): when a draw asks for
 * the next picture, the one before is mixed in with a share that falls from
 * 1 to 0 over the time a picture stands. Never a guess of what comes next,
 * so the shadow is up to one picture (1/20 s) late. The true moment of the
 * change lies somewhere in the last frame; lm_anim_step keeps an even beat
 * inside that, or the glide would jerk with every frame that came early or
 * late. Only for light maps of 4 or more pictures that change evenly to a
 * neighbour (7 to 0 in a round counts): the field, ThroneRoom, BoilerRoom,
 * Lab. Those with 2 or 3 (Harbour, DogFishNursery, EndArena) are lamps going
 * on and off. User 2026-12-25: part of Smooth world shadows, no switch of
 * its own, also at 30 fps.
 *
 * smooth_world_shadows in settings.ini / RECOMP_SMOOTH_LIGHTMAPS: 1 (on,
 * default) or 0 (the original bilinear look); F2 Picture changes it at
 * once. RECOMP_LIGHTMAP_LOG=1: [LIGHTMAP] per level (nodes, shaders, the
 * light maps found and their names), for surveys with RECOMP_SOAK.
 */

#include "dev_logs.h"
#include "lightmaps.h"
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"

/* The toolkit's (nv2a_draw_d3d11.c): asked on the executor thread per draw
 * and stage; the answer is LM_* bits. */
typedef int (*xbox_LightmapFn)(uint32_t addr, uint32_t format, uint32_t w,
                               uint32_t h, float clock, uint32_t *prev,
                               float *share);
void xbox_SetLightmaps(xbox_LightmapFn fn);
void xbox_SetLightmapDepth(float depth);
#define LM_IS         1                 /* a light map */
#define LM_SMOOTH     2                 /* read it as a B-spline */
#define LM_CHARACTERS 4                 /* the characters' own */

#define LEVEL_SCENEGRAPH 0x0076FE00u    /* the level's scene graph */
#define NODE_REGISTRY    0x00822670u    /* node types, 0x54 bytes each */
#define CHAR_LIGHTMAP    0x0084720Cu    /* the characters' light map record */
#define TYPE_SHADERPARAM 10u            /* ndShaderParam2; 11 WithVisibility */
#define KIND_ANIMATED    4u
#define PARAM_TEXTURE    3u
#define LM_MAX           512            /* pictures (animation frames count) */
#define LM_RECS          256            /* light-map records per level (the
                                         * survey's most: 64) */
#define WALK_MAX         100000         /* nodes, against a looping graph */
#define RESCAN_MS        2000u

static volatile int s_smooth = 1;       /* "Smooth world shadows" */
static volatile float s_depth = 100.0f; /* percent, 100 = the original */
static uint32_t s_lm[LM_MAX];           /* data addresses, & 0x03FFFFFF */
static uint8_t  s_lm_char[LM_MAX];      /* 1: a characters' light map */
static int8_t   s_lm_anim[LM_MAX];      /* its s_anim entry, -1 none */
static uint8_t  s_lm_pic[LM_MAX];       /* and which picture of it */
static int      s_lm_n;

#define LM_ANIMS     8                  /* animated light maps a level */
#define LM_ANIM_LEAST 4u                /* fewer pictures: on / off lamps */
#define LM_STILL     0.5f               /* s: a picture that stood longer */
#define LM_EVEN      3                  /* even changes before it glides */
typedef struct {
    int   n;                            /* pictures */
    int   cur, prev;                    /* shown now, before (-1: no glide) */
    uint32_t cur_at, prev_at;           /* their addresses as draws ask */
    float seen;                         /* clock when cur was last drawn */
    float at;                           /* clock when cur was first drawn;
                                         * -1: not known (it stood already) */
    float begin;                        /* the beat's guess of that moment */
    float step;                         /* s a picture; 0 = not known */
    int   even;                         /* changes in a row that fitted */
} LmAnim;
static LmAnim s_anim[LM_ANIMS];
static volatile int s_anim_n;           /* the game thread reads it */
static volatile int s_glide = 1;        /* RECOMP_LIGHTMAP_BLEND */
static uint32_t s_key[3];               /* the level the list was built for */
static ULONGLONG s_rescan_at;           /* GetTickCount64 of the 2nd walk */
static uint32_t s_ch_seen[8];           /* characters' records added */
static int      s_ch_n;
static uint32_t s_ch_last;
static uint32_t s_stack[4096];

static int lm_logging(void)
{
    return dev_log(DLOG_LIGHTMAP);
}

/* A guest pointer into main memory or the heap, where the level lives. */
static int lm_ptr_ok(uint32_t p)
{
    return !(p & 3u) && ((p >= 0x00010000u && p < 0x04000000u)
                         || (p >= 0x74000000u && p < 0x78000000u));
}

/* The picture's place in the list, or -1. */
static int lm_add(uint32_t data)
{
    int i;
    data &= 0x03FFFFFFu;
    if (!data)
        return -1;
    for (i = 0; i < s_lm_n; i++)
        if (s_lm[i] == data)
            return i;
    if (s_lm_n >= LM_MAX)
        return -1;
    s_lm_char[i] = 0;
    s_lm_anim[i] = -1;
    s_lm[i] = data;
    s_lm_n++;
    return i;
}

/* Every picture of texture record rec: its frames when animated, from the
 * frames' D3DTextures (+0x1C, an array of them: what texset_pick_layer
 * binds; Data at +4). Not from the data list at +0x24: its first entry is
 * not frame 0 (field: 0x2761F380 where frame 0 is 0x0159FE80), so frame 0
 * stayed blocky, one picture in 20 of the lamp's swing (user 2026-11-06). */
static void lm_add_record(uint32_t rec)
{
    lm_add(MEM32(rec + 0x14u));
    if (MEM32(rec + 4u) == KIND_ANIMATED) {
        uint32_t n = MEM32(rec + 0x20u), arr = MEM32(rec + 0x1Cu), i;
        int an = -1;
        if (!lm_ptr_ok(arr) || n > 64u)
            return;
        if (n >= LM_ANIM_LEAST && s_anim_n < LM_ANIMS) {
            an = s_anim_n;
            memset(&s_anim[an], 0, sizeof s_anim[an]);
            s_anim[an].n = (int)n;
            s_anim[an].cur = s_anim[an].prev = -1;
            s_anim_n = an + 1;
        }
        for (i = 0; i < n; i++) {
            uint32_t tex = MEM32(arr + 4u * i);
            int k = lm_ptr_ok(tex) ? lm_add(MEM32(tex + 4u)) : -1;
            if (an >= 0 && k >= 0 && s_lm_anim[k] < 0) {
                s_lm_anim[k] = (int8_t)an;
                s_lm_pic[k] = (uint8_t)i;
            }
        }
        if (lm_logging())
            fprintf(stderr, "[LIGHTMAP]   animated 0x%08X: %u frames, frame 0"
                    " 0x%08X\n", rec, n,
                    lm_ptr_ok(MEM32(arr)) ? MEM32(MEM32(arr) + 4u) : 0u);
    }
}

/* Parameter name at p names a light map: "colour" + a texture name that has
 * "lightmap" in it, or ends in "light" once a "tga" and trailing digits
 * and underscores are dropped ("file430light", "file921light1",
 * "house256_tgalight", "..._lambert2sg_light_tga"). Not a texture that is
 * only about lamps or light colours ("light_arm_01_tga",
 * "cobblefloorlighter_tga", "berrilightwoodfloor128_tga", "lights1_256_
 * normal_rgb"): the 2026-11-06 survey's 841 "light" names, 809 kept. */
static int lm_light_name(uint32_t p, char *out, size_t outn)
{
    char s[96];
    size_t i, n;
    for (i = 0; i + 1 < sizeof s; i++) {
        s[i] = (char)MEM8(p + (uint32_t)i);
        if (!s[i])
            break;
        if (s[i] >= 'A' && s[i] <= 'Z')
            s[i] = (char)(s[i] - 'A' + 'a');
    }
    s[i] = 0;
    if (strncmp(s, "colour", 6) != 0)
        return 0;
    if (!strstr(s + 6, "lightmap")) {
        char t[96];
        strncpy_s(t, sizeof t, s + 6, _TRUNCATE);
        n = strlen(t);
        if (n >= 3 && !strcmp(t + n - 3, "tga")) {
            n -= 3;
            if (n && (t[n - 1] == '_' || t[n - 1] == '.'))
                n--;
        }
        while (n && ((t[n - 1] >= '0' && t[n - 1] <= '9') || t[n - 1] == '_'))
            n--;
        t[n] = 0;
        if (n <= 5 || strcmp(t + n - 5, "light") != 0)
            return 0;
    }
    strncpy_s(out, outn, s, _TRUNCATE);
    return 1;
}

/* Shader sh's light-map slots: their texture indices into recs (n so far,
 * deduplicated), names to the log. */
static int lm_shader(uint32_t sh, uint32_t count, uint32_t *recs, int n)
{
    uint32_t slots, nslots, params, nparams, i;
    if (!lm_ptr_ok(sh))
        return n;
    slots = MEM32(sh + 0x08u);
    nslots = MEM32(sh + 0x0Cu);
    params = MEM32(sh + 0x28u);
    nparams = MEM32(sh + 0x2Cu);
    if (!lm_ptr_ok(slots) || !lm_ptr_ok(params) || nslots > 8u
        || nparams > 256u)
        return n;
    for (i = 0; i < nparams; i++) {
        uint32_t e = params + 16u * i, name = MEM32(e);
        uint32_t slot = MEM32(e + 8u), kind = MEM32(e + 12u), idx;
        char nm[80];
        int k;
        if (kind != PARAM_TEXTURE || slot >= nslots || !lm_ptr_ok(name & ~3u)
            || !lm_light_name(name, nm, sizeof nm))
            continue;
        idx = MEM32(slots + 0x2Cu * slot);
        if (idx >= count)
            continue;
        for (k = 0; k < n && recs[k] != idx; k++)
            ;
        if (k == n && n < LM_RECS) {
            recs[n++] = idx;
            if (lm_logging())
                fprintf(stderr, "[LIGHTMAP]   %s: slot %u, texture #%u\n",
                        nm, slot, idx);
        }
    }
    return n;
}

/* The level's light maps: walk its scene graph from the root. 0 when a
 * read failed (a graph still being built). */
static int lm_walk(uint32_t sg, uint32_t count, uint32_t table)
{
    uint32_t recs[LM_RECS], reg = MEM32(NODE_REGISTRY);
    int nrec = 0, sp = 0, nodes = 0, shaders = 0, i;

    s_lm_n = 0;
    s_anim_n = 0;
    if (!lm_ptr_ok(table) || !lm_ptr_ok(reg))
        return 1;
    s_stack[sp++] = MEM32(sg + 0x08u);
    while (sp > 0 && nodes < WALK_MAX) {
        uint32_t nd = s_stack[--sp], t, ti;
        if (!lm_ptr_ok(nd))
            continue;
        nodes++;
        t = MEM32(nd + 0x10u);
        ti = t >= reg && (t - reg) % 0x54u == 0 ? (t - reg) / 0x54u : ~0u;
        if (ti == TYPE_SHADERPARAM || ti == TYPE_SHADERPARAM + 1) {
            uint32_t var = MEM32(nd + 0x38u);
            nrec = lm_shader(MEM32(nd + 0x30u), count, recs, nrec);
            shaders++;
            if (lm_ptr_ok(var)) {
                uint32_t vn = MEM32(var), va = MEM32(var + 4u), j;
                for (j = 0; j < vn && j < 16u && lm_ptr_ok(va); j++)
                    nrec = lm_shader(MEM32(va + 0x28u * j), count, recs,
                                     nrec);
            }
        }
        if (sp + 2 <= (int)(sizeof s_stack / sizeof s_stack[0])) {
            s_stack[sp++] = MEM32(nd + 0x18u);
            s_stack[sp++] = MEM32(nd + 0x14u);
        }
    }
    for (i = 0; i < nrec; i++) {
        uint32_t rec = MEM32(table + 4u * recs[i]);
        if (lm_ptr_ok(rec))
            lm_add_record(rec);
    }
    if (lm_logging())
        fprintf(stderr, "[LIGHTMAP] level 0x%08X (id 0x%02X): %d nodes, %d"
                " shader nodes, %d light maps of %u textures, %d pictures\n",
                sg, MEM8(0x007FA1F8u), nodes, shaders, nrec, count, s_lm_n);
    return 1;
}

#ifndef _WIN32
/* POSIX has no __try: the same guarded calls through the toolkit's
 * xbox_seh_try (platform/veh_posix.c). */
typedef struct { uint32_t sg, count, table; } lm_walk_args;
static int lm_walk_tramp(void *a)
{
    lm_walk_args *w = (lm_walk_args *)a;
    return lm_walk(w->sg, w->count, w->table);
}
static int lm_add_record_tramp(void *a)
{
    lm_add_record(*(uint32_t *)a);
    return 0;
}
#endif

static void lm_rebuild(uint32_t sg, uint32_t count, uint32_t table)
{
    int ok = 0;
#ifdef _WIN32
    __try {
        ok = lm_walk(sg, count, table);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
    }
#else
    {
        lm_walk_args w = { sg, count, table };
        if (xbox_seh_try(lm_walk_tramp, &w, &ok))
            ok = 0;
    }
#endif
    if (!ok) {
        s_lm_n = 0;
        s_anim_n = 0;
        if (lm_logging())
            fprintf(stderr, "[LIGHTMAP] level 0x%08X: graph not readable"
                    " yet\n", sg);
    }
    /* The characters' maps seen in the last level are forgotten. */
    s_ch_n = 0;
    s_ch_last = 0;
}

/* The characters' light map record ch: its pictures, once. */
static void lm_character(uint32_t ch)
{
    int i, first = s_lm_n;
    s_ch_last = ch;
    if (!lm_ptr_ok(ch))
        return;
    for (i = 0; i < s_ch_n; i++)
        if (s_ch_seen[i] == ch)
            return;
    if (s_ch_n < (int)(sizeof s_ch_seen / sizeof s_ch_seen[0]))
        s_ch_seen[s_ch_n++] = ch;
#ifdef _WIN32
    __try {
        lm_add_record(ch);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
#else
    if (xbox_seh_try(lm_add_record_tramp, &ch, NULL))
        return;
#endif
    for (i = first; i < s_lm_n; i++)
        s_lm_char[i] = 1;
    if (lm_logging())
        fprintf(stderr, "[LIGHTMAP] characters' light map 0x%08X: fmt %02X"
                " %ux%u, %d pictures now\n", ch, MEM32(ch) & 0xFFu,
                MEM32(ch + 0x0Cu) & 0xFFFFu, MEM32(ch + 0x0Cu) >> 16,
                s_lm_n);
}

/* A draw shows picture pic (at address addr) of animated light map a, at
 * the game's clock. 1: *prev, *share = the picture before and how much of
 * it is still to be seen. Any number of draws and views a frame ask with
 * the same clock and get the same answer. */
static int lm_anim_step(LmAnim *a, int pic, uint32_t addr, float clock,
                        uint32_t *prev, float *share)
{
    float k;

    if (!(clock >= 0.0f))
        return 0;                       /* no clock sent yet */
    if (a->cur < 0 || clock < a->seen) {
        /* The first draw, or the clock started again: nothing known about
         * when this picture came up. */
        a->cur = pic;
        a->cur_at = addr;
        a->prev = -1;
        a->at = -1.0f;
        a->seen = clock;
        return 0;
    }
    if (pic != a->cur) {
        int d = pic > a->cur ? pic - a->cur : a->cur - pic;
        int next = d == 1 || d == a->n - 1;
        float stood = a->at >= 0.0f ? clock - a->at : -1.0f;

        if (clock == a->seen)
            return 0;                   /* the same frame, a draw recorded
                                         * with another picture: as it is */
        if (next && stood > 0.0f && stood <= LM_STILL && a->step > 0.0f
            && stood >= 0.4f * a->step && stood <= 2.5f * a->step) {
            /* On the beat: the change came one step after the last one,
             * somewhere between the last frame and this one. */
            float b = a->begin + a->step;
            a->begin = b < a->seen ? a->seen : b > clock ? clock : b;
            a->step += (stood - a->step)
                       / (a->even < 7 ? (float)(a->even + 1) : 8.0f);
            if (a->even < 1000)
                a->even++;
        } else {
            a->begin = clock;
            if (next && stood > 0.0f && stood <= LM_STILL) {
                a->step = stood;        /* the first, or another pace */
                a->even = 1;
            }
        }
        a->prev = next && a->even >= LM_EVEN && stood <= LM_STILL ? a->cur
                                                                  : -1;
        a->prev_at = a->cur_at;
        a->cur = pic;
        a->cur_at = addr;
        a->at = clock;
    }
    a->seen = clock;
    if (a->prev < 0)
        return 0;
    k = (clock - a->begin) / a->step;
    if (!(k < 1.0f))
        return 0;                       /* the present one alone */
    *prev = a->prev_at;
    *share = k > 0.0f ? 1.0f - k : 1.0f;
    return 1;
}

/* The toolkit's question for one stage's texture (executor thread). */
static int lm_ask(uint32_t addr, uint32_t format, uint32_t w, uint32_t h,
                  float clock, uint32_t *prev, float *share)
{
    uint32_t sg = MEM32(LEVEL_SCENEGRAPH), count = 0, table = 0;
    uint32_t ch = MEM32(CHAR_LIGHTMAP);
    int i;

    (void)format;
    (void)w;
    (void)h;
    if (lm_ptr_ok(sg)) {
        count = MEM32(sg + 0x34u);
        table = MEM32(sg + 0x38u);
        if (count > 4096u)
            count = 0;
    } else {
        sg = 0;
    }
    if (sg != s_key[0] || count != s_key[1] || table != s_key[2]) {
        s_key[0] = sg;
        s_key[1] = count;
        s_key[2] = table;
        s_rescan_at = sg ? GetTickCount64() + RESCAN_MS : 0;
        if (sg)
            lm_rebuild(sg, count, table);
        else
            s_lm_n = s_anim_n = 0;
    } else if (s_rescan_at && GetTickCount64() >= s_rescan_at) {
        s_rescan_at = 0;
        lm_rebuild(sg, count, table);
    }
    if (ch != s_ch_last)
        lm_character(ch);
    for (i = 0; i < s_lm_n; i++)
        if (s_lm[i] == (addr & 0x03FFFFFFu)) {
            if (s_lm_anim[i] >= 0 && s_smooth && s_glide)
                lm_anim_step(&s_anim[s_lm_anim[i]], s_lm_pic[i], addr, clock,
                             prev, share);
            return LM_IS | (s_smooth ? LM_SMOOTH : 0)
                   | (s_lm_char[i] ? LM_CHARACTERS : 0);
        }
    return 0;
}

/* Game thread (recomp_manual.c, sub_002A5AA0): nothing is sent in a level
 * without such a light map, or with the glide off. */
int lightmaps_clock_mark(uint32_t *bits)
{
    if (!s_anim_n || !s_smooth || !s_glide)
        return 0;
    *bits = MEM32(0x007F9F4Cu);         /* the game's clock, float s */
    return 1;
}

void conker_SetLightmapGlide(int on)
{
    s_glide = on != 0;
}

int conker_GetLightmapGlide(void)
{
    return s_glide;
}

int lightmaps_describe(int i, char *buf, size_t n)
{
    const LmAnim *a;

    if (i < 0 || i >= s_anim_n)
        return 0;
    a = &s_anim[i];
    if (a->cur < 0)
        snprintf(buf, n, "animated light map %d: %d pictures, not drawn yet",
                 i, a->n);
    else
        snprintf(buf, n, "animated light map %d: picture %d of 0-%d, %.0f ms a"
                 " picture, %s", i, a->cur, a->n - 1, a->step * 1000.0f,
                 !s_smooth || !s_glide ? "no glide (off)"
                 : a->prev < 0 ? "no glide (not even, or just begun)"
                 : a->cur == a->prev + 1 || (a->cur == 0 && a->prev != 1)
                   ? "gliding up" : "gliding down");
    return 1;
}

/* The question is asked only while one of the settings needs it: with
 * smoothing off and the depth at 100 % nothing here runs. */
static void lm_install(void)
{
    float d = s_depth == 100.0f ? 1.0f
                                : powf(2.0f, (s_depth - 100.0f) / 100.0f);
    xbox_SetLightmapDepth(d);
    xbox_SetLightmaps(s_smooth || s_depth != 100.0f ? lm_ask : NULL);
}

/* The F2 menu's choice, at once: 1 = smooth light maps, 0 = bilinear. */
void conker_SetSmoothLightmaps(int on)
{
    s_smooth = on != 0;
    lm_install();
    fprintf(stderr, "[LIGHTMAP] light maps read %s\n",
            on ? "smoothly (B-spline)" : "bilinear (original)");
}

int conker_GetSmoothLightmaps(void)
{
    return s_smooth;
}

/* F2's slider and the console's shadows depth, at once: whole percent. */
void conker_SetWorldShadowDepth(float pct)
{
    if (!(pct >= 0.0f))
        pct = 0.0f;
    if (pct > 200.0f)
        pct = 200.0f;
    s_depth = floorf(pct + 0.5f);
    lm_install();
}

float conker_GetWorldShadowDepth(void)
{
    return s_depth;
}

/* At start-up, from RECOMP_SMOOTH_LIGHTMAPS (settings.ini's
 * smooth_world_shadows; unset = on) and RECOMP_WORLD_SHADOW_DEPTH
 * (world_shadow_depth; unset = 100). */
void lightmaps_init(void)
{
    const char *e = getenv("RECOMP_SMOOTH_LIGHTMAPS");
    const char *d = getenv("RECOMP_WORLD_SHADOW_DEPTH");
    const char *b = getenv("RECOMP_LIGHTMAP_BLEND");
    s_glide = !(b && b[0] == '0');
    if (d && *d)
        conker_SetWorldShadowDepth((float)atof(d));
    conker_SetSmoothLightmaps(!(e && e[0] == '0'));
}
