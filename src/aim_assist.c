/* The multiplayer aim assist on / off (to-do 378; aim_assist.h).
 *
 * The user (2026-12-06): "The game has a built in aim assist in the multiplayer mode. I want to make this toggleable
 * ... Have it off by default for keyboard, and on by default for controllers ... when hosting a game, add an "Allow
 * Aim Assist" toggle to the X configure menu, off by default ... If off, aim assist does not work for that game
 * regardless of client settings." (docs/game-style-menus.md 18.)
 *
 * The game's assist (conker-notes "the multiplayer aim assist"): the human look routine 0x002F99A0 calls 0x002F9FC0
 * (esi = the look record + 0x84; [esi] = the character), which holds an enemy near the aim line and writes the
 * slow-down (+0x34 from esi) and the pull (+0x38 strength x +0x3C angle) the look then applies. Its wrapper
 * (recomp_manual.c) asks aim_assist_frame each call: off skips it and zeroes those outputs, so neither the slow-down
 * nor the pull happens. Per local player (the camera that follows the character): on = (a local match, or the host
 * allows it) and the player's own value for the device they use now (controls_player_kbm: keyboard and mouse, else
 * the controller). RECOMP_AIM_ASSIST=0 / 1 forces it for tests. An [AIMASSIST] line when a player's state changes.
 */
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "aim_assist.h"
#include "controls.h"
#include "mp_profiles.h"

#define CAMERAS     0x008470DCu         /* the four cameras, 0x770 each; +0x3E0 the character it follows */
#define CAM_SIZE    0x770u
#define NETWORKED   0x00863D11u         /* u8: a System Link / online game (task_mp_update's test) */

#define WHY_FORCED  0
#define WHY_HOST    1
#define WHY_KEYS    2
#define WHY_PAD     3
#define WHY_OTHER   4

#define HOST_FLAG   0x00862C5Cu         /* u8: this copy hosts the session */
#define SESSION     0x00863D08u         /* 0 none, 1 joining, 2 lobby, 3 match, 4 leaving, 5 Create */

static volatile LONG s_host_allows;     /* this copy's own Allow Aim Assist, when it hosts (step 5) */
static volatile LONG s_rules = -1;      /* the host's choice as a joiner heard it (net_xnet KIND_RULES); -1 none */
static int s_host_loaded;               /* this copy hosts: its choice read from player 1's profile this session */
static int s_host_kept;                 /* ... or the old host's, whose match it took over (to-do 470) */
static LONG s_host_own;                 /* ... its own one as it was before that */
static int s_force = -2;                /* RECOMP_AIM_ASSIST: -1 not set, 0 off, 1 on */
static int s_logged[5] = { -1, -1, -1, -1, -1 };   /* per local player (4: not one), on * 8 + why */

static int guest_ok(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u;
}

static int force(void)
{
    if (s_force == -2) {
        const char *e = getenv("RECOMP_AIM_ASSIST");
        s_force = e && (*e == '0' || *e == '1') ? *e - '0' : -1;
        if (s_force >= 0)
            fprintf(stderr, "[AIMASSIST] forced %s for every player (RECOMP_AIM_ASSIST=%d)\n",
                    s_force ? "on" : "off", s_force);
    }
    return s_force;
}

/* The local player whose camera follows the character (-1 none). */
static int player_of(uint32_t chr)
{
    const uint32_t base = MEM32(CAMERAS);
    int p;
    if (!guest_ok(base) || !chr)
        return -1;
    for (p = 0; p < 4; p++)
        if (MEM32(base + (uint32_t)p * CAM_SIZE + 0x3E0u) == chr)
            return p;
    return -1;
}

/* ---- the profile's two values (step 3) ----------------------------------------------------------------
 *
 * Each local player's loaded profile ([0x00862CD0 + 4p], p 0 / 1; its shown name at +8) has its values in a file of ours in
 * its folder (mp_profiles_aim_read: saves\<folder>\aim_assist.ini; defaults keyboard and mouse Off, controller On).
 * Kept per player on the game thread; read again when the player's profile changes or a value was written
 * (aim_assist_profiles_changed, any thread). */
#define PROFILES    0x00862CD0u
#define NAME_MAX    40

typedef struct {
    uint16_t name[NAME_MAX];            /* the profile's name as loaded (wide), "" none */
    char folder[128];                   /* its folder, "" not found */
    int keys, pad;                      /* its two values */
    LONG gen;                           /* s_gen when read */
} Cached;

static Cached s_cache[4];
static volatile LONG s_gen = 1;

/* The loaded profile's wide name for local player p (0 = none). */
static uint32_t profile_name(int p)
{
    uint32_t prof, name;
    if (p < 0 || p > 1)                 /* the game keeps two (its options engine 0x0026AE10 the same way) */
        return 0;
    prof = MEM32(PROFILES + 4u * (uint32_t)p);
    if (!guest_ok(prof))
        return 0;
    name = MEM32(prof + 8u);
    return guest_ok(name) && MEM16(name) ? name : 0;
}

/* Game thread: player p's values, up to date. */
static Cached *cache_of(int p)
{
    Cached *c;
    uint32_t name;
    char utf8[3 * NAME_MAX + 1];
    int i, o = 0, same = 1;
    if (p < 0 || p > 3)
        return NULL;
    c = &s_cache[p];
    name = profile_name(p);
    for (i = 0; i < NAME_MAX; i++) {
        const uint16_t ch = name && i + 1 < NAME_MAX ? MEM16(name + 2u * (uint32_t)i) : 0;
        if (ch != c->name[i])
            same = 0;
        if (!ch)
            break;
    }
    if (same && c->gen == s_gen)
        return c;
    memset(c, 0, sizeof *c);
    c->gen = s_gen;
    c->keys = MP_AIM_KEYS_DEFAULT;
    c->pad = MP_AIM_PAD_DEFAULT;
    if (!name)
        return c;
    for (i = 0; i + 1 < NAME_MAX && MEM16(name + 2u * (uint32_t)i); i++) {
        const uint32_t ch = MEM16(name + 2u * (uint32_t)i);
        c->name[i] = (uint16_t)ch;
        if (ch < 0x80) {
            utf8[o++] = (char)ch;
        } else if (ch < 0x800) {
            utf8[o++] = (char)(0xC0 | ch >> 6);
            utf8[o++] = (char)(0x80 | (ch & 0x3F));
        } else {
            utf8[o++] = (char)(0xE0 | ch >> 12);
            utf8[o++] = (char)(0x80 | (ch >> 6 & 0x3F));
            utf8[o++] = (char)(0x80 | (ch & 0x3F));
        }
    }
    utf8[o] = 0;
    if (mp_profiles_folder_of(utf8, c->folder, (int)sizeof c->folder))
        mp_profiles_aim_read(c->folder, &c->keys, &c->pad);
    fprintf(stderr, "[AIMASSIST] player %d's profile %s (%s): keyboard and mouse %s, controller %s\n", p + 1, utf8,
            c->folder[0] ? c->folder : "no folder found: the defaults", c->keys ? "on" : "off",
            c->pad ? "on" : "off");
    return c;
}

void aim_assist_profiles_changed(void)
{
    InterlockedIncrement(&s_gen);
}

int aim_assist_player_value(int player, int kbm, int *saved)
{
    const Cached *c = cache_of(player);
    if (saved)
        *saved = c && c->folder[0];
    if (!c)
        return kbm ? MP_AIM_KEYS_DEFAULT : MP_AIM_PAD_DEFAULT;
    return kbm ? c->keys : c->pad;
}

int aim_assist_player_set(int player, int kbm, int on)
{
    Cached *c = cache_of(player);
    char err[200];
    if (!c || !c->folder[0])
        return -1;
    if (mp_profiles_aim_write(c->folder, kbm ? on : c->keys, kbm ? c->pad : on, err, (int)sizeof err)) {
        fprintf(stderr, "[AIMASSIST] %s\n", err);
        return -1;
    }
    aim_assist_profiles_changed();
    return on ? 1 : 0;
}

/* The player's own value for the device they use now. */
static int own_value(int player, int *why)
{
    const int keys = player >= 0 && controls_player_kbm(player);
    *why = keys ? WHY_KEYS : WHY_PAD;
    return aim_assist_player_value(player, keys, NULL);
}

static int decide(int player, int *why)
{
    const int f = force();
    if (f >= 0) {
        *why = WHY_FORCED;
        return f;
    }
    if (MEM8(NETWORKED) && !aim_assist_game_allows()) {
        *why = WHY_HOST;
        return 0;
    }
    if (player < 0) {
        *why = WHY_OTHER;               /* not a local player's camera: the game's own */
        return 1;
    }
    return own_value(player, why);
}

static const char *const why_text[] = {
    "forced (RECOMP_AIM_ASSIST / the console's aimassist)", "the host does not allow it",
    "keyboard and mouse: the player's value", "controller: the player's value",
    "not a local player's camera: the game's own",
};

int aim_assist_frame(uint32_t chr)
{
    const int p = player_of(chr);
    int why = WHY_OTHER;
    const int on = decide(p, &why);
    const int slot = p >= 0 ? p : 4;
    if (s_logged[slot] != on * 8 + why) {
        s_logged[slot] = on * 8 + why;
        if (p >= 0)
            fprintf(stderr, "[AIMASSIST] player %d: %s (%s; %s game)\n", p + 1, on ? "on" : "off", why_text[why],
                    MEM8(NETWORKED) ? "a networked" : "a local");
        else
            fprintf(stderr, "[AIMASSIST] character %08X (kind %08X, port %u, model %08X; no local camera follows "
                    "it): %s (%s; %s game)\n", chr, guest_ok(chr) ? MEM32(chr + 0x64u) : 0u,
                    guest_ok(chr) ? MEM16(chr + 0x60u) : 0u, guest_ok(chr) ? MEM32(chr + 0x68u) : 0u,
                    on ? "on" : "off", why_text[why], MEM8(NETWORKED) ? "a networked" : "a local");
    }
    return on;
}

/* The pull at the Xbox's strength (the user 2026-12-06, asked about frame rates above 30, relayed by a side session:
 * "Keep the xbox strength."). The look adds +0xBC x +0xC0 (the strength times the angle) to the turn every frame,
 * not times dt: at 30 fps a fraction k = +0xBC of the angle a frame, so the angle left after a second is
 * (1 - k)^30. At a step s = [0x007FA24C] (dt x 30: 0.5 at 60 fps) the fraction 1 - (1 - k)^s a frame leaves the same
 * after a second. Only above 30 fps (s < 1), as the bots' 30 fps fixes; the slow-down is a ratio of the stick's own
 * dt-scaled turn and needs none. RECOMP_AIM_PULL30=0: the game's per-frame strength. */
void aim_assist_pull_xbox(uint32_t a)
{
    static int on = -1;
    const float step = MEMF(0x007FA24Cu), k = MEMF(a + 0x38u);
    if (on < 0) {
        const char *e = getenv("RECOMP_AIM_PULL30");
        on = !(e && *e == '0');
        fprintf(stderr, "[AIMASSIST] the pull %s\n", on ? "at the Xbox's 30 fps strength at any frame rate"
                : "per frame as the game has it (RECOMP_AIM_PULL30=0)");
    }
    if (!on || !(step > 0.0f && step < 0.999f) || !(k > 0.0f && k < 1.0f))
        return;
    MEMF(a + 0x38u) = 1.0f - powf(1.0f - k, step);
}

void aim_assist_host_set(int allows)
{
    if (InterlockedExchange(&s_host_allows, allows ? 1 : 0) != (allows ? 1 : 0))
        fprintf(stderr, "[AIMASSIST] the host's Allow Aim Assist: %s\n", allows ? "on" : "off");
}

int aim_assist_host_allows(void)
{
    return (int)s_host_allows;
}

/* Step 5: the host's choice in a System Link / online game. The host uses its own (X Configure's Allow Aim Assist,
 * remembered in player 1's profile) and sends it to every peer (net_xnet KIND_RULES, every 500 ms); a joiner uses
 * what it heard, Off until it hears anything (the user's default). */
int aim_assist_game_allows(void)
{
    return MEM8(HOST_FLAG) ? s_host_allows != 0 : s_rules == 1;
}

void aim_assist_rules_heard(int on)
{
    const LONG v = on ? 1 : 0;
    if (!MEM32(SESSION))
        return;                         /* still finding the game (the host's hello came first): not yet */
    if (InterlockedExchange(&s_rules, v) != v)
        fprintf(stderr, "[AIMASSIST] the host's Allow Aim Assist heard: %s\n", v ? "on" : "off");
}

int aim_assist_host_remembered(void)
{
    const Cached *c = cache_of(0);
    const int v = c && c->folder[0] ? mp_profiles_aim_host_read(c->folder) : MP_AIM_HOST_DEFAULT;
    if (s_host_kept)
        return s_host_allows != 0;      /* a match taken over: the old host's choice */
    fprintf(stderr, "[AIMASSIST] Allow Aim Assist as host: %s (player 1's profile %s)\n", v ? "on" : "off",
            c && c->folder[0] ? c->folder : "(none: the default)");
    aim_assist_host_set(v);
    return v;
}

/* To-do 470 (net_rules.c): the choice heard from the host that leaves becomes this copy's, not its profile's, for the
 * rest of that match; 0 = that is over (the profile's is read again), or this copy did not take the game over. */
void aim_assist_host_keep(int on)
{
    if (on && s_rules >= 0 && !s_host_kept) {
        s_host_own = s_host_allows;
        aim_assist_host_set(s_rules == 1);
    } else if (!on && s_host_kept)
        aim_assist_host_set((int)s_host_own);
    s_host_kept = s_host_loaded = on && s_rules >= 0;
}

void aim_assist_session_frame(int hosting, int in_session)
{
    if (hosting && !s_host_loaded) {
        s_host_loaded = 1;
        aim_assist_host_remembered();
    } else if (!hosting) {
        s_host_loaded = s_host_kept = 0;
    }
    if (!in_session && s_rules >= 0) {
        InterlockedExchange(&s_rules, -1);
        fprintf(stderr, "[AIMASSIST] out of the session: the host's choice forgotten\n");
    }
}

const char *aim_assist_profile_folder(int p)
{
    const Cached *c = cache_of(p);
    return c ? c->folder : "";
}

void aim_assist_host_choose(int on)
{
    const Cached *c = cache_of(0);
    char err[200];
    aim_assist_host_set(on);
    if (c && c->folder[0] && mp_profiles_aim_host_write(c->folder, on, err, (int)sizeof err))
        fprintf(stderr, "[AIMASSIST] %s\n", err);
}

int aim_assist_state(int player, int *host_off)
{
    int why = WHY_OTHER;
    const int on = decide(player, &why);
    if (host_off)
        *host_off = why == WHY_HOST;
    return on;
}

void aim_assist_force(int f)
{
    force();                            /* the environment read first, so this wins */
    s_force = f < 0 ? -1 : f ? 1 : 0;
    fprintf(stderr, "[AIMASSIST] %s (the console)\n",
            s_force < 0 ? "each player's own setting" : s_force ? "forced on" : "forced off");
}

void aim_assist_status(char *out, int n)
{
    int p, o = 0, why;
    const uint32_t base = MEM32(CAMERAS);
    o += snprintf(out + o, (size_t)(n - o), "%s game%s%s", MEM8(NETWORKED) ? "a networked" : "a local",
                  MEM8(NETWORKED) ? (aim_assist_game_allows() ? ", the host allows it"
                                     : ", the host does not allow it") : "",
                  force() >= 0 ? (s_force ? ", forced on" : ", forced off") : "");
    for (p = 0; p < 4 && o < n - 1; p++) {
        const uint32_t chr = guest_ok(base) ? MEM32(base + (uint32_t)p * CAM_SIZE + 0x3E0u) : 0;
        int on;
        if (!guest_ok(chr))
            continue;
        on = decide(p, &why);
        o += snprintf(out + o, (size_t)(n - o), "; player %d: %s (%s)", p + 1, on ? "on" : "off", why_text[why]);
        if (p < 2 && o < n - 1) {
            const Cached *c = cache_of(p);
            o += snprintf(out + o, (size_t)(n - o), ", profile folder %s: keyboard and mouse %s, controller %s",
                          c && c->folder[0] ? c->folder : "(none: the defaults)", c && c->keys ? "on" : "off",
                          !c || c->pad ? "on" : "off");
        }
    }
}
