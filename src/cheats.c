/**
 * The cheats' state: see cheats.h, SPEC 10.3.
 *
 * The code words are game text (SPEC 3.3), so only their hashes are here: FNV-1a
 * over the letters, upper case, from the start value below. A new word's hash
 * is made outside the repo; the words themselves stay out of git.
 */
#include <windows.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cheats.h"
#include "settings.h"
#include "ui_text.h"     /* N_: the names and help in the cheat menu's languages (to-do 355) */

/* cheats_unlocked / cheats_on in settings.c take 24 bits (a float range), cheats_unlocked_hi / cheats_on_hi
 * the 8 above them (to-do 61, the 25th cheat): a settings.ini from before keeps its cheats. */
_Static_assert(CHEAT_COUNT <= 32, "the masks are 32 bits: widen them and their settings");
#define CHEATS_ALL ((uint32_t)((1ull << CHEAT_COUNT) - 1ull))

typedef struct {
    const char *name;
    const char *help;
    const char *command;
    uint64_t word;          /* its code word's hash */
} Cheat;

static const Cheat s_cheats[CHEAT_COUNT] = {
    { N_("God mode"), N_("Energy never drops. Pits and scripted kills still reload."),
      "godmode", 0xEFF00FAE7B86DE53ull },
    { N_("No reload"), N_("Every story gun with a clip."),
      "reloading", 0x070CB6D97991B675ull },
    { N_("$1,000,000"), N_("Spending doesn't lower it; off puts the old amount back."),
      "rosebud", 0xF8DF5164873E5A1Cull },
    { N_("Infinite tail spin"), N_("A held hovers; let go for a slow glide down."),
      "inftail", 0x0CED9AA5DF7C0036ull },
    { N_("Unlock all chapters"), N_("The list shows every part; your progress stays."),
      "allchapters", 0x717334C164260B22ull },
    { N_("Infinite oxygen"), N_("Conker never runs out of air."),
      "infoxygen", 0x0F7BBF60F4B86A90ull },
    { N_("Infinite lives"), N_("Losing a life doesn't lower the count."),
      "inflives", 0x2194EA4B39A9DC44ull },
    { N_("Multiplayer unlocks"), N_("Potty Mouth, Flame Fire and Purple Streak. Off: back to "
      "what was earned."), "mpunlocks", 0x6931E29F83B0DACAull },
    { N_("Glass Squirrel"), N_("One hit and Conker dies (a life lost, as any death). "
      "God mode wins when both are on."), "glass", 0x1FFDFA46D98A9796ull },
    { N_("Bullet time"), N_("{bullet_key} (F3 > Shortcuts) or its controller chord (both sticks clicked "
      "unless changed in F3 > Slots > Chords) switch slow motion on and off; the sound "
      "stays at normal speed."), "bullettime",
      0x538C0F4EB77B41A2ull },
    { N_("Moon Jump"), N_("Jumps go about three times as high and float down; falls don't "
      "hurt while it is on."), "moonjump", 0xAD6E19426195FCCFull },
    { N_("Super Speed"), N_("Conker runs and walks twice as fast."), "superspeed",
      0xAD0FFD2930257B89ull },
    { N_("Big Head"), N_("Conker's head drawn twice as big."), "bighead", 0xBA2F7FFE3F237D9Cull },
    { N_("Iron Boots"), N_("Conker doesn't swim: he sinks and walks on the bottom. He still runs out "
      "of air."), "ironboots", 0x76B62F9BD906D12Cull },
    { N_("Holy Squirrel"), N_("Conker walks on water. Holy Squirrel wins when both are on."),
      "holysquirrel", 0xF577732E967BE2BCull },
    { N_("Dive Anywhere"), N_("Conker can dive in any water, before he has learnt to dive too."),
      "diveanywhere", 0x1CBD697C597412E6ull },
    { N_("Conker the Mouse"), N_("Conker at half his size, his voice higher. Conker the Bear "
      "goes off."), "mouse", 0xD8A32F55E6D41C39ull },
    { N_("Conker the Bear"), N_("Conker at twice his size, his voice lower. Conker the Mouse "
      "goes off."), "bear", 0x153534EA0CE8E196ull },
    { N_("Vampire Rat"), N_("{bat_key} (F3 > Shortcuts) or its controller chord ({Back} + {Y} unless changed in "
      "F3 > Slots > Chords) turn Conker into the bat from Count Batula and back, in any "
      "level. Cutscenes turn him back for a while."),
      "batmode", 0x101C2EE6A9C47433ull },
    /* No code word yet (the user picks it and its sound after it works, 2026-12-07):
     * 0 is no word's hash, so only the menu (--debug) or the master code turn it on. (Picked 2026-12-08.) */
    { N_("Weapon Selector"), N_("Hold D-pad left ({story_weapon_wheel} on the keyboard) for a wheel of the story's "
      "weapons; let go on one and Conker takes it out, in any level."),
      "weaponwheel", 0x6E8A4AD36AF64961ull },     /* the user's word, 2026-12-08 (to-do 192 stage 5) */
    /* To-do 504 (the user 2026-12-22: "Looks good, lets add it as a cheat"). The four words below: the user's,
     * 2026-12-24. */
    { N_("Mirror mode"), N_("The story's world flipped left to right, the sticks and the mouse turned round to match. "
      "The HUD and the menus stay as they are."), "mirror", 0xF5EB08E0C52B6CE0ull },
    /* To-do 501 (Helium / Nitrous, 2026-12-22 overnight; the user renamed Deep Voices). voice_pitch.c. */
    { N_("Helium"), N_("Every line of dialogue in the story higher, each as long as before. Nitrous goes "
      "off."), "helium", 0x42D52DD3C3DE4621ull },
    { N_("Nitrous"), N_("Every line of dialogue in the story lower, each as long as before. Helium goes "
      "off."), "nitrous", 0x4CD2AAEF1EF0E638ull },
    /* To-do 502 (2026-12-22 overnight). recomp_manual.c
     * hangover_frame; the walk's clips carved (caff_cache.c, feature "hangover"). */
    { N_("Hangover"), N_("Conker hungover in every level of the story: the game's own slow, swaying walk, and "
      "a hiccup with each jump. Jumping with the walk key held or with the left stick's click is only a small hop. Not "
      "while a weapon is out or a scene plays."), "hangover", 0x946004E41A3D7ED6ull },
    /* To-do 61. No code word or sound yet (the user picks them when it goes public: 0 is no word's hash) and
     * --debug only (cheat_unlocked). Not switched on or off: its row opens the spawn page (cheat_menu.c). */
    { N_("Spawn"), N_("Puts a character in front of Conker. Story only; gone at the next load."), "spawn", 0 },
};

#define WORD_MASTER 0x8F33F9C767D23E0Dull
#define WORD_UNLOCK 0x319DA781AF8B87BEull
#define TYPED_MAX   21          /* letters kept under Ctrl: the longest code word (Hangover's, 2026-12-24) */

static uint64_t hash_start(void)
{
    return 0xCBF29CE484222325ull ^ 0xB4DF00D5ull;
}

static uint64_t hash_letter(uint64_t h, char upper)
{
    return (h ^ (unsigned char)upper) * 0x100000001B3ull;
}

/* ---- the state ---------------------------------------------------------------- */

static volatile LONG s_loaded;
static volatile LONG s_menu_ok;       /* the unlock code was entered */
static volatile LONG s_unlocked;      /* CHEAT_BIT mask */
static volatile LONG s_on;
static volatile LONG s_dirty_menu;    /* settings.ini is behind: executor writes */
static volatile LONG s_dirty_unlocked;
static volatile LONG s_dirty_cash;
static volatile LONG s_cash[3];
static volatile LONG s_sounds;
static volatile LONG s_code_sound;    /* the code whose sound is wanted, + 2; 0 none */
static volatile LONG s_imp;

static void log_active(const char *why);
static void poll_now(void);

static uint32_t load_mask(const char *lo, const char *hi)
{
    return (((uint32_t)atol(settings_get(lo)) & 0xFFFFFFu)
            | (((uint32_t)atol(settings_get(hi)) & 0xFFu) << 24)) & CHEATS_ALL;
}

static void load(void)
{
    if (s_loaded)
        return;
    s_menu_ok = settings_get("cheat_menu")[0] == '1';
    s_unlocked = (LONG)load_mask("cheats_unlocked", "cheats_unlocked_hi");
    s_on = (LONG)load_mask("cheats_on", "cheats_on_hi");
    s_cash[0] = atol(settings_get("cheat_cash_1"));
    s_cash[1] = atol(settings_get("cheat_cash_2"));
    s_cash[2] = atol(settings_get("cheat_cash_3"));
    InterlockedExchange(&s_loaded, 1);
    if (s_on)
        log_active("from settings.ini");
}

const char *cheat_name(int id)
{
    return id >= 0 && id < CHEAT_COUNT ? s_cheats[id].name : NULL;
}

const char *cheat_help(int id)
{
    return id >= 0 && id < CHEAT_COUNT ? s_cheats[id].help : NULL;
}

const char *cheat_command(int id)
{
    return id >= 0 && id < CHEAT_COUNT ? s_cheats[id].command : NULL;
}

int cheat_of_command(const char *name)
{
    for (int i = 0; i < CHEAT_COUNT; i++)
        if (!strcmp(name, s_cheats[i].command))
            return i;
    return -1;
}

int cheats_menu_ok(void)
{
    load();
    return settings_debug() || s_menu_ok;
}

int cheat_unlocked(int id)
{
    load();
    if (id == CHEAT_SPAWN)              /* not public yet, the master code or not */
        return settings_debug() != 0;
    return settings_debug() || (s_unlocked & CHEAT_BIT(id));
}

int cheat_unlocked_saved(int id)
{
    load();
    return (s_unlocked & CHEAT_BIT(id)) != 0;
}

int cheat_is_set(int id)
{
    load();
    return (s_on & CHEAT_BIT(id)) != 0;
}

uint32_t cheats_active(void)
{
    load();
    return (uint32_t)s_on & (settings_debug() ? 0xFFFFFFFFu : (uint32_t)s_unlocked);
}

/* The log says which cheats are on, so a Report Bug zip shows it (SPEC 10.3). */
static void log_active(const char *why)
{
    char text[1024] = "";               /* every name together is under 600; a longer list is cut, never fatal (1.1.1:
                                         * strcat_s into 256 bytes ended the game at about 18 cheats, and each start after) */
    uint32_t on = cheats_active();
    size_t len = 0;

    for (int i = 0; i < CHEAT_COUNT; i++)
        if ((on & CHEAT_BIT(i)) && len < sizeof(text) - 1) {
            const int n = snprintf(text + len, sizeof(text) - len, "%s%s", len ? ", " : "", s_cheats[i].name);
            if (n < 0)
                break;
            len += (size_t)n;
        }
    fprintf(stderr, "[CHEATS] on (%s): %s\n", why, text[0] ? text : "none");
    fflush(stderr);
}

static void save_mask(const char *key, LONG mask)
{
    char v[16];
    snprintf(v, sizeof(v), "%ld", (long)mask);
    settings_set(key, v);
}

/* A mask of cheats: the low 24 bits, then the rest. */
static void save_cheats(const char *lo, const char *hi, uint32_t mask)
{
    save_mask(lo, (LONG)(mask & 0xFFFFFFu));
    save_mask(hi, (LONG)(mask >> 24));
}

int cheats_menu_unlocked(void)
{
    load();
    return s_menu_ok != 0;
}

/* The Debug menu's Unlock cheats (to-do 146): what the unlock code does, without
 * its sound and the imp. */
void cheats_unlock_menu(void)
{
    load();
    InterlockedExchange(&s_menu_ok, 1);
    settings_set("cheat_menu", "1");
    fprintf(stderr, "[CHEATS] the cheat menu is unlocked (Debug menu)\n");
    fflush(stderr);
}

/* Reset cheats: locked and hidden again, no cheat unlocked, every cheat off. The
 * money and Multiplayer unlocks go back by themselves, as when each is turned off. */
void cheats_reset(void)
{
    load();
    InterlockedExchange(&s_menu_ok, 0);
    InterlockedExchange(&s_dirty_menu, 0);
    InterlockedExchange(&s_unlocked, 0);
    InterlockedExchange(&s_dirty_unlocked, 0);
    InterlockedExchange(&s_on, 0);
    settings_set("cheat_menu", "0");
    save_cheats("cheats_unlocked", "cheats_unlocked_hi", 0);
    save_cheats("cheats_on", "cheats_on_hi", 0);
    fprintf(stderr, "[CHEATS] reset (Debug menu): the cheat menu is locked, no cheat unlocked\n");
    log_active("reset");
}

void cheat_set(int id, int on)
{
    load();
    if (id < 0 || id >= CHEAT_COUNT || id == CHEAT_SPAWN || !cheat_unlocked(id))
        return;
    if (on && (id == CHEAT_MOUSE || id == CHEAT_BEAR))  /* one size at a time */
        InterlockedAnd(&s_on, ~(LONG)CHEAT_BIT(id == CHEAT_MOUSE ? CHEAT_BEAR : CHEAT_MOUSE));
    if (on && (id == CHEAT_HELIUM || id == CHEAT_DEEP))  /* one voice pitch at a time */
        InterlockedAnd(&s_on, ~(LONG)CHEAT_BIT(id == CHEAT_HELIUM ? CHEAT_DEEP : CHEAT_HELIUM));
    if (on)
        InterlockedOr(&s_on, (LONG)CHEAT_BIT(id));
    else
        InterlockedAnd(&s_on, ~(LONG)CHEAT_BIT(id));
    save_cheats("cheats_on", "cheats_on_hi", (uint32_t)s_on);
    log_active(s_cheats[id].command);
}

/* A code was found: unlock it (CHEAT_CODE_ALL = every cheat; CHEAT_CODE_UNLOCK
 * the menu) or say it was wrong, with its sound and the imp. Any thread:
 * settings.ini is written by cheats_poll. */
static void code_result(int found, const char *how)
{
    load();
    if (found == CHEAT_CODE_WRONG) {
        InterlockedOr(&s_sounds, CHEAT_SOUND_WRONG);
        InterlockedExchange(&s_imp, 2);
        fprintf(stderr, "[CHEATS] a wrong code was entered (%s)\n", how);
        fflush(stderr);
        return;
    }
    InterlockedExchange(&s_code_sound, found + 2);
    InterlockedOr(&s_sounds, CHEAT_SOUND_RIGHT);
    InterlockedExchange(&s_imp, 1);
    if (found == CHEAT_CODE_UNLOCK) {
        if (!s_menu_ok) {
            InterlockedExchange(&s_menu_ok, 1);
            InterlockedExchange(&s_dirty_menu, 1);
        }
        fprintf(stderr, "[CHEATS] the cheat menu is unlocked (%s)\n", how);
    } else {
        InterlockedOr(&s_unlocked, found == CHEAT_CODE_ALL ? (LONG)CHEATS_ALL
                                                           : (LONG)CHEAT_BIT(found));
        InterlockedExchange(&s_dirty_unlocked, 1);
        fprintf(stderr, "[CHEATS] code entered (%s): %s\n", how,
                found == CHEAT_CODE_ALL ? "all cheats" : s_cheats[found].name);
    }
    fflush(stderr);
}

/* Which code a hash is: the unlock word always, the master code and the
 * cheats only once the menu is unlocked (user 2026-11-11: before that they are
 * wrong codes). CHEAT_CODE_WRONG for none. */
static int code_of(uint64_t h)
{
    if (h == WORD_UNLOCK)
        return CHEAT_CODE_UNLOCK;
    if (!cheats_menu_ok())
        return CHEAT_CODE_WRONG;
    if (h == WORD_MASTER)
        return CHEAT_CODE_ALL;
    for (int i = 0; i < CHEAT_COUNT; i++)
        if (s_cheats[i].word && h == s_cheats[i].word)
            return i;
    return CHEAT_CODE_WRONG;
}

int cheats_enter_code(const char *text)
{
    uint64_t h = hash_start();
    int found;

    load();
    for (; *text; text++)
        if (isalpha((unsigned char)*text))
            h = hash_letter(h, (char)toupper((unsigned char)*text));
    found = code_of(h);
    if (found == CHEAT_CODE_UNLOCK)     /* the box is the menu's own: nothing to unlock */
        found = CHEAT_CODE_WRONG;
    code_result(found, "the cheat menu");
    poll_now();
    return found;
}

void cheats_poll(void)
{
    poll_now();
}

static void poll_now(void)
{
    load();
    if (s_dirty_menu && InterlockedExchange(&s_dirty_menu, 0))
        settings_set("cheat_menu", "1");
    if (s_dirty_unlocked && InterlockedExchange(&s_dirty_unlocked, 0))
        save_cheats("cheats_unlocked", "cheats_unlocked_hi", (uint32_t)s_unlocked);
    if (s_dirty_cash && InterlockedExchange(&s_dirty_cash, 0)) {
        static const char *const keys[3] = {
            "cheat_cash_1", "cheat_cash_2", "cheat_cash_3"
        };
        for (int i = 0; i < 3; i++)
            save_mask(keys[i], s_cash[i]);
    }
}

/* ---- the unlock code ---------------------------------------------------------- */

/* Either Ctrl held on those screens (to-do 199): the letters go here and
 * nothing to the game. After each letter every ending of what was typed is
 * checked against the codes (they differ in length); a code found empties it.
 * Ctrl let go with letters that made no code = a wrong code. Each Ctrl key is
 * tracked, so letting go of one while the other is down doesn't end it. A
 * key-up always goes on, so nothing is left down in the game's keyboard state.
 * Ctrl + letter also makes a WM_CHAR, taken too. */
int cheats_key_message(unsigned msg, uintptr_t w, intptr_t l, int screen_ok)
{
    static int held_l, held_r, n;
    static char typed[TYPED_MAX];

    if (msg == WM_KILLFOCUS) {
        held_l = held_r = n = 0;        /* no wrong code: the player didn't let go */
        return 0;
    }
    if (w == VK_CONTROL && (msg == WM_KEYDOWN || msg == WM_KEYUP)) {
        int right = (HIWORD(l) & KF_EXTENDED) != 0;
        int was = held_l || held_r;

        if (msg == WM_KEYUP) {
            if (right)
                held_r = 0;
            else
                held_l = 0;
            if (was && !held_l && !held_r && n) {
                n = 0;
                code_result(CHEAT_CODE_WRONG, "Ctrl let go");
            }
            return 0;
        }
        if (l & (1L << 30))             /* auto-repeat */
            return was;
        if (!was) {
            if (!screen_ok)
                return 0;
            n = 0;
            InterlockedOr(&s_sounds, CHEAT_SOUND_HOLD);
            fprintf(stderr, "[CHEATS] %s Ctrl held\n", right ? "Right" : "Left");
        }
        if (right)
            held_r = 1;
        else
            held_l = 1;
        return 1;
    }
    if (!held_l && !held_r)
        return 0;
    if (!screen_ok) {
        held_l = held_r = n = 0;
        return 0;
    }
    if (msg == WM_CHAR || msg == WM_SYSCHAR || msg == WM_DEADCHAR)
        return 1;
    if (msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN)
        return 0;
    if (!(l & (1L << 30)) && w >= 'A' && w <= 'Z') {
        if (n == TYPED_MAX) {
            memmove(typed, typed + 1, TYPED_MAX - 1);
            n--;
        }
        typed[n++] = (char)w;
        for (int from = n - 1; from >= 0; from--) {
            uint64_t h = hash_start();
            int found;
            for (int i = from; i < n; i++)
                h = hash_letter(h, typed[i]);
            found = code_of(h);
            if (found != CHEAT_CODE_WRONG) {
                n = 0;
                code_result(found, "keyboard");
                break;
            }
        }
    }
    return msg == WM_KEYDOWN;
}

static volatile int s_pad_held, s_pad_latch;

/* The Konami code under RB. A wrong press starts it again (or counts as its
 * first press). Anything still held when RB is let go stays from the game until
 * it too is let go, or a B pressed under RB would resume the pause menu. */
int cheats_pad(unsigned dirs, int a, int b, int rb, int any_input, int screen_ok)
{
    /* up up down down left right left right B A */
    static const unsigned char code[10] = { 1, 1, 2, 2, 4, 8, 4, 8, 16, 32 };
    static int step, rb_was;
    static unsigned was;
    unsigned now = dirs | (b ? 16u : 0u) | (a ? 32u : 0u);
    unsigned pressed = now & ~was;

    was = now;
    if (!s_pad_held && !s_pad_latch && rb && !rb_was && screen_ok) {
        s_pad_held = 1;
        step = 0;
        pressed = 0;                    /* what was already down is no press */
        InterlockedOr(&s_sounds, CHEAT_SOUND_HOLD);
        fprintf(stderr, "[CHEATS] RB held\n");
    }
    rb_was = rb;
    if (s_pad_held && (!rb || !screen_ok)) {
        s_pad_held = 0;
        s_pad_latch = 1;
    }
    if (s_pad_held) {
        for (unsigned bit = 1; bit <= 32; bit <<= 1)
            if (pressed & bit) {
                if (bit == code[step])
                    step++;
                else
                    step = bit == code[0] ? 1 : 0;
                if (step == 10) {
                    step = 0;
                    code_result(CHEAT_CODE_UNLOCK, "controller");
                }
            }
        return 1;
    }
    if (s_pad_latch) {
        if (any_input)
            return 1;
        s_pad_latch = 0;
    }
    return 0;
}

int cheats_pad_holding(void)
{
    return s_pad_held || s_pad_latch;
}

unsigned cheats_take_sounds(void)
{
    return s_sounds ? (unsigned)InterlockedExchange(&s_sounds, 0) : 0;
}

int cheats_take_code_sound(void)
{
    return s_code_sound ? (int)InterlockedExchange(&s_code_sound, 0) - 2 : CHEAT_CODE_WRONG;
}

int cheats_take_imp(void)
{
    return s_imp ? (int)InterlockedExchange(&s_imp, 0) : 0;
}

/* ---- the money cheat ---------------------------------------------------------- */

int32_t cheats_cash_kept(int slot)
{
    load();
    return slot >= 0 && slot < 3 ? (int32_t)s_cash[slot] : -1;
}

void cheats_cash_keep(int slot, int32_t cash)
{
    if (slot < 0 || slot >= 3)
        return;
    InterlockedExchange(&s_cash[slot], (LONG)cash);
    InterlockedExchange(&s_dirty_cash, 1);
}

/* Every file of one folder (a save has no others below it, but a subfolder is
 * copied too). A file that can't be copied is logged and skipped. */
static void copy_folder(const char *from, const char *to)
{
    char pat[MAX_PATH], a[MAX_PATH], b[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;

    CreateDirectoryA(to, NULL);
    snprintf(pat, sizeof(pat), "%s\\*", from);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, ".."))
            continue;
        snprintf(a, sizeof(a), "%s\\%s", from, fd.cFileName);
        snprintf(b, sizeof(b), "%s\\%s", to, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            copy_folder(a, b);
        else if (!CopyFileA(a, b, FALSE))
            fprintf(stderr, "[CHEATS] backup: couldn't copy %s (%lu)\n", a,
                    (unsigned long)GetLastError());
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

/* <save dir>\cheat_backups\GameN: beside saves\, as a folder in there would
 * be taken for a save. */
void cheats_backup_slot(int slot)
{
    char from[MAX_PATH], to[MAX_PATH];

    snprintf(from, sizeof(from), "%s\\saves\\Game%d", settings_save_dir(),
             slot + 1);
    snprintf(to, sizeof(to), "%s\\cheat_backups", settings_save_dir());
    CreateDirectoryA(to, NULL);
    snprintf(to, sizeof(to), "%s\\cheat_backups\\Game%d", settings_save_dir(),
             slot + 1);
    copy_folder(from, to);
    fprintf(stderr, "[CHEATS] saved a copy of Game %d in %s\n", slot + 1, to);
    fflush(stderr);
}
