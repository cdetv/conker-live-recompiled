/* Shared by map_pieces.c and, on the branch worktree-berri-research, the editor's berri_edit.c only (to-do 444); the rest of
 * the game's interface: map_pieces.h. */
#ifndef MAP_PIECES_INT_H
#define MAP_PIECES_INT_H

#include <stdint.h>

float berri_level_scale(void);

#define BLOCK_BYTES  (2u * 1024u * 1024u)
#define MAX_OPS      2048               /* (check.cpp of the Berri Editor knows it) */
#define MAX_TRIS     8192
#define MAX_PIECES   4096
#define CLIP_MAX     6                  /* clip planes (a box cut's four sides) */
#define OBJECT_MAX   3000u              /* more connected triangles than this: not one object */

enum { OP_DRAW, OP_HIDE, OP_HITS, OP_NOHITS, OP_TRI, OP_DRAWTRI, OP_ZONECOPY, OP_WHEN, OP_SHADE, OP_ASSET, OP_CHARPOS, OP_CHAROFF, OP_CHARADD, OP_OBJADD, OP_OBJPOS, OP_LOCPOS, OP_SAY, OP_CHARYAW };
#define WHEN_TIMER 0xFFFFFFFFu      /* an OP_WHEN's surface: a timer, seconds in minlen (night 5) */
#define WHEN_DEAD  0xFFFFFFFEu      /* ... Conker died: the lives count (s8 at 0x008761F8) went down */

typedef struct {
    int kind;
    uint32_t piece;
    float box[6];
    float m[12];
    float minlen;                   /* hits, nohits: longest edge at least this long */
    float maxlen;                   /* ... and at most this long */
    float tri[9];                   /* tri: three corners */
    unsigned surface;
    unsigned idx[24], nidx;         /* drawtri: vertex numbers of the piece's buffer */
    char cmd[96];                   /* when: the console line to run */
    float clip[CLIP_MAX][4];        /* the clip planes in force (draw, hide, hits, nohits) */
    int nclip;
    int caps;                       /* "caps 1" in force: cut ends covered (night 5) */
} Op;

enum { J_W16, J_W32, J_HID, J_AFTER, J_OBJF, J_ALIVE };
typedef struct {
    uint32_t off, pb, arr[16], fmt[16];
    uint32_t begin, tail;           /* its BEGIN_END(strip) and BEGIN_END(0) words */
    uint32_t after;                 /* where our last block goes on to */
    uint32_t *idx;                  /* the strips' vertex numbers, one strip after another */
    uint32_t n;
    uint8_t *tf;                    /* per position: bit 0 = odd place in its own strip (winding
                                       turned), bit 1 = no triangle starts here (its strip ends) */
    int nstrips;
    uint8_t *hid;                   /* per strip position: the triangle starting here is hidden */
    uint8_t *sel;                   /* ... is selected (the editor's multi-select) */
    float box[6];
    int skip;                       /* its corners don't fit its own box (the sky): not for the tool */
    float pscale;                   /* world units per position unit: differs per level (field 1/4,
                                       Windmill 1), found from the piece's own box */
    uint32_t spb;                   /* its ndStaticPushBuffer node (an ancestor, or beside it) */
    int ps;                         /* the array slot of its positions (0 mostly; the Windmill's
                                       leaves: 1; night 5) */
    int spb_side;                   /* 1: the buffer is beside it, not above (night 5) */
    int slot;                       /* the pass it is drawn in: 0, or 1 the see-through one */
} Piece;
#define POLY_MAX 16
typedef struct { float w[3]; } Bary;
typedef struct { uint16_t v[3]; float w[3]; } OV;  /* an output vertex: a blend of source vertices */
/* What op_draw wrote for one piece, for an edit object that is moved again later. */
typedef struct {
    int pc;                         /* the source piece */
    uint32_t pos;                   /* our position stream (s16 x, y, z; stride 6) */
    uint32_t nrm, nrm_stride, nrm_src;  /* our packed normals, their stride, the source's array */
    uint32_t nv;
    OV *ov;                         /* what each of ours is made of (source vertices, weights) */
    uint32_t *tri, nt;              /* our triangles, in our vertex numbers (picking) */
    float box[6];                   /* the source box (the recipe's) */
    uint32_t tri_word, restore_word;    /* in our block: the triangles' first word, the arrays' put back */
} EdPart;
#define level_scale berri_level_scale

/* map_pieces.c's own, used by the editor too. */
extern const float mpc_identity[12];
extern Op mpc_ops[MAX_OPS];             /* what the level's text changes */
extern int mpc_nops, mpc_level;
extern uint32_t mpc_block, mpc_used;    /* our 2 MB of guest memory for this level, how much of it is taken */
extern Piece *mpc_pc;                   /* the piece cache */
extern int mpc_npc, mpc_all_read;
extern uint32_t mpc_w;                  /* where the next command word goes */
extern float mpc_clip[CLIP_MAX][4];
extern int mpc_nclip, mpc_caps;
extern EdPart *mpc_draw_out;            /* set: op_draw fills it */
extern uint32_t mpc_ntri, mpc_lost;     /* new collision triangles gathered; how many didn't fit any more */
extern float (*mpc_cap)[9];             /* set: op_hits keeps each copied triangle's corners here */
extern uint32_t mpc_capn, mpc_capmax;
extern int mpc_quiet;                   /* the collision preview's dry runs: no log */
extern int mpc_pending;                 /* the level's data isn't in place yet: not applied */

int mpc_block_ready(void);
uint32_t mpc_b_alloc(uint32_t n, uint32_t align);
void mpc_xform(const float *m, const float *p, float *q);
int16_t mpc_s16_of(float v);
void mpc_w32(uint32_t a, uint32_t v);
int mpc_piece_slot(uint32_t node);
uint32_t mpc_spb_data(uint32_t spb, int slot);
int mpc_node_is(uint32_t node, const char *name);
int mpc_pb_arrays(uint32_t pb, uint32_t upto, uint32_t *arr, uint32_t *fmt);
Piece *mpc_piece_get(uint32_t sg, uint32_t off, int quiet);
void mpc_set_after(Piece *p, uint32_t v);
void mpc_pos_of(const Piece *p, uint32_t v, float *q);
int mpc_tri_at(const Piece *p, uint32_t i, uint32_t *t);
int mpc_tri_in_box(const Piece *p, const uint32_t *t, const float *box);
void mpc_put(uint32_t v);
void mpc_put_indices(const uint32_t *ix, uint32_t n);
uint32_t mpc_jump_to(uint32_t va);
int mpc_clip_tri(const float (*q)[3], int outside, Bary *polys, int *cnt);
int mpc_tri_touches(const float (*q)[3]);
void mpc_normal_xform(const float *m, uint32_t w, uint32_t *out);
void mpc_ov_pos(const Piece *p, const OV *o, float *q);
uint32_t mpc_ov_nrm(uint32_t base, uint32_t stride, const OV *o);
void mpc_op_draw(uint32_t sg, uint32_t off, const float *box, const float *m);
void mpc_op_hide(uint32_t sg, uint32_t off, const float *box);
uint32_t mpc_level_mesh(void);
void mpc_op_hits2(uint32_t mesh, const float *box, float minlen, float maxlen, const float *m, int outside);
void mpc_op_hits(uint32_t mesh, const float *box, float minlen, float maxlen, const float *m);
void mpc_op_nohits(uint32_t mesh, const float *box, float minlen, float maxlen);
void mpc_hits_finish(uint32_t mesh);

/* The editor's hooks, NULL without it: every guest word an action changes (its undo), the words of a recipe only it knows, and
 * the moment everything was applied. */
extern void (*mpc_log)(uint8_t kind, int pc, uint32_t a, uint32_t oldv, uint32_t newv);
extern void (*mpc_ed_op)(uint32_t sg, const Op *o);
extern void (*mpc_ed_applied)(void);

#endif
