/**
 * First-person view (to-do 244, docs/research/plans-after-1.2.0/244-first-person-view.md,
 * steps 1-4: seeing, looking, walking, his body hidden). See first_person.h.
 *
 * The game's own camera goes on behind him, unseen and undisturbed: only for the call that makes the view matrix it is lent
 * another eye and look-at (view_matrix_body in recomp_manual.c, as the Pub Menu's locked shots). So when first person stands
 * down (a cutscene, water, a weapon out ...) the game's picture is simply there, and first person comes back by itself after.
 *
 * Our yaw is his facing's (+0x114, degrees): his front is (sin, cos) of it in x, z. The camera controller's yaw (+0x5C) is
 * that - 180, and that is what the game adds to the stick's direction ([0x007FDC80], 65536 a turn: 0x002D3370 sets it right
 * before each character's movement). A turn to the right makes it smaller. His own angle +0x170 = (it - 90) degrees.
 *
 * The cameras are updated before the characters move, so the eye is where he stood at the end of the last frame, as the
 * game's own camera; he isn't seen, so nothing shows it.
 *
 * Between the two (the user 2026-12-27: "when you draw the weapon it briefly goes back to the third person camera angle"): the
 * game's camera needs about half a second from its place behind him into the aim, and out again. Until it is there the view stays
 * ours, turning to where the aim looks, and then slides over (hand_over); the same way back.
 *
 * Aiming (step 5, 2026-12-26): with a weapon out the game's own aim camera stays in charge and is only pulled in: its distance,
 * side and height targets (controller +0x26C, +0x2B0, +0x2D8, written by cam_aim_distance each frame) are ours, the game eases
 * there and back. The eye is its own, so the sight stays in the middle and the shots go there. His body goes once the eye is
 * in it, what he holds stays. Scopes and the views of a kind of their own (+0x5D0 = 0) are left alone.
 *
 * Not yet (steps 6 to 8): the bat in flight stays the game's view; what he carries at his side isn't seen; his own body.
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <windows.h>    /* native Linux: src/compat/posix's */
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "controls.h"
#include "debug_tools.h"
#include "first_person.h"
#include "photo_mode.h"
#include "swing.h"
#include "warp.h"

extern int conker_PlayerDriving(void);  /* recomp_manual.c */

#define LEVEL      0x007FA1F8u
#define MULTI      0x007819D5u
#define SCENE_RUN  0x0076F0E0u      /* 1 while a scene plays */
#define PAUSED     0x007FA275u
#define FRAME      0x007F9F60u      /* the game's frame count */
#define DT         0x007FA21Cu      /* f32: this frame's seconds */
#define CAMS       0x008470DCu
#define CHARS      0x0084A5F8u
#define STICK_YAW  0x007FDC80u      /* s32: added to the stick's direction */
#define INVERT     0x0084B140u      /* the game's Invert Aim: 1 = yes */

#define PITCH_MAX  80.0f
#define EYE_HEIGHT 79.0f            /* without a head joint: the head-cam's eye above his feet */
#define STICK_DEAD 0.2f
#define STICK_YAW_S   170.0f        /* degrees a second at full tilt, times slot 1's camera speed */
#define STICK_PITCH_S 110.0f
#define TURN_S     540.0f           /* standing, he turns to the view this fast */
static const char WEAPON_OUT[] = "a weapon is out";
static const char OTHER_MODE[] = "another camera mode";
static DWORD s_away_at;
static int s_aimed;                 /* the last view was the aim's: its mode (0x100) stays a moment after the weapon is away */

/* Camera modes (+0xC0) that are a view of their own: 0x40, 0x80 under water, 0x100 aiming and the head-cam, 0x8000,
 * 0x40000 a camera the story takes, 0x80000. 1 is the normal one; a zone's others are walked through. */
#define MODES_OTHER (0x40u | 0x80u | 0x100u | 0x8000u | 0x40000u | 0x80000u)

static volatile LONG s_want, s_bob;
static volatile LONG s_up;
static volatile LONG s_frame;       /* the game frame of the last view of ours */
static volatile LONG s_stick_x, s_stick_y;
static const char *volatile s_why = "off";
#define HAND_NEAR  45.0f            /* the aim's eye this close to his: the view goes over to it */
#define HAND_MAX_S 1.5f             /* ... or after this long: a weapon's view that never comes in */
#define HAND_S     0.15f
#define EYE_WAIT_S 0.15f            /* another height of his head has to last this long (a landing's squat does not) */
static float s_hand_t = -1.0f, s_hand_k;            /* seconds since the weapon came out, -1 none; how far over (0-1) */
static float s_eye_off_s;                           /* his head has been at another height this long */
static float s_yaw, s_pitch, s_eye_y, s_eye_to;     /* degrees; the eye above his feet, and where that eases to */

static int va_ok(uint32_t va)
{
    return va >= 0x00010000u && va < 0x84000000u && !(va & 3u);
}

static int log_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_FP_LOG");
        on = e && *e && *e != '0';
    }
    return on;
}

static float wrap180(float d)
{
    d = fmodf(d, 360.0f);
    return d > 180.0f ? d - 360.0f : d < -180.0f ? d + 360.0f : d;
}

void first_person_set(int on)
{
    InterlockedExchange(&s_want, on != 0);
}

void first_person_bob_set(int on)
{
    InterlockedExchange(&s_bob, on != 0);
}

int first_person_wanted(void)
{
    return s_want != 0;
}

/* The views stop while the world is frozen: the pause screen keeps his eyes' picture; photo mode and the freecam have a
 * camera of their own, and he is seen there. */
int first_person_up(void)
{
    if (!s_up || photo_active())
        return 0;
    return (uint32_t)(MEM32(FRAME) - (uint32_t)s_frame) <= 2u || MEM8(PAUSED);
}

void first_person_stick(int x, int y)
{
    InterlockedExchange(&s_stick_x, x);
    InterlockedExchange(&s_stick_y, y);
}

void first_person_state(char *out, int size)
{
    if (first_person_up())
        snprintf(out, (size_t)size, "on: yaw %.0f, pitch %.0f, the eye %.0f above his feet", (double)wrap180(s_yaw),
                 (double)s_pitch, (double)s_eye_y);
    else
        snprintf(out, (size_t)size, "%s%s", s_want ? "on, but the game's view now: " : "", s_want ? (s_why ? s_why : "photo mode") : "off");
}

static volatile LONG s_aim;         /* the aim camera is pulled in now; 2 = close enough to hide him */
static float s_aim_pitch;           /* where the aim looked, for the walk after it */
static const char *stands_down(uint32_t cam);

/* RECOMP_FP_AIM=<distance>,<side: + is left>,<height>: the aim eye, to try others. */
static const float *aim_place(void)
{
    static float v[3] = { 24.0f, 0.0f, -22.0f };
    static int read_;
    if (!read_) {
        const char *e = getenv("RECOMP_FP_AIM");
        read_ = 1;
        if (e && *e)
            sscanf(e, "%f,%f,%f", &v[0], &v[1], &v[2]);
    }
    return v;
}

void first_person_aim(uint32_t cam)
{
    const uint32_t ctl = MEM32(cam + 4u);
    const char *why;
    float d;

    if (cam != MEM32(CAMS))
        return;
    why = s_want ? stands_down(cam) : "off";
    if (why != WEAPON_OUT || MEM8(cam) != 1u || !(MEM32(cam + 0xC0u) & 0x100u) || !MEM32(cam + 0x5D0u) || !va_ok(ctl)) {
        InterlockedExchange(&s_aim, 0);
        return;
    }
    MEMF(ctl + 0x26Cu) = aim_place()[0];
    MEMF(ctl + 0x2B0u) = aim_place()[1];
    MEMF(ctl + 0x2D8u) = aim_place()[2];
    d = MEMF(ctl + 0x264u);
    s_aim_pitch = -MEMF(cam + 0x604u);
    if (!s_aim)
        fprintf(stderr, "[FP] aiming from his eyes (weapon %02X)\n", MEM32(cam + 0x2ACu));
    InterlockedExchange(&s_aim, d < 70.0f ? 2 : 1);
}

/* Why the game's own view is to show, NULL = ours. */
static const char *stands_down(uint32_t cam)
{
    const uint32_t c = MEM32(CHARS), ctl = MEM32(cam + 4u), mode = MEM32(cam + 0xC0u);

    if (!s_want)
        return "off";
    if (MEM8(MULTI))
        return "multiplayer";
    if (MEM8(SCENE_RUN) == 1)
        return "a cutscene";
    if (MEM32(LEVEL) == 0x1Du || conker_LevelLoading())
        return "no level";
    if (photo_active())
        return "photo mode";
    if (!va_ok(c) || !va_ok(ctl) || MEM32(cam + 0x3E0u) != c)
        return "the camera follows someone else";
    if (!MEM16(c + 0x3AEu))
        return "he is dying";
    if (MEM8(cam))
        return WEAPON_OUT;
    if (mode & MODES_OTHER)
        return OTHER_MODE;
    if (MEM8(ctl + 0x8C4u) || MEM8(ctl + 0x8C5u))
        return "a camera of the zone's own";
    if (MEM8(ctl + 0x700u) == 1u || MEM8(ctl + 0x7FAu) == 1u)
        return "a view set by the game";
    if (MEM8(c + 0x1B5u))
        return "swimming or flying";
    if (controls_mode() != CONTROLS_STORY)      /* a vehicle's gun, the Vault suit, the bat ... */
        return "not on foot as Conker";
    if (conker_PlayerDriving())
        return "driving";
    return NULL;
}

/* The game's camera swings behind him, as its own centre button does it (0x0003D360; as boss_rush.c after the hand). */
static void swing_behind(uint32_t cam)
{
    if (MEM32(cam + 0xC0u) != 1u)
        return;
    MEM8(cam + 0x730u) = 1;
    MEM32(cam + 0x734u) = (uint32_t)(int)(3.0f * MEMF(0x007F9F5Cu));
    MEMF(cam + 0x72Cu) = 0.0f;
}

static float stick_axis(LONG v)
{
    const float f = (float)v / 32767.0f, a = f < 0.0f ? -f : f;
    float k;

    if (a <= STICK_DEAD)
        return 0.0f;
    k = (a - STICK_DEAD) / (1.0f - STICK_DEAD);
    k = k > 1.0f ? 1.0f : k;
    return f < 0.0f ? -k * k : k * k;
}

void first_person_look(float right, float up)
{
    s_yaw = wrap180(s_yaw - right);
    s_pitch += up;
    s_pitch = s_pitch > PITCH_MAX ? PITCH_MAX : s_pitch < -PITCH_MAX ? -PITCH_MAX : s_pitch;
}

/* Our eye and look-at for s_yaw, s_pitch. */
static void our_view(uint32_t c, float eye[3], float at[3])
{
    const float y = s_yaw * 0.017453293f, p = s_pitch * 0.017453293f;
    eye[0] = MEMF(c + 0x78u);
    eye[1] = MEMF(c + 0x7Cu) + s_eye_y;
    eye[2] = MEMF(c + 0x80u);
    at[0] = eye[0] + 100.0f * sinf(y) * cosf(p);
    at[1] = eye[1] + 100.0f * sinf(p);
    at[2] = eye[2] + 100.0f * cosf(y) * cosf(p);
}

/* A weapon comes out, or the aim's camera is on its way back behind him: our view a little longer. 1 = eye and at are set. */
static int hand_over(uint32_t cam, uint32_t c, int out, float eye[3], float at[3])
{
    const uint32_t frame = MEM32(FRAME);
    float e[3], d[3], len, near2 = 0.0f, k, dt;
    int i;

    if (s_hand_t < 0.0f) {
        if (!s_up)
            return 0;
        s_hand_t = s_hand_k = 0.0f;
    }
    for (i = 0; i < 3; i++) {
        e[i] = MEMF(cam + 0x330u + 4u * (uint32_t)i);
        d[i] = MEMF(cam + 0x2F4u + 4u * (uint32_t)i) - e[i];
    }
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if ((uint32_t)s_frame != frame) {
        dt = MEMF(DT);
        dt = dt > 0.0f && dt < 0.25f ? dt : 0.0f;
        s_hand_t += dt;
        if (out && len > 0.01f && (MEM32(cam + 0xC0u) & 0x100u)) {     /* turn to where the aim looks */
            k = 1.0f - expf(-14.0f * dt);
            s_yaw = wrap180(s_yaw + wrap180(atan2f(d[0], d[2]) * 57.29578f - s_yaw) * k);
            if (s_aim)                  /* (its own angle: the camera on its way in looks down at him) */
                s_pitch += (s_aim_pitch - s_pitch) * k;
        }
        our_view(c, eye, at);
        for (i = 0; i < 3; i++)
            near2 += (e[i] - eye[i]) * (e[i] - eye[i]);
        if (out && (near2 < HAND_NEAR * HAND_NEAR || s_hand_k > 0.0f || s_hand_t > HAND_MAX_S))
            s_hand_k += dt / HAND_S;
        if (s_hand_k >= 1.0f || (!out && s_hand_t > HAND_MAX_S)) {
            s_hand_t = -1.0f;
            return 0;
        }
    }
    our_view(c, eye, at);
    if (s_hand_k > 0.0f && len > 0.01f) {
        k = s_hand_k * s_hand_k * (3.0f - 2.0f * s_hand_k);
        for (i = 0; i < 3; i++) {
            at[i] = (at[i] - eye[i]) * (1.0f - k) + d[i] * (100.0f / len) * k;
            eye[i] += (e[i] - eye[i]) * k;
            at[i] += eye[i];
        }
    }
    InterlockedExchange(&s_frame, (LONG)frame);
    InterlockedExchange(&s_up, 1);
    return 1;
}

int first_person_view(uint32_t cam, float eye[3], float at[3])
{
    const uint32_t frame = MEM32(FRAME), c = MEM32(CHARS);
    const char *why;
    float head[3], h = EYE_HEIGHT, dt;
    int have, start;

    if (cam != MEM32(CAMS) || (!s_want && !s_up))
        return 0;
    why = stands_down(cam);
    if (why != s_why) {
        if (s_want || s_up)
            fprintf(stderr, "[FP] %s%s (camera mode 0x%X)\n", why ? "the game's view: " : "from his eyes", why ? why : "",
                    MEM32(cam + 0xC0u));
        s_why = why;
    }
    if (why && s_want && va_ok(c) && (why == WEAPON_OUT || (why == OTHER_MODE && (MEM32(cam + 0xC0u) & 0x100u) && s_aimed))
        && hand_over(cam, c, why == WEAPON_OUT, eye, at)) {
        if (why == WEAPON_OUT)
            s_aimed = 1;
        return 1;
    }
    if (why == WEAPON_OUT) {
        s_aimed = 1;
        s_away_at = 0;
    } else if (why && s_aimed && why == OTHER_MODE && (MEM32(cam + 0xC0u) & 0x100u)
               && (!s_away_at || GetTickCount() - s_away_at < (DWORD)(HAND_MAX_S * 1000.0f))) {
        /* the weapon is away, the aim's camera still leaves his eyes: ours from here (not for the head-cam, the same mode) */
        if (!s_away_at)
            s_away_at = GetTickCount() | 1u;
        why = NULL;
    } else
        s_aimed = 0;
    if (!why || why != WEAPON_OUT)
        s_hand_t = -1.0f;
    if (why) {
        if (s_up && !s_want)
            swing_behind(cam);
        InterlockedExchange(&s_up, 0);
        return 0;
    }

    start = !s_up;
    have = conker_HeadPoint(c, head);
    if (have) {
        h = head[1] - MEMF(c + 0x7Cu);
        if (!(h > 10.0f && h < 400.0f)) {
            h = EYE_HEIGHT;
            have = 0;
        }
    }
    if (start) {
        s_yaw = wrap180(MEMF(c + 0x114u));
        s_pitch = s_aim_pitch > PITCH_MAX ? PITCH_MAX : s_aim_pitch < -PITCH_MAX ? -PITCH_MAX : s_aim_pitch;   /* (0, or the aim's) */
        s_aim_pitch = 0.0f;
        s_eye_y = s_eye_to = h;
        s_eye_off_s = 0.0f;
    }
    if (start || (uint32_t)s_frame != frame) {      /* once a game frame, however often the view is made */
        dt = MEMF(DT);
        dt = dt > 0.0f && dt < 0.25f ? dt : 0.0f;
        /* No head bob unless asked for (the user 2026-12-26: a toggle, off by default): his steps' ups and downs are let go by,
         * a crouch or another size is followed. With it the eye rides on his head joint. In the air his height is the one he
         * left the ground with (the user 2026-12-27: "when you activate tail spin ..., the camera briefly shifts up at the start
         * then shift back in to place": the spin's pose holds his head higher). */
        if (MEMF(c + 0xDCu) > 0.0f) {
            s_eye_off_s = 0.0f;
        } else if (s_bob) {
            s_eye_to = h;
        } else if (h > s_eye_to * 1.18f || h < s_eye_to * 0.82f) {
            s_eye_off_s += dt;
            if (s_eye_off_s >= EYE_WAIT_S)
                s_eye_to = h;
        } else {
            s_eye_off_s = 0.0f;
            s_eye_to += (h - s_eye_to) * (1.0f - expf(-0.5f * dt));     /* his middle height, the steps averaged out */
        }
        s_eye_y += (s_eye_to - s_eye_y) * (1.0f - expf((s_bob ? -30.0f : -10.0f) * dt));
        if (!overlay_menu_open()) {
            const float speed = controls_camera_speed(0, 0), up = stick_axis(s_stick_y);
            first_person_look(stick_axis(s_stick_x) * STICK_YAW_S * speed * dt,
                              (MEM8(INVERT) ? -up : up) * STICK_PITCH_S * speed * dt);
        }
        if (log_on()) {
            static uint32_t said;
            if (start || frame - said >= 60u) {
                said = frame;
                fprintf(stderr, "[FP] frame %u at %.0f %.0f %.0f, yaw %.1f pitch %.1f, eye %.1f; head joint %s%.1f %.1f %.1f "
                        "from his feet; mode 0x%X, stick yaw %d\n", frame, MEMF(c + 0x78u), MEMF(c + 0x7Cu),
                        MEMF(c + 0x80u), s_yaw, s_pitch, s_eye_y, have ? "" : "(none) ",
                        have ? head[0] - MEMF(c + 0x78u) : 0.0f, h, have ? head[2] - MEMF(c + 0x80u) : 0.0f,
                        MEM32(cam + 0xC0u), (int)MEM32(STICK_YAW));
            }
        }
    }
    our_view(c, eye, at);
    InterlockedExchange(&s_frame, (LONG)frame);
    InterlockedExchange(&s_up, 1);
    return 1;
}

int first_person_heading(float *deg)
{
    if (!first_person_up())
        return 0;
    *deg = wrap180(s_yaw - 180.0f);
    return 1;
}

void first_person_move(uint32_t c)
{
    float d, step;
    uint16_t a;

    if (c != MEM32(CHARS) || !first_person_up())
        return;
    MEM32(STICK_YAW) = (uint32_t)(int32_t)(wrap180(s_yaw - 180.0f) * 182.04445f);
    /* Standing on the ground he turns to where we look, so a swing or a context pad goes there. Walking, the stick turns him; with the
     * bat or pan out +0x110 is 0 as he walks (the weapon walk has a speed of its own), so the swing piece says it (the user
     * 2026-12-27: "if you are moving in any direction and start swinging conker start walking forward"). */
    if (MEMF(c + 0x110u) >= 0.5f || MEMF(c + 0xDCu) != 0.0f || MEM8(c + 0x135u) || swing_runs_him())
        return;
    d = wrap180(s_yaw - MEMF(c + 0x114u));
    step = TURN_S * MEMF(DT);
    if (!(d > 0.5f || d < -0.5f) || !(step > 0.0f))
        return;
    d = MEMF(c + 0x114u) + (d > step ? step : d < -step ? -step : d);
    a = (uint16_t)(int32_t)lrintf(wrap180(d - 90.0f) * 182.04445f);
    MEM16(c + 0x170u) = MEM16(c + 0x172u) = MEM16(c + 0x174u) = a;
    MEMF(c + 0x114u) = (float)(int16_t)(uint16_t)(a + 0x4000u) * 0.005493164f;
}

/* char_render_pass's passes: 0 reflection, 1 opaque, 2 transparent, 3 and 4 shadow, 5 and 6 motion blur, 8 light map,
 * 9 fur, 10 refractive, 12 opaque background. His shadow and his reflection stay. */
int first_person_hides(uint32_t index, uint32_t pass)
{
    return index == 0 && pass < 32u
           && ((1u << pass) & (1u << 1 | 1u << 2 | 1u << 5 | 1u << 6 | 1u << 8 | 1u << 9 | 1u << 10 | 1u << 12))
           && (first_person_up() || (s_aim == 2 && !photo_active()));
}

int first_person_hides_att(uint32_t rec)
{
    const uint32_t c = MEM32(CHARS), ctl = va_ok(c) ? MEM32(c + 0x568u) : 0;
    const int armed = va_ok(ctl) && ((MEM32(ctl + 0xA0u) & 0x7Fu) || MEM32(ctl + 0x1F8u));

    if (rec && MEM32(rec + 0xD0u) == 0x344C5357u)       /* the Weapon Selector's wheel: its models hang on him too
                                                           (weapon_models.c WM_TAG) and were gone with the rest */
        return 0;
    if ((s_aim == 2 && !first_person_up()) || (armed && first_person_up()))
        /* aiming, or a weapon out in our own view (Free Swing): what he holds stays, the rest goes with him */
        return rec && !photo_active() && va_ok(c) && MEM8(rec) == MEM8(c + 0x10Bu)
               && (!MEM16(rec + 4u) || conker_JointInHead(c, MEM16(rec + 4u)));   /* joint 0: his tail */
    /* all of them, his hands' too: with the arms gone an idle move's props hung big in the picture (seen 2026-12-26) */
    return rec && first_person_up() && va_ok(c) && MEM8(rec) == MEM8(c + 0x10Bu);
}

int first_person_last_view(void)
{
    return s_up != 0;                   /* the views stand still in photo mode: what the last one was */
}
