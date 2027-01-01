/* Free for All and Gun Game: doors for everybody, no force fields (open_fields.h).
 *
 * The user (2026-12-15): "some of the spawns are in the original team bases. This prevents doors from opening for you ...
 * Can you make it so doors will work for all players, regardless of team. Could we possibly also remove all force fields
 * (they can normally be disabled by hacking.) If we are able to disable to force fields for free for all/gun game, we can
 * restore the 2 Spamono spawns we disabled."
 *
 * What they are (research: _work\ffa_research\doors_fields_20261215.md, conker-notes 2026-12-15):
 * - A door (object type 0x3B, only on A Bridge Too Narrow: 12) opens when a character of its team stands near; the host
 *   decides. A door of team 2 (neutral) opens for everybody: the record's team +0x42, as the level's objects are made.
 * - A force field is no object: parts of the level's model, shown and hidden by the level's script from a hackable's
 *   team (command 51, by name), with collision triangles whose surface flags stop one side (0x40000 SHC, 0x80000 Tediz)
 *   and every shot (0x100000). On all 8 maps the surfaces whose flags end in byte 0x15 are the fields' and nothing
 *   else's: their flags read 0 (nothing tests a triangle without flags). The "neutral" variants, shut for both sides,
 *   share their surfaces with ordinary invisible walls: their parts stay hidden instead. On the Bridge each variant of
 *   a hack room's or passage's part holds the room's walls too, so one always stays up.
 * - The bots' route links through them carry flags (2 closed to SHC, 4 to Tediz; command 77 changes them): 0.
 * - The pictures: the fields with a part of their own go with it; the two at Spamono's base cores have none, their own
 *   textures are cleared (clear_texture); the Bridge's rooms and passages draw theirs inside the walls' part
 *   (hide_planes).
 * Each machine does this for its own players, shots and bots; nothing goes over the network. The level's own values come
 * back when a match without our modes loads it again from memory. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "open_fields.h"

#define LEVEL_NOW    0x007FA1F8u
#define HITS_RES     0x0076FE14u        /* -> the level's collision resource: +0x10 its object */
#define SCENE        0x0076FE00u        /* -> the level's scene graph: +8 root, +0x34 textures, +0x38 their records */
#define PARTS        0x0076FE08u        /* -> the level's part bits: +0xC (MSB first) */
#define NODE_REG     0x00822670u        /* the node types, 0x54 bytes each */
#define ROUTES       0x0084B0E0u
#define NROUTES      0x0084B0E4u
#define LV_BRIDGE    0x4Eu
#define LV_SPAMONO   0x51u
#define MAX_KEPT     256
#define MAX_NODES    1024

static struct { uint32_t at, was; } s_kept[MAX_KEPT];   /* the surfaces' flags as loaded */
static int s_nkept;
static uint32_t s_kept_table, s_kept_level;
static uint8_t s_link[MAX_NODES][8];    /* the links' flags as the level had them, + 1 (0 = not changed) */
static uint32_t s_link_table;
static struct { uint32_t at, was; } s_node[32];         /* picture nodes turned to a hidden part */
static int s_nnode;
static uint32_t s_node_level;
static uint32_t s_pic_scene;            /* the scene whose pictures are done (0: the next frame does them) */

static int ptr_ok(uint32_t p)
{
    return p >= 0x10000u && p < 0x84000000u && !(p & 3u);
}

static int field_level(void)
{
    const uint32_t lv = MEM32(LEVEL_NOW);
    return lv >= 0x4Bu && lv <= 0x52u;
}

/* ---- the collision ---------------------------------------------------------------------------- */

static void surfaces(int on)
{
    uint32_t res = MEM32(HITS_RES), obj, tab;
    int n, stride, i, done = 0;
    if (!field_level() || !ptr_ok(res) || !ptr_ok(obj = MEM32(res + 0x10u)) || !ptr_ok(tab = MEM32(obj + 4u)))
        return;
    stride = MEM16(obj + 8u);
    n = MEM16(obj + 0xAu);
    if (stride < 4 || stride > 64 || n > 4096)
        return;
    if (!on) {
        if (s_nkept && s_kept_table == tab && s_kept_level == MEM32(LEVEL_NOW)) {
            for (i = 0; i < s_nkept; i++)
                if (MEM32(s_kept[i].at) == 0u)
                    MEM32(s_kept[i].at) = s_kept[i].was;
            fprintf(stderr, "[FIELDS] %d force field surfaces as the level has them again\n", s_nkept);
        }
        s_nkept = 0;
        return;
    }
    if (s_kept_table != tab || s_kept_level != MEM32(LEVEL_NOW))
        s_nkept = 0;
    s_kept_level = MEM32(LEVEL_NOW);
    for (i = 0; i < n; i++) {
        const uint32_t at = tab + (uint32_t)(stride * i), f = MEM32(at);
        if ((f & 0xFFu) != 0x15u || s_nkept >= MAX_KEPT)
            continue;
        {
            int k;
            for (k = 0; k < s_nkept && s_kept[k].at != at; k++)
                ;                       /* the level loaded again at the same place */
            s_kept[k].at = at;
            s_kept[k].was = f;
            if (k == s_nkept)
                s_nkept++;
        }
        MEM32(at) = 0;
        done++;
    }
    s_kept_table = tab;
    if (done)
        fprintf(stderr, "[FIELDS] level %02X: %d force field surfaces of %d opened\n", MEM32(LEVEL_NOW), done, n);
}

int open_fields_surface(uint32_t at)
{
    int i;
    if ((MEM32(at) & 0xFFu) == 0x15u)
        return 1;
    for (i = 0; i < s_nkept; i++)
        if (s_kept[i].at == at)
            return 1;
    return 0;
}

void open_fields_objects(int on)
{
    surfaces(on);
    s_pic_scene = 0;
}

void open_fields_object(uint32_t rec)
{
    static int said;
    if (!ptr_ok(rec) || MEM32(rec + 0xCu) != 0x3Bu || MEM8(rec + 0x42u) == 2u)
        return;
    if (said++ < 2)
        fprintf(stderr, "[FIELDS] a door of team %u opens for both sides\n", MEM8(rec + 0x42u));
    MEM8(rec + 0x42u) = 2;
}

/* ---- the level script's commands -------------------------------------------------------------- */

/* Command 51 (a part by name): what it should be, 0 shown, 1 hidden, -1 not a force field's. */
static int part_wanted(const char *nm)
{
    if (strstr(nm, "ForceFieldOff"))
        return 0;                       /* the Bridge's domes: the "off" look */
    if (strstr(nm, "_PART_SquirrelForcefields") || strstr(nm, "_PART_TedizForcefields"))
        return 1;
    if (strstr(nm, "forceFieldSHCPass"))
        return 0;                       /* the Bridge's rooms and passages: one variant, it holds the walls */
    if (strstr(nm, "forceFieldTedizPass") || strstr(nm, "forceFieldAllPass"))
        return 1;
    if (strstr(nm, "_airlock") && strstr(nm, "forcefield"))
        return 1;                       /* Spamono's airlocks: none of the three variants (the tunnel's walls stay) */
    if (strstr(nm, "squirrelforcefield") || strstr(nm, "teddyforcefield"))
        return 1;                       /* Three Towers: the field alone */
    return -1;
}

static void guest_name(uint32_t p, char *out, int n)
{
    int i = 0;
    if (p >= 0x10000u && p < 0x84000000u)
        for (; i + 1 < n && MEM8(p + (uint32_t)i); i++)
            out[i] = (char)MEM8(p + (uint32_t)i);
    out[i] = 0;
}

static int s_scripted;                  /* lines said on this level */

uint32_t open_fields_cmd_begin(uint32_t cmd, uint32_t args, int on)
{
    uint32_t was;
    if (!on || !field_level() || !ptr_ok(args))
        return 0;
    if (cmd == 51u) {
        char nm[80];
        int want;
        guest_name(args + 0x10u, nm, sizeof nm);
        want = part_wanted(nm);
        if (want < 0) {                 /* the argument may be a pointer to the name */
            guest_name(MEM32(args + 0x10u), nm, sizeof nm);
            want = part_wanted(nm);
        }
        if (want < 0)
            return 0;
        was = MEM32(args + 8u);
        if (s_scripted < 40 && (was != 0u) != (want != 0)) {
            s_scripted++;
            fprintf(stderr, "[FIELDS] the level script's %s of %.60s: %s instead\n", was ? "hiding" : "showing", nm,
                    want ? "hidden" : "shown");
        }
        MEM32(args + 8u) = (uint32_t)want;
        return 0x80000000u | (was & 0xFFu);
    }
    if (cmd == 77u) {
        was = MEM32(args + 0x10u);
        MEM32(args + 0x10u) = 0;
        return 0x40000000u | (was & 0xFFu);
    }
    return 0;
}

void open_fields_cmd_end(uint32_t token, uint32_t args)
{
    if (token & 0x80000000u)
        MEM32(args + 8u) = token & 0xFFu;
    else if (token & 0x40000000u)
        MEM32(args + 0x10u) = token & 0xFFu;
}

/* ---- the bots' routes -------------------------------------------------------------------------- */

void open_fields_routes(int on)
{
    const uint32_t tab = MEM32(ROUTES), lv = MEM32(LEVEL_NOW);
    int n = (int16_t)MEM16(NROUTES), i, k, done = 0;
    if (tab != s_link_table) {
        memset(s_link, 0, sizeof s_link);
        s_link_table = tab;
    }
    if (!on || (lv != LV_BRIDGE && lv != LV_SPAMONO) || !ptr_ok(tab) || n <= 0)
        return;
    if (n > MAX_NODES)
        n = MAX_NODES;
    for (i = 0; i < n; i++)
        for (k = 0; k < 8; k++) {
            const uint32_t at = tab + 0x38u * (uint32_t)i + 0x14u + 4u * (uint32_t)k;
            const uint16_t f = MEM16(at);
            if (MEM16(at - 2u) == 0xFFFFu || !(f & 6u) || f > 0xFEu)
                continue;
            if (!s_link[i][k])
                s_link[i][k] = (uint8_t)(f + 1u);
            MEM16(at) = (uint16_t)(f & ~6u);
            done++;
        }
    if (done)
        fprintf(stderr, "[FIELDS] %d links of the bots' routes opened\n", done);
}

uint16_t open_fields_link_was(int node, int link, uint16_t now)
{
    if (node < 0 || node >= MAX_NODES || link < 0 || link > 7 || MEM32(ROUTES) != s_link_table || !s_link[node][link])
        return now;
    return (uint16_t)(s_link[node][link] - 1u);
}

/* ---- the pictures ----------------------------------------------------------------------------- */

static int shader_has(uint32_t sh, const char *param, uint32_t *tex)
{
    uint32_t slots, nslots, params, np, i;
    if (!ptr_ok(sh))
        return 0;
    slots = MEM32(sh + 8u);
    nslots = MEM32(sh + 0xCu);
    params = MEM32(sh + 0x28u);
    np = MEM32(sh + 0x2Cu);
    if (!ptr_ok(slots) || !ptr_ok(params) || nslots > 8u || np > 256u)
        return 0;
    for (i = 0; i < np; i++) {
        char nm[80];
        const uint32_t e = params + 16u * i, slot = MEM32(e + 8u);
        guest_name(MEM32(e), nm, sizeof nm);
        if (strcmp(nm, param))
            continue;
        if (tex)
            *tex = slot < nslots ? MEM32(slots + 0x2Cu * slot) : 0xFFFFFFFFu;
        return 1;
    }
    return 0;
}

static uint32_t s_stack[4096];

/* Every shader node of the scene with the parameter `param`: fn(node, texture index). */
static int walk(uint32_t scene, const char *param, void (*fn)(uint32_t node, uint32_t tex, void *arg), void *arg)
{
    const uint32_t reg = MEM32(NODE_REG);
    int sp = 0, nodes = 0, hits = 0;
    if (!ptr_ok(scene) || !ptr_ok(reg))
        return 0;
    s_stack[sp++] = MEM32(scene + 8u);
    while (sp > 0 && nodes < 100000) {
        const uint32_t nd = s_stack[--sp];
        uint32_t t, ti, tex = 0xFFFFFFFFu;
        if (!ptr_ok(nd))
            continue;
        nodes++;
        t = MEM32(nd + 0x10u);
        ti = t >= reg && (t - reg) % 0x54u == 0u ? (t - reg) / 0x54u : 0xFFFFFFFFu;
        if ((ti == 10u || ti == 11u) && shader_has(MEM32(nd + 0x30u), param, &tex)) {
            hits++;
            fn(nd, tex, arg);
        }
        if (sp + 2 <= (int)(sizeof s_stack / sizeof s_stack[0])) {
            s_stack[sp++] = MEM32(nd + 0x18u);
            s_stack[sp++] = MEM32(nd + 0x14u);
        }
    }
    return hits;
}

/* Spamono's fields, the two at the base cores' doors in no part of their own: the pictures only they use, made
 * invisible (the shaders' "transparency" is Maya's: white = clear): the field's plane, the glow round its edge, the
 * circuit lines on its frame. */
static const struct { const char *param; uint32_t lo, hi; } k_clear[] = {
    { "transparencyforce_field_file323", 0xFFFFFFFFu, 0x00000000u },    /* DXT1 blocks: white */
    { "transparencyfile372", 0xFFFFFFFFu, 0xFFFFFFFFu },                /* 8-bit grey: white */
    { "colourfile787", 0, 0 }, { "colourfile788", 0, 0 }, { "colourfile789", 0, 0 },    /* DXT3 / DXT5: no alpha */
};

typedef struct { int which, done; uint32_t last; } ClearArg;

static void clear_texture(uint32_t node, uint32_t tex, void *arg)
{
    ClearArg *a = (ClearArg *)arg;
    const uint32_t scene = MEM32(SCENE), count = MEM32(scene + 0x34u), table = MEM32(scene + 0x38u);
    uint32_t rec, data, fmt, w, h, size = 0, i, l;
    (void)node;
    if (tex >= count || !ptr_ok(table) || !ptr_ok(rec = MEM32(table + 4u * tex)) || a->last == rec)
        return;
    a->last = rec;
    fmt = MEM32(rec);                   /* the record: +0 the format, +0xC height << 16 | width, +0x14 the data, +0x18
                                           the levels */
    w = MEM16(rec + 0xCu);
    h = MEM16(rec + 0xEu);
    data = MEM32(rec + 0x14u);
    if ((fmt != 0xCu && fmt != 0xEu && fmt != 0xFu && fmt != 0u) || w < 4u || w > 1024u || h < 4u || h > 1024u
        || data < 0x80000000u || data >= 0x84000000u || (data & 3u))
        return;
    for (l = 0; l < MEM32(rec + 0x18u) && l < 11u; l++) {
        const uint32_t lw = w >> l ? w >> l : 1u, lh = h >> l ? h >> l : 1u;
        size += fmt == 0u ? lw * lh : ((lw + 3u) / 4u) * ((lh + 3u) / 4u) * (fmt == 0xCu ? 8u : 16u);
    }
    size &= ~7u;
    for (i = 0; i < size; i += 8u) {
        MEM32(data + i) = k_clear[a->which].lo;
        MEM32(data + i + 4u) = k_clear[a->which].hi;
    }
    a->done++;
}

/* The bit of the level's part `name` in its part bits, -1 none (the script's command 51 finds it the same way). */
static int part_bit(uint32_t scene, const char *name)
{
    const uint32_t t = MEM32(scene + 0x14u);
    uint32_t e, n, i;
    if (!ptr_ok(t) || (n = MEM32(t)) > 256u || !ptr_ok(e = MEM32(t + 4u)))
        return -1;
    for (i = 0; i < n; i++) {
        char nm[80];
        guest_name(MEM32(e + 20u * i), nm, sizeof nm);
        if (strstr(nm, name))
            return (int)MEM32(e + 20u * i + 8u);
    }
    return -1;
}

/* The Bridge's hack rooms and passages: each variant's plane is an ndVisibility node (type 7, +0x38 its part's bit) right
 * under the shader node that draws the field, the walls elsewhere with the same bit: the planes go with the SHC base's
 * dome, which stays hidden. */
static void hide_planes(uint32_t node, uint32_t tex, void *arg)
{
    const uint32_t bit = *(const uint32_t *)arg, reg = MEM32(NODE_REG);
    uint32_t k = MEM32(node + 0x14u);
    int i;
    (void)tex;
    for (i = 0; i < 32 && ptr_ok(k); i++, k = MEM32(k + 0x18u)) {
        if (MEM32(k + 0x10u) != reg + 7u * 0x54u || MEM32(k + 0x38u) == bit || s_nnode >= 32)
            continue;
        s_node[s_nnode].at = k + 0x38u;
        s_node[s_nnode++].was = MEM32(k + 0x38u);
        MEM32(k + 0x38u) = bit;
    }
}

void open_fields_frame(int on)
{
    const uint32_t scene = MEM32(SCENE), lv = MEM32(LEVEL_NOW);

    if (!field_level() || !ptr_ok(scene) || s_pic_scene == scene)
        return;
    s_pic_scene = scene;
    s_scripted = 0;
    if (!on) {                          /* the same level, not loaded anew: its planes back (nothing else writes them) */
        const int bit = s_nnode && s_node_level == lv ? part_bit(scene, "_PART_SquirrelForcefields") : -1;
        int i;
        for (i = 0; bit >= 0 && i < s_nnode; i++)
            if (MEM32(s_node[i].at) == (uint32_t)bit)
                MEM32(s_node[i].at) = s_node[i].was;
        s_nnode = 0;
        return;
    }
    if (lv == LV_BRIDGE) {
        uint32_t bit = (uint32_t)part_bit(scene, "_PART_SquirrelForcefields");
        s_nnode = 0;
        s_node_level = lv;
        if (bit != 0xFFFFFFFFu) {
            const int hits = walk(scene, "colourflagBeamOuterGlow_tga", hide_planes, &bit);
            fprintf(stderr, "[FIELDS] the Bridge: %d planes of %d shaders hidden\n", s_nnode, hits);
        }
    }
    if (lv == LV_SPAMONO) {
        ClearArg a;
        int i;
        a.done = 0;
        for (i = 0; i < (int)(sizeof k_clear / sizeof k_clear[0]); i++) {
            a.which = i;
            a.last = 0;
            (void)walk(scene, k_clear[i].param, clear_texture, &a);
        }
        fprintf(stderr, "[FIELDS] Spamono: %d pictures of the force fields cleared\n", a.done);
    }
}
