/* The Outfits menu's camera (to-do 59 step 3b, docs/outfits.md 1b; the user
 * 2026-12-04: "When you activate the outfit switcher in game, I want the camera
 * to smoothly transition to a camera angle similar to the one in the
 * screenshot, with the switcher menu on the left").
 *
 * The screenshot's framing: Conker facing the camera, his whole body in the
 * right third of the picture, the camera close and about level with his chest,
 * looking a little down. As the page opens the camera glides from the game's
 * view round him to his front (decision 9: the camera circles, he keeps his
 * facing), the right stick or a mouse drag right of the page turns it round him
 * (decision 11), and as the page closes it glides back to the game's view. The
 * game keeps running under it (decision 10).
 *
 * How: the game's own camera is never touched; each frame, after the cameras'
 * update and before the game's visibility passes (0x00064B00's entry, as the
 * Mouse / Bear camera and the first-time setup's do), viewport 0's render camera
 * gets our view (photo_mode.c's way of writing it), so what is drawn and what is
 * culled follow ours; the draw's top does it with the passes when that entry
 * didn't run (a frame without the world update). The glide is done round a
 * pivot on his chest: the eye's angle round it, distance and height blended
 * from the game's eye to ours, and the look kept on him (its offset from him
 * blended from the game's to ours), so he stays in view the whole way. A wall
 * between him and the eye stops it there (the game camera's own wall test, as
 * the Bear's camera uses it: conker_CamWallRay), at once, growing back over
 * ~0.3 s.
 *
 * His facing: +0x114 (degrees), his front along (sin, cos) of it in x / z
 * (seen 2026-12-04: the way he walks, and his matrix's third row). */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <xinput.h>
#include <share.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "warp.h"
#include "outfit.h"
#include "controls.h"
#include "photo_mode.h"
#include "game_page.h"

extern void sub_003FB030(void);     /* a camera's projection build: ecx = camera */
extern void sub_00064A10(void);     /* the level's visibility (eax = viewport) */
extern void sub_00081190(void);     /* characters' visibility */
extern void sub_00068D10(void);     /* scenery's visibility ([esp+4] = 0) */
extern int conker_CamWallRay(const float from[3], float to[3]);   /* recomp_manual.c */
extern int conker_PlayerDriving(void);                            /* recomp_manual.c */
extern int conker_SceneBusy(void);                                /* recomp_manual.c */
extern int conker_Noclip(void);                                   /* recomp_manual.c */
int  xbox_InputHostPadOfPort(DWORD port);
DWORD xbox_InputHostPadRead(DWORD slot, XINPUT_STATE *st);

#define PAUSED      0x007FA275u     /* the game's pause flag */
#define VIEWPORTS   0x0084A144u     /* nonzero: split screen */
#define CUT_BYTE    0x00762E40u     /* viewport 0's camera cut byte */
#define CHAR_ENERGY 0x3AEu
#define DEG         0.017453292f

/* The framing (the user's screenshot, 1920 x 1080: his hair at 13 % from the
 * top, his feet at 81 %, his middle 34 % right of the centre). */
#define FRAME_H     95.0f           /* his height with the hair, units */
#define FRAME_SHARE 0.68f           /* of the picture's height */
#define LOOK_H      44.0f           /* the picture's middle: his chest, above his feet */
#define EYE_H       58.0f           /* the eye a little above it: looking a little down */
#define SCREEN_X    0.34f           /* where he stands across (-1 left .. 1 right) */
#define GLIDE_S     0.6f            /* the glide in and out */
#define MIN_DIST    25.0f           /* a wall closer than this: no nearer */
#define ORBIT_DPS   150.0f          /* the stick full over */
#define DRAG_DEG    360.0f          /* a drag across the whole picture */
#define GROUND_EPS  4.0f            /* +0xDC (height over the floor) at most: standing */

static volatile LONG s_want;        /* the page asks for the camera */
static int s_on;                    /* gliding or held */
static float s_t;                   /* 0 = the game's view .. 1 = ours */
static float s_face;                /* his facing at the open, degrees */
static float s_orbit;               /* round him from his front, degrees */
static float s_fit = 1.0f;          /* share of the line to the eye a wall lets through */
static volatile LONG s_drag_mdeg;   /* mouse turns not taken yet, millidegrees */
static uint32_t s_cam;
static float s_game_w[16];          /* the last view the game built */
static float s_ours_w[16];          /* the last view we wrote */
static int s_early;                 /* the early call ran this frame */
static LARGE_INTEGER s_last;

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u;
}

static void put_matrix(uint32_t va, const float *m)
{
    memcpy((void *)XBOX_PTR(va), m, 64);
}

/* A guest function: eax / ecx / esi given, the stack arguments pushed. */
static void gcall(void (*fn)(void), uint32_t eax, uint32_t ecx, uint32_t esi, int n, const uint32_t *args)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_esp = g_esp, r_ebp = g_ebp;
    for (int i = n - 1; i >= 0; i--) {
        g_esp -= 4;
        MEM32(g_esp) = args[i];
    }
    g_eax = eax;
    g_ecx = ecx;
    g_esi = esi;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    fn();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_esp = r_esp; g_ebp = r_ebp;
}

/* The Vault suit outfit's framing against Conker's (W-1): its height and bulk; RECOMP_SUIT_FRAME=<x>
 * tries another (tuning). */
#define SUIT_FRAME  2.0f
static float suit_frame(void)
{
    static float f = -1.0f;
    if (f < 0.0f) {
        const char *e = getenv("RECOMP_SUIT_FRAME");
        f = e && atof(e) > 0.2 && atof(e) < 10.0 ? (float)atof(e) : SUIT_FRAME;
    }
    return f;
}

/* ---- When it may open --------------------------------------------------------- */

int outfit_cam_ready(const char **why)
{
    const int mode = controls_mode();
    uint32_t c;
    const char *no = NULL;

    if (!outfit_menu_ok())
        no = "a multiplayer match";
    else if (mode == CONTROLS_MENU)
        return 1;                       /* the main menu's boards: no Conker on screen */
    else if (photo_active())
        no = "photo mode";
    else if (conker_LevelLoading())
        no = "a level loading";
    else if (MEM8(PAUSED) || mode == CONTROLS_PAUSE)
        no = "the pause screen";
    else if (conker_SceneBusy())
        no = "a cutscene";
    else if (MEM32(VIEWPORTS) != 0)
        no = "split screen";
    else if (!(c = outfit_menu_conker()))
        no = "not Conker in one of his outfits or the Vault suit outfit (the bat, a vehicle)";
    else if (!MEM16(c + CHAR_ENERGY))
        no = "he is dying";
    else if (MEM8(c + 0x1B5u))
        no = "he is swimming";
    else if (conker_PlayerDriving())
        no = "he is driving";
    else if (conker_Noclip())
        no = "noclip";
    else if (!(MEMF(c + 0xDCu) <= GROUND_EPS))
        no = "he is in the air";
    if (why)
        *why = no;
    return no ? 0 : 2;
}

void outfit_cam_want(int on)
{
    InterlockedExchange(&s_want, on ? 1 : 0);
    if (on) {
        InterlockedExchange(&s_drag_mdeg, 0);
        fprintf(stderr, "[OUTFITCAM] asked\n");
    }
}

int outfit_cam_on(void)
{
    return s_on;
}

/* ---- Input ------------------------------------------------------------------- */

static float axis(int v)
{
    const float dz = (float)XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, a = (float)(v < 0 ? -v : v);
    const float f = a <= dz ? 0.0f : (a - dz) / (32767.0f - dz);
    return (v < 0 ? -1.0f : 1.0f) * (f > 1.0f ? 1.0f : f);
}

/* Slot 1's right stick across (the menus read slot 1 alone; RECOMP_MENU_PAD's
 * file for scripts: "<buttons> <lt> <rt> <lx> <ly> <rx> <ry>"). */
static float stick_x(void)
{
    static const char *test;
    static int looked;
    XINPUT_STATE st;
    int slot;

    if (!looked) {
        test = getenv("RECOMP_MENU_PAD");
        looked = 1;
    }
    if (test) {
        FILE *f = _fsopen(test, "r", _SH_DENYNO);
        unsigned b = 0, lt = 0, rt = 0;
        int s[4] = { 0, 0, 0, 0 };
        if (f) {
            if (fscanf_s(f, "%x %u %u %d %d %d %d", &b, &lt, &rt, &s[0], &s[1], &s[2], &s[3]) < 1)
                s[2] = 0;
            fclose(f);
        }
        return axis(s[2]);
    }
    slot = xbox_InputHostPadOfPort(0);
    if (slot < 0 || xbox_InputHostPadRead((DWORD)slot, &st) != ERROR_SUCCESS)
        return 0.0f;
    return axis(st.Gamepad.sThumbRX);
}

int outfit_cam_takes(float x, float y, int kind)
{
    int width = 0;
    const int col = outfit_menu_col_px(&width);
    (void)y;
    if (!s_want || !s_on || !outfit_menu_up() || col <= 0 || x <= (float)col)
        return 0;
    fprintf(stderr, "[OUTFITCAM] the mouse's %s drag turns the view\n", kind == 1 ? "left" : "right");
    return 1;
}

int outfit_cam_drag(int kind, float dx, float dy)
{
    int width = 0;
    (void)kind;
    (void)dy;
    outfit_menu_col_px(&width);
    if (!s_want || !s_on || width <= 0)
        return 0;
    /* drag right: he turns right (the camera goes round to his left) */
    InterlockedExchangeAdd(&s_drag_mdeg, (LONG)(-dx / (float)width * DRAG_DEG * 1000.0f));
    return 1;
}

void outfit_cam_end(int kind)
{
    (void)kind;
}

int outfit_cam_turn(float deg)
{
    if (!s_want || !s_on)
        return 0;
    InterlockedExchangeAdd(&s_drag_mdeg, (LONG)(deg * 1000.0f));    /* as a drag, at the next frame */
    return 1;
}

/* ---- The view ---------------------------------------------------------------- */

static float wrap180(float a)
{
    while (a > 180.0f)
        a -= 360.0f;
    while (a < -180.0f)
        a += 360.0f;
    return a;
}

/* The game's view into its eye, look yaw and pitch (degrees; yaw 0 = +z, 90 = +x). */
static void pose_of(const float *w, float eye[3], float *yaw, float *pitch)
{
    const float fx = -w[8], fy = -w[9], fz = -w[10];
    const float len = sqrtf(fx * fx + fy * fy + fz * fz);
    eye[0] = w[12];
    eye[1] = w[13];
    eye[2] = w[14];
    *yaw = atan2f(fx, fz) / DEG;
    *pitch = len > 1e-6f ? asinf(fy / len) / DEG : 0.0f;
}

/* Our view into viewport 0's render camera (photo_mode.c photo_render_begin's
 * writes, roll 0); passes: the game's visibility passes again from it. */
static void put_view(uint32_t rec, uint32_t cam, const float eye[3], float yaw, float pitch, int passes)
{
    float w[16], v[16], t[16], f[3], r[3], u[3];
    const float y = yaw * DEG, p = pitch * DEG;
    int i, j;

    f[0] = sinf(y) * cosf(p);
    f[1] = sinf(p);
    f[2] = cosf(y) * cosf(p);
    r[0] = -cosf(y);
    r[1] = 0.0f;
    r[2] = sinf(y);
    u[0] = r[1] * f[2] - r[2] * f[1];
    u[1] = r[2] * f[0] - r[0] * f[2];
    u[2] = r[0] * f[1] - r[1] * f[0];
    for (i = 0; i < 3; i++) {
        w[i] = r[i];
        w[4 + i] = u[i];
        w[8 + i] = -f[i];
        w[12 + i] = eye[i];
    }
    w[3] = w[7] = w[11] = 0.0f;
    w[15] = 1.0f;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++)
            v[4 * i + j] = w[4 * j + i];
        v[4 * i + 3] = 0.0f;
    }
    for (j = 0; j < 3; j++)
        v[12 + j] = -(w[12] * w[4 * j] + w[13] * w[4 * j + 1] + w[14] * w[4 * j + 2]);
    v[15] = 1.0f;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            t[4 * i + j] = v[4 * j + i];
    put_matrix(cam + 0x10u, v);
    put_matrix(rec + 0x40u, v);
    put_matrix(rec + 0x100u, t);
    put_matrix(cam + 0x50u, w);
    put_matrix(rec + 0x80u, w);
    gcall(sub_003FB030, g_eax, cam, g_esi, 0, NULL);
    memcpy((void *)XBOX_PTR(rec + 0x148u), (const void *)XBOX_PTR(cam + 0x114u), 0x2A * 4);
    memcpy(s_ours_w, w, 64);
    if (passes) {
        static const uint32_t zero = 0;
        const uint8_t cut = MEM8(CUT_BYTE);
        MEM8(CUT_BYTE) = 1;
        if (MEM32(0x0076FE00u) != 0 && MEM32(0x0076F79Cu) == 0)
            gcall(sub_00064A10, 0, g_ecx, g_esi, 0, NULL);
        gcall(sub_00081190, g_eax, g_ecx, g_esi, 0, NULL);
        gcall(sub_00068D10, g_eax, g_ecx, g_esi, 1, &zero);
        MEM8(CUT_BYTE) = cut;
    }
}

/* The share of the line from the pivot to an eye at `ang` (degrees round him),
 * `d` away and `h` above the pivot that the wall test lets through (1 = all). */
static float room_at(const float pivot[3], float ang, float d, float h)
{
    float eye[3], hit[3], len2 = 0.0f, dot = 0.0f, f;
    int i;
    eye[0] = pivot[0] + d * sinf(ang * DEG);
    eye[1] = pivot[1] + h;
    eye[2] = pivot[2] + d * cosf(ang * DEG);
    memcpy(hit, eye, sizeof hit);
    if (!conker_CamWallRay(pivot, hit))
        return 1.0f;
    for (i = 0; i < 3; i++) {
        len2 += (eye[i] - pivot[i]) * (eye[i] - pivot[i]);
        dot += (hit[i] - pivot[i]) * (eye[i] - pivot[i]);
    }
    f = len2 > 0.0f ? dot / len2 : 1.0f;
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

/* A tight spot (his front against a wall or a slope): the turn round him closest
 * to his front that has room for most of the line, else the one with the most. */
#define ROOM_OK 0.8f
static float roomy_turn(const float pivot[3], float face, float d, float h)
{
    static const float steps[] = { 0, 25, -25, 50, -50, 75, -75, 100, -100, 125, -125, 150, -150, 180 };
    float best = 0.0f, best_room = -1.0f, front = 1.0f;
    for (size_t k = 0; k < sizeof steps / sizeof steps[0]; k++) {
        const float r = room_at(pivot, face + steps[k], d, h);
        if (!k)
            front = r;
        if (r >= ROOM_OK) {
            if (k)
                fprintf(stderr, "[OUTFITCAM] his front is blocked (room %.2f): turned %.0f round him (room %.2f)\n",
                        front, steps[k], r);
            return steps[k];
        }
        if (r > best_room) {
            best_room = r;
            best = steps[k];
        }
    }
    fprintf(stderr, "[OUTFITCAM] no side has room: turned %.0f round him (room %.2f)\n", best, best_room);
    return best;
}

static void stop(const char *why)
{
    if (s_on)
        fprintf(stderr, "[OUTFITCAM] off (%s)\n", why);
    s_on = 0;
    s_t = 0.0f;
}

void outfit_cam_view(int early)
{
    const uint32_t rec = MEM32(0x0084A13Cu), cam = va_ok(rec) ? MEM32(rec + 0x144u) : 0;
    const int want = s_want && outfit_menu_up();
    const char *why = NULL;
    uint32_t c;
    int fresh = 0;
    float size = 1.0f;
    LARGE_INTEGER now, fq;
    float dt, w[16], feet[3], pivot[3], eye_g[3], yaw_g, pitch_g, s, fov, aspect, d, fwd_a;
    float eye[3], e_g[3], a_g, a_t, rho_g, rho_t, h_g, h_t, a, rho, h, off_g, poff_g, off_t, to_yaw, to_pitch;
    int i;

    if (!early && s_early) {            /* the early call did it this frame */
        s_early = 0;
        return;
    }
    if (!want && !s_on)
        return;
    if (!va_ok(cam)) {
        stop("no render camera");
        return;
    }
    /* What ends it at once (the page closes): a scene, a load, a death, the pause, another player kind. */
    c = outfit_menu_conker();           /* the Vault suit outfit too (W-1): a pick swaps him under it */
    if (!c || conker_SceneBusy() || conker_LevelLoading() || MEM8(PAUSED) || MEM32(VIEWPORTS) != 0
        || !MEM16(c + CHAR_ENERGY) || photo_active()) {
        why = !c ? "not Conker now" : conker_SceneBusy() ? "a cutscene" : conker_LevelLoading() ? "a load"
            : MEM8(PAUSED) ? "the pause" : !MEM16(c + CHAR_ENERGY) ? "he is dying" : "photo mode or split screen";
        if (s_on || want)
            fprintf(stderr, "[OUTFITCAM] %s: the page closes\n", why);
        stop(why);
        if (want) {
            InterlockedExchange(&s_want, 0);
            game_page_close();
        }
        return;
    }
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&fq);
    dt = s_on && s_last.QuadPart ? (float)((double)(now.QuadPart - s_last.QuadPart) / (double)fq.QuadPart) : 0.0f;
    if (dt > 0.1f)
        dt = 0.1f;
    s_last = now;

    /* The game's view this frame (a frame it didn't build still holds ours) */
    memcpy(w, (const void *)XBOX_PTR(cam + 0x50u), 64);
    if (!s_on || cam != s_cam || memcmp(w, s_ours_w, 64))
        memcpy(s_game_w, w, 64);
    s_cam = cam;

    if (!s_on) {                        /* the start: the front, his facing now */
        s_on = 1;
        fresh = 1;
        s_t = 0.0f;
        s_orbit = 0.0f;
        s_fit = 1.0f;
        s_face = MEMF(c + 0x114u);
        fprintf(stderr, "[OUTFITCAM] on: facing %.1f, at %.0f %.0f %.0f, fov %.1f, aspect %.3f\n", s_face,
                MEMF(c + 0x78u), MEMF(c + 0x7Cu), MEMF(c + 0x80u), MEMF(cam + 0x104u), MEMF(cam + 0x108u));
    }
    s_t += (want ? 1.0f : -1.0f) * dt / GLIDE_S;
    if (s_t >= 1.0f)
        s_t = 1.0f;
    if (s_t <= 0.0f && !want) {
        stop("glided back");
        return;
    }
    if (s_t < 0.0f)
        s_t = 0.0f;
    if (want) {                         /* the stick and the mouse turn it round him */
        s_orbit -= stick_x() * ORBIT_DPS * dt;
        s_orbit += (float)InterlockedExchange(&s_drag_mdeg, 0) / 1000.0f;
        s_orbit = wrap180(s_orbit);
    }
    s = s_t * s_t * (3.0f - 2.0f * s_t);        /* eased */

    for (i = 0; i < 3; i++)
        feet[i] = MEMF(c + 0x78u + 4u * (uint32_t)i);
    /* His size: his matrix's rows are 0.5 long at his normal size (conker-notes 2026-11-24);
     * bigger in the main menu's pub, smaller / bigger as the Mouse / Bear. The framing follows. */
    {
        const float r0 = MEMF(c), r1 = MEMF(c + 4u), r2 = MEMF(c + 8u);
        size = sqrtf(r0 * r0 + r1 * r1 + r2 * r2) / 0.5f;
        if (!(size > 0.2f && size < 10.0f))
            size = 1.0f;
        if (outfit_suit_worn(c))
            size *= suit_frame();       /* W-1: the Vault suit is much taller and wider than Conker */
    }
    pivot[0] = feet[0];
    pivot[1] = feet[1] + LOOK_H * size;
    pivot[2] = feet[2];

    /* Ours: in front of him (his facing plus the turn), framed as the screenshot */
    fov = MEMF(cam + 0x104u);
    if (!(fov > 10.0f && fov < 120.0f))
        fov = 50.0f;
    aspect = MEMF(cam + 0x108u);
    if (!(aspect > 0.5f && aspect < 5.0f))
        aspect = 16.0f / 9.0f;
    d = size * FRAME_H / (FRAME_SHARE * 2.0f * tanf(0.5f * fov * DEG));
    if (fresh) {                        /* a tight spot: the side with room closest to his front */
        s_orbit = roomy_turn(pivot, s_face, d, (EYE_H - LOOK_H) * size);
        fprintf(stderr, "[OUTFITCAM] his size x%.2f: %.0f from him\n", size, d);
    }
    fwd_a = s_face + s_orbit;           /* the eye's angle round him (his front) */
    a_t = fwd_a;
    rho_t = d;
    h_t = (EYE_H - LOOK_H) * size;
    off_t = atanf(SCREEN_X * tanf(0.5f * fov * DEG) * aspect) / DEG;   /* look left of him: he stands right */

    /* The game's: its eye round the pivot, and where it looks off the line to him */
    pose_of(s_game_w, eye_g, &yaw_g, &pitch_g);
    for (i = 0; i < 3; i++)
        e_g[i] = eye_g[i] - pivot[i];
    a_g = atan2f(e_g[0], e_g[2]) / DEG;
    rho_g = sqrtf(e_g[0] * e_g[0] + e_g[2] * e_g[2]);
    h_g = e_g[1];
    off_g = wrap180(yaw_g - atan2f(-e_g[0], -e_g[2]) / DEG);
    poff_g = pitch_g - atan2f(-e_g[1], rho_g > 1e-3f ? rho_g : 1e-3f) / DEG;

    /* Blended round him */
    a = a_g + wrap180(a_t - a_g) * s;
    rho = rho_g + (rho_t - rho_g) * s;
    h = h_g + (h_t - h_g) * s;
    eye[0] = pivot[0] + rho * sinf(a * DEG);
    eye[1] = pivot[1] + h;
    eye[2] = pivot[2] + rho * cosf(a * DEG);
    /* A wall between him and the eye: the eye stops there (at once), back over ~0.3 s */
    {
        float hit[3], len2 = 0.0f, dot = 0.0f, f = 1.0f;
        memcpy(hit, eye, sizeof hit);
        if (conker_CamWallRay(pivot, hit)) {
            for (i = 0; i < 3; i++) {
                len2 += (eye[i] - pivot[i]) * (eye[i] - pivot[i]);
                dot += (hit[i] - pivot[i]) * (eye[i] - pivot[i]);
            }
            f = len2 > 0.0f ? dot / len2 : 1.0f;
            f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
        }
        s_fit = f < s_fit ? f : s_fit + (f - s_fit) * (1.0f - expf(-dt / 0.3f));
        if (s_fit < 1.0f) {
            /* blended in with the glide: the game's own eye (s = 0) has its own wall rules */
            float k = 1.0f + (s_fit - 1.0f) * s, len = sqrtf(len2 > 0.0f ? len2 : rho * rho + h * h);
            if (len * k < MIN_DIST * size && len > 1e-3f)
                k = MIN_DIST * size / len;
            if (k > 1.0f)
                k = 1.0f;
            for (i = 0; i < 3; i++)
                eye[i] = pivot[i] + (eye[i] - pivot[i]) * k;
        }
    }
    /* The look: at him, then off him by the blended offset */
    {
        const float ex = pivot[0] - eye[0], ey = pivot[1] - eye[1], ez = pivot[2] - eye[2];
        const float hz = sqrtf(ex * ex + ez * ez);
        to_yaw = atan2f(ex, ez) / DEG + off_g + wrap180(off_t - off_g) * s;
        to_pitch = atan2f(ey, hz > 1e-3f ? hz : 1e-3f) / DEG + poff_g * (1.0f - s);
    }
    put_view(rec, cam, eye, to_yaw, to_pitch, !early);
    s_early = early;
    {
        static int said;
        if (s_t >= 1.0f && !said) {
            said = 1;
            fprintf(stderr, "[OUTFITCAM] held: eye %.0f %.0f %.0f (%.0f from him, wall share %.2f), yaw %.1f "
                    "pitch %.1f, look %.1f left of him\n", eye[0], eye[1], eye[2], rho * s_fit, s_fit, to_yaw,
                    to_pitch, off_t);
        }
        if (s_t < 1.0f)
            said = 0;
    }
}
