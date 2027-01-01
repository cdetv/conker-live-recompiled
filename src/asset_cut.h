/* Pieces cut out of a level's world (docs/berri-editor.md 9): asset_cut.c.
 *
 * Plain memory in, plain memory out: no game, no window, no global state. The game (berri_asset.c, asset_pieces.c) and the Berri
 * Editor both compile it. In: a level's package, UNPACKED (caff.h). Out: what the level is made of (CutThing), and a piece
 * of it that can stand in any other level (CutPiece).
 *
 * Words:
 *   thing   triangles of one material that share corners: a sandbag, a crate's sides, a rolled wire. The smallest part.
 *   piece   every thing whose middle lies in a box, of the materials named: what one "asset" line of a map brings.
 *   ring    a line drawn round something on the picture ("Cut along a line"): everything outside it is cut off, straight through the triangles.
 *           The things are then what is left inside, and the box is held against their middles.
 *   units   the donor level's world units everywhere here (what the editor and the console show there).
 *
 * All functions are safe on damaged files (they fail, they don't crash) and can run on any thread, one thread per CutLevel. */
#ifndef ASSET_CUT_H
#define ASSET_CUT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "caff.h"

#define CUT_VERSION     10                      /* in a piece's key: raise it when the same line gives another piece */
#define CUT_MEMORY_MAX  (6144u * 1024u)         /* what all pieces of a map may take together (cut_memory; where it lies: berri_asset.c block_add) */
#define CUT_LINE_MAX    1024                    /* the longest line: a ground's, with its heights */
#define CUT_PLACES_MAX  256                     /* "asset" lines a map may have */

/* ---- a map's line: asset <Level> <materials> <x0 y0 z0 x1 y1 z1> <x y z> <yaw> <scale> [surface [r g b [tilt lean]]] [solid box|round|none]
 *                         [cut <n>,<x>,<y>,<z>,<yaw>,<pitch>,<deep>,<a>,<b>,<a>,<b>..] ---- */

enum { CUT_SOLID_OWN, CUT_SOLID_BOX, CUT_SOLID_ROUND, CUT_SOLID_NONE };          /* what players bump into: its own shape, a box or an 8-sided cylinder round it, nothing */

/* A ring as it was drawn: the camera's place and look there, and each corner as a way from it (a to the right, b up, for 1 ahead). The cut goes along
 * the planes through the camera and two corners that follow each other. What faces the camera and lies further ahead than `deep` stays away: it stood
 * hidden behind what was wanted (the back of a rock looks away and stays). Whole numbers, so that every PC reads the same. */
#define CUT_RING_MAX  32
#define CUT_RING_TEXT 500                       /* the longest " cut ..." */
typedef struct {
    int n;                      /* corners, 3 to CUT_RING_MAX; 0 = no ring */
    int eye[3];                 /* the donor's world units x 10 */
    int yaw, pitch;             /* degrees x 100: 0 = along +z, 9000 = +x; + = up */
    int deep;                   /* world units, straight ahead; 0 = no end */
    int at[CUT_RING_MAX][2];    /* x 10000, up to 99999 */
} CutRing;

typedef struct {
    char  level[40];            /* the donor: its package's name, "MPBeach" */
    char  mat[760];             /* material names with '+' between them, or "*" = all */
    float box[6];               /* the things with their middle in here: x0 y0 z0 x1 y1 z1 */
    float p[3], yaw, scale;     /* where the piece's foot stands in the map (yaw in degrees) and how big (1 = as there) */
    int   surface;              /* what its solid part is made of; -1 = as in its own level */
    float tilt, lean;           /* its turns about x and z before the yaw, degrees (a story object's way: levelbit's tilt and lean) */
    float tint[3];              /* its baked light times these (cut_tint); 1 1 1 = as there */
    int   solid;                /* CUT_SOLID_...: a word anywhere behind the scale */
    CutRing ring;               /* the "cut" word, anywhere behind the scale too */
} CutLine;

int cut_line_read(const char *line, CutLine *out);              /* 1 = an asset line, read */
int cut_line_write(const CutLine *l, char *buf, size_t cap);    /* without a line end; 0 = it didn't fit */
int cut_line_same(const CutLine *a, const CutLine *b);          /* 1 = the same piece (level, materials, box, solid, ring) */
int cut_ring_write(const CutRing *r, char *buf, size_t cap);    /* " cut ..." as it stands in a line, "" without a ring; 0 = it didn't fit */
/* The ring's three ways: to the right, up, ahead (rows). What its corners are measured in. */
void cut_ring_turn(const CutRing *r, double m[9]);
/* A block of our own instead of a cut-out piece: materials "block:<shape>:<picture size in %>:<material>", box 0 0 0 <its size>. Shapes: box, ramp,
 * stairs<steps>, cylinder<sides>, roof, arch, hill, ground. 1 = `mat` is one. */
/* A ground's heights stand before its material: "block:ground:100:<heights>:<material>", CUT_GROUND + 1 rows of as many (a row along x from -x, the rows
 * from -z), two digits 0-9 a-v each, 0 to 1023 = the block's foot to its top. 1 = read, 0 to 1. */
#define CUT_GROUND 16
#define CUT_GROUND_TEXT ((CUT_GROUND + 1) * (CUT_GROUND + 1) * 2)
/* A layer painted onto it is a ground of its own at the same place with the same heights, only what is seen of the painted squares, nothing solid:
 * "<heights>/<64 digits 0-9 a-f>", a bit a square (row by row as the heights, the lowest bit of a digit first). mask: 32 bytes; 1 = it is one. */
int  cut_ground_mask(const char *mat, uint8_t mask[CUT_GROUND * CUT_GROUND / 8]);
int  cut_ground_read(const char *mat, float h[(CUT_GROUND + 1) * (CUT_GROUND + 1)]);
void cut_ground_write(const float h[(CUT_GROUND + 1) * (CUT_GROUND + 1)], char out[CUT_GROUND_TEXT + 1]);
/* What is solid of a "levelpart" line's model, as a piece of its own that shows nothing: materials "part:<model>:<named part that is left out, or ->", box 0,
 * its places the model's own (its zero point stands on the line's x y z). An object's own solid shape stops who walks against it, but nobody can stand on it
 * (Beach Dead's barricade, bridge and gate hold the ground of the way: nobody got past, 2026-12-29). big = the map's "scale". 0 = the line has none: it moves
 * ("opens"), has a flat floor of its own ("deck"), or can't be read. */
int cut_line_of_part(const char *line, const char *world, float big, CutLine *out);
int cut_block_read(const char *mat, char *shape, size_t cap, int *tile, const char **material);
uint64_t cut_line_key(const CutLine *l);                        /* a number for that piece (with CUT_VERSION): its file's name */

/* ---- a level ---- */

typedef struct CutLevel CutLevel;

/* `level` is the package's name ("MPBeach"); `pkg` must stay open as long as the CutLevel. NULL with `why`. */
CutLevel *cut_open(const CaffPkg *pkg, const char *level, char *why, size_t cap);
void      cut_close(CutLevel *l);

typedef struct {
    char  material[64];         /* the artists' name for it: "sandbag_sandbag" */
    int   through;              /* 1 = in the level's see-through pass (wire, glass, leaves) */
    int   tris;
    float lo[3], hi[3];         /* its bounds */
    float mid[3];               /* its middle, as a box is held against it */
    int   object;               /* things with the same number touch each other, whatever their materials (a crate's sides and its lid) */
} CutThing;

/* Every thing of the level, malloc'd (free()). Their number, or -1 (no memory). */
int cut_things(CutLevel *l, CutThing **out);

/* The same of what is left inside a ring (NULL: the whole level). *tri (NULL: not wanted), malloc'd: every triangle's three corners, *of its thing, *ntri how many. */
int cut_things_in(CutLevel *l, const CutRing *ring, CutThing **out, float (**tri)[9], int **of, int *ntri);

/* The line that brings the chosen things (chosen[i] = 1): its level, materials and box (the rest: at 0 0 0, scale 1, tint 1).
 * Returns how many things that weren't chosen come along (0 = exactly the choice), -1 = nothing chosen. */
int cut_choose(const CutLevel *l, const CutThing *t, int n, const uint8_t *chosen, CutLine *out);

/* ---- a piece ---- */

typedef struct {                /* a picture, as the game's graphics chip reads it */
    uint32_t key, size;         /* key: only while cutting */
    uint8_t  *b;
    int      w, h, mips;        /* of the biggest one; the smaller ones follow it in b */
    int      format;            /* the chip's number: 0x0C DXT1, 0x0E DXT3, 0x0F DXT5, others swizzled */
} CutPicture;

typedef struct {                /* what one material of the piece needs */
    char     name[64];
    int      slot;              /* 0 the world's solid pass, 1 its see-through pass */
    uint32_t *w, nw;            /* the material's own commands: vertex program, constants, combiners, stages */
    struct { uint32_t at; int tex, uv; } tex[8];        /* a word of w that takes a picture's address; its picture (-1 = one the game makes
                                                           while it runs); the array with the corners' places on it, -1 = none */
    int      ntex;
    int      light;             /* which of the pictures is its baked light, -1 = none */
    int      colour;            /* ... and which is the one you see (for a preview), -1 = none */
    uint32_t arr_at;            /* the word of w where the 16 vertex array addresses go */
    uint32_t fmt[16];           /* the 16 array formats (stride << 8 | count << 4 | type) */
    int      pos, col;          /* the arrays with the positions, the corners' colours (R G B A; -1 = none) */
    uint32_t ps_at;             /* the word of w with the position scale, 0 = none found */
    float    ps, us;            /* the positions' scale (x this = the level's own units), the picture places' */
    uint8_t  *attr[16];         /* each used array's values, nv of them */
    uint32_t nv, *idx, nidx;    /* a triangle list */
} CutGroup;

/* How strongly the material glows in the game, 0 to 0xF0: its stencil number, which the game's glow takes it from (312 materials: lamps, lava, strip lights). */
int cut_glow(const CutGroup *g);

#define CUT_SURFACE_PLAIN 0x03FFE000u           /* plain solid ground (kind 0), as most levels have it */

typedef struct {
    float      scale;           /* the donor's own scale (world units = its units x this) */
    float      lo[3], hi[3];
    float      base[3];         /* the middle of the piece's foot: this point stands on the line's x y z */
    float      light[3];        /* the baked light on the ground round it there (0 to 1), light[0] < 0 = not known: for cut_tint */
    CutGroup   *g;
    int        ng;
    CutPicture *t;
    int        nt;
    float      (*hv)[3];        /* the solid part: corners, triangles, each one's surface number, */
    uint16_t   (*ht)[3], *hs;
    uint32_t   *hk;             /* ... and what that surface is in the donor: its record's first four bytes (kind, flags) */
    int        nhv, nht;        /* (nht 0 = nothing solid: you walk through it) */
    int        *part, nparts;   /* and its parts, near triangles together: part i = triangles part[i] up to part[i + 1] */
} CutPiece;

/* The piece of `line` (its level is the one opened). 0, or -1 with `why`. */
int  cut_piece(CutLevel *l, const CutLine *line, CutPiece *out, char *why, size_t cap);
void cut_free(CutPiece *p);

/* The piece as one block of bytes (malloc'd) and back (0 = fine): a file in the player's cache. */
uint8_t *cut_pack(const CutPiece *p, size_t *n);
int      cut_unpack(const uint8_t *b, size_t n, CutPiece *out);

/* For drawing it: corner i of group g: its place (donor's units), the place on the picture g->colour, its colour (R G B A, 0 to 1). */
void cut_corner(const CutPiece *p, const CutGroup *g, uint32_t i, float *pos, float *uv, float *rgba);
/* A point of the piece (donor's units) where it stands on the map. */
void cut_stand(const CutLine *line, const CutPiece *p, const float *in, float *out);
/* The line's turn: yaw x tilt x lean, three rows (a direction d becomes r[0..2] . d, r[3..5] . d, r[6..8] . d). */
void cut_turn(const CutLine *line, float r[9]);

/* ---- light ---- */

/* The baked light on the ground round a point of the level (0 to 1 each; radius 250 is good; further away when there is none so near). 1, or
 * 0 = no ground with baked light there. */
int  cut_light_at(CutLevel *l, const float *at, float radius, float *rgb);
/* The line's three numbers: from the light there (CutPiece.light) to the light here; strength 0 = as it is, 1 = all the way, 0.5 is good. */
void cut_tint(const float *there, const float *here, float strength, float *tint);
/* A DXT1 picture's colours times c. */
void cut_tint_dxt1(uint8_t *b, uint32_t n, const float *c);

/* ---- memory ---- */

/* What the pieces of a map take in the game, in bytes; the limit is CUT_MEMORY_MAX. line[i] / p[i]: each asset line and its piece
 * (NULL = none; lines of the same piece give the same pointer). fits[i] (may be NULL) = 1 when line i still fits: the game leaves
 * out exactly the others (all lines of a piece in one light together). Returns the bytes of the lines that fit; *all (may be NULL)
 * what every line together would take. */
uint32_t cut_memory(const CutLine *line, const CutPiece *const *p, int n, uint8_t *fits, uint32_t *all);

#ifdef __cplusplus
}
#endif
#endif
