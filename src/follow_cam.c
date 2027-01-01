/**
 * The follow cam (to-do 241; the multiplayer release; docs/todo.md 241, the
 * user's design of 2026-12-03 and the answers of 2026-12-04): when a player
 * dies, the game's own countdown ("Respawn in 00:0x") plays, then instead of
 * the respawn-point pane the camera follows a living teammate. RB / LB (the
 * game's White / Black) or the arrow keys pick the next / previous one, A,
 * Space or a left click leaves for the usual respawn-point pane, Y or C opens
 * the pause menu's class list (a class picked goes on to that pane too, as the
 * original's Change Class does). Always on, no option.
 *
 *  - No teammate alive: the camera stays where the player died (the game's own
 *    view of the body) and jumps to a teammate as soon as one is alive again;
 *    never an enemy in a team match (fair online).
 *  - Nobody else in the match on the player's team (an online 1-on-1 without
 *    bots): the killer, kill cam style (the user 2026-12-05), and only the
 *    killer: the dead player's ctl +0x3A4 (killer slot + 1, set by the kill
 *    bookkeeping 0x00241000 at the fatal hit) read when the follow cam starts.
 *    No killer (a fall, the player's own grenade) or the killer dead too
 *    (watched LOST_MS, then let go): the spot where the player died until the
 *    respawn. RB / LB do nothing while alone.
 *  - The mouse (player 1) and the right stick turn the camera round the
 *    followed player and tilt it (the user 2026-12-05): the turn is kept
 *    relative to their heading (it turns with them) until another player is
 *    followed, who starts from behind. The stick follows the profile's own
 *    "Invert Y Look" (profile [0x00862CD0 + 4 x local player] +0x11B5, 0 =
 *    inverted, as 0x0004D1F0 reads it), the mouse the F2 multiplayer mouse
 *    invert (mouse_look in recomp_manual.c takes it directly).
 *  - Out of lives (Number of Lives on, the last one gone): the game puts the
 *    player out of the match (player_died 0x002CCD90: state 10 and the out bits);
 *    the follow cam then keeps going with no respawn, the view drawing the world
 *    again (the out bit cleared for the draw only) and faded back in.
 *  - Split screen: each local player their own (the game has two pad records,
 *    so two local players at most); keys and mouse act for player 1.
 *  - Online: every machine for its own players (the host keeps a remote dead
 *    player in state 0xD until that player respawns on their own machine).
 *
 * The hold: the player state machine 0x002CB8A0 (runs in a match only while
 * [0x00863D08] = 3) sends a dead player (state 2) whose countdown (+0x212) ran
 * out to the respawn-point pane (state 0xE, 0x001FF3B0). While the follow cam
 * holds a player, its state reads 1 for that call (the machine skips state 1
 * entirely) and 2 again right after, so everything else still sees the game's
 * own "dead". A player who would go out of the match there (lives on, fewer
 * than 2 left) is never held, so the match's own end rules still see them out.
 *
 * The view: the camera controller's own fixed view (+0x7FA = 1, eye +0x7FC,
 * roll / pitch / yaw +0x808 / +0x80C / +0x810, degrees), which
 * camera_update_view_matrix (0x00046490) takes for one frame, as the
 * respawn-point pane's spawn cameras do (0x001FF900). The camera stays the dead
 * player's own (nothing is written into the followed player): eye 141 above
 * and 273 behind the followed character as the game's multiplayer camera sits
 * (measured 2026-12-04), looking level along its heading (+0x114, degrees;
 * this view's yaw is the view heading atan2(dx, dz) itself, unlike the
 * controller's own yaw +0x60, which is heading + 180), the heading eased; the
 * camera's own wall test (conker_wall_ray, recomp_manual.c) pulls the eye in.
 *
 * Y / C: a dead player may not open the pause (0x00220190: alive only); while
 * the follow cam asks for it (follow_pause_wanted, wrapper sub_00220190) the
 * queued Start opens it, then [0x00849874] = 4 | 0x80 shows its class list.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "follow_cam.h"
#include "game_modes.h"                /* gm_ffa: Free for All has no teammates */
#include "photo_mode.h"                 /* overlay_menu_open */
#include "ui_text.h"
#include "prompt_keys.h"               /* the keyboard's key pictures (to-do 292) */
#include "prompt_set.h"

#define LEVEL        0x007FA1F8u
#define MP_FLAG      0x007819D5u    /* u8: a multiplayer match */
#define SESSION      0x00863D08u    /* 3 = in a match (the state machine runs) */
#define VIEWS_M1     0x0084A144u    /* views - 1 */
#define CHARS        0x0084A5F8u    /* characters, 0x6D0 each */
#define NPLAYERS     0x006BCFEBu    /* s8: players in the match (humans and bots) */
#define LOCAL_IDX    0x00862CCBu    /* s8 x2: each local player's character */
#define OUT_IN       0x007FCB48u    /* bit i: player i is out of the match */
#define OUT_DRAW     0x007FCB54u    /* bit v: no world draw for view v */
#define ENDING       0x00776541u    /* u8: the match is ending */
#define LIVES_ON     0x00862C8Bu    /* u8: Number of Lives on */
#define LIVES        0x008761F8u    /* s8 per player, 0x24 apart (mp_player_stat_get 3) */
#define CAMS         0x008470DCu    /* camera records, 0x770 each */
#define CAM_SIZE     0x770u
#define PADS         0x008470FCu    /* per local player: [+8] = its input record (+4 held) */
#define PAUSE_UP     0x00849AC0u    /* u8: the multiplayer pause is up */
#define PAUSE_FLAGS  0x00849874u    /* the pause's cursor (low bits) and lists (0x80 classes) */
#define PAUSE_OWNER  0x00776558u    /* u8: the local player who paused */
#define GAME_LANG    0x007FA1DCu    /* 0/1 English, 2 ja, 3 de, 4 fr, 5 es, 6 it */
#define CLASS_OF     0x007761F4u    /* u8 per player: its class */
#define FADE         0x00771C50u    /* per view 0x20: the screen fade */
#define TEXT_SCALE   0x00648D40u    /* the respawn countdown's text scale */

#define CHANGE_CLASS 4u             /* the pause list's Change Class row */
#define TYPE_SPECTATOR 0x42u        /* char +0x64: the game's own spectator (an online human out of lives) */

/* The pad record's bits (+4 held): A, Y, Black (LB), White (RB). */
#define PB_LEFT      0x0004u    /* the D-pad (the user 2026-12-21: alongside LB / RB) */
#define PB_RIGHT     0x0008u
#define PB_A         0x0100u
#define PB_Y         0x0800u
#define PB_BLACK     0x1000u
#define PB_WHITE     0x2000u

/* Our inputs. */
#define FI_NEXT      1u
#define FI_PREV      2u
#define FI_RESPAWN   4u
#define FI_CLASS     8u

#define PROFILES     0x00862CD0u    /* per local player: its multiplayer profile */
#define PROF_NORMAL_Y 0x11B5u       /* u8: 0 = "Invert Y Look" ticked */

#define CAM_HEIGHT   141.0f         /* the game's multiplayer camera over the feet */
#define CAM_DIST     273.0f         /* ... and behind */
#define STICK_DEAD   0.15f          /* the right stick's dead zone (its floats, -1..1) */
#define STICK_YAW    150.0f         /* degrees a second at full throw */
#define STICK_TILT   100.0f
#define TILT_MIN     (-60.0f)       /* looking down: the camera above the followed player */
#define TILT_MAX     20.0f          /* looking up: the camera low behind them (30: only their head showed) */
#define EYE_FLOOR    35.0f          /* the lowest the camera goes: over the followed player's feet */
#define YAW_SIGN     1.0f           /* the view's yaw: + = turn right (shots 2026-12-05) */
#define PITCH_SIGN   (-1.0f)        /* the view's pitch +0x80C: + = look down (shots 2026-12-05) */
#define TURN_RATE    5.0f           /* the heading's easing, 1/s */
#define FIT_RATE     8.0f           /* the wall pull-in grows back, 1/s */
#define LOST_MS      1500u          /* a followed player who dies is watched this long */
#define DEG          0.017453292f

enum { M_NONE, M_HELD, M_OUT };
enum { C_NONE, C_ASKED, C_OPENING, C_OPEN };

typedef struct {
    int mode;
    int own;                /* own character index */
    int target;             /* followed character, -1 = own spot */
    int cut;                /* the next camera frame jumps (a new target) */
    int armed;              /* respawn pressed, waiting for it to be let go */
    int released;           /* respawn taken: not held again until the state changes */
    int faded;              /* out: the view's fade put back once */
    int cls;                /* Y / C: the pause's class list (C_*) */
    int cls_was;            /* the class before Y */
    int release_after;      /* a class picked: let go once the pause has closed */
    uint32_t prev;          /* last frame's inputs (FI_*) */
    int killer;             /* alone on the team: whoever killed the player, -1 none (or let go) */
    float yaw;              /* the eased view heading, degrees */
    float turn, tilt;       /* the mouse's / stick's: degrees round the heading, up */
    float fit;              /* the free share of the camera line */
    ULONGLONG lost_ms, cam_ms, cls_ms;
} Follow;

static Follow s_f[2] = { { 0, -1, -1 }, { 0, -1, -1 } };
static uint32_t s_draw_cleared;     /* views whose out bit the draw cleared */
static uint32_t s_block;            /* our guest block: the hint lines (two views) */

int  xbox_KbmHeld(unsigned input);
int  xbox_PadLiveLine(const char *line);
int  conker_wall_ray(uint32_t cam, const float from[3], float to[3]);
extern void sub_001F2B30(void);     /* text scale (xmm0) */
extern void sub_001F25F0(void);     /* the font printf (cl flags; x, y, format) */
extern void sub_0024EDF0(void);     /* the game's malloc (cdecl size) */

static int ptr_ok(uint32_t p)
{
    return p >= 0x00010000u && p < 0x84000000u;
}

static uint32_t char_of(int i)
{
    uint32_t chars = MEM32(CHARS);
    return ptr_ok(chars) && i >= 0 && i < 16 ? chars + 0x6D0u * (uint32_t)i : 0;
}

static uint32_t ctl_of(uint32_t c)
{
    uint32_t ctl = c ? MEM32(c + 0x568u) : 0;
    return ptr_ok(ctl) ? ctl : 0;
}

static int views(void)
{
    uint32_t v = MEM32(VIEWS_M1) + 1u;
    return v > 2u ? 2 : (int)v;
}

static int in_match(void)
{
    return MEM8(MP_FLAG) && MEM32(SESSION) == 3u && !MEM8(ENDING) && ptr_ok(MEM32(CHARS));
}

static int team_of(int i)
{
    uint32_t c = char_of(i), t = c ? MEM32(c + 0x238u) : 0;
    return ptr_ok(t) ? (int)MEM32(t) : -1;
}

/* This player goes out of the match at the countdown's end (Number of Lives, or the last life of a tie's showdown). */
static int would_go_out(int i)
{
    return (MEM8(LIVES_ON) || gm_showdown()) && (int8_t)MEM8(LIVES + 0x24u * (uint32_t)i) < 2;
}

/* The game's own spectator (character type 0x42): an online human out of lives (conker-notes 2026-12-13, "Lives";
 * its overlay 0x001CCF80 from mp_hud_draw). */
static int spectator(uint32_t c)
{
    return c && MEM32(c + 0x64u) == TYPE_SPECTATOR;
}

/* Alive and in the match (not `own`; never a spectator). */
static int alive(int i, int own)
{
    uint32_t c = char_of(i), ctl = ctl_of(c);
    return i != own && ctl && MEM32(c + 0x64u) && !spectator(c) && MEM32(ctl + 0x204u) == 0u
        && !(MEM32(OUT_IN) >> i & 1u);
}

/* Nobody else in the match is on this player's team (an online 1-on-1); in Free for All and Gun Game nobody is a
 * teammate (to-dos 427, 425): the killer only. */
static int alone(int own)
{
    int n = (int8_t)MEM8(NPLAYERS), i, t = team_of(own);
    if (gm_no_teams())
        return 1;
    for (i = 0; i < n && i < 16; i++)
        if (i != own && ctl_of(char_of(i)) && team_of(i) == t && !spectator(char_of(i)))
            return 0;
    return 1;
}

/* Someone the follow cam may show to player `own`: a living teammate; alone on
 * the team, the killer only (killer: the Follow's, -1 none). all: out of the
 * match in a mode without teams (to-do 475): anyone alive. */
static int followable(int i, int own, int killer, int all)
{
    if (!alive(i, own))
        return 0;
    if (all)
        return 1;
    return alone(own) ? i == killer : team_of(i) == team_of(own);
}

/* Who killed player `own` (its ctl +0x3A4: killer slot + 1, 0 none), -1 none. */
static int killer_of(int own)
{
    uint32_t ctl = ctl_of(char_of(own));
    int k = ctl ? (int)MEM32(ctl + 0x3A4u) - 1 : -1;
    return k >= 0 && k < 16 && k != own ? k : -1;
}

static int pick_nearest(int own, int killer, int all)
{
    uint32_t oc = char_of(own);
    int n = (int8_t)MEM8(NPLAYERS), i, best = -1;
    float bd = 0.0f;
    if (alone(own) && !all)
        return followable(killer, own, killer, 0) ? killer : -1;
    if (all && followable(killer, own, killer, 1))
        return killer;                  /* out of the match: whoever put the player out first */
    for (i = 0; i < n && i < 16; i++) {
        uint32_t c;
        float dx, dz, d;
        if (!followable(i, own, killer, all))
            continue;
        c = char_of(i);
        dx = MEMF(c + 0x78u) - MEMF(oc + 0x78u);
        dz = MEMF(c + 0x80u) - MEMF(oc + 0x80u);
        d = dx * dx + dz * dz;
        if (best < 0 || d < bd) {
            best = i;
            bd = d;
        }
    }
    return best;
}

/* The next (step 1) or previous (-1) followable teammate after `from`; none
 * while alone on the team (the killer only), unless all (anyone alive). */
static int pick_step(int own, int from, int step, int all)
{
    int n = (int8_t)MEM8(NPLAYERS), k, i;
    if (alone(own) && !all)
        return -1;
    if (n > 16)
        n = 16;
    for (k = 1; k <= n; k++) {
        i = ((from < 0 ? (step > 0 ? -1 : 0) : from) + step * k + n * 2) % n;
        if (followable(i, own, -1, all))
            return i;
    }
    return -1;
}

/* Out of the match in a mode without teams: anyone alive may be followed (to-do 475). */
static int all_of(const Follow *f)
{
    return f->mode == M_OUT && gm_no_teams();
}

/* This frame's inputs of local player v (pad record; keys and mouse for player 1). */
static uint32_t read_inputs(int v)
{
    uint32_t rec = MEM32(PADS + 4u * (uint32_t)v), held = 0, in = 0;
    rec = ptr_ok(rec) ? MEM32(rec + 8u) : 0;
    if (ptr_ok(rec))
        held = MEM32(rec + 4u);
    if (held & (PB_WHITE | PB_RIGHT))
        in |= FI_NEXT;
    if (held & (PB_BLACK | PB_LEFT))
        in |= FI_PREV;
    if (held & PB_A)
        in |= FI_RESPAWN;
    if (held & PB_Y)
        in |= FI_CLASS;
    if (v == 0) {
        if (xbox_KbmHeld(VK_RIGHT))
            in |= FI_NEXT;
        if (xbox_KbmHeld(VK_LEFT))
            in |= FI_PREV;
        /* E: the user's key for it (2026-12-21, added 2026-12-24); Space and a click as before */
        if (xbox_KbmHeld('E') || xbox_KbmHeld(VK_SPACE) || xbox_KbmHeld(VK_LBUTTON))
            in |= FI_RESPAWN;
        if (xbox_KbmHeld('C'))
            in |= FI_CLASS;
    }
    return in;
}

/* ---- the hint line ---------------------------------------------------------------------------- */

#define LINE_UNITS 160u             /* UTF-16 units a view */

static uint32_t block(void)
{
    uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_esp = g_esp;
    if (s_block)
        return s_block;
    g_esp -= 4;
    MEM32(g_esp) = LINE_UNITS * 2u * 6u;    /* three lines for each of two views */
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* return address */
    sub_0024EDF0();
    s_block = ptr_ok(g_eax) ? g_eax : 0;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_esp = r_esp;
    if (s_block)
        memset((void *)XBOX_PTR(s_block), 0, LINE_UNITS * 2u * 6u);
    fprintf(stderr, "[FOLLOW] our block %08X\n", s_block);
    return s_block;
}

/* Appends UTF-8 s at *n (UTF-16, '%' and '#' left out: the printf takes them). */
static void put_utf8(uint32_t dst, uint32_t *n, const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p && *n + 1u < LINE_UNITS) {
        unsigned c = *p++, more = 0;
        if (c >= 0xF0) { c &= 0x07; more = 3; }
        else if (c >= 0xE0) { c &= 0x0F; more = 2; }
        else if (c >= 0xC0) { c &= 0x1F; more = 1; }
        for (; more && (*p & 0xC0) == 0x80; more--)
            c = (c << 6) | (*p++ & 0x3Fu);
        if (c == '%' || c == '#')
            continue;
        MEM16(dst + 2u * (*n)++) = (uint16_t)(c > 0xFFFF ? '?' : c);
    }
    MEM16(dst + 2u * *n) = 0;
}

static void put_unit(uint32_t dst, uint32_t *n, uint16_t u)
{
    if (*n + 1u < LINE_UNITS) {
        MEM16(dst + 2u * (*n)++) = u;
        MEM16(dst + 2u * *n) = 0;
    }
}

static const char *tr(const char *en)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    uint32_t lang = MEM32(GAME_LANG);
    return ui_text_in(lang < 7 ? codes[lang] : "", en);
}

/* One key and what it does, then a gap. */
static void put_pair(uint32_t dst, uint32_t *n, uint16_t icon, const char *key, const char *what)
{
    if (*n)
        put_utf8(dst, n, "    ");
    if (icon) {
        put_unit(dst, n, icon);
        put_utf8(dst, n, " ");          /* the picture covers one space (seen 2026-12-04) */
    } else
        put_utf8(dst, n, key);
    put_utf8(dst, n, " ");
    put_utf8(dst, n, tr(what));
}

/* One centred line through the game's font printf, as the respawn countdown
 * draws (0x002CBB10..0x002CBB4A). The text pass centres it on x + 320/3 (the
 * countdown's own line, at 320, sits right of the middle; measured at 320 and
 * 240): 213 is the middle. */
static void print_line(uint32_t text, int32_t y)
{
    uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_esp = g_esp;
    g_xmm0.f[0] = MEMF(TEXT_SCALE) * 0.8f;
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_001F2B30();
    MEM8(0x0077616Eu) = 0xB4;           /* alpha, then white, as the countdown */
    MEM8(0x0077616Fu) = 0xFF;
    MEM8(0x00776170u) = 0xFF;
    MEM8(0x00776171u) = 0xFF;
    g_esp -= 4; MEM32(g_esp) = text;
    g_esp -= 4; MEM32(g_esp) = (uint32_t)y;
    g_esp -= 4; MEM32(g_esp) = 213u;
    g_ecx = (g_ecx & ~0xFFu) | 0x81u;   /* centred, as the countdown */
    g_esp -= 4;
    MEM32(g_esp) = 0;
    sub_001F25F0();
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_esp = r_esp;
}

static volatile ULONGLONG s_hint_at;    /* player 1's hint was drawn then */

int follow_cam_hint_up(void)
{
    const ULONGLONG at = s_hint_at;
    return at && GetTickCount64() - at < 500u;
}

/* Up to three lines at the view's foot, between the radar and the weapons and
 * below the followed player: "No teammates alive", respawn and class, next player. */
static void draw_hint(int v, const Follow *f)
{
    const uint32_t base = block();
    const int pad = v != 0 || prompt_set_pad_prompts();
    /* The keyboard's key pictures (to-do 292, its second layer): the game's B, X, A and Y pictures stand for
     * Left, Right, E and C while this hint is up (prompt_keys.c), so the line holds those. */
    const int keys = !pad && prompt_keys_pictures();
    uint32_t line[3], n;
    int32_t foot = views() == 1 ? 449 : v == 0 ? 209 : 449, k;

    if (!base || gm_showing_winner())   /* to-dos 427 / 425: nothing over the winner shown at the end */
        return;
    if (v == 0)
        s_hint_at = GetTickCount64();
    for (k = 0; k < 3; k++)
        line[k] = base + LINE_UNITS * 2u * (uint32_t)(v * 3 + k);
    /* Alone on the team: the killer only, so no "Next player"; and no "No
     * teammates alive" (there are none in the match). Out of the match without
     * teams: anyone alive, so "Next player" (to-do 475). */
    if (!alone(f->own) || all_of(f)) {
        n = 0;
        if (keys) {
            put_unit(line[2], &n, 0xFFA9u);
            put_utf8(line[2], &n, "  ");
            put_pair(line[2], &n, 0xFFBCu, NULL, N_("Next player"));
        } else
            put_pair(line[2], &n, 0, pad ? "LB / RB" : tr(N_("Left / Right")), N_("Next player"));
        print_line(line[2], foot);
        foot -= keys ? 32 : 22;         /* two lines of pictures need more room than a line of letters under one */
    }
    if (f->mode == M_HELD) {
        n = 0;
        put_pair(line[1], &n, pad || keys ? 0xFFA8u : 0, tr(N_("Space / Click")), N_("Respawn"));
        if (!gm_class_locked())
            put_pair(line[1], &n, pad || keys ? 0xFFBDu : 0, "C", N_("Change class"));
        print_line(line[1], foot);
        foot -= 22;
    }
    if (f->target < 0 && !alone(f->own)) {
        n = 0;
        put_utf8(line[0], &n, tr(N_("No teammates alive")));
        print_line(line[0], foot);
    }
}

/* ---- the hold and the frame ------------------------------------------------------------------- */

uint32_t follow_hold_begin(void)
{
    uint32_t held = 0;
    int v, nv;

    if (!in_match())
        return 0;
    nv = views();
    for (v = 0; v < nv; v++) {
        int i = (int8_t)MEM8(LOCAL_IDX + (uint32_t)v);
        uint32_t ctl = ctl_of(char_of(i));
        if (!ctl || MEM32(ctl + 0xBCu) != 0u || MEM32(ctl + 0x204u) != 2u || gm_class_respawn(i)
            || (int16_t)MEM16(ctl + 0x212u) >= 1 || s_f[v].released || would_go_out(i))
            continue;
        MEM32(ctl + 0x204u) = 1;        /* the machine skips state 1 */
        held |= 1u << v;
    }
    return held;
}

static void reset(Follow *f)
{
    f->mode = M_NONE;
    f->target = -1;
    f->armed = f->cls = f->release_after = 0;
    f->lost_ms = f->cam_ms = 0;
}

static void class_frame(int v, Follow *f, ULONGLONG now);

void follow_hold_end(uint32_t held)
{
    const ULONGLONG now = GetTickCount64();
    int v, nv = views(), match = in_match();

    for (v = 0; v < 2; v++) {
        Follow *f = &s_f[v];
        int i = (int8_t)MEM8(LOCAL_IDX + (uint32_t)v), mode = M_NONE;
        uint32_t ctl = v < nv ? ctl_of(char_of(i)) : 0, st, in, pressed;

        if (held >> v & 1u) {
            if (ctl && MEM32(ctl + 0x204u) == 1u)
                MEM32(ctl + 0x204u) = 2;
            mode = M_HELD;
        }
        st = ctl ? MEM32(ctl + 0x204u) : 0;
        if (!match || !ctl || MEM32(ctl + 0xBCu) != 0u) {
            if (f->mode)
                fprintf(stderr, "[FOLLOW] view %d: off (%s)\n", v, match ? "no player" : "not in a match");
            reset(f);
            f->released = 0;
            continue;
        }
        if (st != 2u)
            f->released = 0;
        if (!mode && (st == 10u || st == 0xFu
                      || ((st == 0xBu || st == 0xCu) && would_go_out(i))))
            mode = M_OUT;
        /* To-do 475 (the user 2026-12-17: "if you set a lives limit on multiplayer game, there is a built in specator
         * camera that the game had built in. Can we replace this with the spectator camera that we built?"): online, a
         * human out of lives becomes the game's spectator character (type 0x42, state 0) instead of state 10; the
         * follow cam goes on for it, the game's own overlay ("Spectator", Next / Previous Player) left out
         * (follow_spectator_hud_off) while ours follows someone. */
        if (!mode && spectator(char_of(i)))
            mode = M_OUT;
        if (mode != f->mode) {
            fprintf(stderr, "[FOLLOW] view %d (player %d): %s (state %u%s)\n", v, i,
                    mode == M_HELD ? "follow cam, respawn on A"
                    : mode == M_OUT ? "follow cam, out of the match" : "off", st,
                    spectator(char_of(i)) ? ", the game's spectator" : "");
            if (!mode) {
                reset(f);
                continue;
            }
            if (!f->mode) {
                f->target = -1;
                f->prev = read_inputs(v);   /* a button held from before counts from its let-go */
                f->faded = 0;
                f->killer = killer_of(i);
                f->turn = f->tilt = 0.0f;
                if (alone(i))
                    fprintf(stderr, "[FOLLOW] view %d: alone on the team: the killer (player %d)\n", v,
                            f->killer);
            }
            f->mode = mode;
            f->armed = 0;
        }
        if (!mode)
            continue;
        f->own = i;
        if (mode == M_OUT && st == 10u && !f->faded) {
            /* The view faded out on the way out; fade it back in as a respawn does (0x002CC720). */
            uint32_t fd = FADE + 0x20u * (uint32_t)v;
            MEM32(fd) = 0; MEM32(fd + 4u) = 0;
            MEM8(fd + 8u) = MEM8(fd + 9u) = MEM8(fd + 0xAu) = 0;
            MEM32(fd + 0xCu) = 0x1E; MEM32(fd + 0x10u) = 0;
            f->faded = 1;
        }
        /* Whom to follow. */
        if (f->target >= 0 && !followable(f->target, i, f->killer, all_of(f))) {
            if (!f->lost_ms)
                f->lost_ms = now;
            else if (now - f->lost_ms >= LOST_MS) {
                if (f->target == f->killer && alone(i))
                    f->killer = -1;     /* the killer dead too: the spot until the respawn */
                f->target = pick_nearest(i, f->killer, all_of(f));
                f->cut = 1;
                f->lost_ms = 0;
                fprintf(stderr, "[FOLLOW] view %d: now player %d\n", v, f->target);
            }
        } else
            f->lost_ms = 0;
        if (f->target < 0) {
            int t = pick_nearest(i, f->killer, all_of(f));
            if (t >= 0) {
                f->target = t;
                f->cut = 1;
                fprintf(stderr, "[FOLLOW] view %d: following player %d\n", v, t);
            }
        }
        if (f->release_after && !MEM8(PAUSE_UP)) {
            f->release_after = 0;
            f->released = 1;            /* next frame the machine goes on: the respawn-point pane */
            fprintf(stderr, "[FOLLOW] view %d: a new class: the respawn-point pane\n", v);
        }
        /* Inputs (not while the pause, a menu of ours or the class list has them). */
        in = read_inputs(v);
        pressed = in & ~f->prev;
        f->prev = in;
        if (!MEM8(PAUSE_UP) && !overlay_menu_open() && !f->cls) {
            if (pressed & (FI_NEXT | FI_PREV)) {
                int t = pick_step(i, f->target, (pressed & FI_NEXT) ? 1 : -1, all_of(f));
                if (t >= 0 && t != f->target) {
                    f->target = t;
                    f->cut = 1;
                    f->lost_ms = 0;
                    fprintf(stderr, "[FOLLOW] view %d: player %d (%s)\n", v, t,
                            (pressed & FI_NEXT) ? "next" : "previous");
                }
            }
            if (mode == M_HELD) {
                if (pressed & FI_RESPAWN)
                    f->armed = 1;
                if (f->armed && !(in & FI_RESPAWN)) {
                    f->armed = 0;
                    f->released = 1;    /* next frame the machine goes on: the respawn-point pane */
                    fprintf(stderr, "[FOLLOW] view %d: respawn (the respawn-point pane)\n", v);
                }
                if ((pressed & FI_CLASS) && !f->released && !gm_class_locked()) {
                    f->cls = C_ASKED;
                    f->cls_ms = now;
                    f->cls_was = MEM8(CLASS_OF + (uint32_t)i);
                    xbox_PadLiveLine(v == 0 ? "start:120" : "p2-start:120");
                    fprintf(stderr, "[FOLLOW] view %d: the class list asked (Start pressed)\n", v);
                }
            }
        }
        if (!MEM8(PAUSE_UP) && !overlay_menu_open())
            draw_hint(v, f);
    }
}

/* Y / C: the pause the pressed Start opened goes to its class list; a class picked
 * sends the player to the respawn-point pane (the game's own Change Class); leaving
 * the list closes the pause again (Start), back to the follow cam. Runs every frame
 * (the world stands still while a local game is paused). */
static void class_frame(int v, Follow *f, ULONGLONG now)
{
    if (f->cls == C_OPENING) {
        /* The pause's first frames may set its cursor again: the list for 0.3 s. */
        if (!MEM8(PAUSE_UP))
            f->cls = C_NONE;
        else if (now - f->cls_ms >= 300u) {
            f->cls = C_OPEN;
            fprintf(stderr, "[FOLLOW] view %d: the class list is open (pause flags %X)\n", v,
                    MEM32(PAUSE_FLAGS));
        } else if (!(MEM32(PAUSE_FLAGS) & 0x80u))
            MEM32(PAUSE_FLAGS) = CHANGE_CLASS | 0x80u;
    } else if (f->cls == C_ASKED) {
        if (MEM8(PAUSE_UP) && MEM8(PAUSE_OWNER) == (uint8_t)v) {
            MEM32(PAUSE_FLAGS) = CHANGE_CLASS | 0x80u;
            f->cls = C_OPENING;
            f->cls_ms = now;
        } else if (now - f->cls_ms > 1500u) {
            f->cls = C_NONE;
            fprintf(stderr, "[FOLLOW] view %d: the pause did not open\n", v);
        }
    } else if (f->cls == C_OPEN) {
        uint32_t ctl = ctl_of(char_of(f->own));
        if (!MEM8(PAUSE_UP) || f->mode != M_HELD || !ctl || MEM32(ctl + 0x204u) != 2u)
            f->cls = C_NONE;            /* closed, or a class was picked (the pane) */
        else if (!(MEM32(PAUSE_FLAGS) & 0x80u)) {
            /* A dead player's pick only sets the class and goes back to the pause's list: with a
             * new class the player goes on to the respawn-point pane (the user's choice), as the
             * original's Change Class does for a living one; else back to the follow cam. */
            int picked = MEM8(CLASS_OF + (uint32_t)f->own) != (uint8_t)f->cls_was;
            xbox_PadLiveLine(v == 0 ? "start:120" : "p2-start:120");
            f->cls = C_NONE;
            f->release_after = picked;
            fprintf(stderr, "[FOLLOW] view %d: the class list left (%s): the pause closes\n", v,
                    picked ? "a new class" : "no change");
        }
    }
}

/* ---- the view --------------------------------------------------------------------------------- */

static float wrap180(float a)
{
    while (a > 180.0f)
        a -= 360.0f;
    while (a < -180.0f)
        a += 360.0f;
    return a;
}

/* Nothing else has player v's input (the pause, our menus, the class list). */
static int input_free(const Follow *f)
{
    return !MEM8(PAUSE_UP) && !overlay_menu_open() && !f->cls;
}

static void add_look(Follow *f, float right, float up)
{
    f->turn = wrap180(f->turn + right);
    f->tilt += up;
    if (f->tilt < TILT_MIN)
        f->tilt = TILT_MIN;
    if (f->tilt > TILT_MAX)
        f->tilt = TILT_MAX;
}

/* The right stick of local player v (its input record: +0x28 right, +0x2C up,
 * -1..1) over dt seconds, with the profile's own "Invert Y Look". */
static void stick_look(int v, Follow *f, float dt)
{
    uint32_t rec = MEM32(PADS + 4u * (uint32_t)v), prof = MEM32(PROFILES + 4u * (uint32_t)v);
    float x, y;
    rec = ptr_ok(rec) ? MEM32(rec + 8u) : 0;
    if (!ptr_ok(rec) || dt <= 0.0f)
        return;
    x = MEMF(rec + 0x28u);
    y = MEMF(rec + 0x2Cu);
    x = x > STICK_DEAD || x < -STICK_DEAD ? x : 0.0f;
    y = y > STICK_DEAD || y < -STICK_DEAD ? y : 0.0f;
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;
    if (y > 1.0f) y = 1.0f;
    if (y < -1.0f) y = -1.0f;
    if (ptr_ok(prof) && !MEM8(prof + PROF_NORMAL_Y))
        y = -y;                         /* "Invert Y Look": stick up looks down */
    if (x != 0.0f || y != 0.0f)
        add_look(f, x * STICK_YAW * dt, y * STICK_TILT * dt);
}

int follow_mouse_wanted(void)
{
    const Follow *f = &s_f[0];
    return f->mode && f->target >= 0 && in_match() && input_free(f);
}

void follow_mouse_look(float right, float up)
{
    if (follow_mouse_wanted())
        add_look(&s_f[0], right, up);
}

int follow_camera(uint32_t cam)
{
    const uint32_t base = MEM32(CAMS);
    uint32_t ctl, c, off;
    Follow *f;
    float p[3], anchor[3], eye[3], hit[3], h, dt, fit = 1.0f, len2 = 0.0f, dot = 0.0f;
    float cy, el;
    ULONGLONG now;
    int v, k;

    if (!ptr_ok(base) || cam < base || (s_f[0].mode == M_NONE && s_f[1].mode == M_NONE))
        return 0;
    off = cam - base;
    if (off % CAM_SIZE || off / CAM_SIZE > 1u)
        return 0;
    v = (int)(off / CAM_SIZE);
    f = &s_f[v];
    if (!f->mode || f->target < 0)
        return 0;
    c = char_of(f->target);
    ctl = MEM32(cam + 4u);
    if (!c || !ptr_ok(ctl))
        return 0;
    for (k = 0; k < 3; k++)
        p[k] = MEMF(c + 0x78u + 4u * (uint32_t)k);
    h = MEMF(c + 0x114u);
    now = GetTickCount64();
    dt = f->cam_ms ? (float)(now - f->cam_ms) * 0.001f : 0.0f;
    if (dt > 0.1f)
        dt = 0.1f;
    f->cam_ms = now;
    if (f->cut) {
        f->yaw = h;
        f->fit = 1.0f;
        f->turn = f->tilt = 0.0f;       /* a new player: from behind them */
        f->cut = 0;
    } else
        f->yaw = wrap180(f->yaw + wrap180(h - f->yaw) * (1.0f - expf(-dt * TURN_RATE)));
    if (input_free(f))
        stick_look(v, f, dt);
    /* The camera on a sphere round the anchor: cy its heading (the followed
     * player's, eased, plus the turn), el how far above the anchor it sits,
     * the view tilted as far as asked. Tilting down puts it above, looking down
     * at them; tilting up brings it down behind them, but never lower than
     * EYE_FLOOR over their feet (the view tilts on from there): the game's own
     * view already has them low in the picture, so a view that only tilted up
     * (or an eye lowered less, 2026-12-05 shots) lost them off the bottom. */
    cy = f->yaw + YAW_SIGN * f->turn;
    el = -f->tilt * DEG;
    anchor[0] = p[0];
    anchor[1] = p[1] + CAM_HEIGHT;
    anchor[2] = p[2];
    eye[0] = anchor[0] - CAM_DIST * cosf(el) * sinf(cy * DEG);
    eye[1] = anchor[1] + CAM_DIST * sinf(el);
    eye[2] = anchor[2] - CAM_DIST * cosf(el) * cosf(cy * DEG);
    if (eye[1] < p[1] + EYE_FLOOR)
        eye[1] = p[1] + EYE_FLOOR;
    memcpy(hit, eye, sizeof hit);
    if (conker_wall_ray(cam, anchor, hit)) {
        for (k = 0; k < 3; k++) {
            len2 += (eye[k] - anchor[k]) * (eye[k] - anchor[k]);
            dot += (hit[k] - anchor[k]) * (eye[k] - anchor[k]);
        }
        fit = len2 > 0.0f ? dot / len2 * 0.92f : 1.0f;
        if (fit < 0.05f)
            fit = 0.05f;
    }
    f->fit = fit < f->fit ? fit : f->fit + (fit - f->fit) * (1.0f - expf(-dt * FIT_RATE));
    for (k = 0; k < 3; k++)
        eye[k] = anchor[k] + (eye[k] - anchor[k]) * f->fit;
    MEM8(ctl + 0x7FAu) = 1;
    MEMF(ctl + 0x7FCu) = eye[0];
    MEMF(ctl + 0x800u) = eye[1];
    MEMF(ctl + 0x804u) = eye[2];
    MEMF(ctl + 0x808u) = 0.0f;          /* roll */
    MEMF(ctl + 0x80Cu) = PITCH_SIGN * f->tilt;  /* level by default, as the game's own */
    MEMF(ctl + 0x810u) = wrap180(cy);   /* this view's yaw is its heading (measured 2026-12-04) */
    return 1;
}

/* ---- the draw and the frame's end ------------------------------------------------------------- */

void follow_draw_begin(void)
{
    int v;
    for (v = 0; v < 2; v++)
        if (s_f[v].mode == M_OUT && s_f[v].target >= 0 && (MEM32(OUT_DRAW) >> v & 1u)) {
            MEM32(OUT_DRAW) &= ~(1u << v);
            s_draw_cleared |= 1u << v;
        }
}

void follow_frame_end(void)
{
    const ULONGLONG now = GetTickCount64();
    int v;
    if (s_draw_cleared) {
        MEM32(OUT_DRAW) |= s_draw_cleared;
        s_draw_cleared = 0;
    }
    for (v = 0; v < 2; v++)
        if (s_f[v].cls)
            class_frame(v, &s_f[v], now);
}

/* The game's spectator overlay 0x001CCF80 (ecx = the view's character): left out while our follow cam has that
 * spectator following someone (to-do 475); with nobody to follow the game's own view and overlay stay. */
int follow_spectator_hud_off(uint32_t ch)
{
    int v;
    if (!ch || !spectator(ch) || !in_match())
        return 0;
    for (v = 0; v < 2; v++)
        if (s_f[v].mode == M_OUT && s_f[v].target >= 0 && ch == char_of(s_f[v].own))
            return 1;
    return 0;
}

int follow_pause_wanted(uint32_t ch)
{
    int v;
    for (v = 0; v < 2; v++)
        if (s_f[v].cls == C_ASKED && s_f[v].mode == M_HELD && ch && ch == char_of(s_f[v].own))
            return 1;
    return 0;
}

/* ---- the console ------------------------------------------------------------------------------ */

int follow_kill_local(void)
{
    uint32_t ctl;
    if (!in_match())
        return 0;
    ctl = ctl_of(char_of((int8_t)MEM8(LOCAL_IDX)));
    if (!ctl || MEM32(ctl + 0x204u) != 0u)
        return -1;
    MEM32(ctl + 0x204u) = 0x10;         /* the state machine calls char_die next frame */
    return 1;
}

int follow_target(int view)
{
    if (!in_match() || view < 0 || view >= views() || s_f[view].mode != M_HELD)
        return -1;
    return s_f[view].target;
}

int follow_status(char *out, int size)
{
    int v, n = 0;
    if (!in_match())
        return snprintf(out, (size_t)size, "not in a match where the state machine runs "
                                           "(session state %u)", MEM32(SESSION));
    for (v = 0; v < views() && n < size; v++) {
        const Follow *f = &s_f[v];
        int i = (int8_t)MEM8(LOCAL_IDX + (uint32_t)v);
        uint32_t ctl = ctl_of(char_of(i));
        n += snprintf(out + n, (size_t)(size - n),
                      "%sview %d: player %d, state %u, team %d%s, %s, following %d, killer %d,"
                      " turn %.0f, tilt %.0f", v ? "; " : "",
                      v, i, ctl ? MEM32(ctl + 0x204u) : 0u, team_of(i), alone(i) ? " (alone)" : "",
                      f->mode == M_HELD ? "held" : f->mode == M_OUT ? "out" : "off", f->target,
                      f->mode ? f->killer : killer_of(i), f->turn, f->tilt);
    }
    return n;
}
