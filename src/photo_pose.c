/* Poses in photo mode (to-do 515; docs/research/plans-after-1.2.0/515-photo-poses.md).
 *
 * His own animation is never touched (the game's request, 0x002F1790, also resets his state). The pose is
 * one more animation layer over it: his skeleton (+0x3C4) has a list of layers at +4, taken in the order of
 * their slot (+8), a later slot over an earlier one with the weight +0x1C8 x +0x1C0 (0x00036230). The game
 * uses slots 0-3 on him; ours is POSE_SLOT, in mode 4 (+0x1D6), which takes over just the bones of a list
 * (+0x1EC, 16-bit numbers, 0xFFFF at the end): weight 1 and every bone = the whole pose, a weapon arm's
 * layer included.
 *   0x00035AB0 makes a layer (cdecl; eax = slot): path, the list, speed, play count (0 = again and again),
 *     cross-fade, start time, blend-in, 0, mode, 0, always a new one; 0 back = no such clip. A new layer's
 *     weight +0x1C0 starts at 0 and only grows with time, so it is written here. Speed 0: it holds its
 *     moment while the world runs. Its key events (+0x1E4) stay 0: no footsteps, no hits.
 *   The clip's time is +0xDC, 0..1 (what 0x003CC0D0 writes, with +0xE0 the one before and +0xF8 the laps);
 *     a clip that plays again and again has its first frame at 1.0, so 100 % is 0.999.
 *   Playing (photo_pose_play) moves +0xDC on by the PC's clock: the clip's length in seconds is the first float of what
 *     +0x10 points at (0x003CC2A0 divides the speed by it).
 *   0x00036700 takes a slot's layers away (eax = the list, ebx = slot) and gives the clip back.
 *   0x002C5070 (eax = character) works his bones out of the layers as they stand, with no time passing.
 * Everything below but _ask and _status runs on the game thread. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"
#include "outfit.h"
#include "photo_mode.h"
#include "photo_pose.h"
#include "photo_pose_props.h"

extern void sub_00035AB0(void);
extern void sub_00036700(void);
extern void sub_00036760(void);     /* a slot's last layer: eax = the list, edx = slot */
extern void sub_002AF0E0(void);     /* the game's malloc (size, file, line, -1), cdecl */
extern void sub_002C5070(void);
extern void sub_003E7080(void);     /* free (ptr), cdecl */
extern int conker_model_status(const char *path);   /* recomp_manual.c: -1 = neither loaded nor carved */

#define LEVEL       0x007FA1F8u
#define POSE_SLOT   7u
#define MAX_BONES   512u

static volatile LONG s_lock;            /* s_ask_*, s_said */
static volatile LONG s_ask;
static char s_ask_clip[96];
static float s_ask_at;
static char s_said[200] = "no pose";
static volatile LONG s_on;
static volatile LONG s_play;            /* the clip runs */
static volatile LONG s_moment;          /* where it stands, 1/1000 % */

static uint32_t s_char, s_skel, s_level;    /* whose layer it is */
static uint32_t s_layer, s_bones;           /* the layer; its list of bones (the game's memory) */
static char s_clip[96];

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static void lock(void)
{
    while (InterlockedCompareExchange(&s_lock, 1, 0))
        Sleep(0);
}

static void unlock(void)
{
    InterlockedExchange(&s_lock, 0);
}

static void say(const char *what)
{
    lock();
    snprintf(s_said, sizeof s_said, "%s", what);
    unlock();
    fprintf(stderr, "[POSE] %s\n", what);
}

void photo_pose_ask(const char *clip, float percent)
{
    lock();
    snprintf(s_ask_clip, sizeof s_ask_clip, "%s", clip ? clip : "");
    s_ask_at = percent < 0.0f ? 0.0f : percent > 100.0f ? 100.0f : percent;
    unlock();
    InterlockedExchange(&s_ask, 1);
}

void photo_pose_play(int on)
{
    InterlockedExchange(&s_play, on != 0);
}

int photo_pose_playing(void)
{
    return s_play && s_on;
}

float photo_pose_moment(void)
{
    return (float)s_moment / 1000.0f;
}

int photo_pose_status(char *out, size_t size)
{
    lock();
    snprintf(out, size, "%s", s_said);
    unlock();
    return (int)s_on;
}

/* A guest function with n stack arguments (cdecl) and eax, ebx, edx given; every register as it was after. */
static uint32_t call(void (*fn)(void), uint32_t eax, uint32_t ebx, uint32_t edx, const uint32_t *args, int n)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;
    uint32_t ret;

    for (int i = n - 1; i >= 0; i--) {
        g_esp -= 4;
        MEM32(g_esp) = args[i];
    }
    g_eax = eax;
    g_ebx = ebx;
    g_edx = edx;
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address, popped by its ret */
    fn();
    ret = g_eax;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
    return ret;
}

static uint32_t float_bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* His bones out of the layers as they stand. */
static void work_out(uint32_t c)
{
    if (MEM32(c + 0x3C8u) || MEM32(c + 0x3CCu))
        call(sub_002C5070, c, g_ebx, g_edx, NULL, 0);
}

/* His tail hangs from a simulation of the game's (0x0008F2B0, cdecl his number) that runs once a frame of the world: not
 * while it is held, so after a pose it lay in the ground (the trial, 2026-12-26). It is run here for a second and more,
 * 30 steps a second, from a new start (his +0x546) for a new pose. */
extern void sub_0008F2B0_gen(void);
extern void conker_PoseTailBefore(uint32_t c), conker_PoseTailAfter(uint32_t c), conker_PoseTailHold(uint32_t c);      /* recomp_manual.c */
static void settle_tail(uint32_t c, int steps, int anew)
{
    static const uint32_t clock[4] = { 0x007FA21Cu, 0x007FA24Cu, 0x007FA20Cu, 0x007FA208u };   /* seconds, 30ths, 60ths x 2 */
    const uint32_t arr = MEM32(0x0084A5F8u), n = arr && c >= arr ? (c - arr) / 0x6D0u : 0;
    const uint8_t cut = MEM8(c + 0x546u);
    uint32_t keep[4], ctl, state, sim, solver;
    int i;

    if (!arr || !MEM32(c + 0x3C8u))
        return;
    conker_PoseTailBefore(c);
    for (i = 0; i < 4; i++)
        keep[i] = MEM32(clock[i]);
    MEMF(clock[0]) = 1.0f / 30.0f;
    MEMF(clock[1]) = 1.0f;
    MEM32(clock[2]) = MEM32(clock[3]) = 2u;
    for (i = 0; i < steps; i++) {
        MEM8(c + 0x546u) = (uint8_t)(anew && !i);
        /* the solver takes a step only when its last one was the frame before */
        ctl = MEM32(c + 0x568u);
        state = va_ok(ctl) ? MEM32(ctl + 0x200u) : MEM32(c + 0x650u);
        if (va_ok(state) && va_ok(sim = MEM32(state + 0xB8u)) && va_ok(solver = MEM32(sim + 4u)))
            MEM32(solver + 0xC0u) = MEM32(0x007F9F60u) - 1u;
        call(sub_0008F2B0_gen, g_eax, g_ebx, g_edx, &n, 1);
    }
    MEM8(c + 0x546u) = cut;
    for (i = 0; i < 4; i++)
        MEM32(clock[i]) = keep[i];
    conker_PoseTailAfter(c);
}

/* His bones as they were before the first pose, and back. */
static uint8_t s_bones_were[MAX_BONES * 64];
static uint32_t s_were;                     /* how many, 0 none kept */
static uint32_t s_were_clock;               /* the game's clock then: they are places in the world, good only while it stands */

static void bones_keep(uint32_t c)
{
    const uint32_t at = MEM32(c + 0x3C8u), skel = MEM32(c + 0x3C4u);
    const uint32_t n = va_ok(skel) ? MEM16(skel + 0x10u) : 0;

    if (s_were || !va_ok(at) || !n || n > MAX_BONES)
        return;
    memcpy(s_bones_were, (void *)XBOX_PTR(at), n * 64u);
    s_were = n;
    s_were_clock = MEM32(0x007F9F4Cu);
}

static int bones_back(uint32_t c)
{
    const uint32_t at = MEM32(c + 0x3C8u), skel = MEM32(c + 0x3C4u);
    const int good = s_were && s_were_clock == MEM32(0x007F9F4Cu) && va_ok(at) && va_ok(skel)
                     && MEM16(skel + 0x10u) == s_were;

    if (good)
        memcpy((void *)XBOX_PTR(at), s_bones_were, s_were * 64u);
    s_were = 0;
    return good;
}

/* Our layer is still there: the same Conker, skeleton and level, and it is slot 7's. */
static int still_ours(uint32_t c)
{
    return s_layer && c && c == s_char && MEM32(LEVEL) == s_level && MEM32(c + 0x3C4u) == s_skel
           && va_ok(s_skel) && call(sub_00036760, s_skel + 4u, g_ebx, POSE_SLOT, NULL, 0) == s_layer;
}

/* The layer gone. When he or the level changed, the game has thrown it away with his skeleton already. */
static void take_away(uint32_t c)
{
    if (s_layer)
        pose_props_off(c);
    if (still_ours(c)) {
        call(sub_00036700, s_skel + 4u, POSE_SLOT, g_edx, NULL, 0);
        call(sub_003E7080, g_eax, g_ebx, g_edx, &s_bones, 1);
    }
    s_layer = s_bones = s_char = s_skel = 0;
    s_clip[0] = 0;
    InterlockedExchange(&s_on, 0);
}

static void set_moment(float percent)
{
    const float t = percent >= 100.0f ? 0.999f : percent * 0.01f;

    MEMF(s_layer + 0xE0u) = MEMF(s_layer + 0xDCu);
    MEM16(s_layer + 0xF8u) = 0;
    MEMF(s_layer + 0xDCu) = t;
    InterlockedExchange(&s_moment, (LONG)(t * 100000.0f));
}

/* The clip a frame further while it plays: 1 = moved. *steps: the tail's 30ths of a second since the last ones. */
static int play_on(int *steps)
{
    static LONGLONG last;
    static float rest;
    LARGE_INTEGER now, f;
    const uint32_t clip = MEM32(s_layer + 0x10u);
    float dt, len, t;

    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&f);
    dt = (float)((double)(now.QuadPart - last) / (double)f.QuadPart);
    last = now.QuadPart;
    *steps = 0;
    if (!s_play || dt <= 0.0f || dt > 0.25f || !va_ok(clip) || !((len = MEMF(clip)) > 0.01f && len < 600.0f)) {
        rest = 0.0f;                    /* (its first frame, or a long hitch) */
        return 0;
    }
    t = MEMF(s_layer + 0xDCu) + dt / len;
    t -= (float)(int)t;
    set_moment(t * 100.0f);
    rest += dt * 30.0f;
    *steps = (int)rest;
    rest -= (float)*steps;
    return 1;
}

static int make(uint32_t c, const char *clip, float percent)
{
    const uint32_t skel = MEM32(c + 0x3C4u);
    char path[200], line[200];
    uint32_t n, sp, layer, list;

    snprintf(path, sizeof path, strchr(clip, '\\') ? "aid\\anim\\characters\\conker\\%s\\default.rba"
                                                   : "aid\\anim\\characters\\conker\\Single\\%s\\default.rba", clip);
    if (!va_ok(skel) || !(n = MEM16(skel + 0x10u)) || n > MAX_BONES) {
        say("refused: he has no skeleton now");
        return 0;
    }
    if (conker_model_status(path) == -1) {
        snprintf(line, sizeof line, "refused: this level hasn't got %s", clip);
        say(line);
        return 0;
    }
    {
        const uint32_t a[4] = { (n + 1u) * 2u, 0x00606AA8u, 0x515u, 0xFFFFFFFFu };
        list = call(sub_002AF0E0, g_eax, g_ebx, g_edx, a, 4);
    }
    if (!va_ok(list)) {
        say("refused: no memory for the list of bones");
        return 0;
    }
    for (uint32_t i = 0; i < n; i++)
        MEM16(list + i * 2u) = (uint16_t)i;
    MEM16(list + n * 2u) = 0xFFFFu;

    sp = g_esp;                         /* the path on the guest stack: the callee copies it */
    g_esp = (g_esp - 208u) & ~3u;
    {
        const uint32_t at = g_esp;
        memcpy((void *)XBOX_PTR(at), path, strlen(path) + 1);
        const uint32_t a[11] = { at, skel + 4u, float_bits(0.0f), 0, float_bits(0.0f), float_bits(0.0f),
                                 float_bits(0.0f), 0, 4, 0, 1 };
        layer = call(sub_00035AB0, POSE_SLOT, g_ebx, g_edx, a, 11);
    }
    g_esp = sp;
    if (!va_ok(layer)) {
        call(sub_003E7080, g_eax, g_ebx, g_edx, &list, 1);
        snprintf(line, sizeof line, "refused: %s didn't open", clip);
        say(line);
        return 0;
    }
    MEM32(layer + 0x1ECu) = list;
    s_layer = layer;
    s_bones = list;
    s_char = c;
    s_skel = skel;
    s_level = MEM32(LEVEL);
    snprintf(s_clip, sizeof s_clip, "%s", clip);
    InterlockedExchange(&s_on, 1);
    pose_props_on(c, clip);
    set_moment(percent);
    snprintf(line, sizeof line, "%s at %.0f %% (%u bones)", clip, percent, n);
    say(line);
    return 1;
}

void photo_pose_frame(void)
{
    const uint32_t c = outfit_story_conker();
    int changed = 0, anew = 0, steps = 0, moved;

    if (!s_layer && !s_ask)
        return;
    if (s_layer && !still_ours(c)) {
        take_away(c);
        s_were = 0;                     /* another skeleton's */
        say("let go: he or the level changed");
    }
    if (InterlockedExchange(&s_ask, 0)) {
        char clip[96];
        float at;

        lock();
        memcpy(clip, s_ask_clip, sizeof clip);
        at = s_ask_at;
        unlock();
        if (!c) {
            say("refused: only with Conker in one of his outfits, in the story");
        } else if (!clip[0]) {
            changed = s_layer != 0;
            take_away(c);
            say("no pose");
        } else if (s_layer && !strcmp(clip, s_clip)) {
            set_moment(at);             /* the slider: no log line for each step */
            changed = 1;
            lock();
            snprintf(s_said, sizeof s_said, "%s at %.0f %%", clip, at);
            unlock();
        } else {
            changed = s_layer != 0;
            if (!s_layer)
                bones_keep(c);
            take_away(c);
            changed |= make(c, clip, at);
            anew = 1;
            if (!s_layer && !changed)
                s_were = 0;             /* refused, nothing was changed */
        }
    }
    if (!s_layer)
        InterlockedExchange(&s_play, 0);
    moved = s_layer && play_on(&steps);
    if (s_layer) {                      /* full weight, also after a step of the world */
        MEMF(s_layer + 0x1C0u) = 1.0f;
        MEMF(s_layer + 0x1C8u) = 1.0f;
    }
    if (moved && !changed && c) {       /* playing: the world that runs works his bones and tail out itself */
        if (!photo_world_running()) {
            work_out(c);
            if (steps)
                settle_tail(c, steps, 0);
            else
                conker_PoseTailHold(c);     /* between two steps it hangs as after the last */
        }
        pose_props_place(c, MEMF(s_layer + 0xDCu));
        return;
    }
    if (s_layer && !changed && c && photo_world_running())
        pose_props_place(c, MEMF(s_layer + 0xDCu));
    if (changed && c) {
        work_out(c);
        if (s_layer) {
            settle_tail(c, anew ? 45 : 8, anew);
            pose_props_place(c, MEMF(s_layer + 0xDCu));
        } else if (!bones_back(c))
            settle_tail(c, 45, 1);      /* the world went on meanwhile: he stands somewhere else */
    }
}

void photo_pose_leave(void)
{
    const uint32_t c = outfit_story_conker();
    const int was = s_layer != 0, ours = was && still_ours(c);

    InterlockedExchange(&s_ask, 0);
    InterlockedExchange(&s_play, 0);
    if (!was) {
        s_were = 0;
        return;
    }
    take_away(c);
    if (c) {
        work_out(c);
        if (ours)
            bones_back(c);
    }
    s_were = 0;
    say("no pose (photo mode left)");
}
