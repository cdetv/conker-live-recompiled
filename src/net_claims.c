/* The host's checks on what players claim (to-do 389, network safety; docs/research/mp/net-security-plan.md "389";
 * conker-notes 2026-12-08).
 *
 * Rare's game takes each machine's word about its own players and about what they did to others: a player's
 * machine sends its kills and score (Stats, 46), the victim's machine tells the killer's machine about a kill
 * (InformKiller, 62), the shooter's machine tells the victim's about a hit (HitMsg, 28 / 29), the machine that saw
 * an objective event tells the scorer's (StateEv, 30), the host hands out who owns what (Assign, 52). The game
 * checks almost none of it, so a modified copy in a public game (anyone may join one) could give itself any score,
 * hand anyone kills, or hit anyone with anything. Each copy now drops the claims no real copy makes; the host's
 * own messages from anyone else are dropped in our reader (net_xnet.c "389").
 *
 * Where: each checked type's apply (vtable +0x20; fastcall ECX = the message, plain RET, returns 1) runs from the
 * game's queue of received messages (0x0025D330, the game thread). recomp_manual.c wraps those applies and asks
 * net_claim_drop first; a drop skips the apply (the queue frees the message as after any apply). The message's +8
 * is the connection it came on; its machine entry (0x00864EC8 + 0xA50 m, the one whose +0x9DC is that connection,
 * as the game's own net_machine_by_connection 0x00296250 finds it) is the sender: uid +0x9D8 (u16), its players'
 * slots +0xA3C / +0xA40 (-1 none) present by bits 0 / 1 of +0x758, +0 non-zero = the session's host; our peer id
 * from its XNADDR (net_xnet_machine_id). A message from no machine is left to the game (its applies return at once).
 *
 * Each check answers 0 (fine), 1 (dropped: possible from an honest copy only in an odd moment, e.g. a player who
 * just left) or 2 (dropped: no real copy sends it). A 2 counts against the sender on the host (net_xnet_claim_strike:
 * four within 30 s put it out); one odd message never puts anyone out. RECOMP_NET_CLAIM_CHECK=0: checked and logged,
 * nothing dropped; RECOMP_NET_CLAIM_LOG=1: every checked message's fields (tests, research).
 *
 * Not catchable this way: claims a real copy could make (a hit a real weapon could land, a kill that could have
 * happened, a score inside what play allows), aim and speed. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "net_claims.h"
#include "net_xnet.h"
#include "mp_earned.h"         /* to-do 407: kills toward the Multiplayer unlocks */

#define SESSION      0x00863D08u   /* u32: 3 = in a match */
#define HOST_FLAG    0x00862C5Cu   /* u8: this copy hosts */
#define OWN_UID      0x0086E9A0u   /* u16: this copy's machine uid */
#define LOCAL_P      0x00862CCBu   /* s8 x2: the local players' slots (-1 none) */
#define MACHINES     0x00864EC8u   /* the remote machines, 0xA50 each */
#define MACHINE_N    0x00864EC1u   /* s8 */
#define MATCH_BLOCK  0x00776280u   /* + 0x2C p: +0 kills, +2 score (s16) */
#define MATCH_CLOCK  0x00849C30u   /* float: seconds into the match */
#define FAKE_BASE    0x7F00u       /* the host's bots' network ids: FAKE_BASE + slot (src/net_bots.c) */

/* Stats: how far one player's kills / score may rise between two of its Stats taken here (every 5 s, and at once
 * after each kill): a burst (a grenade into a crowd, an objective) plus a rate over the time since the last one
 * taken (the first in a match: the match clock + 10 s, so a late joiner takes the running totals). */
#define KILL_BURST   16
#define KILL_RATE    2.0
#define SCORE_BURST  300
#define SCORE_RATE   30.0
#define KILLS_MIN    (-64)         /* below these no match goes */
#define SCORE_MIN    (-1000)

/* InformKiller: deaths of one player told by its machine; StateEv: objective events from one machine; HitMsg: hits
 * from one machine that is not the host (the host's bots fire too). */
#define DEATHS_MOST     3
#define DEATHS_WINDOW   10000u
#define EVENTS_MOST     5
#define EVENTS_WINDOW   10000u
#define HITS_MOST       40
#define HITS_WINDOW     1000u
#define HIT_KINDS       118u        /* the damage table 0x00743A10 (0x30 each) ends at 0x00745030 */

typedef struct {
    uint32_t e;                    /* its machine entry */
    uint16_t uid;
    int host;                      /* the session's host */
    uint32_t id;                   /* our peer id (0 = none known) */
} Sender;

static int s_init, s_log;
static uint64_t s_said_at[80];
static uint32_t s_said_n[80];

static uint64_t ms_now(void)
{
    return GetTickCount64();
}

static int env_flag(const char *name)
{
    const char *e = getenv(name);
    return e && *e == '1';
}

static int fake_id(uint16_t id)
{
    return (id & 0xFFF0u) == FAKE_BASE;
}

static int find_sender(uint32_t conn, Sender *s)
{
    int m, n = (int8_t)MEM8(MACHINE_N);
    for (m = 0; m < n && m < 15; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
        if (MEM32(e + 0x9DCu) != 0xFFFFFFFFu && MEM32(e + 0x9DCu) == conn) {
            s->e = e;
            s->uid = MEM16(e + 0x9D8u);
            s->host = MEM8(e) != 0;
            s->id = net_xnet_machine_id(e);
            return 1;
        }
    }
    return 0;
}

/* ---- rates: at most `most` events of one key within `window` ms ---------------------------------------- */
#define RATE_KEYS   32
#define RATE_RING   64
static struct { uint32_t key; int n, head; uint64_t at[RATE_RING]; uint64_t last; } s_rate[RATE_KEYS];

/* 1 = this event is over the limit (it is not counted then, so a flood stays over it). */
static int rate_over(uint32_t key, int most, uint32_t window)
{
    int k, slot = -1, oldest = 0, i, n;
    uint64_t t = ms_now();
    for (k = 0; k < RATE_KEYS; k++) {
        if (s_rate[k].n && s_rate[k].key == key) {
            slot = k;
            break;
        }
        if (!s_rate[k].n && slot < 0)
            slot = k;
        if (s_rate[k].last < s_rate[oldest].last)
            oldest = k;
    }
    if (slot < 0)
        slot = oldest;
    if (!s_rate[slot].n || s_rate[slot].key != key) {
        memset(&s_rate[slot], 0, sizeof s_rate[slot]);
        s_rate[slot].key = key;
    }
    s_rate[slot].last = t;
    for (i = 0, n = 0; i < s_rate[slot].n; i++)     /* the events still inside the window */
        if (t - s_rate[slot].at[(s_rate[slot].head + RATE_RING - 1 - i) % RATE_RING] < window)
            n++;
    if (n >= most && most < RATE_RING)
        return 1;
    s_rate[slot].at[s_rate[slot].head] = t;
    s_rate[slot].head = (s_rate[slot].head + 1) % RATE_RING;
    if (s_rate[slot].n < RATE_RING)
        s_rate[slot].n++;
    return 0;
}

/* ---- Stats (46): msg_stats_apply 0x00280560 -------------------------------------------------------------
 * +0x34 u8 team scores present, +0x36 / +0x38 s16 the two team scores; +0x3A the players present (bits 0, 1);
 * per player i: +0x3C + 4i kills (12 bits, sign-extended), +0x3E + 4i score (s16). The apply writes them as they
 * are (no difference, no check) into the match block of the sender's player i ([e + 0xA3C + 4i], when bit i of
 * [e + 0x758]) and the team scores ([0x00776B58], [0x00776B5A]) from any sender. Only the host's fill
 * (msg_stats_fill 0x00280620) puts team scores in. */
static struct { uint16_t uid; uint64_t at; } s_trk[16];     /* per slot: the last Stats taken and from whom */

static int check_stats(uint32_t m, const Sender *s, char *why, size_t n)
{
    int i, have_team = MEM8(m + 0x34u) != 0;
    uint32_t mask = MEM8(m + 0x3Au) & 3u, pm = MEM8(s->e + 0x758u);
    if (s_log)
        fprintf(stderr, "[CLAIM] Stats from %04X%s: team %d (%d, %d), players %u: %d / %d, %d / %d\n", s->uid,
                s->host ? " (host)" : "", have_team, (int16_t)MEM16(m + 0x36u), (int16_t)MEM16(m + 0x38u), mask,
                (int16_t)MEM16(m + 0x3Cu), (int16_t)MEM16(m + 0x3Eu), (int16_t)MEM16(m + 0x40u),
                (int16_t)MEM16(m + 0x42u));
    if (have_team && !s->host) {
        snprintf(why, n, "team scores (%d, %d) from a player who is not the host", (int16_t)MEM16(m + 0x36u),
                 (int16_t)MEM16(m + 0x38u));
        return 2;
    }
    if (MEM32(SESSION) != 3u) {
        memset(s_trk, 0, sizeof s_trk);
        return 0;
    }
    for (i = 0; i < 2; i++) {
        int32_t p = (int32_t)MEM32(s->e + 0xA3Cu + 4u * (uint32_t)i);
        int kn, sn, kc, sc;
        double dt;
        if (!(mask >> i & 1u) || !(pm >> i & 1u) || p < 0 || p > 15)
            continue;                   /* the apply skips it too */
        kn = (int16_t)MEM16(m + 0x3Cu + 4u * (uint32_t)i);
        sn = (int16_t)MEM16(m + 0x3Eu + 4u * (uint32_t)i);
        kc = (int16_t)MEM16(MATCH_BLOCK + 0x2Cu * (uint32_t)p);
        sc = (int16_t)MEM16(MATCH_BLOCK + 2u + 0x2Cu * (uint32_t)p);
        if (s_trk[p].uid == s->uid && s_trk[p].at)
            dt = (double)(ms_now() - s_trk[p].at) / 1000.0;
        else {
            float clock;
            uint32_t u = MEM32(MATCH_CLOCK);
            memcpy(&clock, &u, 4);
            dt = (clock > 0.0f && clock < 7200.0f ? (double)clock : 0.0) + 10.0;
        }
        if (kn < KILLS_MIN || sn < SCORE_MIN) {
            snprintf(why, n, "its player %d's kills %d / score %d (no match goes below %d / %d)", i, kn, sn,
                     KILLS_MIN, SCORE_MIN);
            return 2;
        }
        if (kn - kc > KILL_BURST + (int)(KILL_RATE * dt)) {
            snprintf(why, n, "its player %d's kills jumped from %d to %d in %.1f s", i, kc, kn, dt);
            return 2;
        }
        if (sn - sc > SCORE_BURST + (int)(SCORE_RATE * dt)) {
            snprintf(why, n, "its player %d's score jumped from %d to %d in %.1f s", i, sc, sn, dt);
            return 2;
        }
    }
    for (i = 0; i < 2; i++) {           /* taken: the next one is measured from now */
        int32_t p = (int32_t)MEM32(s->e + 0xA3Cu + 4u * (uint32_t)i);
        if ((mask >> i & 1u) && (pm >> i & 1u) && p >= 0 && p <= 15) {
            s_trk[p].uid = s->uid;
            s_trk[p].at = ms_now();
        }
    }
    return 0;
}

/* ---- InformKiller (62): msg_informkiller_apply 0x00345F00 ------------------------------------------------
 * +0x34 u16 the killer's machine, +0x38 s32 its player, +0x3C the event (10 bits), +0x40 u16 the dead player's
 * machine, +0x44 s32 its player, +0x48 a kind (5 bits). Sent by the dead player's machine to the killer's (char_die
 * 0x002CC0A0 -> net_informkiller_send 0x00345B30, once a death); the apply credits the killer (mp_score_event, career
 * stats) without asking who sent it. Bots (src/net_bots.c): the host tells for its dying bots (dead = a bot's id), a
 * client killed by a bot tells the host (killer = a bot's id). */
static int check_informkiller(uint32_t m, const Sender *s, char *why, size_t n)
{
    uint16_t km = MEM16(m + 0x34u), dm = MEM16(m + 0x40u), own = MEM16(OWN_UID);
    int32_t kj = (int32_t)MEM32(m + 0x38u), dj = (int32_t)MEM32(m + 0x44u);
    uint32_t ev = MEM32(m + 0x3Cu) & 0x3FFu;
    if (s_log)
        fprintf(stderr, "[CLAIM] InformKiller from %04X%s: killer %04X.%d, dead %04X.%d, event %u, kind %u\n", s->uid,
                s->host ? " (host)" : "", km, kj, dm, dj, ev, MEM32(m + 0x48u) & 31u);
    if (dm != s->uid && !(s->host && fake_id(dm))) {
        snprintf(why, n, "the death of machine %04X's player told by machine %04X", dm, s->uid);
        return 2;
    }
    if (km != own && !(MEM8(HOST_FLAG) && fake_id(km))) {
        snprintf(why, n, "a kill for machine %04X's player sent to this machine (%04X)", km, own);
        return 2;
    }
    if (kj < 0 || kj > 1 || dj < 0 || dj > 1) {
        snprintf(why, n, "player numbers %d / %d (a machine has players 0 and 1)", kj, dj);
        return 2;
    }
    if (km == dm && kj == dj) {
        snprintf(why, n, "a player told as killed by itself");
        return 2;
    }
    if (ev >= 0x1Fu) {
        snprintf(why, n, "kill event %u (the game has 0-30)", ev);
        return 2;
    }
    if (rate_over((uint32_t)dm << 16 | ((uint32_t)s->uid & 0xFFFEu) | (uint32_t)(dj & 1), DEATHS_MOST, DEATHS_WINDOW)) {
        snprintf(why, n, "machine %04X's player %d died more than %d times within %u s", dm, dj, DEATHS_MOST,
                 DEATHS_WINDOW / 1000u);
        return 2;
    }
    return 0;
}

/* ---- StateEv (30): msg_stateev_apply 0x00242F70 ----------------------------------------------------------
 * +0x34 (3 bits) the receiver's local player, +0x36 (5 bits) the event; the apply scores it for that player
 * (mp_kill_event 0x00242A80). Sent by mp_score_event 0x00242BC0 on the machine that saw an objective event, to the
 * scorer's machine, only for events 2, 3, 4, 6, 8 and 29. */
static int check_stateev(uint32_t m, const Sender *s, char *why, size_t n)
{
    uint32_t idx = MEM8(m + 0x34u), ev = MEM8(m + 0x36u);
    if (s_log)
        fprintf(stderr, "[CLAIM] StateEv from %04X%s: local player %u, event %u\n", s->uid, s->host ? " (host)" : "",
                idx, ev);
    if (idx > 1u) {
        snprintf(why, n, "an event for local player %u (a machine has 0 and 1)", idx);
        return 2;
    }
    if (ev != 2u && ev != 3u && ev != 4u && ev != 6u && ev != 8u && ev != 29u) {
        snprintf(why, n, "objective event %u (the game sends 2, 3, 4, 6, 8, 29)", ev);
        return 2;
    }
    if ((int8_t)MEM8(LOCAL_P + idx) < 0) {
        snprintf(why, n, "an event for local player %u, who is not here", idx);
        return 1;
    }
    if (rate_over(0x30000000u ^ s->uid, EVENTS_MOST, EVENTS_WINDOW)) {
        snprintf(why, n, "more than %d objective events within %u s", EVENTS_MOST, EVENTS_WINDOW / 1000u);
        return 2;
    }
    return 0;
}

/* ---- HitMsg (28) / HitMsgN (29): 0x00282720 (one vtable) ------------------------------------------------
 * +0x38 the hit's kind (7 bits: an entry of the damage table 0x00743A10, 0x30 each; the damage is the table's),
 * +0x3C u16 the shooter's machine (the sender's own uid when its 1-bit shortcut is set), +0x3E 1 = the shooter is
 * no player (an object by its id), else the shooter's player 0; +0x40 / +0x42 the same for the victim. Sent by the
 * shooter's machine (net_hitmsg_send 0x00281B80) to the victim's machine, or to every machine (no machine owns the
 * victim); the host sends its bots' (a bot's id), and so does a client: its stand-ins of the host's bots blow up
 * objects and themselves (kinds 21, 116; to-do 389's run fa_fd, Fortress Deux), so a bot's id passes from anyone. */
static int check_hitmsg(uint32_t m, const Sender *s, char *why, size_t n)
{
    uint16_t shooter = MEM16(m + 0x3Cu);
    uint32_t kind = MEM32(m + 0x38u) & 0xFFFFu;
    if (s_log)
        fprintf(stderr, "[CLAIM] HitMsg from %04X%s: kind %u, shooter %04X/%u, victim %04X/%u, mode %u\n", s->uid,
                s->host ? " (host)" : "", kind, shooter, MEM8(m + 0x3Eu), MEM16(m + 0x40u), MEM8(m + 0x42u),
                MEM32(m + 0x44u));
    /* A vehicle that blows up (left in its bay for 8.2 s, say) blows up on every PC, and a PC that hasn't got its driver tells of what its own copy of the blast
     * (0x0038C7B0: kinds 21, 22, 92) hit: the wreck, a thing of the level, the driver himself, always with the driver as the shooter. A real copy sends that, so it
     * is no strike: three vehicles within 30 s and an honest joiner was put out of the match (2026-12-30, A Bridge Too Narrow; to-do 564). It is still dropped: the
     * driver's own PC tells what his blast did. Only these kinds: any other such hit is forged (netclaim hit). */
    if (MEM8(m + 0x3Eu) != 1u && shooter != s->uid && !fake_id(shooter) && (kind == 21u || kind == 22u || kind == 92u)
        && (MEM8(m + 0x42u) == 1u || shooter == MEM16(m + 0x40u))) {
        snprintf(why, n, "a vehicle's blast (kind %u) of machine %04X's player told by machine %04X", kind, shooter, s->uid);
        return 1;
    }
    if (MEM8(m + 0x3Eu) != 1u && shooter != s->uid && !fake_id(shooter)) {
        snprintf(why, n, "a hit by machine %04X's player sent by machine %04X", shooter, s->uid);
        return 2;
    }
    if (kind >= HIT_KINDS) {
        snprintf(why, n, "hit kind %u (the damage table has %u; past it the game reads other data)", kind, HIT_KINDS);
        return 2;
    }
    if (!s->host && rate_over(0x28000000u ^ s->uid, HITS_MOST, HITS_WINDOW)) {
        snprintf(why, n, "more than %d hits within %u s", HITS_MOST, HITS_WINDOW / 1000u);
        return 2;
    }
    return 0;
}

/* ---- Assign (52): 0x00263970 -----------------------------------------------------------------------------
 * +0x34 (2 bits): 0 / 1 the host's lists of who owns what (a client takes them, writing its own uid into the
 * named objects), 2 / 3 a client gives back what it holds (the host takes them, only its own). */
static int check_assign(uint32_t m, const Sender *s, char *why, size_t n)
{
    uint32_t sub = MEM32(m + 0x34u) & 3u;
    if (s_log)
        fprintf(stderr, "[CLAIM] Assign from %04X%s: %u, %u entries\n", s->uid, s->host ? " (host)" : "", sub,
                MEM32(m + 0x38u) & 0x7Fu);
    if (sub <= 1u && !s->host) {
        snprintf(why, n, "the host's list of who owns what (%u) from a player who is not the host", sub);
        return 2;
    }
    return 0;
}

/* ---- netclaim (console, tests): this copy sends claims no real copy makes, as a modified copy would ----------
 * The console asks (its own thread); the game thread sends from the receive drain's wrapper (recomp_manual.c, before
 * the game's own network code runs), one message to each machine each FORGE_GAP_MS, n times. Each message is the
 * game's own: its factory (0x00416DD0, eax = the type), our fields, for a receipted type the resend setup
 * (0x004168D0: esi = the message, 500 ms, until receipted), then its send (vtable +4, thiscall, the connection). */
extern void sub_00416DD0(void);
extern void sub_004168D0(void);
extern void sub_0029AA70(void);
#define FORGE_GAP_MS 1000u
static volatile LONG s_forge_kind, s_forge_n, s_forge_a, s_forge_b;
static uint64_t s_forge_at;

enum { FORGE_NONE, FORGE_STATS, FORGE_TEAM, FORGE_DEATH, FORGE_STEAL, FORGE_EVENT, FORGE_HIT, FORGE_FLOOD, FORGE_END,
       FORGE_ASSIGN, FORGE_LEVEL };

int net_claim_forge_ask(const char *what, int a, int b, int n)
{
    static const char *const names[] = { "", "stats", "team", "death", "steal", "event", "hit", "flood", "end",
                                         "assign", "level" };
    int k;
    for (k = 1; k < (int)(sizeof names / sizeof names[0]); k++)
        if (!strcmp(what, names[k]))
            break;
    if (k >= (int)(sizeof names / sizeof names[0]))
        return 0;
    InterlockedExchange(&s_forge_a, a);
    InterlockedExchange(&s_forge_b, b);
    InterlockedExchange(&s_forge_n, n > 0 ? n : 1);
    InterlockedExchange(&s_forge_kind, k);
    return 1;
}

/* A generated function with these registers and stack arguments (a fake return address); every register
 * (esp too) as before afterwards. Its eax. */
static uint32_t gcall(void (*fn)(void), uint32_t eax, uint32_t ecx, uint32_t esi, const uint32_t *args, int n)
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
    g_ecx = ecx;
    g_esi = esi;
    fn();
    out = g_eax;
    g_eax = r_eax; g_ecx = r_ecx; g_edx = r_edx; g_ebx = r_ebx;
    g_esi = r_esi; g_edi = r_edi; g_ebp = r_ebp; g_esp = r_esp;
    return out;
}

/* One of the game's messages of this type to connection conn, filled by fill(msg, entry of the destination). */
static int forge_send(uint32_t type, uint32_t conn, uint32_t dest, int receipted,
                      void (*fill)(uint32_t msg, uint32_t dest))
{
    uint32_t msg = gcall(sub_00416DD0, type, 0, 0, NULL, 0), args[2];
    if (!msg || !RECOMP_ICALL_IS_CODE(MEM32(msg)))
        return 0;
    fill(msg, dest);
    if (receipted) {
        args[0] = 500;
        args[1] = 0xFFFFFFFFu;
        gcall(sub_004168D0, 0, 0, msg, args, 2);
    }
    args[0] = conn;
    gcall(sub_0029AA70, 0, msg, 0, args, 1);
    return 1;
}

static uint16_t host_uid(void)
{
    int m, n = (int8_t)MEM8(MACHINE_N);
    if (MEM8(HOST_FLAG))
        return MEM16(OWN_UID);
    for (m = 0; m < n && m < 15; m++)
        if (MEM8(MACHINES + 0xA50u * (uint32_t)m))
            return MEM16(MACHINES + 0xA50u * (uint32_t)m + 0x9D8u);
    return 0xFFFFu;
}

static void fill_stats(uint32_t msg, uint32_t dest)
{
    (void)dest;
    MEM8(msg + 0x34u) = 0;
    MEM8(msg + 0x3Au) = 1;              /* player 0 */
    MEM16(msg + 0x3Cu) = (uint16_t)s_forge_a;
    MEM16(msg + 0x3Eu) = (uint16_t)s_forge_b;
}

static void fill_team(uint32_t msg, uint32_t dest)
{
    (void)dest;
    MEM8(msg + 0x34u) = 1;
    MEM16(msg + 0x36u) = (uint16_t)s_forge_a;
    MEM16(msg + 0x38u) = (uint16_t)s_forge_b;
    MEM8(msg + 0x3Au) = 0;
}

static void fill_death(uint32_t msg, uint32_t dest)  /* our player 0 killed by the destination's player 0 */
{
    MEM16(msg + 0x34u) = MEM16(dest + 0x9D8u);
    MEM32(msg + 0x38u) = 0;
    MEM32(msg + 0x3Cu) = 0;
    MEM16(msg + 0x40u) = MEM16(OWN_UID);
    MEM32(msg + 0x44u) = 0;
    MEM32(msg + 0x48u) = 0;
}

static void fill_steal(uint32_t msg, uint32_t dest)  /* a machine that does not exist: its player died */
{
    fill_death(msg, dest);
    MEM16(msg + 0x40u) = 0x1234u;
}

static void fill_event(uint32_t msg, uint32_t dest)
{
    (void)dest;
    MEM8(msg + 0x34u) = 0;
    MEM8(msg + 0x35u) = 0xFFu;
    MEM8(msg + 0x36u) = (uint8_t)s_forge_a;
}

static void fill_hit(uint32_t msg, uint32_t dest)   /* the destination's player 0 hit by the host's (or ours) */
{
    MEM32(msg + 0x38u) = (uint32_t)s_forge_a & 0x7Fu;
    MEM16(msg + 0x3Cu) = s_forge_kind == FORGE_HIT ? host_uid() : MEM16(OWN_UID);
    MEM8(msg + 0x3Eu) = 0;
    MEM16(msg + 0x40u) = MEM16(dest + 0x9D8u);
    MEM8(msg + 0x42u) = 0;
    MEM32(msg + 0x44u) = 0;
    MEM8(msg + 0x5Cu) = 0;
    MEM8(msg + 0x5Du) = 0;
    MEM32(msg + 0x64u) = 0;
    MEM8(msg + 0x74u) = 0;
}

static void fill_end(uint32_t msg, uint32_t dest)
{
    (void)dest;
    MEM8(msg + 0x34u) = 0;              /* winner */
    MEM8(msg + 0x35u) = 2;
    MEM8(msg + 0x3Cu) = 0;
    MEM16(msg + 0x3Eu) = (uint16_t)s_forge_a;
    MEM16(msg + 0x40u) = (uint16_t)s_forge_b;
}

static void fill_assign(uint32_t msg, uint32_t dest)
{
    (void)dest;
    MEM32(msg + 0x34u) = 0;
    MEM32(msg + 0x38u) = 0;
}

static void fill_level(uint32_t msg, uint32_t dest)  /* to-do 400: ChangeLevel 66, +0x34 0 = "the host is picking" */
{
    (void)dest;
    MEM32(msg + 0x34u) = (uint32_t)s_forge_a;
}

/* The receive drain's wrapper (the game thread, before the game's network code runs this frame). */
void net_claims_tick(void)
{
    static const struct { uint32_t type; int receipted; void (*fill)(uint32_t, uint32_t); } kinds[] = {
        { 0, 0, NULL }, { 46, 0, fill_stats }, { 46, 0, fill_team }, { 62, 1, fill_death }, { 62, 1, fill_steal },
        { 30, 1, fill_event }, { 28, 1, fill_hit }, { 29, 0, fill_hit }, { 26, 0, fill_end }, { 52, 1, fill_assign },
        { 66, 1, fill_level },
    };                                /* the flood as HitMsgN (29, not receipted: the receipted ones go at the
                                           pace of their 4-bit receipt ids, never 40 a second) */
    int k = (int)s_forge_kind, m, n, sent = 0, i, times;
    uint64_t t;
    if (!k || MEM32(SESSION) < 2u || MEM32(SESSION) > 3u)
        return;
    t = ms_now();
    if (s_forge_at && t - s_forge_at < FORGE_GAP_MS)
        return;
    s_forge_at = t;
    times = k == FORGE_FLOOD ? 60 : 1;  /* a flood: 60 hits to each machine at once */
    n = (int8_t)MEM8(MACHINE_N);
    for (m = 0; m < n && m < 15; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m, conn = MEM32(e + 0x9DCu);
        if (conn == 0xFFFFFFFFu || MEM32(e + 0x754u) == 4u)
            continue;
        if ((k == FORGE_DEATH || k == FORGE_STEAL) && !MEM8(e))
            continue;                   /* InformKiller: to the host only */
        for (i = 0; i < times; i++)
            sent += forge_send(kinds[k].type, conn, e, kinds[k].receipted, kinds[k].fill);
    }
    fprintf(stderr, "[NET] netclaim: %d forged message(s) of type %u sent, as a modified copy would (to-do 389; %ld "
            "more round(s))\n", sent, kinds[k].type, (long)s_forge_n - 1);
    if (InterlockedDecrement(&s_forge_n) <= 0)
        InterlockedExchange(&s_forge_kind, FORGE_NONE);
}

/* ---- TermMsg (43): 0x003C0930 ----------------------------------------------------------------------------
 * +0x38 the command 0-6. A client sends 0 and 2-6 to the host (a terminal used, its texts); the host answers 0 with
 * 1. The apply acts on 0 and 2-6 only on the host and on 1 only on a client, so anything else is no real copy's. */
static int check_termmsg(uint32_t m, const Sender *s, char *why, size_t n)
{
    uint32_t cmd = MEM32(m + 0x38u);
    int hosting = MEM8(HOST_FLAG) != 0;
    if (s_log)
        fprintf(stderr, "[CLAIM] TermMsg from %04X%s: command %u, terminal %u, value %08X\n", s->uid,
                s->host ? " (host)" : "", cmd, MEM16(m + 0x34u), MEM32(m + 0x40u));
    if (cmd > 6u) {
        snprintf(why, n, "terminal command %u (the game has 0-6)", cmd);
        return 2;
    }
    if (hosting && cmd == 1u) {
        snprintf(why, n, "the host's terminal answer sent to the host");
        return 2;
    }
    if (!hosting && cmd != 1u) {
        snprintf(why, n, "terminal command %u (for the host) sent to a player who is not the host", cmd);
        return 2;
    }
    if (!hosting && !s->host) {
        snprintf(why, n, "the host's terminal answer from a player who is not the host");
        return 2;
    }
    return 0;
}

int net_claim_drop(uint32_t type, uint32_t msg)
{
    Sender s;
    char why[160];
    int v;
    if (!s_init) {
        s_init = 1;
        s_log = env_flag("RECOMP_NET_CLAIM_LOG");
    }
    if (!msg || !find_sender(MEM32(msg + 8u), &s))
        return 0;                       /* no machine: the game's own apply returns at once */
    why[0] = 0;
    switch (type) {
    case 46: v = check_stats(msg, &s, why, sizeof why); break;
    case 62:                            /* to-do 407: a kill that passes counts toward the Multiplayer unlocks */
        v = check_informkiller(msg, &s, why, sizeof why);
        if (!v)
            mp_earned_informkiller(MEM16(msg + 0x34u), (int32_t)MEM32(msg + 0x38u), MEM16(msg + 0x40u),
                                   (int32_t)MEM32(msg + 0x44u), MEM32(msg + 0x3Cu) & 0x3FFu);
        break;
    case 30: v = check_stateev(msg, &s, why, sizeof why); break;
    case 28: v = check_hitmsg(msg, &s, why, sizeof why); break;
    case 52: v = check_assign(msg, &s, why, sizeof why); break;
    case 43: v = check_termmsg(msg, &s, why, sizeof why); break;
    default: v = 0; break;
    }
    if (!v)
        return 0;
    if (type < 80u) {
        uint64_t t = ms_now();
        s_said_n[type]++;
        if (!s_said_at[type] || t - s_said_at[type] >= 5000u) {
            fprintf(stderr, "[NET] machine %04X (peer id %08X) claimed %s: %s (to-do 389; %u such message(s) of type "
                    "%u since the last line)\n", s.uid, s.id, why,
                    !net_xnet_claim_check_on() ? "let through (test switch)" : v == 2 ? "dropped" : "dropped (it can "
                    "happen in an odd moment: not counted)", s_said_n[type], type);
            s_said_at[type] = t;
            s_said_n[type] = 0;
        }
    }
    if (v == 2)
        net_xnet_claim_strike(s.id, why);
    return net_xnet_claim_check_on();
}
