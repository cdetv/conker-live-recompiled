/*
 * Quick Options in the multiplayer pause (to-do 376; quick_options.h, quick_options.c): the overlay side. The rows
 * are the game's own, in the pause's list (the user 2026-12-06: "I want pause screen quick options to be on the
 * games own menu, and only open the full screen options menu for the full/advanced options"); the settings three of
 * them show live here, because settings_set / options_set run on the overlay thread only: Aim Sensitivity (the
 * pausing player's device: the mouse's sensitivity while that player is on the keyboard and mouse, keys or the
 * mouse used last, else their controller's multiplayer aim speed, mp_camera_speed<slot>), Kill List Size and Name
 * Tag Size (F2's). Each overlay frame (qo_overlay_tick) applies the steps the game side posted, then reads the
 * values again into a snapshot the game side copies.
 */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <utility>
#include <vector>

#include "controls.h"
#include "options.h"
#include "quick_options_page.h"
#include "settings.h"

extern "C" int overlay_pad_last(void);

static SRWLOCK s_lock = SRWLOCK_INIT;
static std::vector<std::pair<int, int>> s_steps;
static unsigned s_posted;               /* the last step's number (the game side's) */
static QoSnap s_snap;
static bool s_have;

/* The two sizes' steps (F2's values for mp_killfeed_scale and mp_tag_scale). */
static const int SIZES[] = { 0, 50, 75, 100, 125, 150 };
#define NSIZES ((int)(sizeof SIZES / sizeof SIZES[0]))

static int size_index(const char *key)
{
    const int v = atoi(settings_get(key));
    int best = 3;
    for (int i = 0; i < NSIZES; i++)
        if (SIZES[i] == v)
            best = i;
    return best;
}

static void size_step(const char *key, int d)
{
    int i = size_index(key) + d;
    char b[16];
    if (i < 0 || i >= NSIZES)
        return;                         /* the ends: no wrap, as F2's choice */
    snprintf(b, sizeof b, "%d", SIZES[i]);
    if (options_set(key, b))
        fprintf(stderr, "[QUICKOPT] %s = %s\n", key, b);
}

/* The pausing player's aim: the mouse (that player on the keyboard and mouse, keys or the mouse used last)
 * or their controller's slot. */
static bool aim_mouse(void)
{
    return controls_player_kbm(qo_player()) != 0;
}

#define AIM_PAD_LO   25.0f              /* mp_camera_speedN: the Controls page's range */
#define AIM_PAD_HI   300.0f
#define AIM_MOUSE_LO 10.0f              /* mp_mouse_x: the Controls page's range */
#define AIM_MOUSE_HI 400.0f
#define AIM_STEP     5.0f

static void aim_key(char *key, size_t n)
{
    snprintf(key, n, "mp_camera_speed%d", qo_player() + 1);
}

static float aim_value(void)
{
    char key[24];
    if (aim_mouse())
        return (float)atof(settings_get("mp_mouse_x"));
    aim_key(key, sizeof key);
    return (float)atof(settings_get(key));
}

static void aim_set(float v)
{
    char b[24], key[24];
    if (aim_mouse()) {
        const float x = (float)atof(settings_get("mp_mouse_x")), y = (float)atof(settings_get("mp_mouse_y"));
        float ny;
        v = v < AIM_MOUSE_LO ? AIM_MOUSE_LO : v > AIM_MOUSE_HI ? AIM_MOUSE_HI : v;
        ny = x > 0.0f ? y * v / x : v;  /* up and down keep their ratio to left and right */
        ny = ny < AIM_MOUSE_LO ? AIM_MOUSE_LO : ny > AIM_MOUSE_HI ? AIM_MOUSE_HI : ny;
        snprintf(b, sizeof b, "%.0f", v);
        settings_set("mp_mouse_x", b);
        snprintf(b, sizeof b, "%.0f", ny);
        settings_set("mp_mouse_y", b);
        fprintf(stderr, "[QUICKOPT] mouse sensitivity %.0f / %.0f\n", v, ny);
    } else {
        v = v < AIM_PAD_LO ? AIM_PAD_LO : v > AIM_PAD_HI ? AIM_PAD_HI : v;
        aim_key(key, sizeof key);
        snprintf(b, sizeof b, "%.0f", v);
        settings_set(key, b);
        fprintf(stderr, "[QUICKOPT] %s = %s\n", key, b);
    }
    controls_apply();
}

extern "C" void qo_post(int row, int dir, unsigned seq)
{
    AcquireSRWLockExclusive(&s_lock);
    s_steps.emplace_back(row, dir);
    s_posted = seq;
    ReleaseSRWLockExclusive(&s_lock);
}

extern "C" int qo_snapshot(QoSnap *out)
{
    int ok;
    AcquireSRWLockShared(&s_lock);
    ok = s_have;
    if (ok)
        *out = s_snap;
    ReleaseSRWLockShared(&s_lock);
    return ok;
}

extern "C" void qo_overlay_tick(void)
{
    std::vector<std::pair<int, int>> steps;
    unsigned done;
    if (qo_beat_age() > 1000u)
        return;                         /* the rows are not up */
    AcquireSRWLockExclusive(&s_lock);
    steps.swap(s_steps);
    done = s_posted;
    ReleaseSRWLockExclusive(&s_lock);
    for (const auto &st : steps) {
        if (st.first == QO_AIM)
            aim_set(aim_value() + AIM_STEP * (float)st.second);
        else if (st.first == QO_KILLS)
            size_step("mp_killfeed_scale", st.second);
        else if (st.first == QO_TAGS)
            size_step("mp_tag_scale", st.second);
    }
    QoSnap sn = {};
    sn.done = done;
    sn.mouse = aim_mouse();
    const float lo = sn.mouse ? AIM_MOUSE_LO : AIM_PAD_LO, hi = sn.mouse ? AIM_MOUSE_HI : AIM_PAD_HI;
    const float aim = aim_value();
    sn.aim_count = (int)floorf((hi - lo) / AIM_STEP + 0.5f) + 1;
    sn.aim_idx = (int)floorf((aim - lo) / AIM_STEP + 0.5f);
    sn.aim_idx = sn.aim_idx < 0 ? 0 : sn.aim_idx >= sn.aim_count ? sn.aim_count - 1 : sn.aim_idx;
    snprintf(sn.aim_words, sizeof sn.aim_words, "%.0f %%", aim);
    sn.kills = size_index("mp_killfeed_scale");
    sn.tags = size_index("mp_tag_scale");
    AcquireSRWLockExclusive(&s_lock);
    s_snap = sn;
    s_have = true;
    ReleaseSRWLockExclusive(&s_lock);
}
