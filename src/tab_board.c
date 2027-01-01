/* Hold Tab: the pause menu's scoreboard while a match goes on (to-do 544; tab_board.h).
 *
 * The user (2026-12-28): "When you hold tab, I want it to show you the multiplayers pause menu scoreboard. Only the
 * scoreboard, centered on the screen. The user should still be able to move around/perform all normal controls while the
 * scoreboard is visible."
 *
 * So it is the game's own board, drawn by the game, without its pause. The pause pane (Ghidra 2026-12-28, conker-notes same
 * date) is one model, MPPause [0x00849AA4]: the board's frame on the left, the glass cylinder with the menu on the right.
 * mp_pause_pane_draw 0x00204770 runs every frame and returns at once unless the pane is shown ([0x00849AC0]) and its state
 * [0x00849ACC] is not 0; in state 2 (the pause, fully open) it draws the model, the menu's bands and list (0x00216DB0) and
 * mp_board_draw. While the key is held and no pane of the game's is up, that same draw runs with the state set to 2 for the
 * call alone, so nothing else in the game sees a pause (its input gates read the same state):
 *  - the model is made by the pause's own 0x00207A00 the first time (the game keeps it for the rest of the level) and put
 *    at the end of its opening clip; the cylinder's bones are shrunk to nothing, so only the board's frame is left;
 *  - the menu's bands and list are left out (recomp_manual.c, sub_00216DB0);
 *  - the user (2026-12-28): "remove the timer from the bottom and team scores from the top", then "I want it to say the game
 *    mode at the top, and the players objective/goal at the bottom" (scrolling if too long; mp_objectives.c): both written here,
 *    with the game's own text calls, where the board writes those two;
 *    Since 2026-12-31 the pause's own board has them too (the user: "in the same way as the tab scoreboard ... I want them to
 *    look similar", then, of five pictures, "Go with concept 1"): the mode's name on the left of the top bar and the time left
 *    on its right, each team's score with its badge beside the team's heading in the list, the objective below. Not on the
 *    results' board: tab_board_bars says for which draw;
 *  - the picture is moved so that the board, left of the middle in the pause, stands in it (a lens shift: every part keeps
 *    its place on the frame).
 * It is drawn last of the frame's 2D (sub_002A60B0's end), so the kill list and the HUD's texts go under it. */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "game_modes.h"
#include "mp_objectives.h"
#include "photo_mode.h"             /* overlay_menu_open */
#include "tab_board.h"
#include "ui_text.h"

#define PANE_ON      0x00849AC0u        /* u8 */
#define PANE_STATE   0x00849ACCu        /* 0 none, 1 opening, 2 the pause open, 3 closing ... */
#define PANE_MODEL   0x00849AA4u
#define PANE_SPLIT   0x00849B80u        /* u8: a split screen's half-size panes */
#define TEXT_FADE    0x00776A00u        /* the board's letters, 0..255 */
#define TIME_LIMIT   0x00862C95u        /* s8 minutes: mp_board_draw writes 20 over a match without one */
#define SESSION      0x00863D08u        /* 3 = in a match */
#define DEATHMATCH   0x00862C66u        /* u8: the running match has no map goals (mp_match_start 0x0025B170: the Team Deathmatch
                                         * setting, or in solo Dumbots Mission Aware off: that one leaves the setting's byte 0) */
#define PEN_X        0x00807650u        /* f32: the text's pen (texture px - 128), its y, the line's start */
#define PEN_Y        0x00807654u
#define PEN_X0       0x00807658u
#define PEN_RGBA     0x00807664u        /* u8 x 4 */
#define PEN_CENTRED  0x008076B0u        /* u8: 1 = centred on the texture */
#define MODE_DX      -8.5f              /* the top bar's texture sits off the frame's middle, and the scores a little low in it */
#define MODE_DY      -3.0f
#define TOP_LEFT     -124.0f            /* its ends, the same way from the frame's (the pause's mode name and time left) */
#define TOP_RIGHT    108.0f
#define TEXT_MAX     127u
#define MEASURE      0x100u
#define BAR_ROOM     222.0f             /* of the texture's 256 px: what shows between the bar's ends */
#define SCROLL_WAIT  1.2f               /* seconds the start of a long line stands before it moves */
#define SCROLL_PXS   60.0f              /* ... then texture px a second */
#define SCROLL_GAP   56.0f              /* between its end and its start again */
#define LEVEL_LOADS  0x007819D6u        /* u8 */
#define LEVEL_NOW    0x007FA1F8u
#define ENTER_CLIP   0x005F82F0u        /* "aid\anim\characters\MPPause\pause_enter_1\default.rba" */
#define PROJ_NOW     0x0081B810u        /* the projection the shaders get */
#define BONES        31

extern void sub_00207A00(void);         /* the pause's model made (no arguments) */
extern void sub_00036E30(void);         /* a clip started (eax the clips, cl 0; cdecl name, speed, 0, phase) */
extern void sub_00036760(void);         /* a clip layer (eax the clips + 4, edx the layer) */
extern void sub_00036E90(void);         /* its place 0..1 (eax the clips, edx the layer, xmm1) */
extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */
extern void sub_00218BC0(void);         /* the text's size (cdecl across, down, both) */
extern void sub_003D4F60(void);         /* a text's measure (eax the text; cdecl most, &w, &h, tail) */
extern void sub_003D3E60(void);         /* a text drawn at the pen (cdecl text, 0) */
extern void sub_00218880_gen(void);     /* a text's picture begun (cdecl camera, half width, half height) */
extern void sub_00218B70(void);         /* ... and ended */
extern void sub_00228440(void);         /* a picture on a board's text (eax its name; cdecl x, y, how solid, size) */
extern void sub_002066F0(void);         /* the model's step: clips on, pose (eax the model) */

/* Bones kept (seen one by one 2026-12-28): 0, where the letters are; the frame's left posts 22, 26 and right ones 12, 14
 * with the glass between; the lights in its corners 21, 25, 28, 30. The others (the cylinder, its claws, the folded
 * right-hand pane) go. */
static uint32_t s_keep = 0x56605001u;
static float s_shift[2] = { 0.3124f, 0.0441f };     /* the picture moved across and up: the board in the middle (1 = half a screen) */
static float s_head[6] = { 17.0f, 26.0f, 0.28f, 31.0f, 0.0f, 0.65f };      /* the pause's headings: the badge's x, y, size, the score's x, y, size */
static volatile LONG s_held, s_pads, s_up;
static DWORD s_up_at;                   /* when it came up: a long line starts from its beginning */
static uint32_t s_mem;                  /* guest: a text (TEXT_MAX letters), its measure (MEASURE: w, h) */
static int s_drawing;
static uint32_t s_posed;                /* the model put at the end of its opening */
static uint32_t s_old_state, s_old_fade;
static uint8_t s_old_on, s_old_limit;

static int ptr_ok(uint32_t p)
{
    return p >= 0x10000u && p < 0x84000000u;
}

void tab_board_hold(int held)
{
    InterlockedExchange(&s_held, held != 0);
}

/* Back on a controller (the user 2026-12-28: "Use Back on controller for the scoreboard"): any local player's. */
void tab_board_pad(int port, int held)
{
    if (port < 0 || port > 3)
        return;
    if (held)
        InterlockedOr(&s_pads, 1L << port);
    else
        InterlockedAnd(&s_pads, ~(1L << port));
}

int tab_board_up(void)
{
    return s_up != 0;
}

int tab_board_drawing(void)
{
    return s_drawing;
}

static int s_pause;                     /* the pause's own board is being drawn */
static int s_score[2], s_tediz_first, s_scores;         /* its team scores (SHC, Tediz), the order of the lists; 0 = none to show */

/* Round mp_board_draw: board 0 = the pause's (Hold Tab's draw is one too), 1 = the results'. */
void tab_board_pause_draw(int on, uint32_t board)
{
    static DWORD at;
    s_pause = on && board == 0u && !s_drawing;
    s_scores = 0;
    if (!s_pause)
        return;
    if (GetTickCount() - at > 250u)     /* just come up: a long line starts from its beginning */
        s_up_at = GetTickCount();
    at = GetTickCount();
}

int tab_board_bars(void)
{
    return s_drawing || s_pause;
}

typedef struct { uint32_t eax, ecx, edx, ebx, esi, edi, ebp, esp; } Regs;
static void regs_save(Regs *r)
{
    r->eax = g_eax; r->ecx = g_ecx; r->edx = g_edx; r->ebx = g_ebx;
    r->esi = g_esi; r->edi = g_edi; r->ebp = g_ebp; r->esp = g_esp;
}
static void regs_restore(const Regs *r)
{
    g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx;
    g_esi = r->esi; g_edi = r->edi; g_ebp = r->ebp; g_esp = r->esp;
}
static void push(uint32_t v)
{
    g_esp -= 4;
    MEM32(g_esp) = v;
}

/* The model there and open: 1. */
static int model_ready(void)
{
    Regs r;
    uint32_t m, clips, layer, pose, i, k;

    regs_save(&r);
    m = MEM32(PANE_MODEL);
    if (!m) {
        push(0);
        sub_00207A00();
        regs_restore(&r);
        m = MEM32(PANE_MODEL);
        fprintf(stderr, "[TABBOARD] the pause's model made (%08X)\n", m);
    }
    clips = ptr_ok(m) ? MEM32(m + 0x10u) : 0u;
    if (!ptr_ok(clips))
        return 0;
    g_eax = clips + 4u;
    g_edx = 0;
    push(0);
    sub_00036760();
    layer = g_eax;
    regs_restore(&r);
    if (!s_posed || !ptr_ok(layer)) {   /* the pause's closing clip may be the one in: the opening one again */
        push(0);
        push(0);
        push(0x40000000u);
        push(ENTER_CLIP);
        push(0);
        g_eax = clips;
        g_ecx = 0;
        sub_00036E30();
        regs_restore(&r);
        s_posed = m;
    }
    g_eax = clips;
    g_edx = 0;
    g_xmm1.f[0] = 1.0f;
    push(0);
    sub_00036E90();
    regs_restore(&r);
    g_eax = m;
    push(0);
    sub_002066F0();
    regs_restore(&r);
    pose = MEM32(clips + 0xCu);
    if (!ptr_ok(pose))
        return 0;
    for (i = 0; i < BONES; i++)
        if (!(s_keep >> i & 1u))
            for (k = 0; k < 12u; k++)
                MEMF(pose + 0x40u * i + 4u * k) = 0.0f;
    return 1;
}

/* Tests: RECOMP_TABBOARD_TUNE=<file> with "<keep mask, hex> <across> <up>" and, if wanted, s_head's six, read again twice a second. */
static void tune(void)
{
    static const char *path;
    static int asked;
    static DWORD at;
    FILE *f;
    if (!asked) {
        asked = 1;
        path = getenv("RECOMP_TABBOARD_TUNE");
    }
    if (!path || !*path || GetTickCount() - at < 500u)
        return;
    at = GetTickCount();
    f = fopen(path, "r");
    if (!f)
        return;
    if (fscanf(f, "%x %f %f %f %f %f %f %f %f", &s_keep, &s_shift[0], &s_shift[1], &s_head[0], &s_head[1], &s_head[2], &s_head[3],
               &s_head[4], &s_head[5]) < 3)
        fprintf(stderr, "[TABBOARD] %s: three numbers wanted\n", path);
    fclose(f);
}

int tab_board_begin(void)
{
    const uint32_t lv = MEM32(LEVEL_NOW);
    int on = (s_held || (s_pads && !overlay_menu_open())) && MEM32(SESSION) == 3u && lv != 0x1Du && lv != 0x46u && lv != 0x47u && !MEM8(LEVEL_LOADS)
        && !MEM8(PANE_ON) && !MEM32(PANE_STATE) && !MEM8(PANE_SPLIT);
    if (!on) {
        s_posed = 0;
        InterlockedExchange(&s_up, 0);
        return 0;
    }
    tune();
    if (!model_ready()) {
        InterlockedExchange(&s_up, 0);
        return 0;
    }
    if (!s_up) {
        s_up_at = GetTickCount();
        fprintf(stderr, "[TABBOARD] up\n");
    }
    InterlockedExchange(&s_up, 1);
    s_old_on = MEM8(PANE_ON);
    s_old_state = MEM32(PANE_STATE);
    s_old_fade = MEM32(TEXT_FADE);
    s_old_limit = MEM8(TIME_LIMIT);
    MEM8(PANE_ON) = 1;
    MEM32(PANE_STATE) = 2;
    MEM32(TEXT_FADE) = 0xFFu;
    s_drawing = 1;
    return 1;
}

void tab_board_end(void)
{
    s_drawing = 0;
    MEM8(PANE_ON) = s_old_on;
    MEM32(PANE_STATE) = s_old_state;
    MEM32(TEXT_FADE) = s_old_fade;
    MEM8(TIME_LIMIT) = s_old_limit;
}

/* ---- the two bars' texts ---- */

static void size_set(float across, float down, float both)
{
    Regs r;
    regs_save(&r);
    g_esp -= 4; MEMF(g_esp) = both;
    g_esp -= 4; MEMF(g_esp) = down;
    g_esp -= 4; MEMF(g_esp) = across;
    push(0);
    sub_00218BC0();
    regs_restore(&r);
}

/* The text (UTF-8) into guest memory; its width as the size set now draws it, 0 = nothing to draw. */
static float text_put(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    uint32_t n = 0;
    Regs r;
    regs_save(&r);
    if (!s_mem) {
        push(MEASURE + 0x10u);
        push(0);
        sub_0024EDF0();
        s_mem = ptr_ok(g_eax) ? g_eax : 0u;
        regs_restore(&r);
        if (!s_mem)
            return 0.0f;
    }
    while (*p && n < TEXT_MAX) {
        unsigned c = *p++, more = 0;
        if (c >= 0xF0) { c &= 0x07; more = 3; }
        else if (c >= 0xE0) { c &= 0x0F; more = 2; }
        else if (c >= 0xC0) { c &= 0x1F; more = 1; }
        for (; more && (*p & 0xC0) == 0x80; more--)
            c = (c << 6) | (*p++ & 0x3Fu);
        MEM16(s_mem + 2u * n++) = (uint16_t)(c > 0xFFFF ? '?' : c);
    }
    MEM16(s_mem + 2u * n) = 0;
    if (!n)
        return 0.0f;
    MEMF(s_mem + MEASURE) = MEMF(s_mem + MEASURE + 4u) = 0.0f;
    g_eax = s_mem;
    push(0x005F59F0u);
    push(s_mem + MEASURE + 4u);
    push(s_mem + MEASURE);
    push(0x7FFFFFFFu);
    push(0);
    sub_003D4F60();
    regs_restore(&r);
    return MEMF(s_mem + MEASURE);
}

static void text_draw_at(float x, float y, int centred, uint32_t rgb)
{
    Regs r;
    regs_save(&r);
    MEM8(PEN_RGBA) = (uint8_t)(rgb >> 16);
    MEM8(PEN_RGBA + 1u) = (uint8_t)(rgb >> 8);
    MEM8(PEN_RGBA + 2u) = (uint8_t)rgb;
    MEM8(PEN_RGBA + 3u) = (uint8_t)(MEM32(TEXT_FADE) > 0xFFu ? 0xFFu : MEM32(TEXT_FADE));    /* with the board's own letters */
    MEM8(PEN_CENTRED) = (uint8_t)centred;
    MEMF(PEN_X) = x;
    MEMF(PEN_Y) = y;
    MEMF(PEN_X0) = x;
    push(0);
    push(s_mem);
    push(0);
    sub_003D3E60();
    regs_restore(&r);
}

static void picture_draw_at(uint32_t name, float x, float y, float size)
{
    Regs r;
    regs_save(&r);
    g_esp -= 4; MEMF(g_esp) = size;
    g_esp -= 4; MEMF(g_esp) = 0.8f;     /* how solid, as the game's own badges */
    g_esp -= 4; MEMF(g_esp) = y;
    g_esp -= 4; MEMF(g_esp) = x;
    g_eax = name;
    push(0);
    sub_00228440();
    regs_restore(&r);
}

#define TITLE_RGB 0xFFAF00u             /* the board's own headings */
#define SHC_RGB   0x64FF64u             /* the game's own colours of the two scores (0x002284F0) */
#define TEDIZ_RGB 0xFF6464u
#define PIC_SHC   0x005F567Cu           /* ... and its two badges */
#define PIC_TEDIZ 0x005F5658u
#define CLOCK     0x00849C30u           /* f32: the match's seconds */
#define GOAL_RGB  0xFFFFFFu

/* The pause's board, one of its two headings' pictures just begun (256 texture px over the names' column; second: the lower
 * list's): the team's badge and score at its left end. Badge places count from the picture's corner, the pen's from its middle.
 * A badge leaves the text mode of 0x00218880 (its own shader and states; texts after it don't show), so that is ended
 * (0x00218B70) and begun again, with the arguments still on the stack (camera, half width, half height). */
void tab_board_heading(int second)
{
    const int tediz = (second != 0) != (s_tediz_first != 0);
    char n[16];
    if (!s_pause || !s_scores)
        return;
    tune();
    picture_draw_at(tediz ? PIC_TEDIZ : PIC_SHC, s_head[0], s_head[1], s_head[2]);
    {
        const uint32_t a[3] = { MEM32(g_esp), MEM32(g_esp + 4u), MEM32(g_esp + 8u) };
        Regs r;
        regs_save(&r);
        push(0);
        sub_00218B70();
        regs_restore(&r);
        push(a[2]);
        push(a[1]);
        push(a[0]);
        push(0);
        sub_00218880_gen();
        regs_restore(&r);
    }
    snprintf(n, sizeof n, "%d", s_score[tediz]);
    size_set(1.25f, 1.0f, s_head[5]);
    if (text_put(n) > 0.0f)
        text_draw_at(s_head[3] - 128.0f, s_head[4] - 128.0f, 0, tediz ? TEDIZ_RGB : SHC_RGB);
    MEM8(PEN_CENTRED) = 1;              /* as 0x00218880 leaves it: the upper heading counts on it */
}

/* The pause's top bar: the mode's name on the left, the time left on the right (as the game's own line: the limit less the clock). */
static void mode_and_time(const char *mode, float y)
{
    const int limit = (int8_t)MEM8(TIME_LIMIT), left = (limit < 1 ? 20 : limit) * 60 - (int)MEMF(CLOCK), s = left < 0 ? 0 : left;
    char t[16];
    float w, room;
    snprintf(t, sizeof t, "%02d:%02d", s / 60, s % 60);
    size_set(1.1f, 1.0f, 0.55f);
    w = text_put(t);
    text_draw_at(TOP_RIGHT - w, y, 0, SHC_RGB);
    room = TOP_RIGHT - TOP_LEFT - w - 14.0f;
    w = text_put(mode);
    if (w > room) {
        size_set(1.1f * room / w, 1.0f, 0.55f);
        text_put(mode);
    }
    text_draw_at(TOP_LEFT, y, 0, TITLE_RGB);
}

void tab_board_mode_bar(uint32_t layout)
{
    const int m = gm_now();
    const char *en = m ? gm_mode_name(m) : MEM8(DEATHMATCH) ? N_("Team Deathmatch") : N_("Objectives");
    float w;
    if (s_pause) {                      /* (mp_board_draw's call: the Tediz' score, the SHC's, whose list is first) */
        s_score[1] = (int32_t)MEM32(g_esp + 4u);
        s_score[0] = (int32_t)MEM32(g_esp + 8u);
        s_tediz_first = MEM8(g_esp + 12u) != 0u;
        s_scores = !gm_board_team_scores_off();
        mode_and_time(gm_tr(en), MEMF(layout + 4u) + MODE_DY);
        return;
    }
    size_set(1.1f, 1.0f, 0.55f);
    w = text_put(gm_tr(en));
    if (w <= 0.0f)
        return;
    if (w > BAR_ROOM) {
        size_set(1.1f * BAR_ROOM / w, 1.0f, 0.55f);
        w = BAR_ROOM;
    }
    text_draw_at(-0.5f * w + MODE_DX, MEMF(layout + 4u) + MODE_DY, 0, TITLE_RGB);
}

void tab_board_goal_bar(void)
{
    float w;
    size_set(1.1f, 1.0f, 0.55f);
    w = text_put(mp_objective());
    if (w <= 0.0f)
        return;
    if (w <= BAR_ROOM) {
        text_draw_at(-128.0f, -128.0f, 1, GOAL_RGB);
    } else {                            /* past the ends it is cut by the texture's edge */
        const float t = (float)(GetTickCount() - s_up_at) * 0.001f - SCROLL_WAIT, all = w + SCROLL_GAP;
        const float x = -0.5f * BAR_ROOM - (t > 0.0f ? fmodf(t * SCROLL_PXS, all) : 0.0f);
        text_draw_at(x, -128.0f, 0, GOAL_RGB);
        text_draw_at(x + all, -128.0f, 0, GOAL_RGB);
    }
}

/* The camera's projection as 0x0021F9C0 leaves it (row vectors): in its own record +0x90, in the game's camera (+0xD4 of
 * the record) +0x90, and the shaders' copy. x' = x + shift x w: the shift times the third row's w goes into its x and y. */
void tab_board_camera(uint32_t rec)
{
    uint32_t cam, at[3], i, k;
    if (!s_drawing || !ptr_ok(rec) || !ptr_ok(cam = MEM32(rec + 0xD4u)))
        return;
    at[0] = rec + 0x90u;
    at[1] = cam + 0x90u;
    at[2] = PROJ_NOW;
    for (i = 0; i < 3u; i++)
        for (k = 0; k < 2u; k++)
            MEMF(at[i] + 0x20u + 4u * k) += s_shift[k] * MEMF(at[i] + 0x2Cu);
}
