/*
 * The collision and trigger wireframe (to-do 58, `--debug` only): the level's collision triangles and its trigger
 * zones drawn as lines over the game's picture from the game camera, by the console's
 * `wireframe collide|triggers|on|off` (console.c). Taken from the Berri Editor research overlay (branch
 * worktree-berri-research, src/berri_overlay.cpp: the camera, the zones, the collision; the user 2026-11-16: "the Berri
 * overlay's reading / drawing code may come into main for it (not the editor)"), with the collision found by the
 * node route (docs/research/r5-big-cheats-checks.md "58"), not the prototype's memory scan, and a memory check that
 * asks no system call (guest RAM, then the toolkit's own page table), so it runs the same on native Linux.
 *
 * Camera: [0x0084B868], its world matrix at +0x50 (rows right, up, forward, position; it looks down -forward), field
 * of view +0x104 (radians; degrees above 3.2), aspect +0x108, near +0x10C.
 * Zones (docs/research/berri/r-berri-zones.md): [0x0084B4A0] records of 0x78 bytes, [0x00802324] of them: s16 origin
 * +0 / +2 / +4 (y up), s16 radius / half width +6, height +8, half depth +0xA, u8 +0x15 = shape (low 2 bits: 0
 * cylinder, 1 sphere, 2 box, 3 gate) | action << 2, u8 +0x17 sub-kind, f32 sin / cos of the tilt +0x24 / +0x28 and of
 * the heading +0x2C / +0x30, name +0x38 (0x40 bytes). Local -> world (the game's test 0x003C61F0):
 * f = sp*ly + cp*lz, dy = cp*ly - sp*lz, dx = cy*lx + sy*f, dz = cy*f - sy*lx.
 * Collision: the level's mesh node (type +0x10 = 6) in the tree under [[[0x0076FE14]+0x10]] (child +4, next +0xC),
 * its entry [node+0x1C]: s16 x, y, z, pad vertices at [e], u16 a, b, c, surface triangles at [e+0x10], their count
 * [e+0x14], shift byte e+5; world = vertex x the level's scale [0x0076FE20] / (1 << shift).
 */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "imgui.h"
#include "wireframe.h"

extern "C" {
extern ptrdiff_t g_xbox_mem_offset;
int guest_vmem_committed(uint32_t va, uint32_t bytes);
}

enum { WF_COLLIDE = WIREFRAME_COLLIDE, WF_TRIGGERS = WIREFRAME_TRIGGERS };

static int s_bits;

/* Readable guest memory without a system call: guest RAM (one mapping, always there), else the toolkit's own page
 * table of the memory above it (committed pages only). */
static bool rd(uint32_t a, uint32_t n)
{
    const uint64_t end = (uint64_t)a + n;
    if (a < 0x00010000u || !n)
        return false;
    if (end <= 0x04000000u)
        return true;
    return guest_vmem_committed(a, n) != 0;
}

static uint32_t g32(uint32_t a)
{
    return *(volatile uint32_t *)((uintptr_t)a + g_xbox_mem_offset);
}

static float gf(uint32_t a)
{
    uint32_t v = g32(a);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

static int g16(uint32_t a)
{
    return *(volatile int16_t *)((uintptr_t)a + g_xbox_mem_offset);
}

static unsigned gu16(uint32_t a)
{
    return *(volatile uint16_t *)((uintptr_t)a + g_xbox_mem_offset);
}

static unsigned g8(uint32_t a)
{
    return *(volatile uint8_t *)((uintptr_t)a + g_xbox_mem_offset);
}

struct Cam {
    float r[3], u[3], f[3], p[3];
    float sx, sy, nearz;            /* screen scale per unit of x / z, y / z */
    float ox, oy, pw, ph;           /* the picture's rectangle in the window */
};

/* The game camera; the picture is taken as the camera's aspect fitted into the window, centred (bars at the sides
 * or top and bottom when the shapes differ). */
static bool get_cam(Cam *c, float w, float h)
{
    const uint32_t cam = g32(0x0084B868u);
    float fov, aspect, t;
    if (!rd(cam, 0x120) || !(w > 0.0f) || !(h > 0.0f))
        return false;
    for (int i = 0; i < 3; i++) {
        c->r[i] = gf(cam + 0x50 + 4 * i);
        c->u[i] = gf(cam + 0x60 + 4 * i);
        c->f[i] = -gf(cam + 0x70 + 4 * i);
        c->p[i] = gf(cam + 0x80 + 4 * i);
    }
    fov = gf(cam + 0x104);
    aspect = gf(cam + 0x108);
    c->nearz = gf(cam + 0x10C);
    if (!(fov > 0.0f) || !(aspect > 0.1f) || !(aspect < 10.0f))
        return false;
    if (fov > 3.2f)
        fov *= 3.14159265f / 180.0f;
    if (!(c->nearz > 0.0f) || c->nearz > 100.0f)
        c->nearz = 1.0f;
    c->pw = w;
    c->ph = h;
    c->ox = c->oy = 0.0f;
    if (w / h > aspect * 1.01f) {
        c->pw = h * aspect;
        c->ox = (w - c->pw) * 0.5f;
    } else if (w / h < aspect * 0.99f) {
        c->ph = w / aspect;
        c->oy = (h - c->ph) * 0.5f;
    }
    t = tanf(fov * 0.5f);
    c->sy = (c->ph * 0.5f) / t;
    c->sx = (c->pw * 0.5f) / (t * aspect);
    return true;
}

static void to_cam(const Cam *c, const float *wp, float *o)
{
    const float d[3] = { wp[0] - c->p[0], wp[1] - c->p[1], wp[2] - c->p[2] };
    o[0] = d[0] * c->r[0] + d[1] * c->r[1] + d[2] * c->r[2];
    o[1] = d[0] * c->u[0] + d[1] * c->u[1] + d[2] * c->u[2];
    o[2] = d[0] * c->f[0] + d[1] * c->f[1] + d[2] * c->f[2];
}

static ImVec2 proj(const Cam *c, const float *v)
{
    return ImVec2(c->ox + c->pw * 0.5f + v[0] / v[2] * c->sx, c->oy + c->ph * 0.5f - v[1] / v[2] * c->sy);
}

/* A world line, cut at the near plane. */
static void line3(ImDrawList *dl, const Cam *c, const float *a, const float *b, ImU32 col)
{
    float ca[3], cb[3];
    to_cam(c, a, ca);
    to_cam(c, b, cb);
    if (ca[2] < c->nearz && cb[2] < c->nearz)
        return;
    if (ca[2] < c->nearz || cb[2] < c->nearz) {
        float *in = ca[2] < c->nearz ? cb : ca, *out = ca[2] < c->nearz ? ca : cb;
        const float t = (in[2] - c->nearz) / (in[2] - out[2]);
        for (int i = 0; i < 3; i++)
            out[i] = in[i] + (out[i] - in[i]) * t;
    }
    dl->AddLine(proj(c, ca), proj(c, cb), col, 1.5f);
}

/* ---- trigger zones ------------------------------------------------------------------------------ */

struct Zone {
    float o[3], sy, cy, sp, cp;
};

static void local_to_world(const Zone *z, float lx, float ly, float lz, float *w)
{
    const float f = z->sp * ly + z->cp * lz;
    w[0] = z->o[0] + z->cy * lx + z->sy * f;
    w[1] = z->o[1] + z->cp * ly - z->sp * lz;
    w[2] = z->o[2] + z->cy * f - z->sy * lx;
}

/* What a zone is for (docs/research/berri/r-berri-zones.md). */
static const char *zone_kind(unsigned a)
{
    switch (a) {
    case 0: return "camera";
    case 1: return "flags";
    case 2: case 31: return "sound";
    case 3: return "script";
    case 4: return "mini";
    case 5: return "enemies";
    case 6: return "reflection";
    case 7: return "tune chan";
    case 8: return "EXIT";
    case 9: case 10: case 15: case 16: case 24: return "light";
    case 11: return "B PAD";
    case 12: case 17: case 18: case 19: case 20: case 21: case 22: case 23: return "effect";
    case 13: return "CUTSCENE";
    case 14: return "music";
    case 25: return "audio";
    case 26: return "WARP";
    case 27: return "room";
    case 30: return "particles";
    default: return "?";
    }
}

static ImU32 action_colour(unsigned action)
{
    static const ImU32 pal[8] = {
        IM_COL32(255, 80, 80, 220), IM_COL32(80, 220, 255, 220), IM_COL32(255, 210, 60, 220),
        IM_COL32(120, 255, 120, 220), IM_COL32(255, 120, 255, 220), IM_COL32(255, 160, 60, 220),
        IM_COL32(160, 160, 255, 220), IM_COL32(230, 230, 230, 220),
    };
    return pal[(action * 5 + action / 8) & 7];
}

#define ZONE_RANGE 2500.0f              /* zones farther than this from the camera (plus their size) are left out */

static int draw_zones(ImDrawList *dl, const Cam *cam)
{
    const uint32_t arr = g32(0x0084B4A0u), n = g32(0x00802324u);
    static const int box_e[12][2] = { {0,1},{1,3},{3,2},{2,0},{4,5},{5,7},{7,6},{6,4},{0,4},{1,5},{2,6},{3,7} };
    int drawn = 0;
    if (!n || n > 4096 || !rd(arr, n * 0x78u))
        return 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t r = arr + i * 0x78u;
        const unsigned b15 = g8(r + 0x15), shape = b15 & 3, action = b15 >> 2;
        const float rad = (float)g16(r + 6), hgt = (float)g16(r + 8), dep = (float)g16(r + 0xA);
        const ImU32 col = action_colour(action);
        Zone z;
        float a[3], b[3], oc[3];
        z.o[0] = (float)g16(r);
        z.o[1] = (float)g16(r + 2);
        z.o[2] = (float)g16(r + 4);
        z.sp = gf(r + 0x24);
        z.cp = gf(r + 0x28);
        z.sy = gf(r + 0x2C);
        z.cy = gf(r + 0x30);
        if (!(fabsf(z.cp) + fabsf(z.sp) > 0.5f)) {   /* unset: upright */
            z.sp = 0.0f;
            z.cp = 1.0f;
        }
        if (!(fabsf(z.cy) + fabsf(z.sy) > 0.5f)) {
            z.sy = 0.0f;
            z.cy = 1.0f;
        }
        to_cam(cam, z.o, oc);
        if (sqrtf(oc[0] * oc[0] + oc[1] * oc[1] + oc[2] * oc[2]) > ZONE_RANGE + fabsf(rad) + fabsf(hgt))
            continue;
        if (shape == 0) {                            /* cylinder */
            const int seg = 20;
            for (int k = 0; k < seg; k++) {
                const float a0 = 6.2831853f * k / seg, a1 = 6.2831853f * (k + 1) / seg;
                for (int top = 0; top < 2; top++) {
                    local_to_world(&z, rad * cosf(a0), top ? hgt : 0.0f, rad * sinf(a0), a);
                    local_to_world(&z, rad * cosf(a1), top ? hgt : 0.0f, rad * sinf(a1), b);
                    line3(dl, cam, a, b, col);
                }
                if (k % 5 == 0) {
                    local_to_world(&z, rad * cosf(a0), 0.0f, rad * sinf(a0), a);
                    local_to_world(&z, rad * cosf(a0), hgt, rad * sinf(a0), b);
                    line3(dl, cam, a, b, col);
                }
            }
        } else if (shape == 2) {                     /* box */
            float c8[8][3];
            for (int k = 0; k < 8; k++)
                local_to_world(&z, (k & 1) ? rad : -rad, (k & 4) ? hgt : 0.0f, (k & 2) ? dep : -dep, c8[k]);
            for (int k = 0; k < 12; k++)
                line3(dl, cam, c8[box_e[k][0]], c8[box_e[k][1]], col);
        } else if (shape == 3) {                     /* gate: a rectangle, crossed */
            float q[4][3];
            local_to_world(&z, -rad, 0.0f, 0.0f, q[0]);
            local_to_world(&z, rad, 0.0f, 0.0f, q[1]);
            local_to_world(&z, rad, hgt, 0.0f, q[2]);
            local_to_world(&z, -rad, hgt, 0.0f, q[3]);
            for (int k = 0; k < 4; k++)
                line3(dl, cam, q[k], q[(k + 1) & 3], col);
            line3(dl, cam, q[0], q[2], col);
            line3(dl, cam, q[1], q[3], col);
        } else {                                     /* sphere: three rings */
            const int seg = 24;
            for (int k = 0; k < seg; k++) {
                const float a0 = 6.2831853f * k / seg, a1 = 6.2831853f * (k + 1) / seg;
                const float c0 = rad * cosf(a0), s0 = rad * sinf(a0), c1 = rad * cosf(a1), s1 = rad * sinf(a1);
                const float p0[3][3] = { { z.o[0] + c0, z.o[1], z.o[2] + s0 }, { z.o[0] + c0, z.o[1] + s0, z.o[2] },
                                         { z.o[0], z.o[1] + c0, z.o[2] + s0 } };
                const float p1[3][3] = { { z.o[0] + c1, z.o[1], z.o[2] + s1 }, { z.o[0] + c1, z.o[1] + s1, z.o[2] },
                                         { z.o[0], z.o[1] + c1, z.o[2] + s1 } };
                for (int q = 0; q < 3; q++)
                    line3(dl, cam, p0[q], p1[q], col);
            }
        }
        if (oc[2] > cam->nearz) {
            char nm[0x41], label[128];
            for (int k = 0; k < 0x40; k++)
                nm[k] = (char)g8(r + 0x38 + (uint32_t)k);
            nm[0x40] = 0;
            snprintf(label, sizeof label, "%s.%u %s", zone_kind(action), g8(r + 0x17), nm);
            dl->AddText(proj(cam, oc), col, label);
        }
        drawn++;
    }
    return drawn;
}

/* ---- collision ---------------------------------------------------------------------------------- */

/* The level's collision mesh node: the first node of type 6 in the tree under [[[0x0076FE14]+0x10]] (child +4, next
 * +0xC), walked without recursion and with every node read checked. 0 when not there (menus, a load). */
static uint32_t mesh_node(void)
{
    const uint32_t res = g32(0x0076FE14u);
    uint32_t obj, stack[256];
    int sp = 0, seen = 0;
    if (!rd(res, 0x14) || !rd(obj = g32(res + 0x10), 4))
        return 0;
    stack[sp++] = g32(obj);
    while (sp > 0 && seen < 4096) {
        uint32_t n = stack[--sp];
        while (n && seen++ < 4096) {
            if (!rd(n, 0x20))
                break;
            if (g32(n + 0x10) == 6u)
                return n;
            if (g32(n + 4) && sp < 256)
                stack[sp++] = g32(n + 4);
            n = g32(n + 0xC);
        }
    }
    return 0;
}

static ImU32 surface_colour(unsigned s)
{
    const unsigned h = s * 2654435761u;
    return IM_COL32(80 + (h & 0x7F), 80 + ((h >> 8) & 0x7F), 80 + ((h >> 16) & 0x7F), 160);
}

#define COLL_RANGE 1200.0f              /* triangles this far in front of the camera (their first corner) */
#define COLL_MAX   8000                 /* most triangles drawn a frame */

static uint32_t s_said_res;

static int draw_collision(ImDrawList *dl, const Cam *cam)
{
    const uint32_t node = mesh_node(), e = node ? g32(node + 0x1C) : 0;
    uint32_t v, t, n;
    float scale, lv;
    int drawn = 0;
    if (!rd(e, 0x18))
        return 0;
    v = g32(e);
    t = g32(e + 0x10);
    n = g32(e + 0x14);
    lv = gf(0x0076FE20u);
    if (!(lv > 0.01f && lv < 100.0f))
        lv = 1.0f;
    scale = lv / (float)(1u << (g8(e + 5) & 15u));
    if (g32(0x0076FE14u) != s_said_res) {
        s_said_res = g32(0x0076FE14u);
        fprintf(stderr, "[WIRE] collision: %u triangles (mesh node 0x%08X, scale %.2f, shift %u); trigger zones: %u\n",
                n, node, lv, g8(e + 5) & 15u, g32(0x00802324u));
    }
    if (!n || n > 400000u || !rd(t, n * 8u))
        return 0;
    /* the vertex numbers are u16: the whole range checked once when it reads, else each corner */
    const bool v_all = rd(v, 8u * 65536u);
    for (uint32_t i = 0; i < n && drawn < COLL_MAX; i++) {
        const uint32_t r = t + 8u * i;
        const unsigned idx[3] = { gu16(r), gu16(r + 2), gu16(r + 4) }, surf = gu16(r + 6);
        float p[3][3], c0[3];
        if (idx[0] == idx[1] && idx[1] == idx[2])
            continue;
        if (!v_all && (!rd(v + 8u * idx[0], 8) || !rd(v + 8u * idx[1], 8) || !rd(v + 8u * idx[2], 8)))
            continue;
        for (int k = 0; k < 3; k++)
            for (int j = 0; j < 3; j++)
                p[k][j] = (float)g16(v + 8u * idx[k] + 2u * (uint32_t)j) * scale;
        to_cam(cam, p[0], c0);
        if (c0[2] < cam->nearz || c0[2] > COLL_RANGE || fabsf(c0[0]) > c0[2] * 1.5f + 100.0f)
            continue;
        const ImU32 col = surface_colour(surf);
        line3(dl, cam, p[0], p[1], col);
        line3(dl, cam, p[1], p[2], col);
        line3(dl, cam, p[2], p[0], col);
        drawn++;
    }
    return drawn;
}

/* ---- the console's switches and the frame ------------------------------------------------------- */

int wireframe_overlay_get(void)
{
    return s_bits;
}

void wireframe_overlay_set(int bits)
{
    s_bits = bits & (WF_COLLIDE | WF_TRIGGERS);
    s_said_res = 0;
    fprintf(stderr, "[WIRE] overlay: %s%s%s\n", s_bits & WF_COLLIDE ? "collision" : "",
            s_bits == (WF_COLLIDE | WF_TRIGGERS) ? " and " : "", s_bits & WF_TRIGGERS ? "trigger zones" : s_bits ? "" : "off");
}

/* From overlay.cpp's frame, before ImGui::Render: under its windows, over the game's picture. */
void wireframe_overlay_draw(float w, float h)
{
    Cam cam;
    ImDrawList *dl;
    if (!s_bits || !get_cam(&cam, w, h))
        return;
    dl = ImGui::GetBackgroundDrawList();
    if (s_bits & WF_COLLIDE)
        draw_collision(dl, &cam);
    if (s_bits & WF_TRIGGERS)
        draw_zones(dl, &cam);
}
