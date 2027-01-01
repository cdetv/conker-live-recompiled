/*
 * The ID Tool (to-do 173, --debug only; named by the user 2026-11-09): "what is at the crosshair (screen centre), on
 * screen and in the log: a character's number, type and energy, an object or world-model piece, the texture's hash".
 *
 * The picture itself answers (the user 2026-12-25: "A new way through the picture"). For one frame the toolkit tries
 * every draw of the first view's 3D picture at its middle pixel (NV_HOST_FX_PROBE, pixel_probe.h); what passes the depth
 * test there is on the list, front to back. The draws carry a mark of what they belong to (NV_HOST_FX_WHO, sent by the
 * draw wrappers in recomp_manual.c only in such a frame). The marks go from the frame's start (the solid level is drawn
 * before the world draw 0x002A5AA0) to the end of the first view's world draw, so the glow, the sights, the HUD and the
 * menus are not on the list. Off: no mark, no draw, nothing.
 *
 * Threads: the game thread asks and names (it reads the game's memory), the overlay's shows and answers the console.
 */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "id_tool.h"
#include "console.h"
#include "debug_tools.h"
#include "warp.h"
#include "../xboxrecomp/src/kernel/pixel_probe.h"

#define CHARS       0x0084A5F8u     /* -> the character records */
#define CHAR_SIZE   0x6D0u
#define CHAR_NAMES  0x006A58F0u     /* their types' names, 0x205 of them */
#define MODEL_NAMES 0x006A6108u     /* the attachment models' names */
#define OBJS        0x008471B8u     /* -> the level's placed objects */
#define OBJ_SIZE    0x150u
#define MULTI       0x007819D5u
#define CAMERA      0x0084B868u     /* -> the camera of the view being drawn; its viewport +0xD4 x, y, w, h */
#define EVERY_MS    333u            /* the box: three times a second */
#define LOST_MS     3000u

#ifndef _WIN32
extern int xbox_FramebufferWindowSetClipboard(const char *utf8);
#endif

typedef struct {
    char  line[ID_LINES][ID_LINE];
    int   n;
    float at[2];
    char  tex[20];                  /* the first texture's name, for the clipboard */
} Answer;

static Answer s_answer[2];
static volatile LONG s_front = -1;      /* which one is shown, -1 = none yet */
static volatile LONG s_on, s_ask, s_ready;
static ULONGLONG s_asked_at;            /* overlay thread */

/* Game thread. */
static int s_marking, s_waiting, s_seen_view, s_report;
static uint32_t s_serial;
static ULONGLONG s_last;
static float s_at[2];
static float s_view[4];             /* the first view's place in the frame, from the frame before */

static uint32_t g32(uint32_t va)
{
    uint32_t v = 0;
    return conker_Peek(va, &v, 4) ? v : 0;
}

static float gf(uint32_t va)
{
    const uint32_t v = g32(va);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

static int16_t g16(uint32_t va)
{
    int16_t v = 0;
    return conker_Peek(va, &v, 2) ? v : 0;
}

/* The string a table's entry points to, "" when there is none. */
static void table_name(uint32_t entry, char *out, size_t size)
{
    const uint32_t p = g32(entry);
    size_t i = 0;

    if (p)
        for (; i + 1 < size && conker_Peek(p + (uint32_t)i, &out[i], 1) && out[i]; i++)
            if ((unsigned char)out[i] < 0x20 || (unsigned char)out[i] > 0x7E)
                break;
    out[i] = '\0';
}

static void char_name(uint32_t n, char *out, size_t size)
{
    const uint32_t c = g32(CHARS) + n * CHAR_SIZE, type = g32(c + 0x68u);
    uint8_t multi = 0;

    conker_Peek(MULTI, &multi, 1);
    if (n == 0 && multi) {              /* you never play Conker there (user 2026-12-08) */
        snprintf(out, size, "the player");
        return;
    }
    out[0] = '\0';
    if (type < 0x205u)
        table_name(CHAR_NAMES + type * 4u, out, size);
    if (!out[0])
        snprintf(out, size, "type %u", type);
}

static void away(float x, float y, float z, char *out, size_t size)
{
    float px, py, pz;

    out[0] = '\0';
    if (conker_PlayerPos(&px, &py, &pz))
        snprintf(out, size, ", %.0f away", sqrtf((x - px) * (x - px) + (y - py) * (y - py) + (z - pz) * (z - pz)));
}

/* A placed object's name: the last folder of its model's path ("aid\\bfdmodel\\levelbits\\World1\\WINDMILL_RED_DOOR\\default.rbm").
 * Every object that is drawn has one: record +0x60 -> its model, +0x10 -> the path. Two with one model have one name. */
static void object_name(uint32_t n, char *out, size_t size)
{
    const uint32_t m = g32(g32(OBJS) + n * OBJ_SIZE + 0x60u);
    char path[0x104], *end, *p;

    out[0] = '\0';
    if (!m)
        return;
    table_name(m + 0x10u, path, sizeof path);
    if (!(end = strrchr(path, '\\')))
        return;
    *end = '\0';                        /* \default.rbm */
    p = strrchr(path, '\\');
    snprintf(out, size, "%s", p ? p + 1 : path);
}

static void who_text(const XboxProbeHit *h, char *out, size_t size)
{
    static const char *const passes[] = { "the level", "the level (see-through)", "the level (water or glass)" };
    char name[64], far_[32];
    uint32_t r;

    switch (h->who) {
    case ID_WHO_CHAR:
        r = g32(CHARS) + h->num * CHAR_SIZE;
        char_name(h->num, name, sizeof name);
        away(gf(r + 0x78u), gf(r + 0x7Cu), gf(r + 0x80u), far_, sizeof far_);
        snprintf(out, size, "%s, character %u, energy %d%s", name, h->num, (int)(uint16_t)g16(r + 0x3AEu),
                 h->num ? far_ : "");
        break;
    case ID_WHO_ATTACH: {
        char owner[64] = "";
        table_name(MODEL_NAMES + (h->num & 0xFFFFu) * 4u, name, sizeof name);
        if ((h->num >> 16) != 0xFFFFu)
            char_name(h->num >> 16, owner, sizeof owner);
        if (owner[0])
            snprintf(out, size, "%s (model %u) on %s, character %u", name[0] ? name : "a part", h->num & 0xFFFFu, owner,
                     h->num >> 16);
        else
            snprintf(out, size, "%s (model %u)", name[0] ? name : "a part", h->num & 0xFFFFu);
        break;
    }
    case ID_WHO_OBJECT: {
        uint8_t id = 0;
        const float x = g16(g32(OBJS) + h->num * OBJ_SIZE + 0x14u);
        const float y = g16(g32(OBJS) + h->num * OBJ_SIZE + 0x16u);
        const float z = g16(g32(OBJS) + h->num * OBJ_SIZE + 0x18u);
        conker_Peek(g32(OBJS) + h->num * OBJ_SIZE + 0xC6u, &id, 1);
        away(x, y, z, far_, sizeof far_);
        object_name(h->num, name, sizeof name);
        snprintf(out, size, "%s%sobject %u (id %u) at %.0f %.0f %.0f%s", name, name[0] ? ", " : "", h->num, id, x, y, z, far_);
        break;
    }
    case ID_WHO_LEVEL:
        snprintf(out, size, "%s", passes[h->num < 3 ? h->num : 0]);
        break;
    case ID_WHO_EFFECT:
        snprintf(out, size, "an effect (layer %u)", h->num);
        break;
    default:
        snprintf(out, size, "part of the scene (draw %u)", h->draw);
    }
}

/* The names of a hit's textures, the first `max` of them; returns how many it has. */
static int tex_text(const XboxProbeHit *h, char *out, size_t size, int max)
{
    size_t n = 0;
    int k = 0;

    out[0] = '\0';
    for (int st = 0; st < 4; st++) {
        const char src = h->tex[st].src;
        if (src == '-' || !src)
            continue;
        if (k++ >= max || n >= size)
            continue;
        if (h->tex[st].name)
            n += (size_t)snprintf(out + n, size - n, "%s%016llX %ux%u", n ? ", " : "",
                                  (unsigned long long)h->tex[st].name, h->tex[st].w, h->tex[st].h);
        else
            n += (size_t)snprintf(out + n, size - n, "%s%s %ux%u", n ? ", " : "",
                                  src == 'M' ? "a movie" : src == 'G' ? "a cube or volume" : "a picture drawn before",
                                  h->tex[st].w, h->tex[st].h);
    }
    return k;
}

static void add(Answer *a, const char *lead, const char *text)
{
    if (a->n < ID_LINES)
        snprintf(a->line[a->n++], ID_LINE, "%s%s", lead, text);
}

static int same_who(const XboxProbeHit *a, const XboxProbeHit *b)
{
    return a->who == b->who && a->num == b->num && a->who != ID_WHO_NONE;
}

static void name_it(const XboxProbeHit *hit, int n, uint32_t draws)
{
    const LONG next = s_front == 0 ? 1 : 0;
    Answer *a = &s_answer[next];
    char t[ID_LINE], x[ID_LINE];
    int first = 0, st;

    memset(a, 0, sizeof *a);
    a->at[0] = s_at[0];
    a->at[1] = s_at[1];
    while (first < n && !hit[first].solid)
        first++;
    if (first == n)
        first = 0;                      /* nothing solid: the frontmost */
    if (!n) {
        add(a, "", "nothing is drawn there");
    } else {
        const XboxProbeHit *h = &hit[first];
        XboxProbeHit body;
        if ((h->who == ID_WHO_CHAR || h->who == ID_WHO_ATTACH) && h->tex[0].name && h->tex[1].name) {
            body = *h;                  /* stage 0 is a mask they all share (seen 2026-12-26), stage 1 the skin */
            body.tex[0] = h->tex[1];
            body.tex[1] = h->tex[0];
            h = &body;
        }
        who_text(h, t, sizeof t);
        add(a, "", t);
        for (st = 0; st < 4 && !a->tex[0]; st++)
            if (h->tex[st].name)
                snprintf(a->tex, sizeof a->tex, "%016llX", (unsigned long long)h->tex[st].name);
        if (tex_text(h, t, sizeof t, 1)) {
            add(a, "texture ", t);
            if (tex_text(h, t, sizeof t, 4) > 1) {
                const char *more = strstr(t, ", ");
                if (more)
                    add(a, "with ", more + 2);
            }
        }
        for (int i = first - 1; i >= 0; i--)
            if (!same_who(&hit[i], h)) {
                who_text(&hit[i], t, sizeof t);
                add(a, "in front, see-through: ", t);
                break;
            }
        for (int i = first + 1; i < n; i++)
            if (!same_who(&hit[i], h)) {
                who_text(&hit[i], t, sizeof t);
                add(a, "behind it: ", t);
                break;
            }
    }
    InterlockedExchange(&s_front, next);
    if (!s_report)
        return;
    s_report = 0;
    fprintf(stderr, "[ID] %d of %u draws at the middle, front to back:\n", n, draws);
    for (int i = 0; i < n; i++) {
        who_text(&hit[i], t, sizeof t);
        tex_text(&hit[i], x, sizeof x, 4);
        fprintf(stderr, "[ID]   %s draw %u: %s; textures %s\n", hit[i].solid ? "solid" : "blend", hit[i].draw, t,
                x[0] ? x : "none");
    }
    InterlockedExchange(&s_ready, 1);
}

/* ---- the draw hooks (game thread) ---- */

void id_tool_draw_begin(void)
{
    XboxProbeHit hit[XBOX_PROBE_HITS];
    uint32_t serial, draws;
    int n;

    s_marking = s_seen_view = 0;
    if (!s_waiting)
        return;
    n = xbox_ProbeResult(hit, XBOX_PROBE_HITS, &serial, &draws);
    if (serial != s_serial) {
        s_serial = serial;
        s_waiting = 0;
        name_it(hit, n, draws);
    } else if (GetTickCount64() - s_last > LOST_MS) {
        s_waiting = 0;
    }
}

int id_tool_poll(void)
{
    return s_waiting;
}

void id_tool_view(void)
{
    uint32_t cam;
    int i;

    if (s_seen_view || !(cam = g32(CAMERA)))
        return;
    s_seen_view = 1;                    /* split screen: the first player's view */
    for (i = 0; i < 4; i++)
        s_view[i] = gf(cam + 0xD4u + 4u * (uint32_t)i);
}

int id_tool_begin(uint32_t prm[3])
{
    const ULONGLONG now = GetTickCount64();
    float x, y;

    if (s_waiting || (!s_ask && !(s_on && now - s_last >= EVERY_MS)))
        return 0;
    if (!(s_view[2] >= 1.0f && s_view[3] >= 1.0f))
        return 0;                       /* no view drawn yet */
    x = floorf(s_view[0] + s_view[2] * 0.5f) + 0.5f;
    y = floorf(s_view[1] + s_view[3] * 0.5f) + 0.5f;
    s_at[0] = x / 640.0f;
    s_at[1] = y / 480.0f;
    prm[0] = 1u;
    memcpy(&prm[1], &x, 4);
    memcpy(&prm[2], &y, 4);
    if (InterlockedExchange(&s_ask, 0))
        s_report = 1;
    xbox_ProbeResult(NULL, 0, &s_serial, NULL);     /* the answer after this one is ours */
    s_last = now;
    s_marking = 1;
    return 1;
}

int id_tool_end(void)
{
    if (!s_marking)
        return 0;
    s_marking = 0;
    s_waiting = 1;
    return 1;
}

int id_tool_marking(void)
{
    return s_marking;
}

/* ---- the console and the box ---- */

void id_tool_ask(void)
{
    s_asked_at = GetTickCount64();
    InterlockedExchange(&s_ready, 0);
    InterlockedExchange(&s_ask, 1);
}

void id_tool_set(int on)
{
    InterlockedExchange(&s_on, on ? 1 : 0);
    fprintf(stderr, "[ID] the ID Tool's box: %s\n", on ? "on" : "off");
}

int id_tool_get(void)
{
    return (int)s_on;
}

int id_tool_text(char out[ID_LINES][ID_LINE], float at[2])
{
    const LONG f = s_front;

    if (f < 0)
        return 0;
    memcpy(out, s_answer[f].line, sizeof s_answer[f].line);
    at[0] = s_answer[f].at[0];
    at[1] = s_answer[f].at[1];
    return s_answer[f].n;
}

static void to_clipboard(const char *text)
{
    const char *e = getenv("RECOMP_ONLINE_NOCLIP");

    if (e && *e == '1')                 /* test copies leave the PC's clipboard alone */
        return;
#ifdef _WIN32
    if (OpenClipboard(NULL)) {
        const size_t len = strlen(text) + 1;
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, len);
        if (h) {
            EmptyClipboard();
            memcpy(GlobalLock(h), text, len);
            GlobalUnlock(h);
            if (!SetClipboardData(CF_TEXT, h))
                GlobalFree(h);
        }
        CloseClipboard();
    }
#else
    xbox_FramebufferWindowSetClipboard(text);
#endif
}

void id_tool_console_frame(void)
{
    char line[ID_LINES][ID_LINE], tex[20];
    float at[2];
    int n;

    if (!s_asked_at)
        return;
    if (!InterlockedExchange(&s_ready, 0)) {
        if (GetTickCount64() - s_asked_at > LOST_MS) {
            s_asked_at = 0;
            InterlockedExchange(&s_ask, 0);
            console_complain("id: no answer (a level has to be on the screen)");
        }
        return;
    }
    s_asked_at = 0;
    n = id_tool_text(line, at);
    for (int i = 0; i < n; i++)
        console_reply("%s", line[i]);
    memcpy(tex, s_answer[s_front].tex, sizeof tex);
    if (tex[0]) {
        to_clipboard(tex);
        console_reply("(the texture's name is on the clipboard)");
    }
}
