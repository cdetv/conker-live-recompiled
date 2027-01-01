/*
 * The keyboard's keys for the game's button pictures (to-do 292, its second
 * layer; prompt_keys.h): which key each button picture stands for on the
 * screen that is up, for prompt_set.c's Keyboard set.
 *
 * The user's keys (2026-12-21, docs/research/button-prompt-uses.md): a prompt
 * that belongs to a row of the F3 menu shows that row's first key; the
 * story's pause screen has fixed keys (U1, U2: Q Quit?, Esc Resume, O
 * Options; our X for Cheats / Advanced is the X key).
 *
 * The screens:
 *  - the story's pause screen (controls_mode() == CONTROLS_PAUSE): A, B, X, Y;
 *  - a multiplayer match: the weapon panel's fire-mode trigger (U18: Weapon
 *    Mode) and the vote's Black (U21: Vote). The use prompt's A is written
 *    as a letter already (mp_prompt_key.c, to-do 402);
 *  - a loading screen's text (from 0x001F3110's call for it until the load ends): the tips each show one button (U22-U27:
 *    X the ability wheel, Y the weapons, LT the fire mode, the stick's click
 *    Zoom, RT Fire, B Crouch / Prone), so all six stand for their rows;
 *  - a speech bubble with pictures (D1-D14, the table k_lines): the game
 *    puts the pictures into every text in one place (0x001F3110: cutscene
 *    lines from 0x00055810, the reminder bubbles from their layout
 *    0x000E0850, the loading tips), and our wrapper tells us (prompt_keys_text).
 *    A button can stand for two keys in one line (B is "dive" and "no" in the
 *    swimming reminder; the stick is "move" and "look"), and a picture goes
 *    by its hash: so a line's pictures are rewritten there, one button per
 *    key the line names (k_lines says which), and the line's keys go by
 *    those. The line is up while its reminder is ([0x007FCB44]) or, a
 *    cutscene's, while a scene plays ([0x0076F0E0] = 1) and no other line of
 *    the scene came.
 *
 * Yes / No at the end of a reminder: E and Q (the user 2026-12-25: "make E =
 * Yes and Q = No in the reminder bubbles"; the keys themselves:
 * recomp_manual.c pad_final, while prompt_keys_question_up).
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "controls.h"
#include "prompt_keys.h"
#include "prompt_set.h"
#include "warp.h"               /* conker_LevelLoading */

extern int follow_cam_hint_up(void);    /* follow_cam.c */

#define MP_FLAG 0x007819D5u             /* u8: multiplayer */

/* The game's button pictures as a set's folder names them (scripts/make_prompt_pack.py ROWS). */
static const char *const k_a[] = { "C6BBCBD6733AA0EE_A_BUTT.png", NULL };
static const char *const k_b[] = { "1375621266E95999_B_BUTT.png", NULL };
static const char *const k_x[] = { "7769E76DF4A39526_X_BUTT.png", NULL };
static const char *const k_y[] = { "25A2CEF4D4D12F37_Y_BUTT.png", NULL };
static const char *const k_l[] = { "1F4C57215C3E1C5F_L_BUTT.png", "1EFD5CC62735D180_L_BUTT.png",
                                   "1950CFEF0520CD73_L_BUTT.png", "60972C3AB57BCABE_L_BUTT.png", NULL };
static const char *const k_r[] = { "D75F0DD10C3D18A2_R_BUTT.png", "813384DE4A84E174_R_BUTT.png", NULL };
static const char *const k_stick[] = { "27602D00CABA401F_joystick100.png", "99901ADC5F61CF4B_joystick101.png",
                                       "DA78C95B250DABA5_joystick102.png", "4564E86A6E18C201_joystick103.png",
                                       "B5B90EEB85F79143_joystick104.png", "B8CF123B7F1A9724_joystick105.png", NULL };
static const char *const k_hud_l[] = { "190993FBE8B23D29_trigger.png", "094E4D6C21EABB58_trigger.png",
                                       "D959B940422DA879_trigger.png", "9C9384C2BA8BC6FE_trigger.png", NULL };
static const char *const k_b_mp[] = { "5B8E543B6EEA4E09_B_MP.png", NULL };
static const char *const k_panel_x[] = { "49A60840DA2E809E_invSelectL.png", "3EE6A5B81CD18C26_invSelectMultiL.png", NULL };
static const char *const k_panel_y[] = { "BC075C2B35F019D0_invSelectR.png", "9ED21CE53A249576_invSelectMultiU.png", NULL };
static const char *const *const k_button[PROMPT_BUTTONS] = { k_a, k_b, k_x, k_y, k_l, k_r, k_stick };

/* Key names kept for the caller (controls_key_name's own buffers are few and shared). */
static char s_names[PROMPT_KEYS_MAX][16];
static int s_used;

/* What a picture in a line stands for. */
enum { M_NONE, M_CONTEXT, M_JUMP, M_CROUCH, M_ATTACK, M_WALK, M_DIVE, M_WEAPON, M_SKIP, M_MOUSE, M_MOVE,
       M_YES, M_NO };

/* The picture codes in a text after 0x001F3110 (conker-notes; docs/research/r2-swing-hud.md). */
#define ICON_A 0xFFA8u
#define ICON_B 0xFFA9u
#define ICON_L 0xFFAFu
#define ICON_R 0xFFB0u
#define ICON_TXT_STICK 0xFFB1u
#define ICON_X 0xFFBCu
#define ICON_Y 0xFFBDu
#define ICON_STICK 0xFFBEu
static const uint16_t k_code[PROMPT_BUTTONS] = { ICON_A, ICON_B, ICON_X, ICON_Y, ICON_L, ICON_R, ICON_TXT_STICK };

/* The trigger places (L, R) are not used for a key: the text draws their pictures about twice as big as the
 * face buttons' (a mouse there was twice the text's height, seen 2026-12-24). A loading tip's trigger or stick
 * becomes an A for the same reason (tip_text; the user 2026-12-25: "the same, normal size"). */
/* A line: its text key, and for each picture in it, in the text's order (the same in every language), what it
 * stands for and the button that shows it; a picture past the last is as the last. */
typedef struct {
    const char *key;
    int n;
    struct { uint8_t means, button; } pic[5];
} Line;
static const Line k_lines[] = {
    /* D1, D7, D13, D14: the context action */
    { "cutscene_W1_TRAINING_3_0", 1, { { M_CONTEXT, PROMPT_B } } },
    { "cutscene_W1_TRAINING_3_1", 1, { { M_CONTEXT, PROMPT_B } } },
    { "cutscene_THE_WINDMILL_22_1", 1, { { M_CONTEXT, PROMPT_B } } },
    { "cutscene_W3_HORROR_INTRO_2_0", 1, { { M_CONTEXT, PROMPT_B } } },
    { "cutscene_W2_OUTSIDE_MOLEHOLE_1_11", 1, { { M_CONTEXT, PROMPT_B } } },
    /* D2: how to skip a cutscene */
    { "cutscene_W1_TRAINING_7_1", 1, { { M_SKIP, PROMPT_A } } },
    /* D3, D4: crouch, jump (twice), then Yes / No */
    { "remember_helicopter_jump", 5, { { M_CROUCH, PROMPT_X }, { M_JUMP, PROMPT_A }, { M_JUMP, PROMPT_A },
                                       { M_YES, PROMPT_Y }, { M_NO, PROMPT_B } } },
    /* D5, D6: the weapon out / away, attack, then Yes / No */
    { "remember_frying_pan", 4, { { M_WEAPON, PROMPT_B }, { M_ATTACK, PROMPT_Y }, { M_YES, PROMPT_A },
                                  { M_NO, PROMPT_X } } },
    /* D11, D12: dive, move, turn, then Yes / No */
    { "remember_vitamins", 5, { { M_DIVE, PROMPT_B }, { M_MOVE, PROMPT_STICK }, { M_MOUSE, PROMPT_Y },
                                { M_YES, PROMPT_A }, { M_NO, PROMPT_X } } },
    /* D8, D9: read it again (two buttons), skip it; aim, fire */
    { "manual_instructions", 5, { { M_WALK, PROMPT_X }, { M_CONTEXT, PROMPT_B }, { M_CONTEXT, PROMPT_B },
                                  { M_MOUSE, PROMPT_STICK }, { M_ATTACK, PROMPT_Y } } },
    /* D10: aim, fire */
    { "manual_catapult", 2, { { M_MOUSE, PROMPT_STICK }, { M_ATTACK, PROMPT_Y } } },
};
#define LINES ((int)(sizeof k_lines / sizeof k_lines[0]))
#define FIRST_REMINDER 6                /* k_lines from here on are reminder bubbles */

#define RET_CUTSCENE 0x00055964u        /* 0x001F3110's callers */
#define RET_REMINDER 0x000E0AEBu
#define RET_TIP      0x002ABC34u        /* a loading screen's text (0x002AB9A0) */
#define REMINDER_ROW 0x0084A5C8u        /* the reminder table's row in use: +4 its wide key */
#define REMINDER_UP  0x007FCB44u        /* u8: a reminder bubble is up */
#define SCENE_ON     0x0076F0E0u        /* 1 while a scene plays */

static volatile LONG s_cut_next = -1;   /* the cutscene line just looked up (k_lines), -1 none of ours */
static volatile LONG s_line = -1;       /* the line that is up */
static volatile LONG s_tip;             /* 1 its text came, 2 the load was seen, 0 none */

static volatile LONG s_tip_a = -1;      /* the picture a tip's A stands for (PROMPT_L, PROMPT_R, PROMPT_STICK), -1 none */

static int wkey_is(uint32_t w, const char *s)
{
    if (!w)
        return 0;
    for (; *s; s++, w += 2)
        if (MEM16(w) != (uint8_t)*s)
            return 0;
    return MEM16(w) == 0;
}

static int line_of(uint32_t wkey, int from, int to)
{
    int i;
    for (i = from; i < to; i++)
        if (wkey_is(wkey, k_lines[i].key))
            return i;
    return -1;
}

void prompt_keys_cutscene(uint32_t key)
{
    InterlockedExchange(&s_cut_next, line_of(key, 0, FIRST_REMINDER));
}

/* The multiplayer row a loading tip's button stands for (U22-U27). */
static const char *tip_row(int button)
{
    switch (button) {
    case PROMPT_X:     return "mp_ability_wheel";
    case PROMPT_Y:     return "mp_weapon";
    case PROMPT_L:     return "mp_weapon_mode";
    case PROMPT_STICK: return "mp_zoom";
    case PROMPT_R:     return "mp_fire";
    case PROMPT_B:     return "mp_crouch";
    }
    return NULL;
}

/* A loading tip with a trigger or the stick, when the keys show: that picture's code becomes A's, which no tip uses,
 * and A shows its key, as big as the face buttons' keys. The tip is drawn once, right after this. */
static void tip_text(uint32_t text)
{
    uint32_t at = 0, t;
    int b = -1;

    for (t = text; t && MEM16(t); t += 2) {
        const uint16_t c = MEM16(t);
        if (c == ICON_A) {
            b = -1;
            break;
        }
        if (b < 0 && (c == ICON_L || c == ICON_R || c == ICON_STICK || c == ICON_TXT_STICK)) {
            b = c == ICON_L ? PROMPT_L : c == ICON_R ? PROMPT_R : PROMPT_STICK;
            at = t;
        }
    }
    InterlockedExchange(&s_tip_a, b);
    InterlockedExchange(&s_tip, 1);
    prompt_set_now();
    if (b >= 0 && prompt_keys_pictures()) {
        const uint16_t was = MEM16(at);
        for (t = at; MEM16(t); t += 2)
            if (MEM16(t) == was)
                MEM16(t) = ICON_A;
        fprintf(stderr, "[PROMPTS] a loading tip's %s shown as a key of the face buttons' size\n",
                b == PROMPT_L ? "left trigger" : b == PROMPT_R ? "right trigger" : "stick");
    }
}

/* The line's picture codes: the game's own (was) and one button per key (now). With a controller's pictures the game's
 * own codes have to stand in the text, or the bubble names the wrong buttons. Game thread. */
#define RW_MOST 12
static struct { uint32_t text; int line, n, keys; uint16_t was[RW_MOST], now[RW_MOST]; } s_rw;

/* What is drawn is the page's copy of the text (0x000DFD90: the bubble +8, one character for one, up to 0xBD): the page
 * laid out last, for a change of input while it is up. */
static uint32_t s_page, s_page_copy;

void prompt_keys_page(uint32_t text, uint32_t bubble)
{
    s_page = text;
    s_page_copy = bubble + 8u;
}

static int is_picture(uint16_t c)
{
    return c == ICON_A || c == ICON_B || c == ICON_X || c == ICON_Y || c == ICON_L || c == ICON_R || c == ICON_STICK
           || c == ICON_TXT_STICK;
}

/* Writes the codes for what is shown now; first = the text was just made (its codes may be the game's again). */
static void rewrite(uint32_t text, int at, int first)
{
    const Line *l = &k_lines[at];
    const int keys = prompt_keys_pictures();
    uint16_t c, found[RW_MOST];
    uint32_t t, place[RW_MOST];
    int i, n = 0, ours;

    for (t = text; (c = MEM16(t)) != 0 && n < RW_MOST; t += 2)
        if (is_picture(c)) {
            found[n] = c;
            place[n++] = t;
        }
    ours = s_rw.text == text && s_rw.line == at && s_rw.n == n;
    for (i = 0; ours && i < n; i++)
        ours = found[i] == (s_rw.keys ? s_rw.now[i] : s_rw.was[i]);
    if (!ours) {
        if (!first)
            return;                                     /* another text stands there now */
        s_rw.text = text;
        s_rw.line = at;
        s_rw.n = n;
        for (i = 0; i < n; i++) {
            const int b = l->pic[i < l->n ? i : l->n - 1].button;
            s_rw.was[i] = found[i];
            s_rw.now[i] = b == PROMPT_STICK && (found[i] == ICON_STICK || found[i] == ICON_TXT_STICK)
                              ? found[i] : k_code[b];   /* the stick stays the kind of stick it was */
        }
    }
    s_rw.keys = keys;
    for (i = 0; i < n; i++)
        MEM16(place[i]) = keys ? s_rw.now[i] : s_rw.was[i];
    if (!first && s_page >= text && s_page <= t)
        for (i = 0; (c = MEM16(s_page + 2u * (uint32_t)i)) != 0 && c != 0xBDu; i++)
            if (is_picture(MEM16(s_page_copy + 2u * (uint32_t)i)))
                MEM16(s_page_copy + 2u * (uint32_t)i) = c;
}

void prompt_keys_text(uint32_t ret, uint32_t text)
{
    int at = -1;
    uint32_t row;

    if (ret == RET_CUTSCENE) {
        at = (int)InterlockedExchange(&s_cut_next, -1);
        if (at < 0 && s_line >= 0 && s_line < FIRST_REMINDER)
            InterlockedExchange(&s_line, -1);           /* the scene's next line: ours is gone */
    } else if (ret == RET_TIP) {
        /* The loading screen draws its tip once, at once: its keys have to be the pictures before that, so the
         * set is switched from here and not at the next look. */
        tip_text(text);
        return;
    } else if (ret == RET_REMINDER) {
        row = MEM32(REMINDER_ROW);
        at = row ? line_of(MEM32(row + 4u), FIRST_REMINDER, LINES) : -1;
    }
    if (at < 0 || !text)
        return;
    /* One button per key the line names, by the picture's place in the text. */
    prompt_set_now();
    rewrite(text, at, 1);
    InterlockedExchange(&s_line, at);
}

/* The four Move rows as one picture: W A S D or the arrows as they are by default; else the forward key. */
static const char *move_keys(void)
{
    static const char *const rows[4] = { "story_move_forward", "story_move_left", "story_move_back", "story_move_right" };
    static const char *const wasd[4] = { "w", "a", "s", "d" }, *const arrows[4] = { "up", "left", "down", "right" };
    const char *k[4];
    int i, w = 1, a = 1;

    for (i = 0; i < 4; i++) {
        k[i] = prompt_keys_row(CONTROLS_STORY, rows[i]);
        w = w && k[i] && !strcmp(k[i], wasd[i]);
        a = a && k[i] && !strcmp(k[i], arrows[i]);
    }
    return w ? "wasd" : a ? "arrows" : k[0];
}

static const char *first_key(ControlKeys k)
{
    return controls_keys_count(k) ? controls_key_name(CONTROLS_INPUT(controls_keys_get(k, 0))) : NULL;
}

/* E = Yes, Q = No at a reminder's question (recomp_manual.c pad_final); RECOMP_YES_NO_KEYS=0: the keys that
 * answered before (Jump presses A, the context key B). */
static int yes_no_keys(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_YES_NO_KEYS");
        on = !(e && *e == '0');
    }
    return on;
}

int prompt_keys_question_up(void)
{
    uint32_t row;
    int at;

    if (MEM8(REMINDER_UP) && s_rw.text && s_line >= FIRST_REMINDER && s_rw.line == s_line
        && s_rw.keys != prompt_keys_pictures())
        rewrite(s_rw.text, s_rw.line, 0);               /* keyboard <-> controller while the bubble is up */
    if (!yes_no_keys() || !MEM8(REMINDER_UP) || !(row = MEM32(REMINDER_ROW)))
        return 0;
    at = line_of(MEM32(row + 4u), FIRST_REMINDER, LINES);
    return at >= 0 && k_lines[at].pic[k_lines[at].n - 1].means == M_NO;
}

static const char *means_key(int means)
{
    switch (means) {
    case M_CONTEXT: return first_key(controls_context_keys());
    case M_JUMP:    return prompt_keys_row(CONTROLS_STORY, "story_jump");
    case M_CROUCH:  return prompt_keys_row(CONTROLS_STORY, "story_crouch");
    case M_ATTACK:  return prompt_keys_row(CONTROLS_STORY, "story_attack");
    case M_WALK:    return prompt_keys_row(CONTROLS_STORY, "story_walk");
    case M_DIVE:    return prompt_keys_row(CONTROLS_STORY, "story_dive");
    case M_WEAPON:  /* Modern: the weapon is out while Aim is held; Classic: Weapon out / away */
        return controls_modern(NULL, NULL, NULL) ? prompt_keys_row(CONTROLS_STORY, "story_aim")
                                                 : prompt_keys_row(CONTROLS_STORY, "story_weapon");
    case M_SKIP:    return "space";             /* the cutscene keys are fixed (to-do 482) */
    case M_MOUSE:   return "mousemove";
    case M_MOVE:    return move_keys();
    case M_YES:     return yes_no_keys() ? "e" : prompt_keys_row(CONTROLS_STORY, "story_jump");
    case M_NO:      return yes_no_keys() ? "q" : first_key(controls_context_keys());
    }
    return NULL;
}

/* ---- the words round a key's picture (to-do 292 step 4) --------------------------------------------------------
 * The lines say "pull the ... trigger" and "the right (stick)"; with a key or the mouse in the picture's place the user
 * wants "press", "hold" and no stick (their wording, 2026-12-25: "Claude's suggestions stand, but for the frying pan",
 * whose line is theirs: "Hold [Mouse 2] to equip. Then, once equipped, press [Mouse 1] to swipe."). A few words are
 * swapped as the text is looked up, by its key; a rule whose words aren't in the text (another language, a changed
 * text) does nothing. Only the words: the voice says the original. {J} below = the game's {TXT_JOYSTICK}. The other
 * five languages' words are ours (in UTF-8 as octal escapes: MSVC reads this file in the PC's code page). RECOMP_PROMPT_WORDS=0 = as found. */
#define SCHEME_ANY     0
#define SCHEME_MODERN  1                /* the pan is out only while Aim is held; Classic's key does put it away */
typedef struct { const char *key; int scheme; const char *find, *put; } Reword;
static const Reword k_reword[] = {
    { "cutscene_W1_TRAINING_7_1", SCHEME_ANY, "pull the {L} trigger", "press {L}" },
    { "cutscene_W1_TRAINING_7_1", SCHEME_ANY, "sur la{PMARKER}g\303\242chette {L}", "sur{PMARKER}{L}" },
    { "cutscene_W1_TRAINING_7_1", SCHEME_ANY, "zieh einfach den Schalter {L}", "dr\303\274ck einfach {L}" },
    { "cutscene_W1_TRAINING_7_1", SCHEME_ANY, "il grilletto {L}", "{L}" },
    { "cutscene_W1_TRAINING_7_1", SCHEME_ANY, "el disparador {L}", "{L}" },
    { "cutscene_W1_TRAINING_7_1", SCHEME_ANY, "\343\202\222\345\274\225\343\201\217", "\343\202\222\346\212\274\343\201\231" },

    { "remember_helicopter_jump", SCHEME_ANY, "Pull {R}", "Hold {R}" },
    { "remember_helicopter_jump", SCHEME_ANY, "Appuyer sur {R}", "Maintenir {R}" },
    { "remember_helicopter_jump", SCHEME_ANY, "{R} ziehen", "{R} gedr\303\274ckt halten" },
    { "remember_helicopter_jump", SCHEME_ANY, "Premi {R}", "Tieni premuto {R}" },
    { "remember_helicopter_jump", SCHEME_ANY, "Presiona {R}", "Mant\303\251n {R}" },
    { "remember_helicopter_jump", SCHEME_ANY, "\343\202\222\345\274\225\343\201\204\343\201\246", "\343\202\222\346\212\274\343\201\227\343\201\244\343\201\245\343\201\221\343\201\246" },

    { "remember_frying_pan", SCHEME_MODERN, "Press {B}", "Hold {B}" },
    { "remember_frying_pan", SCHEME_MODERN, " and put away", "" },
    { "remember_frying_pan", SCHEME_ANY, "pull {R}", "press {R}" },
    { "remember_frying_pan", SCHEME_MODERN, "Appuie sur {B}", "Maintiens {B}" },
    { "remember_frying_pan", SCHEME_MODERN, " et ranger ton barda", "" },
    { "remember_frying_pan", SCHEME_MODERN, "{B} dr\303\274cken", "{B} gedr\303\274ckt halten" },
    { "remember_frying_pan", SCHEME_MODERN, " oder wegzustecken", "" },
    { "remember_frying_pan", SCHEME_ANY, "{R} ziehen", "{R} dr\303\274cken" },
    { "remember_frying_pan", SCHEME_MODERN, "Premi {B}", "Tieni premuto {B}" },
    { "remember_frying_pan", SCHEME_MODERN, "Presiona {B}", "Mant\303\251n {B}" },
    { "remember_frying_pan", SCHEME_MODERN, " y prepararte", "" },
    { "remember_frying_pan", SCHEME_MODERN, "\343\202\222\346\212\274\343\201\227\343\201\246...", "\343\202\222\346\212\274\343\201\227\343\201\244\343\201\245\343\201\221\343\201\246..." },

    { "manual_instructions", SCHEME_ANY, "pull {L}", "hold {L}" },
    { "manual_instructions", SCHEME_ANY, "appuie sur {L} et sur {B}", "maintiens {L} et appuie sur {B}" },
    { "manual_instructions", SCHEME_ANY, "{L} ziehen", "{L} halten" },
    { "manual_instructions", SCHEME_ANY, "premi il grilletto {L} e contemporaneamente",
      "tieni premuto {L} e premi contemporaneamente" },
    { "manual_instructions", SCHEME_ANY, "tira de {L}", "mant\303\251n {L}" },
    { "manual_instructions", SCHEME_ANY, "\343\202\222\345\274\225\343\201\204\343\201\246", "\343\202\222\346\212\274\343\201\227\343\201\252\343\201\214\343\202\211" },
    /* the slingshot's sentence, in both of the manual's texts */
    { "manual_", SCHEME_ANY, "the right {J}", "the {J}" },
    { "manual_", SCHEME_ANY, "le {J} droit", "la {J}" },
    { "manual_", SCHEME_ANY, "dem rechten {J}", "der {J}" },
    { "manual_", SCHEME_ANY, "la {J} destra", "il {J}" },
    { "manual_", SCHEME_ANY, "el {J} derecho", "el {J}" },
    { "manual_", SCHEME_ANY, "el derecho {J}", "el {J}" },
    { "manual_", SCHEME_ANY, "\345\217\263\343\201\256\343\200\200{J}", "{J}" },

    { "remember_vitamins", SCHEME_ANY, "the left {J}", "{J}" },
    { "remember_vitamins", SCHEME_ANY, "the right {J}", "the {J}" },
    { "remember_vitamins", SCHEME_ANY, "le {J} gauche", "{J}" },
    { "remember_vitamins", SCHEME_ANY, "le {J} droit", "la {J}" },
    { "remember_vitamins", SCHEME_ANY, "dem linken {J}", "{J}" },
    { "remember_vitamins", SCHEME_ANY, "dem rechten {J}", "der {J}" },
    { "remember_vitamins", SCHEME_ANY, "tieni premuta la {J} sinistra", "usa {J}" },
    { "remember_vitamins", SCHEME_ANY, "la {J} destra", "il {J}" },
    { "remember_vitamins", SCHEME_ANY, "el {J} izquierdo", "{J}" },
    { "remember_vitamins", SCHEME_ANY, "el {J} derecho", "el {J}" },
    { "remember_vitamins", SCHEME_ANY, "\345\267\246\343\201\256\343\200\200{J}", "{J}" },
    { "remember_vitamins", SCHEME_ANY, "\345\217\263\343\201\256\343\200\200{J}", "{J}" },
};
#define WORDS_CHARS 1200                /* the longest line has about 520 */

/* UTF-8 to wide, {J} written out; the length, 0 = too long. */
static int words_wide(const char *s, uint16_t *out, int max)
{
    static const char joy[] = "{TXT_JOYSTICK}";
    int n = 0, i;

    while (*s && n + (int)sizeof joy < max) {
        const unsigned char c = (unsigned char)*s;
        if (!strncmp(s, "{J}", 3)) {
            for (i = 0; joy[i]; i++)
                out[n++] = (uint8_t)joy[i];
            s += 3;
        } else if (c < 0x80) {
            out[n++] = c;
            s++;
        } else if (c < 0xE0) {
            out[n++] = (uint16_t)((c & 0x1Fu) << 6 | ((unsigned char)s[1] & 0x3Fu));
            s += 2;
        } else {
            out[n++] = (uint16_t)((c & 0x0Fu) << 12 | ((unsigned char)s[1] & 0x3Fu) << 6 | ((unsigned char)s[2] & 0x3Fu));
            s += 3;
        }
    }
    out[n] = 0;
    return *s ? 0 : n;
}

static int key_starts(uint32_t w, const char *s)
{
    for (; *s; s++, w += 2)
        if (MEM16(w) != (uint8_t)*s)
            return 0;
    return 1;
}

extern uint32_t mp_prompt_key_guest_alloc(uint32_t bytes);

uint32_t prompt_keys_reword(uint32_t wkey, uint32_t text)
{
    static uint32_t bufs[2];            /* guest: a cutscene's line, a reminder's */
    static uint16_t t[WORDS_CHARS + 64];
    static int on = -1;
    uint16_t find[80], put[80];
    int i, k, n, nf, np, changed = 0, rem;

    if (on < 0) {
        const char *e = getenv("RECOMP_PROMPT_WORDS");
        on = !(e && *e == '0');
    }
    if (!on || wkey < 0x00010000u || wkey >= 0x84000000u || text < 0x00010000u || text >= 0x84000000u)
        return 0;
    /* asked at every text lookup: only these lines go on */
    if (MEM16(wkey) != 'c' && MEM16(wkey) != 'r' && MEM16(wkey) != 'm')
        return 0;
    if (!key_starts(wkey, "remember_") && !key_starts(wkey, "manual_") && !wkey_is(wkey, "cutscene_W1_TRAINING_7_1"))
        return 0;
    prompt_set_now();
    if (!prompt_keys_pictures())
        return 0;
    for (n = 0; n < WORDS_CHARS && MEM16(text + 2u * (uint32_t)n); n++)
        t[n] = MEM16(text + 2u * (uint32_t)n);
    if (n >= WORDS_CHARS)
        return 0;
    t[n] = 0;
    for (k = 0; k < (int)(sizeof k_reword / sizeof k_reword[0]); k++) {
        const Reword *r = &k_reword[k];
        if (!key_starts(wkey, r->key) || (r->scheme == SCHEME_MODERN && !controls_modern(NULL, NULL, NULL)))
            continue;
        nf = words_wide(r->find, find, 80);
        np = words_wide(r->put, put, 80);
        for (i = 0; nf && i + nf <= n; i++)
            if (!memcmp(t + i, find, (size_t)nf * 2u))
                break;
        if (!nf || i + nf > n || n - nf + np > WORDS_CHARS)
            continue;
        memmove(t + i + np, t + i + nf, (size_t)(n - i - nf + 1) * 2u);
        memcpy(t + i, put, (size_t)np * 2u);
        n += np - nf;
        changed++;
    }
    if (!changed)
        return 0;
    rem = MEM16(wkey) != 'c';
    if (!bufs[rem] && !(bufs[rem] = mp_prompt_key_guest_alloc(2u * WORDS_CHARS + 8u)))
        return 0;
    for (i = 0; i <= n; i++)
        MEM16(bufs[rem] + 2u * (uint32_t)i) = t[i];
    fprintf(stderr, "[PROMPTS] %d of a line's words changed for the keys\n", changed);
    return bufs[rem];
}

/* A multiplayer loading tip is up: from its text (prompt_keys_text) until the load it belongs to is over. */

static int tip_up(void)
{
    const LONG t = s_tip;

    if (!t)
        return 0;
    if (conker_LevelLoading()) {
        if (t == 1)
            InterlockedCompareExchange(&s_tip, 2, 1);
        return 1;
    }
    if (t == 2) {
        InterlockedCompareExchange(&s_tip, 0, 2);
        return 0;
    }
    return 1;
}

/* The line that is up (k_lines), -1 none. */
static int line_up(void)
{
    const int at = (int)s_line;

    if (at < 0)
        return -1;
    if (at >= FIRST_REMINDER ? !MEM8(REMINDER_UP) : MEM32(SCENE_ON) != 1u) {
        InterlockedCompareExchange(&s_line, -1, at);
        return -1;
    }
    return at;
}

static const char *keep(const char *name)
{
    char *to;

    if (!name || !*name || s_used >= PROMPT_KEYS_MAX)
        return NULL;
    to = s_names[s_used++];
    snprintf(to, sizeof s_names[0], "%s", name);
    return to;
}

static void put(PromptKey *out, int max, int *n, const char *const *files, const char *key)
{
    if (!key || !*key)
        return;
    for (; *files && *n < max; files++) {
        out[*n].file = *files;
        out[*n].key = key;
        (*n)++;
    }
}

const char *prompt_keys_row(int set, const char *row)
{
    static char name[4][16];
    static int slot;
    int i, n = controls_count(set);

    for (i = 0; i < n; i++) {
        const ControlAction *a = controls_action(set, i);
        if (a && a->key && !strcmp(a->key, row)) {
            const ControlKeys k = controls_keys(set, i);
            char *to;
            if (!controls_keys_count(k))
                return NULL;
            to = name[slot++ & 3];
            snprintf(to, sizeof name[0], "%s", controls_key_name(CONTROLS_INPUT(controls_keys_get(k, 0))));
            return *to ? to : NULL;
        }
    }
    return NULL;
}

static volatile LONG s_pictures;       /* the Keyboard set is what shows (prompt_set.c says) */

void prompt_keys_showing(int on)
{
    InterlockedExchange(&s_pictures, on != 0);
}

int prompt_keys_pictures(void)
{
    return (int)s_pictures;
}

int prompt_keys_now(PromptKey *out, int max)
{
    int n = 0, i, line;

    s_used = 0;
    line = line_up();
    if (line >= 0) {
        const Line *l = &k_lines[line];
        for (i = 0; i < l->n; i++) {
            int j, seen = 0;
            for (j = 0; j < i; j++)
                seen = seen || l->pic[j].button == l->pic[i].button;
            if (!seen)
                put(out, max, &n, k_button[l->pic[i].button], keep(means_key(l->pic[i].means)));
        }
    } else if (follow_cam_hint_up()) {      /* our spectator cam's hint (U20): previous / next, respawn, class */
        put(out, max, &n, k_b, "left");
        put(out, max, &n, k_x, "right");
        put(out, max, &n, k_a, "e");
        put(out, max, &n, k_y, "c");
    } else if (controls_mode() == CONTROLS_PAUSE) {
        put(out, max, &n, k_a, "q");
        put(out, max, &n, k_b, "esc");
        put(out, max, &n, k_y, "o");
        put(out, max, &n, k_x, "x");
    } else if (tip_up()) {
        for (i = PROMPT_B; i < PROMPT_BUTTONS; i++)
            put(out, max, &n, k_button[i], keep(prompt_keys_row(CONTROLS_MP, tip_row(i))));
        if (s_tip_a >= 0)
            put(out, max, &n, k_a, keep(prompt_keys_row(CONTROLS_MP, tip_row((int)s_tip_a))));
    }
    if (MEM8(MP_FLAG)) {
        put(out, max, &n, k_hud_l, keep(prompt_keys_row(CONTROLS_MP, "mp_weapon_mode")));
        /* the weapon panel's X (abilities, U16) and Y (weapons, U17): prompt_set.c lays these on the panels */
        put(out, max, &n, k_panel_x, keep(prompt_keys_row(CONTROLS_MP, "mp_ability")));
        put(out, max, &n, k_panel_y, keep(prompt_keys_row(CONTROLS_MP, "mp_weapon")));
        /* the ability's badge once more, on top of the ability's icon (mp_badge_top.c) */
        put(out, max, &n, k_b_mp, keep(prompt_keys_row(CONTROLS_MP, "mp_ability")));
    }
    return n;
}
