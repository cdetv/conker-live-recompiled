/* What a pose holds (to-do 515; photo_pose.c). The user (2026-12-26): "fix the fingers/remove the item if it doesn't
 * match", "Try to bring their models back" (the magazine of Reading, the balls of Juggling).
 *
 * In play the take-out clips' key events make those things (attachment types 28 and 43) and callback 5 (0x00079050)
 * keeps them only while his real animation is the fidget's. A pose is a layer over his own animation, so they are made
 * here with no callback, as weapon_models.c makes its slots:
 *   0x000777D0 makes the record (its model with bones), 0x00086C60 gives it its clip, 0x00036E90 the clip's moment (the
 *   game copies the body clip's fraction there each frame, so do we), 0x00086B30 works its bones out from the root
 *   (0x002F7870 with flag 0x40, else the plain bone), byte +8 = placed: the draw waits for it.
 * What else he holds is hidden (+0x20: the draw passes it by, the game goes on placing it) and shown again with the pose's
 * end. Fingers: his hands are models of their own (0x8F right, 0x90 left) with clips of their own; the game has one for
 * three poses of the list and the plain hand (R / LHAND_STATIC, or his body's own part) for all the others.
 * Game thread only. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"
#include "photo_pose_props.h"

extern void sub_00036E90(void);
extern void sub_00076AD0(void);
extern void sub_000777D0(void);
extern void sub_00086B30(void);
extern void sub_00086C60(void);
extern void sub_002F77D0(void);
extern void sub_002F7870(void);
extern int conker_model_status(const char *path);       /* recomp_manual.c: -1 = neither loaded nor carved */

#define ATT_HEAD    0x00847200u
#define CHAR_ID     0x10Bu
#define REC_MODEL   0x02u
#define REC_BONE    0x04u
#define REC_PLACED  0x08u
#define REC_HIDDEN  0x20u
#define REC_MODELP  0x54u
#define REC_ROOT    0x70u
#define REC_SKEL    0xC4u
#define REC_TAG     0xD0u
#define REC_ARG     0xDCu
#define REC_NEXT    0xE0u
#define TAG         0x504F5345u     /* "POSE" */
#define R_WRIST     0x005D58C4u     /* the bones' names in the game */
#define L_WRIST     0x005D58BCu
#define BODY        0x005D5828u
#define M_HAND_R    0x8Fu
#define M_HAND_L    0x90u
#define M_BALLS     0x83u

typedef struct {
    const char *pose;               /* the body's clip */
    uint32_t model, bone, flags, skel;
    const char *clip;               /* below aid\anim */
} Prop;
static const Prop s_props[] = {
    { "readspornmag", 0x88u, R_WRIST, 0x40u, 5u, "attach\\Magazine\\magread" },
    { "juggletrick1", M_BALLS, BODY, 0x40u, 0u, "attach\\JugglingBalls\\juggletrick1" },
    { "headscratch", M_HAND_R, R_WRIST, 0u, 0x0Du, "attach\\ConkerHands\\RHEADSCRATCH" },
    { "headscratch", M_HAND_L, L_WRIST, 0u, 0x0Eu, "attach\\ConkerHands\\LHEADSCRATCH" },
    { "hungoverstance", M_HAND_R, R_WRIST, 0u, 0x0Du, "attach\\ConkerHands\\RHUNGOVER" },
    { "hungoverstance", M_HAND_L, L_WRIST, 0u, 0x0Eu, "attach\\ConkerHands\\LHUNGOVER" },
    { "fingerpoint", M_HAND_R, R_WRIST, 0u, 0x0Du, "attach\\ConkerHands\\RFINGERPOINT" },
    { "fingerpoint", M_HAND_L, L_WRIST, 0u, 0x0Eu, "attach\\ConkerHands\\LFINGERPOINT" },
};
#define NPROPS ((int)(sizeof s_props / sizeof s_props[0]))
#define HIDE_MAX 16

static uint32_t s_rec[NPROPS];
static struct { uint32_t rec; uint8_t was; } s_hid[HIDE_MAX];
static int s_nhid;
static uint32_t s_static[2];        /* the game's own hand records given the plain hand */

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

typedef struct { uint32_t eax, ecx, edx, ebx, esi, edi, esp, ebp; } R;
static R keep(void)
{
    const R r = { g_eax, g_ecx, g_edx, g_ebx, g_esi, g_edi, g_esp, g_ebp };
    return r;
}

static uint32_t back(const R *r)
{
    const uint32_t ret = g_eax;
    g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx;
    g_esi = r->esi; g_edi = r->edi; g_esp = r->esp; g_ebp = r->ebp;
    return ret;
}

static void push(uint32_t v)
{
    g_esp -= 4u;
    MEM32(g_esp) = v;
}

/* The game's list still has it: a level change or the game may have freed it. */
static int alive(uint32_t rec)
{
    uint32_t a = MEM32(ATT_HEAD);
    for (int n = 0; rec && va_ok(a) && n < 4096; n++, a = MEM32(a + REC_NEXT))
        if (a == rec)
            return 1;
    return 0;
}

static uint32_t bone_of(uint32_t c, uint32_t name)
{
    const R r = keep();
    push(name);
    g_eax = c;
    push(0);
    sub_002F77D0();
    return back(&r);
}

static int hand(uint32_t model)
{
    return model == M_HAND_R || model == M_HAND_L;
}

static void clip_set(uint32_t rec, const char *clip)
{
    const R r = keep();
    uint32_t at, key = 2166136261u;
    const char *p;

    if (!va_ok(MEM32(rec + REC_SKEL)))
        return;
    for (p = clip; *p; p++)
        key = (key ^ (uint8_t)*p) * 16777619u;
    at = g_esp = (g_esp - 160u) & ~3u;
    memcpy((void *)XBOX_PTR(at), clip, strlen(clip) + 1);
    push(1);                        /* stops at its end */
    push(0);                        /* blend, speed: 0.0 */
    push(0);
    push(key | 1u);
    push(MEM32(rec + REC_SKEL));
    g_eax = at;
    push(0);
    sub_00086C60();
    back(&r);
}

static int clip_here(const char *clip)
{
    char path[200];
    snprintf(path, sizeof path, "aid\\anim\\%s\\default.rba", clip);
    return conker_model_status(path) != -1;
}

static uint32_t rec_make(uint32_t c, const Prop *p, uint32_t bone)
{
    const R r = keep();
    const uint32_t a[15] = { c, p->model, bone, p->flags | 8u, 0, 0, 0, 0xFFFFFFFFu, 0, p->skel, 0, 0, TAG, 0, 0 };
    uint32_t ids, rec;

    push(0);
    push(0);
    ids = g_esp;                    /* its four animation ids: none */
    for (int i = 14; i >= 0; i--)
        push(a[i]);
    push(0);
    g_eax = ids;
    sub_000777D0();
    rec = back(&r);
    return va_ok(rec) ? rec : 0;
}

static void rec_remove(uint32_t rec)
{
    const R r = keep();
    push(0);
    push(rec);
    push(0);
    sub_00076AD0();
    back(&r);
}

/* Everything he holds but ours: hidden. Again each frame: with the world running a new one may come. */
static void hide_held(uint32_t c, uint32_t right, uint32_t left)
{
    uint32_t a = MEM32(ATT_HEAD);
    for (int n = 0; va_ok(a) && n < 4096; n++, a = MEM32(a + REC_NEXT)) {
        const uint32_t model = MEM16(a + REC_MODEL), bone = MEM16(a + REC_BONE);
        if (MEM8(a) != MEM8(c + CHAR_ID) || MEM32(a + REC_TAG) == TAG || hand(model) || MEM8(a + REC_HIDDEN)
            || (bone != right && bone != left && model != M_BALLS) || s_nhid >= HIDE_MAX)
            continue;
        s_hid[s_nhid].rec = a;
        s_hid[s_nhid++].was = 0;
        MEM8(a + REC_HIDDEN) = 1;
        fprintf(stderr, "[POSE] what he holds is hidden (model 0x%X)\n", model);
    }
}

void pose_props_off(uint32_t c)
{
    (void)c;
    for (int i = 0; i < NPROPS; i++) {
        if (alive(s_rec[i]) && MEM32(s_rec[i] + REC_TAG) == TAG)
            rec_remove(s_rec[i]);
        s_rec[i] = 0;
    }
    for (int i = 0; i < s_nhid; i++)
        if (alive(s_hid[i].rec))
            MEM8(s_hid[i].rec + REC_HIDDEN) = s_hid[i].was;
    s_nhid = 0;
    s_static[0] = s_static[1] = 0;  /* (his own clip chooses their fingers again with the world's next frame) */
}

void pose_props_on(uint32_t c, const char *clip)
{
    const uint32_t right = bone_of(c, R_WRIST), left = bone_of(c, L_WRIST);
    uint32_t a = MEM32(ATT_HEAD);
    int game_hands = 0;

    pose_props_off(c);
    hide_held(c, right, left);
    for (int n = 0; va_ok(a) && n < 4096; n++, a = MEM32(a + REC_NEXT))
        if (MEM8(a) == MEM8(c + CHAR_ID) && hand(MEM16(a + REC_MODEL)) && MEM32(a + REC_TAG) != TAG && game_hands < 2)
            s_static[game_hands++] = a;
    for (int i = 0; i < NPROPS; i++) {
        const Prop *p = &s_props[i];
        const uint32_t bone = p->bone == R_WRIST ? right : p->bone == L_WRIST ? left : bone_of(c, p->bone);
        if (strcmp(p->pose, clip) || !clip_here(p->clip))
            continue;
        if (hand(p->model) && game_hands) {     /* the game's own hand models get the pose's fingers */
            for (int k = 0; k < 2; k++)
                if (s_static[k] && MEM16(s_static[k] + REC_MODEL) == p->model) {
                    clip_set(s_static[k], p->clip);
                    s_static[k] = 0;
                }
            continue;
        }
        if (!(s_rec[i] = rec_make(c, p, bone)))
            continue;
        clip_set(s_rec[i], p->clip);
        fprintf(stderr, "[POSE] %s made (model 0x%X)\n", p->clip, p->model);
    }
    for (int k = 0; k < 2; k++)
        if (s_static[k])
            clip_set(s_static[k], MEM16(s_static[k] + REC_MODEL) == M_HAND_R ? "attach\\ConkerHands\\RHAND_STATIC"
                                                                             : "attach\\ConkerHands\\LHAND_STATIC");
}

/* The record's bones for the body as it stands now, its clip at the same moment. */
static void place(uint32_t c, uint32_t rec, float at)
{
    const uint32_t skel = MEM32(rec + REC_SKEL), model = MEM32(rec + REC_MODELP), bone = MEM16(rec + REC_BONE);
    const uint32_t meshes = va_ok(model) && va_ok(MEM32(model + 0x24u)) ? MEM32(MEM32(model + 0x24u) + 8u) : 0u;
    R r = keep();

    if (!va_ok(skel))
        return;
    if (va_ok(MEM32(skel))) {
        const float x1 = g_xmm1.f[0];
        g_eax = MEM32(skel);
        g_edx = 0;
        g_xmm1.f[0] = at;
        push(0);
        sub_00036E90();
        back(&r);
        g_xmm1.f[0] = x1;
    }
    if (MEM8(rec + 7u) & 0x40u) {
        uint32_t out = g_esp = (g_esp - 80u) & ~15u, m;
        push(c);
        g_eax = out;
        g_edx = bone;
        push(0);
        sub_002F7870();
        m = g_eax;
        if (va_ok(m))
            memcpy((void *)XBOX_PTR(rec + REC_ROOT), (void *)XBOX_PTR(m), 64u);
        back(&r);
    } else {
        memcpy((void *)XBOX_PTR(rec + REC_ROOT), (void *)XBOX_PTR(MEM32(c + 0x3C8u) + bone * 64u), 64u);
    }
    MEM32(skel + 4u) = rec + REC_ROOT;
    push(0);
    push(MEM32(rec + REC_ARG));
    push(meshes);
    push(rec);
    push(0);
    push(0);
    g_esi = skel;
    sub_00086B30();
    back(&r);
    MEM8(rec + REC_PLACED) = 1;
}

void pose_props_place(uint32_t c, float at)
{
    uint32_t a = MEM32(ATT_HEAD);

    if (!va_ok(MEM32(c + 0x3C8u)))
        return;
    hide_held(c, bone_of(c, R_WRIST), bone_of(c, L_WRIST));
    for (int n = 0; va_ok(a) && n < 4096; n++, a = MEM32(a + REC_NEXT))
        if (MEM8(a) == MEM8(c + CHAR_ID) && (MEM32(a + REC_TAG) == TAG || hand(MEM16(a + REC_MODEL))))
            place(c, a, at);
}
