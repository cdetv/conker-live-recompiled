/* Votes on servers (to-do 430; votes.h; SPEC 10.11).
 *
 * The user (2026-12-12): "In addition to map vote add vote skip for maps and vote kick against other players in case an
 * admin is not around (all toggleable in server settings)". Their answers (2026-12-25): "Everyone in the game" may vote,
 * "More than half, at least 2" yes votes, a kicked player is out "10 minutes", a skipped match is "A draw, with the results
 * board", the map vote is "3 random maps plus Same map again, 20 seconds".
 *
 * The host counts; everybody else only asks and shows what the host says. One message kind (net_xnet.c KIND_VOTE), sent
 * straight between a joiner and the host (always directly connected, also in a Public game):
 *   a joiner to the host, again every AGAIN_MS until the host's word carries its number (the network may lose any of it):
 *     [0] 1, [1] what (W_ASK, W_YES, W_NO), [2] type, [3] the vote's number, [4..7] the player's network id, [8] the choice,
 *     [10..11] its number
 *   the host to a joiner, every AGAIN_MS while there is something to say:
 *     [0] 1, [1] W_STATE, [2] type, [3] the vote's number (0 none), [4..7] the player's id, [8] phase, [9] yes votes,
 *     [10] votes needed, [11] seconds left, [12..13] his last number taken, [14] VR_* (his ask refused), [15] the map that won
 *     (0xFF none), [16..19] the maps, [20..23] their votes, [24] no votes
 * The voter is always the sender (his proof checked by net_xnet.c), never a field; one vote a machine, so a split screen
 * counts once. The host's own copy goes the same way without the network, so it shows and votes like any other.
 *
 * Answering (the user 2026-12-27: "Make it so 7-8-9-0 allows you to make selections from the vote menus. (use 9 for yes and 0
 * for no) On controller, make it hold LB and a d-pad direction on dpad. (left for yes, right for no)"; the map vote: 7, 8, 9,
 * 0 from top to bottom, LB with one of the four directions, "one press votes"). Only while a vote waits for this copy's
 * answer; the game then gets neither those keys nor LB and the D-pad held with it. In place of the vote key (V / Black). The
 * question itself is a line of ours under the health bar (votes_draw.cpp).
 * A no does not change how many yes votes are needed; it ends the vote at once when too few players are left who could still say
 * yes. The first answer stands. Limits: one vote at a time; 60 s between two asks of one
 * player; 5 minutes until the same player can be voted on again after a "no"; none in a match's first 30 s; at most 4
 * messages a second from one machine. The host can't be voted out: he is the server.
 *
 * Threads: the game thread but for votes_ask_heard / votes_state_heard (net_xnet's drain, its lock held), votes_view (the
 * overlay) and the console's calls. s_lock is a leaf: nothing is called while it is held. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "game_modes.h"
#include "menu_page.h"                  /* conker_MenuCylGo */
#include "name_filter.h"
#include "net_rules.h"
#include "net_xnet.h"
#include "online_menus.h"
#include "photo_mode.h"                 /* overlay_menu_open */
#include "ui_text.h"
#include "votes.h"
#include "custom_maps.h"                /* to-do 444 */

#define SESSION       0x00863D08u       /* 2 lobby, 3 match, 4 leaving it */
#define GAME_TYPE     0x00863D04u       /* 2 System Link (our online too) */
#define HOST_FLAG     0x00862C5Cu
#define ENDING        0x00776541u       /* u8: the match is decided */
#define CLOCK         0x00849C30u       /* f32: the match's seconds */
#define MACHINES      0x00864EC8u       /* the other machines, 0xA50 each: +0 non-zero the host, +0x754 state, +0x758 players */
#define MACHINE_COUNT 0x00864EC1u       /* s8 */

#define W_ASK 1
#define W_YES 2
#define W_STATE 3
#define W_NO 4
enum { PH_NONE, PH_RUNS, PH_PASSED, PH_FAILED };
#define PH_WAITING 0x80u                /* with PH_PASSED: the voted map is still to be loaded */

#define AGAIN_MS      500u
#define ASK_GIVE_UP   5000u
#define RUN_MS        20000u            /* skip and kick */
#define MAP_MS        20000u            /* the user: "20 seconds" */
#define SHOW_MS       3000u             /* the result stays */
#define REFUSED_MS    4000u
#define ASK_EVERY_MS  60000u
#define AGAIN_KICK_MS 300000u           /* the same player, after a vote that failed */
#define EARLY_S       30.0f
#define KICK_FOR_MS   600000u           /* the user: "10 minutes" */
#define KICKED_NOTE_MS 9000u

/* ---- shared (s_lock) ---- */
typedef struct { uint32_t id; uint8_t b[VOTE_ASK_LEN]; } Ask;
static SRWLOCK s_lock = SRWLOCK_INIT;
static Ask s_in[16];                    /* what the players sent, for the next frame */
static int s_nin;
static struct { uint32_t id; DWORD at; int n; } s_rate[16];
static uint8_t s_st[VOTE_STATE_LEN];    /* the host's word */
static int s_have_st;
static DWORD s_st_at;
static VotesView s_view;                /* what this copy shows */
static int s_want_type = -1, s_want_answer, s_want_pick = -1;   /* the keys', the pad's, the console's, for the next frame:
                                                                    answer 1 yes, 2 no */
static uint32_t s_want_target;

/* ---- the host's (game thread) ---- */
typedef struct { uint32_t id; int choice; } Yes;
static struct {
    int num, type, phase, needed, nyes, nno, waiting, won;
    uint32_t target;
    DWORD at, ends, over;               /* when it began, runs out, was decided */
    Yes yes[16];
    uint32_t no[16];
    uint8_t map[4];
} s_v;
static struct { uint32_t id; uint16_t num; uint8_t why; int seen, asked; DWORD ack_at, asked_at; } s_who[24];
static struct { uint32_t id; DWORD at; } s_spared[8];      /* players a vote did not put out */
static uint32_t s_kick_id;              /* being put out: asked to leave, then dropped */
static DWORD s_kick_at, s_kick_sent;
static int s_dirty;
static int s_load = -1;                 /* the voted map to be loaded */
static DWORD s_load_at, s_load_press;
static int s_load_n;

/* ---- this copy as a player (game thread) ---- */
static struct { int on; uint8_t b[VOTE_ASK_LEN]; DWORD first, last; } s_req;
static uint16_t s_num;                  /* the number of its last message */
static int s_voted, s_voted_no;         /* the vote (its number) this copy voted in; it said no */
static int s_pick = -1;                 /* ... its map */
static int s_refused;
static DWORD s_refused_at;
static int s_cur;                       /* the vote now shown: its number, the name it is about */
static char s_cur_name[36];

static int guest_ok(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* ---- the machines of this game ---- */

static int networked(void)
{
    const uint32_t s = MEM32(SESSION);
    return net_system_link() && MEM32(GAME_TYPE) == 2u && (s == 2u || s == 3u || s == 4u);
}

static int hosting(void)
{
    return networked() && MEM8(HOST_FLAG) != 0;
}

/* The next machine with a player in this game from *k on, 0 = none (joining, timed out and leaving ones left out, as the
 * game counts its players: 0x00289250). */
static uint32_t machine_next(int *k)
{
    const int n = (int8_t)MEM8(MACHINE_COUNT);
    while (*k < n && *k < 15) {
        const uint32_t e = MACHINES + 0xA50u * (uint32_t)(*k)++, st = MEM32(e + 0x754u);
        if (st != 1u && st != 3u && st != 4u && (MEM8(e + 0x758u) & 3u) && net_xnet_machine_id(e))
            return e;
    }
    return 0;
}

static uint32_t machine_of(uint32_t id)
{
    uint32_t e;
    int k = 0;
    while ((e = machine_next(&k)) != 0)
        if (net_xnet_machine_id(e) == id)
            return e;
    return 0;
}

static uint32_t host_id(void)
{
    uint32_t e;
    int k = 0;
    if (MEM8(HOST_FLAG))
        return net_xnet_my_id();
    while ((e = machine_next(&k)) != 0)
        if (MEM8(e))
            return net_xnet_machine_id(e);
    return 0;
}

/* A machine's first player, as the others' names are shown: the filter applied, UTF-8 (the game's letters are Latin-1). */
static void machine_name(uint32_t e, char *out, size_t n)
{
    char raw[17], shown[17];
    size_t k = 0;
    int i;
    for (i = 0; e && i < 16 && MEM8(e + 0x794u + (uint32_t)i); i++)
        raw[i] = (char)MEM8(e + 0x794u + (uint32_t)i);
    raw[e ? i : 0] = 0;
    memcpy(shown, raw, sizeof shown);
    if (e && name_filter_on())
        name_filter_censor(raw, shown, sizeof shown);
    for (i = 0; shown[i] && k + 3u < n; i++) {
        const unsigned char c = (unsigned char)shown[i];
        if (c >= 0x80u) {
            out[k++] = (char)(0xC0u | c >> 6);
            out[k++] = (char)(0x80u | (c & 0x3Fu));
        } else
            out[k++] = c < 0x20u ? ' ' : (char)c;
    }
    out[k] = 0;
}

int votes_targets(VoteTarget *out, int max)
{
    uint32_t e;
    int k = 0, n = 0;
    while (networked() && n < max && (e = machine_next(&k)) != 0) {
        if (MEM8(e))
            continue;                   /* the host */
        out[n].id = net_xnet_machine_id(e);
        machine_name(e, out[n].name, sizeof out[n].name);
        if (out[n].name[0])
            n++;
    }
    return n;
}

static int allowed(int type)
{
    const int bits = net_rules_votes();
    return type == VOTE_KICK ? (bits & NET_RULES_VOTE_KICK) != 0
         : type == VOTE_SKIP ? (bits & NET_RULES_VOTE_SKIP) != 0
         : type == VOTE_MAP ? (bits & NET_RULES_VOTE_MAP) != 0
         : 0;
}

int votes_can_ask(int type)
{
    return type != VOTE_MAP && networked() && MEM32(SESSION) == 3u && !MEM8(ENDING) && allowed(type);
}

/* ==== the host ==== */

/* The machines that may vote (the host's too), but for the one it is about. */
static int voters(uint32_t target)
{
    uint32_t e;
    int k = 0, n = 1;
    while ((e = machine_next(&k)) != 0)
        n += net_xnet_machine_id(e) != target;
    return n;
}

static int needed_of(int n)             /* "More than half, at least 2" */
{
    return n / 2 + 1 < 2 ? 2 : n / 2 + 1;
}

static int who_at(uint32_t id)
{
    int i, old = 0;
    for (i = 0; i < 24; i++)
        if (s_who[i].id == id)
            return i;
    for (i = 0; i < 24; i++) {
        if (!s_who[i].id) {
            old = i;
            break;
        }
        if ((LONG)(s_who[i].ack_at - s_who[old].ack_at) < 0)
            old = i;
    }
    memset(&s_who[old], 0, sizeof s_who[old]);
    s_who[old].id = id;
    return old;
}

static const char *const k_type[VOTE_TYPES] = { "kick", "skip", "map" };

static void vote_begin(int type, uint32_t target, DWORD ms)
{
    const int num = s_v.num >= 255 ? 1 : s_v.num + 1;
    memset(&s_v, 0, sizeof s_v);
    s_v.num = num;
    s_v.type = type;
    s_v.phase = PH_RUNS;
    s_v.target = target;
    s_v.won = -1;
    s_v.at = GetTickCount();
    s_v.ends = s_v.at + ms;
    s_dirty = 1;
    fprintf(stderr, "[VOTE] #%d %s begins: %d may vote\n", num, k_type[type], voters(target));
    fflush(stderr);
}

static void vote_over(int phase, const char *why)
{
    s_v.phase = phase;
    s_v.over = GetTickCount();
    s_dirty = 1;
    fprintf(stderr, "[VOTE] #%d %s: %s (%d of %d, %d no)\n", s_v.num, k_type[s_v.type], why, s_v.nyes, s_v.needed, s_v.nno);
    fflush(stderr);
}

static void yes_add(uint32_t id, int choice)
{
    int i;
    for (i = 0; i < s_v.nyes && s_v.yes[i].id != id; i++)
        ;
    if (i >= 16)
        return;
    if (i == s_v.nyes)
        s_v.nyes++;
    else if (s_v.yes[i].choice == choice)
        return;
    s_v.yes[i].id = id;
    s_v.yes[i].choice = choice;
    s_dirty = 1;
}

/* A yes or a no to a skip or a kick: the first one of a player's stands. */
static void answer_add(uint32_t id, int no)
{
    int i;
    for (i = 0; i < s_v.nyes; i++)
        if (s_v.yes[i].id == id)
            return;
    for (i = 0; i < s_v.nno; i++)
        if (s_v.no[i] == id)
            return;
    if (!no)
        yes_add(id, 0);
    else if (s_v.nno < 16) {
        s_v.no[s_v.nno++] = id;
        s_dirty = 1;
    }
}

/* Player id asks for a vote: VR_NONE = it runs, with his yes. */
static int vote_asked(uint32_t id, int type, uint32_t target)
{
    const int w = who_at(id);
    const DWORD now = GetTickCount();
    int i;
    if (type == VOTE_MAP || !allowed(type))
        return VR_OFF;
    if (MEM32(SESSION) != 3u || MEM8(ENDING))
        return VR_OVER;
    if (s_v.phase == PH_RUNS || s_kick_id)
        return VR_BUSY;
    if (!(MEMF(CLOCK) >= EARLY_S))
        return VR_EARLY;
    if (type == VOTE_KICK) {
        if (target == id || target == net_xnet_my_id() || !machine_of(target))
            return VR_GONE;
        for (i = 0; i < 8; i++)
            if (s_spared[i].id == target && now - s_spared[i].at < AGAIN_KICK_MS)
                return VR_AGAIN;
    } else
        target = 0;
    if (needed_of(voters(target)) > voters(target))
        return VR_FEW;
    if (s_who[w].asked && now - s_who[w].asked_at < ASK_EVERY_MS)
        return VR_WAIT;
    s_who[w].asked = 1;
    s_who[w].asked_at = now;
    vote_begin(type, target, RUN_MS);
    yes_add(id, 0);
    return VR_NONE;
}

/* One message of a player's (the host's own too). */
static void host_take(uint32_t id, const uint8_t *b)
{
    const uint16_t num = (uint16_t)(b[10] | b[11] << 8);
    const int w = who_at(id);
    int why = VR_NONE;
    s_who[w].ack_at = GetTickCount();
    if (s_who[w].seen && s_who[w].num == num)
        return;                         /* again: he has not heard the answer yet */
    s_who[w].seen = 1;
    s_who[w].num = num;
    if (id != net_xnet_my_id() && !machine_of(id))
        why = VR_OVER;
    else if (b[1] == W_ASK)
        why = vote_asked(id, b[2], rd32(b + 4));
    else if (s_v.phase != PH_RUNS || s_v.num != b[3])
        why = VR_OVER;
    else if (s_v.type == VOTE_MAP) {
        if (b[8] < 4 && b[1] == W_YES)
            yes_add(id, b[8]);
    }
    else if (id != s_v.target)
        answer_add(id, b[1] == W_NO);
    s_who[w].why = (uint8_t)why;
    s_dirty = 1;
}

/* The player voted out: asked to leave (reason 4: his game leaves and says why), then dropped, as the player limit's
 * (online_menus.c kick_frame), and kept out for KICK_FOR_MS by his id and address. */
static void kick_frame(void)
{
    const DWORD now = GetTickCount();
    uint32_t e;
    int k = 0;
    if (!s_kick_id)
        return;
    while ((e = machine_next(&k)) != 0 && net_xnet_machine_id(e) != s_kick_id)
        ;
    if (!e || now - s_kick_at >= (MEM32(SESSION) == 3u ? 4000u : 1500u)) {
        if (e)
            MEM32(e + 0x754u) = 4u;     /* the game removes it next frame (it never hears that a copy left when asked) */
        net_xnet_put_out_for(s_kick_id, KICK_FOR_MS);
        s_kick_id = 0;
    } else if (now - s_kick_sent >= 250u) {
        net_xnet_send_leave(s_kick_id, 4);
        s_kick_sent = now;
    }
}

/* ---- the map vote ---- */

static int map_count(void)
{
    const int n = (int32_t)MEM32(0x00777EC0u);
    return n < 1 ? 1 : n > 32 ? 32 : n;
}

static void map_name(int i, char *out, size_t n)       /* as the game's map list has it, in its language */
{
    const uint32_t rec = i >= 0 && i < map_count() ? MEM32(0x00776F28u + 0x28u * (uint32_t)i) : 0u;
    const uint32_t w = guest_ok(rec) ? MEM32(rec + 0x58u) : 0u;
    size_t k = 0;
    int c, j;
    if (cmap_map_name(i)) {             /* "Same map again" on a custom map (to-do 444) */
        snprintf(out, n, "%s", cmap_map_name(i));
        return;
    }
    for (j = 0; guest_ok(w) && j < 40 && (c = MEM16(w + 2u * (uint32_t)j)) != 0 && k + 4u < n; j++) {
        if (c >= 0x800) {
            out[k++] = (char)(0xE0 | c >> 12);
            out[k++] = (char)(0x80 | (c >> 6 & 0x3F));
            out[k++] = (char)(0x80 | (c & 0x3F));
        } else if (c >= 0x80) {
            out[k++] = (char)(0xC0 | c >> 6);
            out[k++] = (char)(0x80 | (c & 0x3F));
        } else
            out[k++] = (char)c;
    }
    out[k] = 0;
}

static uint32_t rnd(void)
{
    static uint32_t s;
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    s = (s ^ (uint32_t)t.QuadPart) * 1664525u + 1013904223u;
    return s >> 12;
}

/* "3 random maps plus Same map again": three others, never the one just played, then that one. */
static void map_vote_begin(void)
{
    const int now = (int8_t)MEM8(0x0077627Cu), n = map_count();
    int left[32], nl = 0, i, k;
    for (i = 0; i < n; i++)
        if (i != now)
            left[nl++] = i;
    if (nl < 3 || now < 0)
        return;
    vote_begin(VOTE_MAP, 0, MAP_MS);
    for (k = 0; k < 3; k++) {
        i = (int)(rnd() % (uint32_t)nl);
        s_v.map[k] = (uint8_t)left[i];
        left[i] = left[--nl];
    }
    s_v.map[3] = (uint8_t)now;
    s_load = -1;
}

static void map_vote_over(void)
{
    int count[4] = { 0 }, top[4], i, best = 0, nt = 0;
    for (i = 0; i < s_v.nyes; i++)
        count[s_v.yes[i].choice & 3]++;
    for (i = 0; i < 4; i++)
        if (count[i] > best)
            best = count[i];
    for (i = 0; best && i < 4; i++)
        if (count[i] == best)
            top[nt++] = i;
    if (!nt) {
        vote_over(PH_FAILED, "nobody voted, the host's map stays");
        return;
    }
    s_v.won = top[rnd() % (uint32_t)nt];        /* a tie: one of them at random */
    vote_over(PH_PASSED, nt > 1 ? "a map won by the toss of a coin" : "a map won");
    if (s_v.won < 3) {
        s_load = s_v.map[s_v.won];
        s_load_at = GetTickCount();
        s_load_press = s_load_at;
        s_load_n = 0;
        s_v.waiting = 1;
    }
}

/* The voted map, once the host is back in the lobby (his own A on the results board): the way a host changes maps by
 * hand, B back to the map list, then the map's row and A. His own presses, so everything the game does then (the settings
 * of that map, the joiners told, everyone picks a class again) happens as always. */
void votes_menu_frame(void)
{
    const DWORD now = GetTickCount();
    const uint32_t s = MEM32(SESSION);
    int page;
    if (s_load < 0)
        return;
    if (!hosting() || s == 3u || now - s_load_at > 180000u || s_load_n > 14) {
        fprintf(stderr, "[VOTE] the voted map was not loaded (%s)\n", s == 3u ? "a match began"
                : s_load_n > 14 ? "the map list did not take it" : "no lobby");
        s_load = -1;
        s_v.waiting = 0;
        s_dirty = 1;
        return;
    }
    if (s != 2u || online_menus_in_match() || MEM32(0x00849B84u) != 0x10u || MEM32(0x00776574u) != 3u)
        return;                         /* the results board, or on the way to the lobby */
    page = MEM8(0x00862D32u) & 0xF;     /* 0 team, 1 class, 2 the map list, 3 the roster */
    if ((int8_t)MEM8(0x0077627Cu) == s_load && page != 2) {
        fprintf(stderr, "[VOTE] the voted map is loaded (%d)\n", s_load);
        s_load = -1;
        s_v.waiting = 0;
        s_v.over = now;
        s_dirty = 1;
        return;
    }
    if (now - s_load_press < (page == 2 ? 3000u : 1500u))
        return;
    s_load_press = now;
    s_load_n++;
    if (page == 2)
        conker_MenuCylGo(s_load, MENU_CYL_A);
    else {
        MEM32(0x00776238u) |= 0x20u;    /* B: this frame's menu presses, and player 1's own (the roster reads those) */
        MEM32(0x0077623Cu) |= 0x20u;
    }
}

int votes_map_open(void)
{
    if (!hosting() || s_v.phase == PH_RUNS)
        return 0;
    map_vote_begin();
    return s_v.phase == PH_RUNS;
}

static void host_state(int w, uint8_t *b)       /* the host's word for player w of s_who (-1: nobody's number) */
{
    const DWORD now = GetTickCount();
    memset(b, 0, VOTE_STATE_LEN);
    b[0] = 1;
    b[1] = W_STATE;
    b[15] = 0xFF;
    if (s_v.phase == PH_RUNS || s_v.waiting || (s_v.phase && now - s_v.over < SHOW_MS)) {
        b[2] = (uint8_t)s_v.type;
        b[3] = (uint8_t)s_v.num;
        wr32(b + 4, s_v.target);
        b[8] = (uint8_t)(s_v.phase | (s_v.waiting ? PH_WAITING : 0u));
        b[9] = (uint8_t)s_v.nyes;
        b[10] = (uint8_t)s_v.needed;
        b[24] = (uint8_t)s_v.nno;
        b[11] = (uint8_t)(s_v.phase == PH_RUNS && (LONG)(s_v.ends - now) > 0 ? (s_v.ends - now + 999u) / 1000u : 0u);
        if (s_v.type == VOTE_MAP) {
            int i;
            b[15] = (uint8_t)s_v.won;
            memcpy(b + 16, s_v.map, 4);
            for (i = 0; i < s_v.nyes; i++)
                b[20 + (s_v.yes[i].choice & 3)]++;
        }
    }
    if (w >= 0 && s_who[w].seen) {
        b[12] = (uint8_t)s_who[w].num;
        b[13] = (uint8_t)(s_who[w].num >> 8);
        b[14] = s_who[w].why;
    }
}

static void host_frame(void)
{
    static int was_ending;
    static DWORD sent_at;
    const DWORD now = GetTickCount();
    uint8_t b[VOTE_STATE_LEN];
    uint32_t e;
    int k, i, say;
    Ask in[16];
    int n;
    AcquireSRWLockExclusive(&s_lock);
    n = s_nin;
    memcpy(in, s_in, sizeof in[0] * (size_t)n);
    s_nin = 0;
    ReleaseSRWLockExclusive(&s_lock);
    for (i = 0; i < n; i++)
        host_take(in[i].id, in[i].b);
    /* The next match has begun before the map vote was over: nothing of it is left to do (or "Waiting for the host"
     * stood on every screen through that match, and the old choice could still load after it). */
    if (MEM32(SESSION) == 3u && !MEM8(ENDING) && (s_load >= 0 || s_v.waiting || (s_v.type == VOTE_MAP && s_v.phase == PH_RUNS))) {
        s_load = -1;
        s_v.waiting = 0;
        if (s_v.type == VOTE_MAP && s_v.phase == PH_RUNS)
            vote_over(PH_NONE, "dropped, the next match has begun");
        s_dirty = 1;
    }
    /* the match is decided: the vote for the next map */
    i = MEM32(SESSION) == 3u && MEM8(ENDING) != 0;
    if (i && !was_ending && allowed(VOTE_MAP))
        map_vote_begin();
    was_ending = i;
    if (s_v.phase == PH_RUNS) {
        for (i = 0; i < s_v.nyes;)      /* a voter who left: his vote with him */
            if (s_v.yes[i].id != net_xnet_my_id() && !machine_of(s_v.yes[i].id)) {
                s_v.yes[i] = s_v.yes[--s_v.nyes];
                s_dirty = 1;
            } else
                i++;
        for (i = 0; i < s_v.nno;)       /* ... or his no */
            if (s_v.no[i] != net_xnet_my_id() && !machine_of(s_v.no[i])) {
                s_v.no[i] = s_v.no[--s_v.nno];
                s_dirty = 1;
            } else
                i++;
        s_v.needed = needed_of(voters(s_v.target));
        if (s_v.type == VOTE_MAP) {
            if ((LONG)(now - s_v.ends) >= 0)
                map_vote_over();
        } else
        if (MEM32(SESSION) != 3u || MEM8(ENDING) || !allowed(s_v.type)) {
            vote_over(PH_NONE, "dropped, the match is over");
        } else if (s_v.type == VOTE_KICK && !machine_of(s_v.target)) {
            vote_over(PH_NONE, "dropped, the player left");
        } else if (s_v.nyes >= s_v.needed) {
            vote_over(PH_PASSED, "passed");
            if (s_v.type == VOTE_KICK) {
                s_kick_id = s_v.target;
                s_kick_at = now;
                s_kick_sent = now - 1000u;
            }
            else if (s_v.type == VOTE_SKIP)
                gm_skip_match();
        } else if ((LONG)(now - s_v.ends) >= 0 || voters(s_v.target) - s_v.nno < s_v.needed) {
            vote_over(PH_FAILED, (LONG)(now - s_v.ends) >= 0 ? "not enough votes" : "too many said no");
            if (s_v.type == VOTE_KICK) {
                for (k = i = 0; i < 8; i++)
                    if (!s_spared[i].id || (LONG)(s_spared[i].at - s_spared[k].at) < 0)
                        k = i;
                s_spared[k].id = s_v.target;
                s_spared[k].at = now;
            }
        }
    }
    kick_frame();

    /* the host's word: to its own copy every frame, to the others when it changes and every AGAIN_MS */
    host_state(who_at(net_xnet_my_id()), b);
    AcquireSRWLockExclusive(&s_lock);
    memcpy(s_st, b, sizeof s_st);
    s_have_st = 1;
    s_st_at = now;
    ReleaseSRWLockExclusive(&s_lock);
    if (!s_dirty && now - sent_at < AGAIN_MS)
        return;
    s_dirty = 0;
    sent_at = now;
    say = b[8] != 0 || (s_v.over && now - s_v.over < 2u * SHOW_MS);     /* (its end too: a "nothing now") */
    k = 0;
    while ((e = machine_next(&k)) != 0) {
        const uint32_t id = net_xnet_machine_id(e);
        const int w = who_at(id);
        if (!say && !(s_who[w].seen && now - s_who[w].ack_at < SHOW_MS))
            continue;
        host_state(w, b);
        net_xnet_send_vote(id, b, (int)sizeof b);
    }
}

/* ==== this copy as a player ==== */

static void send_new(int what, int type, int num, uint32_t target, int choice)
{
    uint8_t *b = s_req.b;
    if (!s_num)
        s_num = (uint16_t)(GetTickCount() | 1u);
    s_num++;
    memset(b, 0, VOTE_ASK_LEN);
    b[0] = 1;
    b[1] = (uint8_t)what;
    b[2] = (uint8_t)type;
    b[3] = (uint8_t)num;
    wr32(b + 4, target);
    b[8] = (uint8_t)choice;
    b[10] = (uint8_t)s_num;
    b[11] = (uint8_t)(s_num >> 8);
    s_req.on = 1;
    s_req.first = GetTickCount();
    s_req.last = s_req.first - AGAIN_MS;
}

void votes_ask(int type, uint32_t target)
{
    if (!votes_can_ask(type))
        return;
    s_refused = 0;
    send_new(W_ASK, type, 0, target, 0);
}

static void player_frame(void)
{
    const DWORD now = GetTickCount();
    const uint32_t host = host_id();
    uint8_t b[VOTE_STATE_LEN];
    VotesView v;
    int have, hold, phase, answer, type;
    DWORD age;
    uint32_t target;
    int i;
    memset(&v, 0, sizeof v);
    AcquireSRWLockExclusive(&s_lock);
    memcpy(b, s_st, sizeof b);
    /* The host's word stopped: nothing runs any more. But the results level loads right as the map vote begins, and every copy
     * stands still for some 3 s: a pick made then was lost, or no longer shown as his (seen 2026-12-27). So a running map vote
     * outlasts a longer silence. */
    hold = b[2] == VOTE_MAP && b[8] == PH_RUNS && networked();
    have = s_have_st && networked() && now - s_st_at < (hold ? MAP_MS : SHOW_MS);
    age = now - s_st_at;
    answer = s_want_answer;
    i = s_want_pick;
    s_want_answer = 0;
    s_want_pick = -1;
    type = s_want_type;
    target = s_want_target;
    s_want_type = -1;
    ReleaseSRWLockExclusive(&s_lock);
    if (type >= 0)
        votes_ask(type, target);
    if (!have)
        memset(b, 0, sizeof b);
    if (have && s_req.on && (uint16_t)(b[12] | b[13] << 8) == s_num) {
        s_req.on = 0;                   /* the host has it */
        if (b[14] && b[14] < VR_COUNT) {
            if (s_req.b[1] == W_ASK) {
                s_refused = b[14];
                s_refused_at = now;
            }
        } else if (s_req.b[1] == W_ASK) {
            s_voted = b[3];             /* an ask is a yes */
            s_voted_no = 0;
        }
    }
    phase = b[8] & 0x7F;
    if (b[3] && b[3] != s_cur && phase) {
        s_cur = b[3];
        machine_name(machine_of(rd32(b + 4)), s_cur_name, sizeof s_cur_name);
        s_pick = -1;
    }
    if (!phase)
        s_cur = s_voted = 0;            /* (another host counts its votes from 1 again) */
    if (!networked())
        s_req.on = s_voted = s_cur = 0;
    v.type = b[2] < VOTE_TYPES ? b[2] : 0;
    v.running = phase == PH_RUNS;
    v.result = phase == PH_PASSED ? 1 : phase == PH_FAILED ? 2 : 0;
    v.yes = b[9];
    v.no = b[24];
    v.needed = b[10];
    v.left_s = have && b[11] > age / 1000u ? b[11] - (int)(age / 1000u) : 0;
    v.voted = s_cur && s_voted == s_cur ? 1 + s_voted_no : 0;
    v.about_me = v.type == VOTE_KICK && rd32(b + 4) == net_xnet_my_id();
    snprintf(v.name, sizeof v.name, "%s", s_cur_name);
    v.pick = s_pick;
    v.won = b[15] < 4 ? b[15] : -1;
    v.waiting = (b[8] & PH_WAITING) != 0;
    if (v.type == VOTE_MAP && phase) {
        for (int k = 0; k < 4; k++) {
            map_name(b[16 + k], v.map[k], sizeof v.map[k]);
            v.count[k] = b[20 + k];
        }
        if (v.running && i >= 0 && i < 4 && i != s_pick) {
            s_pick = v.pick = i;
            send_new(W_YES, VOTE_MAP, s_cur, 0, i);
        }
    } else if (v.running && !v.voted && !v.about_me && answer) {
        s_voted = s_cur;
        s_voted_no = answer == 2;
        v.voted = answer;
        send_new(answer == 2 ? W_NO : W_YES, v.type, s_cur, 0, 0);
    }
    if (s_req.on && now - s_req.last >= AGAIN_MS) {
        s_req.last = now;
        if (now - s_req.first > (s_req.b[1] == W_ASK ? ASK_GIVE_UP : MAP_MS)) {
            s_req.on = 0;
            s_refused = s_req.b[1] == W_ASK ? VR_SILENT : 0;
            s_refused_at = now;
        } else if (MEM8(HOST_FLAG)) {
            AcquireSRWLockExclusive(&s_lock);
            if (s_nin < 16) {
                s_in[s_nin].id = net_xnet_my_id();
                memcpy(s_in[s_nin++].b, s_req.b, VOTE_ASK_LEN);
            }
            ReleaseSRWLockExclusive(&s_lock);
        } else if (host)
            net_xnet_send_vote(host, s_req.b, VOTE_ASK_LEN);
    }
    if (s_refused && now - s_refused_at > REFUSED_MS)
        s_refused = 0;
    v.refused = s_refused;
    v.kicked = online_menus_voted_out(KICKED_NOTE_MS);
    AcquireSRWLockExclusive(&s_lock);
    s_view = v;
    ReleaseSRWLockExclusive(&s_lock);
}

void votes_frame(void)
{
    static int hosted;
    const int h = g_xbox_mem_offset && hosting();
    if (!g_xbox_mem_offset || !net_system_link())
        return;
    if (h != hosted) {                  /* a new game, or another host: nothing of the old one's votes goes on */
        const int num = s_v.num;
        hosted = h;
        memset(&s_v, 0, sizeof s_v);
        s_v.num = num;
        memset(s_who, 0, sizeof s_who);
        memset(s_spared, 0, sizeof s_spared);
        s_kick_id = 0;
        s_load = -1;
        AcquireSRWLockExclusive(&s_lock);
        s_nin = 0;
        s_have_st = 0;
        ReleaseSRWLockExclusive(&s_lock);
    }
    if (h)
        host_frame();
    player_frame();
}

/* ==== the answer: the keys (the window's thread), the controller (its poll) ==== */

/* What this copy could answer now: 0 nothing, 1 yes or no, 2 one of the four maps (as often as he likes). */
static int waits_for_answer(void)
{
    VotesView v;
    if (!votes_view(&v) || !v.running)
        return 0;
    return v.type == VOTE_MAP ? 2 : !v.voted && !v.about_me;
}

/* k: 0-3 = 7, 8, 9, 0 / up, left, right, down. */
static void answer_put(int answer, int pick)
{
    AcquireSRWLockExclusive(&s_lock);
    if (answer)
        s_want_answer = answer;
    else
        s_want_pick = pick;
    ReleaseSRWLockExclusive(&s_lock);
}

/* A key went down (not its repeat): 1 = it answered a vote, the game does not get it. */
int votes_key_down(int vk)
{
    const int k = vk >= '7' && vk <= '9' ? vk - '7' : vk == '0' ? 3 : -1, w = k < 0 ? 0 : waits_for_answer();
    if (w == 2)
        answer_put(0, k);
    else if (w && k >= 2)
        answer_put(k - 1, -1);
    else
        return 0;
    return 1;
}

/* Every poll of a controller, before anything else reads it: LB held with a direction. Neither reaches the game (LB from its press
 * on, a direction until it is let go). dirs: up 1, down 2, left 4, right 8 (XInput's bits); returns those to be hidden, | 0x10 for LB. */
unsigned votes_pad(int port, unsigned dirs, int lb)
{
    static unsigned was[4], hide[4];
    unsigned hit;
    int w;
    if (port < 0 || port > 3)
        return 0;
    dirs &= 0xFu;
    hide[port] &= dirs | (lb ? 0x10u : 0u);
    w = lb && !overlay_menu_open() ? waits_for_answer() : 0;
    hit = dirs & ~was[port];
    was[port] = dirs;
    if (w) {
        hide[port] |= 0x10u | dirs;
        if (w == 2 && hit)
            answer_put(0, hit & 1u ? 0 : hit & 4u ? 1 : hit & 8u ? 2 : 3);
        else if (w == 1 && (hit & 0xCu))
            answer_put(hit & 4u ? 1 : 2, -1);
    }
    return hide[port];
}

/* ==== from the network ==== */

void votes_ask_heard(uint32_t id, const uint8_t *p, int n)
{
    const DWORD now = GetTickCount();
    int i, at = -1;
    if (n < VOTE_ASK_LEN || p[0] != 1 || (p[1] != W_ASK && p[1] != W_YES && p[1] != W_NO) || p[2] >= VOTE_TYPES)
        return;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < 16 && at < 0; i++)
        if (s_rate[i].id == id)
            at = i;
    for (i = 0; i < 16 && at < 0; i++)
        if (!s_rate[i].id || now - s_rate[i].at >= 1000u)
            at = i;
    if (at >= 0) {
        if (s_rate[at].id != id || now - s_rate[at].at >= 1000u) {
            s_rate[at].id = id;
            s_rate[at].at = now;
            s_rate[at].n = 0;
        }
        if (++s_rate[at].n <= 4 && s_nin < 16) {        /* an honest copy sends two a second */
            s_in[s_nin].id = id;
            memcpy(s_in[s_nin++].b, p, VOTE_ASK_LEN);
        }
    }
    ReleaseSRWLockExclusive(&s_lock);
}

void votes_state_heard(uint32_t host, const uint8_t *p, int n)
{
    (void)host;                         /* (net_xnet.c takes it from the host alone) */
    if (n < VOTE_STATE_LEN || p[0] != 1 || p[1] != W_STATE || p[2] >= VOTE_TYPES || (p[8] & 0x7F) > PH_FAILED)
        return;
    AcquireSRWLockExclusive(&s_lock);
    memcpy(s_st, p, sizeof s_st);
    s_have_st = 1;
    s_st_at = GetTickCount();
    ReleaseSRWLockExclusive(&s_lock);
}

/* ==== any thread ==== */

int votes_view(VotesView *v)
{
    AcquireSRWLockShared(&s_lock);
    *v = s_view;
    ReleaseSRWLockShared(&s_lock);
    return v->running || v->result || v->refused || v->kicked;
}

int votes_answer(int yes)
{
    if (waits_for_answer() != 1)
        return 0;
    answer_put(yes ? 1 : 2, -1);
    return 1;
}

void votes_console_ask(int type, uint32_t target)
{
    AcquireSRWLockExclusive(&s_lock);
    s_want_type = type;
    s_want_target = target;
    ReleaseSRWLockExclusive(&s_lock);
}

int votes_pick(int k)
{
    VotesView v;
    if (k < 0 || k > 3 || !votes_view(&v) || !v.running || v.type != VOTE_MAP)
        return 0;
    AcquireSRWLockExclusive(&s_lock);
    s_want_pick = k;
    ReleaseSRWLockExclusive(&s_lock);
    return 1;
}

void votes_text(char *out, size_t n)
{
    static const char *const why[VR_COUNT] = { "", "not allowed by the host", "another vote runs", "60 s between two asks",
        "not in the first 30 s", "not enough players", "that player was voted on less than 5 minutes ago",
        "no such player, or the host", "that vote is over", "the host does not answer" };
    VotesView v;
    const int up = votes_view(&v), bits = net_rules_votes();
    size_t k;
    k = (size_t)snprintf(out, n, "votes the host allows: kick %s, skip %s, map %s; ", bits & NET_RULES_VOTE_KICK ? "yes" : "no",
                         bits & NET_RULES_VOTE_SKIP ? "yes" : "no", bits & NET_RULES_VOTE_MAP ? "yes" : "no");
    if (k >= n)
        return;
    if (!up)
        snprintf(out + k, n - k, "no vote now");
    else
        snprintf(out + k, n - k, "%s %s%s%s, %d of %d (%d no), %d s left, this copy %s%s%s%s", k_type[v.type],
                 v.running ? "runs" : v.result == 1 ? "passed" : v.result == 2 ? "failed" : "-", v.name[0] ? " about " : "",
                 v.name, v.yes, v.needed, v.no, v.left_s, v.voted == 2 ? "voted no" : v.voted ? "voted" : "has not voted", v.about_me ? " (it is about it)" : "",
                 v.refused ? "; its ask refused: " : "", why[v.refused < VR_COUNT ? v.refused : 0]);
    k = strlen(out);
    if (up && v.type == VOTE_MAP && (v.running || v.result) && k < n)
        snprintf(out + k, n - k, "; 0 %s %d, 1 %s %d, 2 %s %d, 3 %s %d; own %d, won %d%s", v.map[0], v.count[0], v.map[1],
                 v.count[1], v.map[2], v.count[2], v.map[3], v.count[3], v.pick, v.won, v.waiting ? ", waits for the host" : "");
}
