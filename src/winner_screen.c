/* The results screen of Free for All and Gun Game: "[NAME] Wins" and the winner's model (winner_screen.h).
 *
 * The user (2026-12-15): "What I meant by showing the winner is at the end results screen. Where it says Tediz/SHC wins,
 * I would instead like it to show "[NAME] Wins" at the top of the cylinder, and underneath, show the player model of the
 * team/class they were using when they won (re-use the models from class select). Do this for both gun game and free for
 * all." The winner's camera at the match's end (game_modes.c) stays as well.
 *
 * What the screen is (research: _work\ffa_research\results_model_20261215.md, conker-notes 2026-12-15): front-end state
 * 0xE with level 0x47 loaded, paused, behind the win movie; the glass cylinder's list holds two rows ("Tediz" / "Win")
 * made anew every frame by 0x0020C200 from 0x001FA210, the board is mp_board_draw's. Level 0x47 spawns one real player,
 * slot 0, from that slot's stats.
 *
 * - The title: one row in place of the two, the words put over it (winner_screen_title), its place and size changed for
 *   its one draw (winner_screen_list_begin / _end).
 * - The model: class select's own loader can't run here (level 0x47 has no actor record for it), so the player the
 *   level spawns in slot 0 is made the winner's class: a copy of the class record with class select's model in all its
 *   distance steps goes into slot 0's stats as soon as the match is over (winner_screen_match_over); once the level is
 *   up that player stands as in class select (winner_screen_frame) and is drawn into the glass by class select's own
 *   hologram draw 0x0020F030 (winner_screen_board_drawn). Everything goes with the level. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "winner_screen.h"
#include "custom_maps.h"

#define FE_STATE     0x00776574u        /* the front end's state: 0xE = the results */
#define LEVEL_WANTED 0x007FA1F4u
#define LEVEL_NOW    0x007FA1F8u
#define LEVEL_LOADS  0x007819D6u        /* u8: a level change under way */
#define RESULTS_LV   0x47u              /* BootCutscene, where the results run */
#define SELECT_LV    0x46u              /* Mp_Frontend, where class select runs */
#define CLASSES      0x00777ED0u        /* the class records, 0x40 each */
#define NCLASSES     0x00777EC4u
#define CHARS        0x0084A5F8u
#define CLASS_OF     0x007761F4u        /* s8 per slot: its class */
#define TEAM_0       0x007761A0u
#define STAT_LOOK0   0x00800488u
#define STAT_MODEL0  0x00800448u
#define STAT_CLASS0  0x00800408u
#define LIST_ITEMS   0x00849924u        /* -> the list's items, 0x398 each, +0 the words (64 wide) */
#define TITLE_Y      0x0075E264u        /* the results title: the first row's y, the x and y scales */
#define TITLE_SX     0x0075E274u
#define TITLE_SY     0x0075E278u
#define HOLO_CHAR    0x00849938u        /* class select's character, its "weapons made" byte, the switching-on 0..1 */
#define HOLO_READY   0x0084993Cu
#define HOLO_ON      0x006BD4D0u
#define FLOAT_NOW    0x007768E0u        /* f32: class select's drift up and down (x 35 units) */
#define PANE_MODEL   0x00849AA4u        /* -> the MPPause model */
#define PANE_CAMERA  0x007767F0u
#define PANE_CAM_AT  0x007768C0u
#define BODY_NAME    0x005D5828u        /* "body" */
#define FRAME_TIME   0x007FA218u        /* f32: real, also while paused */
#define FRAME_DT     0x007FA21Cu        /* f32: 0 while paused */
#define PAUSED       0x007FA275u
#define MISSING_TEX  0x0081B7DCu        /* -> the game's "no picture" texture: 4 x 4 A8R8G8B8, all FF00FF */
#define MIRRORS      0x00824D88u        /* list head (next at +4): the pictures shiny parts mirror, +0xB4 the number,
                                         * +0xCC the texture; looked up by 0x003F7860 */
#define MIRROR_COUNT 0x00824D98u        /* how many there are, and the most allowed */
#define MIRROR_MOST  0x00824D9Cu
#define LIGHT_SETUP  0x008493BCu        /* -> the level's light settings: +0x28 / +0x29 u8 a top / bottom light on, +0x2C top,
                                         * +0x30 (the sides, not used so), +0x34 bottom (RGBA), +0x38 f32 how strong */
#define FILL_ON      0x008493C2u        /* u8: characters get it (read by 0x0012D380 alone) */
#define FILL_VIEW    0x00774910u        /* the camera it was last worked out for (16 floats) */

extern void sub_0032CF50(void);         /* a slot's stat set (si the slot, eax the value; cdecl the stat) */
extern void sub_002B21B0(void);         /* a character's model still to come? (cdecl char; eax 0 = there) */
extern void sub_001FE6F0(void);         /* class select's "the model is made" (cdecl slot + 1, class) */
extern void sub_0032F870(void);         /* a character's weapon models (cdecl inventory, 0) */
extern void sub_0030FFA0(void);         /* a character's next clip (cdecl char); class select's pose on its level */
extern void sub_000372C0(void);         /* a clip over? (eax the character's clips, edx the layer; al) */
extern void sub_0009A490(void);         /* a model's record a step on (esi it; al 1 = there) */
extern void sub_002A37B0(void);         /* frame_background_update: the disc reads go on */
extern void sub_0007E970(void);         /* a character's frame: matrix, clips, pose (eax char, ebx index) */
extern void sub_00076F10(void);         /* attach_update_all: what hangs on a character placed, marked ready to draw */
extern void sub_0020C150(void);         /* a bone's matrix (eax the pane's model; cdecl name, out) */
extern void sub_0020F030(void);         /* class select's hologram (cdecl matrix, 0) */
extern void sub_0021F9C0(void);         /* the pause pane's camera (cdecl camera) */
extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */
extern void sub_0012B860(void);         /* the level's top / bottom light made from its settings */
extern void sub_00220120(void);         /* a text's x scale to fit (cdecl text, scale, x, the widest; xmm0) */

static int s_have;                      /* a winner of ours for the next results */
static int s_class;                     /* its class record's index, -1 unknown */
static uint16_t s_title[64];
static int s_stats_put;                 /* slot 0's stats given for this results screen */
static uint32_t s_char;                 /* slot 0's character once it stands as in class select */
static int s_wait;                      /* frames waited for it */
static uint32_t s_mem;                  /* guest memory of ours: the class record's copy, a matrix */
static int s_title_drawn;               /* the list just made is our title */
static float s_old[3];
static int s_black;                     /* the "no picture" texture is our black */
/* The model's size, the hologram's height and place across, the title's y, x and y scale, its widest in the list's texture (256). */
static float s_look[7] = { WINNER_SIZE, WINNER_UP, WINNER_ACROSS, WINNER_TITLE_Y, WINNER_TITLE_SX, WINNER_TITLE_SY,
                           WINNER_TITLE_W };

static int ptr_ok(uint32_t p)
{
    return p >= 0x10000u && p < 0x84000000u;
}

/* One call of the game's code: the arguments pushed (cdecl), every register as it was after it; eax back. */
static uint32_t gcall(void (*fn)(void), uint32_t eax, uint32_t ebx, uint32_t esi, int n, uint32_t a0, uint32_t a1)
{
    const uint32_t r[8] = { g_eax, g_ebx, g_ecx, g_edx, g_esi, g_edi, g_ebp, g_esp };
    uint32_t out;
    g_esp &= ~0xFu;
    g_esp -= 0x40u;
    if (n > 1) { g_esp -= 4; MEM32(g_esp) = a1; }
    if (n > 0) { g_esp -= 4; MEM32(g_esp) = a0; }
    g_esp -= 4;
    MEM32(g_esp) = 0;                   /* the return address its ret pops */
    g_eax = eax;
    g_ebx = ebx;
    g_esi = esi;
    fn();
    out = g_eax;
    g_eax = r[0]; g_ebx = r[1]; g_ecx = r[2]; g_edx = r[3];
    g_esi = r[4]; g_edi = r[5]; g_ebp = r[6]; g_esp = r[7];
    return out;
}

static int on(void)
{
    return s_have && MEM32(FE_STATE) == 0xEu;
}

/* Tests: RECOMP_WINNER_TUNE=<file> with s_look's seven numbers, read again twice a second while the screen is up. */
static void tune(void)
{
    static const char *path;
    static int asked;
    static DWORD at;
    FILE *f;
    float v[7];
    if (!asked) {
        asked = 1;
        path = getenv("RECOMP_WINNER_TUNE");
    }
    if (!path || !*path || GetTickCount() - at < 500u)
        return;
    at = GetTickCount();
    f = fopen(path, "r");
    if (!f)
        return;
    if (fscanf(f, "%f %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) == 7)
        memcpy(s_look, v, sizeof v);
    fclose(f);
}

/* Class select's poses, the guns' clips that go with them and its gun models are asked for only while the level's number
 * reads as its own (0x00310EF0, 0x0007D0C0, 0x00076970): so it does around those calls of ours. The files are in its
 * package alone: the asset cache has them (caff_cache.c "winner"); without them the pose stays the one it spawned with
 * and the gun is left out. */
static int s_as_select;

static void as_select(int on)
{
    MEM32(LEVEL_NOW) = on ? SELECT_LV : RESULTS_LV;
    s_as_select = on;
}

/* The game's model loader 0x00086490 for a gun of ours, `res` its record: in multiplayer it never waits (a class's
 * models are in its loaded package), and a model drawn before its file has come crashes the draw 0x000780E0 (seen). */
uint32_t winner_screen_model_wait(uint32_t res)
{
    const DWORD t0 = GetTickCount();
    if ((!s_as_select && !cmap_models_wait()) || !ptr_ok(res))
        return res;
    while (!(gcall(sub_0009A490, 0, 0, res, 0, 0, 0) & 0xFFu)) {
        if (GetTickCount() - t0 > 3000u) {
            fprintf(stderr, "[MODEL] a file of ours didn't come in 3 s: left out\n");
            return 0;                   /* the attachment isn't made */
        }
        gcall(sub_002A37B0, 0, 0, 0, 0, 0, 0);
        Sleep(1);
    }
    return res;
}

/* 1 = the character's clip has just come to its end (or round to its start): class select picks the next one then. */
static int clip_over(uint32_t c)
{
    const uint32_t edx = g_edx;
    uint32_t r;
    g_edx = 0;                          /* the body's layer */
    r = gcall(sub_000372C0, MEM32(c + 0x3C4u), 0, 0, 0, 0, 0);
    g_edx = edx;
    return (r & 0xFFu) != 0;
}

/* Class select's model drifts up and down: after 0..1 s each a new height at random, +-3.75, eased to as here
 * (0x002080B0, 0x002B0760; the value at FLOAT_NOW, which the hologram's scan lines follow too). That runs in class
 * select's scene alone, so this is ours. */
static float s_drift;

static void drift_step(float dt)
{
    static float vel, want, left;
    left -= dt;
    if (left < 0.0f) {
        left = (float)rand() / (float)RAND_MAX;
        want = ((float)rand() / (float)RAND_MAX * 15.0f - 7.5f) * 0.5f;
    }
    vel += (want - s_drift - vel) * dt;
    s_drift += vel * dt;
}

/* The model's size and place (class select's size x ours; the body's origin is at its feet). It stands in the middle of
 * the hologram's own camera as in class select, so its view of him is the same (off to a side it looked turned, lower
 * its feet were cut off): the hologram itself is put where it goes in the glass (winner_screen_board_drawn). */
static void model_place(uint32_t c)
{
    const float size = MEMF(CLASSES + 0x40u * (uint32_t)s_class + 0x1Cu) * 25.0f * s_look[0];
    MEMF(c + 0x260u) = size;
    MEMF(c + 0x264u) = size;
    MEMF(c + 0x78u) = 0.0f;
    MEMF(c + 0x7Cu) = s_drift * 35.0f;
    MEMF(c + 0x80u) = 0.0f;
}

/* Shiny parts (helmets, tanks) mirror a 32 x 32 picture of their surroundings that the world's draw makes for each
 * character every frame; the results level draws no world, so they get the game's "no picture" texture, pure pink.
 * While this screen is up that texture is black = no shine added, which looks as on class select (a dark grey, 1C2024,
 * still made the old-war Tediz helmets white); pink again from the next match's setup.
 * A picture can also be left over from the match: a bright one bleached the future SHC Sneeker's clothes and the
 * helmets in some matches (seen). So mirrors_away hides them all around our draw: everyone gets the black. */
static void missing_black(int on)
{
    const uint32_t d = MEM32(MISSING_TEX);
    const uint32_t want = on ? 0xFFFF00FFu : WINNER_SHEEN, put = on ? WINNER_SHEEN : 0xFFFF00FFu;
    int i;
    if (s_black == on || d < 0x80000000u || d >= 0x84000000u)
        return;
    for (i = 0; i < 16; i++)
        if (MEM32(d + 4u * (uint32_t)i) != want)
            return;                     /* not the texture we know: left alone */
    for (i = 0; i < 16; i++)
        MEM32(d + 4u * (uint32_t)i) = put;
    s_black = on;
}

static void mirrors_away(int away)
{
    static uint32_t first, count;
    if (away) {
        first = MEM32(MIRRORS + 4u);
        count = MEM32(MIRROR_COUNT);
        MEM32(MIRRORS + 4u) = 0;
        MEM32(MIRROR_COUNT) = MEM32(MIRROR_MOST);       /* or the draw makes new ones */
    } else {
        MEM32(MIRRORS + 4u) = first;
        MEM32(MIRROR_COUNT) = count;
    }
}

/* Class select's level lights the shaded sides a faint blue from above and below; the results level has no such light,
 * and as the hologram is added to the picture, what is unlit was not there at all (half of the future SHC Grunt's face,
 * the dark casing of the future Demolishers' gun; seen 2026-12-16). So the same light, made once with Mp_Frontend's
 * values (its lights.bin) and on for our draw alone. */
static void fill_make(void)
{
    const uint32_t r = s_mem + 0xB0u, was = MEM32(LIGHT_SETUP);
    memset((void *)XBOX_PTR(r), 0, 0x50u);
    MEM8(r + 0x28u) = 1;
    MEM8(r + 0x29u) = 1;
    MEM32(r + 0x2Cu) = 0x4755D3FFu;
    MEM32(r + 0x30u) = 0x2C5449FFu;
    MEM32(r + 0x34u) = 0x343954FFu;
    MEMF(r + 0x38u) = 0.585f;
    MEM32(LIGHT_SETUP) = r;
    gcall(sub_0012B860, 0, 0, 0, 0, 0, 0);
    MEM32(LIGHT_SETUP) = was;
    MEM8(FILL_ON) = 0;
    MEMF(FILL_VIEW) = 1000.0f;          /* no camera: worked out anew at the next draw */
}

void winner_screen_reset(void)
{
    missing_black(0);
    s_have = 0;
    s_class = -1;
    s_stats_put = 0;
    s_char = 0;
    s_wait = 0;
}

/* The winner, while its character still is the match's: its class (the record the controller holds) and the title. */
void winner_screen_note(int slot, uint32_t ch, const uint16_t *title)
{
    const uint32_t ctl = ptr_ok(ch) ? MEM32(ch + 0x568u) : 0, rec = ptr_ok(ctl) ? MEM32(ctl + 0x3F4u) : 0;
    const int n = (int)MEM32(NCLASSES);
    int cls = -1, i;
    if (MEM32(FE_STATE) == 0xEu)
        return;
    if (ptr_ok(rec))
        cls = (int)MEM16(rec + 0x28u);
    if ((cls < 0 || cls >= n) && slot >= 0 && slot < 16)
        cls = (int8_t)MEM8(CLASS_OF + (uint32_t)slot);
    if (cls < 0 || cls >= n)
        cls = -1;
    if (!s_have || cls != s_class) {
        char nm[64];
        for (i = 0; i < 63 && title[i]; i++)
            nm[i] = title[i] < 0x80u ? (char)title[i] : '?';
        nm[i] = 0;
        fprintf(stderr, "[WINNER] the results will show \"%s\", player %d, class %d\n", nm, slot, cls);
    }
    s_class = cls;
    for (i = 0; i < 63 && title[i]; i++)
        s_title[i] = title[i];
    s_title[i] = 0;
    s_have = s_title[0] != 0;
}

/* task_mp_update has run (game_modes.c's hook, after it): the match just went to the results and their level is asked
 * for: slot 0's stats are the winner's, its model class select's. */
void winner_screen_match_over(void)
{
    uint32_t rec, my;
    if (!s_have || s_stats_put || s_class < 0 || MEM32(FE_STATE) != 0xEu || MEM32(LEVEL_WANTED) != RESULTS_LV
        || MEM32(LEVEL_NOW) == RESULTS_LV)
        return;
    s_stats_put = 1;
    s_char = 0;
    s_wait = 0;
    if (!s_mem) {
        s_mem = gcall(sub_0024EDF0, 0, 0, 0, 1, 0x100u, 0);
        if (!ptr_ok(s_mem)) {
            s_mem = 0;
            return;
        }
    }
    rec = CLASSES + 0x40u * (uint32_t)s_class;
    my = s_mem;
    memcpy((void *)XBOX_PTR(my), (const void *)XBOX_PTR(rec), 0x40);
    if (MEM32(rec + 0x30u) != 0xFFFFFFFFu) {
        MEM32(my + 0x34u) = MEM32(rec + 0x30u);
        MEM32(my + 0x38u) = MEM32(rec + 0x30u);
        MEM32(my + 0x3Cu) = MEM32(rec + 0x30u);
    }
    MEM8(STAT_LOOK0) = MEM8(rec + 0x10u);
    MEM32(STAT_MODEL0) = MEM32(rec + 0x30u);
    MEM32(STAT_CLASS0) = my;
    MEM32(TEAM_0) = MEM32(rec + 8u) == 1u ? 1u : 0u;
    MEM8(CLASS_OF) = (uint8_t)s_class;
    gcall(sub_0032CF50, MEM32(rec + 0x10u), 0, 0, 1, 0u, 0);
    gcall(sub_0032CF50, MEM32(rec + 0x30u), 0, 0, 1, 1u, 0);
    gcall(sub_0032CF50, my, 0, 0, 1, 0xDu, 0);
    fprintf(stderr, "[WINNER] slot 0 of the results level made class %d (model %X)\n", s_class, MEM32(rec + 0x30u));
}

/* The results level is up: 1 = its player stands as in class select, ready to draw. */
static int model_ready(void)
{
    uint32_t c, ctl;
    if (!s_stats_put || s_class < 0 || MEM32(LEVEL_NOW) != RESULTS_LV || MEM8(LEVEL_LOADS))
        return 0;
    c = MEM32(CHARS);
    if (s_char)
        return s_char == c && ptr_ok(c) && MEM32(c + 0x568u) != 0u;
    if (!ptr_ok(c) || !MEM32(c + 0x64u) || !ptr_ok(MEM32(c + 0x568u)) || !MEM32(c + 0x3C4u))
        return 0;
    ctl = MEM32(c + 0x568u);
    if (MEM8(c + 0x500u) && gcall(sub_002B21B0, 0, 0, 0, 1, c, 0) & 0xFFu) {
        s_wait++;
        return 0;
    }
    if (!ptr_ok(MEM32(ctl + 0x444u)) || MEM32(ctl + 0x204u) != 0u)
        return 0;
    MEM8(c + 0xA1u) = 9;                /* the layer the glass draws */
    MEM8(c + 0x540u) |= 3u;
    MEM32(c + 0x3A8u) = 0;
    MEM8(c + 0x16Eu) = 0;
    MEM8(c + 0xC7u) = 0xFF;             /* opaque */
    if (!MEM16(c + 0xCEu))
        MEM16(c + 0xCEu) = 0xFF;
    model_place(c);
    MEM32(c + 0x1C0u) = 0;
    MEM16(c + 0x174u) = 0xC000;         /* facing us */
    MEMF(c + 0x114u) = 360.0f;
    if ((int16_t)MEM16(c + 0x3AEu) <= 0)
        MEM16(c + 0x3AEu) = 6;
    /* Its look, its pose and its gun, as class select's "the model is made" does. */
    as_select(1);
    gcall(sub_001FE6F0, 0, 0, 0, 2, 1u, (uint32_t)s_class);
    gcall(sub_0032F870, 0, 0, 0, 2, MEM32(ctl + 0x444u), 0);
    as_select(0);
    MEMF(HOLO_ON) = 1.0f;               /* it switches on as in class select */
    missing_black(1);
    fill_make();
    s_char = c;
    fprintf(stderr, "[WINNER] the winner's model stands on the results screen (class %d, after %d frames)\n", s_class,
            s_wait);
    return 1;
}

/* The results' title (0x0020C200 from 0x001FA336: cdecl keys, count ...), before the game's: 1 = our one row. */
int winner_screen_title_begin(uint32_t ret, uint32_t count_at)
{
    s_title_drawn = 0;
    if (ret != 0x001FA33Bu || !on())
        return 0;
    MEM32(count_at) = 1;
    tune();
    if (model_ready()) {                /* once a frame of the results: its clip goes on although the world is paused */
        const float dt = MEMF(FRAME_DT);
        const uint8_t paused = MEM8(PAUSED);
        MEMF(FRAME_DT) = MEMF(FRAME_TIME);
        MEM8(PAUSED) = 0;
        drift_step(MEMF(FRAME_TIME) < 0.1f ? MEMF(FRAME_TIME) : 0.1f);
        model_place(s_char);
        as_select(1);
        gcall(sub_0007E970, s_char, 0, 0, 0, 0, 0);
        if (clip_over(s_char))
            gcall(sub_0030FFA0, 0, 0, 0, 1, s_char, 0);
        gcall(sub_00076F10, 0, 0, 0, 0, 0, 0);
        as_select(0);
        MEMF(FRAME_DT) = dt;
        MEM8(PAUSED) = paused;
    }
    return 1;
}

void winner_screen_title_end(int token)
{
    const uint32_t it = MEM32(LIST_ITEMS);
    int i;
    if (!token || !ptr_ok(it))
        return;
    for (i = 0; i < 63 && s_title[i]; i++)
        MEM16(it + 2u * (uint32_t)i) = s_title[i];
    MEM16(it + 2u * (uint32_t)i) = 0;
    s_title_drawn = 1;
}

/* The cylinder list's draw 0x0020C870: our title at the glass's top, smaller than the game's two big rows. */
int winner_screen_list_begin(void)
{
    const uint32_t it = MEM32(LIST_ITEMS), esp = g_esp;
    float sx = s_look[4];
    if (!s_title_drawn || !on())
        return 0;
    s_title_drawn = 0;
    if (ptr_ok(it)) {
        /* a long name narrower than the game's own fit (204.8 of 256), which runs into the glass's curved sides:
         * measured as the draw does (its scale is the title's x 0.6) */
        const uint32_t r[5] = { g_eax, g_ecx, g_edx, g_ebp, esp };
        float fit;
        g_esp -= 4; MEMF(g_esp) = s_look[6];
        g_esp -= 4; MEMF(g_esp) = 0.0f;
        g_esp -= 4; MEMF(g_esp) = sx * 0.6f;
        g_esp -= 4; MEM32(g_esp) = it;
        g_esp -= 4; MEM32(g_esp) = 0;
        sub_00220120();
        fit = g_xmm0.f[0] / 0.6f;
        g_eax = r[0]; g_ecx = r[1]; g_edx = r[2]; g_ebp = r[3]; g_esp = r[4];
        if (fit > 0.1f && fit < sx)
            sx = fit;
    }
    s_old[0] = MEMF(TITLE_Y); s_old[1] = MEMF(TITLE_SX); s_old[2] = MEMF(TITLE_SY);
    MEMF(TITLE_Y) = s_look[3]; MEMF(TITLE_SX) = sx; MEMF(TITLE_SY) = s_look[5];
    return 1;
}

void winner_screen_list_end(int token)
{
    if (!token)
        return;
    MEMF(TITLE_Y) = s_old[0]; MEMF(TITLE_SX) = s_old[1]; MEMF(TITLE_SY) = s_old[2];
}

/* mp_board_draw has drawn the results board: the winner in the glass beside it. */
void winner_screen_board_drawn(uint32_t which)
{
    uint32_t was_char, cam_at, out, i;
    uint8_t was_ready;
    float was_drift;
    if (which != 1u || !on() || !s_char || s_char != MEM32(CHARS) || MEM32(LEVEL_NOW) != RESULTS_LV
        || !ptr_ok(MEM32(PANE_MODEL)))
        return;
    out = (s_mem + 0x60u) & ~0xFu;
    was_char = MEM32(HOLO_CHAR);
    was_ready = MEM8(HOLO_READY);
    cam_at = MEM32(PANE_CAM_AT);
    MEM32(HOLO_CHAR) = s_char;
    MEM8(HOLO_READY) = 1;
    was_drift = MEMF(FLOAT_NOW);
    MEMF(FLOAT_NOW) = s_drift;
    gcall(sub_0020C150, MEM32(PANE_MODEL), 0, 0, 2, BODY_NAME, out);
    for (i = 0; i < 3; i++)             /* across and up along the glass's own axes */
        MEMF(out + 0x30u + 4u * i) += MEMF(out + 4u * i) * s_look[2] + MEMF(out + 0x10u + 4u * i) * s_look[1];
    mirrors_away(1);
    MEM8(FILL_ON) = 1;
    gcall(sub_0020F030, 0, 0, 0, 2, out, 0);
    MEM8(FILL_ON) = 0;
    mirrors_away(0);
    MEM32(HOLO_CHAR) = was_char;
    MEM8(HOLO_READY) = was_ready;
    MEMF(FLOAT_NOW) = was_drift;
    gcall(sub_0021F9C0, 0, 0, 0, 1, PANE_CAMERA, 0);    /* the pane's camera, which the hologram's draw replaced */
    MEM32(PANE_CAM_AT) = cam_at;
}

/* Gun Game's loadout must not go to the results level's player: he stands with his class's own weapon. */
int winner_screen_level(void)
{
    return s_stats_put && (MEM32(LEVEL_WANTED) == RESULTS_LV || MEM32(LEVEL_NOW) == RESULTS_LV)
        && MEM32(FE_STATE) == 0xEu;
}
