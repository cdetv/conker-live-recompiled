/*
 * Match awards and streaks (to-do 510; docs/SPEC.md 10.7 "Match awards and streaks"). The user, 2026-12-25: the awards
 * "Most kills; Most deaths; Longest life; Best streak"; a double kill is two "Within 4 seconds", a killing spree 5 kills
 * without dying; streaks show "In the kill list; from a spree up also big for the player who did it"; in all modes; bots
 * win awards too.
 *
 * Every machine sees every death: mp_kill_line_build 0x00260410 counts a byte per slot ([0x00779EA8 + slot]) down from
 * 30 once a character's energy is 0 and adds the kill list's line when it reaches 1, with the killer from the dead one's
 * controller. The byte then stays 1 until the character lives again, so a death counts on the change to 1 (two players
 * dead at once are both seen); its time is the countdown's start. The kills themselves are the match block's, the number
 * the boards show, so the awards and the board cannot disagree; our own count of the kill lines is only for the streaks
 * (and the console's `awards`, to compare).
 *
 * At the match's end each machine works the awards out; the host's then replace a joiner's (KIND_AWARDS, net_xnet.c):
 * a player who joined late did not see the first minutes. The message names players by network key, never by name.
 *
 * Threads: counting and deciding on the game thread; the results, the big messages and the names are read by the overlay
 * and written by the network's receiver, under s_lock (which never calls out).
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "recomp_types.h"
#include "game_modes.h"
#include "match_awards.h"
#include "ui_text.h"
#include "voice_chat.h"                 /* voice_board_up: a board was drawn a moment ago */

#define KILL_COUNT   0x00779EA8u        /* u8 per slot: the kill line's countdown, 30 .. 1, 0 = alive */
#define ENDING       0x00776541u        /* u8: the match is decided */
#define CLOCK        0x00849C30u        /* f32: the match's seconds */
#define FE_STATE     0x00776574u        /* 0xE = the results */
#define LEVEL_NOW    0x007FA1F8u
#define RESULTS_LV   0x47u
#define VIEWS_M1     0x0084A144u
#define LOCAL_IDX    0x00862CCBu        /* s8 x2: each local player's slot */
#define GAME_LANG    0x007FA1DCu

#define MULTI_S      4.0                /* kills this close make a double, triple, multi kill (the user) */
#define SPREE        5                  /* kills in one life: a killing spree (the user) ... */
#define UNSTOPPABLE  10                 /* ... and the next step (the plan's) */
#define NAMES_MS     500u               /* names and network keys read again this often */
#define SEND_MS      15000u             /* the host sends its awards this long after the match's end */
#define HEARD_EARLY  10000              /* a host's awards this many ms before our own end still belong to this match */
#define UNKNOWN      0xFFu

enum { EV_NONE, EV_DOUBLE, EV_TRIPLE, EV_MULTI, EV_SPREE, EV_UNSTOPPABLE };     /* the bigger wins */
static const char *const k_say[] = { "", N_("Double kill"), N_("Triple kill"), N_("Multi kill"), N_("Killing spree"),
                                     N_("Unstoppable") };
static const char *const k_log[MA_COUNT] = { "most kills", "most deaths", "longest life", "best streak" };

typedef struct {
    int there;                          /* a player holds the slot */
    int kills, counted, deaths, streak, best, multi;
    double kills_at, deaths_at, best_at;    /* when the number was reached (a tie: the first to reach it) */
    double last_kill, died_at;
    double life_at, longest;            /* life_at: this life's start, -1 = dead */
    uint8_t last;                       /* the countdown byte as last seen */
    uint8_t change;                     /* this death is Gun Game's class change: no death */
} Player;

static Player s_p[16];
static double s_now;                    /* seconds of this match as this machine saw them */
static float s_clock;
static int s_ran;                       /* frames of the match seen before its end */
static float s_joined;                  /* the match's clock at the first of them */
static DWORD s_names_at;

/* Under s_lock. */
static volatile LONG s_lock;
static char s_name[16][64];
static uint32_t s_key[16];              /* 0 = none, else bit 31 and the key */
static struct { int on, value; uint32_t key; char name[64]; } s_award[MA_COUNT];
static int s_decided, s_from_host;
static DWORD s_decided_at;
static uint8_t s_heard[MATCH_AWARDS_MSG];
static int s_nheard;
static DWORD s_heard_at;
static struct { int what, slot, shown; ULONGLONG at; } s_big[2];
static int s_views;

extern int conker_MpPauseOpen(void);    /* recomp_manual.c */
extern int conker_MpHudHidden(void);

static void lock(void)
{
    while (InterlockedCompareExchange(&s_lock, 1, 0) != 0)
        Sleep(0);
}

static void unlock(void)
{
    InterlockedExchange(&s_lock, 0);
}

/* The game's own language, as the kill list's other lines (the game thread only). */
static const char *tr(const char *en)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    const uint32_t lang = MEM32(GAME_LANG);
    return ui_text_in(lang < 7 ? codes[lang] : "", en);
}

static void player_clear(int p)
{
    memset(&s_p[p], 0, sizeof s_p[p]);
    s_p[p].last = UNKNOWN;
    s_p[p].life_at = -1.0;
    s_p[p].last_kill = -1000.0;
}

void match_awards_reset(void)
{
    int p;
    for (p = 0; p < 16; p++)
        player_clear(p);
    s_now = 0.0;
    s_ran = 0;
    s_names_at = 0;
    lock();
    memset(s_name, 0, sizeof s_name);
    memset(s_key, 0, sizeof s_key);
    memset(s_award, 0, sizeof s_award);
    memset(s_big, 0, sizeof s_big);
    s_decided = s_from_host = s_nheard = s_views = 0;
    unlock();
}

/* The players' names and network keys. A slot given to somebody else starts from nothing. (The key alone can change for
 * the same player: a copy that takes the game over becomes the host's id. The same name keeps his numbers.) */
static void names_read(void)
{
    uint32_t keys[16];
    char name[64];
    int p;

    gm_slot_keys(keys);
    for (p = 0; p < 16; p++) {
        if (!gm_slot_there(p))
            continue;
        if (keys[p] && s_key[p] && keys[p] != s_key[p]) {
            gm_slot_name_forget(p);
            gm_slot_name(p, name, sizeof name);
            if (strcmp(name, s_name[p])) {
                fprintf(stderr, "[AWARDS] slot %d is another player now: counted from nothing\n", p);
                player_clear(p);
            }
        } else {
            gm_slot_name(p, name, sizeof name);
        }
        lock();
        if (keys[p]) {
            int q;
            /* One key, one player: the host's (FFFF) goes to whoever takes the game over, and the slot of the one who left
             * still had it: a joiner's awards then named him (to-do 444's step 5, 2026-12-31). */
            for (q = 0; q < 16; q++)
                if (q != p && s_key[q] == keys[p])
                    s_key[q] = 0;
            s_key[p] = keys[p];
        }
        if (name[0])
            memcpy(s_name[p], name, sizeof name);
        unlock();
    }
}

static void say(int k, int ev, int streak)
{
    char line[192];
    int v;

    snprintf(line, sizeof line, tr(N_("%s: %s")), s_name[k], tr(k_say[ev]));
    fprintf(stderr, "[AWARDS] slot %d (%s): %s (%d in this life)\n", k, s_name[k], k_say[ev], streak);
    if (s_name[k][0])
        gm_kill_list_say(line);
    if (ev < EV_SPREE)
        return;
    for (v = 0; v < 2 && v <= (int)MEM32(VIEWS_M1); v++)
        if ((int8_t)MEM8(LOCAL_IDX + (uint32_t)v) == k) {
            lock();
            s_big[v].what = ev;
            s_big[v].slot = k;
            s_big[v].at = GetTickCount64();
            unlock();
        }
}

/* The deaths since the last frame; at_end: those whose line has not come yet too, and nothing said about them. */
static void deaths_read(int at_end)
{
    int dead[16], n = 0, i, p, ev[16] = { 0 };

    for (p = 0; p < 16; p++) {
        Player *q = &s_p[p];
        const uint8_t b = MEM8(KILL_COUNT + (uint32_t)p), was = q->last;
        if (!q->there)
            continue;
        if (b > 1u && (was <= 1u || was == UNKNOWN)) {
            q->died_at = s_now;
            q->change = (uint8_t)gm_slot_class_change(p);
        }
        if (b == 1u && was == 0u) {     /* the whole countdown within one frame */
            q->died_at = s_now;
            q->change = 0;
        }
        if ((b == 1u && was != 1u && was != UNKNOWN) || (at_end && b > 1u))
            if (!q->change && !gm_slot_class_change(p))
                dead[n++] = p;
        q->last = b;
        if (q->life_at < 0.0 && b == 0u && gm_slot_alive(p)) {
            q->life_at = s_now;
            q->streak = 0;
        }
    }
    /* first the kills, then the deaths: two who killed each other both have theirs */
    for (i = 0; i < n; i++) {
        const int v = dead[i], k = gm_slot_killer(v);
        const double at = s_p[v].died_at;
        Player *q;
        if (k < 0 || k >= 16 || k == v || !s_p[k].there || gm_slot_same_side(k, v))
            continue;                   /* a fall, his own grenade, a teammate */
        q = &s_p[k];
        q->counted++;
        q->multi = at - q->last_kill <= MULTI_S ? q->multi + 1 : 1;
        q->last_kill = at;
        if (q->multi >= 2 && q->multi <= 4 && ev[k] < EV_DOUBLE + q->multi - 2)
            ev[k] = EV_DOUBLE + q->multi - 2;
        if (q->life_at < 0.0)
            continue;                   /* dead himself already (his grenade): no part of a life's streak */
        if (++q->streak > q->best) {
            q->best = q->streak;
            q->best_at = at;
        }
        if (q->streak == SPREE && ev[k] < EV_SPREE)
            ev[k] = EV_SPREE;
        if (q->streak == UNSTOPPABLE)
            ev[k] = EV_UNSTOPPABLE;
    }
    if (!at_end)
        for (p = 0; p < 16; p++)
            if (ev[p])
                say(p, ev[p], s_p[p].streak);
    for (i = 0; i < n; i++) {
        Player *q = &s_p[dead[i]];
        q->deaths++;
        q->deaths_at = q->died_at;
        if (q->life_at >= 0.0 && q->died_at - q->life_at > q->longest)
            q->longest = q->died_at - q->life_at;
        q->life_at = -1.0;
        q->streak = 0;
    }
}

/* Under s_lock. The host's awards in place of ours, once the match is over here too. A player this machine doesn't have
 * leaves our own line. */
static void heard_use(void)
{
    int i, n, used = 0, named = 0;

    if (!s_decided || !s_nheard || (int32_t)(s_heard_at - s_decided_at) < -HEARD_EARLY)
        return;
    n = s_heard[1];
    for (i = 0; i < n; i++) {
        const uint8_t *e = s_heard + 2 + 6 * i;
        const uint32_t key = 0x80000000u | (uint32_t)e[1] << 8 | (uint32_t)e[2] << 16 | e[3];
        int p;
        if (e[0] >= MA_COUNT)
            continue;
        named |= 1 << e[0];
        for (p = 0; p < 16 && s_key[p] != key; p++)
            ;
        if (p == 16 || !s_name[p][0])
            continue;
        s_award[e[0]].on = 1;
        s_award[e[0]].value = e[4] | e[5] << 8;
        s_award[e[0]].key = key;
        memcpy(s_award[e[0]].name, s_name[p], sizeof s_name[p]);
        used++;
    }
    for (i = 0; used && i < MA_COUNT; i++)
        if (!(named >> i & 1))
            s_award[i].on = 0;          /* the host says nobody earned it */
    if (used && !s_from_host) {
        s_from_host = 1;
        fprintf(stderr, "[AWARDS] the host's awards taken (%d)\n", used);
    }
}

/* The match is over: the four awards from this machine's own numbers (nothing of the game's read here). */
static void decide(void)
{
    int a, p, any_death = 0;

    for (p = 0; p < 16; p++)
        any_death += s_p[p].deaths;
    lock();
    for (a = 0; a < MA_COUNT; a++) {
        int best = -1;
        double bv = 0.0, bt = 0.0;
        for (p = 0; p < 16; p++) {
            const Player *q = &s_p[p];
            double v = 0.0, t = 0.0;
            if (!q->there)
                continue;
            if (a == MA_KILLS) {
                v = q->kills;
                t = q->kills_at;
            } else if (a == MA_DEATHS) {
                v = q->deaths;
                t = q->deaths_at;
            } else if (a == MA_STREAK) {
                v = q->best;
                t = q->best_at;
            } else {
                v = q->longest;
                if (q->life_at >= 0.0 && s_now - q->life_at > v)
                    v = s_now - q->life_at;     /* still going */
            }
            if (best < 0 || v > bv || (v == bv && t < bt)) {
                best = p;
                bv = v;
                bt = t;
            }
        }
        s_award[a].on = best >= 0 && bv >= (a == MA_STREAK ? 2.0 : 1.0) && (a != MA_LIFE || any_death)
                        && s_name[best][0];     /* an award nobody earned is left out */
        if (!s_award[a].on)
            continue;
        s_award[a].value = bv > 65535.0 ? 65535 : (int)bv;
        s_award[a].key = s_key[best];
        memcpy(s_award[a].name, s_name[best], sizeof s_name[best]);
        fprintf(stderr, "[AWARDS] %s: slot %d (%s) %d\n", k_log[a], best, s_name[best], s_award[a].value);
    }
    s_decided = 1;
    s_decided_at = GetTickCount();
    memset(s_big, 0, sizeof s_big);
    heard_use();
    unlock();
}

void match_awards_frame(void)
{
    const DWORD now = GetTickCount();
    float c;
    int p, v, shown[2] = { 0, 0 }, open;

    if (!g_xbox_mem_offset || s_decided)
        return;
    if (!gm_match_live()) {
        /* the results began before a frame saw the end (a joiner's last frames): from the numbers kept */
        if (s_ran && MEM32(FE_STATE) == 0xEu)
            decide();
        return;
    }
    c = MEMF(CLOCK);
    if (!s_ran) {
        if (MEM8(ENDING))
            return;                     /* joined into the end: only the host knows, and nothing to show it with */
        s_joined = c;
        s_clock = c;
    }
    /* a joiner's clock jumps to the host's now and then, and a pause stops it: only small steps forward count */
    if (c > s_clock)
        s_now += c - s_clock < 0.5f ? (double)(c - s_clock) : 0.0;
    s_clock = c;
    for (p = 0; p < 16; p++) {
        s_p[p].there = gm_slot_there(p);
        if (s_p[p].there) {
            const int k = gm_slot_kills(p);
            if (k != s_p[p].kills) {
                s_p[p].kills = k;
                s_p[p].kills_at = s_now;
            }
        }
    }
    if (!s_ran || now - s_names_at >= NAMES_MS || MEM8(ENDING)) {
        s_names_at = now;
        names_read();
    }
    s_ran = 1;
    deaths_read(MEM8(ENDING) != 0);
    if (MEM8(ENDING)) {
        decide();
        return;
    }
    open = conker_MpPauseOpen() || conker_MpHudHidden() || gm_showing_winner();
    for (v = 0; v < 2; v++)
        shown[v] = s_big[v].what && !open && gm_slot_alive(s_big[v].slot);
    lock();
    s_views = MEM32(VIEWS_M1) ? 2 : 1;
    s_big[0].shown = shown[0];
    s_big[1].shown = shown[1];
    unlock();
}

/* [0] version 1, [1] how many, then 6 bytes each: the award, its player's key (id u16 LE, local player), the value (u16
 * LE). */
int match_awards_fill(uint8_t *out, int cap)
{
    int a, n = 2;

    lock();
    if (s_decided && GetTickCount() - s_decided_at < SEND_MS) {
        for (a = 0; a < MA_COUNT && n + 6 <= cap; a++) {
            const uint32_t key = s_award[a].key;
            if (!s_award[a].on || !key)
                continue;
            out[n++] = (uint8_t)a;
            out[n++] = (uint8_t)(key >> 8);
            out[n++] = (uint8_t)(key >> 16);
            out[n++] = (uint8_t)key;
            out[n++] = (uint8_t)s_award[a].value;
            out[n++] = (uint8_t)(s_award[a].value >> 8);
        }
        out[0] = 1;
        out[1] = (uint8_t)((n - 2) / 6);
    }
    unlock();
    return n > 2 ? n : 0;
}

void match_awards_heard(const uint8_t *p, int len)
{
    if (len < 2 || p[0] != 1u || len < 2 + 6 * p[1] || 2 + 6 * p[1] > (int)sizeof s_heard)
        return;
    lock();
    memcpy(s_heard, p, (size_t)(2 + 6 * p[1]));
    s_nheard = 2 + 6 * p[1];
    s_heard_at = GetTickCount();
    heard_use();
    unlock();
}

int match_awards_board(MatchAward out[MA_COUNT])
{
    static const int order[MA_COUNT] = { MA_KILLS, MA_STREAK, MA_LIFE, MA_DEATHS };
    int i, n = 0;

    if (!s_decided || !g_xbox_mem_offset || MEM32(FE_STATE) != 0xEu || MEM32(LEVEL_NOW) != RESULTS_LV
        || !voice_board_up())
        return 0;
    lock();
    for (i = 0; i < MA_COUNT; i++) {
        const int a = order[i];
        if (!s_award[a].on)
            continue;
        out[n].kind = a;
        out[n].value = s_award[a].value;
        memcpy(out[n++].name, s_award[a].name, sizeof s_award[a].name);
    }
    unlock();
    return n;
}

int match_awards_big(int view, int *views, int *spree, float *age)
{
    int up = 0;

    if (view < 0 || view > 1)
        return 0;
    lock();
    if (s_big[view].what && s_big[view].shown) {
        *age = (float)(GetTickCount64() - s_big[view].at) / 1000.0f;
        *spree = s_big[view].what == EV_UNSTOPPABLE ? 2 : 1;
        *views = s_views;
        up = *age < MATCH_AWARDS_BIG_S;
    }
    unlock();
    return up;
}

/* Line 0 the match, 1-16 the players (an empty slot gives an empty text), 17-20 the awards. */
int match_awards_line(int n, char *out, size_t size)
{
    out[0] = 0;
    if (n < 0 || n > 16 + MA_COUNT)
        return 0;
    if (n == 0) {
        if (!s_ran)
            snprintf(out, size, "No match counted yet");
        else
            snprintf(out, size, "%s, %.0f s counted%s", s_decided ? s_from_host ? "Over, the host's awards"
                     : "Over, this copy's own awards" : "Running", s_now,
                     s_joined > 5.0f ? " (joined late: deaths, lives and streaks from there on)" : "");
        return 1;
    }
    lock();
    if (n <= 16) {
        const Player *q = &s_p[n - 1];
        if (s_ran && q->there)
            snprintf(out, size, "%2d %s: kills %d (kill lines %d), deaths %d, streak %d, best %d, longest life %.0f s, "
                     "this life %.0f s", n - 1, s_name[n - 1], q->kills, q->counted, q->deaths, q->streak, q->best,
                     q->longest, q->life_at >= 0.0 ? s_now - q->life_at : 0.0);
    } else if (s_decided && s_award[n - 17].on) {
        snprintf(out, size, "Award, %s: %s %d", k_log[n - 17], s_award[n - 17].name, s_award[n - 17].value);
    }
    unlock();
    return 1;
}
