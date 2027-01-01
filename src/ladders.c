/* Ladders in multiplayer (the user: "can we eventually make it so you can climb ladders in multiplayer?"; the plan with every address:
 * docs/research/berri/plans/ladders.md).
 *
 * The game has them in the story: a zone of action 1, kind 5 puts the player on (0x003C41C0), 0x002DFB70 moves him by the stick, 0x002E0640 lets him off at
 * the top or on the ground, jump lets go (0x002F3B70). In a match three things keep a class off: the gun's state (pb +0x1F8 is 2 with a gun out), the speed the
 * grab asks for (char +0x118 stays 0 for a class) and the camera's mode, 0x100 in every match, at which both steps do nothing. So we make the zone, put
 * a player of this PC on by ourselves with the game's own test for the rest, and show the two steps the story's camera mode while somebody climbs.
 * Bots can't (they have no camera object): whoever isn't a player here is taken off again at once.
 * The zone's number + 1 stands in one byte with a flag, so they come right behind the map's warps, long before 127. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"
#include "ladders.h"
extern int caff_assets_has(const char *rel);    /* caff_redirect.c */
#include "custom_maps.h"
#include "game_modes.h"

#define GRAB_FROM_TOP 250.0f            /* who stands on the ground this near its top isn't put on (the way down over the edge isn't built) */
#define STICK_MIN     40

static Ladder s_l[LADDER_MAX];
static int s_n, s_first = -1;

void ladders_reset(void)
{
    s_n = 0;
    s_first = -1;
}

int ladders_line(const char *line)
{
    Ladder *l = &s_l[s_n];
    if (s_n >= LADDER_MAX)
        return 1;
    if (sscanf(line, "%*s %f %f %f %f %f %f %f", &l->p[0], &l->p[1], &l->p[2], &l->half_w, &l->high, &l->half_d, &l->heading) != 7)
        return 0;
    l->stop = strstr(line, " stop") != NULL;
    s_n++;
    return 1;
}

int ladders_count(void)
{
    return s_n;
}

int ladders_loaded(int zones_before)
{
    static const char *const anim[] = { "climbsladder", "ladderclimbdown", "ladderstance", "ledgeclimb" };
    int i;
    s_first = -1;
    for (i = 0; i < 4 && s_n; i++) {
        char path[128];
        snprintf(path, sizeof path, "anim\\characters\\conker\\Single\\%s\\default.rba", anim[i]);
        if (!caff_assets_has(path)) {
            fprintf(stderr, "[LADDER] %s is missing: no ladders on this map\n", path);
            return 0;
        }
    }
    s_first = zones_before;
    if (s_n)
        fprintf(stderr, "[LADDER] %d on this map\n", s_n);
    return s_n;
}

void ladders_zone(uint32_t z, int i)
{
    const Ladder *l = &s_l[i];
    const float v[6] = { l->p[0], l->p[1], l->p[2], l->half_w, l->high, l->half_d };
    char name[24];
    int k;
    for (k = 0; k < 6; k++)
        MEM16(z + 2u * (uint32_t)k) = (uint16_t)(int16_t)lrintf(v[k]);
    MEMF(z + 0x10u) = l->heading;
    MEM8(z + 0x15u) = 1u << 2 | 2u;     /* action 1, a box */
    MEM8(z + 0x17u) = 5;                /* a ladder */
    MEM32(z + 0x18u) = (uint32_t)l->stop;
    snprintf(name, sizeof name, "berriladder_%02d", i + 1);
    strcpy((char *)XBOX_PTR(z + 0x38u), name);
}

static int here(uint32_t c)             /* a player at this PC */
{
    const uint32_t chars = MEM32(0x0084A5F8u);
    const int slot = (int)((c - chars) / 0x6D0u);
    return c >= chars && slot < 16 && gm_slot_owned(slot) && MEM8(0x00849894u + (uint32_t)slot) != 0xFDu && MEM32(c + 0x564u) >= 0x10000u;
}

void ladders_step(uint32_t c, int stick)
{
    const uint32_t pb = c >= 0x10000u ? MEM32(c + 0x568u) : 0;
    int i;
    if (s_first < 0 || !s_n || pb < 0x10000u || !MEM8(0x007819D5u) || !cmap_armed())
        return;
    if (!here(c)) {
        const uint32_t slot = (c - MEM32(0x0084A5F8u)) / 0x6D0u;
        if (slot < 16u && MEM8(0x00849894u + slot) != 0xFDu)    /* a person at another PC: he climbs there, his place comes from there */
            return;
        if (MEM8(pb + 0xD7u))
            MEM8(pb + 0xD7u) = MEM8(c + 0x181u) = 0;
        return;
    }
    if (MEM8(pb + 0xD7u) || stick < STICK_MIN || MEM8(c + 0x135u) || !MEM16(c + 0x3AEu) || MEM8(c + 0x20Cu) || MEM8(c + 0x180u) || (MEM8(c + 0x181u) && MEM8(c + 0x181u) != 20u))       /* (20: the Demolisher with his bazooka on the shoulder) */
        return;
    for (i = 0; i < s_n; i++) {
        const Ladder *l = &s_l[i];
        const float a = l->heading * 3.14159265f / 180.0f, dx = MEMF(c + 0x78u) - l->p[0], dy = MEMF(c + 0x7Cu) - l->p[1], dz = MEMF(c + 0x80u) - l->p[2];
        const float across = dx * cosf(a) - dz * sinf(a), along = dx * sinf(a) + dz * cosf(a);
        const uint16_t turn = (uint16_t)((uint32_t)lrintf(l->heading * 182.04f) - MEM32(pb + 0x64u));
        if (fabsf(across) > l->half_w + 45.0f || fabsf(along) > l->half_d + 45.0f || dy < -40.0f || dy > l->high - 80.0f)
            continue;
        if (turn < 0x2000u || turn > 0x6000u)           /* he has to face it, 45 degrees to either side */
            continue;
        if (MEM8(c + 0xDCu) == 0 && dy > l->high - GRAB_FROM_TOP)
            continue;
        MEM8(pb + 0xD9u) = 0;                           /* (the game's own five writes) */
        MEM8(pb + 0xD8u) = 0;
        MEM8(c + 0x181u) = 0x12;
        MEM8(pb + 0xD7u) = (uint8_t)((s_first + i + 1) | (l->stop ? 0x80 : 0));
        fprintf(stderr, "[LADDER] a player climbs ladder %d\n", i + 1);
        return;
    }
}

void ladders_camera(int on)
{
    static struct { uint32_t at, was; } keep[4];
    static int n;
    const uint32_t chars = MEM32(0x0084A5F8u);
    int i;
    if (!on) {
        for (i = 0; i < n; i++)
            MEM32(keep[i].at) = keep[i].was;
        n = 0;
        return;
    }
    n = 0;
    if (s_first < 0 || !s_n || chars < 0x10000u || !MEM8(0x007819D5u))
        return;
    for (i = 0; i < 16 && n < 4; i++) {
        const uint32_t c = chars + 0x6D0u * (uint32_t)i, pb = MEM32(c + 0x568u), cam = MEM32(c + 0x564u);
        if (pb < 0x10000u || cam < 0x10000u || !MEM8(pb + 0xD7u) || MEM32(cam + 0xC0u) != 0x100u)
            continue;
        keep[n].at = cam + 0xC0u;
        keep[n++].was = 0x100u;
        MEM32(cam + 0xC0u) = 1u;
    }
}

/* A person at another PC on a ladder. Here nothing puts him on it (the game's own climbing needs a camera object he hasn't got here), so between two reports he
 * fell and was seen at its foot. While the reported place is inside a ladder's box, above the ground, his height follows the report and he doesn't fall.
 * The remote machine's entry and the place still to make up: docs/research/mp/netpos-addresses.md. Once a frame. */
void ladders_remote(void)
{
    static struct { float y; int on; } t[16];
    const uint32_t chars = MEM32(0x0084A5F8u);
    const int machines = (int8_t)MEM8(0x00864EC1u);
    int m, j, i;
    static struct { float foot, v; } fall[16];
    for (i = 0; i < 16 && s_first >= 0 && s_n && chars >= 0x10000u && MEM8(0x007819D5u) && cmap_armed(); i++) {
        /* Who dies on one falls to its foot: he stayed hanging there, and only let go he went on upwards (the climbing's motion, 2026-12-29). */
        const uint32_t c = chars + 0x6D0u * (uint32_t)i, pb = MEM32(c + 0x568u);
        if (pb < 0x10000u || MEM16(c + 0x3AEu)) {
            fall[i].v = 0.0f;
            continue;
        }
        if (MEM8(pb + 0xD7u)) {
            const int l = (MEM8(pb + 0xD7u) & 0x7F) - 1 - s_first;
            MEM8(pb + 0xD7u) = 0;
            if (MEM8(c + 0x181u) == 0x12u)
                MEM8(c + 0x181u) = 0;
            if (l >= 0 && l < s_n) {
                fall[i].foot = s_l[l].p[1] + 10.0f;
                fall[i].v = 4.0f;
            }
        }
        if (fall[i].v > 0.0f) {
            const float step = fminf(3.0f, fmaxf(0.1f, MEMF(0x007FDB8Cu))), y = fmaxf(fall[i].foot, MEMF(c + 0x7Cu) - fall[i].v * step);       /* (1 = a 30th) */
            MEMF(c + 0x7Cu) = MEMF(c + 0x3B8u) = y;
            MEMF(c + 0xD0u) = 0.0f;
            fall[i].v = fminf(40.0f, fall[i].v + 3.0f * step);
        }
    }
    if (s_first < 0 || !s_n || chars < 0x10000u || !MEM8(0x007819D5u) || MEM32(0x00863D08u) != 3u || !cmap_armed()) {
        memset(t, 0, sizeof t);
        return;
    }
    for (m = 0; m < machines && m < 15; m++)
        for (j = 0; j < 2; j++) {
            const uint32_t e = 0x00864EC8u + 0xA50u * (uint32_t)m, s = e + 0x2A0u + 0x12Cu * (uint32_t)j, p = MEM32(e + 0xA3Cu + 4u * (uint32_t)j);
            const uint32_t c = chars + 0x6D0u * p;
            if (MEM32(e + 0x75Cu) != 3u || !(MEM8(e + 0x758u) & 1u << j) || p >= 16u)
                continue;
            if (!MEM8(c + 0x64u) || MEM32(c + 0x568u) < 0x10000u || !MEM16(c + 0x3AEu) || MEM8(0x00849894u + p) == 0xFDu) {
                t[p].on = 0;
                continue;
            }
            if (MEM8(s + 0x6Cu) <= 1u) {        /* a report has just come */
                const float x = MEMF(c + 0x78u) + MEMF(s + 0x10u), y = MEMF(c + 0x7Cu) + MEMF(s + 0x14u), z = MEMF(c + 0x80u) + MEMF(s + 0x18u);
                const int was = t[p].on;
                t[p].on = 0;
                for (i = 0; i < s_n && !t[p].on; i++) {
                    const Ladder *l = &s_l[i];
                    const float a = l->heading * 3.14159265f / 180.0f, dx = x - l->p[0], dy = y - l->p[1], dz = z - l->p[2];
                    if (fabsf(dx * cosf(a) - dz * sinf(a)) < l->half_w + 45.0f && fabsf(dx * sinf(a) + dz * cosf(a)) < l->half_d + 45.0f && dy > 20.0f && dy < l->high)
                        t[p].on = i + 1;
                }
                t[p].y = y;
                if (t[p].on && !was)
                    fprintf(stderr, "[LADDER] a player at another PC is on ladder %d\n", t[p].on);
            }
            if (t[p].on) {
                const float y = MEMF(c + 0x7Cu);
                MEMF(c + 0x7Cu) = MEMF(c + 0x3B8u) = y + (t[p].y - y) * 0.35f;
                MEMF(c + 0xD0u) = 0;
                MEMF(s + 0x14u) = 0;
            }
        }
}
