/*
 * The context pads' letter (to-do 464): the story levels' B pads show the
 * button or key the player presses for the context action. This says which
 * of the 59 names that is; pad3d.c swaps the 3D pads' shapes and pictures
 * to it.
 *
 * The 59 (the user 2026-12-21): the letters but B, the numbers, Space,
 * Shift, Ctrl, Tab, Mouse 1-5, the PlayStation symbols and L1 L2 R1 R2,
 * LB LT RB RT, ZL ZR, and the lightbulb for every bind without a shape of
 * its own. A B (the keyboard's key, an Xbox pad's B, a Switch pad's bottom
 * button, which is its B) is the game's own pad.
 */
#include <windows.h>
#include <string.h>

#include "chords.h"
#include "controls.h"
#include "pad_binds.h"
#include "context_pad.h"

extern int xbox_InputHostPadKind(DWORD slot);  /* the toolkit: 0 Xbox-style, 1 PlayStation, 2 Switch */

static const char k_own[] = "";
static const char k_bulb[] = "BULB";

static const char *const k_letter[26] = {
    "A", k_own, "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
    "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"
};
static const char *const k_digit[10] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
static const char *const k_word[] = {
    "SPACE", "SHIFT", "CTRL", "TAB", "M1", "M2", "M3", "M4", "M5",
    "CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "L1", "L2", "R1", "R2",
    "LB", "LT", "RB", "RT", "ZL", "ZR"
};
enum { W_SPACE, W_SHIFT, W_CTRL, W_TAB, W_M1, W_M2, W_M3, W_M4, W_M5,
       W_CROSS, W_CIRCLE, W_SQUARE, W_TRIANGLE, W_L1, W_L2, W_R1, W_R2,
       W_LB, W_LT, W_RB, W_RT, W_ZL, W_ZR, W_COUNT };

/* The console's word: 0 the bind, else a pointer of the tables above. */
static const char *volatile s_forced;

/* A key (controls.h: a Windows virtual-key code, mouse buttons too). */
static const char *of_key(int bind)
{
    const int in = CONTROLS_INPUT(bind);

    if (!in || CONTROLS_HOLD(bind))
        return k_bulb;                          /* none, or a combo */
    if (in >= 'A' && in <= 'Z')
        return k_letter[in - 'A'];
    if (in >= '0' && in <= '9')
        return k_digit[in - '0'];
    switch (in) {
    case 0x20: return k_word[W_SPACE];
    case 0x10: case 0xA0: case 0xA1: return k_word[W_SHIFT];
    case 0x11: case 0xA2: case 0xA3: return k_word[W_CTRL];
    case 0x09: return k_word[W_TAB];
    case 0x01: return k_word[W_M1];             /* left */
    case 0x02: return k_word[W_M2];             /* right */
    case 0x04: return k_word[W_M3];             /* middle */
    case 0x05: return k_word[W_M4];
    case 0x06: return k_word[W_M5];
    }
    return k_bulb;
}

/* A controller's button (XInput's bit, by its place), as that kind of
 * controller names it (docs/research/button-prompts.md, "Which picture for
 * which controller"). */
static const char *of_button(unsigned bit, int kind)
{
    static const unsigned bits[8] = { CHORD_A, CHORD_B, CHORD_X, CHORD_Y, CHORD_LB, CHORD_RB, PADB_LT, PADB_RT };
    static const char *const names[3][8] = {
        { "A", k_own, "X", "Y", "LB", "RB", "LT", "RT" },                           /* Xbox */
        { "CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "L1", "R1", "L2", "R2" },        /* PlayStation */
        { k_own, "A", "Y", "X", "L", "R", "ZL", "ZR" },                             /* Switch: its B is the bottom one */
    };
    int i;

    for (i = 0; i < 8; i++)
        if (bit == bits[i])
            return names[kind >= 0 && kind < 3 ? kind : 0][i];
    return k_bulb;                              /* Start, a stick click, none */
}

const char *context_pad_name(int aimed)
{
    const char *f = s_forced;
    int pad;

    if (f)
        return f;
    if (controls_player_kbm(0)) {
        ControlKeys k = controls_context_keys(), aim;
        if (aimed && controls_modern(NULL, &aim, NULL))
            k = aim;
        return of_key(controls_keys_count(k) ? controls_keys_get(k, 0) : 0);
    }
    pad = controls_pad_of_port(0);
    return of_button(pad_binds_get(aimed && controls_pad_modern() ? PADB_AIM : PADB_CONTEXT, controls_pad_modern()),
                     pad >= 0 ? xbox_InputHostPadKind((DWORD)pad) : 0);
}

int context_pad_force(const char *word)
{
    int i;

    if (!_stricmp(word, "auto")) {
        s_forced = NULL;
        return 1;
    }
    if (!_stricmp(word, "off")) {
        s_forced = k_own;
        return 1;
    }
    if (!_stricmp(word, k_bulb)) {
        s_forced = k_bulb;
        return 1;
    }
    for (i = 0; i < 26; i++)
        if (k_letter[i][0] && !_stricmp(word, k_letter[i])) {
            s_forced = k_letter[i];
            return 1;
        }
    for (i = 0; i < 10; i++)
        if (!strcmp(word, k_digit[i])) {
            s_forced = k_digit[i];
            return 1;
        }
    for (i = 0; i < W_COUNT; i++)
        if (!_stricmp(word, k_word[i])) {
            s_forced = k_word[i];
            return 1;
        }
    return 0;
}

const char *context_pad_forced(void)
{
    const char *f = s_forced;
    return !f ? "auto" : !*f ? "off" : f;
}
