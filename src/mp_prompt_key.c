/* Keyboard keys on the multiplayer use prompts (to-do 402; mp_prompt_key.h).
 *
 * The user (2026-12-08): "Change the 'A' button prompts that appear for interacting with items in multiplayer
 * (Specialist Ordnance spawner, Vehicle spawner, entering vehicles/turrets) to the appropriate keyboard bind when
 * playing with mouse and keyboard. Write it out with the games font in white as we have been doing."
 *
 * The match HUD (an object of type 0x7F made by 0x001C76B0, drawn by mp_hud_draw 0x001C7C60) holds five prompts made
 * at the match's start: "access" (FT_Terminals_PressAToAccess), "to enter", "exit", "to land", "to drop" (conker-notes
 * 2026-12-08, afternoon). The one in use is drawn by 0x001C9DF0: the A picture as a pulsing square at the screen's top
 * middle (0x001CAAA0, its four corners as pointers to x / y pairs, the picture, the colour with the alpha on top; the
 * call returns to 0x001C9F5B), then the word to its right in light blue through the game's text call 0x001F25F0
 * (thiscall: cl = flags, 0x80 its own; x, y, a printf-like wide format; the colour in 0x0077616E-71, A B G R). With
 * the keyboard and mouse used last (one player on this PC), the picture's call is skipped and the key of the
 * multiplayer "Interact" row (E by default, F3 > Multiplayer) is written there instead with the same text call,
 * centred on the picture, white, with the picture's alpha (it pulses as the A did). RECOMP_PROMPT_KEYS=0: the A. */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "mp_prompt_key.h"
#include "controls.h"
#include "prompt_set.h"
#include "game_page.h"
#include "xbox_kbm.h"

/* A second player on this PC (split screen): its bit in the signed-in mask or the game's own flag (as net_bots.c).
 * Not the slot bytes 0x00862CCB/C: a one-player match started from the menus' quick paths leaves the second at 0, not
 * -1 (mule403, 2026-12-08: the A stayed). */
#define LOCAL_MASK 0x0086E980u          /* u8: the local players signed in (bit per pad) */
#define TWO_LOCAL  0x00864EBDu          /* u8: a second local player */
#define TEXT_RGBA  0x0077616Eu          /* the game's text colour: A, B, G, R */
#define TEXT_BASE  0x0075DEF0u          /* float: the prompt's size the word is placed by */
#define RET_PROMPT 0x001C9F5Bu

extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */
extern void sub_001F25F0(void);         /* the game's text call */

static uint32_t s_text;                 /* our guest wide string: the key's name */
static char s_text_was[32];

static int prompt_keys_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_PROMPT_KEYS");
        on = !(e && *e == '0');
    }
    return on;
}

/* A guest call with these registers and stack arguments (a fake return address); every register as before. */
static uint32_t gcall(void (*fn)(void), uint32_t ecx, const uint32_t *args, int n)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_ebp = g_ebp, r_esp = g_esp;
    uint32_t out;
    int k;
    for (k = n - 1; k >= 0; k--) {
        g_esp -= 4;
        MEM32(g_esp) = args[k];
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;
    g_ecx = ecx;
    fn();
    out = g_eax;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp;
    return out;
}

/* A block of the game's heap, kept for good (0 = none left). */
uint32_t mp_prompt_key_guest_alloc(uint32_t bytes)
{
    return gcall(sub_0024EDF0, 0, &bytes, 1);
}

/* The multiplayer "Interact" row's first key as the menus name it ("E"), or NULL. */
static const char *interact_key(void)
{
    int i, n = controls_count(CONTROLS_MP);
    for (i = 0; i < n; i++) {
        const ControlAction *a = controls_action(CONTROLS_MP, i);
        if (a && a->key && !strcmp(a->key, "mp_interact")) {
            const ControlKeys k = controls_keys(CONTROLS_MP, i);
            return controls_keys_count(k) ? controls_bind_label(controls_keys_get(k, 0)) : NULL;
        }
    }
    return NULL;
}

/* Keys, not the controller's pictures, for player 1: the Button Prompts pick first (to-do 292), else the keyboard and
 * mouse used last. */
static int keys_now(void)
{
    const int pick = prompt_set_pick();

    return pick >= 0 ? !pick : controls_player_kbm(0);
}

int mp_prompt_key_draw(uint32_t esp)
{
    const char *key;
    float cx = 0.0f, cy = 0.0f;
    uint32_t args[3], alpha, i;
    if (MEM32(esp) != RET_PROMPT || !prompt_keys_on() || !keys_now()
        || (MEM8(LOCAL_MASK) & (MEM8(LOCAL_MASK) - 1u)) || MEM8(TWO_LOCAL) || !(key = interact_key()) || !*key)
        return 0;
    if (!s_text) {
        args[0] = 64;
        s_text = gcall(sub_0024EDF0, 0, args, 1);
        if (!s_text)
            return 0;
        s_text_was[0] = 0;
    }
    if (strcmp(key, s_text_was)) {      /* the format: the key's name, a % doubled */
        uint32_t o = 0;
        snprintf(s_text_was, sizeof s_text_was, "%s", key);
        for (i = 0; key[i] && o + 3 < 32; i++) {
            MEM16(s_text + 2u * o++) = (uint8_t)key[i];
            if (key[i] == '%')
                MEM16(s_text + 2u * o++) = '%';
        }
        MEM16(s_text + 2u * o) = 0;
        fprintf(stderr, "[CONTROLS] the multiplayer use prompts show the key %s in place of the A (to-do 402)\n", key);
    }
    for (i = 0; i < 4; i++) {           /* the picture's four corners: its middle */
        const uint32_t p = MEM32(esp + 4u + 4u * i);
        cx += MEMF(p) * 0.25f;
        cy += MEMF(p + 4u) * 0.25f;
    }
    alpha = MEM32(esp + 24u) >> 24;
    MEM8(TEXT_RGBA + 0u) = (uint8_t)alpha;
    MEM8(TEXT_RGBA + 1u) = 0xFFu;
    MEM8(TEXT_RGBA + 2u) = 0xFFu;
    MEM8(TEXT_RGBA + 3u) = 0xFFu;
    args[0] = (uint32_t)(int32_t)cx;
    args[1] = (uint32_t)(int32_t)(cy - 3.0f - MEMF(TEXT_BASE) * 0.5f);   /* the word's own line */
    args[2] = s_text;
    gcall(sub_001F25F0, 0x81u, args, 3);    /* 0x81: centred on x */
    return 1;
}

/* ---- to-do 422: the multiplayer menus' button prompts ----------------------------------------------------------
 * The user (2026-12-10): "Can we add keyboard button prompts to the multiplayer menus when using mouse and keyboard?
 * On the map screen, `X Configure`'s `X` would be `Tab`. On the lobby, `X Level Detail`'s `X` would be `Tab` and
 * `Y Mission Brief`'s `Y` would be `B` [...] On all relevant multiplayer menus, `B Back`'s `B` would be `Q`, and
 * `A Select`'s `A` would be `E`."
 * Every prompt of those screens (the panels' plates 0x00201360 / 0x002010E0, the bands 0x0020DC60 / 0x002162C0, the
 * question box 0x00224170, the Mission Brief's corner Back 0x00222B10; recomp_manual.c "the multiplayer screens'
 * button prompts", which brackets each with its button) draws its words with the menus' text code into a 256 x 256
 * texture and then its button picture (frontend\pause\<A|B|X|Y>_BUTT, 0x00200EE0) with 0x0021D4B0 (edx the centre,
 * texture px; [esp+4] / +8 half sizes; +0xC alpha). With the keyboard and mouse used last (one player on this PC),
 * that picture's call is skipped and the menus' key for the button is written there instead in the same font, white,
 * centred on the picture, its size by the picture's (the words' own size by the standard 16-px half height), a long
 * name narrowed to fit: begin 0x00218880(camera [0x0084B868], 128, 128), size [0x0080765C] / [0x00807660] (x 1.2 as
 * the words'), measure 0x003D4F60, pen [0x00807650] / [0x00807654] (the line's top) / [0x00807658], colour
 * [0x00807664..67] R G B A, draw 0x003D3E60, end 0x00218B70. RECOMP_PROMPT_KEYS=0: the pictures. */
extern void sub_00218880(void);
extern void sub_00218B70(void);
extern void sub_003D4F60(void);         /* a text's size (eax = text; cdecl max, &w, &h, tail) */
extern void sub_003D3E60_gen(void);     /* the menus' text draw (cdecl text, 0) */

#define MENU_CAM    0x0084B868u
#define PEN_X       0x00807650u
#define PEN_Y       0x00807654u
#define PEN_X0      0x00807658u
#define SIZE_X      0x0080765Cu
#define SIZE_Y      0x00807660u
#define HINT_SIZE_X 0x0075E190u             /* the hint line's words' size (0x002162C0) */
#define HINT_SIZE_Y 0x0075E194u
#define MENU_RGBA   0x00807664u         /* R, G, B, A */
#define EMPTY_TEXT  0x005F59F0u
#define KEY_ROOM    2.4f                /* a name up to this many pictures wide, else narrowed */
#define TEXT_ALIGN  0x008076B0u         /* u8: 1 = the text centres itself on the line (0x00218880 sets it) */

static uint32_t s_menu_buf;             /* guest: the name (24 wide characters), then the measure's w, h at +64 */

static uint32_t gcall_eax(void (*fn)(void), uint32_t eax, const uint32_t *args, int n)
{
    const uint32_t r_eax = g_eax, r_ecx = g_ecx, r_edx = g_edx, r_ebx = g_ebx;
    const uint32_t r_esi = g_esi, r_edi = g_edi, r_ebp = g_ebp, r_esp = g_esp;
    uint32_t out;
    int k;
    for (k = n - 1; k >= 0; k--) {
        g_esp -= 4;
        MEM32(g_esp) = args[k];
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;
    g_eax = eax;
    fn();
    out = g_eax;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp;
    return out;
}

static void menu_measure(float *w, float *h)
{
    uint32_t args[4];
    MEMF(s_menu_buf + 64u) = 0.0f;
    MEMF(s_menu_buf + 68u) = 0.0f;
    args[0] = 0x7FFFFFFFu;
    args[1] = s_menu_buf + 64u;
    args[2] = s_menu_buf + 68u;
    args[3] = EMPTY_TEXT;
    gcall_eax(sub_003D4F60, s_menu_buf, args, 4);
    *w = MEMF(s_menu_buf + 64u);
    *h = MEMF(s_menu_buf + 68u);
}

/* To-do 292, U6 / U10 (the user 2026-12-21: "sounds good"): on two screens a button has a key of its own besides the
 * menus' usual one: R is Delete (X) in the Team Generator; on System Link's game list C is X (the game's Create, our
 * Enter Code there) and R is Refresh (Y). Tab, B and O keep working. Not with Ctrl (Ctrl+C copies a code there) and
 * not under a page of ours, which reads its own keys. NULL = no key of its own. */
#define MENU_STATE   0x00849B84u
#define ST_JOIN      0x10u              /* the game list with no session, else the lobby */
#define ST_TEAM_GEN  0x1Bu
#define SESSION      0x00863D08u

const char *mp_prompt_key_screen_key(const char *button)
{
    const uint32_t st = MEM32(MENU_STATE);

    if ((st != ST_TEAM_GEN && st != ST_JOIN) || controls_mode() != CONTROLS_MENU || game_page_up()
        || xbox_KbmHeld(VK_CONTROL))
        return NULL;
    if (st == ST_TEAM_GEN)
        return *button == 'X' ? "R" : NULL;
    if (MEM32(SESSION))
        return NULL;
    return *button == 'X' ? "C" : *button == 'Y' ? "R" : NULL;
}

/* The key a prompt of the multiplayer menus names for this button. */
static const char *menu_key(const char *button)
{
    const char *k = mp_prompt_key_screen_key(button);
    return k ? k : controls_menu_button_key(button);
}

int mp_prompt_key_menu_on(void)
{
    return prompt_keys_on() && keys_now() && !(MEM8(LOCAL_MASK) & (MEM8(LOCAL_MASK) - 1u))
        && !MEM8(TWO_LOCAL);
}

#define HINT_GAP    6.0f                /* units between the hint line's key and its words */

#define HINT_CHARS  120u
static uint32_t s_hint_buf;             /* guest: the hint line's words with room for the key (HINT_CHARS wide) */
static float s_hint_dx = -1.0f;         /* how far left the centred words' start moved (the name starts there) */

static float text_width(uint32_t text)
{
    uint32_t args[4];
    MEMF(s_menu_buf + 64u) = 0.0f;
    args[0] = 0x7FFFFFFFu;
    args[1] = s_menu_buf + 64u;
    args[2] = s_menu_buf + 68u;
    args[3] = EMPTY_TEXT;
    gcall_eax(sub_003D4F60, text, args, 4);
    return MEMF(s_menu_buf + 64u);
}

uint32_t mp_prompt_key_menu_hint_words(int button, uint32_t text, float *dx)
{
    static const char *const buttons[4] = { "A", "B", "X", "Y" };
    const char *key = button >= 1 && button <= 4 ? menu_key(buttons[button - 1]) : NULL;
    uint32_t args[1], i, n, o;
    float nw, wold, wnew, wsp;
    if (!key || !*key || !mp_prompt_key_menu_on())
        return 0;
    if (!s_menu_buf || !s_hint_buf) {
        args[0] = 96;
        if (!s_menu_buf && !(s_menu_buf = gcall(sub_0024EDF0, 0, args, 1)))
            return 0;
        args[0] = 2u * HINT_CHARS + 8u;
        if (!s_hint_buf && !(s_hint_buf = gcall(sub_0024EDF0, 0, args, 1)))
            return 0;
    }
    for (i = 0; key[i] && i < 15; i++)  /* the name, measured at the words' size */
        MEM16(s_menu_buf + 2u * i) = (uint8_t)key[i];
    MEM16(s_menu_buf + 2u * i) = 0;
    nw = text_width(s_menu_buf);
    MEM16(s_menu_buf) = ' ';
    MEM16(s_menu_buf + 2u) = 0;
    wsp = text_width(s_menu_buf);
    wold = text_width(text);
    if (!(nw > 0.0f) || !(wsp > 0.5f) || !(wold > 0.0f))
        return 0;
    n = (uint32_t)ceilf((nw + HINT_GAP) / wsp);
    n = n < 1u ? 1u : n > 24u ? 24u : n;
    for (o = 0; o < n; o++)             /* the letter -> blanks as wide as the name, then the rest (" Configure") */
        MEM16(s_hint_buf + 2u * o) = ' ';
    for (i = 1; MEM16(text + 2u * i) && o + 1u < HINT_CHARS; i++, o++)
        MEM16(s_hint_buf + 2u * o) = MEM16(text + 2u * i);
    MEM16(s_hint_buf + 2u * o) = 0;
    wnew = text_width(s_hint_buf);
    s_hint_dx = (wnew - wold) * 0.5f;   /* pl_text starts the longer line this much further left: still centred */
    *dx = s_hint_dx;
    return s_hint_buf;
}

int mp_prompt_key_menu_picture(int button, int hint, int own)
{
    static const char *const buttons[4] = { "A", "B", "X", "Y" };
    static char logged[4][16];
    const uint32_t esp = g_esp, c = g_edx;
    const float sx0 = MEMF(SIZE_X), sy0 = MEMF(SIZE_Y);   /* the words' size, drawn just before */
    const char *key;
    char name[16];
    float hw, hh, cx, cy, s, sy, w, h, room;
    uint32_t args[3], i, alpha;
    if (button < 1 || button > 4 || !mp_prompt_key_menu_on())
        return 0;
    key = menu_key(buttons[button - 1]);
    if (!key || !*key)
        return 0;
    snprintf(name, sizeof name, "%s", key);
    hw = fabsf(MEMF(esp + 4u));
    hh = fabsf(MEMF(esp + 8u));
    if (c < 0x00010000u || c >= 0x84000000u || !(hw > 0.5f && hw < 128.0f && hh > 0.5f && hh < 128.0f))
        return 0;
    cx = MEMF(c) - 128.0f;
    cy = MEMF(c + 4u) - 128.0f;
    if (!(cx > -256.0f && cx < 256.0f && cy > -256.0f && cy < 256.0f))
        return 0;
    alpha = MEM32(esp + 12u) & 0xFFu;
    if (!s_menu_buf) {
        args[0] = 96;
        s_menu_buf = gcall(sub_0024EDF0, 0, args, 1);
        if (!s_menu_buf)
            return 0;
    }
    for (i = 0; name[i] && i < 15; i++)
        MEM16(s_menu_buf + 2u * i) = (uint8_t)name[i];
    MEM16(s_menu_buf + 2u * i) = 0;
    args[0] = MEM32(MENU_CAM);
    args[1] = 0x43000000u;              /* 128.0f */
    args[2] = 0x43000000u;
    gcall(sub_00218880, 0, args, 3);
    MEM8(TEXT_ALIGN) = 0;               /* placed by the pen (the begin sets 1), as 0x0020E5C0's words */
    if (hint && MEMF(HINT_SIZE_X) > 0.05f && MEMF(HINT_SIZE_X) < 8.0f && MEMF(HINT_SIZE_Y) > 0.05f
        && MEMF(HINT_SIZE_Y) < 8.0f) {
        /* the hint line's words' size (0x002162C0 sets the text size from these before its words; by this call the
         * text size is the one from before the draw): the same as the words also when recomp_manual.c draws "X
         * Configure Game" smaller to fit (to-do 367 round 3: "Tab" stayed big and covered the "C") */
        s = MEMF(HINT_SIZE_X);
        sy = MEMF(HINT_SIZE_Y);
    } else if (!own && sx0 > 0.05f && sx0 < 8.0f && sy0 > 0.05f && sy0 < 8.0f) {
        s = sx0;                        /* the words' own size (drawn just before into this texture) */
        sy = sy0;
    } else {                            /* a picture in a texture of its own (the Mission Brief's corner Back, the
                                         * question box): by the picture's size */
        s = hh / 16.0f;
        sy = s * 1.2f;
    }
    MEMF(SIZE_X) = s;
    MEMF(SIZE_Y) = sy;
    menu_measure(&w, &h);
    /* Centred on the picture; a name wider than it (Tab) ends at the picture's right edge. On the hint line (its
     * words centre themselves; the picture, centred where they start, covers their first letter) pl_text drew
     * blanks as wide as the name in place of the letter (mp_prompt_key_menu_hint_words), and the name starts where
     * the longer line now starts. */
    room = hw * 2.0f * KEY_ROOM;
    if (!hint && w > hw * 2.0f && cx + hw + 126.0f < room)
        room = cx + hw + 126.0f;        /* ending at the picture's right edge: kept inside the texture (-128) */
    if (!(hint && s_hint_dx >= 0.0f) && w > room && room > 4.0f) {     /* narrower letters, the same height */
        MEMF(SIZE_X) = s * room / w;
        w = room;
    }
    MEMF(PEN_X) = hint && s_hint_dx >= 0.0f ? cx - s_hint_dx + HINT_GAP * 0.5f
                : w > hw * 2.0f ? cx + hw - w : cx - w * 0.5f;
    MEMF(PEN_X0) = MEMF(PEN_X);
    MEMF(PEN_Y) = cy - h * 0.5f;
    MEM8(MENU_RGBA + 0u) = 0xFFu;
    MEM8(MENU_RGBA + 1u) = 0xFFu;
    MEM8(MENU_RGBA + 2u) = 0xFFu;
    MEM8(MENU_RGBA + 3u) = (uint8_t)alpha;
    args[0] = s_menu_buf;
    args[1] = 0;
    gcall(sub_003D3E60_gen, 0, args, 2);
    gcall(sub_00218B70, 0, NULL, 0);
    if (strcmp(logged[button - 1], name)) {
        snprintf(logged[button - 1], sizeof logged[0], "%s", name);
        fprintf(stderr, "[CONTROLS] the multiplayer menus' %s prompts show the key %s (to-do 422; picture %.0f x %.0f"
                " at %.0f %.0f, the name %.1f x %.1f)\n", buttons[button - 1], name, hw * 2.0f, hh * 2.0f, cx, cy,
                w, h);
    }
    return 1;
}

/* ---- to-do 422, the user's look 2026-12-10 (day): the results board's footer --------------------------------------
 * "on the post-game "Press A to continue screen" it still says "Press A with mouse and keyboard, can you make this say
 * "press E" with mouse and key and keyboard as well?". The board (0x0022AD60) draws its footer PT_PRESS_A_TO_EXIT
 * ("Press * to Continue") from a copy on its stack with 0x003D3E60 (returning to 0x0022B429), then finds the "*"
 * (0x004700A3, L"*" at 0x005F89BC), measures the words before it and draws the A picture there with 0x00228440, which
 * calls 0x00357CF0. While the keys show, the draw gets this copy with the "*" turned into the menus' A key (in the
 * line's own font and colour), and recomp_manual.c skips the picture's 0x00357CF0. */
#define RES_CHARS 120u
static uint32_t s_res_buf;              /* guest: the footer with the key (RES_CHARS wide) */

uint32_t mp_prompt_key_results_text(uint32_t text)
{
    static char logged[16];
    const char *key;
    uint32_t args[1], i, o, k, star = 0;
    if (!mp_prompt_key_menu_on() || !(key = controls_menu_button_key("A")) || !*key)
        return 0;
    if (text < 0x00010000u || text >= 0x84000000u)
        return 0;
    if (!s_res_buf) {
        args[0] = 2u * RES_CHARS + 8u;
        if (!(s_res_buf = gcall(sub_0024EDF0, 0, args, 1)))
            return 0;
    }
    for (i = 0, o = 0; MEM16(text + 2u * i) && i < RES_CHARS && o + 1u < RES_CHARS; i++) {
        if (MEM16(text + 2u * i) == '*' && !star) {
            star = 1;
            for (k = 0; key[k] && o + 1u < RES_CHARS; k++)
                MEM16(s_res_buf + 2u * o++) = (uint8_t)key[k];
        } else {
            MEM16(s_res_buf + 2u * o++) = MEM16(text + 2u * i);
        }
    }
    MEM16(s_res_buf + 2u * o) = 0;
    if (!star)
        return 0;
    if (strcmp(logged, key)) {
        snprintf(logged, sizeof logged, "%s", key);
        fprintf(stderr, "[CONTROLS] the results board's footer shows the key %s (to-do 422)\n", key);
    }
    return s_res_buf;
}

/* ---- to-do 292, O1: "Press A to Exit" and "press START to continue" ------------------------------------------------
 * The user's answers of 2026-12-21: A = Esc at the end of a split-screen match, Start = Enter in the reconnect box.
 * Both texts have the button in words, in the game's six languages. The split-screen end (0x001F77C0) looks its line up
 * every frame it is up: SPLIT_PressA while neither has pressed, then SPLIT_P1PressA / SPLIT_P2PressA for the one left
 * ([0x008756AC] = who pressed). The reconnect box (0x001FC080) looks PT_POPUP_PLEASE_RECONNECT up once when it opens;
 * [0x008498B8] = it is up. Only the button's word is swapped, so none of the game's sentences are here; a line
 * without that word stays as it is. RECOMP_PROMPT_KEYS=0 = as found. */
#define PRESS_CHARS  200u
#define RECONNECT_UP 0x008498B8u        /* u8 */

static uint32_t s_press_buf[2];         /* guest: the exit line, the reconnect text (PRESS_CHARS wide) */
static volatile ULONGLONG s_exit_at;    /* the exit line was last asked for then */
static volatile LONG s_exit_port = -1;  /* whose it is: 0 / 1, 2 = both */

static int wkey_starts(uint32_t w, const char *s, int whole)
{
    if (w < 0x00010000u || w >= 0x84000000u)
        return 0;
    for (; *s; s++, w += 2)
        if (MEM16(w) != (uint8_t)*s)
            return 0;
    return !whole || !MEM16(w);
}

static int ascii_word(uint16_t c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

/* The last whole word `word` of the text -> `key`; Japanese calls it a key, not a button. 0 = no such word. */
static uint32_t press_swap(int slot, uint32_t text, const char *word, const char *key)
{
    static const uint16_t button[3] = { 0x30DCu, 0x30BFu, 0x30F3u }, keyw[2] = { 0x30ADu, 0x30FCu };
    const uint32_t n = (uint32_t)strlen(word);
    uint32_t args[1], i, k, o, at = 0xFFFFFFFFu, buf;

    if (text < 0x00010000u || text >= 0x84000000u)
        return 0;
    for (i = 0; MEM16(text + 2u * i) && i < PRESS_CHARS; i++) {
        for (k = 0; k < n && MEM16(text + 2u * (i + k)) == (uint8_t)word[k]; k++)
            ;
        if (k == n && !(i && ascii_word(MEM16(text + 2u * (i - 1u)))) && !ascii_word(MEM16(text + 2u * (i + n))))
            at = i;
    }
    if (at == 0xFFFFFFFFu || i >= PRESS_CHARS - 16u)
        return 0;
    if (!s_press_buf[slot]) {
        args[0] = 2u * PRESS_CHARS + 8u;
        if (!(s_press_buf[slot] = gcall(sub_0024EDF0, 0, args, 1)))
            return 0;
    }
    buf = s_press_buf[slot];
    for (i = 0, o = 0; MEM16(text + 2u * i) && o + 1u < PRESS_CHARS;) {
        if (i == at) {
            for (k = 0; key[k] && o + 1u < PRESS_CHARS; k++)
                MEM16(buf + 2u * o++) = (uint8_t)key[k];
            i += n;
            for (k = 0; k < 2 && MEM16(text + 2u * i) == ' '; k++)
                i++, MEM16(buf + 2u * o++) = ' ';
            if (MEM16(text + 2u * i) == button[0] && MEM16(text + 2u * (i + 1u)) == button[1]
                && MEM16(text + 2u * (i + 2u)) == button[2]) {
                MEM16(buf + 2u * o++) = keyw[0];
                MEM16(buf + 2u * o++) = keyw[1];
                i += 3;
            }
            continue;
        }
        MEM16(buf + 2u * o++) = MEM16(text + 2u * i++);
    }
    MEM16(buf + 2u * o) = 0;
    return buf;
}

/* The keyboard is this port's (either's for 2), and its prompts are what shows. */
static int press_keys(int port)
{
    const int kb = controls_keyboard_port(), pick = prompt_set_pick();

    if (!prompt_keys_on() || pick > 0 || !(port == 2 ? kb == 0 || kb == 1 : kb == port))
        return 0;
    return !pick || controls_player_kbm(kb);
}

uint32_t mp_prompt_key_press_text(uint32_t wkey, uint32_t text)
{
    int port;

    if (wkey_starts(wkey, "SPLIT_P", 0)) {
        port = wkey_starts(wkey, "SPLIT_PressA", 1) ? 2 : wkey_starts(wkey, "SPLIT_P1PressA", 1) ? 0
             : wkey_starts(wkey, "SPLIT_P2PressA", 1) ? 1 : -1;
        if (port < 0)
            return 0;
        InterlockedExchange(&s_exit_port, port);
        s_exit_at = GetTickCount64();
        return press_keys(port) ? press_swap(0, text, "A", "Esc") : 0;
    }
    if (wkey_starts(wkey, "PT_POPUP_PLEASE_RECONNECT", 1) || wkey_starts(wkey, "PT_PRESS_START_TO_CONTINUE", 0))
        return press_keys(controls_keyboard_port()) ? press_swap(1, text, "START", "Enter") : 0;
    return 0;
}

int mp_prompt_key_press_button(int port)
{
    const ULONGLONG at = s_exit_at;

    if (!prompt_keys_on() || port != controls_keyboard_port())
        return 0;
    if (MEM8(RECONNECT_UP))
        return 'S';
    return at && GetTickCount64() - at < 300u && (s_exit_port == 2 || s_exit_port == port) ? 'A' : 0;
}
