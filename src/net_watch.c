/**
 * Desync lines for multiplayer tests (MP-6 of online play, to-do 66;
 * docs/research/r5-online-mp3-mp6-plan.md section 4, addresses in
 * docs/research/mp/netpos-addresses.md). Off unless RECOMP_NET_WATCH=1.
 *
 * [NETPOS] once a second in a match: every player as this copy sees it
 * (position, facing, team, state), keyed by "who" = the network id of the
 * copy that owns the player + its local index, so two copies' logs line up
 * (scripts/test/multiplayer/mp_compare.py). [NETSTAT] every 10 s in a
 * session: match clock, time limit, team scores, each player's kills / score,
 * each remote machine's state and PlrTick count, our datagrams per peer.
 * Both carry w = the PC's wall clock in ms (GetSystemTimePreciseAsFileTime).
 *
 * Called from net_xnet_call (the lock held, the game thread): it only reads
 * guest memory.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "net_xnet.h"
#include "net_bots.h"

#define SESSION_STATE   0x00863D08u     /* 0 none, 2 lobby, 3 match */
#define GAME_TYPE       0x00863D04u     /* 1 local, 2 System Link, 3 Live */
#define HOST_FLAG       0x00862C5Cu
#define PLAYER_COUNT    0x006BCFEBu     /* s8 */
#define SLOT_KIND       0x00849894u     /* u8 a player: FF free, 0-3 local, F6 remote, FD bot */
#define CHARS           0x0084A5F8u     /* -> characters, 0x6D0 each */
#define TEAM            0x007761A0u     /* u32 a player */
#define STATS           0x00776280u     /* 0x2C a player: +0 kills, +2 score (s16) */
#define LIVES           0x008761F8u     /* s8, 0x24 a player */
#define LOCAL_P         0x00862CCBu     /* s8 a local player: its player index */
#define MACHINES        0x00864EC8u     /* remote machines, 0xA50 each */
#define MACHINE_COUNT   0x00864EC1u
#define CLOCK           0x00849C30u     /* float, seconds into the match */
#define TIME_LIMIT      0x00862C95u     /* s8 minutes */
#define TEAM_SCORE      0x00776B58u     /* s16 x 2 */
#define ENDING          0x00776541u
#define WINNER          0x00776BD8u

static int s_on = -1;
static uint64_t s_pos_at, s_stat_at;
static int s_xn_off = -1;               /* where a machine entry holds its XNADDR's abEnet */

static float rdf(uint32_t a)
{
    uint32_t u = MEM32(a);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static unsigned long long wall_ms(void)
{
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimePreciseAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (u.QuadPart - 116444736000000000ull) / 10000ull;     /* Unix epoch, ms */
}

/* The peer id of remote machine m: its entry holds the machine's XNADDR,
 * whose abEnet is ours (02 4B <id>, net_xnet.c); the offset is found once
 * by search and kept. */
static uint32_t xn_id_at(uint32_t a)
{
    return (uint32_t)MEM8(a + 2) | (uint32_t)MEM8(a + 3) << 8 | (uint32_t)MEM8(a + 4) << 16
           | (uint32_t)MEM8(a + 5) << 24;
}

static uint32_t machine_id(int m)
{
    uint32_t e = MACHINES + 0xA50u * (uint32_t)m, id;
    int off;
    if (s_xn_off >= 0 && MEM8(e + (uint32_t)s_xn_off) == 0x02
        && MEM8(e + (uint32_t)s_xn_off + 1) == 0x4B) {
        id = xn_id_at(e + (uint32_t)s_xn_off);
        if (net_xnet_is_peer(id))
            return id;
    }
    for (off = 0; off + 6 <= 0xA50; off++) {
        if (MEM8(e + (uint32_t)off) != 0x02 || MEM8(e + (uint32_t)off + 1) != 0x4B)
            continue;
        id = xn_id_at(e + (uint32_t)off);
        if (net_xnet_is_peer(id)) {
            if (s_xn_off != off)
                fprintf(stderr, "[NETSTAT] a machine entry holds its XNADDR's abEnet at +0x%X\n",
                        off);
            s_xn_off = off;
            return id;
        }
    }
    return 0;
}

/* Who owns player p, as "id.j": us (our id, local index) or a remote machine
 * (its peer id, its player j); bots "bot". */
static void who_of(int p, uint8_t kind, uint32_t *id, int *j, char *name, int nname)
{
    int i, m;
    *id = 0;
    *j = 0;
    name[0] = 0;
    if (kind == 0xFD) {                 /* an online host's bot: its network id (net_bots.c) */
        *id = net_bots_slot_netid(p);
        snprintf(name, (size_t)nname, "bot%d", p);
        return;
    }
    for (i = 0; i < 2; i++) {
        if ((int8_t)MEM8(LOCAL_P + (uint32_t)i) == p) {
            /* The profile pointer [0x00862CD0 + 4i] read 0x742DCFF0 live (not
             * a guest address): no local name here. */
            *id = net_xnet_my_id();
            *j = i;
            snprintf(name, (size_t)nname, "local%d", i);
            return;
        }
    }
    for (m = 0; m < (int8_t)MEM8(MACHINE_COUNT) && m < 15; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
        for (i = 0; i < 2; i++) {
            if ((int32_t)MEM32(e + 0xA3Cu + 4u * (uint32_t)i) == p) {
                int k;
                *id = machine_id(m);
                *j = i;
                if (MEM8(e + 0x7BCu + (uint32_t)i))
                    for (k = 0; k < 16 && k + 1 < nname; k++) {
                        uint8_t ch = MEM8(e + 0x794u + 0x11u * (uint32_t)i + (uint32_t)k);
                        if (!ch)
                            break;
                        name[k] = ch > 0x20 && ch < 0x80 ? (char)ch : '_';
                        name[k + 1] = 0;
                    }
                return;
            }
        }
    }
    if ((*id = net_bots_slot_netid(p)) != 0)     /* a client's stand-in for the host's bot */
        snprintf(name, (size_t)nname, "botid%04X", *id);
}

static void log_pos(unsigned long long w)
{
    int p, n = (int8_t)MEM8(PLAYER_COUNT);
    uint32_t chars = MEM32(CHARS);
    if (!chars)
        return;
    for (p = 0; p < n && p < 16; p++) {
        uint8_t kind = MEM8(SLOT_KIND + (uint32_t)p);
        uint32_t c = chars + 0x6D0u * (uint32_t)p, ctl, id;
        int j;
        char name[20];
        if (kind == 0xFF || !MEM32(c + 0x64u) || !(ctl = MEM32(c + 0x568u)))
            continue;
        who_of(p, kind, &id, &j, name, sizeof name);
        fprintf(stderr, "[NETPOS] w=%llu clk=%.2f me=%08X p=%d who=%08X.%d kind=%c team=%u "
                "x=%.1f y=%.1f z=%.1f yaw=%.1f st=%u name=%s\n", w, rdf(CLOCK),
                net_xnet_my_id(), p, id, j, kind == 0xF6 ? 'R' : kind == 0xFD ? 'B' : 'L',
                MEM32(TEAM + 4u * (uint32_t)p), rdf(c + 0x78u), rdf(c + 0x7Cu), rdf(c + 0x80u),
                rdf(c + 0x114u), MEM32(c + 0x64u), name[0] ? name : "-");
    }
}

static void log_stat(unsigned long long w, uint32_t state)
{
    int p, m, n = (int8_t)MEM8(PLAYER_COUNT);
    fprintf(stderr, "[NETSTAT] w=%llu me=%08X state=%u type=%u host=%u clk=%.2f limit=%d "
            "score=%d,%d end=%u win=%u players=%d machines=%d\n", w, net_xnet_my_id(), state,
            MEM32(GAME_TYPE), MEM8(HOST_FLAG), rdf(CLOCK), (int8_t)MEM8(TIME_LIMIT),
            (int16_t)MEM16(TEAM_SCORE), (int16_t)MEM16(TEAM_SCORE + 2u), MEM8(ENDING),
            MEM8(WINNER), n, (int8_t)MEM8(MACHINE_COUNT));
    for (p = 0; state == 3 && p < n && p < 16; p++) {
        uint8_t kind = MEM8(SLOT_KIND + (uint32_t)p);
        uint32_t id;
        int j;
        char name[20];
        if (kind == 0xFF)
            continue;
        who_of(p, kind, &id, &j, name, sizeof name);
        fprintf(stderr, "[NETSTAT]   p=%d who=%08X.%d kind=%c kills=%d score=%d lives=%d\n", p, id,
                j, kind == 0xF6 ? 'R' : kind == 0xFD ? 'B' : 'L',
                (int16_t)MEM16(STATS + 0x2Cu * (uint32_t)p),
                (int16_t)MEM16(STATS + 0x2Cu * (uint32_t)p + 2u),
                (int8_t)MEM8(LIVES + 0x24u * (uint32_t)p));
    }
    for (m = 0; m < (int8_t)MEM8(MACHINE_COUNT) && m < 15; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
        int lp = (int8_t)MEM8(LOCAL_P);
        fprintf(stderr, "[NETSTAT]   machine %d who=%08X state=%u heard=%.1f plrtick_sent=%u\n",
                m, machine_id(m), MEM32(e + 0x75Cu), rdf(e + 0x1Cu),
                lp >= 0 && lp < 16 ? MEM8(e + 0x176u + (uint32_t)lp) : 0u);
    }
    net_xnet_log_peers("[NETSTAT]  ");
}

void net_watch_tick(void)
{
    uint64_t t;
    uint32_t state;
    unsigned long long w;
    if (s_on < 0) {
        const char *e = getenv("RECOMP_NET_WATCH");
        s_on = e && *e == '1';
    }
    if (!s_on)
        return;
    t = GetTickCount64();
    state = MEM32(SESSION_STATE);
    if (state != 2 && state != 3)
        return;
    w = wall_ms();
    if (state == 3 && t - s_pos_at >= 1000) {
        s_pos_at = t;
        log_pos(w);
    }
    if (t - s_stat_at >= 10000) {
        s_stat_at = t;
        log_stat(w, state);
    }
}
