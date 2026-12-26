/*
 * The 3D context pads (to-do 464): a pad whose B is a 3D shape gets another
 * shape in its place: the one for the player's context bind
 * (context_pad.c), read from the folder RECOMP_PADS_DIR names
 * (<dir>/<pad>/<NAME>/shape*.pad3, under.pad3 and tex/, as the pads
 * project's finished\ has them; off without it), and changed while a level
 * is loaded when the bind or the device used last changes. The test switch
 * RECOMP_PAD3D names shape files instead (';' between them;
 * scripts/test/graphics/pad3d/make_shape.py writes one per pad): those stay,
 * whatever the bind.
 *
 * A pad's model draws its B inside one triangle strip of its recorded
 * pushbuffer: with a plate round it (BarnOutside's plunger), alone (the
 * Harbour's button) or as a plate with the B cut into it (TankFactory's
 * bridges); docs/research/button-prompts.md, "The 3D pads' probe". When
 * that recording is about to run (RunPushBuffer), the strip's BEGIN becomes
 * a JUMP to a block of ours in contiguous memory, as the fire imp's back
 * does (imp_fix): the block draws the strip's kept run (BarnOutside's plate;
 * none for the others) from the model's own vertices, points the vertex
 * arrays at the shape's own vertices, draws the shape as a triangle list
 * and jumps back past the strip's END. The next draw sets its own arrays.
 * The model is found by its recording's size and the strip's indices, so it
 * is patched again whenever a level loads it anew; models that share both
 * (the three bridges) each get a command block, the vertices are shared.
 *
 * The shape file (little endian): 11 dwords (magic "PAD3", the recording's
 * size, the strip's BEGIN and END offsets, its index count and FNV-1a hash,
 * the kept run's first index and count, vertices, list indices, channels 4
 * or 5), then the vertex channels in the model's own formats and array
 * order (position 3 x int16, normal packed, colour, tex0 and, with 5, tex1:
 * 2 x int16 each) and the 16-bit indices.
 *
 * A letter that lies in many runs all through its strip (DogFishNursery's
 * floating platform) has no run to keep: its file ("PAD4": 10 dwords, the
 * same without the kept run and with a count of vertex ranges, then that
 * many first / count pairs) names the letter's vertices instead, and the
 * strip is drawn whole with each of them turned into the kept index before
 * it, which leaves the letter's triangles without area.
 *
 * A PAD4 file whose channel count has 0x200 set holds, after the vertex
 * ranges, a count and that many (model vertex, colour) pairs: the strip is
 * then drawn with the model's colours copied into memory of ours and those
 * vertices recoloured (the Harbour button's mound: four vertices at the edge
 * of the B's hole carry the B's shadow). So a piece under a letter needs no
 * copy of the game's geometry in a file: the model draws itself, minus the
 * dropped vertices, and the file holds only what fills the hole.
 *
 * A piece of a level's own geometry (the Harbour's floor pad) is a strip in
 * the level's one big recording: its vertex arrays are set far before it,
 * and its positions are whole units, too coarse for letters. A PAD4 file
 * whose channel count has 0x100 set holds its positions as three floats;
 * the block then gives array 0 the float format for the shape's draw and
 * the recording's own format back after it.
 *
 * Another name (follow): every strip of ours gets its BEGIN back, the new
 * name's files are read and their pictures put above the texture packs
 * (tex_packs_pads), and the recordings are patched anew as they run. The
 * executor may still be inside a block of the old name, so its memory is
 * freed only at the change after, never sooner than PAD3D_SETTLE_MS later.
 *
 * The nine picture-only pads (the B is paint: the Training Level, the
 * Windmill, the barn's inside and arena, Cog Land, the Poo boss, Bronto
 * Cavern, the Haunted House, the Canyon's raft) follow the same name: each
 * is one picture, <dir>/<pad>/whole/<NAME>.png, handed to the toolkit as a
 * single file for the game's picture's hash (tex_replace_set_files, above
 * every pack). Cog Land's picture is shown flipped on its beam and half
 * flipped on Poo Cabin's trap doors, so it has a version for each
 * (CogLand, CogLandDoors) and the level loaded says which.
 *
 * The form that ships (RECOMP_PADS_PACK=<dir>, scripts/make_pad_pack.py;
 * the user's patch idea, 2026-12-22) holds nothing of the game's pictures:
 * <dir>/<pad>/patch.png (our empty pad where the B was, see-through
 * elsewhere) and <dir>/<pad>/<NAME>.png (the letter and its shadow) go
 * over the player's own picture as layers (tex_replace_set_layers); Cog
 * Land's pictures are the letter itself and replace the game's. The six
 * 3D pads are there too: <dir>/<pad>/<NAME>/shape*.pad3 (a file every name
 * shares once, <dir>/<pad>/<file>) and, for each picture a pad changes,
 * <dir>/<pad>/<HASH>_patch.png and <dir>/<pad>/<NAME>/<HASH>.png as layers
 * (k_tex3d). With it set everything comes from there, nothing from
 * RECOMP_PADS_DIR.
 *
 * What the player gets is that folder as one package, <textures>/pads.berri
 * (berri_pack.c; scripts/make_berri.py; a download, full colour or 256
 * colours): the pictures under its textures/, the shape files under its
 * shapes/. Every file here is read through berri_slurp / berri_has, which
 * take a path into a package as well as one on the disk, so
 * RECOMP_PADS_PACK may name a loose folder or a .berri file.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <windows.h>
#include <intrin.h>     /* _WriteBarrier (native Linux: src/compat/posix's) */

#include "recomp_types.h"
#include "pad3d.h"
#include "context_pad.h"
#include "tex_packs.h"
#include "berri_pack.h"
#include "warp.h"               /* conker_WarpLevelName */
#include "debug_tools.h"        /* conker_Level */

extern void tex_replace_set_files(const uint64_t *hashes, const char *const *paths, int n);     /* the toolkit's tex_replace.h */
extern void tex_replace_set_layers(const uint64_t *hashes, const char *const *paths, int n);
extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);
extern int xbox_ContiguousFree(uint32_t addr);

#define PAD3D_MAGIC     0x33444150u     /* "PAD3" */
#define PAD3D_MAGIC4    0x34444150u     /* "PAD4": vertex ranges dropped, no kept run */
#define PAD3D_DROPS     16u
#define PAD3D_RECS      16u             /* PAD4: model vertices recoloured */
#define PAD3D_MAX_STRIP 4096u
#define PAD3D_MAX_VERTS 8192u
#define PAD3D_MAX_IDX   32768u
#define PAD3D_SHAPES    16              /* a name's files over all six pads: 9 */
#define PAD3D_SLOTS     4               /* recordings patched at a time per shape */
#define PAD3D_CHECK_MS  100u            /* the bind is looked at this often */
#define PAD3D_SETTLE_MS 1500u           /* between two changes of name */

typedef struct {
    uint32_t magic, pb_size, begin, end, strip_n, strip_hash, keep_first, keep_n, nv, ni, nch;
} Head;

typedef struct {
    Head h;
    uint32_t ndrop, drop[PAD3D_DROPS][2];   /* PAD4: the letter's vertices, first and count */
    int fpos;                               /* PAD4: positions are 3 floats, not 3 int16 */
    uint32_t nrec, rec[PAD3D_RECS][2];      /* PAD4: model vertices recoloured (vertex, colour) */
    uint32_t cols[PAD3D_SLOTS];             /* the model's colours with those changed, one copy per recording */
    size_t head_bytes;
    uint8_t *file;              /* the channels and indices, after the header */
    uint32_t verts;             /* the vertex channels in contiguous memory */
    uint32_t cmd_bytes;
    uint32_t block[PAD3D_SLOTS], start[PAD3D_SLOTS];    /* a command block and the strip start it serves */
    uint32_t next;
} Shape;

static Shape s_shape[PAD3D_SHAPES];
static int s_shapes = -1;       /* -1 not looked at */

/* Following the bind (RECOMP_PADS_DIR): the folder, the name shown now ("" the game's own B) and
 * the last name's memory, freed at the next change. */
static char s_dir[600];
static char s_pack[600];        /* RECOMP_PADS_PACK: the form that ships, its pictures' folder */
static char s_pack_shapes[600]; /* and its shape files' (the same folder when loose, shapes/ in a package) */
static char s_name[2][16];      /* [1]: the pads that give a weapon to aim (Modern shows Aim's key on them) */
static uint32_t s_gone[PAD3D_SHAPES * (2 * PAD3D_SLOTS + 1)];
static int s_gones;
static const char *const k_pads[] = { "BarnOutside", "DogFishNursery", "HarbourButton", "HarbourFloor",
                                      "TankFactory", "WarBoss" };
/* 1 = the pad gives a weapon to aim (the user 2026-12-26: "Show the hold to aim bind's context pad art for modern"): the
 * Harbour's button the flaming slingshot, the War Boss' the bazooka; the Harbour's floor pad is the door to knock on. */
static const char k_pads_aim[] = { 0, 0, 1, 0, 0, 1 };
/* The picture-only pads: one picture each, <folder>/whole/<NAME>.png for the game's picture of that hash
 * (docs/research/button-prompts.md, "The B pads"). Cog Land's picture is shown one way on its beam and another on
 * Poo Cabin's trap doors (one hash): Poo Cabin takes the doors' version. */
static const struct {
    uint64_t hash;
    const char *folder, *in_poo_cabin;
    char aim[2];                                            /* gives a weapon to aim: anywhere, in Poo Cabin */
} k_flat[] = {
    { 0xD9193E4528542469ull, "TrainingLevel", NULL, { 0, 0 } },
    { 0x693581EE7CFC3820ull, "Windmill", NULL, { 0, 0 } },  /* the plunger; also at night and exploded */
    { 0xE1AD54509238239Eull, "BarnInside", NULL, { 1, 0 } },/* the knives; in Poo Cabin the vitamins */
    { 0xE3016B37FAE18FADull, "BarnArena", NULL, { 1, 1 } }, /* the knives */
    { 0x15F02BED87BEAA63ull, "CogLand", "CogLandDoors", { 0, 0 } },
    { 0x85E07C2246562E30ull, "PooBoss", NULL, { 1, 1 } },   /* the toilet paper */
    { 0xFD796E75A5B1E20Cull, "BrontoCavern", NULL, { 1, 1 } },      /* the slingshot */
    { 0x1B84EB7FEE95D8F2ull, "HauntedHouse", NULL, { 1, 1 } },      /* the crossbow */
    { 0x1C153A7A2934302Aull, "Canyon", NULL, { 1, 1 } },    /* the bazooka */
};
#define PAD3D_FLATS (sizeof k_flat / sizeof k_flat[0])
/* The pictures the 3D pads change (the form that ships: layers over the game's own). */
static const struct {
    const char *pad;
    uint64_t hash;
} k_tex3d[] = {
    { "BarnOutside", 0x1DA8DF4A48343AF8ull }, { "BarnOutside", 0xB90EDD2B24D17739ull }, { "BarnOutside", 0xE2DCAAD0E628A109ull },
    { "DogFishNursery", 0x1FA1FB9095121466ull },
    { "HarbourButton", 0xA291ED63A7B7F201ull },
    { "HarbourFloor", 0xC0B4FB20DE5759DEull },
    { "TankFactory", 0x0F3AEA8B24DA616Dull }, { "TankFactory", 0x22000F82231FA9E3ull }, { "TankFactory", 0xB487A1A464FC6237ull },
    { "TankFactory", 0xDBC3FAFFA97C7A75ull },
    { "WarBoss", 0x0068315C08CC42E7ull }, { "WarBoss", 0x4A8FCCEACB8A7B0Cull }, { "WarBoss", 0xDBA9FA8D255AF363ull },
    { "WarBoss", 0xE1275BD03CC42FDFull }, { "WarBoss", 0xE9F4A126751C19E1ull },
};
#define PAD3D_TEX3D (sizeof k_tex3d / sizeof k_tex3d[0])
#define PAD3D_LAYERS 64         /* the toolkit's most */
static int s_poo_cabin = -1;    /* the level the flat pictures were picked for: Poo Cabin or not; -1 none yet */
static int s_flats;             /* pictures handed over for the name shown */
static const char *const k_files[] = { "shape.pad3", "shape_2.pad3", "shape_3.pad3", "under.pad3" };

static const uint32_t k_stride[5] = { 6u, 4u, 4u, 4u, 4u };    /* position, normal, colour, tex0, tex1 */

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static uint32_t stride_of(const Shape *s, uint32_t i)
{
    return i == 0 && s->fpos ? 12u : k_stride[i];
}

static uint32_t vert_bytes(const Shape *s)
{
    uint32_t i, n = 0;
    for (i = 0; i < s->h.nch; i++)
        n += s->h.nv * stride_of(s, i);
    return n;
}

/* 1 when read; a missing file is no news when quiet. */
static int load_one(const char *path, int quiet)
{
    Shape *s = &s_shape[s_shapes];
    size_t size = 0;
    uint8_t *f = (uint8_t *)berri_slurp(path, &size);   /* off the disk or out of a package */
    const long n = (long)size;
    int ok = 0;

    if (!f && quiet)
        return 0;
    if (f) {
        uint32_t w[10];
        int head = 0;
        if (n >= 44) {
            memcpy(w, f, 40);
            if (w[0] == PAD3D_MAGIC) {
                memcpy(&s->h, w, 40);
                memcpy(&s->h.nch, f + 40, 4);
                s->head_bytes = 44;
                head = 1;
            } else if (w[0] == PAD3D_MAGIC4 && w[9] && w[9] <= PAD3D_DROPS
                       && n >= (long)(40u + 8u * w[9])) {
                memcpy(s->drop, f + 40, 8u * w[9]);
                s->h.magic = PAD3D_MAGIC;
                s->h.pb_size = w[1]; s->h.begin = w[2]; s->h.end = w[3]; s->h.strip_n = w[4]; s->h.strip_hash = w[5];
                s->h.keep_first = 0; s->h.keep_n = 0;
                s->h.nv = w[6]; s->h.ni = w[7]; s->h.nch = w[8] & 0xFFu;
                s->fpos = (w[8] & 0x100u) != 0;
                s->ndrop = w[9];
                s->head_bytes = 40u + 8u * w[9];
                head = 1;
                if (w[8] & 0x200u) {            /* recoloured model vertices */
                    uint32_t c = 0;
                    if (n >= (long)(s->head_bytes + 4u))
                        memcpy(&c, f + s->head_bytes, 4);
                    head = c && c <= PAD3D_RECS && n >= (long)(s->head_bytes + 4u + 8u * c);
                    if (head)
                        memcpy(s->rec, f + s->head_bytes + 4u, 8u * c);
                    s->nrec = c;
                    s->head_bytes += 4u + 8u * c;
                }
            }
        }
        if (head
            && (s->h.nch == 4u || s->h.nch == 5u)
            && s->h.nv && s->h.nv <= PAD3D_MAX_VERTS && s->h.ni && s->h.ni <= PAD3D_MAX_IDX && s->h.ni % 3u == 0
            && s->h.strip_n <= PAD3D_MAX_STRIP && s->h.keep_first + s->h.keep_n <= s->h.strip_n
            && s->h.begin + 8u < s->h.end && s->h.end + 8u <= s->h.pb_size
            && n == (long)(s->head_bytes + vert_bytes(s) + s->h.ni * 2u)) {
            s->file = malloc((size_t)n - s->head_bytes);
            if (s->file)
                memcpy(s->file, f + s->head_bytes, (size_t)n - s->head_bytes);
            ok = s->file != NULL;
        }
        free(f);
    }
    if (!ok || !quiet)
        fprintf(stderr, "[PAD3D] %s: %s\n", path, ok ? "shape read" : "not a shape file, left out");
    if (ok)
        s_shapes++;
    else
        memset(s, 0, sizeof *s);
    return ok;
}

static int readable(const char *path)
{
    return berri_has(path);
}

/* The form that ships at path: a package (its textures/ and shapes/) or a loose folder (both in it). */
static void pack_at(const char *path)
{
    const size_t n = strlen(path);

    if (n > 6 && !_stricmp(path + n - 6, ".berri")) {
        snprintf(s_pack, sizeof s_pack, "%s/textures", path);
        snprintf(s_pack_shapes, sizeof s_pack_shapes, "%s/shapes", path);
    } else {
        snprintf(s_pack, sizeof s_pack, "%s", path);
        snprintf(s_pack_shapes, sizeof s_pack_shapes, "%s", path);
    }
}

static int s_default;           /* nothing named: the pads are <textures>/pads.berri when it is there */
static void default_pack(void);

static void load(void)
{
    const char *e = getenv("RECOMP_PAD3D");
    char path[1024];

    s_shapes = 0;
    while (e && *e && s_shapes < PAD3D_SHAPES) {
        size_t n = strcspn(e, ";");
        if (n && n < sizeof path) {
            memcpy(path, e, n);
            path[n] = 0;
            load_one(path, 0);
        }
        e += n + (e[n] == ';');
    }
    e = getenv("RECOMP_PADS_DIR");
    if (e && *e && !s_shapes && strlen(e) < sizeof s_dir) {     /* the test switch's files win */
        size_t n = strlen(e);
        strcpy(s_dir, e);
        while (n > 1 && (s_dir[n - 1] == '/' || s_dir[n - 1] == '\\'))
            s_dir[--n] = 0;
        fprintf(stderr, "[PAD3D] the context pads follow the player's bind; their shapes and pictures: %s\n", s_dir);
    }
    e = getenv("RECOMP_PADS_PACK");
    if (e && *e && !s_shapes && strlen(e) + 16 < sizeof s_pack && strcmp(e, "0") && _stricmp(e, "off")) {
        char named[sizeof s_pack];
        size_t n = strlen(e);
        strcpy(named, e);
        while (n > 1 && (named[n - 1] == '/' || named[n - 1] == '\\'))
            named[--n] = 0;
        pack_at(named);
        fprintf(stderr, "[PAD3D] the picture-only pads' patches and letters (laid over the game's own pictures): %s\n", s_pack);
    }
    if (!s_shapes && !s_dir[0] && !s_pack[0] && !(e && (!strcmp(e, "0") || !_stricmp(e, "off")))) {
        s_default = 1;
        default_pack();
    }
    if (s_pack[0] && (!strcmp(s_pack, "0") || !_stricmp(s_pack, "off")))
        s_pack[0] = 0;
}

/* Neither a folder nor a pack named: the player's download, <textures>/pads.berri, else a loose <textures>/pads
 * (a build folder's; RECOMP_PADS_PACK=0 or off: none). */
static void default_pack(void)
{
    {
        const char *root = tex_packs_root();
        char probe[sizeof s_pack + 64], at[sizeof s_pack];
        if (root && *root && strlen(root) + sizeof "/pads.berri/textures" <= sizeof s_pack) {
            snprintf(probe, sizeof probe, "%s/pads.berri/textures/Windmill/patch.png", root);
            snprintf(at, sizeof at, "%s/pads.berri", root);
            if (!readable(probe)) {
                snprintf(probe, sizeof probe, "%s/pads/Windmill/patch.png", root);
                snprintf(at, sizeof at, "%s/pads", root);
            }
            if (readable(probe)) {
                char variant[32];
                pack_at(at);
                berri_info(at, "variant", variant, sizeof variant);
                fprintf(stderr, "[PAD3D] the context pads follow the player's bind: %s%s%s\n", at,
                        variant[0] ? ", " : "", variant);
            }
        }
    }
}

static int pad_aimed(const char *pad)
{
    size_t i;
    for (i = 0; i < sizeof k_pads / sizeof k_pads[0]; i++)
        if (!strcmp(pad, k_pads[i]))
            return k_pads_aim[i];
    return 0;
}

static volatile LONG s_pack_changed;

void pad3d_pack_changed(void)
{
    InterlockedExchange(&s_pack_changed, 1);
}

/* The picture-only pads from the form that ships: a patch and a letter over the game's own picture, Cog Land's
 * letter in its place. */
static void packed_pictures(const char *const names[2], int poo_cabin)
{
    static char lpath[PAD3D_LAYERS][sizeof s_pack + 96], fpath[PAD3D_FLATS][sizeof s_pack + 96];
    uint64_t lhash[PAD3D_LAYERS], fhash[PAD3D_FLATS];
    const char *lfile[PAD3D_LAYERS], *ffile[PAD3D_FLATS];
    int n3 = 0;
    static int had;
    size_t i;
    int nl = 0, nf = 0;

    for (i = 0; i < PAD3D_FLATS; i++) {
        const char *folder = poo_cabin && k_flat[i].in_poo_cabin ? k_flat[i].in_poo_cabin : k_flat[i].folder;
        const char *want = names[(int)k_flat[i].aim[poo_cabin != 0]];
        if (!*want)
            continue;                           /* the game's own B */
        if (k_flat[i].in_poo_cabin) {           /* Cog Land: the letter is the picture */
            snprintf(fpath[nf], sizeof fpath[0], "%s/%s/%s.png", s_pack, folder, want);
            if (!readable(fpath[nf])) {
                fprintf(stderr, "[PAD3D] no picture %s: that pad keeps the game's B\n", fpath[nf]);
                continue;
            }
            fhash[nf] = k_flat[i].hash;
            ffile[nf] = fpath[nf];
            nf++;
            continue;
        }
        snprintf(lpath[nl], sizeof lpath[0], "%s/%s/patch.png", s_pack, folder);
        snprintf(lpath[nl + 1], sizeof lpath[0], "%s/%s/%s.png", s_pack, folder, want);
        if (!readable(lpath[nl]) || !readable(lpath[nl + 1])) {
            fprintf(stderr, "[PAD3D] no patch or no letter %s: that pad keeps the game's B\n", lpath[nl + 1]);
            continue;
        }
        lhash[nl] = lhash[nl + 1] = k_flat[i].hash;
        lfile[nl] = lpath[nl];
        lfile[nl + 1] = lpath[nl + 1];
        nl += 2;
    }
    /* The 3D pads' pictures: what every name changes, then what this name changes; either may be missing. */
    for (i = 0; i < PAD3D_TEX3D; i++) {
        const char *want = names[pad_aimed(k_tex3d[i].pad)];
        int k;
        if (!*want)
            continue;
        for (k = 0; k < 2 && nl + n3 < PAD3D_LAYERS; k++) {
            char *q = lpath[nl + n3];
            if (k == 0)
                snprintf(q, sizeof lpath[0], "%s/%s/%016llX_patch.png", s_pack, k_tex3d[i].pad,
                         (unsigned long long)k_tex3d[i].hash);
            else
                snprintf(q, sizeof lpath[0], "%s/%s/%s/%016llX.png", s_pack, k_tex3d[i].pad, want,
                         (unsigned long long)k_tex3d[i].hash);
            if (!readable(q))
                continue;
            lhash[nl + n3] = k_tex3d[i].hash;
            lfile[nl + n3] = q;
            n3++;
        }
    }
    nl += n3;
    if (nl || nf || had) {      /* none before and none now: nothing to list again */
        tex_packs_layers(0, lhash, lfile, nl);     /* with the button prompts' (tex_packs.c) */
        tex_replace_set_files(fhash, ffile, nf);
    }
    had = nl || nf;
    s_flats = (nl - n3) / 2 + nf;
    s_poo_cabin = poo_cabin;
    fprintf(stderr, "[PAD3D] the picture-only pads: %d patched and lettered, %d replaced, the 3D pads' pictures: %d layers, for %s, to aim %s (Cog Land's: %s)\n",
            (nl - n3) / 2, nf, n3, *names[0] ? names[0] : "the game's own B", *names[1] ? names[1] : "the game's own B",
            poo_cabin ? "Poo Cabin's trap doors" : "the beam");
}

/* 1 in Poo Cabin (the level's name, as the warp list has it). */
static int in_poo_cabin(void)
{
    const char *name = conker_WarpLevelName(conker_Level());
    return name && !_stricmp(name, "PooCabin");
}

/* The picture-only pads' pictures for a name ("" = the game's own): single files above every texture pack. */
static void flat_pictures(const char *const names[2], int poo_cabin)
{
    static char path[PAD3D_FLATS][sizeof s_dir + 96];
    uint64_t hash[PAD3D_FLATS];
    const char *file[PAD3D_FLATS];
    size_t i;
    int n = 0;
    FILE *f;

    if (s_pack[0]) {
        packed_pictures(names, poo_cabin);
        return;
    }
    for (i = 0; i < PAD3D_FLATS; i++) {
        const char *folder = poo_cabin && k_flat[i].in_poo_cabin ? k_flat[i].in_poo_cabin : k_flat[i].folder;
        const char *want = names[(int)k_flat[i].aim[poo_cabin != 0]];
        if (!*want)
            continue;
        snprintf(path[n], sizeof path[0], "%s/%s/whole/%s.png", s_dir, folder, want);
        if (!(f = fopen(path[n], "rb"))) {
            fprintf(stderr, "[PAD3D] no picture %s: that pad keeps the game's B\n", path[n]);
            continue;
        }
        fclose(f);
        hash[n] = k_flat[i].hash;
        file[n] = path[n];
        n++;
    }
    if (n || s_flats)           /* none before and none now (the game's own B at the start): nothing to list again */
        tex_replace_set_files(hash, file, n);
    s_flats = n;
    s_poo_cabin = poo_cabin;
    fprintf(stderr, "[PAD3D] the picture-only pads: %d pictures for %s (Cog Land's: %s)\n", n,
            *names[0] ? names[0] : "the game's own B", poo_cabin ? "Poo Cabin's trap doors" : "the beam");
}

/* The bind's name changed: the old name's swaps undone, the new name's files in. */
static void follow(void)
{
    static ULONGLONG checked, changed;
    const ULONGLONG now = GetTickCount64();
    const char *names[2], *tex[sizeof k_pads / sizeof k_pads[0]];
    char path[sizeof s_dir + 96], texdir[sizeof k_pads / sizeof k_pads[0]][sizeof s_dir + 96];
    int i, k, undone = 0, ntex = 0;
    size_t p, f;

    if (now - checked < PAD3D_CHECK_MS)
        return;
    checked = now;
    names[0] = context_pad_name(0);
    names[1] = context_pad_name(1);
    if (strlen(names[0]) >= sizeof s_name[0] || strlen(names[1]) >= sizeof s_name[1])
        return;
    if (!strcmp(names[0], s_name[0]) && !strcmp(names[1], s_name[1])) {
        /* The same name in another level: only Cog Land's picture has a version per level. */
        const int poo_cabin = in_poo_cabin();
        if (poo_cabin != s_poo_cabin && (!changed || now - changed >= PAD3D_SETTLE_MS)) {
            changed = now;
            flat_pictures(names, poo_cabin);
        }
        return;
    }
    if (changed && now - changed < PAD3D_SETTLE_MS)
        return;
    changed = now;
    for (i = 0; i < s_gones; i++)               /* the name before the last: nothing reads it any more */
        xbox_ContiguousFree(s_gone[i]);
    s_gones = 0;
    for (i = 0; i < s_shapes; i++) {
        Shape *s = &s_shape[i];
        for (k = 0; k < PAD3D_SLOTS; k++) {
            if (!s->block[k])
                continue;
            if (va_ok(s->start[k]) && MEM32(s->start[k]) == ((s->block[k] & 0x0FFFFFFFu) | 1u)) {
                MEM32(s->start[k]) = 0x000417FCu;       /* the strip's own BEGIN (its 6 was never touched) */
                undone++;
            }
            s_gone[s_gones++] = s->block[k];
        }
        for (k = 0; k < PAD3D_SLOTS; k++)
            if (s->cols[k])
                s_gone[s_gones++] = s->cols[k];
        if (s->verts)
            s_gone[s_gones++] = s->verts;
        free(s->file);
    }
    memset(s_shape, 0, sizeof s_shape);
    s_shapes = 0;
    for (p = 0; p < sizeof k_pads / sizeof k_pads[0]; p++) {
        const char *base = s_pack[0] ? s_pack_shapes : s_dir, *want = names[(int)k_pads_aim[p]];
        int got = 0;
        if (!*want)
            continue;
        for (f = 0; f < sizeof k_files / sizeof k_files[0] && s_shapes < PAD3D_SHAPES; f++) {
            int one;
            snprintf(path, sizeof path, "%s/%s/%s/%s", base, k_pads[p], want, k_files[f]);
            one = load_one(path, 1);
            if (!one && s_pack[0]) {            /* a file every name shares is there once */
                snprintf(path, sizeof path, "%s/%s/%s", base, k_pads[p], k_files[f]);
                one = load_one(path, 1);
            }
            got += one;
        }
        if (got && s_pack[0]) {
            ;                                   /* its pictures are layers (packed_pictures) */
        } else if (got) {
            snprintf(texdir[ntex], sizeof texdir[0], "%s/%s/%s/tex", s_dir, k_pads[p], want);
            tex[ntex] = texdir[ntex];
            ntex++;
        } else {
            fprintf(stderr, "[PAD3D] no shape for %s in %s/%s: that pad keeps the game's B\n", want, base, k_pads[p]);
        }
    }
    tex_packs_pads(tex, ntex);
    flat_pictures(names, in_poo_cabin());
    fprintf(stderr, "[PAD3D] the context pads show %s and to aim %s (was %s, %s): %d swaps undone, %d shape files read\n",
            *names[0] ? names[0] : "the game's own B", *names[1] ? names[1] : "the game's own B",
            *s_name[0] ? s_name[0] : "the game's own B", *s_name[1] ? s_name[1] : "the game's own B", undone, s_shapes);
    strcpy(s_name[0], names[0]);
    strcpy(s_name[1], names[1]);
}

/* 16-bit indices as ARRAY_ELEMENT16 words (two each), an odd last one as ARRAY_ELEMENT32. */
static uint32_t emit_indices(uint32_t at, const uint16_t *ix, uint32_t n)
{
    while (n >= 2u) {
        uint32_t words = n / 2u > 1024u ? 1024u : n / 2u, i;
        MEM32(at) = 0x40001800u | words << 18;
        for (i = 0; i < words; i++)
            MEM32(at + 4u + i * 4u) = ix[2u * i] | (uint32_t)ix[2u * i + 1u] << 16;
        at += 4u + words * 4u;
        ix += words * 2u;
        n -= words * 2u;
    }
    if (n) {
        MEM32(at) = 0x40041808u;
        MEM32(at + 4u) = ix[0];
        at += 8u;
    }
    return at;
}

static void swap(Shape *s, uint32_t pb)
{
    static uint16_t strip[PAD3D_MAX_STRIP], run[PAD3D_MAX_STRIP + 1u];
    const Head *h = &s->h;
    uint32_t data, start, end, va, n = 0, hash = 2166136261u, i, at, arr[16], ch[5], block, fmt0 = 0;
    int slot;

    data = MEM32(pb + 4u);
    if (data < 0x80000000u || !va_ok(data))
        return;
    start = data + h->begin;
    end = data + h->end;
    for (slot = 0; slot < PAD3D_SLOTS; slot++)
        if (s->block[slot] && s->start[slot] == start && MEM32(start) == ((s->block[slot] & 0x0FFFFFFFu) | 1u))
            return;                             /* done */
    if (MEM32(start) != 0x000417FCu || MEM32(start + 4u) != 6u
        || MEM32(end) != 0x000417FCu || MEM32(end + 4u) != 0u)
        return;
    /* the strip's indices, to know the model and to keep a run of it */
    for (va = start + 8u; va < end; ) {
        uint32_t w = MEM32(va), m = w & 0x1FFFu, cnt = (w >> 18) & 0x7FFu;
        if ((m != 0x1800u && m != 0x1808u) || n + cnt * 2u > PAD3D_MAX_STRIP)
            return;
        for (i = 0; i < cnt; i++) {
            uint32_t d = MEM32(va + 4u + i * 4u);
            strip[n++] = (uint16_t)d;
            if (m == 0x1800u)
                strip[n++] = (uint16_t)(d >> 16);
        }
        va += 4u + cnt * 4u;
    }
    for (i = 0; i < n; i++)
        hash = (hash ^ strip[i]) * 16777619u;
    if (va != end || n != h->strip_n || hash != h->strip_hash)
        return;
    /* the model's own arrays: the last SET_VERTEX_DATA_ARRAY_OFFSET block before the strip */
    for (va = start, i = 0; i < 0x40000u && va > data + 0x48u; i++, va -= 4u)     /* a level's: far before the piece */
        if (MEM32(va - 0x44u) == 0x00401720u)
            break;
    if (MEM32(va - 0x44u) != 0x00401720u)
        return;
    for (i = 0; i < 16u; i++)
        arr[i] = MEM32(va - 0x40u + i * 4u);
    if ((arr[0] & 0xF0000000u) || arr[0] > (data & 0x0FFFFFFFu))
        return;                                 /* not the plain physical offsets expected */
    if (s->fpos) {                              /* array 0's own format: the last SET_VERTEX_DATA_ARRAY_FORMAT block */
        for (va = start, i = 0; i < 0x40000u && va > data + 0x48u; i++, va -= 4u)
            if (MEM32(va - 0x44u) == 0x00401760u)
                break;
        if (MEM32(va - 0x44u) != 0x00401760u)
            return;
        fmt0 = MEM32(va - 0x40u);
    }

    if (!s->verts) {                            /* the shape's vertices: written once, never changed */
        uint32_t off = 0;
        s->cmd_bytes = (128u + (s->ndrop ? h->strip_n : h->keep_n) + h->ni) * 4u;   /* command words, generously */
        s->verts = xbox_ContiguousAlloc(vert_bytes(s) + 64u, 4096);
        if (!s->verts) {
            h = NULL;
            s->h.magic = 0;                     /* out of memory: this shape is off */
            return;
        }
        for (i = 0, at = s->verts; i < h->nch; i++) {
            uint32_t bytes = h->nv * stride_of(s, i), k;
            for (k = 0; k < bytes; k++)
                MEM8(at + k) = s->file[off + k];
            off += bytes;
            at += (bytes + 3u) & ~3u;
        }
    }
    for (i = 0, at = s->verts; i < 5u; i++) {
        ch[i] = i < h->nch ? at & 0x0FFFFFFFu : 0u;
        if (i < h->nch)
            at += (h->nv * stride_of(s, i) + 3u) & ~3u;
    }
    /* a command block: this strip's own, else one whose recording is gone, else the oldest */
    for (slot = 0; slot < PAD3D_SLOTS && !(s->block[slot] && s->start[slot] == start); slot++)
        ;
    if (slot == PAD3D_SLOTS)
        for (slot = 0; slot < PAD3D_SLOTS; slot++)
            if (!s->block[slot] || !va_ok(s->start[slot])
                || MEM32(s->start[slot]) != ((s->block[slot] & 0x0FFFFFFFu) | 1u))
                break;
    if (slot == PAD3D_SLOTS)
        slot = (int)(s->next++ % PAD3D_SLOTS);
    if (!s->block[slot] && !(s->block[slot] = xbox_ContiguousAlloc(s->cmd_bytes, 4096)))
        return;
    block = s->block[slot];
    if ((block & 0xF0000000u) != (data & 0xF0000000u))
        return;                                 /* the jumps' arithmetic wants both in one window */
    at = block;
    if (s->ndrop) {                             /* the whole strip, the letter's vertices turned into a neighbour's */
        uint32_t last = 0xFFFFFFFFu, k, d;
        for (i = 0; i < n; i++) {
            for (d = 0; d < s->ndrop; d++)
                if (strip[i] >= s->drop[d][0] && strip[i] < s->drop[d][0] + s->drop[d][1])
                    break;
            if (d == s->ndrop) {
                if (last == 0xFFFFFFFFu)        /* the strip began with the letter: those get the first kept one */
                    for (k = 0; k < i; k++)
                        run[k] = strip[i];
                last = strip[i];
                run[i] = strip[i];
            } else if (last != 0xFFFFFFFFu) {
                run[i] = (uint16_t)last;
            }
        }
        if (last != 0xFFFFFFFFu && s->nrec) {   /* the model's colours, some changed: a copy of ours for this draw */
            uint32_t top = 0, bytes, from = (data & 0xF0000000u) | arr[2];
            for (i = 0; i < n; i++)
                if (strip[i] > top)
                    top = strip[i];
            bytes = (top + 1u) * 4u;
            if (!s->cols[slot])
                s->cols[slot] = xbox_ContiguousAlloc(bytes + 64u, 4096);
            if (s->cols[slot] && va_ok(from) && va_ok(from + bytes)) {
                for (k = 0; k < bytes; k += 4u)
                    MEM32(s->cols[slot] + k) = MEM32(from + k);
                for (k = 0; k < s->nrec; k++)
                    if (s->rec[k][0] <= top)
                        MEM32(s->cols[slot] + s->rec[k][0] * 4u) = s->rec[k][1];
                MEM32(at) = 0x00401720u;
                for (i = 0; i < 16u; i++)
                    MEM32(at + 4u + i * 4u) = arr[i] == arr[2] ? (s->cols[slot] & 0x0FFFFFFFu) : arr[i];
                at += 4u + 64u;
            }
        }
        if (last != 0xFFFFFFFFu) {              /* (nothing but the letter, WarBoss's B: no strip is left to draw) */
            MEM32(at) = 0x000417FCu;
            MEM32(at + 4u) = 6u;
            at = emit_indices(at + 8u, run, n);
            MEM32(at) = 0x000417FCu;
            MEM32(at + 4u) = 0u;
            at += 8u;
        }
    } else if (h->keep_n) {                     /* the kept run, a strip as before */
        MEM32(at) = 0x000417FCu;
        MEM32(at + 4u) = 6u;
        at += 8u;
        if (h->keep_first & 1u) {               /* keep its winding: an odd start doubles its first index */
            run[0] = strip[h->keep_first];
            memcpy(run + 1, strip + h->keep_first, h->keep_n * 2u);
            at = emit_indices(at, run, h->keep_n + 1u);
        } else {
            at = emit_indices(at, strip + h->keep_first, h->keep_n);
        }
        MEM32(at) = 0x000417FCu;
        MEM32(at + 4u) = 0u;
        at += 8u;
    }
    MEM32(at) = 0x00401720u;                    /* our vertices, in the model's array order */
    for (i = 0; i < 16u; i++) {
        uint32_t v = arr[i];
        if (i < h->nch)
            v = ch[i];
        else if (arr[i] == arr[2])              /* the unused slots: where the model points them (its colours) */
            v = ch[2];
        MEM32(at + 4u + i * 4u) = v;
    }
    at += 4u + 64u;
    if (s->fpos) {                              /* array 0: three floats, 12 bytes apart */
        MEM32(at) = 0x00041760u;
        MEM32(at + 4u) = 0x00000C32u;
        at += 8u;
    }
    MEM32(at) = 0x000417FCu;                    /* the shape: a triangle list */
    MEM32(at + 4u) = 5u;
    at = emit_indices(at + 8u, (const uint16_t *)(s->file + vert_bytes(s)), h->ni);
    MEM32(at) = 0x000417FCu;
    MEM32(at + 4u) = 0u;
    at += 8u;
    if (s->fpos) {                              /* the recording's own again: its arrays and array 0's format (a
                                                   level's next piece sets neither) */
        MEM32(at) = 0x00401720u;
        for (i = 0; i < 16u; i++)
            MEM32(at + 4u + i * 4u) = arr[i];
        at += 4u + 64u;
        MEM32(at) = 0x00041760u;
        MEM32(at + 4u) = fmt0;
        at += 8u;
    }
    MEM32(at) = ((end + 8u) & 0x0FFFFFFFu) | 1u;        /* back past the strip's END */
    s->start[slot] = start;
    _WriteBarrier();                            /* x86 keeps stores in order */
    MEM32(start) = (block & 0x0FFFFFFFu) | 1u;  /* the executor may be reading */
    fprintf(stderr, "[PAD3D] a pad's letter swapped: pb %08X data %08X strip %08X..%08X -> block %08X (slot %d),"
            " %u vertices at %08X, %u triangles; the model's arrays at %08X\n",
            pb, data, start, end, block, slot, h->nv, s->verts, h->ni / 3u, arr[0]);
}

void pad3d_run(uint32_t pb)
{
    int i;
    uint32_t size;

    if (s_shapes < 0)
        load();
    if (s_default && InterlockedExchange(&s_pack_changed, 0)) {
        s_pack[0] = 0;                  /* the download came in or was replaced: looked for again, */
        default_pack();
        s_name[0][0] = 1; s_name[0][1] = 0;         /* and the name shown read again from it (follow) */
    }
    if (s_dir[0] || s_pack[0])
        follow();
    if (!s_shapes || !va_ok(pb))
        return;
    size = MEM32(pb + 12u);
    for (i = 0; i < s_shapes; i++)
        if (s_shape[i].h.magic == PAD3D_MAGIC && s_shape[i].h.pb_size == size)
            swap(&s_shape[i], pb);
}

int pad3d_block(uint32_t va)
{
    int i, k;

    for (i = 0; i < s_shapes; i++)
        for (k = 0; k < PAD3D_SLOTS; k++)
            if (s_shape[i].block[k] && va >= s_shape[i].block[k] && va < s_shape[i].block[k] + s_shape[i].cmd_bytes)
                return 1;
    return 0;
}

const char *pad3d_state(void)
{
    static char line[240];

    if (!s_dir[0] && !s_pack[0])
        snprintf(line, sizeof line, s_shapes > 0 ? "the test switch's %d shape files (RECOMP_PAD3D)"
                 : "off (RECOMP_PADS_DIR names no folder)", s_shapes);
    else
        snprintf(line, sizeof line, "showing %s, %d shape files, %d pictures of the picture-only pads%s",
                 *s_name[0] ? s_name[0] : "the game's own B", s_shapes < 0 ? 0 : s_shapes, s_flats,
                 s_poo_cabin > 0 ? " (Cog Land's for Poo Cabin's trap doors)" : "");
    return line;
}
