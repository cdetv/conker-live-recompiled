/*
 * The Weapon Selector's spinning models (to-do 192 stage 4, docs/weapon-selector.md
 * "Stage 4"): each wheel slot shows its weapon's own held model, turning, drawn by the
 * game's own attachment draw into the toolkit's offscreen picture, which the wheel
 * (weapon_wheel.cpp) lays over its slots.
 *
 * How (Ghidra 2026-12-08, conker-notes the same day):
 *   - A held prop is an attachment record (0xF0 bytes, list [0x00847200]) made by
 *     0x000777D0 (the owner character, the model, the bone, flags, ..., eax = 4 anim
 *     ids), which loads its model at once by name (0x00076A70 -> 0x00076970 -> the
 *     load-and-wait 0x00086490; outside its level from the carved cache, through the
 *     attachment guard in recomp_manual.c). Flags 4: two matrices of its own at
 *     [rec+0x60] (one per half of the frame's double buffer [0x007FA230]); 8: made even
 *     when the owner has one with that model already.
 *   - attach_draw 0x000780E0 (cdecl: the record, the owner, the view, the pass: 0
 *     opaque, 1 blended) draws it with the owner's light (at his spot) and fade
 *     (owner +0xC7 + view), its world matrix [rec+0x60] + [0x007FA230] x 64 (4 x 4
 *     floats, row vectors), the camera's matrices; nothing drawn while +0x20 is set,
 *     which also keeps the game's own loops off it.
 *
 * Ours: one record a slot on Conker, made when the wheel first opens in a level (game
 * thread, the frame's start: weapon_models_frame), hidden; looked for in the list
 * every frame (a load or a respawn takes his attachments off: made again at the next
 * open), taken off when the cheat goes off. While the wheel shows, the world draw's
 * layer 2 (recomp_manual.c's sub_000D9950: after the attachment loop, before the HUD)
 * puts NV_HOST_FX_OFFSCREEN round weapon_models_draw, which draws each record
 * unhidden with a matrix that puts it in front of the camera where its slot is on the
 * picture (the overlay's weapon_models_layout: the slots' -1..1 spots on the frame),
 * turning about the camera's up with a small tilt toward the eye.
 *
 * The models (attach model ids, 0x006A6108 + id x 4): the weapons' own held models;
 * Open Hand Conker's own right hand (ConkerRightHand, the model the game hangs on his
 * wrist for hand poses), the pee his beer bottle from TrainingLevel's Scene 15
 * (effects_models_conkers_bottle_right; W-17, the user 2026-12-08: "something that is
 * explicitly alcohol"; carved from the field for any level).
 *
 * Switch: RECOMP_WSEL_MODELS=0 (no models: the names in the slots, as before).
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "dev_logs.h"
#include "weapon_select.h"

extern void sub_000777D0(void);     /* make an attachment record (and load its model) */
extern void sub_000780E0(void);     /* attach_draw (cdecl: record, owner, view, pass) */
extern void sub_00076AD0(void);     /* attach_remove (cdecl: record, 0) */
extern void sub_00086B30(void);     /* a bound model's bones from its root matrix (esi = its skeleton) */
extern void sub_002F7B90(void);     /* show a part of a character's model by name (eax = it; cdecl: the name) */
extern void sub_002F7BE0(void);     /* ... hide it */

#define PLAYER      0x0084A5F8u     /* the character array; the first is Conker */
#define ATT_HEAD    0x00847200u
#define FRAME_HALF  0x007FA230u     /* byte: which matrix of a pair this frame draws */
#define RENDER_CAM  0x0084B868u     /* inverse view: right +0x50, up +0x60, back +0x70, eye +0x80;
                                       projection x / y scale +0x90 / +0xA4 */
#define CHAR_ID     0x10Bu          /* the character's attachment id (records' +0) */
#define CHAR_FADE   0xC7u           /* + view: 0xFF opaque */
#define REC_MODEL   0x02u
#define REC_HIDDEN  0x20u
#define REC_MODELP  0x54u
#define REC_MATS    0x60u
#define REC_ROOT    0x70u           /* a model with bones: its root matrix, as its skeleton reads it */
#define REC_SKEL    0xC4u           /* ... and its skeleton block (+4 -> the root, +8 worked out) */
#define REC_SKEL_ARG 0xDCu          /* passed along to 0x00086B30 */
#define REC_TAG     0xD0u           /* ours: WM_TAG; +0xD4 the slot */
#define REC_NEXT    0xE0u
#define WM_TAG      0x344C5357u     /* "WSL4" */
#define PART_HANDS  0x005E990Cu     /* "HANDS": the game's own name of his hands' part */
#define RETRY_MS    5000u           /* a model that didn't come: tried again after this */

/* Per slot (weapon_select.h's order): its model and how the game makes its record
 * (the attachment type part that holds it in the game, table 0x0059BBD0: mode 1 =
 * a plain model loaded by name; mode 2 = a model with bones of its own, loaded with
 * its skeleton block [rec+0xC4] (skeleton byte part +0xC, flags part +0xD); its
 * bones are worked out from the root matrix [rec+0x70] by 0x00086B30, which the
 * game runs in attach_update_all 0x00076F10 from his hand, and we run again from
 * ours just before each draw), its size (world units from the model's middle to its
 * farthest part, as drawn: the slot fills to it), the model's middle (its own axes,
 * from where it is held), and the turn that shows its side first (degrees about its
 * x, y, z). Sizes and middles measured from the picture (models.ps1 -Measure). */
typedef struct {
    uint16_t model;
    uint8_t mode, skel, flags;
    float r;
    float mid[3];
    float rot[3];
} WmModel;

/* Sizes and middles measured 2026-12-08 (models.ps1 -Measure, each alone, the field):
 * extents x / y / z pan 147 89 226, bat 66 88 231, slingshot 59 82 23, flaming 64 25 93,
 * knives 89 102 156, toilet paper 279 279 279, shotgun 41 86 240, SMG 46 108 126, crossbow
 * 197 44 262, bazooka 101 86 222, the hands 26-27 42 39-47. The long ones lean 30 degrees
 * (about their x) so their turn never shows them end on. */
static const WmModel s_models[WSEL_COUNT] = {
    { 0x281, 2, 0, 0x40, 142.0f, {   0.0f, 43.4f, 113.1f }, { -30.0f, 0.0f, 0.0f } },  /* Frying Pan: FryingPanBound (type 275) */
    { 0x280, 2, 0, 0x40, 128.0f, {  22.3f, 32.9f, 107.7f }, { -30.0f, 0.0f, 0.0f } },  /* Baseball Bat: BaseballBat (272) */
    { 0x26F, 2, 0, 0x40,  52.0f, {   2.1f, 17.0f,   2.1f }, {   0.0f, 0.0f, 0.0f } },  /* Slingshot: SPCatapult (263) */
    { 0x011, 1, 0, 0x00,  58.0f, {  64.5f, 43.5f,  14.6f }, {   0.0f, 0.0f, 0.0f } },  /* Flaming Slingshot: catapult (8) */
    { 0x022, 1, 0, 0x00, 103.0f, {  78.5f, 30.7f,  42.3f }, {   0.0f, 0.0f, 0.0f } },  /* Throwing Knives: knivesleft (41) */
    { 0x029, 1, 0, 0x00, 241.0f, {  31.9f, -70.3f, 75.6f }, {   0.0f, 0.0f, 0.0f } },  /* Toilet Paper: bogroll (61) */
    { 0x287, 2, 0, 0x40, 129.0f, {   0.0f, -1.2f,  37.0f }, { -30.0f, 0.0f, 0.0f } },  /* Shotgun: Blunderbuss (276) */
    { 0x255, 2, 0, 0x40,  86.0f, { -12.3f, -0.7f,  50.6f }, {   0.0f, 0.0f, 0.0f } },  /* SMG: SPUzi (244) */
    { 0x258, 2, 0, 0x40, 165.0f, { -18.1f,  7.2f,  47.5f }, { -30.0f, 0.0f, 0.0f } },  /* Crossbow: VanHelsingCrossbow (137) */
    { 0x22B, 2, 0, 0x40, 129.0f, {  -7.9f, 36.6f,  17.2f }, { -30.0f, 0.0f, 0.0f } },  /* Bazooka: MPBazookaWWII (214) */
    /* The hands a little smaller than measured: their fur reaches past the box. */
    /* W-17 (the user 2026-12-08): Conker's beer bottle from TrainingLevel's Scene 15 (a plain model;
     * measured 2026-12-08: extents 34.5 28.8 74.8, its long axis z: stood up, neck on top). Was his
     * left hand, ConkerLeftHand 0x090. */
    { 0x206, 1, 0, 0x00, 44.0f, { -40.0f, 35.9f,   8.8f }, { -90.0f, 0.0f, 0.0f } },  /* Pee: effects_models_conkers_bottle_right */
    { 0x08F, 2, 13, 0x00, 39.0f, { -53.1f, 45.2f,   4.5f }, {   0.0f, 0.0f, 0.0f } },  /* Open Hand: ConkerRightHand (65) */
};

#define FILL        0.95f           /* the share of a slot's radius a model's size fills */
#define HOT_GROW    1.15f           /* weapon_wheel.cpp's: the slot pointed at is that much bigger */
#define TILT_DEG    18.0f           /* toward the eye */
#define SPIN_DEG_S  100.0f
#define SPIN_STEP   30.0f           /* each slot's turn ahead of the one before */

static uint32_t s_rec[WSEL_COUNT];      /* game thread */
static DWORD    s_failed_at[WSEL_COUNT];
static volatile LONG s_ready[WSEL_COUNT];   /* read by the overlay */
static uint32_t s_owner;                /* the character they were made on */

/* The overlay's slots (weapon_models_layout): the frame's -1..1 spot and the slot's
 * radius in the frame's height (-1..1 units). */
typedef struct { float x, y, r; } WmSpot;
static WmSpot s_spot[WSEL_COUNT];
static volatile LONG s_spots;           /* how many are set */

/* Live tuning (weapon_models_tune, the console's `weapon model`): overrides of the table. */
static WmModel s_tune[WSEL_COUNT];
static int s_tuned[WSEL_COUNT];
/* `weapon model spin <deg>` / `tilt <deg>`: every slot held at that turn (measuring); NAN = turning. */
static float s_fix_spin = NAN, s_fix_tilt = NAN;
static volatile LONG s_solo = -1;       /* `weapon model solo <w>`: only that slot drawn (measuring) */
/* The depth and projection each slot was last drawn with (for `weapon model dump`). */
static float s_drawn_z[WSEL_COUNT], s_drawn_m00, s_drawn_m11;

extern void xbox_GpuOffscreenDump(const char *path);    /* the toolkit */

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static int on(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("RECOMP_WSEL_MODELS");
        v = !(e && *e == '0');
    }
    return v;
}

static int log_on(void)
{
    return dev_log(DLOG_WEAPON);
}

static const WmModel *model_of(int w)
{
    return s_tuned[w] ? &s_tune[w] : &s_models[w];
}

/* Conker's own hand models (ConkerLeftHand 0x090, ConkerRightHand 0x08F): their records live only
 * while the wheel shows (W-20, weapon_models_frame). */
static int model_is_hand(int w)
{
    return s_models[w].model == 0x08Fu || s_models[w].model == 0x090u;
}

/* Still in the attachment list as ours, on the owner? */
static int rec_alive(uint32_t rec, int w)
{
    uint32_t a = MEM32(ATT_HEAD);
    for (int n = 0; va_ok(a) && n < 4096; n++, a = MEM32(a + REC_NEXT))
        if (a == rec)
            return MEM32(a + REC_TAG) == WM_TAG && MEM32(a + REC_TAG + 4u) == (uint32_t)w
                   && MEM8(a) == MEM8(s_owner + CHAR_ID) && va_ok(MEM32(a + REC_MODELP));
    return 0;
}

static void rec_remove(uint32_t rec, uint32_t owner);

/* W-20's leftover (his hands gone while the wheel shows): the game hides a character's HANDS part
 * when a record of a hand model (ConkerRightHand 0x08F, ConkerLeftHand 0x090) is made on him
 * (0x00078AD0 after the attachment maker 0x000777D0) and shows it when one is taken off
 * (0x00078D40 from attach_remove): a posed hand (his drink, a wave) stands in for his own. Open
 * Hand's slot record is such a record, so his hands went for as long as the wheel showed. Ours
 * shouldn't count: after ours is made his hands are shown again, unless one of the game's own is on
 * him (then they stay hidden for it), and after ours is taken off they are hidden again if one of
 * the game's own is still on him (its removal shows them). RECOMP_WSEL_HANDS=0 = as found. */
static int hands_fix(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("RECOMP_WSEL_HANDS");
        v = !(e && *e == '0');
    }
    return v;
}

static int model_hand(uint32_t model)
{
    return model == 0x08Fu || model == 0x090u;
}

/* A hand record of the game's own on c (not one of ours). */
static int game_hand_on(uint32_t c)
{
    uint32_t a = MEM32(ATT_HEAD);
    for (int n = 0; va_ok(a) && n < 4096; n++, a = MEM32(a + REC_NEXT))
        if (MEM8(a) == MEM8(c + CHAR_ID) && model_hand(MEM16(a + REC_MODEL)) && MEM32(a + REC_TAG) != WM_TAG)
            return 1;
    return 0;
}

static void hands_part(uint32_t c, int show)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;

    g_eax = c;
    g_esp -= 4u; MEM32(g_esp) = PART_HANDS;
    g_esp -= 4u; MEM32(g_esp) = 0u;     /* return address (cdecl: the name popped with the registers) */
    if (show)
        sub_002F7B90();
    else
        sub_002F7BE0();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
}

static uint32_t rec_make(uint32_t c, int w)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;
    const WmModel *md = &s_models[w];
    const uint32_t args[15] = {
        c, md->model, 0u /* bone */,
        /* never refused as a second (8); a plain model: matrices of its own (4) */
        (uint32_t)md->flags | 0x08u | (md->mode == 1 ? 0x04u : 0u),
        0u, 0u, 0u /* frames: for good */, 0xFFFFFFFFu /* no type */, 0u /* no callback */,
        md->mode == 2 ? (uint32_t)md->skel : 0xFFFFFFFFu /* with its skeleton, or by name */,
        0u, 0u, WM_TAG, (uint32_t)w, 0u
    };
    uint32_t ids, rec;

    g_esp -= 8u;                        /* its four animation ids: none */
    MEM32(g_esp) = 0u;
    MEM32(g_esp + 4u) = 0u;
    ids = g_esp;
    for (int i = 14; i >= 0; i--) {
        g_esp -= 4u;
        MEM32(g_esp) = args[i];
    }
    g_esp -= 4u;
    MEM32(g_esp) = 0u;                  /* return address */
    g_eax = ids;
    sub_000777D0();
    rec = g_eax;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
    if (!va_ok(rec))
        return 0;
    if (!va_ok(MEM32(rec + REC_MODELP)) || !va_ok(MEM32(rec + (md->mode == 2 ? REC_SKEL : REC_MATS)))) {
        rec_remove(rec, c);             /* made but not drawable: not left on his hand */
        return 0;
    }
    MEM8(rec + REC_HIDDEN) = 1;
    /* Its making hid his hands (hands_fix above): shown again unless the game has a hand on him. */
    if (model_hand(md->model) && hands_fix() && !game_hand_on(c)) {
        hands_part(c, 1);
        if (log_on())
            fprintf(stderr, "[WEAPON] model for %s made: his hands shown again\n", weapon_select_word(w));
    }
    return rec;
}

static void rec_remove(uint32_t rec, uint32_t owner)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;
    const int hand = model_hand(MEM16(rec + REC_MODEL));

    g_esp -= 4u; MEM32(g_esp) = 0u;
    g_esp -= 4u; MEM32(g_esp) = rec;
    g_esp -= 4u; MEM32(g_esp) = 0u;
    sub_00076AD0();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
    /* Its removal showed his hands: hidden again while a hand of the game's own is on him. */
    if (hand && hands_fix() && va_ok(owner) && game_hand_on(owner)) {
        hands_part(owner, 0);
        if (log_on())
            fprintf(stderr, "[WEAPON] hand model taken off: his hands stay hidden for the game's own\n");
    }
}

static void forget(int w)
{
    s_rec[w] = 0;
    InterlockedExchange(&s_ready[w], 0);
}

/* A model's header, once, for tuning its size and middle (log weapon). */
static void say_made(int w, uint32_t rec)
{
    const uint32_t a = MEM32(rec + REC_MODELP);
    const uint32_t m = va_ok(a) ? MEM32(a + 0x24u) : 0u;
    char line[512];
    int n = 0;

    n += snprintf(line + n, sizeof line - (size_t)n, "[WEAPON] model for %s: record %08X, model %03X at %08X",
                  weapon_select_word(w), rec, s_models[w].model, a);
    if (va_ok(m)) {
        n += snprintf(line + n, sizeof line - (size_t)n, ", meshes %08X:", m);
        for (uint32_t o = 0; o < 0x40u && n < (int)sizeof line - 12; o += 4u)
            n += snprintf(line + n, sizeof line - (size_t)n, " %08X", MEM32(m + o));
    }
    fprintf(stderr, "%s\n", line);
}

void weapon_models_frame(int cheat, int wheel_open)
{
    const uint32_t c = MEM32(PLAYER);
    int w;

    if (!on())
        return;
    if (!cheat || !va_ok(c) || (s_owner && c != s_owner)) {
        /* Off (or another Conker: a new level made him again, his old records gone with
         * him): ours off. */
        for (w = 0; w < WSEL_COUNT; w++) {
            if (s_rec[w] && va_ok(s_owner) && rec_alive(s_rec[w], w))
                rec_remove(s_rec[w], s_owner);
            forget(w);
        }
        s_owner = 0;
        if (!cheat || !va_ok(c))
            return;
    }
    for (w = 0; w < WSEL_COUNT; w++)
        if (s_rec[w] && !rec_alive(s_rec[w], w)) {
            if (log_on())
                fprintf(stderr, "[WEAPON] model for %s gone (a load or a respawn)\n", weapon_select_word(w));
            forget(w);
        }
    if (!wheel_open) {
        /* W-20 (the user 2026-12-08: "after switching weapons Conker's hands disappeared. Nothing
         * brought them back until I loaded back into the main menu"): a record of his own hand model
         * kept on him took his hands away once a weapon was put away (seen in Rock Solid: with the
         * slot models on, no hands after the bat went away; with RECOMP_WSEL_MODELS=0 they stayed).
         * So a hand's record lives only while the wheel shows; it is taken off as the wheel closes,
         * before the pick's swap. */
        for (w = 0; w < WSEL_COUNT; w++)
            if (s_rec[w] && model_is_hand(w)) {
                rec_remove(s_rec[w], s_owner);
                forget(w);
            }
        return;
    }
    s_owner = c;
    for (w = 0; w < WSEL_COUNT; w++) {
        uint32_t rec;
        if (s_rec[w] || (s_failed_at[w] && GetTickCount() - s_failed_at[w] < RETRY_MS))
            continue;
        rec = rec_make(c, w);
        if (!rec) {
            s_failed_at[w] = GetTickCount();
            fprintf(stderr, "[WEAPON] no model for %s's slot (model %03X): its name instead\n",
                    weapon_select_word(w), s_models[w].model);
            continue;
        }
        s_failed_at[w] = 0;
        s_rec[w] = rec;
        InterlockedExchange(&s_ready[w], 1);
        if (log_on())
            say_made(w, rec);
    }
}

int weapon_models_ready(int w)
{
    return w >= 0 && w < WSEL_COUNT && on() && s_ready[w];
}

void weapon_models_layout(int w, float x, float y, float r)
{
    if (w < 0 || w >= WSEL_COUNT)
        return;
    s_spot[w].x = x;
    s_spot[w].y = y;
    s_spot[w].r = r;
    if (w + 1 > s_spots)
        InterlockedExchange(&s_spots, w + 1);
}

int weapon_models_wanted(void)
{
    int hot, pick, w;
    float fade;

    if (!on() || s_spots < WSEL_COUNT || !weapon_wheel_view(&hot, &pick, &fade))
        return 0;
    for (w = 0; w < WSEL_COUNT; w++)
        if (s_rec[w])
            return 1;
    return 0;
}

/* Row-vector 3 x 3 products: out = a b. */
static void mul3(float out[3][3], const float a[3][3], const float b[3][3])
{
    float t[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            t[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    memcpy(out, t, sizeof t);
}

static void rot(float m[3][3], int axis, float deg)
{
    const float a = deg * (3.14159265f / 180.0f), c = cosf(a), s = sinf(a);
    const int i = (axis + 1) % 3, j = (axis + 2) % 3;
    memset(m, 0, 9 * sizeof(float));
    m[axis][axis] = 1.0f;
    m[i][i] = c;
    m[i][j] = s;
    m[j][i] = -s;
    m[j][j] = c;
}

/* Slot w's world matrix now (16 floats, row vectors): 0 when the camera isn't there. */
static int slot_matrix(int w, uint32_t cam, float spin, int hot, float out[16])
{
    const WmModel *md = model_of(w);
    const float m00 = MEMF(cam + 0x90u), m11 = MEMF(cam + 0xA4u);
    float r = s_spot[w].r * (w == hot ? HOT_GROW : 1.0f), z, cx, cy;
    float b[3][3], t[3][3], basis[3][3], world[3][3];

    if (!(r > 0.001f) || !(fabsf(m00) > 0.01f) || !(fabsf(m11) > 0.01f) || !(md->r > 0.1f))
        return 0;
    z = md->r * fabsf(m11) / (r * FILL);
    cx = s_spot[w].x * z / m00;
    cy = s_spot[w].y * z / m11;
    /* Its own turn, then the spin about the camera's up, then the tilt toward the eye
     * (camera space: x right, y up, z back). */
    rot(b, 0, md->rot[0]);
    rot(t, 1, md->rot[1]);
    mul3(b, b, t);
    rot(t, 2, md->rot[2]);
    mul3(b, b, t);
    rot(t, 1, isnan(s_fix_spin) ? spin + SPIN_STEP * (float)w : s_fix_spin);
    mul3(b, b, t);
    rot(t, 0, isnan(s_fix_tilt) ? TILT_DEG : s_fix_tilt);
    mul3(basis, b, t);
    for (int k = 0; k < 3; k++)         /* camera space to the world */
        for (int j = 0; j < 3; j++)
            world[k][j] = basis[k][0] * MEMF(cam + 0x50u + 4u * (uint32_t)j)
                        + basis[k][1] * MEMF(cam + 0x60u + 4u * (uint32_t)j)
                        + basis[k][2] * MEMF(cam + 0x70u + 4u * (uint32_t)j);
    for (int k = 0; k < 3; k++) {
        out[k * 4 + 0] = world[k][0];
        out[k * 4 + 1] = world[k][1];
        out[k * 4 + 2] = world[k][2];
        out[k * 4 + 3] = 0.0f;
    }
    for (int j = 0; j < 3; j++) {
        /* the slot's spot, z in front of the eye, less the model's middle turned */
        const float at = MEMF(cam + 0x80u + 4u * (uint32_t)j) + cx * MEMF(cam + 0x50u + 4u * (uint32_t)j)
                       + cy * MEMF(cam + 0x60u + 4u * (uint32_t)j) - z * MEMF(cam + 0x70u + 4u * (uint32_t)j);
        out[12 + j] = at - (md->mid[0] * world[0][j] + md->mid[1] * world[1][j] + md->mid[2] * world[2][j]);
    }
    out[15] = 1.0f;
    s_drawn_z[w] = z;
    s_drawn_m00 = m00;
    s_drawn_m11 = m11;
    return 1;
}

/* A model with bones: its bones worked out again from root matrix m (0x00086B30: esi =
 * the skeleton block, cdecl (0 = work them out, the record, its meshes, [rec+0xDC], the
 * owner: 0, which skips the owner's ragdoll case), as attach_update_all calls it). */
static void bones_from(uint32_t rec, const float m[16])
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;
    const uint32_t skel = MEM32(rec + REC_SKEL), a = MEM32(rec + REC_MODELP);
    const uint32_t meshes = va_ok(a) && va_ok(MEM32(a + 0x24u)) ? MEM32(MEM32(a + 0x24u) + 8u) : 0u;

    for (uint32_t k = 0; k < 16u; k++)
        MEMF(rec + REC_ROOT + 4u * k) = m[k];
    if (!va_ok(skel))
        return;
    MEM32(skel + 4u) = rec + REC_ROOT;
    g_esp -= 4u; MEM32(g_esp) = 0u;
    g_esp -= 4u; MEM32(g_esp) = MEM32(rec + REC_SKEL_ARG);
    g_esp -= 4u; MEM32(g_esp) = meshes;
    g_esp -= 4u; MEM32(g_esp) = rec;
    g_esp -= 4u; MEM32(g_esp) = 0u;
    g_esp -= 4u; MEM32(g_esp) = 0u;     /* return address */
    g_esi = skel;
    sub_00086B30();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
}

static void draw_one(uint32_t rec, uint32_t owner, uint32_t view, uint32_t pass)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;

    g_esp -= 4u; MEM32(g_esp) = pass;
    g_esp -= 4u; MEM32(g_esp) = view;
    g_esp -= 4u; MEM32(g_esp) = owner;
    g_esp -= 4u; MEM32(g_esp) = rec;
    g_esp -= 4u; MEM32(g_esp) = 0u;
    sub_000780E0();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
}

void weapon_models_draw(uint32_t view)
{
    const uint32_t cam = MEM32(RENDER_CAM), owner = s_owner;
    int hot, pick, w;
    float fade, spin;
    uint8_t keep_fade;

    if (view != 0u || !va_ok(cam) || !va_ok(owner) || owner != MEM32(PLAYER)
        || !weapon_wheel_view(&hot, &pick, &fade))
        return;
    spin = (float)fmod((double)GetTickCount() * (SPIN_DEG_S / 1000.0), 360.0);
    keep_fade = MEM8(owner + CHAR_FADE + view);
    MEM8(owner + CHAR_FADE + view) = 0xFF;      /* his fade (a close camera) not on ours */
    for (w = 0; w < WSEL_COUNT; w++) {
        const uint32_t rec = s_rec[w];
        float m[16];
        if (!rec || (s_solo >= 0 && w != s_solo) || !slot_matrix(w, cam, spin, hot, m))
            continue;
        if (s_models[w].mode == 2)
            bones_from(rec, m);
        else
            for (uint32_t half = 0; half < 2u; half++)
                for (uint32_t k = 0; k < 16u; k++)
                    MEMF(MEM32(rec + REC_MATS) + half * 0x40u + 4u * k) = m[k];
        MEM8(rec + REC_HIDDEN) = 0;
        draw_one(rec, owner, view, 0u);
        draw_one(rec, owner, view, 1u);
        MEM8(rec + REC_HIDDEN) = 1;
    }
    MEM8(owner + CHAR_FADE + view) = keep_fade;
}

/* The console's `weapon model spin|tilt <deg>|off` (every slot held at that turn, for
 * measuring) and `weapon model dump <file>` (the next offscreen picture to <file>, the
 * toolkit's OFF1 format, and each slot's spot, size and depth to <file>.txt). */
void weapon_models_debug(const char *what, const char *arg, char *out, size_t n)
{
    if (!strcmp(what, "spin") || !strcmp(what, "tilt")) {
        const float v = !arg || !strcmp(arg, "off") ? NAN : (float)atof(arg);
        if (what[0] == 's')
            s_fix_spin = v;
        else
            s_fix_tilt = v;
        snprintf(out, n, "slot models: %s %s", what, isnan(v) ? "as drawn (turning, the tilt)" : arg);
        return;
    }
    if (!strcmp(what, "solo")) {
        const int w = arg ? weapon_select_parse(arg) : -2;
        InterlockedExchange(&s_solo, w >= 0 && w < WSEL_COUNT ? w : -1);
        snprintf(out, n, "slot models: %s", s_solo >= 0 ? weapon_select_word(s_solo) : "all drawn");
        return;
    }
    if (!strcmp(what, "dump") && arg && arg[0]) {
        char txt[600];
        FILE *f;
        snprintf(txt, sizeof txt, "%s.txt", arg);
        f = fopen(txt, "w");
        if (!f) {
            snprintf(out, n, "can't write %s", txt);
            return;
        }
        fprintf(f, "m00 %.6f m11 %.6f\n", s_drawn_m00, s_drawn_m11);
        for (int w = 0; w < WSEL_COUNT; w++)
            fprintf(f, "%s x %.6f y %.6f r %.6f z %.4f size %.3f ready %d\n", weapon_select_word(w),
                    s_spot[w].x, s_spot[w].y, s_spot[w].r, s_drawn_z[w], model_of(w)->r, (int)s_ready[w]);
        fclose(f);
        xbox_GpuOffscreenDump(arg);
        snprintf(out, n, "slot models: the next picture to %s, the slots to %s", arg, txt);
        return;
    }
    snprintf(out, n, "weapon model spin|tilt <degrees>|off, weapon model dump <file>");
}

/* The console's `weapon model <w> [r <size>] [mid <x> <y> <z>] [rot <x> <y> <z>]`:
 * slot w's numbers live (for tuning); no arguments past w: print them. */
void weapon_models_tune(int w, const char *what, const float *v, char *out, size_t n)
{
    WmModel *t;

    if (w < 0 || w >= WSEL_COUNT) {
        snprintf(out, n, "no such weapon");
        return;
    }
    if (!s_tuned[w]) {
        s_tune[w] = s_models[w];
        s_tuned[w] = 1;
    }
    t = &s_tune[w];
    if (what && !strcmp(what, "r"))
        t->r = v[0];
    else if (what && !strcmp(what, "mid"))
        memcpy(t->mid, v, sizeof t->mid);
    else if (what && !strcmp(what, "rot"))
        memcpy(t->rot, v, sizeof t->rot);
    snprintf(out, n, "%s: model %03X r %.1f mid %.1f %.1f %.1f rot %.0f %.0f %.0f%s", weapon_select_word(w),
             t->model, t->r, t->mid[0], t->mid[1], t->mid[2], t->rot[0], t->rot[1], t->rot[2],
             s_ready[w] ? "" : " (no model in the slot)");
}
