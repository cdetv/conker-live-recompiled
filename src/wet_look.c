/**
 * Wet fur (to-do 526; F2 "Wet fur"): a character who swam comes out of the
 * water darker and shiny and dries over 8 seconds, fading the whole time.
 * An extra of ours: the original has none. The user 2026-12-25: "Darker and
 * shiny", "Everyone who swims", "8 seconds", and on the look: "Test with
 * flatter fur as well so I can compare and decide if I want it": the
 * console's `wet flat on`.
 *
 * Who is wet: anyone whose swim state (character +0x1B5) is 1 (10 is the
 * bat's flight, never wet), and, as that byte is the players' only, anyone
 * else more than 60 under his water line (+0x228 against his height +0x7C):
 * the depth from which the game itself lets Conker swim (0x002D45D0's entry,
 * conker-notes). Wading does not count. What lives in the water (catfish)
 * never dries, so it would only look dark for good: the second rule asks
 * that he was seen on dry land first. The levels whose "water" is sewage,
 * juice, slime or poo make nobody wet.
 *
 * Each character's value is 0..1 on the game's clock [0x007F9F4C], so
 * photo mode and the pause hold it, and every frame rate dries alike. It
 * goes back to 0 at once when the level changes, the clock runs back, the
 * record gets another character, or he jumps farther than anyone moves in
 * a frame (a warp, a respawn). It belongs to the character: every view of a
 * split screen shows the same. Online nothing is sent: each PC works it out
 * from the places it has.
 *
 * How it looks, while his draws are on (wet_look_char .. wet_look_restore,
 * from the wrappers of 0x0007FB00 and 0x000780E0 in recomp_manual.c):
 *   darker   the light the game sends for him (0x0012F500) times
 *            wet_look_light: the ambient's 36 floats and the key light's
 *            colour. Works without per-pixel lighting. The game keeps that
 *            light for the same frame's later passes, so what he holds and
 *            his tail darken with him
 *   shine    a highlight of the key light in the per-pixel lit shader
 *            (toolkit host effect NV_HOST_FX_CHAR_LOOK = 19), which needs
 *            the view's camera (view_eye.c): asked for only while somebody
 *            is wet
 *   flat     the fur shells' length (char_fur_shell_count's scale) shorter
 *
 * RECOMP_WET_FUR=0 (wet_fur = 0) off; RECOMP_WET_FLAT=1 the flat version
 * from the start.
 */
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "view_eye.h"
#include "warp.h"
#include "water.h"
#include "wet_look.h"

#define CHARS       0x81u
#define CHAR_SIZE   0x6D0u
#define SWIM_DEPTH  60.0f               /* under the line: swimming */
#define LAND_SECS   1.0f                /* so long out of the water: he
                                         * does not live in it */
#define WET_IN_SECS 0.4f                /* dry to wet, in the water */
#define JUMP        200.0f              /* moved so far in a frame: a warp */
#define STEP_MAX    0.5f                /* the longest step taken at once */

static struct {
    uint32_t who;                       /* type and id; 0 = nobody */
    float x, y, z;
    float land;                         /* seconds seen out of the water */
    float wet;                          /* 0..1 */
} s_c[CHARS];
static float s_clock = -1.0f;
static uint32_t s_level = 0xFFFFFFFFu;
static int s_fluid;                     /* this level's water is none */
static int s_now = -1;                  /* whose draws are on; -1 nobody */

static volatile int g_on = -1, g_flat = -1;     /* < 0: not read yet */
static volatile float g_ask = -1.0f, g_hold = -1.0f;
static volatile float g_player;         /* for the console's answer */
/* First values, for the user's look (the plan: 35 % darker). */
static const float k_own[WET_VALUES] = { 35.0f, 100.0f, 24.0f, 8.0f, 70.0f };
static const float k_lo[WET_VALUES] = { 0.0f, 0.0f, 1.0f, 0.5f, 0.0f };
static const float k_hi[WET_VALUES] = { 90.0f, 300.0f, 200.0f, 120.0f, 95.0f };
static volatile float g_tune[WET_VALUES] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
#define SHINE_GAIN 1.6f                 /* the shine at 100 %, x the (already
                                         * darkened) key light */

static void read_env(void)
{
    const char *e;

    if (g_on < 0) {
        e = getenv("RECOMP_WET_FUR");
        g_on = e && *e == '1';
    }
    if (g_flat < 0) {
        e = getenv("RECOMP_WET_FLAT");
        g_flat = e && *e == '1';
    }
}

static float value(int i)
{
    const float t = g_tune[i];
    return t >= 0.0f ? t : k_own[i];
}

/* Water that is none: no wet fur there. */
static int level_fluid(uint32_t level)
{
    const char *n = conker_WarpLevelName((int)level);

    return water_level_fluid(level)
        || (n && (!strcmp(n, "PooCabin") || !strcmp(n, "PooBoss")));
}

void wet_look_frame(void)
{
    const float clock = MEMF(0x007F9F4Cu);
    const uint32_t level = MEM32(0x007FA1F8u), arr = MEM32(0x0084A5F8u);
    const uint32_t cams = MEM32(0x008470DCu);
    const uint32_t me = cams ? MEM32(cams + 0x3E0u) : 0u;
    const float ask = g_ask, hold = g_hold;
    float dt, player = 0.0f;
    uint32_t i;
    int any = 0;

    read_env();
    s_now = -1;
    if (level != s_level || !(clock >= s_clock) || !arr || !g_on) {
        memset(s_c, 0, sizeof s_c);
        s_level = level;
        s_fluid = level_fluid(level);
        s_clock = clock == clock ? clock : -1.0f;
        if (!arr || !g_on) {
            g_player = 0.0f;
            view_eye_want(VIEW_EYE_WET, 0);
            return;
        }
    }
    dt = clock - s_clock;
    dt = dt > 0.0f ? (dt < STEP_MAX ? dt : STEP_MAX) : 0.0f;
    s_clock = clock;
    if (ask >= 0.0f)
        g_ask = -1.0f;                  /* taken */
    for (i = 0; i < CHARS; i++) {
        const uint32_t c = arr + i * CHAR_SIZE;
        const uint32_t who = MEM32(c + 0x64u)
            ? (MEM32(c + 0x68u) << 8 | MEM8(c + 0x10Bu)) + 1u : 0u;
        const float x = MEMF(c + 0x78u), y = MEMF(c + 0x7Cu);
        const float z = MEMF(c + 0x80u), line = MEMF(c + 0x228u);
        const int has_line = line > -9999.0f && line < 9999.0f;
        const uint8_t state = MEM8(c + 0x1B5u);
        float dx, dy, dz;
        int swims;

        if (!who || who != s_c[i].who || !(x == x && y == y && z == z)) {
            memset(&s_c[i], 0, sizeof s_c[i]);
            s_c[i].who = who;
            if (!who)
                continue;
        } else {
            dx = x - s_c[i].x;
            dy = y - s_c[i].y;
            dz = z - s_c[i].z;
            if (dx * dx + dy * dy + dz * dz > JUMP * JUMP)
                s_c[i].wet = 0.0f;
        }
        s_c[i].x = x;
        s_c[i].y = y;
        s_c[i].z = z;
        if (!has_line || y > line) {
            if (s_c[i].land < LAND_SECS)
                s_c[i].land += dt;
        }
        swims = state == 1u
             || (state == 0u && has_line && y < line - SWIM_DEPTH
                 && s_c[i].land >= LAND_SECS);
        if (swims && !s_fluid)
            s_c[i].wet += dt / WET_IN_SECS;
        else
            s_c[i].wet -= dt / value(WET_TIME);
        if (ask >= 0.0f)
            s_c[i].wet = ask / 100.0f;
        if (hold >= 0.0f)
            s_c[i].wet = hold / 100.0f;
        s_c[i].wet = s_c[i].wet > 0.0f
                   ? (s_c[i].wet < 1.0f ? s_c[i].wet : 1.0f) : 0.0f;
        if (s_c[i].wet > 0.0f)
            any = 1;
        if (c == me)
            player = s_c[i].wet;
    }
    g_player = player;
    view_eye_want(VIEW_EYE_WET, any && value(WET_SHINE) > 0.0f);
}

int wet_look_char(uint32_t number)
{
    const int before = s_now;

    s_now = number < CHARS ? (int)number : -1;
    return before;
}

static int number_of(uint32_t record)
{
    const uint32_t arr = MEM32(0x0084A5F8u);

    if (!arr || record < arr || record >= arr + CHARS * CHAR_SIZE
        || (record - arr) % CHAR_SIZE)
        return -1;
    return (int)((record - arr) / CHAR_SIZE);
}

int wet_look_owner(uint32_t record)
{
    return wet_look_char((uint32_t)number_of(record));
}

void wet_look_restore(int before)
{
    s_now = before;
}

static float wet_now(void)
{
    return s_now >= 0 && g_on > 0 ? s_c[s_now].wet : 0.0f;
}

float wet_look_light(void)
{
    const float w = wet_now();

    return w > 0.0f ? 1.0f - w * value(WET_DARK) / 100.0f : 1.0f;
}

void wet_look_shine(uint32_t prm[WET_LOOK_PARAMS])
{
    const float w = wet_now();
    float f[WET_LOOK_PARAMS] = { 0.0f, 0.0f };

    if (w > 0.0f && value(WET_SHINE) > 0.0f) {
        f[0] = w * SHINE_GAIN * value(WET_SHINE) / 100.0f;
        f[1] = value(WET_SHARP);
    }
    memcpy(prm, f, sizeof f);
}

float wet_look_fur(uint32_t record)
{
    int n;

    if (g_on <= 0 || g_flat <= 0 || (n = number_of(record)) < 0
        || !(s_c[n].wet > 0.0f))
        return 1.0f;
    return 1.0f - s_c[n].wet * value(WET_FLAT_BY) / 100.0f;
}

void conker_SetWetFur(int on)
{
    read_env();
    g_on = on != 0;
}

int conker_GetWetFur(void)
{
    read_env();
    return g_on;
}

void conker_SetWetFlat(int on)
{
    read_env();
    g_flat = on != 0;
}

int conker_GetWetFlat(void)
{
    read_env();
    return g_flat;
}

void conker_SetWetValue(int i, float v)
{
    if (i >= 0 && i < WET_VALUES)
        g_tune[i] = v >= k_lo[i] && v <= k_hi[i] ? v : -1.0f;
}

void conker_GetWetValues(float out[WET_VALUES])
{
    int i;

    for (i = 0; i < WET_VALUES; i++)
        out[i] = value(i);
}

void conker_WetAll(float percent, int hold)
{
    const float p = percent > 100.0f ? 100.0f : percent;

    if (hold)
        g_hold = p >= 0.0f ? p : -1.0f;
    else if (p >= 0.0f)
        g_ask = p;
}

float conker_GetWet(float *held)
{
    if (held)
        *held = g_hold;
    return g_player * 100.0f;
}
