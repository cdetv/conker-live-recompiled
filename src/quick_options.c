/* Quick Options in the multiplayer pause (to-do 376; quick_options.h): the game side.
 *
 * The user (2026-12-05 night): "There is a "Controller" option in the pause menu that only allows you to change
 * whether or not the controller aim is inverted. Can we change this menu option to instead read "Quick Options"
 * and contain the following options - Invert Aim - Aim Sensitivity - Kill List Size - Name Tag Size - Vibration -
 * All Options". Their answers: Aim Sensitivity is the pausing player's device's, Vibration the profile's own (the
 * game's setting, as its Invert Aim), All Options the multiplayer Options set. After their look (2026-12-06): "I want
 * pause screen quick options to be on the games own menu, and only open the full screen otions menu for the
 * full/advanced options" (the first build was a page of ours over the pause).
 *
 * The multiplayer pause (0x001F77C0) opens its Controller page with the cursor's 0x100 bit: a two-row list
 * (Inverted / Normal, items 0x0075DFCC, drawn from 0x001F8B33) whose row is the setting: each frame it reads the
 * profile's "normal look" byte, flips it on up / down (the pad word's 1 / 2, or the stick past 30), writes it back
 * and draws the list; A or B (0x300) leave the page and save the profile (its vtable +0x10, then +8). Ours: while
 * that page is open, its list is our six rows, drawn by the game's own Configure machinery (0x00245E80, as the
 * Options pages, mp_options_menu.c) into the pause's cylinder: Invert Aim and Vibration checkboxes (the pausing
 * player's profile bytes +0x11B5 / +0x11B6; the look byte is put back after the game's page wrote its own), Aim
 * Sensitivity, Kill List Size and Name Tag Size pickers (the overlay side applies and reads them:
 * quick_options_page.cpp), All Options (the Advanced menu's multiplayer set, our full-screen pages). The pad word's
 * up / down / left / right / A are ours (taken out before the game's page sees them); B stays the game's: it leaves
 * the page and saves the profile with our bytes in it. The stick is read from the player's input record (+0x10 x,
 * +0x14 y, ints -63..63) with the game's 30 threshold; held, it repeats. Values change with left / right (pad, keys, the mouse's ◄ ►), not
 * the triggers (the user's note on the Options pages), and the triggers' pictures are not drawn.
 * RECOMP_QUICK_OPTIONS=0: the game's Controller page.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "advanced_menu.h"
#include "aim_assist.h"
#include "controls.h"
#include "game_page.h"
#include "quick_options.h"
#include "quick_options_page.h"
#include "ui_text.h"
#include "votes.h"

#define PAUSE_PLAYER  0x00776558u       /* u8: the local player who paused */
#define PROFILES      0x00862CD0u       /* the local players' profile objects */
#define PROF_LOOK     0x11B5u           /* "normal look": 0 = Invert Aim */
#define PROF_VIB      0x11B6u           /* vibration: 1 = on */
#define PAUSE_CURSOR  0x00849874u
#define PAD_WORD      0x007761F0u       /* the pause's pad word (the input record's presses, +8) */
#define SUB_CONTROLLER 0x100u           /* the cursor's bit while the Controller page is open */
#define PAD_UP        0x1u
#define PAD_DOWN      0x2u
#define PAD_LEFT      0x4u
#define PAD_RIGHT     0x8u
#define PAD_A         0x100u
#define PAD_B         0x200u
#define TRIG_LT       0x4000u           /* the input records' presses: LT, RT */
#define TRIG_RT       0x8000u
#define STICK_MIN     30                /* the pause's own threshold */
#define GAME_LANGUAGE 0x007FA1DCu
#define VT_PICKER     0x005FA124u
#define VT_BUTTON     0x005FA188u
#define CB_ALWAYS     0x001E32A0u       /* mov al,1; ret */
#define CB_NEVER      0x0037DE00u       /* xor al,al; ret: a greyed row (mp_options_menu.c's) */
#define REFS          0x10000000u
#define SND_MOVE      0xCu              /* the pause's own sounds (0x002431E0): a move, a choice */
#define SND_CHOOSE    0xBu
#define REPEAT_FIRST  420u              /* ms held before a held direction repeats */
#define REPEAT_UD     160u
#define REPEAT_LR     90u

/* Our block (the game's allocator). */
#define WORD_UNITS    64u
#define OFF_VEC       0u                /* the rows' vector (16) */
#define OFF_ROW       16u               /* the row being pushed (16) */
#define OFF_CUR       32u               /* the cursor (int) */
#define OFF_VALUES    48u               /* a byte per row */
#define OFF_OBJS      64u               /* 0x20 per row */
#define OFF_KEYS      (OFF_OBJS + 0x20u * QO_ROWS)    /* 24 wide characters per key */
#define OFF_WORDS     (OFF_KEYS + 48u * QO_ROWS)      /* the labels, then the values */
#define BLOCK         (OFF_WORDS + 2u * WORD_UNITS * 2u * QO_ROWS)

static const char *const k_label[QO_ROWS] = {
    N_("Invert Aim"), N_("Aim Sensitivity"), N_("Aim Assist"), N_("Kill List Size"), N_("Name Tag Size"),
    N_("Vibration"),
    N_("Vote to Skip This Map"),        /* to-do 430: a button */
    N_("Vote to Kick"),                 /* to-do 430: a player's name, left / right; A asks for the vote */
    N_("All Options"),
};
static const int k_sizes[6] = { 0, 50, 75, 100, 125, 150 };

static uint32_t s_block;
static volatile LONG s_beat;            /* GetTickCount of the last frame the rows were drawn */
static volatile LONG s_player;
static int s_active;                    /* the Controller page is open and ours (since its first frame) */
static int s_cursor;
static int s_look = -1;                 /* the look byte we keep (the game's page writes its own each frame) */
static uint32_t s_in;                   /* this frame's presses, taken from the pad word */
static unsigned s_sent;                 /* steps posted to the overlay side */
static int s_aim_count = 56;
static int s_val[QO_ROWS];
static char s_aim_words[24];
static int s_lang = -1;
static int s_stick_x, s_stick_y;        /* last frame's stick direction (-1, 0, 1) */
static int s_stick_fresh;               /* take the stick's direction as it is (no step) */
static DWORD s_held_since, s_held_next;
static uint32_t s_held_dir;
static DWORD s_page_seen_at;            /* All Options' page last seen up */
static int s_all_owed;

/* ---- the votes' rows (to-do 430) ---- */
static VoteTarget s_target[15];         /* the players a vote could put out */
static int s_ntarget, s_targeted;       /* ... and the one the row shows */

static void votes_read(void)
{
    const uint32_t was = s_targeted < s_ntarget ? s_target[s_targeted].id : 0u;
    int i;
    s_ntarget = votes_can_ask(VOTE_KICK) ? votes_targets(s_target, 15) : 0;
    s_targeted = 0;
    for (i = 0; i < s_ntarget; i++)
        if (s_target[i].id == was)
            s_targeted = i;             /* the same player, though another left */
}

static int row_on(int i)
{
    if (i == QO_VSKIP)
        return votes_can_ask(VOTE_SKIP);
    if (i == QO_VKICK)
        return s_ntarget > 0;
    return 1;
}

int quick_options_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_QUICK_OPTIONS");
        on = !(e && *e == '0');
        fprintf(stderr, "[QUICKOPT] the multiplayer pause's %s\n",
                on ? "Quick Options (in place of Controller)" : "Controller page (RECOMP_QUICK_OPTIONS=0)");
    }
    return on && advanced_menu_ok();
}

static int guest_ok(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u;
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

extern void sub_0024EDF0(void);         /* malloc (cdecl size) */
extern void sub_00244870(void);         /* a Configure row into the vector (esi = the vector, ecx = the row) */
extern void sub_00245E80(void);         /* the Configure list's draw and input */
extern void sub_002431E0(void);         /* the menus' sound (eax = which) */
extern void sub_0004E000(void);         /* a local player's input record (eax = the player) */

static uint32_t block(void)
{
    Regs r;
    uint32_t i, k;
    if (s_block)
        return s_block;
    regs_save(&r);
    push(BLOCK);
    push(0);
    sub_0024EDF0();
    s_block = guest_ok(g_eax) ? g_eax : 0;
    regs_restore(&r);
    if (!s_block)
        return 0;
    memset((void *)XBOX_PTR(s_block), 0, BLOCK);
    for (k = 0; k < QO_ROWS; k++) {     /* L"RECOMP_QO_nn": keys no game text has */
        char key[24];
        snprintf(key, sizeof key, "RECOMP_QO_%02u", k);
        for (i = 0; key[i]; i++)
            MEM16(s_block + OFF_KEYS + 48u * k + 2u * i) = (uint16_t)key[i];
    }
    fprintf(stderr, "[QUICKOPT] our block %08X (%u bytes)\n", s_block, BLOCK);
    return s_block;
}

static uint32_t key_at(uint32_t k)
{
    return s_block + OFF_KEYS + 48u * k;
}

static uint32_t word_at(int w)
{
    return s_block + OFF_WORDS + 2u * WORD_UNITS * (uint32_t)w;
}

static void put_wide(uint32_t dst, const char *s, uint32_t max)
{
    const unsigned char *p = (const unsigned char *)s;
    uint32_t n = 0;
    while (*p && n + 1 < max) {
        unsigned c = *p++, more = 0;
        if (c >= 0xF0) { c &= 0x07; more = 3; }
        else if (c >= 0xE0) { c &= 0x0F; more = 2; }
        else if (c >= 0xC0) { c &= 0x1F; more = 1; }
        for (; more && (*p & 0xC0) == 0x80; more--)
            c = (c << 6) | (*p++ & 0x3Fu);
        MEM16(dst + 2u * n++) = (uint16_t)(c > 0xFFFF ? '?' : c);
    }
    MEM16(dst + 2u * n) = 0;
}

static const char *lang_code(void)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    const uint32_t lang = MEM32(GAME_LANGUAGE);
    return lang < 7 ? codes[lang] : "";
}

static void sound(uint32_t which)
{
    Regs r;
    regs_save(&r);
    g_eax = which;
    push(0);                            /* return address, popped by the callee */
    sub_002431E0();
    regs_restore(&r);
}

static uint32_t input_record(uint32_t player)
{
    Regs r;
    uint32_t rec;
    regs_save(&r);
    g_eax = player;
    push(0);
    sub_0004E000();
    rec = g_eax;
    regs_restore(&r);
    return guest_ok(rec) ? rec : 0;
}

static uint32_t profile(void)
{
    const uint32_t p = MEM8(PAUSE_PLAYER);
    const uint32_t prof = p < 2u ? MEM32(PROFILES + 4u * p) : 0u;
    return guest_ok(prof) ? prof : 0;
}

/* ---- input ------------------------------------------------------------------------------------- */

/* The pause read its pad word (0x001F7F31): up / down / left / right / A are ours while the rows are up (the
 * game's page would flip Invert Aim on up / down and leave on A); B stays the game's. */
void quick_options_pause_input(void)
{
    const uint32_t cur = MEM32(PAUSE_CURSOR), w = MEM32(PAD_WORD);
    const uint32_t ours = PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT | PAD_A;
    if (!quick_options_on() || !(cur & SUB_CONTROLLER)) {
        if (s_active)
            fprintf(stderr, "[QUICKOPT] the rows closed (the game left its Controller page)\n");
        s_active = 0;
        s_in = 0;
        return;
    }
    if (game_page_up() || GetTickCount() - s_page_seen_at < 300u) {
        MEM32(PAD_WORD) = w & ~(ours | PAD_B);  /* All Options' page has the keys (and its closing Back) */
        s_in = 0;
        return;
    }
    s_in |= w & ours;
    MEM32(PAD_WORD) = w & ~ours;
}

/* The stick and held directions: one step on the way past the threshold, then repeats while held. */
static uint32_t stick_and_repeat(uint32_t rec)
{
    uint32_t out = 0, held = 0;
    const DWORD now = GetTickCount();
    int x = 0, y = 0;
    if (rec) {
        /* the left stick as ints, -63..63 (seen 2026-12-06: +0x10 x, +0x14 y, up +; floats at +0x20 / +0x24); the
         * record's +0 is not the held buttons here (0x101 all along), so the d-pad steps on its presses only */
        const int sx = (int)MEM32(rec + 0x10u), sy = (int)MEM32(rec + 0x14u);
        x = sx > STICK_MIN ? 1 : sx < -STICK_MIN ? -1 : 0;
        y = sy > STICK_MIN ? 1 : sy < -STICK_MIN ? -1 : 0;
        if (s_stick_fresh) {            /* the rows' first frame: a stick still held from the pause's list */
            s_stick_fresh = 0;
            s_stick_x = x;
            s_stick_y = y;
        }
        if (y > 0 && s_stick_y <= 0) out |= PAD_UP;
        if (y < 0 && s_stick_y >= 0) out |= PAD_DOWN;
        if (x < 0 && s_stick_x >= 0) out |= PAD_LEFT;
        if (x > 0 && s_stick_x <= 0) out |= PAD_RIGHT;
        held = (y > 0 ? PAD_UP : y < 0 ? PAD_DOWN : 0) | (x < 0 ? PAD_LEFT : x > 0 ? PAD_RIGHT : 0);
    }
    s_stick_x = x;
    s_stick_y = y;
    held &= (held & (PAD_LEFT | PAD_RIGHT)) ? (PAD_LEFT | PAD_RIGHT) : (PAD_UP | PAD_DOWN);  /* one way */
    if (!held || held != s_held_dir) {
        s_held_dir = held;
        s_held_since = now;
        s_held_next = now + REPEAT_FIRST;
    } else if ((LONG)(now - s_held_next) >= 0) {
        out |= held;
        s_held_next = now + (held & (PAD_LEFT | PAD_RIGHT) ? REPEAT_LR : REPEAT_UD);
    }
    return out;
}

static int step_picker(int row, int d)
{
    const int count = row == QO_AIM ? s_aim_count : 6;
    const int v = s_val[row] + d;
    if (v < 0 || v >= count)
        return 0;                       /* the ends: no wrap, as F2's choices */
    s_val[row] = v;
    qo_post(row, d, ++s_sent);
    if (row == QO_AIM)
        s_aim_words[0] = 0;             /* the overlay's words when it has the step */
    return 1;
}

static void act(uint32_t bits, uint32_t prof)
{
    int changed = 0;
    const int d = bits & PAD_LEFT ? -1 : bits & PAD_RIGHT ? 1 : 0;
    if (bits & PAD_UP) {
        do
            s_cursor = (s_cursor + QO_ROWS - 1) % QO_ROWS;
        while (!row_on(s_cursor));
        sound(SND_MOVE);
        return;
    }
    if (bits & PAD_DOWN) {
        do
            s_cursor = (s_cursor + 1) % QO_ROWS;
        while (!row_on(s_cursor));
        sound(SND_MOVE);
        return;
    }
    if (!d && !(bits & PAD_A))
        return;
    switch (s_cursor) {
    case QO_INVERT:
        if (prof && s_look >= 0) {
            s_look = s_look ? 0 : 1;
            changed = 1;
            fprintf(stderr, "[QUICKOPT] player %u: Invert Aim %s\n", MEM8(PAUSE_PLAYER), s_look ? "off" : "on");
        }
        break;
    case QO_VIB:
        if (prof) {
            MEM8(prof + PROF_VIB) = MEM8(prof + PROF_VIB) ? 0 : 1;
            changed = 1;
            fprintf(stderr, "[QUICKOPT] player %u: Vibration %s\n", MEM8(PAUSE_PLAYER),
                    MEM8(prof + PROF_VIB) ? "on" : "off");
        }
        break;
    case QO_ASSIST: {                   /* to-do 378: the pausing player's device's value; greyed under a host's Off */
        const int p = (int)MEM8(PAUSE_PLAYER), kbm = controls_player_kbm(p);
        int host_off = 0, saved = 0, v;
        aim_assist_state(p, &host_off);
        v = aim_assist_player_value(p, kbm, &saved);
        if (!host_off && saved && aim_assist_player_set(p, kbm, !v) >= 0) {
            changed = 1;
            fprintf(stderr, "[QUICKOPT] player %d: Aim Assist (%s) %s\n", p, kbm ? "keyboard and mouse" : "controller",
                    v ? "off" : "on");
        }
        break;
    }
    case QO_AIM:
    case QO_KILLS:
    case QO_TAGS:
        if (d)
            changed = step_picker(s_cursor, d);
        break;
    case QO_VSKIP:                      /* to-do 430 */
        if (bits & PAD_A) {
            votes_ask(VOTE_SKIP, 0);
            sound(SND_CHOOSE);
        }
        break;
    case QO_VKICK:                      /* to-do 430 */
        if (s_ntarget && d && s_targeted + d >= 0 && s_targeted + d < s_ntarget) {
            s_targeted += d;
            changed = 1;
        } else if (s_ntarget && (bits & PAD_A)) {
            votes_ask(VOTE_KICK, s_target[s_targeted].id);      /* (how it goes: votes_draw.cpp's line) */
            sound(SND_CHOOSE);
        }
        break;
    case QO_ALL:
        if (bits & PAD_A) {
            s_all_owed = 1;
            sound(SND_CHOOSE);
            fprintf(stderr, "[QUICKOPT] All Options\n");
        }
        return;
    }
    if (changed)
        sound(SND_MOVE);
}

/* ---- the rows ---------------------------------------------------------------------------------- */

static void value_words(void)
{
    QoSnap sn;
    char b[32];
    int i;
    memset(&sn, 0, sizeof sn);
    if (qo_snapshot(&sn) && sn.done == s_sent) {    /* the overlay has every step we posted */
        s_aim_count = sn.aim_count > 0 && sn.aim_count < 256 ? sn.aim_count : 56;
        s_val[QO_AIM] = sn.aim_idx;
        s_val[QO_KILLS] = sn.kills;
        s_val[QO_TAGS] = sn.tags;
        snprintf(s_aim_words, sizeof s_aim_words, "%s", sn.aim_words);
    }
    if (s_aim_words[0])
        put_wide(word_at(QO_ROWS + QO_AIM), s_aim_words, WORD_UNITS);
    else {
        const float lo = sn.mouse ? 10.0f : 25.0f;
        snprintf(b, sizeof b, "%.0f %%", (double)(lo + 5.0f * (float)s_val[QO_AIM]));
        put_wide(word_at(QO_ROWS + QO_AIM), b, WORD_UNITS);
    }
    for (i = QO_KILLS; i <= QO_TAGS; i++) {
        const int v = s_val[i] >= 0 && s_val[i] < 6 ? k_sizes[s_val[i]] : 100;
        if (v)
            snprintf(b, sizeof b, "%d %%", v);
        put_wide(word_at(QO_ROWS + i), v ? b : ui_text_in(lang_code(), "Off"), WORD_UNITS);
    }
}

/* Aim Assist (to-do 378): the pausing player's value for the device they use now; Off and greyed (*host_off) in a
 * game whose host does not allow it (the user 2026-12-06: "After Aim Sensitivity, greyed"). */
static int assist_shown(int *host_off)
{
    const int p = (int)MEM8(PAUSE_PLAYER);
    int off = 0;
    aim_assist_state(p, &off);
    if (host_off)
        *host_off = off;
    return !off && aim_assist_player_value(p, controls_player_kbm(p), NULL);
}

/* Invert Aim, Aim Assist and Vibration: On / Off as the pickers' words (the checkbox's pictures are the front end's,
 * not loaded in a match: a white square there). */
static void switch_words(uint32_t prof)
{
    const int inv = prof && s_look == 0, vib = prof && MEM8(prof + PROF_VIB) != 0, aa = assist_shown(NULL);
    put_wide(word_at(QO_ROWS + QO_INVERT), ui_text_in(lang_code(), inv ? "On" : "Off"), WORD_UNITS);
    put_wide(word_at(QO_ROWS + QO_ASSIST), ui_text_in(lang_code(), aa ? "On" : "Off"), WORD_UNITS);
    put_wide(word_at(QO_ROWS + QO_VIB), ui_text_in(lang_code(), vib ? "On" : "Off"), WORD_UNITS);
}

static void draw(uint32_t prof)
{
    const uint32_t b = s_block, vec = b + OFF_VEC, row = b + OFF_ROW, cur = b + OFF_CUR;
    uint32_t rec[2] = { 0, 0 }, keep[2] = { 0, 0 };
    Regs r;
    int i, k, host_off = 0;
    const int aa = assist_shown(&host_off);
    if ((int)MEM32(GAME_LANGUAGE) != s_lang) {
        s_lang = (int)MEM32(GAME_LANGUAGE);
        for (i = 0; i < QO_ROWS; i++)
            put_wide(word_at(i), ui_text_in(lang_code(), k_label[i]), WORD_UNITS);
    }
    value_words();
    switch_words(prof);
    put_wide(word_at(QO_ROWS + QO_VKICK), s_ntarget ? s_target[s_targeted].name : "", WORD_UNITS);
    MEM8(b + OFF_VALUES + QO_VKICK) = (uint8_t)s_targeted;
    MEM8(b + OFF_VALUES + QO_INVERT) = (uint8_t)(prof && s_look == 0);
    MEM8(b + OFF_VALUES + QO_VIB) = (uint8_t)(prof && MEM8(prof + PROF_VIB) != 0);
    MEM8(b + OFF_VALUES + QO_ASSIST) = (uint8_t)aa;
    MEM8(b + OFF_VALUES + QO_AIM) = (uint8_t)s_val[QO_AIM];
    MEM8(b + OFF_VALUES + QO_KILLS) = (uint8_t)s_val[QO_KILLS];
    MEM8(b + OFF_VALUES + QO_TAGS) = (uint8_t)s_val[QO_TAGS];
    MEM32(vec + 8u) = MEM32(vec + 4u);  /* the vector emptied (its storage kept), then this frame's rows */
    for (i = 0; i < QO_ROWS; i++) {
        const uint32_t obj = b + OFF_OBJS + 0x20u * (uint32_t)i, val = b + OFF_VALUES + (uint32_t)i;
        if (!row_on(i))
            continue;
        if (MEM32(obj + 4u) < REFS)
            MEM32(obj + 4u) = REFS;
        if (i == QO_ALL || i == QO_VSKIP) {
            MEM32(obj) = VT_BUTTON;
            MEM32(obj + 8u) = CB_ALWAYS;    /* (never called: A is ours) */
            MEM8(obj + 0xCu) = 0;
        } else {
            MEM32(obj) = VT_PICKER;
            MEM32(obj + 8u) = val;
            MEM8(obj + 0xCu) = 0;
            MEM8(obj + 0xDu) = (uint8_t)((i == QO_VKICK ? s_ntarget : i == QO_AIM ? s_aim_count
                                          : i == QO_INVERT || i == QO_VIB || i == QO_ASSIST ? 2 : 6) - 1);
            MEM8(obj + 0xEu) = 1;
            MEM8(obj + 0xFu) = 0;
            MEM8(obj + 0x10u) = 0;
            MEM32(obj + 0x14u) = 0;
        }
        MEM32(row) = obj;
        MEM32(row + 4u) = key_at((uint32_t)i);
        MEM32(row + 8u) = i == QO_ASSIST && host_off ? CB_NEVER : CB_ALWAYS;
        MEM32(row + 0xCu) = i == QO_ALL || i == QO_VSKIP ? 0xFu : 3u;
        regs_save(&r);
        g_esi = vec;
        g_ecx = row;
        push(0);
        sub_00244870();
        regs_restore(&r);
    }
    for (i = k = 0; i < s_cursor; i++)
        k += row_on(i);                 /* the rows left out don't count */
    MEM32(cur) = (uint32_t)k;
    for (k = 0; k < 2; k++) {           /* the engine's own steps on LT / RT: not here (the presses are ours) */
        const uint32_t pad = MEM32(0x008470FCu + 4u * (uint32_t)k);
        if (guest_ok(pad) && guest_ok(MEM32(pad + 8u))) {
            rec[k] = MEM32(pad + 8u) + 8u;
            keep[k] = MEM32(rec[k]) & (TRIG_LT | TRIG_RT);
            MEM32(rec[k]) &= ~(TRIG_LT | TRIG_RT);
        }
    }
    regs_save(&r);
    push(0x1Fu);
    push(0);                            /* no presses: ours are handled above */
    push(cur);
    push(0);
    push(vec);
    push(0);
    sub_00245E80();
    regs_restore(&r);
    for (k = 0; k < 2; k++)
        if (rec[k])
            MEM32(rec[k]) |= keep[k];
}

/* The pause draws its Controller page's list (from 0x001F8B33): ours instead. 1 = drawn (the caller skips the
 * game's two rows). */
int quick_options_pause_page(void)
{
    uint32_t prof, rec, bits;
    if (!quick_options_on() || !block())
        return 0;
    prof = profile();
    InterlockedExchange(&s_beat, (LONG)GetTickCount());
    InterlockedExchange(&s_player, (LONG)MEM8(PAUSE_PLAYER));
    if (!s_active) {
        s_active = 1;
        s_cursor = 0;
        s_in = 0;
        s_look = prof ? MEM8(prof + PROF_LOOK) : -1;
        s_aim_words[0] = 0;
        s_val[QO_AIM] = 15;             /* 100 % until the overlay has read the values */
        s_val[QO_KILLS] = 3;
        s_val[QO_TAGS] = 3;
        s_stick_fresh = 1;              /* a stick still held from the pause's own list: no step */
        s_held_dir = 0;
        fprintf(stderr, "[QUICKOPT] the rows for player %u (profile %08X): the pause's own list\n",
                MEM8(PAUSE_PLAYER), prof);
        fflush(stderr);
    }
    votes_read();                       /* to-do 430 */
    if (!row_on(s_cursor))
        s_cursor = QO_ALL;              /* its row went (the player left, the match was decided) */
    if (prof && s_look >= 0)
        MEM8(prof + PROF_LOOK) = (uint8_t)s_look;   /* after the game's page wrote its own (the stick) */
    if (game_page_up()) {
        s_page_seen_at = GetTickCount();
        s_in = 0;
    } else if (s_all_owed) {
        s_all_owed = 0;
        if (advanced_menu_open_mp("quick options"))
            s_page_seen_at = GetTickCount();
    } else {
        rec = input_record(MEM8(PAUSE_PLAYER));
        bits = s_in | stick_and_repeat(rec);
        s_in = 0;
        if (GetTickCount() - s_page_seen_at >= 300u)
            act(bits, prof);
    }
    draw(prof);
    return 1;
}

int quick_options_plain_pickers(void)
{
    return s_active && (MEM32(PAUSE_CURSOR) & SUB_CONTROLLER) && GetTickCount() - (DWORD)s_beat < 200u;
}

uint32_t quick_options_text(uint32_t key)
{
    uint32_t k;
    if (!s_block || key < key_at(0) || key >= key_at(QO_ROWS) || (key - key_at(0)) % 48u)
        return 0;
    k = (key - key_at(0)) / 48u;
    return word_at((int)k);
}

void quick_options_picker_drawn(uint32_t self, uint32_t item)
{
    uint32_t i, w, k;
    if (!s_block || self < s_block + OFF_OBJS || self >= s_block + OFF_OBJS + 0x20u * QO_ROWS || !guest_ok(item))
        return;
    i = (self - (s_block + OFF_OBJS)) / 0x20u;
    w = word_at(QO_ROWS + (int)i);
    for (k = 0; k + 1u < 0x40u && MEM16(w + 2u * k); k++)
        MEM16(item + 0x80u + 2u * k) = MEM16(w + 2u * k);
    MEM16(item + 0x80u + 2u * k) = 0;
}

/* ---- for the overlay side ---------------------------------------------------------------------- */

unsigned qo_beat_age(void)
{
    return (unsigned)(GetTickCount() - (DWORD)s_beat);
}

int qo_player(void)
{
    return (int)s_player;
}
