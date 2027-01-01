/* Story objects that move out of the way on custom maps: doors, gates, lifts of a kind (map_doors.h; the user 2026-12-29's plan for the night, "a door that
 * opens when someone comes near, or by a switch / a B pad / a goal").
 *
 * The words stand at the end of a "levelbit" or "levelpart" line:   opens <when> <dx dy dz> <seconds>
 *   near <radius>     while a living player or bot is that near to its middle; it shuts again behind them
 *   goal <n>          once that goal of Attack and Defend has fallen
 *   zone <name>       a single-player map: once Conker has been there        beat, collect       once all are beaten, the chocolates are taken
 * The object is moved as the editor's live editing does it: its place (+0x14, whole units) and the game's own update of its matrix and sphere, so what is
 * solid of it goes along. It takes nobody with it. Every PC of an online match moves it by the players it knows, all of them know all. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <windows.h>

#include "recomp_types.h"
#include "map_doors.h"
#include "attack.h"
#include "custom_maps.h"

#define DOORS 64
typedef struct { MapDoor d; int rec, home[3], known, was; float mid[3], half, t; } Door;
static Door s_door[DOORS];
static int s_ndoor;

static int ok(uint32_t p) { return p >= 0x10000u && p < 0x84000000u; }

int door_words(char *line, MapDoor *d)
{
    char *w = strstr(line, " opens ");
    char how[12] = "", what[32] = "";
    int at = 0;
    memset(d, 0, sizeof *d);
    if (!w)
        return 0;
    *w = 0;
    w += 7;
    if (sscanf(w, "%11s %n", how, &at) != 1)
        return 0;
    w += at;
    d->how = !strcmp(how, "near") ? DOOR_NEAR : !strcmp(how, "goal") ? DOOR_GOAL : !strcmp(how, "zone") ? DOOR_ZONE : !strcmp(how, "beat") ? DOOR_BEAT : !strcmp(how, "collect") ? DOOR_COLLECT : 0;
    if (d->how == DOOR_NEAR || d->how == DOOR_GOAL || d->how == DOOR_ZONE) {
        at = 0;
        if (sscanf(w, "%31s %n", what, &at) != 1)
            return d->how = 0;
        w += at;
        d->n = (float)atof(what);
        strcpy(d->zone, what);
    }
    if (!d->how || sscanf(w, "%f %f %f %f", &d->by[0], &d->by[1], &d->by[2], &d->secs) < 3) {
        fprintf(stderr, "[DOOR] can't read what opens it: %s\n", line);
        return d->how = 0;
    }
    if (d->secs < 0.1f)
        d->secs = 1.0f;
    return 1;
}

/* The game's own swing doors among our objects (their step is 0x0006FBD0): +0xC7 bit 2 = locked, bits 0-1: 0 shut, 2 opens, 3 open, 1 shuts. They start locked,
 * and in the story the level's script unlocks them; a push (0x00070700) opens a shut one, and nothing ever shuts it again. The barn's door is solid from its
 * front only: from behind one walked through it. So here: unlocked, whoever is close to a shut one from either side opens it, and it shuts when nobody has been
 * near for two seconds. ("Stays shut" ones have no step.) */
#define SWING_STEP 0x0006FBD0u
static int s_sw_first, s_sw_n;
static struct { uint32_t ob; float mid[3], half, alone; int16_t at[3]; int known; } s_sw[64];
static int s_nsw;

void doors_swing_range(int first, int n)
{
    s_sw_first = first;
    s_sw_n = n;
    s_nsw = 0;
}

void doors_reset(void) { s_ndoor = 0; s_sw_n = s_nsw = 0; }

void doors_add(int rec, const MapDoor *d)
{
    if (!d->how || s_ndoor >= DOORS)
        return;
    memset(&s_door[s_ndoor], 0, sizeof s_door[0]);
    s_door[s_ndoor].d = *d;
    s_door[s_ndoor++].rec = rec;
}

/* The object our record became: the level's own list first, then ours in order. */
static uint32_t object_of(int rec)
{
    const uint32_t base = MEM32(0x008471B8u), k = MEM16(0x0076FD0Au) + (uint32_t)rec, ob = base + 0x150u * k;
    return ok(base) && k < MEM32(0x0076FD10u) && MEM32(ob + 0x60u) && MEM32(ob + 0x144u) ? ob : 0;
}

static int somebody_near(const float mid[3], float r, float up)
{
    const uint32_t base = MEM32(0x0084A5F8u);
    uint32_t i;
    for (i = 0; ok(base) && i < 0x81u; i++) {
        const uint32_t c = base + i * 0x6D0u;
        float x, y, z;
        if (MEM8(0x007819D5u) ? !MEM8(c + 0x64u) || !MEM32(c + 0x568u) : i != 0u)       /* a match's players and bots; the story: Conker alone */
            continue;
        if (!MEM16(c + 0x3AEu))
            continue;
        x = MEMF(c + 0x78u) - mid[0];
        y = MEMF(c + 0x7Cu) - mid[1];
        z = MEMF(c + 0x80u) - mid[2];
        if (x * x + z * z < r * r && fabsf(y) < up)
            return 1;
    }
    return 0;
}

static void swing_frame(float dt)
{
    int i, k;
    for (i = 0; i < s_sw_n; i++) {
        const uint32_t ob = object_of(s_sw_first + i);
        uint8_t st;
        if (!ob || MEM32(ob + 0x88u) != SWING_STEP)
            continue;
        for (k = 0; k < s_nsw && s_sw[k].ob != ob; k++)
            ;
        if (k == s_nsw) {
            if (s_nsw == 64)
                return;
            memset(&s_sw[k], 0, sizeof s_sw[k]);
            s_sw[k].ob = ob;
            s_nsw++;
            MEM8(ob + 0xC7u) &= (uint8_t)~4u;
        }
        st = MEM8(ob + 0xC7u) & 7u;
        if (s_sw[k].known) {                    /* (the editor's live editing moved it: open or shut, its middle goes along) */
            int c;
            for (c = 0; c < 3; c++) {
                const int16_t to = (int16_t)MEM16(ob + 0x14u + 2u * (uint32_t)c);
                s_sw[k].mid[c] += (float)(to - s_sw[k].at[c]);
                s_sw[k].at[c] = to;
            }
        }
        if (!s_sw[k].known) {                   /* its middle as it stands shut */
            if (st != 0u || !cmap_object_middle(ob, s_sw[k].mid, &s_sw[k].half))
                continue;
            memcpy(s_sw[k].at, (const void *)XBOX_PTR(ob + 0x14u), 6);
            s_sw[k].known = 1;
            fprintf(stderr, "[DOOR] a swing door at %.0f %.0f %.0f\n", s_sw[k].mid[0], s_sw[k].mid[1], s_sw[k].mid[2]);
        }
        if (st == 0u && somebody_near(s_sw[k].mid, 125.0f, fmaxf(260.0f, s_sw[k].half + 60.0f))         /* (the Harbour's toilet door is solid 950 high) */)
            MEM8(ob + 0xC7u) = (uint8_t)((MEM8(ob + 0xC7u) & 0xFCu) | 2u);
        else if (st == 3u) {
            s_sw[k].alone = somebody_near(s_sw[k].mid, 330.0f, fmaxf(400.0f, s_sw[k].half + 200.0f)) ? 0.0f : s_sw[k].alone + dt;
            if (s_sw[k].alone > 2.0f) {
                s_sw[k].alone = 0.0f;
                MEM8(ob + 0xC7u) = (uint8_t)((MEM8(ob + 0xC7u) & 0xFCu) | 1u);
            }
        }
    }
}

void doors_frame(int (*story)(const MapDoor *d))
{
    static ULONGLONG last;
    const ULONGLONG now = GetTickCount64();
    const float dt = now - last < 500u ? (float)(now - last) / 1000.0f : 0.0f;
    int i, c;
    if (now == last)
        return;
    last = now;
    swing_frame(dt);
    for (i = 0; i < s_ndoor; i++) {
        Door *w = &s_door[i];
        const uint32_t ob = object_of(w->rec);
        float t = w->t, e;
        int open, moved = 0;
        if (!ob)
            continue;
        if (!w->known) {
            for (c = 0; c < 3; c++)
                w->home[c] = (int16_t)MEM16(ob + 0x14u + 2u * (uint32_t)c);
            if (!cmap_object_middle(ob, w->mid, &w->half))
                for (c = 0; c < 3; c++)
                    w->mid[c] = (float)w->home[c];
            w->known = 1;
            fprintf(stderr, "[DOOR] %d stands at %d %d %d, its middle at %.0f %.0f %.0f\n", i + 1, w->home[0], w->home[1], w->home[2], w->mid[0], w->mid[1], w->mid[2]);
        }
        open = w->d.how == DOOR_NEAR ? somebody_near(w->mid, w->d.n, fmaxf(w->d.n + 300.0f, w->half + 100.0f)) : w->d.how == DOOR_GOAL ? attack_stage() >= (int)w->d.n : story ? story(&w->d) : 0;
        if (open != w->was)
            fprintf(stderr, "[DOOR] %d %s\n", i + 1, open ? "opens" : "shuts");
        w->was = open;
        t += (open ? dt : -dt) / w->d.secs;
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        if (t == w->t)
            continue;
        w->t = t;
        e = t * t * (3.0f - 2.0f * t);
        for (c = 0; c < 3; c++) {
            const uint16_t v = (uint16_t)(int16_t)lrintf((float)w->home[c] + w->d.by[c] * e);
            moved |= MEM16(ob + 0x14u + 2u * (uint32_t)c) != v;
            MEM16(ob + 0x14u + 2u * (uint32_t)c) = v;
        }
        if (moved)
            cmap_object_moved(ob);
    }
}
