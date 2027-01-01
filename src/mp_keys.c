/* Multiplayer controls (to-do 63; the user's design notes "1-2-3-4-5-6 to
 * change weapons" and "Hold To Prone"; plan docs/research/mp/63-controls-plan.md).
 *
 * Keys 1-5 pick the class's n-th weapon from the user's list (the ids below; key 6 is gone, the user
 * 2026-12-06: "We should only be using 1-5 now");
 * the key of the weapon already in hand changes its mode (the left trigger).
 * G: a tap throws the class's grenade (its current kind) and goes back to the
 * weapon before; held, our grenade-kind picker (grenade_picker.cpp; the mouse
 * and the left / right keys steer it) and letting go picks the kind the tap
 * throws, nothing switched or thrown (to-do 416, the user 2026-12-10, in place
 * of their 2026-12-05 answer). While the game's mode wheel is open the mouse
 * and the left stick's keys steer it (to-do 358). The mouse wheel: the next /
 * previous weapon (hidden tools skipped, as the game's Y). The Long Ranger
 * with the Widowmaker: the crouch key held (or the controller's B) = prone, or
 * kneel when already prone; a tap stays the game's own crouch; the prone key
 * does the same at once.
 *
 * How (nothing written into the game by hand): a weapon change is one tap of
 * the game's own Y (every gate of the game's step stays), and the step's
 * wrapper (0x0032E550, recomp_manual.c -> mp_keys_step) steers it to our
 * slot, include-hidden for the tools of keys 4-6; the wheel's notches are
 * that many steps in one tap. Mode = a tap of the left trigger, the throw
 * the right trigger held 250 ms, prone = B presses until the stance (aim
 * +0x530) is the one wanted. Owner-side only: the game's own PlrTick sends the
 * result. Game thread (the poll, the wrapper); the notches and the pad's B
 * come from other threads. RECOMP_MP_KEYS_LOG=1: an [MPKEYS] line per action. */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp_types.h"
#include "controls.h"
#include "xbox_kbm.h"
#include "mp_keys.h"
#include "photo_mode.h"      /* overlay_menu_open */
#include "tab_board.h"
#include "game_modes.h"        /* gm_gg */
#include "ui_text.h"           /* N_ (to-do 416: the grenade kinds' names) */

#define CHARS        0x0084A5F8u   /* the characters, 0x6D0 bytes each */
#define LOCAL_P      0x00862CCBu   /* s8: local player 0's slot */
#define MP_FLAG      0x007819D5u
#define MP_BUSY      0x00849ACCu   /* the game's own step gate (multiplayer: a menu) */
#define PAD_RECS     0x00763260u   /* per player 0x1B0: +4 / +8 the left stick */

#define ID_OPEN_HAND 19u
#define ID_DAGGER    5u
#define ID_SNIPER    2u            /* the Long Ranger's Widowmaker */

#define Y_TAP_MS     70            /* one tap of Y (a longer hold opens the wheel) */
#define LT_TAP_MS    100
#define X_TAP_MS     100           /* to-do 356: the Abilities key's tap (its wheel on a key of its own) */
#define REQ_MS       400           /* a request the game's step didn't use: dropped */
#define G_HOLD_MS    250           /* G held longer: our grenade picker, not a throw */
#define G_RT_MS      250           /* the throw: the right trigger this long (r3) */
#define G_OUT_MS     2500          /* the grenade not out by then: given up */
#define G_AFTER_MS   700           /* after the throw, then back to the weapon */
#define G_EMPTY_MS   1500          /* the grenade slot in hand with nothing out: none left. Between putting the
                                    * weapon away (+0x1F8 3) and taking the grenade out (1) +0x1F8 reads 0 for
                                    * 0.3 s (Demolisher) to over 0.4 s (Long Ranger, Thermophile, Sneeker:
                                    * `_work\mp6\g416_fix2`, 400 ms gave up on them) */
#define G_REASK_MS   300           /* the change never began (the weapon at rest): the right stick wiggled */
#define G_WAKE_MS    40            /* that wiggle: right this long, then left as long (no turn left over) */
#define PR_HOLD_MS   350           /* crouch held this long: prone (or kneel) */
#define PR_TAP_MS    100
#define PR_GAP_MS    450           /* a press 0.4 s after the last is dropped (r5) */
#define PR_WAIT_MS   500           /* no answer to a press by then: dropped, again (the
                                    * stance answers within ~100 ms; standing up from
                                    * prone drops a press 0.45 s after it: seen 2026-12-05) */
#define PR_STANDUP_MS 1500         /* standing up from prone: presses dropped for ~1.3-1.5 s
                                    * (seen: +0.95 and +1.25 s dropped, +1.47 s taken) */
#define PR_GIVE_MS   4000
#define PR_PRESSES   5
#define PR_STICK     40            /* the left stick past this (of 100): no press */

/* The user's list (todo.txt; to-do 63 decisions 2026-11-17 / 2026-11-22),
 * per class n = [inv+8] 1-6, keys 1-5: weapon ids (slot +0x14), 0 = none.
 * Demolisher: Bazooka, Strayfur, napalm grenades, Arc Welder, Open Hand.
 * Grunt: Sturm 21, Hogster, grenades, Med Gun, Open Hand. Thermophile:
 * Sinurator, Fauster, gas grenades, Med Gun, Open Hand. Long Ranger:
 * Widowmaker, Krotch 45, stun grenades, Med Gun, Open Hand. Sky Jockey: DP
 * 500, grenades, -, Arc Welder, Open Hand (keys 4-5 like the Demolisher, user
 * 2026-11-22). Sneeker: Sabre, Dagger, grenades, Snoopa, Hacking Device, Open
 * Hand. Ids: docs/research/r5-mp-16v16-and-checks.md. The Sneeker since the
 * user's list of 2026-12-05 (to-do 63): key 4 = the Hacking Device on the
 * first press, the Snoopa on the second (each press the other one; from
 * another weapon the one in hand last), key 5 = Open Hand as the other
 * classes ("6 does nothing", their answer; the key itself out since 2026-12-06); key 4's entry is
 * the Hacking Device, weapon_key does the rest. */
#define ID_SNOOPA    33u
#define ID_HACK      66u
static const unsigned char s_ids[7][5] = {
    { 0 },
    { 3, 8, 14, 32, 19 },
    { 4, 9, 12, 31, 19 },
    { 11, 45, 18, 31, 19 },
    { 2, 50, 13, 31, 19 },
    { 1, 16, 0, 32, 19 },
    { 10, 5, 15, ID_HACK, 19 },
};
static unsigned s_sneek_tool = ID_HACK;  /* the Sneeker's tool in hand last (key 4) */
static const unsigned char s_grenade[7] = { 0, 14, 12, 18, 13, 16, 15 };
static const char *const s_class[7] = {
    "?", "Demolisher", "Grunt", "Thermophile", "Long Ranger", "Sky Jockey", "Sneeker"
};

static long now_ms(void)
{
    return (long)(clock() * 1000 / CLOCKS_PER_SEC);
}

static int va_ok(uint32_t p)
{
    return p >= 0x00010000u && p < 0x84000000u;
}

static int log_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_MP_KEYS_LOG");
        on = e && *e && *e != '0';
    }
    return on;
}

#define MPLOG(...) do { if (log_on()) { fprintf(stderr, __VA_ARGS__); fflush(stderr); } } while (0)

int conker_MpInSeat(uint32_t chr);      /* recomp_manual.c: in any seat of a vehicle */

/* ---- the player's state --------------------------------------------------- */

typedef struct {
    uint32_t chr, aim, inv;
    int n;              /* class 1-6, 0 = none (16 = dead: 0 here) */
    int cur;            /* weapon slot in hand (+0x34) */
    int ready;          /* a weapon key may act now (on foot, the weapon set, no wheel) */
} Me;

static void me_read(Me *m)
{
    int p = (int)(signed char)MEM8(LOCAL_P);
    uint32_t base = MEM32(CHARS), w;

    memset(m, 0, sizeof(*m));
    if (!MEM8(MP_FLAG) || p < 0 || p > 15 || !va_ok(base))
        return;
    m->chr = base + 0x6D0u * (uint32_t)p;
    m->aim = MEM32(m->chr + 0x568u);
    if (!va_ok(m->aim))
        return;
    m->inv = MEM32(m->aim + 0x444u);
    if (!va_ok(m->inv) || MEM32(m->inv + 0xCu) != m->chr)
        return;
    m->n = (int)MEM32(m->inv + 8u);
    if (m->n < 1 || m->n > 6) {
        m->n = 0;
        return;
    }
    m->cur = (int)(MEM32(m->inv + 0x34u) & 7u);
    w = MEM32(m->inv + 0x284u);
    m->ready = MEM32(m->inv + 0x30u) == 0 && MEM16(m->chr + 0x3AEu) != 0
        && !MEM32(MP_BUSY) && !conker_MpInSeat(m->chr)
        && !(va_ok(w) && ((va_ok(MEM32(w + 0x48u)) && MEM32(MEM32(w + 0x48u)) == 1u)
                          || (va_ok(MEM32(w + 0x4Cu)) && MEM32(MEM32(w + 0x4Cu)) == 1u)
                          || (va_ok(MEM32(w + 0x3Cu)) && MEM32(MEM32(w + 0x3Cu)) == 1u)));
}

static uint32_t slot_at(uint32_t inv, int i)
{
    return inv + 0x40u + 0x38u * (uint32_t)i;
}

/* The weapon slot with this id, or -1. */
static int slot_of(uint32_t inv, unsigned id)
{
    int i;
    for (i = 0; i < 8 && id; i++)
        if (MEM32(slot_at(inv, i) + 0x14u) == id)
            return i;
    return -1;
}

static unsigned slot_id(uint32_t inv, int i)
{
    return MEM32(slot_at(inv, i) + 0x14u);
}

/* ---- the step's request (game thread: the poll asks, the wrapper does) ---- */

#define REQ_NONE  0
#define REQ_SLOT  1
#define REQ_WHEEL 2

static int s_req, s_req_slot, s_req_n, s_req_prev;
static uint32_t s_req_inv;
static long s_req_until, s_y_until, s_lt_until, s_rt_until, s_x_until;
static const char *s_req_why;

static void ask_slot(const Me *m, int slot, const char *why)
{
    long now = now_ms();
    s_req = REQ_SLOT;
    s_req_slot = slot;
    s_req_inv = m->inv;
    s_req_until = now + REQ_MS;
    s_req_why = why;
    s_y_until = now + Y_TAP_MS;
}

static void ask_wheel(const Me *m, int n)
{
    long now = now_ms();
    s_req = REQ_WHEEL;
    s_req_n = n < 0 ? -n : n;
    if (s_req_n > 7)
        s_req_n = 7;
    s_req_prev = n < 0;
    s_req_inv = m->inv;
    s_req_until = now + REQ_MS;
    s_req_why = n < 0 ? "wheel previous" : "wheel next";
    s_y_until = now + Y_TAP_MS;
}

int mp_keys_step(void (*gen)(void))
{
    const uint32_t inv = g_eax, esp = g_esp;
    const uint32_t a1 = MEM32(esp + 4u), a2 = MEM32(esp + 8u);
    int kind = s_req, i, from;

    if (!kind || inv != s_req_inv || MEM32(inv + 0x30u) != 0)
        return 0;
    s_req = REQ_NONE;
    if (now_ms() > s_req_until) {
        MPLOG("[MPKEYS] t=%ld %s: the game's step came too late, its own step\n", now_ms(),
              s_req_why);
        return 0;
    }
    from = (int)(MEM32(inv + 0x34u) & 7u);
    if (kind == REQ_SLOT) {
        uint32_t s = slot_at(inv, s_req_slot);
        if (!MEM8(s)) {                 /* emptied meanwhile: the loop would never end */
            MPLOG("[MPKEYS] t=%ld %s: slot %d empty now, no step\n", now_ms(), s_req_why,
                  s_req_slot);
            g_esp = esp + 4u;
            return 1;
        }
        /* From the slot before it, include hidden: the next occupied slot is it. */
        MEM32(inv + 0x34u) = (uint32_t)((s_req_slot + 7) & 7);
        MEM32(esp + 4u) = 0;
        MEM32(esp + 8u) = 1;
        g_eax = inv;
        gen();
        MPLOG("[MPKEYS] t=%ld %s: slot %d -> %d (id %u%s)\n", now_ms(), s_req_why, from,
              (int)MEM32(inv + 0x34u), slot_id(inv, (int)(MEM32(inv + 0x34u) & 7u)),
              MEM8(s + 0xDu) ? ", hidden" : "");
    } else {
        for (i = 0; i < s_req_n; i++) {
            g_esp = esp;
            MEM32(esp + 4u) = (uint32_t)s_req_prev;
            MEM32(esp + 8u) = 0;
            g_eax = inv;
            gen();
        }
        MPLOG("[MPKEYS] t=%ld %s x%d: slot %d -> %d (id %u)\n", now_ms(), s_req_why, s_req_n,
              from, (int)MEM32(inv + 0x34u), slot_id(inv, (int)(MEM32(inv + 0x34u) & 7u)));
    }
    MEM32(esp + 4u) = a1;
    MEM32(esp + 8u) = a2;
    g_esp = esp + 4u;                   /* as its ret */
    return 1;
}

/* ---- the wheel's notches (any thread) ------------------------------------- */

static volatile LONG s_notches;

void mp_keys_notch(int notches)
{
    InterlockedExchangeAdd(&s_notches, notches);
}

/* ---- the controller's B (pad_filter, the input thread) -------------------- */

static volatile LONG s_pad_b_in;        /* the real B, before the keyboard */
static volatile LONG s_pad_take;        /* the prone presses are ours */
static volatile LONG s_pad_b_out;

void mp_keys_pad_b(unsigned char *b)
{
    InterlockedExchange(&s_pad_b_in, *b > XBOX_ANALOG_BUTTON_THRESHOLD);
    if (s_pad_take)
        *b = s_pad_b_out ? 255 : 0;
}

/* ---- the keys whatever the profile's scheme (to-do 368) -------------------- */

/* The user (2026-12-05): "When we first set up our multiplayer controls, they were
 * tied to the controller, specifically the emily control scheme. Can we ensure
 * keyboard controls work consistently regardless of the profiles saved control
 * scheme?" Our keys press Emily's buttons (controls.c s_mp); the game's other
 * schemes swap Jump / Reload (Victoria), the sticks (Samantha) or both (Elspeth)
 * after the pad is read (0x0004D320 -> 0x0004D6E0; game-style-menus.md 11.2). So
 * the keyboard's player gets Emily while the keys or the mouse were its last
 * input, its profile's scheme again once its controller is used (both on one
 * slot: whichever was used last). Ticks of the last use: the window hook (keys,
 * mouse buttons, the wheel) and pad_filter (the keyboard slot's controller). */
static volatile LONG s_kbm_at, s_pad_at;
static volatile LONG s_scheme_logged = -1;

void mp_keys_kbm_seen(void)
{
    InterlockedExchange(&s_kbm_at, (LONG)GetTickCount());
}

void mp_keys_pad_seen(int port, int used)
{
    if (used && port == controls_keyboard_port())
        InterlockedExchange(&s_pad_at, (LONG)GetTickCount());
}

int mp_keys_scheme(int player, int scheme)
{
    static int fix = -1;                /* RECOMP_MP_SCHEME_FIX=0: the profile's scheme (A/B tests) */
    int out = scheme;
    if (fix < 0) {
        const char *e = getenv("RECOMP_MP_SCHEME_FIX");
        fix = !(e && *e == '0');
    }
    if (fix && scheme >= 2 && scheme <= 4 && player == controls_keyboard_port() && s_kbm_at
        && (LONG)((DWORD)s_kbm_at - (DWORD)s_pad_at) > 0)
        out = 1;                        /* Emily: the layout the keys press */
    if (player == controls_keyboard_port() && InterlockedExchange(&s_scheme_logged, out) != out) {
        fprintf(stderr, "[MPKEYS] player %d: the game's scheme %d%s (keys used at %lu, its "
                "controller at %lu, now %lu)\n", player, out,
                out != scheme ? ", Emily for the keys and mouse: the profile's is another" : "",
                (unsigned long)s_kbm_at, (unsigned long)s_pad_at, (unsigned long)GetTickCount());
        fflush(stderr);
    }
    return out;
}

/* ---- the poll -------------------------------------------------------------- */

static int key_held(int which)
{
    return controls_keys_held(CONTROLS_MP, controls_mp_keys(which));
}

/* A multiplayer row's keys held (by its settings key: "mp_move_left" ...). */
static int row_held(const char *key)
{
    int i, n = controls_count(CONTROLS_MP);
    for (i = 0; i < n; i++) {
        const ControlAction *a = controls_action(CONTROLS_MP, i);
        if (a && a->key && !strcmp(a->key, key))
            return controls_keys_held(CONTROLS_MP, controls_keys(CONTROLS_MP, i));
    }
    return 0;
}

/* Long Ranger hold-to-prone. */
#define PR_IDLE    0
#define PR_PRESSED 1
#define PR_SEQ     2
#define PR_DONE    3
static int s_pr, s_pr_src, s_pr_s0, s_pr_target, s_pr_presses, s_pr_at_tap;
static long s_pr_down, s_pr_tap_until, s_pr_next, s_pr_wait, s_pr_give, s_pr_press_at;

static int prone_ok(const Me *m)
{
    return m->ready && m->n == 4 && slot_id(m->inv, m->cur) == ID_SNIPER && !MEM8(m->chr + 0x1B5u);    /* (in water crouch dives: dive.c) */
}

static int stick_pushed(const Me *m)
{
    unsigned r = MEM16(m->chr + 0x60u);
    int x, y;
    if (r >= MEM8(0x006BCFEBu))
        r = 0x14u;
    x = (int)MEM32(PAD_RECS + 0x1B0u * r + 4u);
    y = (int)MEM32(PAD_RECS + 0x1B0u * r + 8u);
    return x > PR_STICK || x < -PR_STICK || y > PR_STICK || y < -PR_STICK;
}

static void prone_start(const Me *m, int target, const char *why, long now)
{
    s_pr = PR_SEQ;
    s_pr_target = target;
    s_pr_presses = 0;
    s_pr_tap_until = 0;
    s_pr_next = s_pr_down + PR_GAP_MS > now ? s_pr_down + PR_GAP_MS : now;
    /* The key's own press stood him up from prone: the game takes the next later. */
    if (s_pr_down && s_pr_s0 == 2 && s_pr_down + PR_STANDUP_MS > s_pr_next)
        s_pr_next = s_pr_down + PR_STANDUP_MS;
    s_pr_give = now + PR_GIVE_MS;
    MPLOG("[MPKEYS] t=%ld prone: %s, stance %u -> %d\n", now, why, MEM32(m->aim + 0x530u),
          target);
}

/* Returns the B wanted from us now (0 / 1), -1 = the key's own (follow it). */
static int prone_frame(const Me *m, int src, int prone_key, int prone_was, long now)
{
    static int src_was;
    int ok = prone_ok(m), stance = ok ? (int)MEM32(m->aim + 0x530u) : 0, out = -1;
    int pressed = src & ~src_was;

    src_was = src;
    switch (s_pr) {
    case PR_IDLE:
        if (prone_key && !prone_was && ok) {
            s_pr_down = 0;
            prone_start(m, stance == 2 ? 1 : 2, "the prone key", now);
            s_pr_src = 4;
        } else if (pressed) {
            s_pr = PR_PRESSED;
            s_pr_src = pressed;
            s_pr_s0 = stance;
            s_pr_down = now;
        }
        break;
    case PR_PRESSED:
        if (!(src & s_pr_src)) {
            s_pr = PR_IDLE;             /* a tap: the game's own crouch */
        } else if (ok && now - s_pr_down >= PR_HOLD_MS) {
            prone_start(m, s_pr_s0 == 2 ? 1 : 2, s_pr_src & 2 ? "controller B held"
                                                              : "crouch key held", now);
        }
        break;
    }
    if (s_pr == PR_SEQ) {
        out = 0;
        /* Our press stood him up from prone: the game takes the next later. */
        if (s_pr_presses && s_pr_at_tap == 2 && stance == 0
            && s_pr_next < s_pr_press_at + PR_STANDUP_MS)
            s_pr_next = s_pr_press_at + PR_STANDUP_MS;
        if (!ok) {
            s_pr = PR_DONE;
            MPLOG("[MPKEYS] t=%ld prone: the Widowmaker is no longer out, stopped\n", now);
        } else if (now >= s_pr_tap_until && stick_pushed(m)) {
            /* Moving stands him up (the game's own rule): no press while the
             * left stick is pushed, and none after it either. */
            s_pr = PR_DONE;
            MPLOG("[MPKEYS] t=%ld prone: moving (the left stick), stopped at stance %d\n", now,
                  stance);
        } else if (stance == s_pr_target && now >= s_pr_tap_until) {
            s_pr = PR_DONE;
            MPLOG("[MPKEYS] t=%ld prone: stance %d after %d press(es)\n", now, stance,
                  s_pr_presses);
        } else if (now < s_pr_tap_until) {
            out = 1;
        } else if ((s_pr_presses >= PR_PRESSES && now >= s_pr_wait) || now >= s_pr_give) {
            s_pr = PR_DONE;
            MPLOG("[MPKEYS] t=%ld prone: gave up at stance %d (target %d, %d presses)\n", now,
                  stance, s_pr_target, s_pr_presses);
        } else if (now >= s_pr_next && s_pr_presses < PR_PRESSES
                   && (!s_pr_presses || stance != s_pr_at_tap || now >= s_pr_wait)) {
            out = 1;
            s_pr_press_at = now;
            s_pr_tap_until = now + PR_TAP_MS;
            s_pr_next = now + PR_GAP_MS;
            s_pr_wait = now + PR_WAIT_MS;
            s_pr_at_tap = stance;
            s_pr_presses++;
            MPLOG("[MPKEYS] t=%ld prone: B press %d at stance %d\n", now, s_pr_presses, stance);
        }
    }
    if (s_pr == PR_DONE) {
        out = 0;
        if (!src && !prone_key)
            s_pr = PR_IDLE;
    }
    return out;
}

/* G: the grenade. To-do 416 (the user 2026-12-10): a tap throws the class's grenade and the
 * weapon in hand comes back; held, our picker (grenade_picker.cpp) chooses the kind the tap
 * throws, nothing switched or thrown. So nothing happens at G's press: the tap is known when G
 * is let go before G_HOLD_MS, and only then the grenade is taken out. */
#define G_IDLE   0
#define G_DOWN   1
#define G_WAIT   2      /* tapped: the grenade coming out */
#define G_THROW  3      /* the right trigger held, then the throw */
#define G_PICK   4      /* held: our picker */
#define G_DONE   5      /* until let go */
static int s_g, s_g_slot, s_g_prev, s_g_switched;
static long s_g_down, s_g_until, s_g_empty, s_g_out_at;
static int s_g_moved, s_g_st_was;       /* the change seen under way; the out state last logged */
static int s_g_reasked;                 /* the hands woken once (the weapon at rest) */
static long s_g_wake = -100000;         /* when the right stick's wiggle began */
static long s_g_still;                  /* since when the grenade slot is in hand with nothing coming */
static int s_g_lt;                      /* (the game's grenade wheel: no longer held open by G) */

/* The game's mode wheel (the left trigger held on a weapon with modes: the
 * grenade kinds) open for this player: [[inv+0x284]+0x4C] = 1. */
static int mode_wheel_open(const Me *m)
{
    uint32_t w = m->inv ? MEM32(m->inv + 0x284u) : 0, s;
    return va_ok(w) && va_ok(s = MEM32(w + 0x4Cu)) && MEM32(s) == 1u;
}

/* ---- to-do 415: walking while the weapon or ability wheel is open -----------------------------------------------
 * The user's look 2026-12-10 (day): "the player still stops walking when using it. Can you make it so you can still
 * walk while using the weapon wheel?". Measured (`_work\mp6\k415_base`, route walk415): W held, the player stopped
 * within 0.4 s of the wheel opening, before the mouse moved. The weapon walk 0x00311100 reads the stick (pad record
 * +0xC / +0x10) only when 0x002E5250 says the player may move, and that test (0x002E5180) counts an open weapon (Y,
 * [[inv+0x284]+0x48]), ability (X, +0x3C) or mode (LT, +0x4C) wheel as busy; the wheels pick from the record's raw
 * copy of the left stick (+0xEC / +0xF0, 63 = full tilt, written with the rest by 0x0004D6E0; read by 0x0004E730 in
 * the inventory update 0x0032E6F0). So with the keyboard's player's wheel open apart from the left stick
 * (xbox_KbmWheelApart, set in mp_keys_poll; every wheel, the user the same day: the grenade, fire-mode and ability
 * wheels too): the stick stays W/A/S/D, the mouse's point goes into +0xEC / +0xF0 at the inventory update's entry,
 * and for the weapon walk's call the open wheel's state word (1 = open) reads 0, put back after. G's picker opens
 * no wheel of the game's (it walks anyway). RECOMP_WHEEL_WALK=0: as before (the point is the left stick, the keys
 * steer the fire-mode wheel, the player stops). */
static int s_wheel_apart;               /* set by mp_keys_poll */
static uint32_t s_ww_word[3];           /* the state words hidden for the walk's call */

static int wheel_walk_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_WHEEL_WALK");
        on = !(e && *e == '0');
        fprintf(stderr, "[MPKEYS] walking with the weapon wheel open: %s\n",
                on ? "on (to-do 415)" : "off (RECOMP_WHEEL_WALK=0)");
    }
    return on;
}

void mp_keys_wheel_stick(uint32_t pad)
{
    float x, y;
    if (!s_wheel_apart || pad != PAD_RECS || !MEM8(MP_FLAG) || !xbox_KbmWheelPoint(&x, &y))
        return;
    MEM32(pad + 0xECu) = (uint32_t)(int32_t)(x * 63.0f + (x < 0.0f ? -0.5f : 0.5f));
    MEM32(pad + 0xF0u) = (uint32_t)(int32_t)(y * 63.0f + (y < 0.0f ? -0.5f : 0.5f));
}

/* The second stop (watched, `_work\mp6\k415_watch`, RECOMP_WATCH on the stick's ahead value 0x00763270): the
 * character update 0x002D6570 asks the same busy test at 0x002D6673 and, busy, empties the player's whole pad record
 * (0x0004DAE0 from 0x002D66B9, keeping only its hold records): the stick read 0 before the walk. For that call the
 * left stick's fields the pad step 0x0004D6E0 wrote (+4 / +0xC / +0x1C x, +8 / +0x10 / +0x20 y, floats +0x12C x,
 * +0x130 / +0x134 y, +0x160 moved) are put back after; the buttons and the right stick stay emptied as the game wants
 * (nothing fired, no camera turn, while a wheel is up). */
static const uint32_t s_wp_offs[10] = { 4u, 8u, 0xCu, 0x10u, 0x1Cu, 0x20u, 0x12Cu, 0x130u, 0x134u, 0x160u };
static uint32_t s_wp_save[10];
static int s_wp_kept;

void mp_keys_wheel_pad(uint32_t rec, int begin)
{
    static int logged;
    Me m;
    uint32_t w, s;
    float x, y;
    int i, open = 0;
    if (!begin) {
        if (s_wp_kept) {
            for (i = 0; i < 10; i++)
                MEM32(PAD_RECS + s_wp_offs[i]) = s_wp_save[i];
            s_wp_kept = 0;
        }
        return;
    }
    s_wp_kept = 0;
    if (!s_wheel_apart || rec != PAD_RECS || !MEM8(MP_FLAG) || !xbox_KbmWheelPoint(&x, &y) || !wheel_walk_on())
        return;
    me_read(&m);
    w = m.inv ? MEM32(m.inv + 0x284u) : 0u;
    if (!va_ok(w))
        return;
    for (i = 0; i < 3; i++) {
        static const uint32_t offs[3] = { 0x48u, 0x3Cu, 0x4Cu };
        if (va_ok(s = MEM32(w + offs[i])) && MEM32(s) == 1u)
            open = 1;
    }
    if (!open)
        return;
    for (i = 0; i < 10; i++)
        s_wp_save[i] = MEM32(PAD_RECS + s_wp_offs[i]);
    s_wp_kept = 1;
    if (!logged) {
        logged = 1;
        MPLOG("[MPKEYS] a wheel open: the left stick kept through the busy clear (to-do 415)\n");
    }
}

void mp_keys_wheel_walk(uint32_t chr, int begin)
{
    static const uint32_t offs[3] = { 0x48u, 0x3Cu, 0x4Cu };     /* the weapon, ability and fire-mode wheels */
    static const char *const names[3] = { "weapon", "ability", "fire-mode" };
    static int logged[3];
    uint32_t aim, inv, w, s;
    float x, y;
    int i;
    if (!begin) {
        static int probe = -1;
        if (probe < 0) {
            const char *e = getenv("RECOMP_WHEEL_WALK_LOG");
            probe = e && *e && *e != '0';
        }
        if (probe && (s_ww_word[0] || s_ww_word[1] || s_ww_word[2]) && va_ok(chr))
            fprintf(stderr, "[WHEELWALK] t=%ld norun %u/%u stance %u pad stick %d %d raw %d %d walk %.2f %.2f %.2f "
                    "state %X\n", now_ms(), MEM8(chr + 0x180u), MEM8(chr + 0x181u),
                    va_ok(MEM32(chr + 0x568u)) ? MEM32(MEM32(chr + 0x568u) + 0x530u) : 0u,
                    (int)MEM32(PAD_RECS + 0xCu), (int)MEM32(PAD_RECS + 0x10u), (int)MEM32(PAD_RECS + 0xECu),
                    (int)MEM32(PAD_RECS + 0xF0u), (double)MEMF(chr + 0x644u), (double)MEMF(chr + 0x640u),
                    (double)MEMF(chr + 0x648u), MEM32(chr + 0xA4u));
        for (i = 0; i < 3; i++)
            if (s_ww_word[i]) {
                MEM32(s_ww_word[i]) = 1u;
                s_ww_word[i] = 0;
            }
        return;
    }
    if (!s_wheel_apart || !MEM8(MP_FLAG) || !va_ok(chr) || MEM16(chr + 0x60u) != 0u
        || !xbox_KbmWheelPoint(&x, &y) || !wheel_walk_on())
        return;
    aim = MEM32(chr + 0x568u);
    inv = va_ok(aim) ? MEM32(aim + 0x444u) : 0;
    w = va_ok(inv) ? MEM32(inv + 0x284u) : 0;
    if (!va_ok(w))
        return;
    for (i = 0; i < 3; i++)
        if (va_ok(s = MEM32(w + offs[i])) && MEM32(s) == 1u) {
            MEM32(s) = 0;
            s_ww_word[i] = s;
            if (!logged[i]) {
                logged[i] = 1;
                MPLOG("[MPKEYS] walking with the %s wheel open (to-do 415)\n", names[i]);
            }
        }
}

/* ---- the picker (to-do 416) ------------------------------------------------
 * The grenade slot's modes (its record [slot+0x1C]: +0x10 the count, mode m's own record at
 * +0x14 + 0xD8 m with its locked byte at +0x81 and its cooldown at +0xB0, as the game's mode step
 * 0x0032E3F0 and wheel 0x0032E6F0 read them): the open ones ([rec+4] 0, not locked or [inv+0x10]
 * set), each named by its B kind. Game thread writes, the overlay reads (one frame late at most). */
/* The user's look 2026-12-10 (day): "Can we make our grenade switcher when holding G mimic the games actual grenade
 * wheel?". Steered as the game's wheels are (0x0004E730: the stick past 35 of 63, then the kind whose direction is
 * within 0.4 rad of it; the kinds round the top from the left, 180 degrees apart for two, 240 for three): the mouse
 * moves a point (GP_RADIUS counts to the edge); the movement keys walk (to-do 415, the same day). Drawn by the game's
 * own grenade-kind wheel in the match HUD (mp_keys_gpick_hud / _list below); our page-kit row
 * (grenade_picker.cpp) only if the game's wasn't drawn. */
#define GP_RADIUS   100.0f      /* mouse counts from the middle to the edge */
#define GP_DEAD     (35.0f / 63.0f)
#define GP_TOL      0.4f        /* radians, as 0x0004E730 */
static volatile LONG s_gp_up, s_gp_n, s_gp_hot, s_gp_cur, s_gp_t0;
static volatile LONG s_gp_kind[MP_GPICK_MAX];
static int s_gp_mode[MP_GPICK_MAX];
static float s_gp_px, s_gp_py;          /* the point, mouse counts (y up) */
static uint32_t s_gp_inv, s_gp_rec;     /* the picker's inventory and the grenade slot's record */
static volatile LONG s_gp_game_at;      /* GetTickCount when the game's wheel last drew the picker */

/* Mode m's B kind (aim +0xA0 once out: 0x5D-0x63), 0 = not known: the mode record's +0x14 (seen
 * 2026-12-10 on the Demolisher's grenades, `_work\mp6\g416_new2`: mode 1 0x62 napalm, mode 2 0x60
 * smoke; its first word is an item number, 0x1B / 0x19). */
static unsigned gp_mode_kind(uint32_t rec, int m)
{
    uint32_t mr = rec + 0x14u + 0xD8u * (uint32_t)m, kind = MEM32(mr + 0x14u) & 0x7Fu;
    if (log_on())
        MPLOG("[MPKEYS] grenade mode %d: B kind 0x%02X (record %08X, item 0x%X)\n", m, kind, mr, MEM32(mr));
    return kind >= 0x5Du && kind <= 0x63u ? kind : 0u;
}

/* Mode m's ammo, as the HUD's count 0x00331950 and the spend 0x00331BF0 read it (rec = the slot's record): the
 * mode's own ammo block (mode record +0x7C = 1: rec + 0xD8 m + 0x30) or the slot's shared one (0: rec + 0x29C);
 * the count at the block's +0x10 when +0x14 is set, else +8. -1 = no block (unknown). To-do 416, the user's look
 * 2026-12-10 (day): "if the player is out of the currently selected grenade, it shouldn't switch to the
 * grenade/try to throw it, it should instead do nothing/keep the current weapon equipped". */
static int gp_ammo(uint32_t rec, int mode)
{
    const uint32_t mr = rec + 0xD8u * (uint32_t)mode, own = MEM32(mr + 0x7Cu);
    const uint32_t blk = own == 0u ? rec + 0x29Cu : own == 1u ? mr + 0x30u : 0u;
    if (!blk)
        return -1;
    return (int)(MEM32(blk + 0x14u) ? MEM32(blk + 0x10u) : MEM32(blk + 8u));
}

/* A grenade of any kind in hand (aim +0xA0's B kind 0x5D-0x63). */
static int grenade_out_kind(const Me *m)
{
    uint32_t k = m->aim ? MEM32(m->aim + 0xA0u) & 0x7Fu : 0u;
    return k >= 0x5Du && k <= 0x63u;
}

static const char *const s_gp_names[7] = {
    N_("Frag Grenade"), N_("Stick Grenade"), N_("Stun Grenade"), N_("Smoke Grenade"),
    N_("Magnova Grenade"), N_("Napalm Grenade"), N_("Gas Grenade"),
};

const char *mp_keys_gpick_name(unsigned kind)
{
    return kind >= 0x5Du && kind <= 0x63u ? s_gp_names[kind - 0x5Du] : "?";
}

static int gp_open(const Me *m, int slot)
{
    uint32_t s = slot_at(m->inv, slot), rec = MEM32(s + 0x1Cu);
    int n = va_ok(rec) ? (int)MEM32(rec + 0x10u) : 0, i, k = 0, cur = (int)MEM32(s + 8u), hot = 0;
    if (n <= 0 || n > 16 || MEM8(rec + 4u))
        return 0;
    for (i = 0; i < n && k < MP_GPICK_MAX; i++) {
        if (MEM8(rec + 0x81u + 0xD8u * (uint32_t)i) && !MEM8(m->inv + 0x10u))
            continue;                   /* locked */
        if (i == cur)
            hot = k;
        s_gp_mode[k] = i;
        InterlockedExchange(&s_gp_kind[k], (LONG)gp_mode_kind(rec, i));
        k++;
    }
    if (!k)
        return 0;
    s_gp_px = s_gp_py = 0.0f;
    s_gp_inv = m->inv;
    s_gp_rec = rec;
    InterlockedExchange(&s_gp_n, k);
    InterlockedExchange(&s_gp_hot, hot);
    InterlockedExchange(&s_gp_cur, hot);
    InterlockedExchange(&s_gp_t0, (LONG)GetTickCount());
    InterlockedExchange(&s_gp_up, 1);
    return k;
}

/* Kind i of n's direction (radians, 0 = right, up positive), as the game's wheels lay them out (0x001CA190,
 * 0x0004E730): one at the top; else from spread / 2 + 90 degrees clockwise, spread 180 (two) or 240 degrees. */
static float gp_angle(int i, int n)
{
    const float spread = n > 2 ? 4.1887903f : 3.1415927f;
    if (n <= 1)
        return 1.5707964f;
    return spread * 0.5f + 1.5707964f - spread / (float)(n - 1) * (float)i;
}

int mp_keys_gpick_mouse(long dx, long dy)
{
    float len, a, d;
    int i, n;
    if (!s_gp_up)
        return 0;
    s_gp_px += (float)dx;
    s_gp_py -= (float)dy;               /* the mouse's y grows downwards */
    len = sqrtf(s_gp_px * s_gp_px + s_gp_py * s_gp_py);
    if (len > GP_RADIUS) {
        s_gp_px *= GP_RADIUS / len;
        s_gp_py *= GP_RADIUS / len;
        len = GP_RADIUS;
    }
    if (len <= GP_RADIUS * GP_DEAD)
        return 1;
    a = atan2f(s_gp_py, s_gp_px);
    n = (int)s_gp_n;
    for (i = 0; i < n; i++) {
        d = gp_angle(i, n) - a;
        while (d > 3.1415927f)
            d -= 6.2831853f;
        while (d <= -3.1415927f)
            d += 6.2831853f;
        if (d < GP_TOL && d > -GP_TOL) {
            if ((LONG)i != s_gp_hot)
                MPLOG("[MPKEYS] grenade picker: kind %d pointed at (B kind 0x%02X)\n", i, (unsigned)s_gp_kind[i]);
            InterlockedExchange(&s_gp_hot, i);
            break;
        }
    }
    return 1;
}

/* ---- the picker drawn as the game's own grenade wheel (to-do 416) -----------------------------------------------
 * mp_hud_draw 0x001C7C60 ([esp+4] = the match HUD: +0x38 the inventory, +0x3C / +0x48 / +0x4C the ability / weapon /
 * grenade-kind wheels' fade records {+0 state (1 open), +4 the state before, +0xC alpha 0-255, +0x10 its aim}, +0x2C /
 * +0x30 the light beam's angle and its aim, degrees) draws the grenade-kind wheel (0x001C8E56..0x001C8FE0) while
 * that record is open or still faded in: the modes of the slot in hand [inv+0x34] as the list (names
 * [item * 8 + 0x0074A69C], pictures [0x006B9660 or, [[0x006BD92C] + 4] != 1, 0x006B93A8 + (team + item * 2) * 4],
 * item = a mode record's first word, team = the draw's [esp+0x18]), the one at pad record +0xE4 pointed at, then the
 * wheel drawer 0x001CA190. So while the picker is up its record shows open (alpha = the picker's fade) for the
 * draw only, and at the block's text look-up 0x0003C2E0 (returning to 0x001C8F7F, just before the draw) the list
 * the block built from the weapon in hand becomes the grenade slot's kinds (names, pictures, count in edi, the one
 * pointed at in [esp+0x10]). The weapon in hand, its HUD picture and the game's logic see nothing of it.
 * RECOMP_GPICK_GAME=0: our page-kit row instead. */
#define HUD_NAMES      0x0074A69Cu
#define HUD_PICS       0x006B9660u
#define HUD_PICS_ALT   0x006B93A8u
#define HUD_PICS_SEL   0x006BD92Cu
static uint32_t s_gh_obj, s_gh_hud, s_gh_save[3];
static int s_gh_on;                     /* the HUD draw in progress shows the picker as the game's wheel */

static int gpick_game_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_GPICK_GAME");
        on = !(e && *e == '0');
    }
    return on;
}

void mp_keys_gpick_hud(uint32_t hud, int begin)
{
    uint32_t o, i;
    float t, aim, cur, d;
    if (!begin) {
        if (s_gh_on) {
            MEM32(s_gh_obj) = s_gh_save[0];
            MEM32(s_gh_obj + 4u) = s_gh_save[1];
            MEM32(s_gh_obj + 0xCu) = s_gh_save[2];
            s_gh_on = 0;
        }
        return;
    }
    s_gh_on = 0;
    if (!s_gp_up || !gpick_game_on() || !va_ok(hud) || MEM32(hud + 0x38u) != s_gp_inv || !va_ok(s_gp_rec))
        return;
    o = MEM32(hud + 0x4Cu);
    if (!va_ok(o) || !va_ok(MEM32(hud + 0x48u)) || !va_ok(MEM32(hud + 0x3Cu))
        || MEM32(MEM32(hud + 0x48u)) == 1u || MEM32(MEM32(hud + 0x3Cu)) == 1u)
        return;                         /* the weapon or ability wheel up (not with G held, but not ours then) */
    s_gh_obj = o;
    s_gh_hud = hud;
    s_gh_save[0] = MEM32(o);
    s_gh_save[1] = MEM32(o + 4u);
    s_gh_save[2] = MEM32(o + 0xCu);
    t = (float)(GetTickCount() - (DWORD)s_gp_t0) / 120.0f;
    MEM32(o) = 1u;
    MEM32(o + 4u) = 1u;                 /* open before too: no snap of the beam to the weapon in hand's list */
    MEMF(o + 0xCu) = 255.0f * (t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t);
    /* the beam towards the kind pointed at: snapped at the first frame, then eased (a third of the way a frame) */
    i = (uint32_t)s_gp_hot;
    aim = gp_angle((int)i, (int)s_gp_n) * 57.29578f;
    cur = MEMF(hud + 0x2Cu);
    d = aim - cur;
    while (d > 180.0f)
        d -= 360.0f;
    while (d < -180.0f)
        d += 360.0f;
    MEMF(hud + 0x2Cu) = t < 0.05f ? aim : cur + d / 3.0f;
    MEMF(hud + 0x30u) = aim;
    s_gh_on = 1;
}

void mp_keys_gpick_list(uint32_t esp)
{
    static int logged;
    uint32_t table, team, i, n, item, mode;
    if (!s_gh_on || !va_ok(s_gp_rec))
        return;
    n = (uint32_t)s_gp_n;
    if (n > 8u)
        n = 8u;
    table = va_ok(MEM32(HUD_PICS_SEL)) && MEM32(MEM32(HUD_PICS_SEL) + 4u) != 1u ? HUD_PICS_ALT : HUD_PICS;
    team = MEM32(esp + 0x18u);
    for (i = 0; i < 8u; i++) {
        uint32_t name = 0, pic = 0;
        if (i < n) {
            mode = (uint32_t)s_gp_mode[i];
            item = MEM32(s_gp_rec + 0x14u + 0xD8u * mode);
            if (item < 0x100u) {
                name = MEM32(HUD_NAMES + item * 8u);
                pic = MEM32(table + (team + item * 2u) * 4u);
            }
        }
        MEM32(esp + 0x84u + 4u * i) = name;
        MEM32(esp + 0xA4u + 4u * i) = pic;
    }
    g_edi = n;
    MEM32(esp + 0x10u) = (uint32_t)s_gp_hot;
    InterlockedExchange(&s_gp_game_at, (LONG)GetTickCount());
    if (!logged) {
        logged = 1;
        MPLOG("[MPKEYS] the grenade picker drawn as the game's grenade wheel (%u kinds, team %u, pictures %08X)\n",
              n, team, table);
    }
}

int mp_keys_gpick_view(MpGrenadePick *v)
{
    int i;
    float t;
    if (!s_gp_up || GetTickCount() - (DWORD)s_gp_game_at < 250u)
        return 0;                       /* the game's own wheel shows it (mp_keys_gpick_list) */
    v->n = (int)s_gp_n;
    v->hot = (int)s_gp_hot;
    v->cur = (int)s_gp_cur;
    for (i = 0; i < v->n && i < MP_GPICK_MAX; i++)
        v->kind[i] = (unsigned)s_gp_kind[i];
    t = (float)(GetTickCount() - (DWORD)s_gp_t0) / 120.0f;
    v->fade = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return 1;
}

/* Let go of G: the kind pointed at becomes the slot's mode (the game's own write, 0x0032FAB0's,
 * on the grenade slot instead of the one in hand), unless it is the one already or still cooling
 * down. Nothing is switched or thrown. */
static void gp_close(const Me *m, long now)
{
    int hot = (int)s_gp_hot, mode;
    uint32_t s, rec, w;
    InterlockedExchange(&s_gp_up, 0);
    if (!m->inv || s_g_slot < 0 || hot < 0 || hot >= (int)s_gp_n)
        return;
    s = slot_at(m->inv, s_g_slot);
    rec = MEM32(s + 0x1Cu);
    mode = s_gp_mode[hot];
    if (!va_ok(rec) || mode >= (int)MEM32(rec + 0x10u)) {
        MPLOG("[MPKEYS] t=%ld G let go: the grenade slot changed, nothing picked\n", now);
        return;
    }
    if ((int)MEM32(s + 8u) == mode) {
        MPLOG("[MPKEYS] t=%ld G let go: kind %d kept (B kind 0x%02X)\n", now, mode, (unsigned)s_gp_kind[hot]);
        return;
    }
    if (MEMF(rec + 0xB0u + 0xD8u * (uint32_t)MEM32(s + 8u)) != 0.0f) {
        MPLOG("[MPKEYS] t=%ld G let go: the kind in effect is cooling down, kind %d kept\n", now,
              (int)MEM32(s + 8u));
        return;
    }
    MPLOG("[MPKEYS] t=%ld G let go: kind %d -> %d (B kind 0x%02X), the weapon in hand kept (slot %d)\n", now,
          (int)MEM32(s + 8u), mode, (unsigned)s_gp_kind[hot], m->cur);
    MEM32(s + 8u) = (uint32_t)mode;
    /* the HUD's weapon pictures look again (as the game's mode step does, wheels shut) */
    w = MEM32(m->inv + 0x284u);
    if (va_ok(w) && va_ok(MEM32(w + 0x44u)) && !mode_wheel_open(m))
        MEM8(MEM32(w + 0x44u) + 8u) = 1;
}

static void grenade_back(const Me *m, long now, const char *why)
{
    if (s_g_switched && m->inv && m->cur == s_g_slot && MEM8(slot_at(m->inv, s_g_prev))) {
        ask_slot(m, s_g_prev, why);
    } else {
        MPLOG("[MPKEYS] t=%ld grenade: stays (%s)\n", now, why);
    }
    s_g_switched = 0;
}

static void grenade_frame(const Me *m, int held, int was, int lr, long now)
{
    if (held && !was && s_g == G_IDLE) {
        unsigned id = m->n ? gm_set_now() ? gm_set_weapon(2) : s_grenade[m->n] : 0;    /* to-do 438 */
        int s = m->ready ? slot_of(m->inv, id) : -1;
        if (s < 0 || !MEM8(slot_at(m->inv, s))) {
            MPLOG("[MPKEYS] t=%ld G: %s\n", now, !m->ready ? "not now (no weapon set)"
                  : "no grenade slot");
            s_g = G_DONE;
        } else {
            s_g = G_DOWN;
            s_g_slot = s;
            s_g_prev = m->cur;
            s_g_down = now;
            s_g_switched = 0;
            MPLOG("[MPKEYS] t=%ld G down: %s, grenade slot %d (id %u, kind %d), weapon in hand slot %d\n",
                  now, s_class[m->n], s, id, (int)MEM32(slot_at(m->inv, s) + 8u), m->cur);
        }
    }
    switch (s_g) {
    case G_DOWN:
        if (!held) {
            /* a tap: now the grenade comes out (if it isn't in hand already) */
            if (!m->ready || !m->inv) {
                MPLOG("[MPKEYS] t=%ld G tap: not now (no weapon set)\n", now);
                s_g = G_IDLE;
                break;
            }
            {                           /* none of the picked kind left: nothing at all, the weapon stays */
                const uint32_t gs = slot_at(m->inv, s_g_slot), rec = MEM32(gs + 0x1Cu);
                const int kind = (int)MEM32(gs + 8u), left = va_ok(rec) ? gp_ammo(rec, kind) : -1;
                if (left == 0) {
                    MPLOG("[MPKEYS] t=%ld G tap: none of kind %d left, nothing (the weapon in hand stays, slot %d)\n",
                          now, kind, m->cur);
                    s_g = G_IDLE;
                    break;
                }
                MPLOG("[MPKEYS] t=%ld G tap: kind %d, %d left\n", now, kind, left);
            }
            s_g_prev = m->cur;
            s_g_switched = m->cur != s_g_slot;
            MPLOG("[MPKEYS] t=%ld G tap (%ld ms): %s\n", now, now - s_g_down,
                  s_g_switched ? "the grenade out" : "the grenade in hand already");
            if (log_on()) {             /* the kind in effect: its record's lock and cooldown, the character's state */
                const uint32_t gs = slot_at(m->inv, s_g_slot), rec = MEM32(gs + 0x1Cu);
                const int mode = (int)MEM32(gs + 8u);
                if (va_ok(rec))
                    MPLOG("[MPKEYS]   grenade slot %d kind %d of %u: +4 %u locked %u cooldown %.2f; slot bytes "
                          "%02X %02X %02X %02X; char state %X, model %X / %X\n", s_g_slot, mode, MEM32(rec + 0x10u),
                          MEM8(rec + 4u), MEM8(rec + 0x81u + 0xD8u * (uint32_t)mode),
                          (double)MEMF(rec + 0xB0u + 0xD8u * (uint32_t)mode), MEM8(gs), MEM8(gs + 1u), MEM8(gs + 0xCu),
                          MEM8(gs + 0xDu), MEM32(m->chr + 0xA4u), MEM32(m->aim + 0x2F8u), MEM32(m->aim + 0x2FCu));
            }
            if (s_g_switched)
                ask_slot(m, s_g_slot, "G");
            s_g = G_WAIT;
            s_g_until = now + G_OUT_MS;
            s_g_empty = 0;
            s_g_out_at = 0;
            s_g_moved = !s_g_switched;  /* in hand already: no change to wait for */
            s_g_st_was = -1;
            s_g_reasked = 0;
            s_g_still = 0;
        } else if (now - s_g_down >= G_HOLD_MS) {
            if (m->inv && gp_open(m, s_g_slot)) {
                MPLOG("[MPKEYS] t=%ld G held: the grenade picker (%ld kinds, kind %d in effect)\n", now,
                      (long)s_gp_n, (int)MEM32(slot_at(m->inv, s_g_slot) + 8u));
                s_g = G_PICK;
            } else {
                MPLOG("[MPKEYS] t=%ld G held: no kinds to pick\n", now);
                s_g = G_DONE;
            }
        }
        break;
    case G_WAIT:
        /* None left: the slot in hand with nothing out (aim +0x1F8 and +0xA0
         * 0; between putting one away and taking the next out it is 0 only a
         * moment). Only counted once the grenade slot is the one in hand and the
         * change has visibly begun (+0x1F8 3 putting the weapon before away, or 1
         * taking the grenade out): to-do 416, the user's real taps went back with
         * no throw, the count having run out while the change had not started
         * (seen with their 1.0.0b1 exe at 120 fps: "no grenade left" 0.4 s after the
         * slot changed, `_work\mp6\g416_old`). */
        {
            const int st = m->aim ? (int)MEM32(m->aim + 0x1F8u) : -1;
            if (st != s_g_st_was) {
                MPLOG("[MPKEYS] t=%ld G: out state %d (slot in hand %d, B kind 0x%02X; char state %X, model %X / %X)\n",
                      now, st, m->cur, m->aim ? MEM32(m->aim + 0xA0u) & 0x7Fu : 0u, MEM32(m->chr + 0xA4u),
                      m->aim ? MEM32(m->aim + 0x2F8u) : 0u, m->aim ? MEM32(m->aim + 0x2FCu) : 0u);
                s_g_st_was = st;
            }
            if (m->cur == s_g_slot && (st == 3 || st == 1))
                s_g_moved = 1;
            /* The weapon at rest (the character in an idle animation, char +0xA4 0x6F5 / 0x805 where a
             * weapon stance is 0x44E / 0x4B7 / 0x3EF): the step only cleared the out state (+0x1F8
             * 2 -> 0, no 3, the model +0x2F8 / +0x2FC unchanged) and the game never began the change
             * (2.4 s: `_work\mp6\g416_fix\class0`, `g416_fix3` classes 1 and 4; no throw). A second
             * step to the same slot changed nothing there, nor did one pull of the trigger (`g416_fix4`
             * class 0, char state 0x68A), so the right stick is wiggled (right, then left as long: no
             * turn left over) to end the idle. Once per tap, only while no change was seen. */
            if (s_g_switched && !s_g_moved && !s_g_reasked && m->inv && m->cur == s_g_slot && st == 0
                && !(MEM32(m->aim + 0xA0u) & 0x7Fu)) {
                if (!s_g_still)
                    s_g_still = now;
                else if (now - s_g_still >= G_REASK_MS) {
                    MPLOG("[MPKEYS] t=%ld G: nothing coming out for %ld ms (the weapon at rest, char state %X), "
                          "the right stick wiggled\n", now, now - s_g_still, MEM32(m->chr + 0xA4u));
                    s_g_wake = now;
                    s_g_reasked = 1;
                    s_g_until = now + G_OUT_MS;
                }
            } else {
                s_g_still = 0;
            }
        }
        if (m->inv && m->cur == s_g_slot && s_g_moved && !MEM32(m->aim + 0x1F8u) && !MEM32(m->aim + 0xA0u)) {
            if (!s_g_empty)
                s_g_empty = now;
        } else {
            s_g_empty = 0;
        }
        if (!m->inv || now >= s_g_until || (s_g_empty && now - s_g_empty >= G_EMPTY_MS)) {
            MPLOG("[MPKEYS] t=%ld G: %s, no throw (slot in hand %d, out %u, B kind 0x%02X)\n", now,
                  s_g_empty ? "no grenade left" : "the grenade not out", m->cur,
                  m->aim ? MEM32(m->aim + 0x1F8u) : 0u, m->aim ? MEM32(m->aim + 0xA0u) & 0x7Fu : 0u);
            grenade_back(m, now, "G, no throw");
            s_g = G_IDLE;
        } else if (m->ready && m->cur == s_g_slot && MEM32(m->aim + 0x1F8u) == 2u && grenade_out_kind(m)) {
            /* The grenade itself out. Not only "out" with the slot changed: just after the step the
             * weapon before is still out (+0x1F8 2, its B kind: the Demolisher's bazooka 0x53), and the
             * right trigger then fired nothing and the change went back with no throw (to-do 416, the
             * user's tap: "it switches to the grenade briefly and switches back to the previous weapon,
             * without throwing the grenade"; `_work\mp6\g416_new2`). */
            s_rt_until = now + G_RT_MS;
            s_g_until = now + G_RT_MS + G_AFTER_MS;
            s_g = G_THROW;
            MPLOG("[MPKEYS] t=%ld G: throw (kind %d, B kind 0x%02X)\n", now,
                  (int)MEM32(slot_at(m->inv, s_g_slot) + 8u), MEM32(m->aim + 0xA0u) & 0x7Fu);
        }
        break;
    case G_THROW:
        if (now >= s_g_until) {
            grenade_back(m, now, "G, after the throw");
            s_g = held ? G_DONE : G_IDLE;
        }
        break;
    case G_PICK:
        /* the mouse steers it (mp_keys_gpick_mouse); the movement keys walk (to-do 415) */
        (void)lr;
        if (!held || !m->inv) {
            gp_close(m, now);
            s_g = G_IDLE;
        }
        break;
    case G_DONE:
        if (!held)
            s_g = G_IDLE;
        break;
    }
}

static void weapon_key(const Me *m, int k, long now)
{
    unsigned id = m->n ? s_ids[m->n][k] : 0;
    int s;

    /* Gun Game (the user 2026-12-25: "Make it so 1 switches the user to their current weapon, and 2 switches to the
     * dagger"): whatever the class; the stage's weapon is slot 0 of its loadout, the Dagger slot 1 (alone in slot 0
     * at the last stage). */
    if (gm_gg() && k < 2 && m->inv)
        id = k == 0 ? slot_id(m->inv, 0) : ID_DAGGER;
    else if (m->inv && gm_mode_weapon(m->chr, 0) != 0xFFFFu)    /* to-do 439: the mode's own weapons, in their order */
        id = gm_mode_weapon(m->chr, k);
    else if (k < 3 && gm_set_now() && m->inv)   /* to-do 438: a weapon set's own two weapons and grenade, any class */
        id = gm_set_weapon(k);
    if (!m->ready) {
        MPLOG("[MPKEYS] t=%ld key %d: not now (%s)\n", now, k + 1,
              !m->n ? "no class" : "no weapon set / a wheel / a vehicle / busy");
        return;
    }
    /* The Sneeker's key 4: the other tool while one is in hand, else the one used last. */
    if (m->n == 6 && id == ID_HACK) {
        unsigned in_hand = slot_id(m->inv, m->cur), other;
        id = in_hand == ID_HACK ? ID_SNOOPA : in_hand == ID_SNOOPA ? ID_HACK : s_sneek_tool;
        other = id == ID_HACK ? ID_SNOOPA : ID_HACK;
        s = slot_of(m->inv, id);
        if ((s < 0 || !MEM8(slot_at(m->inv, s))) && other != in_hand)
            id = other;                 /* that one missing: the other */
        MPLOG("[MPKEYS] t=%ld key 4: Sneeker, %s in hand, %s wanted\n", now,
              in_hand == ID_HACK ? "the Hacking Device" : in_hand == ID_SNOOPA ? "the Snoopa"
              : "another weapon", id == ID_HACK ? "the Hacking Device" : "the Snoopa");
    }
    s = id ? slot_of(m->inv, id) : -1;
    if (s < 0) {
        MPLOG("[MPKEYS] t=%ld key %d: %s has no weapon there\n", now, k + 1, s_class[m->n]);
        return;
    }
    if (!MEM8(slot_at(m->inv, s))) {
        MPLOG("[MPKEYS] t=%ld key %d: %s's id %u (slot %d) not unlocked\n", now, k + 1,
              s_class[m->n], id, s);
        return;
    }
    if (s == m->cur) {
        if (id == ID_OPEN_HAND) {
            MPLOG("[MPKEYS] t=%ld key %d: Open Hand already, no mode\n", now, k + 1);
            return;
        }
        s_lt_until = now + LT_TAP_MS;
        MPLOG("[MPKEYS] t=%ld key %d: %s id %u in hand: mode (now %d)\n", now, k + 1,
              s_class[m->n], id, (int)MEM32(slot_at(m->inv, s) + 8u));
        return;
    }
    MPLOG("[MPKEYS] t=%ld key %d: %s slot %d -> %d (id %u)\n", now, k + 1, s_class[m->n],
          m->cur, s, id);
    ask_slot(m, s, k == 0 ? "key 1" : k == 1 ? "key 2" : k == 2 ? "key 3"
                   : k == 3 ? "key 4" : k == 4 ? "key 5" : "key 6");
}

void mp_keys_poll(int set)
{
    static int on_was, was[CONTROLS_MPK_COUNT], b_was;
    long now = now_ms();
    int held[CONTROLS_MPK_COUNT], k, kb0, pad_b, src, b, n;
    Me m;

    if (set != CONTROLS_MP) {
        if (on_was) {
            xbox_KbmForce(XBOX_KBM_Y, 0);
            xbox_KbmForce(XBOX_KBM_LT, 0);
            xbox_KbmForce(XBOX_KBM_RT, 0);
            xbox_KbmForce(XBOX_KBM_B, 0);
            xbox_KbmForce(XBOX_KBM_X, 0);
            xbox_KbmForce(XBOX_KBM_MOUSE_LSTICK, 0);
            xbox_KbmWheelApart(0);
        }
        s_wheel_apart = 0;
        s_g_lt = 0;
        InterlockedExchange(&s_gp_up, 0);
        on_was = 0;
        memset(was, 0, sizeof(was));
        b_was = 0;
        s_req = REQ_NONE;
        s_y_until = s_lt_until = s_rt_until = s_x_until = 0;
        s_g = G_IDLE;
        s_pr = PR_IDLE;
        InterlockedExchange(&s_pad_take, 0);
        InterlockedExchange(&s_notches, 0);
        tab_board_hold(0);
        return;
    }
    on_was = 1;
    kb0 = controls_keyboard_port() == 0;
    for (k = 0; k < CONTROLS_MPK_COUNT; k++)
        held[k] = key_held(k);
    tab_board_hold(held[CONTROLS_MPK_SCORES] && !overlay_menu_open());      /* to-do 544 */
    me_read(&m);
    if (m.n == 6 && m.inv) {            /* the Sneeker's tool in hand: key 4 brings it back */
        unsigned id = slot_id(m.inv, m.cur);
        if (id == ID_HACK || id == ID_SNOOPA)
            s_sneek_tool = id;
    } else if (!m.chr) {
        s_sneek_tool = ID_HACK;         /* out of a match: the Hacking Device first again */
    }
    if (s_req && now > s_req_until) {
        MPLOG("[MPKEYS] t=%ld %s: the game made no step (a gate of its own), dropped\n", now,
              s_req_why);
        s_req = REQ_NONE;
    }

    /* Keys 1-5, G and the wheel: the player on port 0 (the keyboard's slot 1). */
    if (kb0) {
        for (k = CONTROLS_MPK_SLOT1; k <= CONTROLS_MPK_SLOT5; k++)
            if (held[k] && !was[k])
                weapon_key(&m, k - CONTROLS_MPK_SLOT1, now);
        if (held[CONTROLS_MPK_NEXT] && !was[CONTROLS_MPK_NEXT])
            mp_keys_notch(1);
        if (held[CONTROLS_MPK_PREV] && !was[CONTROLS_MPK_PREV])
            mp_keys_notch(-1);
        grenade_frame(&m, held[CONTROLS_MPK_GRENADE], was[CONTROLS_MPK_GRENADE],
                      s_g == G_PICK || s_g == G_DOWN ? row_held("mp_move_right") - row_held("mp_move_left") : 0,
                      now);
        /* To-do 356: the Abilities key with the wheel on its own key: a tap of X
         * (held longer, the game would open the wheel) */
        if (held[CONTROLS_MPK_ABILITY] && !was[CONTROLS_MPK_ABILITY]) {
            s_x_until = now + X_TAP_MS;
            MPLOG("[MPKEYS] t=%ld Abilities: a tap of X\n", now);
        }
    }
    n = (int)InterlockedExchange(&s_notches, 0);
    if (n) {
        if (!kb0 || !m.ready) {
            MPLOG("[MPKEYS] t=%ld wheel %+d: not now\n", now, n);
        } else if (s_req) {
            mp_keys_notch(n);           /* after the step under way */
        } else {
            MPLOG("[MPKEYS] t=%ld wheel: %d notch(es) %s, %s slot %d\n", now, n < 0 ? -n : n,
                  n < 0 ? "previous" : "next", s_class[m.n], m.cur);
            ask_wheel(&m, n);
        }
    }

    /* The crouch key's B, and the Long Ranger's prone presses (keyboard on
     * port 0 and the controller's B there). */
    pad_b = (int)s_pad_b_in;
    src = (kb0 && held[CONTROLS_MPK_CROUCH] ? 1 : 0) | (pad_b ? 2 : 0);
    b = prone_frame(&m, src, kb0 && held[CONTROLS_MPK_PRONE], was[CONTROLS_MPK_PRONE], now);
    InterlockedExchange(&s_pad_b_out, b > 0);
    InterlockedExchange(&s_pad_take, b >= 0);
    if (b < 0)
        b = held[CONTROLS_MPK_CROUCH];  /* the key's own B, whatever port it is on */
    else if (!kb0)
        b = 0;
    if (b != b_was && log_on() && s_pr != PR_IDLE)
        MPLOG("[MPKEYS] t=%ld B %s (stance %u)\n", now, b ? "down" : "up",
              m.aim ? MEM32(m.aim + 0x530u) : 0u);
    b_was = b;

    xbox_KbmForce(XBOX_KBM_B, b);
    xbox_KbmForce(XBOX_KBM_Y, now < s_y_until);
    xbox_KbmForce(XBOX_KBM_X, now < s_x_until);
    xbox_KbmForce(XBOX_KBM_LT, now < s_lt_until || s_g_lt);
    xbox_KbmForce(XBOX_KBM_RT, now < s_rt_until);
    /* to-do 416: the hands at rest woken by a wiggle of the right stick (right, then left as long) */
    xbox_KbmForce(XBOX_KBM_RSTICK_RIGHT, now >= s_g_wake && now < s_g_wake + G_WAKE_MS);
    xbox_KbmForce(XBOX_KBM_RSTICK_LEFT, now >= s_g_wake + G_WAKE_MS && now < s_g_wake + 2 * G_WAKE_MS);
    /* To-do 358 (the user 2026-12-05: the wheel "no longer works when holding Left
     * trigger/X on keyboard while grenades are equipped for both mouse and keyboard"):
     * the mouse steers the game's mode wheel while it is open, as the weapon wheel's
     * key (Q) makes it steer that one; the left stick's keys move the same point
     * (toolkit kbm_pad.c), so letting go of X picks what they showed. */
    xbox_KbmForce(XBOX_KBM_MOUSE_LSTICK, kb0 && (s_g_lt || mode_wheel_open(&m)));
    /* To-do 415 (the user's look 2026-12-10 (day): "Can you make it so you can still walk while using the weapon
     * wheel?", then "please ensure it works with the grenade wheel (hold keyboard bind G), weapon fire mode wheel
     * (hold X on keyboard, ...) and ability wheel (hold F on keyboard, ...)"): every wheel keeps W/A/S/D walking; the
     * mouse's point goes into the wheels' own copy of the stick (mp_keys_wheel_stick) and the walk's "may move" test
     * leaves the open wheel out (mp_keys_wheel_walk). The keys no longer steer the fire-mode wheel (to-do 358's
     * extra): they walk, the mouse points. */
    s_wheel_apart = kb0 && wheel_walk_on();
    xbox_KbmWheelApart(s_wheel_apart);
    memcpy(was, held, sizeof(was));
}
