/**
 * System Link over one host UDP port (MP-2 of online play, to-do 66).
 *
 * The game's own network code (Rare's net.cpp, 0x00418240-0x0041ADB0, and
 * the System Link front end) stays as it is. Below it, the XDK's winsock
 * and XNet thunks (0x0048D66F-0x0048DAE6) are replaced (recomp_manual.c
 * calls net_xnet_call): the real XNet stack never starts, so nothing waits
 * on the Xbox's network card. Plan and the game's side of the contract:
 * docs/research/r-mp-2-systemlink.md; what was built and seen:
 * docs/research/r5-online-mp2.md.
 *
 * - Sockets: the game makes two, "game" (title port 1000, VDP) and
 *   "broadcast" (title port 1001), never closes them and only sends and
 *   receives non-blocking with one buffer. They are handles into a small
 *   table; all traffic goes through ONE host UDP socket (system_link_port,
 *   default 3074; the next free of 8 if taken).
 * - Datagram on the wire: a 16-byte header, then the game's bytes as they
 *   are. Header (v4 since to-do 382): 'C' 'K', version 4, kind, sender's title
 *   port, receiver's title port (u16 LE), sender id (u32 LE: random per
 *   run), extra (u32 LE). Kinds: 0 game data, 1 game broadcast (extra = a
 *   sequence), 2 game data through a relay (extra = the final receiver),
 *   3 hello (extra = a nonce), 4 its answer, 5 the host's peer table,
 *   6 refused (a reason), 7 keepalive. The id names the copy whatever
 *   address its datagrams come from. Other versions are dropped (logged once).
 *   To-do 382 (proof of who sent each datagram, "the proof" below): the kind's
 *   top bit says an 8-byte tag (SipHash-2-4, src/net_proof.c, under the key the
 *   two copies share) follows the payload; a keyed peer's datagrams without it
 *   are dropped before anything else.
 * - Online (MP-4, docs/research/r5-online-mp3-mp6-plan.md section 2): join by
 *   address (--join / system_link_join: the search goes there by unicast and
 *   a host answers unicast searchers); a hello with the game version (and
 *   MP-5's room key) before a peer's game data reaches the game (another
 *   version is refused, both sides log why); the host's table gives every
 *   player the others' addresses as the host hears them (to-do 384: only
 *   where needed, none between a listed game's joiners); a peer not heard
 *   directly gets hellos at all of them every
 *   250 ms for 3 s (hole punching), then its game data goes through the host
 *   (kind 2, forwarded unchanged; a relayed datagram never changes a route);
 *   keepalives every 2 s keep routers' mappings open; incoming datagrams are
 *   checked (size, magic, version, kind, 400 a second per address) before
 *   anything else, and unknown senders cannot fill the peer table.
 * - Peers: one slot per sender id, with the route (the address its last
 *   datagram came from, or the host's table's) and an opaque IN_ADDR
 *   10.254.0.<slot + 1> the game sees. Rare finds a connection by that
 *   IN_ADDR (0x00418D90), so it must stay the same per peer.
 * - XNADDR (0x24 bytes): abEnet = 02 4B <id>: a locally administered "MAC"
 *   holding the id, so a converted XNADDR finds the same peer slot as its
 *   datagrams; no address in it (to-do 384: the game passes XNADDRs on).
 * - Broadcast (255.255.255.255:1001, the session search, every 2 s) goes to
 *   every other copy on this PC by loopback (ports 3074-3081 and the 8 from
 *   system_link_port) and, on the LAN, to the directed broadcast address of
 *   every network this PC is on, same ports. A copy that gets one search
 *   twice drops the second; our own coming back is dropped.
 * - Peer table: the host (the copy that made the session key) sends every
 *   player in its game the addresses it heard the others from, so a third
 *   player reaches the others before hearing from them (the game is full
 *   mesh); to-do 384 keeps them to what each player needs.
 * - The host's orders (the table, 8 bots, 9 leave, 10 rules, 11 drop) are taken from the session's host only
 *   (to-do 380, "the host's orders only from the host" below): the game's own machine table names it.
 * - A player who ignores the host's ask to leave is put out for the rest of the session (to-do 385, "players
 *   put out" below): its id and its address refused, the other players told to drop it (kind 11).
 * - Connection status: CONNECTED while a peer was heard in the last 6 s,
 *   LOST after (the game then unregisters and connects again, 0x00264560);
 *   PENDING until the first datagram, LOST if none 6 s after XNetConnect.
 * - Keys: made random (a System Link XNKID), registered keys only stored.
 * - QoS (Xbox Live matchmaking) succeeds doing nothing / fails lookups.
 *
 * Address: loopback (127.0.0.1) from boot, so Windows' firewall never asks a
 * player who never opens multiplayer; all addresses (LAN, the address of the
 * PC's default route advertised) once System Link is picked.
 * RECOMP_NET_LAN=0 keeps it on this PC only.
 *
 * Logs: [NET] start, each thunk's first call from each caller (with the
 * caller's return address: the game's network surface, VERIFY 4), peers
 * by number only (never an IP address: MP-5 rule), key and status
 * changes, a traffic summary every 30 s. RECOMP_NET_LOG=1 adds each
 * thunk call, =2 each datagram too.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define _CRT_RAND_S
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#else
#include <windows.h>            /* the toolkit's Win32 layer (src/compat/posix) */
#include "winsock_posix.h"      /* to-do 390: BSD sockets under Winsock's names */
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "custom_maps.h"                /* to-do 444 */
#include "settings.h"
#include "net_xnet.h"
#include "net_router.h"
#include "room_code.h"
#include "tree_check.h"
#include "aim_assist.h"         /* to-do 378: the host's Allow Aim Assist (KIND_RULES) */
#include "net_rules.h"          /* to-do 404 / 405: Allow MP Unlocks and Debug in KIND_RULES' flags */
#include "game_modes.h"         /* to-do 427: the game mode in KIND_RULES */
#include "match_awards.h"       /* to-do 510: KIND_AWARDS */
#include "net_proof.h"          /* to-do 382: the tags */
#include "text_chat.h"          /* to-do 428: TEXT_CHAT_PORT */
#include "votes.h"              /* to-do 430: KIND_VOTE */

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

/* Winsock errors as the Xbox's (same numbers as the PC's). */
#define XE_WOULDBLOCK   10035
#define XE_MSGSIZE      10040
#define XE_ADDRINUSE    10048
#define XE_NETDOWN      10050
#define XE_HOSTUNREACH  10065
#define XE_INVAL        10022
#define XE_NOTSOCK      10038
#define XE_NOTINIT      10093

#define XFIONBIO        0x8004667Eu
#define XFIONREAD       0x4004667Fu

/* Header (16 bytes since MP-3): 'C' 'K', version, kind, sender's title port,
 * receiver's title port, sender id, extra (all LE). Other versions are
 * dropped (one log line). Version 3 (MP-4): hello / answer / refuse, relay,
 * keepalive, the table with LAN addresses. Version 4 (to-do 382): the tags
 * (KIND_TAGGED), the hello's key half, the table's pair keys. */
#define HDR_SIZE        16
#define NET_VERSION     4
#define KIND_TAGGED     0x80u           /* to-do 382: in the kind byte: a tag follows the payload (a relay
                                           request: the receiver's, then the relay's) */
#define TAG_SIZE        NET_PROOF_TAG
#define KEY_SIZE        NET_PROOF_KEY
#define REKEY_QUIET_MS  10000u          /* to-do 382: a peer quiet this long may give new keys (it forgot us) */
#define KIND_DATA       0               /* game datagram */
#define KIND_BCAST      1               /* game broadcast; extra = sequence */
#define KIND_RELAY      2               /* game datagram through a relay; extra = final receiver */
#define KIND_HELLO      3               /* extra = nonce; payload HELLO_SIZE */
#define KIND_ANSWER     4               /* extra = the hello's nonce; + the address we saw */
#define KIND_TABLE      5               /* host's peer table; never to the game */
#define KIND_REFUSE     6               /* payload: reason byte, text */
#define KIND_KEEP       7               /* keepalive, no payload; extra: KEEP_SAYS_HOST (to-do 467), 0 = plain */
#define KIND_BOTS       8               /* the host's bots (net_bots.c): their PlrTick records; never to
                                           the game's sockets */
#define KIND_LEAVE      9               /* the host to a player it puts out (to-do 362: Max# Players
                                           lowered); payload: the reason byte */
#define KIND_RULES      10              /* the host's own settings for its game, every RULES_MS (to-do 378);
                                           payload: version 1, flags (bit 0: Allow Aim Assist); never to the
                                           game's sockets (an older copy drops the kind) */
#define KIND_DROP       11              /* the host to its players: drop a player it put out for the session
                                           (to-do 385); payload: version 1, the id (u32 LE), the reason byte */
#define KIND_PING       12              /* to-do 367: the Servers page times a host (net_ping.c, its own socket): the
                                           room key (u32 LE); extra = a nonce */
#define KIND_PONG       13              /* ... the host's answer, no payload; extra = that nonce. Neither makes a
                                           peer of anyone; an older copy drops both kinds */
#define KIND_VOTE       14              /* to-do 430: votes, both ways, only between the host and a player of its game
                                           (votes.c has the layout) */
#define KIND_AWARDS     15              /* to-do 510: the host's match awards, every RULES_MS for 15 s after the
                                           match's end (match_awards.c); 14 is the votes' (to-do 430) */
#define KIND_LAST       KIND_AWARDS
#define REFUSE_OUT      6               /* a refusal's reason (to-do 385): this copy, or another from its address,
                                           was put out of the host's game for the session */
#define KEEP_SAYS_WILL  4u              /* to-do 536, in a keepalive's extra: a joiner tells its host whether its Take
                                           Over as Host is on ... */
#define KEEP_WILL       8u              /* ... it is */
#define RULES_MS        500u
#define HELLO_SIZE      48              /* v4: + our half of the pair's key (to-do 382) */
#define TABLE_MS        10000u
#define TABLE_ENTRY     33              /* id, seen ip + port, LAN ip + port, flags, the pair's key (v4) */
#define PUNCH_MS        3000u           /* hellos to every known address of a new peer */
#define PUNCH_EVERY     250u
#define HELLO_EVERY     1000u           /* until answered */
#define KEEP_MS         2000u           /* keepalive to a quiet peer (NAT mappings) */
#define KEEP_FOR_MS     30000u          /* ... while heard in the last 30 s */
#define PENDING_LEN     8               /* game data held until the sender's hello */
#define PENDING_MS      3000u
#define RATE_CAP        400u            /* datagrams a second from one address */
#define SEARCHER_MS     10000u          /* a unicast searcher gets our broadcasts */
#define MAX_GAME_BYTES  0x500           /* Rare's receive buffer */
#define MAX_PAYLOAD     1400            /* ours, header included */
#define LOST_MS         6000u           /* above the game's own 4 s */
#define SUMMARY_MS      30000u
#define SCAN_FIRST      3074
#define SCAN_COUNT      8

#define MAX_SOCKS       4
#define QUEUE_LEN       64
#define MAX_PEERS       32
#define GAME_SESSION    0x00863D08u     /* 0 none, 1 joining, 2 lobby, 3 match, 4 leaving, 5 Create */
#define GAME_MACHINES   0x00864EC8u     /* the remote machines, 0xA50 each; +0 non-zero = the host */
#define GAME_MACHINE_N  0x00864EC1u     /* s8 */
#define MAX_KEYS        4
#define SOCK_BASE       0x0100u         /* handles the game gets */

typedef struct {
    uint16_t len;
    uint16_t src_port;                  /* the sender's title port */
    int      peer;
    uint8_t  data[MAX_GAME_BYTES];
    /* to-do 382, while held for a key (a peer's pend): the header as it came, and its tag (if it had one) */
    uint8_t  hdr[HDR_SIZE];
    uint8_t  tag[TAG_SIZE];
    uint8_t  tagged;
} Datagram;

typedef struct {
    int      used;
    uint16_t title_port;                /* 0 = not bound */
    int      broadcast;
    Datagram q[QUEUE_LEN];
    int      head, count;
} TitleSock;

typedef struct {
    int      used;
    uint32_t id;
    int      have_route;
    int      route_src;                 /* 2 the host's table, 3 heard (1 its XNADDR: before to-do 384) */
    struct sockaddr_in route;
    int      have_xnaddr;
    uint8_t  xnaddr[0x24];              /* as the game gave it to us */
    uint8_t  kid[8];
    int      have_kid;
    uint64_t last_heard;                /* ms; 0 = never */
    uint64_t connect_at;                /* XNetConnect, 0 = none */
    int      lost;                      /* LOST reported */
    uint32_t pk_in, pk_out;
    uint64_t tot_in, tot_out;           /* datagrams since the start */
    uint64_t by_in, by_out;
    /* MP-4 */
    int      hello_ok;                  /* its hello passed the version check */
    uint32_t pw_gen;                    /* ... and the host's password of that number (s_pw_gen) */
    int      answered;                  /* it answered ours: it hears us */
    int      vouched;                   /* in the host's table (the host checked it) */
    int      refused;
    int      in_session;                /* the game converted its XNADDR / connected */
    int      game_ref;                  /* the game has seen its IN_ADDR */
    int      in_table;                  /* the table we last got lists it */
    int      says_host;                 /* to-do 380: its last hello / answer (467: or keepalive) said it hosts */
    int      proven;                    /* to-do 467: a datagram of its with our shared key's tag came: its address
                                           is real (it heard our half of the key there) */
    int      host_tell;                 /* ... this copy stopped hosting: how often that is still said to it */
    int      will;                      /* to-do 536: it said its Take Over as Host is on */
    uint64_t host_told_at;              /* ... when this copy last said whether it hosts (host_tell_tick) */
    uint16_t said_order;                /* to-do 380: "not the host" logged, a bit per kind (kind - 5) */
    uint32_t nonce;                     /* of our last hello */
    uint64_t hello_at;                  /* our last hello */
    uint64_t punch_until;               /* hellos to every candidate until then */
    uint64_t punch_start;
    int      punching;
    int      said_nopath;               /* "no direct path and no relay" logged */
    uint64_t last_sent;
    uint32_t relay_id;                  /* 0 = direct */
    uint32_t lan_ip;                    /* from its hello / the table (network order) */
    uint16_t lan_port;
    int      ncand;
    struct sockaddr_in cand[3];         /* table seen, table LAN, (XNADDR: before to-do 384, unused) */
    int      npend;
    uint64_t pend_at;
    Datagram pend[PENDING_LEN];
    /* To-do 382 (the proof). */
    uint8_t  key[KEY_SIZE];             /* the key this copy and the peer share */
    int      key_src;                   /* 0 none, 1 from the hellos (our halves XOR'd), 2 the host's table */
    uint64_t key_at;                    /* when it last changed */
    uint8_t  half[KEY_SIZE];            /* ours for this peer (every hello / answer to it) */
    int      have_half;
    uint8_t  their_half[KEY_SIZE];      /* from its hello / answer */
    uint16_t said_tag;                  /* "without its proof" logged, a bit per kind */
    uint64_t out_until;                 /* to-do 385: its refusal "put out" (reason 6) holds until then (0 = for good,
                                           as other refusals) */
    uint64_t added;                     /* to-do 388: when the slot went to it */
    /* To-do 387: its last search reply, held until it answers our hello (reply_pass, reply_release) */
    uint8_t  rep[107];
    int      rep_held;
    uint16_t rep_sport;
    uint64_t rep_at;
    struct sockaddr_in rep_from;
} Peer;

static SRWLOCK s_lock = SRWLOCK_INIT;
static int s_started;                   /* host socket tried */
static SOCKET s_udp = INVALID_SOCKET;
static uint16_t s_port;                 /* our host port (0 = none) */
static uint32_t s_ip;                   /* advertised, network order */
static uint32_t s_id;
static int s_lan;                       /* LAN wanted (RECOMP_NET_LAN=0: no) */
static int s_lan_bound;                 /* bound on all addresses */
static uint32_t s_bseq;                 /* our broadcasts' sequence */
static struct { uint32_t id, seq; } s_seen[32];   /* broadcasts had */
static int s_seen_at;
static int s_hosting;                   /* we made the session's key */
static uint8_t s_host_kid[8];
static uint64_t s_table_at;
static int s_table_due;
static int s_badver;                    /* other-version datagrams */
static int s_log;                       /* RECOMP_NET_LOG */
static int s_err;                       /* WSAGetLastError */
static TitleSock s_socks[MAX_SOCKS];
static Peer s_peers[MAX_PEERS];
static struct { int used; uint8_t kid[8], key[16]; } s_keys[MAX_KEYS];
static uint8_t s_last_kid[8];
static int s_have_last_kid;

/* MP-4 */
static struct sockaddr_in s_join;       /* --join / system_link_join: the search goes there too */
static int s_have_join;
static uint32_t s_join_host;            /* to-do 66: the id first heard from s_join (0 = not yet) */
static int s_join_refused;              /* its refusal: 2 another version, 3 another room, 4 the password
                                           (to-do 367), 5 needs its code, 6 put out of that game (to-do 385) */
static volatile LONG s_leave_reason;    /* to-do 362: the host asked this copy to leave (0 none) */
static uint32_t s_env_key;              /* system_link_key as started (the code box's key replaces it) */
static int s_nofanout;                  /* RECOMP_NET_NOFANOUT=1: no loopback / LAN search (tests) */
static int s_lanaddr = 1;               /* RECOMP_NET_LANADDR=0: never try LAN / XNADDR addresses */
static uint32_t s_table_from;           /* the peer whose table we hold (the host) */
static int s_seen_said;                 /* the outside view of our address was logged */
static char s_version[16];              /* this build's game version (hello) */
static uint32_t s_room_key;             /* MP-5's room key (0 = none) */
static struct { uint32_t id; struct sockaddr_in a; uint64_t until; int said; } s_searchers[8];
static struct { uint32_t ip; uint16_t port; uint64_t sec; uint32_t n; } s_rate[16];
static uint32_t s_relayed, s_drop_rate, s_drop_hello, s_relay_out, s_relay_in;
static int s_router_on;                 /* MP-5: net_router asked for our port (2: the test address below) */
/* To-do 367 (the server browser): a public game's password. The host keeps its own; a joiner the one typed
 * for the game it joins. Neither ever leaves this PC: the hello carries a check of it (FNV-1a over the room
 * key and the password, 32 bits, in the hello's spare bytes 2-3 and 14-15), and only a host with a password
 * checks it (reason 4 when it differs or is missing). */
static char s_host_pw[64], s_join_pw[64];
static uint32_t s_pw_gen;               /* counts the host's passwords (pw_owed) */
static uint32_t s_test_outside;         /* RECOMP_NET_TEST_OUTSIDE=<IPv4> (tests): the room code's address
                                           without the router step (loopback copies get a code) */
static uint32_t s_host_pin;             /* to-do 380: the host before the game's machine table names it */
static uint32_t s_host_said;            /* the host last logged */
static uint32_t s_drop_order;           /* to-do 380: host orders from a peer that is not the host */
static int s_any_host;                  /* RECOMP_NET_ANY_HOST=1: host orders from anyone (tests: as before 380) */

/* To-do 381: wrong room codes per address (IPv4, any port: an attacker changes ports for free). */
#define GUESS_TRIES     5               /* different wrong codes from one address (each refused) ... */
#define GUESS_LOCK_MS   600000u         /* ... then it is ignored this long (10 minutes; RECOMP_NET_LOCK_MS) */
#define GUESS_SLOTS     32
typedef struct {
    uint32_t ip;                        /* network order; 0 = a free slot */
    uint64_t last, until;               /* the last wrong code; locked until (0 = not locked) */
    int      n;
    uint32_t tried[GUESS_TRIES];        /* the wrong codes' keys (the same one again counts once) */
} Guess;
static Guess s_guess[GUESS_SLOTS];
static uint64_t s_guess_ms = GUESS_LOCK_MS;
static uint32_t s_drop_locked;          /* datagrams from a locked-out address */
static int s_all_public;                /* RECOMP_NET_ALL_PUBLIC=1: no address counts as this network (tests) */

/* To-do 384 (players' addresses kept to what is needed; "the host's table" and "hellos" below). */
static int s_host_only;                 /* this host's joiners reach each other only through it (listed games;
                                           RECOMP_NET_HOST_ONLY=1, net_xnet_set_host_only) */
static int s_host_only_env;             /* ... as the test switch started it */
/* To-do 536 (Take Over as Host; "the backup host" below). */
static int s_pub_heard;                 /* a joiner: this session's host runs a Public game (its table says so); kept
                                           for the session, so a copy that takes the game over goes on hiding addresses */
static uint32_t s_backup;               /* the player who takes over if the host leaves: the host's pick, or as heard */
static int s_moving;                    /* inside the game's handover (net_host_migrate) */
static uint32_t s_mach_sig;             /* the game's machine table as the host last sent its table for */

/* To-do 382 (the proof; "proof of who sent each datagram" below). */
static uint8_t s_pair_secret[KEY_SIZE]; /* the host's: its players' pair keys come from it (pair_key) */
static int s_have_pair_secret;
static uint32_t s_drop_tag;             /* datagrams from a keyed peer without its proof */
static uint32_t s_search_wait;          /* to-do 433: broadcasts not sent to a searcher whose hello hasn't passed */
static int s_table_rep;                 /* the host's tables again soon after a change (1 s, 3 s) */
static uint64_t s_table_rep_at;

/* To-do 385 (a kick a modified copy cannot ignore; "players put out" below). */
#define OUT_SLOTS       16
#define OUT_REFUSED_MS  10000u          /* a "put out" refusal from a host holds this long here */
typedef struct {
    uint32_t id;
    uint32_t ip;                        /* network order; 0 = the id only (a joiner told by the host) */
    int      mine;                      /* this copy put it out as the host (its players get the drop order) */
    uint32_t new_id;                    /* the last other id refused from its address (logged once each) */
    uint8_t  reason;                    /* the drop order's reason: 1 ignored the ask to leave (385), 2 impossible
                                           claims (389) */
    uint64_t refused_at;                /* ... and when (at most one refusal a second) */
    uint64_t until;                     /* to-do 430: voted out: only until then (0 = for the session) */
} OutEntry;
static OutEntry s_out[OUT_SLOTS];
static int s_nout;
static uint32_t s_drop_out;             /* datagrams to or from players put out, or from their address */
static int s_ignore_leave;              /* RECOMP_NET_IGNORE_LEAVE=1: the host's ask to leave ignored, as a modified
                                           copy would (tests) */
#define OUT_GRACE_MS    1000u           /* after the host dropped a machine it asked to leave: its game data still in
                                           flight is dropped ... */
#define OUT_WATCH_MS    5000u           /* ... and its game data after that, until then, puts it out */
#define MAX_WATCH       4
static struct { uint32_t id; uint64_t since, asked; } s_watch[MAX_WATCH];   /* the host's watched players (0 free) */

/* To-do 383 (garbage packets): game datagrams of a shape the game's readers never get from a real copy
 * (game_bytes_ok), and the datagrams the game's own reader stopped in (net_xnet_msg_dropped, from the
 * reader guard in recomp_manual.c). */
static uint32_t s_drop_shape, s_drop_msg;
static uint32_t s_conn_held, s_conn_closed;     /* to-do 388: strangers' game data held back, connections closed */
static int s_rx_peer = -1;              /* the peer of the datagram the game took last */
static uint16_t s_rx_port;              /* ... and the title port it went to (1000 game, 1001 broadcast) */
static int s_sender_check = -1;         /* RECOMP_NET_SENDER_CHECK=0: logs what it would drop, drops nothing */
static int s_shape_check = 1;           /* RECOMP_NET_SHAPE_CHECK=0: every shape reaches the game (tests) */
#define CENSUS_TYPES    80
static int s_census;                    /* RECOMP_NET_MSG_CENSUS=1 (to-do 389's research): the game's message types
                                           each sender's datagrams carried, in the 30 s summary */
static uint32_t s_census_n[MAX_PEERS][CENSUS_TYPES];
static int s_msg_log;                   /* RECOMP_NET_MSG_LOG=1 (to-do 386's research): each game message type taken,
                                           with its sender, but the steady ones (12 PlrTick, 0 / 1 receipts); 2: all */
static uint32_t host_id(const char **how);
static int s_claim_check = 1;           /* to-do 389: RECOMP_NET_CLAIM_CHECK=0: impossible claims logged, not dropped */
static uint32_t s_claim_drops, s_claim_outs;    /* ... dropped, players put out for them (the summary) */
static int s_join_check = 1;            /* to-do 395: RECOMP_NET_JOIN_CHECK=0: joined machines that never answer logged,
                                           not removed; failed joins never put on hold */
static int s_code_check = 1;            /* to-do 395: RECOMP_NET_NONCE_CHECK=0: replayed join codes logged only */
static int s_join_log;                  /* RECOMP_NET_JOIN_LOG=1: a line for every joined machine's first answer */
static uint32_t s_jreq_refused[4];      /* join requests refused: a replayed code, a failed id, an address on hold,
                                           its address's unanswered joins full (the summary) */
static uint32_t s_join_removed, s_join_answered, s_join_held;
static uint32_t s_team_left_out;        /* to-do 399: team picks that left out a machine (the summary) */
static uint32_t s_team_changed;         /* ... and came out other than the game's own pick */

/* To-do 387 (fake games kept out of the Join list; "search replies" below). */
static int s_find_check = 1;            /* RECOMP_NET_REPLY_CHECK=0: every search reply reaches the game (tests) */
static uint32_t s_rep_passed, s_rep_stale, s_rep_odd, s_rep_held, s_rep_second, s_rep_moved, s_rep_away;

/* The reply code (to-do 66; docs/research/mp/66-reply-code-plan.md). A joiner asks STUN from the
 * game's own port (gstun_*: the outside address and port the router gave it, where the host must
 * send); the host sends keepalives to a pasted reply code's address (s_reply) so its router lets
 * the joiner's search in. */
#define GSTUN_EVERY     1000u           /* a request until answered ... */
#define GSTUN_TRIES     8               /* ... this many times */
#define REPLY_EVERY     250u            /* the host's keepalives to a reply code's address ... */
#define REPLY_FOR_MS    60000u          /* ... for this long, or until the player is heard */
#define MAX_REPLY       4
static struct sockaddr_in s_gstun_srv;  /* the STUN server (resolved at the join) */
static int s_gstun_state;               /* 0 idle, 1 asking, 2 answered, 3 no answer */
static int s_gstun_tries;
static uint64_t s_gstun_at;
static uint8_t s_gstun_tx[12];
static uint32_t s_gstun_ip;             /* network order */
static uint16_t s_gstun_port;           /* host order */
static struct {
    int used, state;                    /* NET_REPLY_* */
    struct sockaddr_in a;
    uint64_t from, until, last;
} s_reply[MAX_REPLY];
static int s_reply_last = -1;           /* the latest one taken (the lobby's line) */

/* traffic since the last summary */
static uint64_t s_sum_at;
static uint32_t s_pk_out, s_pk_bcast, s_pk_in, s_drop_nosock, s_drop_full,
                s_drop_bad, s_send_fail, s_drop_dup;
static uint64_t s_by_out, s_by_in;

static void impair_init(void);
static void impair_summary(void);

static const char *const s_names[NETX_COUNT] = {
    "socket", "ioctlsocket", "setsockopt", "bind", "WSARecvFrom",
    "WSASendTo", "WSAGetLastError", "WSAStartup", "XNetStartup",
    "XNetRandom", "XNetCreateKey", "XNetRegisterKey", "XNetUnregisterKey",
    "XNetXnAddrToInAddr", "XNetInAddrToXnAddr", "XNetGetTitleXnAddr",
    "XNetConnect", "XNetGetConnectStatus", "XNetUnregisterInAddr",
    "XNetQosListen", "XNetQosLookup", "XNetQosRelease",
    "XNet 0x0048D8BE (3 args)",
};
/* stack bytes each pops (stdcall) */
static const uint8_t s_args[NETX_COUNT] = {
    3, 3, 5, 3, 9, 9, 0, 2, 1, 2, 2, 2, 1, 3, 3, 1, 1, 1, 1, 5, 12, 1, 3,
};

static uint64_t now_ms(void)
{
    return GetTickCount64();
}

static double run_s(void)
{
    static uint64_t t0;
    if (!t0)
        t0 = now_ms();
    return (double)(now_ms() - t0) / 1000.0;
}

static uint32_t rnd32(void)
{
    unsigned v = 0;
    if (rand_s(&v))
        v = (unsigned)(GetTickCount64() * 2654435761u) ^ GetCurrentProcessId();
    return v;
}

static void rnd_fill(uint8_t *p, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        p[i] = (uint8_t)rnd32();
}

static int env_on(const char *name)
{
    const char *e = getenv(name);
    return e && (*e == '1' || !_stricmp(e, "on") || !_stricmp(e, "true")
                 || !_stricmp(e, "yes"));
}

/* Set to off (0 / off / false / no); unset is not off. */
static int env_off(const char *name)
{
    const char *e = getenv(name);
    return e && (*e == '0' || !_stricmp(e, "off") || !_stricmp(e, "false")
                 || !_stricmp(e, "no"));
}

int net_system_link(void)
{
    static int on = -1;
    if (on < 0)
        on = env_on("RECOMP_SYSTEM_LINK");  /* no --debug needed (MP-3, user 2026-11-22) */
    return on;
}

/* ---- addresses ------------------------------------------------------------ */

/* The opaque IN_ADDR of peer slot i: 10.254.0.<i + 1> (network order). */
static uint32_t peer_inaddr(int i)
{
    return 10u | (254u << 8) | ((uint32_t)((i + 1) >> 8) << 16)
           | ((uint32_t)((i + 1) & 0xFF) << 24);
}

static int peer_from_inaddr(uint32_t ina)
{
    int i;
    if ((ina & 0xFFFFu) != (10u | (254u << 8)))
        return -1;
    i = (int)(((ina >> 16) & 0xFF) << 8 | (ina >> 24)) - 1;
    return i >= 0 && i < MAX_PEERS && s_peers[i].used ? i : -1;
}

static int find_peer(uint32_t id)
{
    int i;
    for (i = 0; i < MAX_PEERS; i++)
        if (s_peers[i].used && s_peers[i].id == id)
            return i;
    return -1;
}

/* To-do 383 (garbage packets): lines about senders' slots (new, connected, hello, refused, table full) at most
 * PEER_LINES every 10 s; net_fuzz.py's made-up senders wrote ~540 a second ("peer table full"). */
#define PEER_LINES      30
static int peer_line_ok(void)
{
    static uint64_t win;
    static int n;
    static uint32_t left;
    uint64_t t = now_ms();
    if (t - win >= 10000u) {
        if (left)
            fprintf(stderr, "[NET] t=%.1f %u line(s) about new senders left out (a flood of them)\n", run_s(), left);
        win = t;
        n = 0;
        left = 0;
    }
    if (n < PEER_LINES) {
        n++;
        return 1;
    }
    left++;
    return 0;
}

static int game_machine(uint32_t id);

/* To-do 383: 1 = the game has a connection open at this slot's IN_ADDR (Rare's table [0x0084BEAC], [0x0084BEB0]
 * entries of 0x11A8: +0 in use, the address at +0x14 or +0x24, as its finder 0x00418D90 compares). Such a slot
 * never goes to a new sender: the game would take the newcomer's datagrams as that connection's (the game
 * keeps strangers' connections and never unregisters them). */
static int game_conn(int i)
{
    uint32_t tab = MEM32(0x0084BEACu), ina = peer_inaddr(i), c;
    int k, n = (int32_t)MEM32(0x0084BEB0u);
    for (k = 0; tab && k < n && k < 64; k++) {
        c = tab + 0x11A8u * (uint32_t)k;
        if (MEM32(c) && (MEM32(c + 0x14u) == ina || MEM32(c + 0x24u) == ina))
            return 1;
    }
    return 0;
}

/* A slot that may go to a new sender: quiet 10 s, not a player in this copy's lobby or match (the game's
 * machine table), not one the host's table vouched for, and no game connection at its IN_ADDR. Before to-do 383
 * a sender that passed a hello, or whose datagram the game had read (any search did), kept its slot for good:
 * 48 made-up searchers filled the 32 slots and every new player (and hello) after them was turned away ("peer
 * table full"). */
static int evictable(int i)
{
    const Peer *p = &s_peers[i];
    return p->used && p->id != s_id && !p->vouched && now_ms() - p->last_heard > 10000u && !game_machine(p->id)
           && !game_conn(i);
}

/* A slot handed to a new sender. To-do 388: its last sender's datagrams still queued for the game go with it (the
 * game would read them as the newcomer's: the same IN_ADDR); do_recvfrom skips a datagram of peer -1. */
static void slot_give(int k, uint32_t id)
{
    int s, j;
    for (s = 0; s < MAX_SOCKS; s++)
        for (j = 0; s_socks[s].used && j < s_socks[s].count; j++)
            if (s_socks[s].q[(s_socks[s].head + j) % QUEUE_LEN].peer == k)
                s_socks[s].q[(s_socks[s].head + j) % QUEUE_LEN].peer = -1;
    memset(&s_peers[k], 0, sizeof s_peers[k]);
    s_peers[k].used = 1;
    s_peers[k].id = id;
    s_peers[k].added = now_ms();
}

static int add_peer(uint32_t id, const char *why)
{
    int i = find_peer(id), k;
    if (i >= 0)
        return i;
    for (i = 0; i < MAX_PEERS; i++)
        if (!s_peers[i].used)
            break;
    if (i == MAX_PEERS) {               /* full: a slot the game never saw first (its IN_ADDR is nobody's yet) */
        for (k = 0; k < MAX_PEERS && i == MAX_PEERS; k++)
            if (!s_peers[k].game_ref && evictable(k))
                i = k;
        for (k = 0; k < MAX_PEERS && i == MAX_PEERS; k++)
            if (evictable(k))
                i = k;
    }
    if (i < MAX_PEERS) {
        slot_give(i, id);
        if (peer_line_ok())
            fprintf(stderr, "[NET] t=%.1f peer #%d: new (%s)%s\n", run_s(), i,
                    why, id == s_id ? ", ourselves" : "");
        return i;
    }
    if (peer_line_ok())
        fprintf(stderr, "[NET] peer table full: a %s dropped\n", why);
    return -1;
}

/* To-do 383: a sender heard directly. One address (any port: ports cost an attacker nothing) holds at most IP_SLOTS
 * slots outside the game's machine table; a new id from it past that takes over its own oldest such slot (one the
 * game never saw first), so made-up senders from one address can no longer fill the table. A household or a LAN
 * behind one router has its players in the machine table once they join. */
#define IP_SLOTS        8

/* A slot outside the game heard from directly: not ourselves, none the host's table vouched for, no player in the
 * game's machine table. */
static int stranger_slot(int k)
{
    const Peer *q = &s_peers[k];
    return q->used && q->id != s_id && !q->vouched && q->route_src == 3 && !game_machine(q->id);
}

/* To-do 388: the table full (no slot free or quiet): a sender from an address holding mine stranger slots takes the
 * oldest such slot without a game connection of the address holding the most, when that is more than mine + 1, so
 * a few addresses (IP_SLOTS each) can no longer fill the table and keep everyone else out (a real joiner's address
 * holds none or one); -1 none. A flood from about as many addresses as slots still can. *most = that address's. */
static int fair_slot(const struct sockaddr_in *from, int mine, int *most)
{
    int k, j, c, at = -1;
    *most = 0;
    for (k = 0; k < MAX_PEERS; k++) {
        if (!stranger_slot(k) || s_peers[k].route.sin_addr.s_addr == from->sin_addr.s_addr || game_conn(k))
            continue;
        for (c = 0, j = 0; j < MAX_PEERS; j++)
            c += stranger_slot(j) && s_peers[j].route.sin_addr.s_addr == s_peers[k].route.sin_addr.s_addr;
        if (c > *most || (c == *most && s_peers[k].added < s_peers[at].added)) {
            *most = c;
            at = k;
        }
    }
    return *most > mine + 1 ? at : -1;
}

static int table_room(void)
{
    int k;
    for (k = 0; k < MAX_PEERS; k++)
        if (!s_peers[k].used || evictable(k))
            return 1;
    return 0;
}

static int add_peer_from(uint32_t id, const char *why, const struct sockaddr_in *from)
{
    int i = find_peer(id), k, n = 0, old = -1, most;
    static uint64_t said_at, said_fair;
    if (i >= 0)
        return i;
    for (k = 0; k < MAX_PEERS; k++) {
        const Peer *q = &s_peers[k];
        if (!stranger_slot(k) || q->route.sin_addr.s_addr != from->sin_addr.s_addr)
            continue;
        n++;
        if (game_conn(k))
            continue;                   /* counted, never handed on (the game's connection is at its IN_ADDR) */
        if (old < 0 || (s_peers[old].game_ref && !q->game_ref)
            || (s_peers[old].game_ref == q->game_ref && q->last_heard < s_peers[old].last_heard))
            old = k;
    }
    if (n < IP_SLOTS) {
        if (!table_room() && (k = fair_slot(from, n, &most)) >= 0) {
            if (!said_fair || now_ms() - said_fair >= 10000u) {
                said_fair = now_ms();
                fprintf(stderr, "[NET] t=%.1f the peer table is full: the oldest slot (#%d) of an address holding %d "
                        "outside the game goes to a new sender (%s) from an address holding %d (to-do 388)\n",
                        run_s(), k, most, why, n);
            }
            slot_give(k, id);
            return k;
        }
        return add_peer(id, why);
    }
    if (old < 0) {                      /* its slots all hold game connections: no more for that address */
        if (peer_line_ok())
            fprintf(stderr, "[NET] t=%.1f an address holds %d peer slots outside the game, all with game "
                    "connections: its new sender dropped\n", run_s(), n);
        return -1;
    }
    if (!said_at || now_ms() - said_at >= 10000u) {
        said_at = now_ms();
        fprintf(stderr, "[NET] t=%.1f an address holds %d peer slots outside the game: its oldest (#%d) goes to its "
                "new sender\n", run_s(), n, old);
    }
    slot_give(old, id);
    return old;
}

/* The sender id an XNADDR names: ours carry it in abEnet (02 4B id); any
 * other is named by its address and port. */
static uint32_t xnaddr_id(const uint8_t *xn)
{
    if (xn[10] == 0x02 && xn[11] == 0x4B)
        return (uint32_t)xn[12] | (uint32_t)xn[13] << 8
               | (uint32_t)xn[14] << 16 | (uint32_t)xn[15] << 24;
    {
        uint32_t h = 2166136261u;
        int k;
        for (k = 0; k < 10; k++)
            h = (h ^ xn[k]) * 16777619u;
        return h | 0x80000000u;
    }
}

static void make_xnaddr(uint8_t *xn, uint32_t id, uint32_t ip, uint16_t port_be)
{
    memset(xn, 0, 0x24);
    memcpy(xn, &ip, 4);                 /* ina */
    memcpy(xn + 8, &port_be, 2);        /* wPortOnline */
    xn[10] = 0x02;                      /* abEnet: locally administered */
    xn[11] = 0x4B;
    xn[12] = (uint8_t)id;
    xn[13] = (uint8_t)(id >> 8);
    xn[14] = (uint8_t)(id >> 16);
    xn[15] = (uint8_t)(id >> 24);
}

/* ---- the host socket ------------------------------------------------------ */

static uint32_t lan_ip(void)
{
    /* The address a datagram to the internet would leave from; connect on
     * UDP sends nothing. */
    SOCKET t = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in a = { 0 };
    int n = sizeof a;
    uint32_t ip = htonl(INADDR_LOOPBACK);
    if (t == INVALID_SOCKET)
        return ip;
    a.sin_family = AF_INET;
    a.sin_port = htons(9);
    a.sin_addr.s_addr = htonl(0xC0000201u);     /* 192.0.2.1 (TEST-NET) */
    if (!connect(t, (struct sockaddr *)&a, sizeof a)
        && !getsockname(t, (struct sockaddr *)&a, &n)
        && a.sin_addr.s_addr)
        ip = a.sin_addr.s_addr;
    closesocket(t);
    return ip;
}

/* A new host socket bound to addr:port (network order addr), set up as all
 * ours are; INVALID_SOCKET if the port is taken. SO_EXCLUSIVEADDRUSE: a
 * copy holding 127.0.0.1:N or 0.0.0.0:N keeps the port from the others on
 * any address, so the port scan and the LAN re-bind never overlap. */
static SOCKET host_socket(uint32_t addr, uint16_t port)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in a = { 0 };
    u_long one = 1;
    BOOL no = FALSE, yes = TRUE;
    DWORD got = 0;
    int rcv = 256 * 1024;

    if (s == INVALID_SOCKET)
        return s;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&yes, sizeof yes);
    /* A datagram to a port nobody listens on (copies not running) must not
     * make the next receive fail with WSAECONNRESET. */
    WSAIoctl(s, SIO_UDP_CONNRESET, &no, sizeof no, NULL, 0, &got, NULL, NULL);
    ioctlsocket(s, FIONBIO, &one);
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char *)&rcv, sizeof rcv);
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof yes);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = addr;
    if (bind(s, (struct sockaddr *)&a, sizeof a)) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

#ifndef CONKER_VERSION_STR
#define CONKER_VERSION_STR "dev"
#endif

/* The PC's wall clock in ms (Unix epoch): CUT / LOST lines carry it so
 * mp_compare.py lines copies up. */
static unsigned long long wall_ms(void)
{
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimePreciseAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (u.QuadPart - 116444736000000000ull) / 10000ull;
}

/* Join by address (MP-4): --join <host>[:port] or system_link_join, as
 * RECOMP_NET_JOIN. The game's search also goes there by unicast; the host
 * answers searchers it heard by unicast too, so a host on the internet shows
 * in the list. A name is looked up once (IPv4). Never logged (an address). */
static void join_init(void)
{
    const char *e = getenv("RECOMP_NET_JOIN");
    char host[256];
    const char *colon;
    int port = SCAN_FIRST;
    struct addrinfo hints, *res = NULL;

    if (!e || !*e)
        return;
    strncpy_s(host, sizeof host, e, _TRUNCATE);
    colon = strrchr(host, ':');
    if (colon) {
        port = atoi(colon + 1);
        host[colon - host] = 0;
    }
    if (port <= 0 || port > 65535 || !host[0]) {
        fprintf(stderr, "[NET] system_link_join is not <address>[:port]: not used\n");
        return;
    }
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, NULL, &hints, &res) || !res) {
        fprintf(stderr, "[NET] system_link_join: that address could not be found\n");
        return;
    }
    memcpy(&s_join, res->ai_addr, sizeof s_join);
    s_join.sin_port = htons((uint16_t)port);
    freeaddrinfo(res);
    s_have_join = 1;
    fprintf(stderr, "[NET] join by address: the search also goes to the address given%s\n",
            port != SCAN_FIRST ? " (its own port)" : "");
}

/* At boot the game starts its network (front-end start) whether or not the
 * player ever opens multiplayer: bind loopback only, so Windows' firewall
 * never asks then. All addresses (LAN) once System Link is picked. */
static void net_start(void)
{
    WSADATA wd;
    const char *e = getenv("RECOMP_NET_PORT");
    int want = e && atoi(e) > 0 && atoi(e) < 65536 ? atoi(e) : SCAN_FIRST, k;

    if (s_started)
        return;
    s_started = 1;
    s_log = getenv("RECOMP_NET_LOG") ? atoi(getenv("RECOMP_NET_LOG")) : 0;
    e = getenv("RECOMP_NET_LAN");
    s_lan = !(e && (*e == '0' || !_stricmp(e, "off")));
    s_id = rnd32();
    if (!s_id)
        s_id = 1;
    impair_init();
    s_nofanout = env_on("RECOMP_NET_NOFANOUT");
    e = getenv("RECOMP_NET_LANADDR");
    s_lanaddr = !(e && (*e == '0' || !_stricmp(e, "off")));
    e = getenv("RECOMP_NET_VERSION_TEST");      /* tests of the version guard only */
    strncpy_s(s_version, sizeof s_version, e && *e ? e : CONKER_VERSION_STR, _TRUNCATE);
    e = getenv("RECOMP_NET_KEY");               /* MP-5's room key (system_link_key) */
    s_room_key = e ? (uint32_t)strtoul(e, NULL, 0) : 0;
    s_env_key = s_room_key;
    e = getenv("RECOMP_NET_TEST_OUTSIDE");      /* to-do 367's tests: a room code for this address */
    if (e && *e && inet_pton(AF_INET, e, &s_test_outside) == 1)
        fprintf(stderr, "[NET] test switch: a host's room code without the router (RECOMP_NET_TEST_OUTSIDE)\n");
    else
        s_test_outside = 0;
    s_any_host = env_on("RECOMP_NET_ANY_HOST");
    if (s_any_host)
        fprintf(stderr, "[NET] test switch: the host's orders taken from any player (as before to-do 380)\n");
    s_all_public = env_on("RECOMP_NET_ALL_PUBLIC");
    e = getenv("RECOMP_NET_LOCK_MS");           /* tests: a shorter lock-out */
    if (e && atoi(e) > 0)
        s_guess_ms = (uint64_t)atoi(e);
    if (s_all_public || s_guess_ms != GUESS_LOCK_MS)
        fprintf(stderr, "[NET] test switches: every address counts as the internet %s, wrong-code lock-out %u s\n",
                s_all_public ? "on" : "off", (unsigned)(s_guess_ms / 1000u));
    s_ignore_leave = env_on("RECOMP_NET_IGNORE_LEAVE");
    if (s_ignore_leave)
        fprintf(stderr, "[NET] test switch: the host's ask to leave is ignored, as a modified copy would (to-do 385)\n");
    s_host_only = s_host_only_env = env_on("RECOMP_NET_HOST_ONLY");
    if (s_host_only)
        fprintf(stderr, "[NET] test switch: hosting, joiners reach each other only through this copy (to-do 384's "
                "listed games)\n");
    if (s_nofanout || !s_lanaddr)
        fprintf(stderr, "[NET] test switches: search fan-out %s, LAN / XNADDR addresses %s\n",
                s_nofanout ? "off" : "on", s_lanaddr ? "on" : "off");
    e = getenv("RECOMP_NET_SHAPE_CHECK");       /* to-do 383's tests: every game datagram's shape reaches the game */
    s_shape_check = !(e && *e == '0');
    if (!s_shape_check)
        fprintf(stderr, "[NET] test switch: game data of any shape reaches the game (as before to-do 383)\n");
    e = getenv("RECOMP_NET_REPLY_CHECK");       /* to-do 387's tests: every search reply reaches the Join list */
    s_find_check = !(e && *e == '0');
    if (!s_find_check)
        fprintf(stderr, "[NET] test switch: every search reply reaches the game's Join list (as before to-do 387)\n");
    s_claim_check = !env_off("RECOMP_NET_CLAIM_CHECK");
    if (!s_claim_check)
        fprintf(stderr, "[NET] test switch: impossible claims are logged, not dropped or counted (as before to-do "
                "389)\n");
    s_join_check = !env_off("RECOMP_NET_JOIN_CHECK");
    if (!s_join_check)
        fprintf(stderr, "[NET] test switch: joined machines that never answer are logged, not removed (as before "
                "to-do 395)\n");
    s_code_check = !env_off("RECOMP_NET_NONCE_CHECK");
    if (!s_code_check)
        fprintf(stderr, "[NET] test switch: join requests with a replayed code are logged, not refused (as before "
                "to-do 395)\n");
    s_join_log = env_on("RECOMP_NET_JOIN_LOG");
    s_census = env_on("RECOMP_NET_MSG_CENSUS");
    if (s_census)
        fprintf(stderr, "[NET] test switch: the game's message types per sender in the 30 s summary (to-do 389)\n");
    {
        const char *e = getenv("RECOMP_NET_MSG_LOG");
        s_msg_log = e && *e ? atoi(e) : 0;
        if (s_msg_log)
            fprintf(stderr, "[NET] test switch: each game message type taken is logged ([NETMSG]; to-do 386)\n");
    }
    if (WSAStartup(MAKEWORD(2, 2), &wd)) {
        fprintf(stderr, "[NET] Winsock did not start: System Link has no network\n");
        return;
    }
    join_init();
    for (k = 0; k < SCAN_COUNT && want + k < 65536; k++) {
        s_udp = host_socket(htonl(INADDR_LOOPBACK), (uint16_t)(want + k));
        if (s_udp != INVALID_SOCKET) {
            s_port = (uint16_t)(want + k);
            break;
        }
    }
    if (!s_port) {
        fprintf(stderr, "[NET] UDP ports %d-%d all taken: System Link has no "
                "network\n", want, want + SCAN_COUNT - 1);
        return;
    }
    s_ip = htonl(INADDR_LOOPBACK);
    s_sum_at = now_ms();
    fprintf(stderr, "[NET] System Link on: UDP port %u%s (this PC only until System "
            "Link is picked%s), id %08X\n", s_port,
            s_port != want ? ", the asked one was taken" : "",
            s_lan ? "" : "; RECOMP_NET_LAN=0: stays so", s_id);
}

/* The directed broadcast address of every IPv4 network this PC is on (the
 * search's LAN part); 255.255.255.255 leaves through one adapter only. */
static uint32_t s_bcast[8];
static int s_nbcast;

#ifndef _WIN32
/* Native Linux (to-do 390): the same list from getifaddrs: up and running,
 * not loopback, IPv4 with a /1../30 mask, no 169.254 address. */
static void find_networks(void)
{
    struct ifaddrs *list = NULL, *ad;

    s_nbcast = 0;
    if (getifaddrs(&list))
        return;
    for (ad = list; ad && s_nbcast < 8; ad = ad->ifa_next) {
        const struct sockaddr_in *sa = (const struct sockaddr_in *)ad->ifa_addr;
        const struct sockaddr_in *nm = (const struct sockaddr_in *)ad->ifa_netmask;
        uint32_t ip, mask, b;
        int j, dup = 0, bits;
        if (!sa || !nm || sa->sin_family != AF_INET || (ad->ifa_flags & IFF_LOOPBACK)
            || !(ad->ifa_flags & IFF_UP) || !(ad->ifa_flags & IFF_RUNNING))
            continue;
        mask = ntohl(nm->sin_addr.s_addr);
        bits = __builtin_popcount(mask);
        if (bits == 0 || bits > 30)
            continue;
        ip = ntohl(sa->sin_addr.s_addr);
        if ((ip >> 16) == 0xA9FEu)              /* 169.254: no DHCP answer */
            continue;
        mask = 0xFFFFFFFFu << (32 - bits);
        b = htonl(ip | ~mask);
        for (j = 0; j < s_nbcast; j++)
            dup |= s_bcast[j] == b;
        if (!dup)
            s_bcast[s_nbcast++] = b;
    }
    freeifaddrs(list);
}
#else
static void find_networks(void)
{
    ULONG size = 16384;
    IP_ADAPTER_ADDRESSES *list = NULL, *ad;
    int tries;

    s_nbcast = 0;
    for (tries = 0; tries < 3; tries++) {
        free(list);
        list = (IP_ADAPTER_ADDRESSES *)malloc(size);
        if (!list)
            return;
        if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST
                                 | GAA_FLAG_SKIP_DNS_SERVER, NULL, list, &size)
            != ERROR_BUFFER_OVERFLOW)
            break;
    }
    for (ad = list; ad && tries < 3; ad = ad->Next) {
        IP_ADAPTER_UNICAST_ADDRESS *u;
        if (ad->OperStatus != IfOperStatusUp || ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;
        for (u = ad->FirstUnicastAddress; u && s_nbcast < 8; u = u->Next) {
            const struct sockaddr_in *sa = (const struct sockaddr_in *)u->Address.lpSockaddr;
            uint32_t ip, mask, b;
            int j, dup = 0;
            if (sa->sin_family != AF_INET || u->OnLinkPrefixLength == 0
                || u->OnLinkPrefixLength > 30)
                continue;
            ip = ntohl(sa->sin_addr.s_addr);
            if ((ip >> 16) == 0xA9FEu)          /* 169.254: no DHCP answer */
                continue;
            mask = 0xFFFFFFFFu << (32 - u->OnLinkPrefixLength);
            b = htonl(ip | ~mask);
            for (j = 0; j < s_nbcast; j++)
                dup |= s_bcast[j] == b;
            if (!dup)
                s_bcast[s_nbcast++] = b;
        }
    }
    free(list);
}
#endif

/* System Link picked: the host socket again on all addresses, same port. */
static void lan_rebind(void)
{
    SOCKET s;
    if (s_lan_bound || !s_lan || s_udp == INVALID_SOCKET)
        return;
    closesocket(s_udp);
    s = host_socket(htonl(INADDR_ANY), s_port);
    if (s == INVALID_SOCKET) {
        fprintf(stderr, "[NET] t=%.1f port %u on all addresses refused (error %d): "
                "this PC only\n", run_s(), s_port, WSAGetLastError());
        s_udp = host_socket(htonl(INADDR_LOOPBACK), s_port);
        s_lan = 0;
        return;
    }
    s_udp = s;
    s_lan_bound = 1;
    s_ip = lan_ip();
    find_networks();
    fprintf(stderr, "[NET] t=%.1f System Link picked: UDP port %u on all addresses "
            "(LAN), %d network%s for the search\n", run_s(), s_port, s_nbcast,
            s_nbcast == 1 ? "" : "s");
}

/* The ports another copy, here or on another PC of the network, may have:
 * 3074-3081 and the 8 from system_link_port. */
static int scan_port(int k, uint16_t *port)
{
    const char *e = getenv("RECOMP_NET_PORT");
    int base = e && atoi(e) > 0 && atoi(e) < 65536 ? atoi(e) : SCAN_FIRST;
    if (k < SCAN_COUNT) {
        *port = (uint16_t)(SCAN_FIRST + k);
        return 1;
    }
    k -= SCAN_COUNT;
    if (k >= SCAN_COUNT || base + k > 65535)
        return 0;
    if (base + k >= SCAN_FIRST && base + k < SCAN_FIRST + SCAN_COUNT)
        *port = 0;                      /* already in the first set */
    else
        *port = (uint16_t)(base + k);
    return 1;
}

static void summary(int force)
{
    uint64_t t = now_ms();
    int i;
    if (!s_started || (!force && t - s_sum_at < SUMMARY_MS))
        return;
    if (s_pk_out || s_pk_in || s_drop_nosock || s_drop_full || s_drop_bad
        || s_send_fail) {
        fprintf(stderr, "[NET] t=%.1f last %.0f s: sent %u (%u broadcast) %llu bytes, "
                "received %u %llu bytes, dropped: no socket %u, queue full %u, "
                "bad %u, search twice %u; send errors %u\n", run_s(),
                (double)(t - s_sum_at) / 1000.0,
                s_pk_out, s_pk_bcast, (unsigned long long)s_by_out, s_pk_in,
                (unsigned long long)s_by_in, s_drop_nosock, s_drop_full,
                s_drop_bad, s_drop_dup, s_send_fail);
        for (i = 0; i < MAX_PEERS; i++) {
            Peer *p = &s_peers[i];
            if (!p->used || (!p->pk_in && !p->pk_out))
                continue;
            fprintf(stderr, "[NET]   peer #%d: in %u / %llu bytes, out %u / %llu "
                    "bytes, heard %.1f s ago\n", i, p->pk_in,
                    (unsigned long long)p->by_in, p->pk_out,
                    (unsigned long long)p->by_out,
                    p->last_heard ? (double)(t - p->last_heard) / 1000.0 : -1.0);
            p->pk_in = p->pk_out = 0;
            p->by_in = p->by_out = 0;
        }
    }
    if (s_relayed || s_relay_out || s_relay_in || s_drop_rate || s_drop_hello || s_drop_order || s_drop_locked
        || s_drop_shape || s_drop_msg || s_drop_tag || s_drop_out || s_conn_held || s_conn_closed || s_search_wait)
        fprintf(stderr, "[NET]   relayed for others %u, through a relay out %u / in %u, over the "
                "rate cap %u, dropped waiting for a hello %u, host orders not from the host %u, from an address "
                "locked out for wrong codes %u, game data of a wrong shape %u, game data the game's reader "
                "stopped in %u, without proof of the sender %u, to / from players put out %u; strangers' game "
                "connections closed %u, their game data held back %u; game info not sent to searchers without a "
                "hello %u\n", s_relayed,
                s_relay_out, s_relay_in, s_drop_rate, s_drop_hello, s_drop_order, s_drop_locked, s_drop_shape,
                s_drop_msg, s_drop_tag, s_drop_out, s_conn_closed, s_conn_held, s_search_wait);
    s_relayed = s_relay_out = s_relay_in = s_drop_rate = s_drop_hello = s_drop_order = s_drop_locked = 0;
    s_drop_shape = s_drop_msg = s_drop_tag = s_drop_out = s_conn_held = s_conn_closed = s_search_wait = 0;
    if (s_rep_odd || s_rep_held || s_rep_second || s_rep_moved || s_rep_away)   /* to-do 387 */
        fprintf(stderr, "[NET]   search replies: to the game %u, not for this copy's search %u; held until an "
                "answered hello %u; dropped: no game makes them %u, a second game from one address %u, another "
                "address's listed game %u, from an address that did not answer %u\n", s_rep_passed, s_rep_stale,
                s_rep_held, s_rep_odd, s_rep_second, s_rep_moved, s_rep_away);
    s_rep_passed = s_rep_stale = s_rep_odd = s_rep_held = s_rep_second = s_rep_moved = s_rep_away = 0;
    if (s_claim_drops || s_claim_outs)  /* to-do 389 */
        fprintf(stderr, "[NET]   impossible claims %s %u, players put out for them %u\n",
                s_claim_check ? "dropped" : "seen (test switch: not dropped)", s_claim_drops, s_claim_outs);
    s_claim_drops = s_claim_outs = 0;
    if (s_jreq_refused[0] || s_jreq_refused[1] || s_jreq_refused[2] || s_jreq_refused[3] || s_join_removed
        || s_join_held)                 /* to-do 395 */
        fprintf(stderr, "[NET]   join requests refused: a replayed code %u, from a player whose join failed %u, from "
                "an address on hold %u, its address's unanswered joins full %u; joined machines that never "
                "answered removed %u (answered %u); held game data of failed joiners %u\n", s_jreq_refused[0],
                s_jreq_refused[1], s_jreq_refused[2], s_jreq_refused[3], s_join_removed, s_join_answered,
                s_join_held);
    memset(s_jreq_refused, 0, sizeof s_jreq_refused);
    s_join_removed = s_join_answered = s_join_held = 0;
    if (s_team_left_out)                /* to-do 399 */
        fprintf(stderr, "[NET]   team picks that left out machines with no player state yet %u, other than the "
                "game's own pick %u\n", s_team_left_out, s_team_changed);
    s_team_left_out = s_team_changed = 0;
    for (i = 0; s_census && i < MAX_PEERS; i++) {   /* to-do 389's research */
        char line[1024];
        int k, n = 0;
        const char *how;
        uint32_t hid = host_id(&how);
        for (k = 0; k < CENSUS_TYPES && n < (int)sizeof line - 16; k++)
            if (s_census_n[i][k])
                n += snprintf(line + n, sizeof line - (size_t)n, " %d:%u", k, s_census_n[i][k]);
        if (!n)
            continue;
        fprintf(stderr, "[NET]   census peer #%d (%s%08X, session state %u): message type:count%s\n", i,
                s_peers[i].id && s_peers[i].id == hid ? "the host " : "", s_peers[i].id, MEM32(GAME_SESSION), line);
        memset(s_census_n[i], 0, sizeof s_census_n[i]);
    }
    impair_summary();
    s_pk_out = s_pk_bcast = s_pk_in = 0;
    s_drop_nosock = s_drop_full = s_drop_bad = s_send_fail = s_drop_dup = 0;
    s_by_out = s_by_in = 0;
    s_sum_at = t;
}

static TitleSock *sock_of(uint32_t h)
{
    uint32_t i = h - SOCK_BASE;
    return i < MAX_SOCKS && s_socks[i].used ? &s_socks[i] : NULL;
}

static TitleSock *sock_on_port(uint16_t port)
{
    int i;
    for (i = 0; i < MAX_SOCKS; i++)
        if (s_socks[i].used && s_socks[i].title_port == port)
            return &s_socks[i];
    return NULL;
}

/* A broadcast (sender id, sequence) had already: 1. Remembers the last 32. */
static int seen_before(uint32_t id, uint32_t seq)
{
    int i;
    for (i = 0; i < 32; i++)
        if (s_seen[i].id == id && s_seen[i].seq == seq)
            return 1;
    s_seen[s_seen_at].id = id;
    s_seen[s_seen_at].seq = seq;
    s_seen_at = (s_seen_at + 1) % 32;
    return 0;
}

/* ---- MP-6 test switches: delay, loss, duplicates, reordering, cuts ---------
 * RECOMP_NET_DELAY=<ms>[,<jitter ms>]  every datagram we send waits that long
 * RECOMP_NET_LOSS=<percent>            dropped on send
 * RECOMP_NET_DUP=<percent>             sent twice
 * RECOMP_NET_REORDER=<percent>         held back past the next ones
 * RECOMP_NET_CUT_FILE=<path>           while that file exists nothing goes out
 *                                      or comes in (a disconnect, as the
 *                                      watchdog trap)
 * RECOMP_NET_SEED=<n>                  the dice (default: from the run's id)
 * Held datagrams go out at the next thunk call after they are due (the game
 * polls every frame). For tests only: nothing in settings.ini. */
#define HELD_MAX 512
typedef struct {
    uint64_t due_us;
    struct sockaddr_in to;
    int len;
    uint8_t b[MAX_PAYLOAD];
} Held;
static Held s_held[HELD_MAX];
static int s_nheld;
static int s_impair_on;                       /* delay / loss / dup / reorder on */
static int s_delay_ms, s_jitter_ms, s_loss, s_dupp, s_reorder;
static char s_cut_file[MAX_PATH];
static int s_cut;
static uint64_t s_cut_checked, s_cut_since;
static uint32_t s_dice;
static uint32_t s_imp_lost, s_imp_dup, s_imp_reord, s_imp_cut_out, s_imp_cut_in;
static uint32_t s_cut_out_all, s_cut_in_all;          /* since the cut began */

static uint64_t now_us(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)(c.QuadPart / f.QuadPart) * 1000000u
           + (uint64_t)(c.QuadPart % f.QuadPart) * 1000000u / (uint64_t)f.QuadPart;
}

static uint32_t dice(void)               /* xorshift32 */
{
    s_dice ^= s_dice << 13;
    s_dice ^= s_dice >> 17;
    s_dice ^= s_dice << 5;
    return s_dice;
}

static int env_pct(const char *name)
{
    const char *e = getenv(name);
    int v = e ? atoi(e) : 0;
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

static void impair_init(void)
{
    const char *e = getenv("RECOMP_NET_DELAY");
    if (e) {
        s_delay_ms = atoi(e);
        if (strchr(e, ','))
            s_jitter_ms = atoi(strchr(e, ',') + 1);
    }
    if (s_delay_ms < 0)
        s_delay_ms = 0;
    if (s_jitter_ms < 0)
        s_jitter_ms = 0;
    s_loss = env_pct("RECOMP_NET_LOSS");
    s_dupp = env_pct("RECOMP_NET_DUP");
    s_reorder = env_pct("RECOMP_NET_REORDER");
    s_impair_on = s_delay_ms || s_jitter_ms || s_loss || s_dupp || s_reorder;
    e = getenv("RECOMP_NET_SEED");
    s_dice = e ? (uint32_t)strtoul(e, NULL, 0) : s_id;
    if (!s_dice)
        s_dice = 0x9E3779B9u;
    e = getenv("RECOMP_NET_CUT_FILE");
    if (e && *e)
        strncpy_s(s_cut_file, sizeof s_cut_file, e, _TRUNCATE);
    if (s_impair_on || s_cut_file[0])
        fprintf(stderr, "[NET] test switches: delay %d ms +- %d, loss %d %%, duplicates %d %%, "
                "reorder %d %%, cut file %s, seed %u\n", s_delay_ms, s_jitter_ms, s_loss,
                s_dupp, s_reorder, s_cut_file[0] ? "set" : "none", s_dice);
}

/* With the summary: what the switches did since the last one. */
static void impair_summary(void)
{
    if (s_imp_lost || s_imp_dup || s_imp_reord || s_imp_cut_out || s_imp_cut_in)
        fprintf(stderr, "[NET]   test switches: lost %u, doubled %u, reordered %u, cut %u out "
                "/ %u in, held now %d\n", s_imp_lost, s_imp_dup, s_imp_reord, s_imp_cut_out,
                s_imp_cut_in, s_nheld);
    s_imp_lost = s_imp_dup = s_imp_reord = s_imp_cut_out = s_imp_cut_in = 0;
}

/* The cut file looked at every 200 ms; changes logged. */
static void cut_check(void)
{
    uint64_t t = now_ms();
    int on;
    if (!s_cut_file[0] || t - s_cut_checked < 200)
        return;
    s_cut_checked = t;
    on = GetFileAttributesA(s_cut_file) != INVALID_FILE_ATTRIBUTES;
    if (on == s_cut)
        return;
    s_cut = on;
    if (on) {
        s_cut_since = t;
        s_cut_out_all = s_cut_in_all = 0;
        fprintf(stderr, "[NET] t=%.1f w=%llu CUT: the test cut file is there, nothing goes out "
                "or comes in\n", run_s(), wall_ms());
    } else {
        fprintf(stderr, "[NET] t=%.1f w=%llu CUT over after %.1f s (%u out, %u in dropped)\n",
                run_s(), wall_ms(), (double)(t - s_cut_since) / 1000.0, s_cut_out_all, s_cut_in_all);
    }
}

static void held_push(const struct sockaddr_in *to, const uint8_t *b, int n, uint64_t due)
{
    Held *h;
    if (s_nheld >= HELD_MAX) {          /* never seen: send now */
        sendto(s_udp, (const char *)b, n, 0, (const struct sockaddr *)to, sizeof *to);
        return;
    }
    h = &s_held[s_nheld++];
    h->due_us = due;
    h->to = *to;
    h->len = n;
    memcpy(h->b, b, (size_t)n);
}

/* Held datagrams that are due, in the order they were held. */
static void held_flush(void)
{
    uint64_t t;
    int i, k = 0;
    if (!s_nheld)
        return;
    t = now_us();
    for (i = 0; i < s_nheld; i++) {
        Held *h = &s_held[i];
        if (h->due_us <= t && s_udp != INVALID_SOCKET) {
            if (!s_cut)
                sendto(s_udp, (const char *)h->b, h->len, 0, (const struct sockaddr *)&h->to,
                       sizeof h->to);
            continue;
        }
        if (k != i)
            s_held[k] = *h;
        k++;
    }
    s_nheld = k;
}

/* Every datagram we send goes through here. */
static int wire_send(const struct sockaddr_in *to, const uint8_t *b, int n)
{
    uint64_t due;
    int copies = 1, c;
    if (s_cut) {
        s_imp_cut_out++;
        s_cut_out_all++;
        return 0;
    }
    if (!s_impair_on) {
        if (sendto(s_udp, (const char *)b, n, 0, (const struct sockaddr *)to, sizeof *to) < 0) {
            s_send_fail++;
            return WSAGetLastError();
        }
        return 0;
    }
    if (s_loss && (int)(dice() % 100) < s_loss) {
        s_imp_lost++;
        return 0;
    }
    if (s_dupp && (int)(dice() % 100) < s_dupp) {
        copies = 2;
        s_imp_dup++;
    }
    for (c = 0; c < copies; c++) {
        int64_t ms = s_delay_ms;
        if (s_jitter_ms)
            ms += (int64_t)(dice() % (uint32_t)(2 * s_jitter_ms + 1)) - s_jitter_ms;
        if (s_reorder && (int)(dice() % 100) < s_reorder) {
            ms += s_delay_ms > 20 ? s_delay_ms : 20;    /* the next ones overtake it */
            s_imp_reord++;
        }
        due = now_us() + (uint64_t)(ms > 0 ? ms : 0) * 1000u;
        held_push(to, b, n, due);
    }
    return 0;
}

/* ---- proof of who sent each datagram (to-do 382) -----------------------------------------------------
 * Network safety step 5 (docs/research/mp/net-security-plan.md "382"). Before, the sender id was a number in the
 * header that anyone could write, and any datagram with a known id moved that player's route (heard_from): a
 * player in the match could take another's connection, send game data as them, and do both through the host's
 * relay. Now every pair of copies shares a 16-byte key and each datagram to a keyed peer carries an 8-byte
 * SipHash-2-4 tag (src/net_proof.c) over its header and payload, the kind's top bit set (KIND_TAGGED).
 * - Keys: a copy and anyone it greets (the host and its joiners; a searcher): the two random halves of their
 *   hello / answer XOR'd (first contact: a newcomer's id is known to nobody else yet). Two players in one game:
 *   from the host's table, which goes to each over its own tagged link (pair_key: SipHash of the two ids under
 *   the host's own secret); a table key always replaces a hellos' key (the user's pick 2026-12-07: the host hands
 *   out each pair's secret, so a bad player who learns a newcomer's id from its table cannot greet another player
 *   as the newcomer first).
 * - A keyed peer's datagrams without their tag are dropped before anything (no route moves, nothing "heard"),
 *   but searches (kind 1, sent to anyone: no tag, and they move no keyed peer's route) and a hello / answer that
 *   may give new keys (hello_may_rekey). An unkeyed peer's game data waits for its key (pend_add) with its tag.
 * - The relay: the sender adds the receiver's tag, then the relay's over everything before it; the relay checks
 *   and drops its own and forwards the rest; the receiver checks its own. No one sends through the relay as
 *   another, and the relay cannot forge a player's data.
 * Not covered (no crypto library: the user's call, docs/ideas.md): someone on the network path can read the
 * traffic (the halves and the tables are not secret from them), and replay it. */

static const char *kind_name(int kind)
{
    static const char *const names[] = { "game datagram", "search", "relay request", "hello", "answer",
                                         "peer table", "refusal", "keepalive", "bots record", "leave order",
                                         "rules", "drop order", "ping", "ping's answer", "vote",
                                         "match awards" };
    return kind >= 0 && kind <= KIND_LAST ? names[kind] : "datagram";
}

static void rnd_key(uint8_t *k)
{
    int i;
    for (i = 0; i < KEY_SIZE; i += 4) {
        uint32_t v = rnd32();
        memcpy(k + i, &v, 4);
    }
}

/* Our half of peer p's key from hellos (one per slot: every hello and answer to it carries the same one). */
static void peer_half(Peer *p)
{
    if (!p->have_half) {
        rnd_key(p->half);
        p->have_half = 1;
    }
}

/* The key the host gives players a and b in their tables: SipHash of the two ids (the lower first) under the
 * host's own secret, a domain byte for each 8-byte half. The same in both players' tables and at every table. */
static void pair_key(uint32_t a, uint32_t b, uint8_t *out)
{
    uint8_t m[9];
    uint32_t lo = a < b ? a : b, hi = a < b ? b : a;
    int k;
    if (!s_have_pair_secret) {
        rnd_key(s_pair_secret);
        s_have_pair_secret = 1;
    }
    for (k = 0; k < 4; k++) {
        m[k] = (uint8_t)(lo >> (8 * k));
        m[4 + k] = (uint8_t)(hi >> (8 * k));
    }
    m[8] = 0;
    net_proof_tag(s_pair_secret, m, sizeof m, out);
    m[8] = 1;
    net_proof_tag(s_pair_secret, m, sizeof m, out + TAG_SIZE);
}

/* 1 = b[n..n + TAG_SIZE) is the tag of b[0..n) under peer p's key. */
static int tag_ok(const Peer *p, const uint8_t *b, int n)
{
    return p->key_src && n >= HDR_SIZE && net_proof_check(p->key, b, (size_t)n, b + n);
}

/* A keyed peer's datagram without its proof: counted; one line per peer and kind (none in the 3 s after its key
 * changed: the two sides take a table's new key a moment apart, a few datagrams fail then). */
static void tag_dropped(int pi, int kind, int tagged)
{
    Peer *p = &s_peers[pi];
    uint16_t bit = (uint16_t)(1u << (kind & 15));
    s_drop_tag++;
    if ((p->said_tag & bit) || now_ms() - p->key_at < 3000u)
        return;
    p->said_tag |= bit;
    if (peer_line_ok())
        fprintf(stderr, "[NET] t=%.1f peer #%d: a %s %s: dropped (proof of the sender, to-do 382)\n", run_s(), pi,
                kind_name(kind), tagged ? "whose tag does not match its key" : "without its tag");
}

/* ---- sending ------------------------------------------------------------------ */

static void hdr_fill(uint8_t *buf, int kind, uint16_t sport, uint16_t dport, uint32_t extra)
{
    buf[0] = 'C';
    buf[1] = 'K';
    buf[2] = NET_VERSION;
    buf[3] = (uint8_t)kind;
    buf[4] = (uint8_t)sport;
    buf[5] = (uint8_t)(sport >> 8);
    buf[6] = (uint8_t)dport;
    buf[7] = (uint8_t)(dport >> 8);
    buf[8] = (uint8_t)s_id;
    buf[9] = (uint8_t)(s_id >> 8);
    buf[10] = (uint8_t)(s_id >> 16);
    buf[11] = (uint8_t)(s_id >> 24);
    buf[12] = (uint8_t)extra;
    buf[13] = (uint8_t)(extra >> 8);
    buf[14] = (uint8_t)(extra >> 16);
    buf[15] = (uint8_t)(extra >> 24);
}

/* kp: the peer whose key tags it (to-do 382), NULL = no tag (searches, a reply code's keepalives); a peer this
 * copy shares no key with yet gets it untagged (first contact). */
static int send_raw(const Peer *kp, const struct sockaddr_in *to, uint16_t sport, uint16_t dport,
                    int kind, uint32_t extra, const uint8_t *data, int len)
{
    uint8_t buf[MAX_PAYLOAD];
    int tag = kp && kp->key_src;
    if (len < 0 || HDR_SIZE + len + (tag ? TAG_SIZE : 0) > MAX_PAYLOAD)
        return XE_MSGSIZE;
    hdr_fill(buf, kind | (tag ? (int)KIND_TAGGED : 0), sport, dport, extra);
    if (len)
        memcpy(buf + HDR_SIZE, data, (size_t)len);
    if (tag)
        net_proof_tag(kp->key, buf, (size_t)(HDR_SIZE + len), buf + HDR_SIZE + len);
    return wire_send(to, buf, HDR_SIZE + len + (tag ? TAG_SIZE : 0));
}

/* To-do 382: game data for peer q through relay r: q's tag (only q can check it), then r's over all before it
 * (the relay checks and drops it). Both keys needed: a relayed player is one the host's table named. */
static int send_relay(const Peer *r, const Peer *q, uint16_t sport, uint16_t dport, const uint8_t *data, int len)
{
    uint8_t buf[MAX_PAYLOAD];
    if (!r->key_src || !q->key_src)
        return XE_HOSTUNREACH;
    if (len < 0 || HDR_SIZE + len + 2 * TAG_SIZE > MAX_PAYLOAD)
        return XE_MSGSIZE;
    hdr_fill(buf, KIND_RELAY | (int)KIND_TAGGED, sport, dport, q->id);
    if (len)
        memcpy(buf + HDR_SIZE, data, (size_t)len);
    net_proof_tag(q->key, buf, (size_t)(HDR_SIZE + len), buf + HDR_SIZE + len);
    net_proof_tag(r->key, buf, (size_t)(HDR_SIZE + len + TAG_SIZE), buf + HDR_SIZE + len + TAG_SIZE);
    return wire_send(&r->route, buf, HDR_SIZE + len + 2 * TAG_SIZE);
}

static int same_addr(const struct sockaddr_in *a, const struct sockaddr_in *b)
{
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

/* The peer whose directly heard route is that address (a relay). */
static int find_peer_by_route(const struct sockaddr_in *a)
{
    int i;
    for (i = 0; i < MAX_PEERS; i++)
        if (s_peers[i].used && s_peers[i].route_src == 3 && same_addr(&s_peers[i].route, a))
            return i;
    return -1;
}

/* ---- hello, answer, refuse (MP-4) ---------------------------------------------
 * A hello's 32 bytes: protocol version, flags (bit 0 hosting), 2 spare, the
 * room key (u32 LE, MP-5), our LAN address and port (network order), 2
 * spare, the game version (16 bytes, NUL padded). An answer is the same
 * from its sender plus the address and port it saw ours come from. No game
 * datagram from a peer reaches the game before its hello passed (or the
 * host's table vouched for it): they wait (8, 3 s).
 * To-do 384: the LAN address and port are 0 unless lan_to() allows them (this
 * network, or the host this copy joins).
 * To-do 382 (v4): then our half of the key for peer p (16 bytes, 48 in all). */
/* To-do 367: the password's check for this room (0 = no password). */
static uint32_t pw_check(const char *pw, uint32_t key)
{
    uint32_t h = 2166136261u;
    int i;
    if (!pw || !*pw)
        return 0;
    for (i = 0; i < 4; i++) {
        h ^= (key >> (8 * i)) & 0xFFu;
        h *= 16777619u;
    }
    for (; *pw; pw++) {
        h ^= (uint8_t)*pw;
        h *= 16777619u;
    }
    return h ? h : 1u;
}

static void hello_fill(uint8_t *h, int lan, Peer *p)
{
    uint16_t pb = htons(s_port);
    uint32_t pc = s_hosting ? 0u : pw_check(s_join_pw, s_room_key);
    memset(h, 0, HELLO_SIZE);
    peer_half(p);
    memcpy(h + 32, p->half, KEY_SIZE);
    h[0] = NET_VERSION;
    h[1] = (uint8_t)(s_hosting ? 1 : 0);
    h[2] = (uint8_t)pc;                 /* to-do 367: the joiner's password check (spare bytes before) */
    h[3] = (uint8_t)(pc >> 8);
    h[14] = (uint8_t)(pc >> 16);
    h[15] = (uint8_t)(pc >> 24);
    h[4] = (uint8_t)s_room_key;
    h[5] = (uint8_t)(s_room_key >> 8);
    h[6] = (uint8_t)(s_room_key >> 16);
    h[7] = (uint8_t)(s_room_key >> 24);
    if (lan) {
        memcpy(h + 8, &s_ip, 4);
        memcpy(h + 12, &pb, 2);
    }
    memcpy(h + 16, s_version, strnlen(s_version, 16));
}

static int lan_to(const Peer *p, const struct sockaddr_in *to);

static void send_hello(Peer *p, const struct sockaddr_in *to)
{
    uint8_t h[HELLO_SIZE];
    if (!p->nonce)
        p->nonce = rnd32() | 1u;
    hello_fill(h, lan_to(p, to), p);
    send_raw(p, to, 0, 0, KIND_HELLO, p->nonce, h, HELLO_SIZE);
    p->hello_at = p->last_sent = now_ms();
}

/* To-do 382: the key from a passed hello / answer h (their half at +32 XOR'd with ours). A key from the host's
 * table stays (it always wins); the same half again changes nothing; another half (drain let it through:
 * hello_may_rekey) gives new keys. */
static void key_from_hello(int pi, const uint8_t *h)
{
    Peer *p = &s_peers[pi];
    int k;
    if (p->key_src == 2 || (p->key_src == 1 && !memcmp(p->their_half, h + 32, KEY_SIZE)))
        return;
    if (p->key_src == 1 && peer_line_ok())
        fprintf(stderr, "[NET] t=%.1f peer #%d: new keys from its hello (it had forgotten this copy)\n", run_s(), pi);
    memcpy(p->their_half, h + 32, KEY_SIZE);
    peer_half(p);
    for (k = 0; k < KEY_SIZE; k++)
        p->key[k] = (uint8_t)(p->half[k] ^ p->their_half[k]);
    p->key_src = 1;
    p->key_at = now_ms();
    p->said_tag = 0;
}

/* To-do 382: a hello / answer h (n bytes) from keyed peer p without a tag of its key: 1 = taken as a first contact
 * (its half may give new keys: key_from_hello), 0 = dropped. Only a key from hellos is replaced this way (a
 * table's waits for the host's next table). For a player in this copy's game (the game's machine table) only the
 * same half from its own address: two hellos crossing, neither side had the other's half yet. Else from its own
 * address, or after it was quiet REKEY_QUIET_MS: it forgot this copy (a new slot there: a new half). */
static int game_machine(uint32_t id);

static int hello_may_rekey(const Peer *p, const struct sockaddr_in *from, const uint8_t *h, int n, uint64_t t)
{
    int own, same;
    if (p->key_src != 1 || n < HELLO_SIZE)
        return 0;
    own = p->route_src == 3 && same_addr(from, &p->route);
    same = !memcmp(h + 32, p->their_half, KEY_SIZE);
    if (game_machine(p->id))
        return own && same;
    return own || t - p->last_heard >= REKEY_QUIET_MS;
}

/* ---- strangers kept out of private games (to-do 381) ----------------------------------------------
 * A host with a room key (hosting for the internet, or system_link_key) refuses a hello that carries no key
 * from outside this network (reason 5: the joiner's "That game needs its room code"): a plain address over
 * the internet, or anyone who found the port, no longer gets in without the code. Players on the same
 * network or a VPN (10/8, 172.16/12, 192.168/16, 127/8, 169.254/16, 100.64/10: Tailscale, ZeroTier) still
 * join with no code, as System Link always did. Another key is still reason 3 ("another room code"). An
 * address (IPv4, any port) that tries GUESS_TRIES different wrong codes gets each refusal (the joiner's
 * pop-up), then everything it sends is dropped for GUESS_LOCK_MS: the 13-bit key cannot be guessed in the
 * ~20 s the rate cap allowed. Only the host counts; a joiner keeps the old rule (refused only when both keys
 * are set and differ), since everyone a joiner meets comes through the host's session. A Public game's wrong
 * passwords (reason 4) count here too since to-do 467 (find 4; a script could try all 4-digit ones in 25 s), each
 * different one once, together with the codes; a hello without a password is no guess. */
static int ip_private(uint32_t ip_be)
{
    uint32_t ip = ntohl(ip_be);
    return (ip >> 24) == 10u || (ip >> 24) == 127u || (ip & 0xFFF00000u) == 0xAC100000u
           || (ip & 0xFFFF0000u) == 0xC0A80000u || (ip & 0xFFFF0000u) == 0xA9FE0000u
           || (ip & 0xFFC00000u) == 0x64400000u;
}

/* To-do 384: this network as the address rules count it (RECOMP_NET_ALL_PUBLIC=1: nothing is, tests). */
static int net_private(uint32_t ip_be)
{
    return !s_all_public && ip_private(ip_be);
}

/* To-do 384: 1 = our LAN address goes in a hello / answer sent to `to` (peer p, may be NULL): to this network
 * (a private address: the same LAN, a VPN, this PC), or to the host this copy joins: the address joined or the
 * session's host (it passes it on only to players behind the same internet address, so a household's players
 * reach each other on their LAN; send_table). A host never sends it over the internet, and nobody sends it to a
 * stranger or another joiner there. Before, every hello and answer carried it to anyone. */
static uint32_t host_id(const char **how);

static int lan_to(const Peer *p, const struct sockaddr_in *to)
{
    const char *how;
    uint32_t h;
    if (net_private(to->sin_addr.s_addr))
        return 1;
    if (s_hosting)
        return 0;
    if (s_have_join && same_addr(to, &s_join))
        return 1;
    h = host_id(&how);
    return p && h && h != s_id && p->id == h;
}

static uint32_t hello_key(const uint8_t *h)
{
    return (uint32_t)h[4] | (uint32_t)h[5] << 8 | (uint32_t)h[6] << 16 | (uint32_t)h[7] << 24;
}

/* A player this copy knows from an earlier game passed no password, or another one: with hello_ok kept, a wrong one typed for
 * the game hosted now was never looked at, and he was in (to-do 444's step 5, 2026-12-31; on every map since 1.1.0). 1 = ask
 * again. Not who is in this lobby or match already: a password set there is for those who come after (and nobody between the
 * two, GAME_SESSION neither 2 nor 3: game_machine knows nobody then). */
static int pw_owed(const Peer *p)
{
    const uint32_t st = MEM32(GAME_SESSION);
    return s_hosting && s_host_pw[0] && p->pw_gen != s_pw_gen && (p->hello_ok || p->vouched) && (st == 2u || st == 3u)
           && !game_machine(p->id);
}

/* To-do 367: the password check a hello carries (0 = none). */
static uint32_t hello_pw(const uint8_t *h)
{
    return (uint32_t)h[2] | (uint32_t)h[3] << 8 | (uint32_t)h[14] << 16 | (uint32_t)h[15] << 24;
}

static int guess_slot(uint32_t ip, int make)
{
    int i, old = 0;
    for (i = 0; i < GUESS_SLOTS; i++)
        if (s_guess[i].ip == ip)
            return i;
    if (!make)
        return -1;
    for (i = 1; i < GUESS_SLOTS; i++)
        if (s_guess[i].last < s_guess[old].last)
            old = i;
    memset(&s_guess[old], 0, sizeof s_guess[old]);
    s_guess[old].ip = ip;
    return old;
}

/* 1 = this address tried too many wrong codes lately: drop all it sends. */
static int guess_locked(uint32_t ip_be, uint64_t t)
{
    int i = guess_slot(ip_be, 0), k;
    if (i < 0 || !s_guess[i].until)
        return 0;
    if (t < s_guess[i].until)
        return 1;
    memset(&s_guess[i], 0, sizeof s_guess[i]);  /* its time is up: a clean start */
    /* Its peers lose their refusal too: a refused peer gets no hello from us, and the one hello it sent
     * with the right code was dropped while locked, so neither side would greet the other again (seen:
     * _work\mp6\rk381b, the right code after the lock-out got no answer). Its next search brings our hello. */
    for (k = 0; k < MAX_PEERS; k++)
        if (s_peers[k].used && s_peers[k].refused && s_peers[k].have_route
            && s_peers[k].route.sin_addr.s_addr == ip_be) {
            s_peers[k].refused = 0;
            s_peers[k].hello_ok = 0;
            s_peers[k].hello_at = 0;
        }
    fprintf(stderr, "[NET] t=%.1f an address's lock-out for wrong room codes or passwords ended\n", run_s());
    return 0;
}

/* The host refused a hello for its code or password (kind = the words; what = the key or the password's check it
 * carried). Never logs the address. */
static void guess_note(uint32_t ip_be, uint32_t what, const char *kind, uint64_t t)
{
    Guess *g = &s_guess[guess_slot(ip_be, 1)];
    int k;
    if (g->n && t - g->last > s_guess_ms)
        g->n = 0;                       /* quiet for as long as a lock-out: forgotten */
    g->last = t;
    for (k = 0; k < g->n; k++)
        if (g->tried[k] == what)
            return;                     /* the same code again (a join sends several hellos): one try */
    g->tried[g->n++] = what;
    fprintf(stderr, "[NET] t=%.1f a wrong %s from one address (%d of %d before it is ignored)\n",
            run_s(), kind, g->n, GUESS_TRIES);
    if (g->n >= GUESS_TRIES) {
        g->until = t + s_guess_ms;
        fprintf(stderr, "[NET] t=%.1f that address tried %d wrong %ss: ignored for %u s\n", run_s(),
                g->n, kind, (unsigned)(s_guess_ms / 1000u));
    }
}

static int out_find_ip(uint32_t ip_be);

/* To-do 367: a Servers page times this host. Answered only with this room's key (a wrong one counts as a wrong code,
 * as a hello's: never a quicker way to guess), smaller than what was asked, and nobody becomes a peer by it. */
static void ping_answer(const struct sockaddr_in *from, uint32_t nonce, const uint8_t *pay, int plen)
{
    uint32_t key;
    if (!s_hosting || !s_room_key || plen < 4 || (s_nout && out_find_ip(from->sin_addr.s_addr) >= 0))
        return;
    key = (uint32_t)pay[0] | (uint32_t)pay[1] << 8 | (uint32_t)pay[2] << 16 | (uint32_t)pay[3] << 24;
    if (key != s_room_key) {
        guess_note(from->sin_addr.s_addr, key, "room code", now_ms());
        return;
    }
    send_raw(NULL, from, 0, 0, KIND_PONG, nonce, NULL, 0);
}

/* The asking side's datagram (net_ping.c; no state: any thread) and its answer. The id is a made-up one: the host
 * has no use for ours. */
int net_xnet_ping_fill(uint8_t *buf, int n, uint32_t nonce, uint32_t key)
{
    int i;
    if (n < HDR_SIZE + 4)
        return 0;
    memset(buf, 0, HDR_SIZE);
    buf[0] = 'C';
    buf[1] = 'K';
    buf[2] = NET_VERSION;
    buf[3] = KIND_PING;
    for (i = 0; i < 4; i++) {
        buf[8 + i] = (uint8_t)((nonce ^ 0x5A17C3E9u) >> (8 * i)) | 1u;
        buf[12 + i] = (uint8_t)(nonce >> (8 * i));
        buf[HDR_SIZE + i] = (uint8_t)(key >> (8 * i));
    }
    return HDR_SIZE + 4;
}

int net_xnet_pong_read(const uint8_t *buf, int n, uint32_t *nonce)
{
    if (n < HDR_SIZE || buf[0] != 'C' || buf[1] != 'K' || buf[2] != NET_VERSION || buf[3] != KIND_PONG)
        return 0;
    *nonce = (uint32_t)buf[12] | (uint32_t)buf[13] << 8 | (uint32_t)buf[14] << 16 | (uint32_t)buf[15] << 24;
    return 1;
}

/* 0 = fine; else a reason (2 another game version, 3 another room key, 5 no key from outside this
 * network while this copy hosts with one). from: where the hello came from. */
static int hello_check(const uint8_t *h, int n, const struct sockaddr_in *from, char *why, size_t nwhy)
{
    char theirs[17];
    uint32_t key;
    int i;
    if (n < HELLO_SIZE) {
        snprintf(why, nwhy, "a short hello");
        return 1;
    }
    memcpy(theirs, h + 16, 16);
    theirs[16] = 0;
    for (i = 0; theirs[i]; i++)
        if (theirs[i] < 0x20 || theirs[i] > 0x7E)
            theirs[i] = '?';
    if (strcmp(theirs, s_version) && !env_on("RECOMP_NET_ANY_VERSION")) {
        snprintf(why, nwhy, "the other player has another version of the game (%s; this one is %s)",
                 theirs, s_version);
        return 2;
    }
    key = hello_key(h);
    if (s_room_key && key && key != s_room_key) {
        snprintf(why, nwhy, "another room (the room codes differ)");
        return 3;
    }
    if (s_hosting && s_room_key && !key && (s_all_public || !ip_private(from->sin_addr.s_addr))) {
        snprintf(why, nwhy, "no room code from outside this network (this game needs its code)");
        return 5;
    }
    if (s_hosting && s_host_pw[0]) {    /* to-do 367: a public game with a password */
        uint32_t pc = hello_pw(h);
        if (pc != pw_check(s_host_pw, s_room_key)) {
            snprintf(why, nwhy, pc ? "a wrong password" : "no password (this game has one)");
            return 4;
        }
    }
    return 0;
}

/* A hello / answer refused: the host counts wrong codes (to-do 381) and passwords (467) per address. */
static void hello_refused(const uint8_t *h, int n, const struct sockaddr_in *from, int r)
{
    if (!s_hosting || n < HELLO_SIZE)
        return;
    if (r == 3 || r == 5)
        guess_note(from->sin_addr.s_addr, hello_key(h), "room code", now_ms());
    else if (r == 4 && hello_pw(h))
        guess_note(from->sin_addr.s_addr, hello_pw(h), "password", now_ms());
}

/* Kind 6's payload: the reason byte, then the refuser's game version (16
 * bytes); the receiver words it from its own side. */
static void refuse(Peer *p, int pi, const struct sockaddr_in *to, int reason, const char *why)
{
    uint8_t r[1 + 16];
    memset(r, 0, sizeof r);
    r[0] = (uint8_t)reason;
    memcpy(r + 1, s_version, strnlen(s_version, 16));
    send_raw(p, to, 0, 0, KIND_REFUSE, 0, r, (int)sizeof r);
    if (s_have_join && p->id == s_join_host && !s_join_refused)
        s_join_refused = reason >= 2 && reason <= 4 ? reason : 1;   /* to-do 66: we refused the code's host */
    if (!p->refused && peer_line_ok())
        fprintf(stderr, "[NET] t=%.1f peer #%d refused: %s\n", run_s(), pi, why);
    p->refused = 1;
    p->npend = 0;
    p->out_until = 0;                   /* ours holds (to-do 385: only a host's "put out" to us wears off) */
}

/* ---- players put out (to-do 385) -------------------------------------------------------------------
 * The host's ask to leave (kind 9, Max# Players lowered: to-do 362) is only an ask: a modified copy ignores it and
 * keeps sending, and the host dropping its machine (online_menus.c, KICK_DROP_MS after the ask) took it out of the
 * game but not off the network (its datagrams still reached the host's game and the other players, directly or
 * through the host). The host cannot tell from its game: an honest copy leaves at the first ask (its session key
 * goes at once), but the game's own exit for a joiner without the host's map tells the host nothing, so its machine
 * is still listed at the drop (seen 2026-12-07, _work\mp6\k385_honest). What tells is its game data: from the drop
 * the host watches it (net_xnet_leave_watch) and keeps asking every KICK_ASK_MS; game data from it in flight is
 * dropped for OUT_GRACE_MS, and any after that, until OUT_WATCH_MS, puts it out for the rest of the session (an
 * honest copy sent none since the first ask: ten asks before; a modified one keeps its lobby talking):
 * - the host drops everything its id sends (relayed too) and sends it nothing (do_sendto);
 * - a datagram from its address (IPv4, any port: ports cost nothing) with another id is dropped unless that id is
 *   already a player in the game (a household behind one address keeps its players); a search or hello from there
 *   gets a refusal (reason 6: a code box's "That game's host has blocked this connection");
 * - it leaves the host's table, and the host's players get a drop order (kind 11, a host order: only from the host,
 *   to-do 380, under the host's proof, 382) with each table (now, 1 s, 3 s, every 10 s) and drop that id too.
 * A player that left when asked is not put out (the user 2026-12-07): it may come back if Max# Players goes up again.
 * The list goes with the session (out_tick). Not stopped: a new address (another network, a VPN) with a new id
 * joins like anyone (a room code, 381, still applies). */
static int out_find_id(uint32_t id)
{
    int k;
    for (k = 0; id && k < s_nout; k++)
        if (s_out[k].id == id)
            return k;
    return -1;
}

static int out_find_ip(uint32_t ip_be)
{
    int k;
    for (k = 0; ip_be && k < s_nout; k++)
        if (s_out[k].ip == ip_be)
            return k;
    return -1;
}

static void out_add(uint32_t id, uint32_t ip_be, int mine)
{
    int k = out_find_id(id);
    if (k < 0) {
        if (s_nout == OUT_SLOTS) {      /* full: the oldest goes */
            memmove(&s_out[0], &s_out[1], sizeof s_out[0] * (OUT_SLOTS - 1));
            s_nout--;
        }
        k = s_nout++;
        memset(&s_out[k], 0, sizeof s_out[k]);
        s_out[k].id = id;
    }
    if (ip_be)
        s_out[k].ip = ip_be;
    s_out[k].mine |= mine;
}

/* Peer slot pi was put out: refused (no hellos, keepalives, rules, bots or relay to or for it), nothing held. */
static void out_peer(int pi)
{
    Peer *p = &s_peers[pi];
    p->refused = 1;
    p->npend = 0;
    p->punching = 0;
    p->relay_id = 0;
    s_table_due |= s_hosting;
}

/* The host: its drop orders to each of its players (send_table: with each table). */
static void send_drops(void)
{
    uint8_t d[6];
    int i, k;
    for (k = 0; s_hosting && k < s_nout; k++) {
        if (!s_out[k].mine)
            continue;
        d[0] = 1;
        d[1] = (uint8_t)s_out[k].id;
        d[2] = (uint8_t)(s_out[k].id >> 8);
        d[3] = (uint8_t)(s_out[k].id >> 16);
        d[4] = (uint8_t)(s_out[k].id >> 24);
        d[5] = s_out[k].reason ? s_out[k].reason : 1;   /* 1 ignored the ask to leave, 2 impossible claims */
        for (i = 0; i < MAX_PEERS; i++) {
            Peer *q = &s_peers[i];
            if (q->used && q->id != s_id && !q->refused && q->hello_ok && q->in_session && q->have_route
                && out_find_id(q->id) < 0)
                send_raw(q, &q->route, 0, 0, KIND_DROP, 0, d, (int)sizeof d);
        }
    }
}

/* The host: a datagram from a put-out player's address (entry k) with another id that is no player in the game:
 * dropped; a search, hello or answer gets a refusal (reason 6; at most one a second per address, untagged: no key
 * with a stranger), so the code box of an honest player on that connection says why. */
static void out_refuse_new(int k, uint32_t id, const struct sockaddr_in *from, int kind)
{
    uint8_t r[1 + 16];
    uint64_t t = now_ms();
    s_drop_out++;
    if (kind != KIND_BCAST && kind != KIND_HELLO && kind != KIND_ANSWER)
        return;
    if (s_out[k].refused_at && t - s_out[k].refused_at < 1000u)
        return;
    s_out[k].refused_at = t;
    if (s_out[k].new_id != id) {
        s_out[k].new_id = id;
        if (peer_line_ok())
            fprintf(stderr, "[NET] t=%.1f a new sender from the address of a player put out: refused (to-do 385)\n",
                    run_s());
    }
    memset(r, 0, sizeof r);
    r[0] = REFUSE_OUT;
    memcpy(r + 1, s_version, strnlen(s_version, 16));
    send_raw(NULL, from, 0, 0, KIND_REFUSE, 0, r, (int)sizeof r);
}

/* The host puts player id out for the rest of the session: a refusal to it (reason 6), its id and address on the
 * list, its slot refused, the table without it and the drop orders (s_table_due: now, 1 s, 3 s, every 10 s).
 * reason: 1 it ignored the ask to leave (to-do 385), 2 impossible claims (to-do 389); why: the log's words. */
static void put_out(uint32_t id, int reason, const char *why)
{
    int i = find_peer(id);
    Peer *p = i >= 0 ? &s_peers[i] : NULL;
    uint32_t ip = p && p->route_src == 3 ? p->route.sin_addr.s_addr : 0;
    if (p && p->have_route && s_udp != INVALID_SOCKET)
        refuse(p, i, &p->route, REFUSE_OUT, "put out by the host for this session (to-do 385)");
    out_add(id, ip, 1);
    s_out[out_find_id(id)].reason = (uint8_t)reason;
    s_out[out_find_id(id)].until = 0;   /* (also one voted out before that ignored the ask to leave: to-do 430) */
    if (i >= 0)
        out_peer(i);
    s_table_due = 1;
    fprintf(stderr, "[NET] t=%.1f peer #%d %s: put out for this session, its id%s refused, the other players told to "
            "drop it (to-do %s)\n", run_s(), i, why, ip ? " and its address" : "", reason == 2 ? "389" : "385");
}

/* To-do 430: a player voted out (entry k, for a time) knocks: refused under our shared key, or a copy that has it drops the
 * refusal and waits for nothing; at most once a second. */
static void out_turn_away(int k, uint32_t id, const struct sockaddr_in *from, int kind)
{
    const int i = find_peer(id);
    const uint64_t t = now_ms();
    if (i < 0) {
        out_refuse_new(k, id, from, kind);
        return;
    }
    s_drop_out++;
    if ((kind != KIND_BCAST && kind != KIND_HELLO && kind != KIND_ANSWER)
        || (s_out[k].refused_at && t - s_out[k].refused_at < 1000u))
        return;
    s_out[k].refused_at = t;
    refuse(&s_peers[i], i, from, REFUSE_OUT, "voted out a while ago (to-do 430)");
}

static int watch_find(uint32_t id)
{
    int w;
    for (w = 0; id && w < MAX_WATCH; w++)
        if (s_watch[w].id == id)
            return w;
    return -1;
}

/* drain: game data (kind 0, or a relay request) from a watched player: dropped; after OUT_GRACE_MS it is put out.
 * 1 = it was watched (the datagram is taken care of). */
static int watch_game_data(uint32_t id, uint64_t t)
{
    int w = watch_find(id);
    if (w < 0)
        return 0;
    s_drop_out++;
    if (t - s_watch[w].since >= OUT_GRACE_MS) {
        char why[96];
        snprintf(why, sizeof why, "still sent game data %.1f s after its machine was dropped",
                 (double)(t - s_watch[w].since) / 1000.0);
        put_out(id, 1, why);
        s_watch[w].id = 0;
    }
    return 1;
}

/* peer_tick: each watched player asked again every KICK_ASK_MS; one quiet until OUT_WATCH_MS left as asked. */
#define KICK_ASK_MS     250u
static void watch_tick(uint64_t t)
{
    static const uint8_t reason = 1;
    int w, i;
    for (w = 0; w < MAX_WATCH; w++) {
        if (!s_watch[w].id)
            continue;
        i = find_peer(s_watch[w].id);
        if (!s_hosting || i < 0 || t - s_watch[w].since >= OUT_WATCH_MS) {
            if (s_hosting && i >= 0)
                fprintf(stderr, "[NET] t=%.1f peer #%d sent no game data after its machine was dropped: it left as "
                        "asked, not put out (to-do 385)\n", run_s(), i);
            s_watch[w].id = 0;
            continue;
        }
        if (t - s_watch[w].asked >= KICK_ASK_MS && s_peers[i].have_route && !s_peers[i].refused) {
            send_raw(&s_peers[i], &s_peers[i].route, 0, 0, KIND_LEAVE, 0, &reason, 1);
            s_watch[w].asked = t;
        }
    }
}

/* ---- delivering to the game ------------------------------------------------------ */

/* To-do 383 (network safety step 3, garbage packets; docs/research/mp/net-security-plan.md): only the shapes
 * a real copy sends reach the game's readers. The game socket (title port 1000) is VDP: a 16-bit game-data
 * length, the game data, then voice bytes. The Xbox's network stack never passed on a datagram whose length
 * says more than came; Rare's reader (0x00419FA0) trusts it and reads that many bytes from its 0x500 buffer,
 * stale ones past the end (net_fuzz.py: a host's datagram saying 32 bytes where 11 came froze the joiner),
 * and it reads one message even with a length of 0. The broadcast socket (1001) carries only the System Link
 * search, one message a datagram with its type in the first byte: a search (SysFind, type 37, always 11
 * bytes), a host's reply (SysFindR 38, always 107), SysFindR2 (63) and SysSlacker (45) by their type (none
 * seen in System Link; at most 64 bytes). Anyone can send searches with no hello: before this they reached
 * the game's reader whatever they held. */
static int game_bytes_ok(uint16_t dport, const uint8_t *p, int n)
{
    if (!s_shape_check)
        return 1;
    if (dport == 1000)
        return n >= 3 && (int)(p[0] | p[1] << 8) >= 1 && (int)(p[0] | p[1] << 8) <= n - 2;
    if (dport == 1001)
        return n >= 1 && ((p[0] == 37 && n == 11) || (p[0] == 38 && n == 107)
                          || ((p[0] == 45 || p[0] == 63) && n <= 64));
    return 1;                           /* no socket there: deliver() drops it */
}

static void deliver_now(int pi, uint16_t sport, uint16_t dport, const uint8_t *data, int len)
{
    TitleSock *ts = sock_on_port(dport);
    Peer *p = &s_peers[pi];
    Datagram *d;
    if (!game_bytes_ok(dport, data, len)) {
        if (!s_drop_shape++ && s_log)
            fprintf(stderr, "[NET] t=%.1f peer #%d: game data of a shape no copy sends, dropped\n", run_s(), pi);
        return;
    }
    p->pk_in++;
    p->tot_in++;
    p->by_in += (uint64_t)len;
    s_pk_in++;
    s_by_in += (uint64_t)len;
    if (s_log >= 2)
        fprintf(stderr, "[NET] t=%.3f in  peer #%d %u -> %u, %d bytes\n", run_s(), pi, sport,
                dport, len);
    if (!ts) {
        s_drop_nosock++;
        return;
    }
    if (ts->count >= QUEUE_LEN) {
        s_drop_full++;
        return;
    }
    d = &ts->q[(ts->head + ts->count) % QUEUE_LEN];
    d->len = (uint16_t)len;
    d->src_port = sport;
    d->peer = pi;
    memcpy(d->data, data, (size_t)len);
    ts->count++;
}

/* To-do 387: a host's search reply (SysFindR, type 38, always 107 bytes on the broadcast socket) reaches the game
 * only as a search's own kind from drain, through reply_pass ("search replies" below): a real copy never sends one
 * as game data, held for a key, or through a relay. */
#define REPLY_LEN       107

static int is_reply(uint16_t dport, const uint8_t *data, int len)
{
    return dport == 1001 && len == REPLY_LEN && data[0] == 38;
}

static uint32_t game_machine_entry(uint32_t id);

static void deliver(int pi, uint16_t sport, uint16_t dport, const uint8_t *data, int len)
{
    if (dport == TEXT_CHAT_PORT) {      /* to-do 428: text chat, straight or through the relay; never the game's. Only from
                                           a player in this lobby or match: a key alone, anyone who says hello has */
        const uint32_t e = game_machine(s_peers[pi].id) ? game_machine_entry(s_peers[pi].id) : 0u;
        if (e) {
            s_peers[pi].pk_in++;
            s_peers[pi].tot_in++;
            s_peers[pi].by_in += (uint64_t)len;
            s_pk_in++;
            s_by_in += (uint64_t)len;
            text_chat_on_datagram(s_peers[pi].id, e, data, len);
        } else
            s_drop_bad++;
        return;
    }
    if (s_find_check && is_reply(dport, data, len)) {
        s_rep_odd++;
        return;
    }
    deliver_now(pi, sport, dport, data, len);
}

/* To-do 382: game data from a peer this copy has no key for yet waits for it (8, 3 s, as it waited for the hello
 * before), with its header as it came and its tag (tag NULL: it had none). */
static void pend_add(Peer *p, uint16_t sport, uint16_t dport, const uint8_t *data, int len, const uint8_t *hdr,
                     const uint8_t *tag)
{
    Datagram *d;
    if (p->npend >= PENDING_LEN || len < 0 || len > MAX_GAME_BYTES) {
        s_drop_hello++;
        return;
    }
    if (!p->npend)
        p->pend_at = now_ms();
    d = &p->pend[p->npend++];
    d->len = (uint16_t)len;
    d->src_port = sport;
    d->peer = (int)dport;               /* the receiver's title port, while held */
    memcpy(d->data, data, (size_t)len);
    memcpy(d->hdr, hdr, HDR_SIZE);
    d->tagged = tag != NULL;
    if (tag)
        memcpy(d->tag, tag, TAG_SIZE);
}

/* The peer's key has come: its held game data to the game, each checked (to-do 382): a tagged one against the
 * key; an untagged one only with a key from hellos (sent before either side had the other's half: a first
 * contact). A player's key comes from the host's table, and a player tags all it sends with it. */
static void pending_flush(int pi)
{
    Peer *p = &s_peers[pi];
    uint8_t m[HDR_SIZE + MAX_GAME_BYTES];
    int k, n = p->npend;
    if (!p->key_src)
        return;
    p->npend = 0;
    for (k = 0; k < n; k++) {
        const Datagram *d = &p->pend[k];
        if (d->tagged) {
            memcpy(m, d->hdr, HDR_SIZE);
            memcpy(m + HDR_SIZE, d->data, d->len);
            if (!net_proof_check(p->key, m, (size_t)(HDR_SIZE + d->len), d->tag)) {
                tag_dropped(pi, d->hdr[3] & 0x7F, 1);
                continue;
            }
        } else if (p->key_src != 1) {
            tag_dropped(pi, d->hdr[3] & 0x7F, 0);
            continue;
        }
        deliver(pi, d->src_port, (uint16_t)d->peer, d->data, d->len);
    }
}

/* ---- the host's peer table (kind 5, v3) -----------------------------------------
 * count, then per peer 17 bytes: id (u32 LE), the address and port the host
 * hears it from, its LAN address and port (from its hello), flags (bit 0:
 * the host hears it directly, so it can relay; bit 1, to-do 384: no address
 * given, its game data goes through the host). A third player learns the
 * others before hearing from them (full mesh); a route heard directly beats
 * the table's.
 * To-do 384 (players' addresses kept to what is needed): only players in the
 * host's game (its machine table) are listed and get it, each its own: another
 * player's internet address only where it can be used (not a LAN or VPN address
 * to a player outside that network), a LAN address only to a player behind the
 * same internet address or on the host's network, and in a listed game
 * (s_host_only) no internet address of each other to joiners at all. Before,
 * every peer the host's game had answered (a stranger whose hello passed too)
 * was listed with both addresses, and every one of them got the list.
 * To-do 382 (v4, 33 bytes an entry): then the key the two players share
 * (pair_key), which replaces any key from their hellos.
 * To-do 536: the count byte's top bits: TABLE_PUBLIC, TABLE_YOU (the player who gets it is the backup host); an
 * entry's flags bit 2: that player is. */
#define TABLE_PUBLIC    0x80u
#define TABLE_YOU       0x40u
#define TABLE_COUNT     0x3Fu
#define ENTRY_BACKUP    4u

/* 1 = this host's game keeps its joiners' addresses apart: Public, or one that was when this copy took it over. */
static int host_only(void)
{
    return s_host_only || s_pub_heard;
}

static void backup_heard(uint32_t id, int pub);
static void punch_start(int qi, const char *why);

static void apply_table(const uint8_t *t, int len, int from_pi)
{
    static int said_n = -1, said_seen, said_lan;
    int n = len > 0 ? (int)(t[0] & TABLE_COUNT) : 0, i, seen = 0, lan = 0;
    uint32_t backup = 0;
    if (len < 1 + TABLE_ENTRY * n)
        return;
    if (t[0] & TABLE_YOU)
        backup = s_id;
    s_table_from = s_peers[from_pi].id;
    for (i = 0; i < MAX_PEERS; i++)
        s_peers[i].in_table = 0;
    for (i = 0; i < n; i++) {
        const uint8_t *e = t + 1 + TABLE_ENTRY * i;
        uint32_t id = (uint32_t)e[0] | (uint32_t)e[1] << 8 | (uint32_t)e[2] << 16
                      | (uint32_t)e[3] << 24;
        Peer *q;
        int qi, has0, has1;
        if ((e[16] & ENTRY_BACKUP) && id != s_id)
            backup = id;
        if (id == s_id || id == 0 || out_find_id(id) >= 0)
            continue;                   /* (to-do 385: a player put out stays out, a new host's table too) */
        qi = add_peer(id, "the host's table");
        if (qi < 0)
            continue;
        q = &s_peers[qi];
        q->in_table = 1;
        q->vouched = 1;
        if (q->key_src != 2 || memcmp(q->key, e + 17, KEY_SIZE)) {
            /* To-do 382: the pair's key from the host. A route heard under a key from hellos goes: a stranger who
             * greeted this copy first with this player's id may hold it. The table's addresses or the relay take
             * over until the player's own (tagged) datagrams are heard. */
            if (peer_line_ok())
                fprintf(stderr, "[NET] t=%.1f peer #%d: its key from the host's table%s\n", run_s(), qi,
                        q->key_src == 2 ? " (a new one: another host)"
                        : q->key_src == 1 ? " (in place of its hellos' key)" : "");
            if (q->key_src == 1 && q->route_src == 3) {
                q->route_src = 0;
                q->have_route = 0;
                q->relay_id = 0;
                q->punching = 0;
            }
            memcpy(q->key, e + 17, KEY_SIZE);
            q->key_src = 2;
            q->key_at = now_ms();
            q->said_tag = 0;
        }
        memset(&q->cand[0], 0, sizeof q->cand[0]);
        memcpy(&q->cand[0].sin_addr.s_addr, e + 4, 4);
        memcpy(&q->cand[0].sin_port, e + 8, 2);
        has0 = q->cand[0].sin_addr.s_addr && q->cand[0].sin_port;
        if (has0)
            q->cand[0].sin_family = AF_INET;
        memcpy(&q->lan_ip, e + 10, 4);
        memcpy(&q->lan_port, e + 14, 2);
        memset(&q->cand[1], 0, sizeof q->cand[1]);
        has1 = q->lan_ip && q->lan_port;
        if (has1) {
            q->cand[1].sin_family = AF_INET;
            q->cand[1].sin_addr.s_addr = q->lan_ip;
            q->cand[1].sin_port = q->lan_port;
        }
        seen += has0;
        lan += !has0 && has1;
        if (q->route_src < 2 && (has0 || has1)) {
            q->route = has0 ? q->cand[0] : q->cand[1];
            q->have_route = 1;
            q->route_src = 2;
            fprintf(stderr, "[NET] t=%.1f peer #%d: %saddress from the host's table (peer #%d)\n",
                    run_s(), qi, has0 ? "" : "LAN ", from_pi);
        }
        if (q->route_src == 3) {
            ;                           /* heard directly: that route stays */
        } else if (!has0 && !has1) {
            /* To-do 384: the host gives no address for it (a listed game's joiners; a player on the host's LAN while
             * this copy is not): its game data goes through the host, never straight to it. */
            if (q->relay_id != s_peers[from_pi].id)
                fprintf(stderr, "[NET] t=%.1f peer #%d: no address in the host's table: through peer #%d "
                        "(relay)\n", run_s(), qi, from_pi);
            q->relay_id = s_peers[from_pi].id;
        } else {
            punch_start(qi, "the host's table");
        }
        pending_flush(qi);
    }
    backup_heard(backup, (t[0] & TABLE_PUBLIC) != 0);
    if (n != said_n || seen != said_seen || lan != said_lan) {
        said_n = n;
        said_seen = seen;
        said_lan = lan;
        fprintf(stderr, "[NET] t=%.1f the host's table: %d other player(s), %d with an address, %d with a LAN address "
                "only, %d through the host only\n", run_s(), n, seen, lan, n - seen - lan);
    }
}

/* To-do 384: 1 = peer i goes in the host's table and gets it: a player in the game's machine table, heard
 * directly, not lost or refused. */
static int table_player(int i)
{
    const Peer *p = &s_peers[i];
    return p->used && p->id != s_id && p->route_src == 3 && !p->lost && !p->refused && game_machine(p->id);
}

/* To-do 384: peer p's entry in the table that player r gets (as the comment above the table says). */
static void table_entry(uint8_t *e, const Peer *p, const Peer *r)
{
    uint32_t pip = p->route.sin_addr.s_addr, rip = r->route.sin_addr.s_addr;
    int ppriv = net_private(pip), rpriv = net_private(rip);
    int same = pip == rip || (ppriv && rpriv);         /* behind one internet address, or both on this network */
    /* To-do 536: in a Public game only the backup host and each other player get each other's address, so that
     * they are connected already when the host leaves. */
    int apart = host_only() && !(s_backup && (p->id == s_backup || r->id == s_backup));
    int seen = apart ? ppriv && rpriv : !ppriv || rpriv;
    int lan = same && p->lan_ip && p->lan_port;
    memset(e, 0, TABLE_ENTRY);
    e[0] = (uint8_t)p->id;
    e[1] = (uint8_t)(p->id >> 8);
    e[2] = (uint8_t)(p->id >> 16);
    e[3] = (uint8_t)(p->id >> 24);
    if (seen) {
        memcpy(e + 4, &p->route.sin_addr.s_addr, 4);
        memcpy(e + 8, &p->route.sin_port, 2);
    }
    if (lan) {
        memcpy(e + 10, &p->lan_ip, 4);
        memcpy(e + 14, &p->lan_port, 2);
    }
    e[16] = (uint8_t)(1u | (!seen && !lan ? 2u : 0u) | (s_backup && p->id == s_backup ? ENTRY_BACKUP : 0u));
    pair_key(p->id, r->id, e + 17);     /* to-do 382 */
}

/* ---- the backup host (to-do 536) ---------------------------------------------------------------------------------
 * A Public game's joiners have no address of each other (to-do 384), so nobody could take the game over when its host
 * left, and the match ended for all. The user 2026-12-25: "could we possibly add a toggle for players to tick somewhere
 * that allows them to opt in/out of getting host transferred to them, rather than just turning it off for everyone".
 * F2's Take Over as Host (host_takeover, off by default): each joiner tells its host whether it is on (will_tick: the
 * keepalive's extra). While the game is Public the host names one of the players who have it on (backup_pick: the same
 * one as long as it can, else the first in the game's machine table) in every player's table, and gives only that
 * player and each of the others each other's address: they connect at once, ahead of the day the host is gone (also
 * without a word: a crash). Everyone else's traffic goes through the host as before.
 * The handover itself is the game's (net_host_migrate 0x0025DD40), run by every copy on its own: the lowest player
 * number left becomes the host. net_xnet_host_moving gives the backup host the lowest number on each copy just before
 * it; the game then writes the host's own number (-1) over it, on the copy that takes over and on the others alike.
 * Nobody named, or the named one gone too: the game's own pick, as before. The new host goes on hiding the addresses
 * (s_pub_heard) and names the next one. */
#define MACHINE_NUMBER  0x9D8u          /* s16 in a machine entry: its first player's number; the host's is -1 */
#define OWN_NUMBER      0x0086E9A0u     /* s16: this copy's (-2 = none) */
#define BACKUP_NUMBER   0xFFFDu         /* -3: under every joiner's (0 and up), not -1 (the host) or -2 (none) */

static uint32_t game_machine_entry(uint32_t id);
static uint32_t game_host_id(void);
static uint32_t mach_id_at(uint32_t a);
static int s_mach_xn;                   /* (set below: to-do 380) */

static int backup_fits(int i)
{
    return i >= 0 && s_peers[i].will && table_player(i);
}

/* The host, before each table and with its rules: who takes over. */
static void backup_pick(void)
{
    uint32_t want = 0, off = s_mach_xn >= 0 ? (uint32_t)s_mach_xn : 0x4Bu, e;
    int k, n = (int8_t)MEM8(GAME_MACHINE_N);
    if (!s_hosting || s_moving)
        return;
    if (host_only()) {
        if (s_backup && backup_fits(find_peer(s_backup)))
            want = s_backup;
        for (k = 0; k < n && k < 15 && !want; k++) {
            e = GAME_MACHINES + 0xA50u * (uint32_t)k + off;
            if (MEM8(e) == 0x02u && MEM8(e + 1u) == 0x4Bu && backup_fits(find_peer(mach_id_at(e))))
                want = mach_id_at(e);
        }
    }
    if (want == s_backup)
        return;
    s_backup = want;
    s_table_due = 1;
    if (want)
        fprintf(stderr, "[NET] t=%.1f the backup host: peer #%d (its Take Over as Host is on; to-do 536)\n", run_s(),
                find_peer(want));
    else
        fprintf(stderr, "[NET] t=%.1f the backup host: nobody (to-do 536)\n", run_s());
}

/* A joiner: what its host's table said. */
static void backup_heard(uint32_t id, int pub)
{
    uint32_t st = MEM32(GAME_SESSION);
    if (s_hosting || st == 0u || st == 5u)
        return;
    s_pub_heard |= pub;
    if (id == s_backup)
        return;
    s_backup = id;
    if (!id)
        fprintf(stderr, "[NET] t=%.1f the host's table: nobody takes over if the host leaves (to-do 536)\n", run_s());
    else if (id == s_id)
        fprintf(stderr, "[NET] t=%.1f the host's table: this copy takes over if the host leaves (to-do 536)\n", run_s());
    else
        fprintf(stderr, "[NET] t=%.1f the host's table: peer #%d takes over if the host leaves (to-do 536)\n", run_s(),
                find_peer(id));
}

/* A joiner tells its host whether its Take Over as Host is on: at once when it changes or the host does, else every
 * KEEP_MS. And the session's end: nothing of it kept. */
static void will_tick(uint64_t t)
{
    static uint64_t at, look;
    static uint32_t to;
    static int said = -1;
    uint32_t st = MEM32(GAME_SESSION), h;
    int on, pi;
    if ((st == 0u || st == 5u) && !s_moving) {
        s_pub_heard = 0;
        s_backup = 0;
        to = 0;
        return;
    }
    if (s_hosting || (st != 2u && st != 3u) || t - look < 250u)
        return;
    look = t;
    h = game_host_id();
    pi = h ? find_peer(h) : -1;
    if (pi < 0 || s_peers[pi].route_src != 3 || !s_peers[pi].hello_ok || s_peers[pi].refused)
        return;
    on = !strcmp(settings_live("host_takeover"), "1");
    if (h == to && on == said && t - at < KEEP_MS)
        return;
    send_raw(&s_peers[pi], &s_peers[pi].route, 0, 0, KIND_KEEP, KEEP_SAYS_WILL | (on ? KEEP_WILL : 0u), NULL, 0);
    s_peers[pi].last_sent = at = t;
    to = h;
    said = on;
}

static void will_told(int pi, uint32_t extra)
{
    Peer *p = &s_peers[pi];
    const int on = (extra & KEEP_WILL) != 0;
    if (!p->hello_ok || !(extra & KEEP_SAYS_WILL) || p->will == on)
        return;
    p->will = on;
    if (peer_line_ok())
        fprintf(stderr, "[NET] t=%.1f peer #%d: its Take Over as Host is %s (to-do 536)\n", run_s(), pi,
                on ? "on" : "off");
    backup_pick();
}

/* net_host_migrate's wrapper (recomp_manual.c), before and after it, on every joiner's copy: the game thread, outside
 * net_xnet_call. */
void net_xnet_host_moving(void)
{
    uint32_t old, e;
    int i, b;
    AcquireSRWLockExclusive(&s_lock);
    s_moving = 1;
    if (!s_backup || s_hosting) {
        ;
    } else if (s_backup == s_id) {
        fprintf(stderr, "[NET] t=%.1f the host is gone: this copy takes the game over, as the host named it (number %d "
                "-> %d; to-do 536)\n", run_s(), (int)(int16_t)MEM16(OWN_NUMBER), (int)(int16_t)BACKUP_NUMBER);
        MEM16(OWN_NUMBER) = BACKUP_NUMBER;
    } else if ((e = game_machine_entry(s_backup)) != 0) {
        old = game_host_id();
        b = find_peer(s_backup);
        fprintf(stderr, "[NET] t=%.1f the host is gone: peer #%d takes the game over, as the host named it (number %d "
                "-> %d; to-do 536)\n", run_s(), b, (int)(int16_t)MEM16(e + MACHINE_NUMBER),
                (int)(int16_t)BACKUP_NUMBER);
        MEM16(e + MACHINE_NUMBER) = BACKUP_NUMBER;
        /* The others were reached through the old host: through the new one from now on, not only once its first
         * table comes (it forwards between the players of its game). */
        for (i = 0; i < MAX_PEERS && b >= 0 && s_peers[b].route_src == 3; i++) {
            Peer *q = &s_peers[i];
            if (q->used && i != b && q->id != s_id && q->id != old && q->route_src != 3 && game_machine(q->id))
                q->relay_id = s_backup;
        }
        s_table_from = s_backup;
    } else {
        fprintf(stderr, "[NET] t=%.1f the host is gone, and the player it named too: the game's own pick (to-do 536)\n",
                run_s());
    }
    ReleaseSRWLockExclusive(&s_lock);
}

void net_xnet_host_moved(void)
{
    AcquireSRWLockExclusive(&s_lock);
    s_moving = 0;
    s_backup = 0;                       /* the new host names the next one */
    s_table_due |= s_hosting;
    ReleaseSRWLockExclusive(&s_lock);
}

/* While hosting: every player heard directly gets its own table of the others, on each new one, each change of
 * the game's machine table and every 10 s (only with 3+ players is there news in it). */
static void send_table(void)
{
    static int said_players = -1, said_host_only = -1;
    uint8_t t[1 + TABLE_ENTRY * MAX_PEERS];
    int in[MAX_PEERS], i, r, n, players = 0;

    s_table_at = now_ms();
    s_table_due = 0;
    backup_pick();
    s_table_due = 0;
    for (i = 0; i < MAX_PEERS; i++)
        players += in[i] = table_player(i);
    if (players != said_players || host_only() != said_host_only) {
        said_players = players;
        said_host_only = host_only();
        fprintf(stderr, "[NET] t=%.1f the host's table: %d player(s) in the game%s\n", run_s(), players,
                host_only() ? "; joiners get no address of each other (host only)" : "");
    }
    send_drops();                       /* to-do 385: with every table, also to a player left alone */
    if (players < 2 && !host_only())
        return;                         /* (Public: a lone joiner must know it too, to-do 536) */
    for (r = 0; r < MAX_PEERS; r++) {
        if (!in[r])
            continue;
        for (n = 0, i = 0; i < MAX_PEERS; i++)
            if (i != r && in[i])
                table_entry(t + 1 + TABLE_ENTRY * n++, &s_peers[i], &s_peers[r]);
        t[0] = (uint8_t)((uint32_t)n | (host_only() ? TABLE_PUBLIC : 0u)
                         | (s_backup && s_peers[r].id == s_backup ? TABLE_YOU : 0u));
        send_raw(&s_peers[r], &s_peers[r].route, 0, 0, KIND_TABLE, 0, t, 1 + TABLE_ENTRY * n);
        s_peers[r].last_sent = now_ms();
    }
    if (s_log >= 1)
        fprintf(stderr, "[NET] t=%.1f peer table (%d players) sent\n", run_s(), players);
}

/* ---- hole punching and the relay (MP-4) -------------------------------------------
 * A peer with no route heard directly (learnt from the table or its XNADDR)
 * gets hellos at every address known for it every 250 ms for 3 s; both sides
 * start at once (the host sends both the table). The first datagram heard
 * from it fixes the route. Still nothing: game datagrams go through the host
 * (kind 2; it forwards them unchanged), and a direct path is tried again
 * every 10 s. */
static int cand_ok(const Peer *q, int k)
{
    const struct sockaddr_in *c = &q->cand[k];
    if (c->sin_family != AF_INET || !c->sin_addr.s_addr || !c->sin_port)
        return 0;
    return k == 0 || s_lanaddr;         /* LAN / XNADDR addresses: not in NAT tests */
}

static void punch_start(int qi, const char *why)
{
    Peer *q = &s_peers[qi];
    int k, n = 0;
    if (q->id == s_id || q->route_src == 3 || q->punching || q->refused || s_udp == INVALID_SOCKET)
        return;
    for (k = 0; k < 3; k++)
        n += cand_ok(q, k);
    if (!n && !(q->have_route && (q->route_src != 1 || s_lanaddr)))
        return;
    q->punching = 1;
    q->punch_start = now_ms();
    q->punch_until = q->punch_start + PUNCH_MS;
    q->hello_at = 0;                    /* the first round now */
    if (strcmp(why, "again") || s_log >= 1)     /* retries while relaying: quiet */
        fprintf(stderr, "[NET] t=%.1f peer #%d: trying %d address%s (%s)\n", run_s(), qi,
                n ? n : 1, n > 1 ? "es" : "", why);
}

static void punch_failed(int qi)
{
    Peer *q = &s_peers[qi];
    int r = s_table_from ? find_peer(s_table_from) : -1;
    double s = (double)(now_ms() - q->punch_start) / 1000.0;
    if (q->route_src == 3)
        return;
    if (q->relay_id)
        return;                         /* a retry while relaying: stay */
    if (r >= 0 && r != qi && s_peers[r].route_src == 3 && !s_peers[r].lost && q->in_table) {
        q->relay_id = s_peers[r].id;
        fprintf(stderr, "[NET] t=%.1f peer #%d: no direct path after %.1f s: through peer #%d "
                "(relay)\n", run_s(), qi, s, r);
    } else if (!q->said_nopath++) {
        fprintf(stderr, "[NET] t=%.1f peer #%d: no direct path after %.1f s and no relay\n",
                run_s(), qi, s);
    }
}

/* A game datagram for another peer, from a peer that passed its hello:
 * forwarded unchanged (the header names the sender and the receiver). */
static uint32_t host_id(const char **how);

/* To-do 383: a relay is the session's host (punch_failed picks the peer whose table this copy holds). Before,
 * anyone who passed a hello could ask a copy to forward to any peer it hears, and any such peer could hand a copy
 * datagrams "relayed" for made-up ids, each of which got a slot marked vouched (never freed): net_fuzz.py filled
 * the table that way. Now a copy forwards only between players in its game (the machine table), and takes
 * relayed datagrams only from its session's host or a player in its game. */
static int relay_trusted(int ri)
{
    const char *how;
    uint32_t id = s_peers[ri].id;
    return id && id != s_id && (game_machine(id) || id == host_id(&how) || id == s_table_from);
}

/* To-do 382: buf[0..n) is the header, the game data and the receiver's tag (drain checked and dropped ours). */
static void relay_forward(int pi, const uint8_t *buf, int n, uint32_t target)
{
    int ti = find_peer(target);
    if ((!s_peers[pi].hello_ok && !s_peers[pi].vouched) || !game_machine(s_peers[pi].id)) {
        s_drop_bad++;
        return;
    }
    if (ti < 0 || s_peers[ti].route_src != 3 || s_peers[ti].lost || s_peers[ti].refused
        || !game_machine(s_peers[ti].id)) {
        s_drop_bad++;
        return;
    }
    wire_send(&s_peers[ti].route, buf, n);
    s_peers[ti].last_sent = now_ms();
    s_relayed++;
}

/* A game datagram for us through a relay: the header's id is the sender, the
 * address the relay's. Never changes the sender's route. To-do 382: buf[0..n)
 * as it came, the sender's tag for us last; checked with the sender's key
 * (held for it, if its key from the host's table has not come yet). */
static void relayed_in(const struct sockaddr_in *from, const uint8_t *buf, int n, uint32_t id, uint16_t sport,
                       uint16_t dport)
{
    int ri = find_peer_by_route(from), pi, len = n - HDR_SIZE - TAG_SIZE;
    const uint8_t *data = buf + HDR_SIZE;
    Peer *p;
    if (ri < 0 || !s_peers[ri].key_src || !relay_trusted(ri)) {
        s_drop_bad++;
        return;
    }
    if (!(buf[3] & KIND_TAGGED) || len < 0) {
        s_drop_tag++;                   /* a relayed datagram always carries its sender's tag */
        return;
    }
    pi = add_peer(id, "relayed");
    if (pi < 0)
        return;
    p = &s_peers[pi];
    if (!p->key_src) {
        if (!p->refused)
            pend_add(p, sport, dport, data, len, buf, buf + n - TAG_SIZE);
        return;
    }
    if (!tag_ok(p, buf, n - TAG_SIZE)) {
        tag_dropped(pi, KIND_RELAY, 1);
        return;
    }
    p->vouched = 1;                     /* the relay forwards only checked senders */
    if (p->lost) {
        fprintf(stderr, "[NET] t=%.1f peer #%d: heard again (relayed)\n", run_s(), pi);
        p->lost = 0;
    } else if (!p->last_heard) {
        fprintf(stderr, "[NET] t=%.1f peer #%d: connected through peer #%d (relay)\n", run_s(),
                pi, ri);
    }
    p->last_heard = now_ms();
    s_peers[ri].last_heard = p->last_heard;
    if (p->route_src != 3 && !p->relay_id)
        p->relay_id = s_peers[ri].id;   /* answer the same way */
    s_relay_in++;
    if (p->refused)
        return;
    deliver(pi, sport, dport, data, len);
}

/* ---- receiving ------------------------------------------------------------------- */

/* At most RATE_CAP datagrams a second from one address (the 16 last heard). */
static int rate_ok(const struct sockaddr_in *f)
{
    uint64_t sec = now_ms() / 1000u;
    int i, oldest = 0;
    for (i = 0; i < 16; i++) {
        if (s_rate[i].ip == f->sin_addr.s_addr && s_rate[i].port == f->sin_port) {
            if (s_rate[i].sec != sec) {
                s_rate[i].sec = sec;
                s_rate[i].n = 0;
            }
            return ++s_rate[i].n <= RATE_CAP;
        }
        if (s_rate[i].sec < s_rate[oldest].sec)
            oldest = i;
    }
    s_rate[oldest].ip = f->sin_addr.s_addr;
    s_rate[oldest].port = f->sin_port;
    s_rate[oldest].sec = sec;
    s_rate[oldest].n = 1;
    return 1;
}

/* A search heard: that sender gets our broadcasts by unicast for 10 s (a
 * searcher on the internet never hears a broadcast). */
static void note_searcher(uint32_t id, const struct sockaddr_in *from)
{
    int i, slot = -1;
    uint64_t t = now_ms();
    for (i = 0; i < 8; i++) {
        if (s_searchers[i].id == id) {
            slot = i;
            break;
        }
        if (slot < 0 && s_searchers[i].until < t)
            slot = i;
    }
    if (slot < 0)
        return;
    if (s_searchers[slot].id != id || !same_addr(&s_searchers[slot].a, from))
        s_searchers[slot].said = 0;
    s_searchers[slot].id = id;
    s_searchers[slot].a = *from;
    s_searchers[slot].until = t + SEARCHER_MS;
}

/* To-do 433 (Claude's network-safety review 2026-12-06): a searcher gets our broadcasts (the game's answer to its
 * search) only once a hello passed from the search's own address: its own hello, or its answer to the hello this
 * copy sends any new sender. A UDP sender's address can be made up, so before this anyone could make hosts send
 * their game info at someone else's address every 2 s for 10 s with one search. A real searcher repeats its search
 * every 2 s, so the game shows in its list one search later. */
static int searcher_greeted(int k)
{
    int pi = find_peer(s_searchers[k].id);
    const Peer *p;
    if (pi < 0)
        return 0;
    p = &s_peers[pi];
    if (p->refused || !(p->hello_ok || p->vouched) || p->route_src != 3 || !same_addr(&p->route, &s_searchers[k].a))
        return 0;
    if (!s_searchers[k].said) {
        s_searchers[k].said = 1;
        if (peer_line_ok())
            fprintf(stderr, "[NET] t=%.1f peer #%d: its hello passed, our game info answers its searches\n",
                    run_s(), pi);
    }
    return 1;
}

/* The route bookkeeping for a datagram heard directly from peer pi. */
static void heard_from(int pi, const struct sockaddr_in *from, uint64_t t)
{
    Peer *p = &s_peers[pi];
    /* "via loopback" / "via network" (never the address): which path the
     * route uses, logged when it changes. */
    int net = (ntohl(from->sin_addr.s_addr) >> 24) != 127;
    int was = p->route_src == 3 ? ((ntohl(p->route.sin_addr.s_addr) >> 24) != 127) : -1;
    if (was != net && p->last_heard && !p->lost)
        fprintf(stderr, "[NET] t=%.1f peer #%d: now via %s\n", run_s(), pi,
                net ? "network" : "loopback");
    if (p->route_src != 3 && (p->punching || p->relay_id))
        fprintf(stderr, "[NET] t=%.1f peer #%d: direct path found after %.1f s%s\n", run_s(), pi,
                (double)(t - p->punch_start) / 1000.0, p->relay_id ? " (relay off)" : "");
    p->punching = 0;
    p->relay_id = 0;
    p->route = *from;
    p->have_route = 1;
    p->route_src = 3;
    if (p->lost) {
        fprintf(stderr, "[NET] t=%.1f w=%llu peer #%d: heard again\n", run_s(), wall_ms(), pi);
        p->lost = 0;
    } else if (!p->last_heard) {
        if (peer_line_ok())
            fprintf(stderr, "[NET] t=%.1f peer #%d: connected via %s\n", run_s(), pi,
                    net ? "network" : "loopback");
        s_table_due |= s_hosting;
    }
    p->last_heard = t;
}

static void reply_release(int pi);      /* to-do 387 */

static void on_hello(int pi, const uint8_t *h, int n, const struct sockaddr_in *from,
                     uint32_t nonce)
{
    Peer *p = &s_peers[pi];
    uint8_t a[HELLO_SIZE + 6];
    char why[128];
    int r = hello_check(h, n, from, why, sizeof why);
    if (r) {
        hello_refused(h, n, from, r);
        if (r == 4)
            key_from_hello(pi, h);      /* to-do 367: a password refusal carries our proof (to-do 382): the joiner
                                           already holds our key when our hello answered its search first, and drops
                                           an untagged refusal (the merge into main, 2026-12-12: no pop-up) */
        refuse(p, pi, from, r, why);
        return;
    }
    if (!p->hello_ok && peer_line_ok())
        fprintf(stderr, "[NET] t=%.1f peer #%d: hello, same version\n", run_s(), pi);
    p->hello_ok = 1;
    if (s_hosting)
        p->pw_gen = s_pw_gen;
    p->refused = 0;
    p->says_host = h[1] & 1u;
    memcpy(&p->lan_ip, h + 8, 4);
    memcpy(&p->lan_port, h + 12, 2);
    key_from_hello(pi, h);              /* to-do 382: before the answer, which is tagged with it */
    hello_fill(a, lan_to(p, from), p);  /* to-do 384 */
    memcpy(a + HELLO_SIZE, &from->sin_addr.s_addr, 4);
    memcpy(a + HELLO_SIZE + 4, &from->sin_port, 2);
    send_raw(p, from, 0, 0, KIND_ANSWER, nonce, a, (int)sizeof a);
    p->last_sent = now_ms();
    pending_flush(pi);
}

static void on_answer(int pi, const uint8_t *h, int n, const struct sockaddr_in *from,
                      uint32_t nonce)
{
    Peer *p = &s_peers[pi];
    char why[128];
    int r;
    uint32_t seen_ip;
    uint16_t seen_port;
    if (!p->nonce || nonce != p->nonce || n < HELLO_SIZE + 6) {
        s_drop_bad++;
        return;
    }
    r = hello_check(h, n, from, why, sizeof why);
    if (r) {
        hello_refused(h, n, from, r);
        if (r == 4)
            key_from_hello(pi, h);      /* to-do 367: a password refusal carries our proof (to-do 382): the joiner
                                           already holds our key when our hello answered its search first, and drops
                                           an untagged refusal (the merge into main, 2026-12-12: no pop-up) */
        refuse(p, pi, from, r, why);
        return;
    }
    if (!p->answered)
        fprintf(stderr, "[NET] t=%.1f peer #%d: answered our hello\n", run_s(), pi);
    p->hello_ok = p->answered = 1;
    if (s_hosting)
        p->pw_gen = s_pw_gen;
    p->says_host = h[1] & 1u;
    memcpy(&p->lan_ip, h + 8, 4);
    memcpy(&p->lan_port, h + 12, 2);
    key_from_hello(pi, h);              /* to-do 382 */
    memcpy(&seen_ip, h + HELLO_SIZE, 4);
    memcpy(&seen_port, h + HELLO_SIZE + 4, 2);
    if (!s_seen_said && (ntohl(from->sin_addr.s_addr) >> 24) != 127) {
        /* For MP-5's router / CGNAT warning; never the address itself. */
        s_seen_said = 1;
        fprintf(stderr, "[NET] t=%.1f peer #%d sees this PC at %s\n", run_s(), pi,
                seen_ip == s_ip && seen_port == htons(s_port) ? "its own address and port"
                : seen_ip == s_ip ? "its own address, another port"
                : "an address other than this PC's main one (another network card, or a "
                  "router between)");
    }
    pending_flush(pi);
    reply_release(pi);                  /* to-do 387: its search reply that waited for this answer */
}

static void on_refuse(int pi, const uint8_t *r, int n)
{
    Peer *p = &s_peers[pi];
    char theirs[17];
    int i, k = 0;
    for (i = 1; i < n && i <= 16 && r[i]; i++)
        theirs[k++] = r[i] >= 0x20 && r[i] < 0x7F ? (char)r[i] : '?';
    theirs[k] = 0;
    if (s_have_join && p->id == s_join_host && !s_join_refused)
        s_join_refused = n > 0 && (r[0] == 2 || r[0] == 3 || r[0] == 4 || r[0] == 5 || r[0] == REFUSE_OUT) ? r[0] : 1;
    if (!p->refused && peer_line_ok())
        fprintf(stderr, "[NET] t=%.1f peer #%d refused us: %s (theirs %s, this one %s)\n",
                run_s(), pi, n > 0 && r[0] == 4 ? "the game's password (to-do 367)"
                : n > 0 && r[0] == 3 ? "another room (the room codes differ)"
                : n > 0 && r[0] == 5 ? "its game needs its room code (to-do 381)"
                : n > 0 && r[0] == REFUSE_OUT ? "its host put this copy, or another from this address, out for the "
                  "session (to-do 385)"
                : n > 0 && r[0] == 2 ? "another version of the game" : "a bad hello",
                k ? theirs : "?", s_version);
    p->refused = 1;
    p->npend = 0;
    /* To-do 385: a refused peer gets nothing from this copy and its game data is dropped, so a host's "put out"
     * would hide its later games from this copy's Join list for good (it forgets its list when its session ends; a
     * player on the same connection as the one put out never left anything). It holds OUT_REFUSED_MS; the host
     * refuses again while it still holds the list (once a second at most). */
    p->out_until = n > 0 && r[0] == REFUSE_OUT ? now_ms() + OUT_REFUSED_MS : 0;
}

/* Everything waiting on the host socket: checked (size, magic, version,
 * kind, a rate cap per address) before anything else, then by kind. */
/* ---- the reply code: STUN from the game's port, the host's keepalives ----------------------------- */

/* The joiner's STUN request from s_udp (RFC 5389 binding request; the lock held). */
static void gstun_send(void)
{
    uint8_t req[20];
    int i;
    req[0] = 0x00; req[1] = 0x01; req[2] = 0; req[3] = 0;
    req[4] = 0x21; req[5] = 0x12; req[6] = 0xA4; req[7] = 0x42;
    if (!s_gstun_tries)
        rnd_fill(s_gstun_tx, sizeof s_gstun_tx);
    memcpy(req + 8, s_gstun_tx, 12);
    sendto(s_udp, (const char *)req, 20, 0, (const struct sockaddr *)&s_gstun_srv, sizeof s_gstun_srv);
    s_gstun_tries++;
    s_gstun_at = now_ms();
}

/* A datagram from the STUN server: 1 = it was a STUN answer (taken or not). */
static int gstun_answer(const uint8_t *b, int n, const struct sockaddr_in *from)
{
    static const uint8_t ck[4] = { 0x21, 0x12, 0xA4, 0x42 };
    int len, off;
    if (n < 20 || b[0] != 0x01 || b[1] != 0x01 || memcmp(b + 4, ck, 4) != 0)
        return 0;
    if (s_gstun_state != 1 || !same_addr(from, &s_gstun_srv) || memcmp(b + 8, s_gstun_tx, 12) != 0)
        return 1;
    len = (b[2] << 8) | b[3];
    if (20 + len > n)
        len = n - 20;
    for (off = 20; off + 4 <= 20 + len;) {
        int type = (b[off] << 8) | b[off + 1], alen = (b[off + 2] << 8) | b[off + 3];
        const uint8_t *v = b + off + 4;
        if (off + 4 + alen > 20 + len)
            break;
        if ((type == 0x0020 || type == 0x0001) && alen >= 8 && v[1] == 0x01) {
            uint16_t port = (uint16_t)(v[2] << 8 | v[3]);
            uint32_t ip;
            memcpy(&ip, v + 4, 4);
            if (type == 0x0020) {       /* XOR-MAPPED-ADDRESS: the port with the cookie's top half */
                uint32_t c;
                memcpy(&c, ck, 4);
                port ^= 0x2112;
                ip ^= c;
            }
            if (ip && port) {
                s_gstun_ip = ip;
                s_gstun_port = port;
                s_gstun_state = 2;
                fprintf(stderr, "[NET] t=%.1f reply code: STUN saw the game's port from outside%s\n",
                        run_s(), port == s_port ? " (the router kept its number)"
                                                : " (the router gave it another number)");
            }
            return 1;
        }
        off += 4 + ((alen + 3) & ~3);
    }
    return 1;
}

/* The lock held: STUN retries, the host's keepalives to reply codes' addresses. */
static void reply_tick(uint64_t t)
{
    int i, k;
    if (s_gstun_state == 1 && t - s_gstun_at >= GSTUN_EVERY) {
        if (s_gstun_tries >= GSTUN_TRIES) {
            s_gstun_state = 3;
            fprintf(stderr, "[NET] t=%.1f reply code: no STUN answer from the game's port (%d tries)\n",
                    run_s(), s_gstun_tries);
        } else {
            gstun_send();
        }
    }
    for (i = 0; i < MAX_REPLY; i++) {
        if (!s_reply[i].used || s_reply[i].state != NET_REPLY_CONNECTING)
            continue;
        for (k = 0; k < MAX_PEERS; k++) {
            const Peer *p = &s_peers[k];
            if (p->used && p->id != s_id && p->route_src == 3 && p->last_heard >= s_reply[i].from
                && same_addr(&p->route, &s_reply[i].a))
                break;
        }
        if (k < MAX_PEERS) {
            s_reply[i].state = NET_REPLY_IN;
            fprintf(stderr, "[NET] t=%.1f reply code: the player answered after %.1f s (peer #%d)\n",
                    run_s(), (double)(t - s_reply[i].from) / 1000.0, k);
        } else if (t >= s_reply[i].until) {
            s_reply[i].state = NET_REPLY_NO_ANSWER;
            fprintf(stderr, "[NET] t=%.1f reply code: no answer from the player in %u s\n", run_s(),
                    REPLY_FOR_MS / 1000u);
        } else if (t - s_reply[i].last >= REPLY_EVERY) {
            send_raw(NULL, &s_reply[i].a, 0, 0, KIND_KEEP, 0, NULL, 0);
            s_reply[i].last = t;
        }
    }
}

/* ---- the host's orders only from the host (to-do 380) -------------------------------------
 * Kinds 5 (the peer table), 8 (bots), 9 (leave) and 10 (rules) are the host's orders. On the Xbox
 * only consoles in the session could send at all; here anyone who reaches the port can, and before
 * this check a player in the match could make another copy leave, switch off its aim assist, feed
 * it bots, or hand it a table of addresses of its choosing (and become its relay). Who the host is:
 * - this copy hosts (it made the session's key): nobody else's orders;
 * - else the game's own machine table: the remote machine whose entry's +0 says host, named by its
 *   XNADDR's abEnet (02 4B <our id>). It follows the game's host migration (net_host_migrate
 *   0x0025DD40: the lowest machine id takes over; docs/research/mp/66-online-bots-plan.md section 5);
 * - until the game has that entry (joining): the copy a room code / address join reached, else the
 *   first peer in the session (the game converted its address or connected) whose hello said it
 *   hosts; that pin holds until the session's key goes.
 * To-do 382: an order counts only from a host this copy shares a key with (drain checked its tag), so a player
 * who sends with the host's id no longer passes. */

static int s_mach_xn = -1;              /* where a machine entry holds its XNADDR's abEnet */

static uint32_t mach_id_at(uint32_t a)
{
    return (uint32_t)MEM8(a + 2u) | (uint32_t)MEM8(a + 3u) << 8 | (uint32_t)MEM8(a + 4u) << 16
           | (uint32_t)MEM8(a + 5u) << 24;
}

/* The game's host while this copy is in a lobby or match as a joiner: its peer id, 0 = none named.
 * The game thread (drain runs inside the game's own network calls). */
static uint32_t game_host_id(void)
{
    uint32_t st = MEM32(GAME_SESSION), e = 0, id;
    int k, n = (int8_t)MEM8(GAME_MACHINE_N), off;
    if (st != 2u && st != 3u)
        return 0;
    for (k = 0; k < n && k < 15 && !e; k++)
        if (MEM8(GAME_MACHINES + 0xA50u * (uint32_t)k))
            e = GAME_MACHINES + 0xA50u * (uint32_t)k;
    if (!e)
        return 0;
    if (s_mach_xn >= 0 && MEM8(e + (uint32_t)s_mach_xn) == 0x02u
        && MEM8(e + (uint32_t)s_mach_xn + 1u) == 0x4Bu) {
        id = mach_id_at(e + (uint32_t)s_mach_xn);
        if (id && id != s_id && find_peer(id) >= 0)
            return id;
    }
    for (off = 0; off + 6 <= 0xA50; off++) {
        if (MEM8(e + (uint32_t)off) != 0x02u || MEM8(e + (uint32_t)off + 1u) != 0x4Bu)
            continue;
        id = mach_id_at(e + (uint32_t)off);
        if (id && id != s_id && find_peer(id) >= 0) {
            if (s_mach_xn != off)
                fprintf(stderr, "[NET] a machine entry holds its XNADDR's abEnet at +0x%X\n", off);
            s_mach_xn = off;
            return id;
        }
    }
    return 0;
}

/* To-do 383: 1 = the game's own machine table lists this peer (a player in this copy's lobby or match, host or
 * joiner; its entry's XNADDR abEnet 02 4B <id>, +0x4B as game_host_id finds it). The game thread. */
static int game_machine(uint32_t id)
{
    uint32_t st = MEM32(GAME_SESSION), off = s_mach_xn >= 0 ? (uint32_t)s_mach_xn : 0x4Bu, e;
    int k, n = (int8_t)MEM8(GAME_MACHINE_N);
    if ((st != 2u && st != 3u) || !id)
        return 0;
    for (k = 0; k < n && k < 32; k++) {
        e = GAME_MACHINES + 0xA50u * (uint32_t)k + off;
        if (MEM8(e) == 0x02u && MEM8(e + 1u) == 0x4Bu && mach_id_at(e) == id)
            return 1;
    }
    return 0;
}

/* ---- strangers' game connections capped and closed (to-do 388) ------------------------------------------
 * The host's game opens a connection (Rare's table [0x0084BEAC], [0x0084BEB0] = 32 entries of 0x11A8) for a
 * sender with none whose first game datagram its accept hook ([0x0084BE70] = 0x0025D1E0, host only) takes: a
 * join request (type 3; it also adds a machine entry, +0x9DC = the connection, while fewer than 15) or a
 * reconnect (13; a bare connection). Only the game's removal of a machine closes one (0x00294E00: state 4 at
 * +0x754, or 14 s silent, [0x006BE8D0]); a bare connection stays for good. Before this, made-up senders from four
 * addresses (8 slots each since to-do 383) could hold all 32, and our 32 peer slots with them, and turn every real
 * joiner away (the peer slots: fair_slot above). Now the host
 * (the game's flag [0x00862C5C], in its lobby or match) counts the connections it accepted (+4 = 0: none it opened
 * to join a game; +0xC = 0: not the search connection) whose sender is no player in its machine table
 * (game_machine of the slot at the connection's IN_ADDR, +0x14), and by sender address (the slot's route). The game
 * socket's datagrams from a sender without a connection wait (not passed on: a joiner's game sends its request
 * again) while CONN_CAP are open and its address holds CONN_ADDR of them, or CONN_MAX are open: a flood from a few
 * addresses fills the cap and waits, a joiner from another address still gets in. One that is no player after
 * CONN_CLOSE_MS is closed; while a sender from an address holding fewer waits, one after CONN_EARLY_MS of the
 * address holding the most (a joiner gives up 12.5 s after its first request, [0x00648E48]). A connection with a
 * machine entry goes by the game's own removal (state 4, as the kick does), a bare one by the game's own close
 * 0x00418A60 (as its accept hook's refusal; recomp_manual.c's wrapper of the receive drain 0x0041ADB0 calls it, the
 * game thread outside the game's network code). A connection a machine names as its second (+0x9E0) is the game's
 * to close: it does each frame, after the drain, and a number freed earlier could go to a new sender in between.
 * CONN_MAX + 15 machines + the search connection stay under the game's 32. */
#define CONN_CAP        8
#define CONN_ADDR       2
#define CONN_MAX        12
#define CONN_CLOSE_MS   15000u
#define CONN_EARLY_MS   5000u
#define CONN_WAIT_MS    1000u           /* a sender held back this recently still waits */
#define GAME_CONNS      0x0084BEACu
#define GAME_CONN_N     0x0084BEB0u
#define GAME_HOST_FLAG  0x00862C5Cu
#define MAX_CONNS       64
static struct { uint32_t ina; uint64_t since; uint8_t open, player; } s_conns[MAX_CONNS];
static uint64_t s_conn_wait_at;         /* a sender's datagram held back last */
static int s_conn_wait_mine;            /* the fewest its address held of those held back within CONN_WAIT_MS */
static int s_conn_check = -1;           /* RECOMP_NET_CONN_CHECK=0: counted and logged only (as before 388) */
static int s_conn_log = -1;             /* RECOMP_NET_CONN_LOG=1: a line for every player's connection */

static int conn_hosting(void)
{
    uint32_t st = MEM32(GAME_SESSION);
    return MEM8(GAME_HOST_FLAG) && (st == 2u || st == 3u) && MEM32(GAME_CONNS);
}

static int conn_count(void)
{
    int n = (int32_t)MEM32(GAME_CONN_N);
    return n < 0 ? 0 : n > MAX_CONNS ? MAX_CONNS : n;
}

/* ---- fake players from replayed join requests kept out (to-do 395) -------------------------------------------
 * The host's game makes a machine entry for any sender whose first game datagram is a join request (JoinG, type
 * 3: its accept hook 0x0025D1E0 -> 0x00295E90, state +0x754 = 0) and takes the join in its apply (0x0027C1A0: the
 * version, places and key checked; JoinA back with the joiner's 8-byte code echoed, state 2, the user records: a
 * lobby row). Nothing after that asks the joiner for anything, and a replayed join request keeps its entry alive
 * (the game drops a machine only after 14 s silent): 15 replays from four addresses filled every place (to-do
 * 388's kit, -Open join). What a real joiner sends after its join and a replay does not (conker-notes 2026-12-08,
 * "the join"): its PlrAck (7, empty) from its JoinA apply, then its player state (PlrState 11, ~3 a second in the
 * lobby), whose apply 0x0027E210 sets bits of the entry's +0x75B (0 when made, only ever OR'd); a replay sends only
 * its recorded datagram (an autoReq 0 and the JoinG). And each join makes a fresh 8-byte code (JoinG +0x200,
 * [0x00862CA8]). The host (its flag [0x00862C5C], in its lobby or match) now:
 * - refuses a join request (the wrapper of 0x0027C1A0 in recomp_manual.c; its entry set to state 4, which the game
 *   removes as its own kick does) whose code another peer already joined with this session (a plain replay;
 *   RECOMP_NET_NONCE_CHECK=0 logs it only), from a peer whose join failed, from an address on hold, or from an
 *   address that holds JOIN_ADDR joins not yet answered (room for two PCs behind one home router joining at once;
 *   a PC's split-screen players are one machine);
 * - removes a joined machine (state 2) whose +0x75B is still 0 JOIN_PROVE_MS after the host first saw it; its
 *   peer's id is refused for the session (its datagrams wait: conn_hold), and JOIN_FAILS failed joins from one
 *   internet address within JOIN_FAIL_MS put the address's new joins on hold for JOIN_HOLD_MS, renewed while its
 *   senders keep trying (join_hold_renew). A replayed code counts as a failed join. RECOMP_NET_JOIN_CHECK=0 logs
 *   these only.
 * Players already in the game are never touched by an address's hold. Not stopped: a modified copy that plays the
 * whole join (it answers as a real one: to-do 389's checks then), many addresses (each holds JOIN_ADDR for
 * JOIN_PROVE_MS, JOIN_FAILS times a minute). */
#define JOIN_PROVE_MS   8000u
#define JOIN_ADDR       2
#define JOIN_FAILS      3
#define JOIN_FAIL_MS    60000u
#define JOIN_HOLD_MS    60000u
#define JOIN_CODES      64
#define JOIN_FAILED     32
#define JOIN_HOLDS      8
#define JOIN_TRACK      32              /* by the game's connection number (its table holds 32) */
static struct { uint32_t lo, hi, id; } s_join_code[JOIN_CODES];
static int s_join_code_n;               /* written so far (a ring) */
static struct { uint32_t id, ip; uint64_t at; } s_join_fail[JOIN_FAILED];
static int s_join_fail_n;
static struct { uint32_t ip; uint64_t until; } s_join_hold[JOIN_HOLDS];
static struct { uint32_t ina, run; uint64_t at; uint8_t used, answered, said, seen; } s_join_trk[JOIN_TRACK];
static uint64_t s_join_tick_at;        /* join_tick's last call (the host's running time, below) */
static uint64_t s_join_said_at[4];
static uint32_t s_join_said_n[4];

static int join_hosting(void)
{
    uint32_t st = MEM32(GAME_SESSION);
    return MEM8(GAME_HOST_FLAG) && (st == 2u || st == 3u);
}

/* The slot of the sender on the game's connection k (-1 none); *ina = the connection's IN_ADDR. */
static int join_conn_peer(uint32_t k, uint32_t *ina)
{
    uint32_t tab = MEM32(GAME_CONNS), c;
    *ina = 0;
    if (!tab || k >= JOIN_TRACK || (int32_t)k >= conn_count())
        return -1;
    c = tab + 0x11A8u * k;
    if (!MEM32(c))
        return -1;
    *ina = MEM32(c + 0x14u);
    return peer_from_inaddr(*ina);
}

static int join_failed_id(uint32_t id)
{
    int k;
    for (k = 0; id && k < JOIN_FAILED; k++)
        if (s_join_fail[k].id == id)
            return 1;
    return 0;
}

static int join_on_hold(uint32_t ip, uint64_t t)
{
    int k;
    for (k = 0; ip && k < JOIN_HOLDS; k++)
        if (s_join_hold[k].ip == ip && t < s_join_hold[k].until)
            return 1;
    return 0;
}

/* A sender from address ip (on hold) tried again: the hold lasts JOIN_HOLD_MS from now (a replaying kit never
 * stops, so its address never comes back in one wave; it frees JOIN_HOLD_MS after its senders go quiet). */
static void join_hold_renew(uint32_t ip, uint64_t t)
{
    int k;
    for (k = 0; ip && k < JOIN_HOLDS; k++)
        if (s_join_hold[k].ip == ip && t < s_join_hold[k].until)
            s_join_hold[k].until = t + JOIN_HOLD_MS;
}

/* A failed join of peer id from address ip (network order): the id refused for the session; the address on hold
 * at JOIN_FAILS within JOIN_FAIL_MS. */
static void join_fail_add(uint32_t id, uint32_t ip, uint64_t t)
{
    int k, n = 0, slot = 0;
    if (!id && !ip)
        return;
    s_join_fail[s_join_fail_n % JOIN_FAILED].id = id;
    s_join_fail[s_join_fail_n % JOIN_FAILED].ip = ip;
    s_join_fail[s_join_fail_n % JOIN_FAILED].at = t;
    s_join_fail_n++;
    for (k = 0; ip && k < JOIN_FAILED; k++)
        if (s_join_fail[k].ip == ip && s_join_fail[k].at && t - s_join_fail[k].at < JOIN_FAIL_MS)
            n++;
    if (n < JOIN_FAILS || join_on_hold(ip, t))
        return;
    for (k = 0; k < JOIN_HOLDS; k++) {
        if (s_join_hold[k].ip == ip || t >= s_join_hold[k].until) {
            slot = k;
            break;
        }
        if (s_join_hold[k].until < s_join_hold[slot].until)
            slot = k;
    }
    s_join_hold[slot].ip = ip;
    s_join_hold[slot].until = t + JOIN_HOLD_MS;
    fprintf(stderr, "[NET] t=%.1f %d failed joins from one internet address within %u s: its new joins wait %u s "
            "(players already in the game from it stay; to-do 395)\n", run_s(), n, JOIN_FAIL_MS / 1000u,
            JOIN_HOLD_MS / 1000u);
}

/* Joins not yet answered from address ip (network order), the machine on connection except left out. */
static int join_unanswered(uint32_t ip, uint32_t except)
{
    int m, n = (int8_t)MEM8(GAME_MACHINE_N), got = 0, i;
    uint32_t e, k, st, ina;
    for (m = 0; ip && m < n && m < 15; m++) {
        e = GAME_MACHINES + 0xA50u * (uint32_t)m;
        k = MEM32(e + 0x9DCu);
        st = MEM32(e + 0x754u);
        if (MEM8(e) || k == except || (st != 0u && st != 2u) || MEM8(e + 0x75Bu))
            continue;
        i = join_conn_peer(k, &ina);
        if (i >= 0 && s_peers[i].route.sin_addr.s_addr == ip)
            got++;
    }
    return got;
}

static void join_said(int why, int pi, const char *what, int refused)
{
    uint64_t t = now_ms();
    s_join_said_n[why]++;
    if (s_join_said_at[why] && t - s_join_said_at[why] < 5000u)
        return;
    s_join_said_at[why] = t;
    fprintf(stderr, "[NET] t=%.1f peer #%d's join request %s: %s (to-do 395; %u such since the last line)\n", run_s(),
            pi, what, refused ? "refused, its machine removed" : "let through (test switch)", s_join_said_n[why]);
    s_join_said_n[why] = 0;
}

/* The JoinG apply's wrapper (recomp_manual.c; the game thread): 1 = refuse join request msg (+8 its connection,
 * +0x200 its 8-byte code); its entry is set to state 4 here. */
int net_xnet_join_request(uint32_t msg)
{
    static const char *const what[4] = {
        "carries the code of another player's join (a replay)", "comes from a player whose join failed",
        "comes from an address on hold after failed joins", "comes from an address with joins not yet answered"};
    uint32_t k, e = 0, ina, ip = 0, id = 0, lo, hi;
    uint64_t t;
    int m, n, i, why = -1, on, j;
    if (!net_system_link() || !join_hosting() || !msg)
        return 0;
    k = MEM32(msg + 8u);
    lo = MEM32(msg + 0x200u);
    hi = MEM32(msg + 0x204u);
    AcquireSRWLockExclusive(&s_lock);
    n = (int8_t)MEM8(GAME_MACHINE_N);
    for (m = 0; m < n && m < 15; m++)
        if (MEM32(GAME_MACHINES + 0xA50u * (uint32_t)m + 0x9DCu) == k) {
            e = GAME_MACHINES + 0xA50u * (uint32_t)m;
            break;
        }
    if (!e || MEM32(e + 0x754u) != 0u || MEM8(e)) {      /* a resend: the game ignores it */
        ReleaseSRWLockExclusive(&s_lock);
        return 0;
    }
    i = join_conn_peer(k, &ina);
    if (i >= 0) {
        id = s_peers[i].id;
        ip = s_peers[i].route.sin_addr.s_addr;
    }
    t = now_ms();
    if (id && join_failed_id(id))
        why = 1;
    else if (join_on_hold(ip, t))
        why = 2;
    else {
        for (j = 0; j < JOIN_CODES && j < s_join_code_n; j++)
            if (s_join_code[j].lo == lo && s_join_code[j].hi == hi && s_join_code[j].id != id) {
                why = 0;
                break;
            }
        if (why < 0 && join_unanswered(ip, k) >= JOIN_ADDR)
            why = 3;
    }
    if (why < 0) {
        for (j = 0; j < JOIN_CODES && j < s_join_code_n; j++)
            if (s_join_code[j].lo == lo && s_join_code[j].hi == hi)
                break;
        if (j >= JOIN_CODES || j >= s_join_code_n) {
            j = s_join_code_n++ % JOIN_CODES;
            s_join_code[j].lo = lo;
            s_join_code[j].hi = hi;
            s_join_code[j].id = id;
        }
        ReleaseSRWLockExclusive(&s_lock);
        return 0;
    }
    on = why == 0 ? s_code_check : s_join_check;
    join_said(why, i, what[why], on);
    if (on) {
        s_jreq_refused[why]++;
        MEM32(e + 0x754u) = 4u;
        if (why == 0 && s_join_check)
            join_fail_add(id, ip, t);
    }
    ReleaseSRWLockExclusive(&s_lock);
    return on;
}

/* conn_hold (inside net_xnet_call, s_lock held): 1 = a game datagram of slot peer waits, a failed joiner's (its
 * id, or its address on hold); a player in the game passes. */
static int join_held(int peer)
{
    static uint64_t said_at;
    uint64_t t;
    uint32_t id = s_peers[peer].id, ip = s_peers[peer].route.sin_addr.s_addr;
    if (!s_join_check || game_machine(id))
        return 0;
    t = now_ms();
    if (!join_failed_id(id) && !join_on_hold(ip, t))
        return 0;
    join_hold_renew(ip, t);
    s_join_held++;
    if (!said_at || t - said_at >= 10000u) {
        said_at = t;
        fprintf(stderr, "[NET] t=%.1f peer #%d's game data waits: %s (to-do 395)\n", run_s(), peer,
                join_failed_id(id) ? "its join failed" : "its address is on hold after failed joins");
    }
    return 1;
}

/* net_xnet_conn_tick (the game thread, s_lock held), the host in its lobby or match: joined machines watched for
 * their first answer; one with none JOIN_PROVE_MS after the host first saw it goes. */
static void join_tick(uint64_t t)
{
    int m, n = (int8_t)MEM8(GAME_MACHINE_N), k, i;
    uint32_t e, c, st, ina, id, ip, dt;
    /* the time counts while the host's game runs: a gap between two calls (the host loading a level) counts
     * 250 ms at most, so a joiner is never timed out before the host has read what it sent meanwhile */
    dt = s_join_tick_at && t > s_join_tick_at ? (uint32_t)(t - s_join_tick_at) : 0u;
    if (dt > 250u)
        dt = 250u;
    s_join_tick_at = t;
    for (k = 0; k < JOIN_TRACK; k++)
        s_join_trk[k].seen = 0;
    for (m = 0; m < n && m < 15; m++) {
        e = GAME_MACHINES + 0xA50u * (uint32_t)m;
        c = MEM32(e + 0x9DCu);
        st = MEM32(e + 0x754u);
        if (MEM8(e) || c >= JOIN_TRACK || (st != 0u && st != 2u))
            continue;
        i = join_conn_peer(c, &ina);
        if (!s_join_trk[c].used || s_join_trk[c].ina != ina) {
            memset(&s_join_trk[c], 0, sizeof s_join_trk[c]);
            s_join_trk[c].used = 1;
            s_join_trk[c].ina = ina;
            s_join_trk[c].at = t;
        }
        s_join_trk[c].seen = 1;
        if (s_join_trk[c].answered)
            continue;
        s_join_trk[c].run += dt;
        if (MEM8(e + 0x75Bu)) {
            s_join_trk[c].answered = 1;
            s_join_answered++;
            if (s_join_log || s_join_answered <= 8)
                fprintf(stderr, "[NET] t=%.1f peer #%d's machine answered %.2f s after the host saw its join (to-do "
                        "395)\n", run_s(), i, (double)(t - s_join_trk[c].at) / 1000.0);
            continue;
        }
        if (st != 2u || s_join_trk[c].run < JOIN_PROVE_MS)
            continue;
        id = i >= 0 ? s_peers[i].id : 0;
        ip = i >= 0 ? s_peers[i].route.sin_addr.s_addr : 0;
        if (!s_join_trk[c].said) {
            s_join_trk[c].said = 1;
            fprintf(stderr, "[NET] t=%.1f peer #%d (%08X): its machine sent no player state %.1f s after the host saw "
                    "its join (%.1f s of it running): %s (to-do 395)\n", run_s(), i, id,
                    (double)(t - s_join_trk[c].at) / 1000.0, (double)s_join_trk[c].run / 1000.0,
                    s_join_check ? "removed, its id refused for this session" : "left in (test switch)");
        }
        if (!s_join_check)
            continue;
        MEM32(e + 0x754u) = 4u;         /* the game removes it, as its own kick does */
        s_join_removed++;
        join_fail_add(id, ip, t);
        s_join_trk[c].used = 0;
    }
    for (k = 0; k < JOIN_TRACK; k++)
        if (!s_join_trk[k].seen)
            s_join_trk[k].used = 0;
}

/* Hosting ended: this session's codes, failures and holds go. */
static void join_reset(void)
{
    memset(s_join_code, 0, sizeof s_join_code);
    memset(s_join_fail, 0, sizeof s_join_fail);
    memset(s_join_hold, 0, sizeof s_join_hold);
    memset(s_join_trk, 0, sizeof s_join_trk);
    s_join_code_n = s_join_fail_n = 0;
    s_join_tick_at = 0;
}

/* ---- fakes kept out of the team pick (to-do 399) -----------------------------------------------------------------
 * The host's game gives each joiner's player the team with fewer players (0x002892C0: the host's own players by
 * [0x00862CC0] / [0x00862CC4], then every machine entry's players, bits 1 / 2 of +0x758, teams at +4 / +8; team 1
 * when it has no more than team 0), called for each of a joiner's players as its JoinA is filled (0x0027C810, from
 * the JoinG apply), by the accept hook and by the lobby's menus. It counts a machine that has not answered yet:
 * with 395's code check beaten (a kit that changes the join code), fakes stood in the lobby until 395's watch
 * removed them after JOIN_PROVE_MS, and their team made a real joiner's: B was put on A's team, "No Opposition",
 * until someone changed team (395 `atk_answer`). On the host (in its lobby or match, the answer check on), the
 * pick now leaves out every remote machine that has sent no player state yet (+0x75B still 0, as 395's watch
 * reads it), but the machine whose join is being taken right now (its own players already given a team count, as
 * in the game's pick). A real joiner answers within about half a second, so only two real joins within that time
 * of each other can end up on one team where the game would split them; the lobby lets players change team. */
static uint32_t s_team_cur;             /* the machine entry whose join request the host's game is taking now */

/* The JoinG apply's wrapper (recomp_manual.c; the game thread): msg = the join request being taken, 0 after it. */
void net_xnet_team_join(uint32_t msg)
{
    int m, n = (int8_t)MEM8(GAME_MACHINE_N);
    uint32_t k;
    s_team_cur = 0;
    if (!msg)
        return;
    k = MEM32(msg + 8u);
    for (m = 0; m < n && m < 15; m++)
        if (MEM32(GAME_MACHINES + 0xA50u * (uint32_t)m + 0x9DCu) == k) {
            s_team_cur = GAME_MACHINES + 0xA50u * (uint32_t)m;
            break;
        }
}

/* 0x002892C0's wrapper (recomp_manual.c; the game thread): the team for a new player, or -1 = the game's own pick. */
int net_xnet_team_pick(void)
{
    static uint64_t said_at;
    int cnt[4] = {0, 0, 0, 0}, all[4] = {0, 0, 0, 0}, m, n, left = 0, mine, game;
    uint32_t loc, e, b, t, p;
    uint64_t now;
    if (!s_join_check || !net_system_link() || !join_hosting())
        return -1;
    loc = MEM8(0x0086E980u);
    for (p = 0; p < 2; p++)
        if (loc & (1u << p)) {
            t = MEM32(p ? 0x00862CC4u : 0x00862CC0u);
            if (t < 4u) {
                cnt[t]++;
                all[t]++;
            }
        }
    n = (int8_t)MEM8(GAME_MACHINE_N);
    for (m = 0; m < n && m < 15; m++) {
        e = GAME_MACHINES + 0xA50u * (uint32_t)m;
        b = MEM8(e + 0x758u) & 3u;
        if (!b)
            continue;
        const int out = !MEM8(e) && !MEM8(e + 0x75Bu) && e != s_team_cur;
        if (out)
            left++;
        for (p = 0; p < 2; p++)
            if (b & (1u << p)) {
                t = MEM32(e + 4u + 4u * p);
                if (t >= 4u)
                    continue;
                all[t]++;
                if (!out)
                    cnt[t]++;
            }
    }
    mine = cnt[1] <= cnt[0];
    if (!left)
        return mine;
    game = all[1] <= all[0];
    s_team_left_out++;
    if (game != mine)
        s_team_changed++;
    now = now_ms();
    if (s_join_log || !said_at || now - said_at >= 5000u) {   /* under attack: ~10 picks a second */
        said_at = now;
        fprintf(stderr, "[NET] t=%.1f the team pick left out %d machine(s) that sent no player state yet: team %d "
                "(%d / %d; with them %d / %d: team %d) (to-do 399)\n", run_s(), left, mine, cnt[0], cnt[1], all[0],
                all[1], game);
    }
    return mine;
}

/* 1 = connection entry c is one the host's game accepted from a sender that is no player; *peer = the slot at
 * its IN_ADDR (-1 none). */
static int conn_stranger(uint32_t c, int *peer)
{
    int i;
    *peer = -1;
    if (!MEM32(c) || MEM32(c + 4u) || MEM32(c + 0xCu))
        return 0;
    *peer = i = peer_from_inaddr(MEM32(c + 0x14u));
    return i < 0 || !game_machine(s_peers[i].id);
}

/* The host's strangers' connections; *mine = those whose slot's route is at addr (network order). */
static int conn_strangers(uint32_t addr, int *mine)
{
    uint32_t tab = MEM32(GAME_CONNS);
    int k, n = conn_count(), i, got = 0;
    *mine = 0;
    for (k = 0; k < n; k++)
        if (conn_stranger(tab + 0x11A8u * (uint32_t)k, &i)) {
            got++;
            if (i >= 0 && s_peers[i].route.sin_addr.s_addr == addr)
                (*mine)++;
        }
    return got;
}

static void conn_switches(void)
{
    if (s_conn_check < 0) {
        const char *e = getenv("RECOMP_NET_CONN_CHECK");
        s_conn_check = !(e && *e == '0');
        if (!s_conn_check)
            fprintf(stderr, "[NET] test switch: strangers' game connections only counted (as before to-do 388)\n");
        s_conn_log = env_on("RECOMP_NET_CONN_LOG");
    }
}

/* do_recvfrom: 1 = this game-socket datagram from slot peer waits (inside net_xnet_call). */
static int conn_hold(int peer)
{
    static uint64_t said_at;
    uint64_t t;
    int open, mine;
    conn_switches();
    if (peer >= 0 && peer < MAX_PEERS && conn_hosting() && join_held(peer))
        return 1;                       /* to-do 395: a failed joiner's */
    if (peer < 0 || peer >= MAX_PEERS || !conn_hosting() || game_conn(peer) || game_machine(s_peers[peer].id))
        return 0;
    open = conn_strangers(s_peers[peer].route.sin_addr.s_addr, &mine);
    if (open < CONN_CAP || (mine < CONN_ADDR && open < CONN_MAX))
        return 0;
    t = now_ms();
    if (!said_at || t - said_at >= 10000u) {
        said_at = t;
        fprintf(stderr, "[NET] t=%.1f %d game connections of senders who are no players are open (%d from its "
                "address): peer #%d's game data %s (to-do 388)\n", run_s(), open, mine, peer,
                s_conn_check ? "waits" : "let through (test switch)");
    }
    if (!s_conn_check)
        return 0;
    s_conn_held++;
    if (!s_conn_wait_at || t - s_conn_wait_at >= CONN_WAIT_MS || mine < s_conn_wait_mine)
        s_conn_wait_mine = mine;
    s_conn_wait_at = t;
    return 1;
}

/* Connection k (an entry of the host's) goes: a machine naming it first is set to state 4 (the game removes it,
 * its connections with it, later this frame); 0x00418A60's for a bare one (1 = the caller closes it); -1 = the
 * game's own (a machine's second connection, or already going). */
static int conn_drop(uint32_t k)
{
    int m, n = (int8_t)MEM8(GAME_MACHINE_N);
    for (m = 0; m < n && m < 15; m++) {
        uint32_t e = GAME_MACHINES + 0xA50u * (uint32_t)m;
        if (MEM32(e + 0x9E0u) == k)
            return -1;
        if (MEM32(e + 0x9DCu) == k) {
            if (MEM32(e + 0x754u) == 4u)
                return -1;
            MEM32(e + 0x754u) = 4u;
            return 0;
        }
    }
    return 1;
}

/* net_xnet_conn_tick: connection k (slot peer) has had its time: it goes. 1 = gone or going. */
static int conn_go(int k, int peer, uint64_t age, const char *why, int *close, int most, int *out)
{
    int r = conn_drop((uint32_t)k);
    if (r < 0 || (r > 0 && *out >= most))
        return 0;
    if (r > 0)
        close[(*out)++] = k;
    s_conns[k].open = 0;
    s_conn_closed++;
    if (peer_line_ok())
        fprintf(stderr, "[NET] t=%.1f game connection #%d (peer #%d): no player %.1f s after it opened%s: %s (to-do "
                "388)\n", run_s(), k, peer, (double)age / 1000.0, why, r > 0 ? "closed" : "its machine removed");
    return 1;
}

/* Each call of the game's receive drain (the game thread, before it reads): the host's strangers' connections
 * that have had their time go; the bare ones' numbers into close[] for the caller (at most most). */
int net_xnet_conn_tick(int *close, int most)
{
    static int said_players, cap_said;
    uint32_t tab, c;
    uint64_t t, age;
    int k, n, i, left = 0, early = -1, early_peer = -1, early_n = 0, out = 0, waiting, held;
    if (!net_system_link())
        return 0;
    AcquireSRWLockExclusive(&s_lock);
    conn_switches();
    t = now_ms();
    if (!conn_hosting()) {
        memset(s_conns, 0, sizeof s_conns);
        s_conn_wait_at = 0;
        cap_said = 0;
        join_reset();                   /* to-do 395 */
        ReleaseSRWLockExclusive(&s_lock);
        return 0;
    }
    join_tick(t);                       /* to-do 395 */
    tab = MEM32(GAME_CONNS);
    n = conn_count();
    waiting = s_conn_wait_at && t - s_conn_wait_at < CONN_WAIT_MS;
    for (k = 0; k < n; k++) {
        c = tab + 0x11A8u * (uint32_t)k;
        if (!MEM32(c)) {
            s_conns[k].open = 0;
            continue;
        }
        if (!s_conns[k].open || s_conns[k].ina != MEM32(c + 0x14u)) {
            s_conns[k].open = 1;
            s_conns[k].player = 0;
            s_conns[k].ina = MEM32(c + 0x14u);
            s_conns[k].since = t;
        }
        if (!conn_stranger(c, &i)) {
            if (!s_conns[k].player && !MEM32(c + 4u) && !MEM32(c + 0xCu)) {
                s_conns[k].player = 1;
                if (s_conn_log || said_players < 8) {
                    said_players++;
                    fprintf(stderr, "[NET] t=%.1f game connection #%d (peer #%d): a player %.2f s after it opened "
                            "(to-do 388)\n", run_s(), k, i, (double)(t - s_conns[k].since) / 1000.0);
                }
            }
            continue;
        }
        if (s_conns[k].player) {        /* a player no more (its machine going): its own time from now */
            s_conns[k].player = 0;
            s_conns[k].since = t;
        }
        age = t - s_conns[k].since;
        if (s_conn_check && age >= CONN_CLOSE_MS && conn_go(k, i, age, "", close, most, &out))
            continue;
        left++;
        if (!s_conn_check || !waiting || age < CONN_EARLY_MS)
            continue;
        held = CONN_MAX + 1;            /* its slot gone: the first to go */
        if (i >= 0)
            conn_strangers(s_peers[i].route.sin_addr.s_addr, &held);
        if (held > s_conn_wait_mine
            && (early < 0 || held > early_n || (held == early_n && s_conns[k].since < s_conns[early].since))) {
            early = k;
            early_peer = i;
            early_n = held;
        }
    }
    if (early >= 0 && left >= CONN_CAP
        && conn_go(early, early_peer, t - s_conns[early].since, ", a sender from an address holding fewer waits",
                   close, most, &out))
        left--;
    if (left >= CONN_CAP && !cap_said) {
        cap_said = 1;
        fprintf(stderr, "[NET] t=%.1f the host holds %d game connections of senders who are no players: new senders "
                "from an address holding %d of them wait (from any address at %d; to-do 388)\n", run_s(), left,
                CONN_ADDR, CONN_MAX);
    } else if (left < CONN_CAP / 2) {
        cap_said = 0;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return out;
}

/* To-do 384: the game's machine table (its players' ids) as one number; a change sends the host's table at once
 * (a new player is listed only once the game has it, send_table). The game thread. */
static uint32_t machines_sig(void)
{
    uint32_t st = MEM32(GAME_SESSION), off = s_mach_xn >= 0 ? (uint32_t)s_mach_xn : 0x4Bu, e, h = 2166136261u;
    int k, n = (int8_t)MEM8(GAME_MACHINE_N);
    if (st != 2u && st != 3u)
        return 0;
    for (k = 0; k < n && k < 32; k++) {
        e = GAME_MACHINES + 0xA50u * (uint32_t)k + off;
        if (MEM8(e) == 0x02u && MEM8(e + 1u) == 0x4Bu)
            h = (h ^ mach_id_at(e)) * 16777619u;
    }
    return h;
}

/* The session's host as this copy knows it (s_id = this copy; 0 = none yet), and how it is known. */
static uint32_t host_id(const char **how)
{
    uint32_t id;
    int k;
    if (s_hosting) {
        *how = "this copy hosts";
        return s_id;
    }
    if ((id = game_host_id()) != 0) {
        *how = "the game's host";
        return id;
    }
    if (s_have_join && s_join_host) {
        *how = "the address joined";
        return s_join_host;
    }
    if (s_host_pin && find_peer(s_host_pin) < 0)
        s_host_pin = 0;
    for (k = 0; k < MAX_PEERS && !s_host_pin; k++) {
        const Peer *q = &s_peers[k];
        if (q->used && q->id != s_id && q->says_host && q->hello_ok && q->in_session && !q->refused)
            s_host_pin = q->id;
    }
    *how = "the first in the session that said it hosts";
    return s_host_pin;
}

static const char *order_name(int kind)
{
    return kind == KIND_TABLE ? "peer table" : kind == KIND_BOTS ? "bots"
           : kind == KIND_LEAVE ? "leave" : kind == KIND_RULES ? "rules" : kind == KIND_DROP ? "drop"
           : kind == KIND_AWARDS ? "match awards" : kind == KIND_VOTE ? "vote" : "order";
}

/* 1 = peer pi is the host, so its order of this kind is taken. Else dropped; counted and logged once per
 * peer and kind when a host is known (before that only the host's own rules, sent to every peer with a
 * hello from the Join list on, land here: dropped quietly, as the aim assist ignored them then). */
static int host_order_ok(int pi, int kind)
{
    Peer *p = &s_peers[pi];
    const char *how = "";
    uint32_t h;
    uint16_t bit = (uint16_t)(1u << (kind - KIND_TABLE));
    if (s_any_host)
        return 1;
    if (!p->key_src)
        return 0;                       /* to-do 382: no key, no proof (the host's rules before its answer came) */
    h = host_id(&how);
    if (h != s_host_said) {
        s_host_said = h;
        if (h && h != s_id)
            fprintf(stderr, "[NET] t=%.1f the host: peer #%d (%s)\n", run_s(), find_peer(h), how);
    }
    if (h && h != s_id && p->id == h)
        return 1;
    if (!h)
        return 0;                       /* no host known yet: the host's own rules before the join */
    s_drop_order++;
    if (!(p->said_order & bit)) {       /* (kinds 5-20: 16 bits) */
        p->said_order |= bit;
        if (!peer_line_ok())            /* to-do 383: recycled slots of made-up senders said it again and again */
            ;
        else if (h == s_id)
            fprintf(stderr, "[NET] t=%.1f peer #%d sent the host's %s, but this copy hosts: dropped\n",
                    run_s(), pi, order_name(kind));
        else
            fprintf(stderr, "[NET] t=%.1f peer #%d sent the host's %s, but the host is peer #%d (%s): "
                    "dropped\n", run_s(), pi, order_name(kind), find_peer(h), how);
    }
    return 0;
}

/* To-do 385: the players put out go with this copy's session (the game's session state outside lobby, match and
 * leaving: a new Create or join starts clean); their slots may greet this copy again. */
static void out_tick(void)
{
    uint32_t st;
    int k, i;
    if (!s_nout)
        return;
    for (k = 0; k < s_nout;) {          /* to-do 430: voted out, and the time is over: he may come back */
        if (!s_out[k].until || now_ms() < s_out[k].until) {
            k++;
            continue;
        }
        if ((i = find_peer(s_out[k].id)) >= 0) {
            s_peers[i].refused = 0;
            s_peers[i].hello_ok = 0;
            s_peers[i].hello_at = 0;
        }
        fprintf(stderr, "[NET] t=%.1f a player voted out may come back (to-do 430)\n", run_s());
        s_nout--;
        memmove(&s_out[k], &s_out[k + 1], sizeof s_out[0] * (size_t)(s_nout - k));
        memset(&s_out[s_nout], 0, sizeof s_out[0]);
    }
    st = MEM32(GAME_SESSION);
    if (st == 2u || st == 3u || st == 4u)
        return;
    for (k = 0; k < s_nout; k++)
        if ((i = find_peer(s_out[k].id)) >= 0) {
            s_peers[i].refused = 0;
            s_peers[i].hello_ok = 0;
            s_peers[i].hello_at = 0;
        }
    fprintf(stderr, "[NET] t=%.1f the session ended: %d player(s) put out forgotten (to-do 385)\n", run_s(), s_nout);
    s_nout = 0;
    memset(s_out, 0, sizeof s_out);
}

/* ---- search replies: fake games kept out of the Join list (to-do 387) ------------------------------------
 * A searching copy's game lists every host's reply (SysFindR, type 38, 107 bytes on the broadcast socket) whose
 * echoed nonce is its search's while it is in no session (0x00288C20 fills the Join list's rows [0x00863D40], 12 of
 * 0x68; the same host name and key refresh a row, which stays 12-15 s after its last reply). Anyone who hears the
 * search (the same network, or the host searched by address) could fill the list: to-do 383's kit showed "Unknown
 * level / Unknown Gametype / Players 23/5". The game reads a reply (0x00288B40) with its bit reader 0x0041DFA0, the
 * lowest bit first: type 8, the nonce 2 x 32 (bytes 1-4 = [0x00863D3C], 5-8 = [0x00863D38]), the session id 8
 * bytes, the key 16, the host's XNADDR 36 (byte 33), the level number 32 (byte 69: a level record's id, [0x00776F24]
 * + 0x28 each, [0x00777EC0] of them), 29 unused bits, the game type 3 (bit 613; the host's sender 0x002887B0 sends
 * 0 or 1), players 5, Max# Players 5, the host name 28 bytes (bit 626) = 850 bits. Now a reply reaches the game only
 * - when it is for this copy's search (the game's own test, first: nothing below for anything else);
 * - when it makes sense: a level the game has, a game type it names, 1-16 places and players no more than that, a
 *   host name of printable characters (bytes 0x80+ allowed) ending within its 28 bytes, and the host's XNADDR its
 *   sender's own (02 4B <its id>: a joiner goes where that points);
 * - from a sender that answered our hello (its address is real: it heard our nonce there). Until then its reply
 *   waits (the last one, REPLY_HOLD_MS) and our hello goes out; its answer lets the reply through (on_answer), so a
 *   game shows a round trip later. A searching copy gets a host's hello, never sent one, so every host's first reply
 *   waits once. An answered sender's id from another address is not it (anyone can send with an id);
 * - at most one listed game from each address (IPv4, any port), and a listed game stays its first sender's: the
 *   same host name and key from another sender would move the row (its XNADDR) to it. A host that ends its game and
 *   makes a new one shows the new one when the old row goes (12-15 s; the game keeps no way to say "gone").
 * Not stoppable: a believable game from one address that answers hellos (as the original System Link: anyone on
 * the network; joining it fails after 12.5 s). Over the internet a copy searches only the address it was given and a
 * stranger never hears its nonce. RECOMP_NET_REPLY_CHECK=0: every reply reaches the game (as before 387). */
#define REPLY_HOLD_MS   3000u           /* a held reply goes on if its sender answers within this */
#define FIND_NONCE      0x00863D38u     /* the search's 8 bytes: a reply echoes +4 in its bytes 1-4, +0 in 5-8 */
#define FOUND_ROWS      0x00863D40u     /* the Join list: +0xC the host name (0 = a free row), +0x34 the key */
#define FOUND_ROW       0x68u
#define FOUND_N         12
#define MAP_RECORDS     0x00776F24u     /* the multiplayer levels, 0x28 each: +0 the level number */
#define MAP_RECORD      0x28u
#define MAP_COUNT       0x00777EC0u
#define LISTED_GRACE_MS 1500u           /* a passed reply's row: the game makes it at its next network update */

typedef struct {
    int      used;
    uint8_t  key[16];
    char     name[28];
    uint32_t ip;                        /* network order: the address that listed it */
    uint32_t id;                        /* its sender */
    uint64_t at;                        /* its last reply passed */
} Listed;
static Listed s_listed[FOUND_N];

/* n bits from bit pos of a reply, the lowest first (the game's reader 0x0041DFA0). */
static uint32_t reply_bits(const uint8_t *b, int pos, int n)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < n; i++, pos++)
        v |= (uint32_t)((b[pos >> 3] >> (pos & 7)) & 1u) << i;
    return v;
}

static void reply_name(const uint8_t *b, char *name)
{
    int k;
    for (k = 0; k < 28; k++)
        name[k] = (char)reply_bits(b, 626 + 8 * k, 8);
}

/* NULL = a reply a real host sends; else what no game makes (for the log). */
static const char *reply_odd(const uint8_t *b, uint32_t id)
{
    static int said_levels;
    uint32_t level = reply_bits(b, 552, 32), type = reply_bits(b, 613, 3);
    uint32_t players = reply_bits(b, 616, 5), most = reply_bits(b, 621, 5);
    int32_t n = (int32_t)MEM32(MAP_COUNT);
    int k, len;
    char name[28];
    if (n > 0 && n <= 100) {
        for (k = 0; k < n && MEM32(MAP_RECORDS + MAP_RECORD * (uint32_t)k) != level; k++)
            ;
        if (k == n && !cmap_map_known(level))      /* (to-do 444: a custom map this copy has too) */
            return "a level this game does not have";
    } else if (!said_levels++) {
        fprintf(stderr, "[NET] t=%.1f the game's level table holds %d: search replies' levels go unchecked\n", run_s(),
                (int)n);
    }
    if (type > 1u)
        return "a game type the game does not name";
    if (most < 1u || most > 16u || players > most)
        return "player counts no game has";
    reply_name(b, name);
    for (len = 0; len < 28 && name[len]; len++)
        if ((uint8_t)name[len] < 0x20u || (uint8_t)name[len] == 0x7Fu)
            return "a host name with control characters";
    if (len == 0)
        return "no host name";
    if (len == 28)
        return "a host name without its end";
    if (b[33 + 10] != 0x02u || b[33 + 11] != 0x4Bu || xnaddr_id(b + 33) != id)
        return "a host address that is not its sender's";
    return NULL;
}

/* A line for each kind of drop, at most one per kind every 10 s (the counts: summary). */
static void reply_said(int pi, int kind, const char *what, const char *why)
{
    static uint64_t at[6];
    uint64_t t = now_ms();
    if (at[kind] && t - at[kind] < 10000u)
        return;
    at[kind] = t;
    fprintf(stderr, "[NET] t=%.1f peer #%d: a search reply %s%s: dropped (to-do 387)\n", run_s(), pi, what,
            why ? why : "");
}

/* 1 = a row of the Join list holds this game (the game's own test: the same host name and key). */
static int listed_row(const uint8_t *key, const char *name)
{
    int k;
    for (k = 0; k < FOUND_N; k++) {
        uint32_t r = FOUND_ROWS + FOUND_ROW * (uint32_t)k;
        if (MEM8(r + 0xCu) && !memcmp((const uint8_t *)XBOX_PTR(r + 0x34u), key, 16)
            && !strncmp((const char *)XBOX_PTR(r + 0xCu), name, 28))
            return 1;
    }
    return 0;
}

/* drain (and reply_release): 1 = this search reply (REPLY_LEN bytes from peer pi at from) goes to the game. */
static int reply_pass(int pi, const struct sockaddr_in *from, uint16_t sport, const uint8_t *b, uint64_t t)
{
    Peer *p = &s_peers[pi];
    const char *odd;
    uint8_t key[16];
    char name[28];
    int k, me = -1, free_k = -1;
    if (MEM32(GAME_SESSION) != 0u || reply_bits(b, 8, 32) != MEM32(FIND_NONCE + 4u)
        || reply_bits(b, 40, 32) != MEM32(FIND_NONCE)) {
        s_rep_stale++;                  /* the game's own test (0x00288C20): not searching, or another search's */
        return 0;
    }
    if ((odd = reply_odd(b, p->id)) != NULL) {
        s_rep_odd++;
        reply_said(pi, 0, "with ", odd);
        return 0;
    }
    if (!p->answered) {
        memcpy(p->rep, b, REPLY_LEN);
        p->rep_held = 1;
        p->rep_sport = sport;
        p->rep_at = t;
        p->rep_from = *from;
        s_rep_held++;
        /* (a keyed peer's id from another address brings no hello there: drain's rule for searches) */
        if ((!p->key_src || (p->route_src == 3 && same_addr(from, &p->route)))
            && (!p->hello_at || t - p->hello_at >= HELLO_EVERY))
            send_hello(p, from);
        return 0;
    }
    if (!p->have_route || p->route.sin_addr.s_addr != from->sin_addr.s_addr) {
        s_rep_away++;
        reply_said(pi, 1, "with its id from another address than the one that answered our hello", NULL);
        return 0;
    }
    memcpy(key, b + 17, 16);
    reply_name(b, name);
    for (k = 0; k < FOUND_N; k++) {
        Listed *l = &s_listed[k];
        int same;
        if (l->used && t - l->at > LISTED_GRACE_MS && !listed_row(l->key, l->name))
            l->used = 0;                /* its row went (the list closed, or the game let it go) */
        if (!l->used) {
            if (free_k < 0)
                free_k = k;
            continue;
        }
        same = !memcmp(l->key, key, 16) && !strncmp(l->name, name, 28);
        if (same && l->id != p->id) {
            s_rep_moved++;
            reply_said(pi, 2, "for a game another sender listed", NULL);
            return 0;
        }
        if (!same && l->ip == from->sin_addr.s_addr) {
            s_rep_second++;
            reply_said(pi, 3, "for a second game from one address (the first is listed)", NULL);
            return 0;
        }
        if (same)
            me = k;
    }
    if (me < 0 && free_k >= 0) {        /* (none free: the game's 12 rows are full too) */
        me = free_k;
        s_listed[me].used = 1;
        memcpy(s_listed[me].key, key, 16);
        memcpy(s_listed[me].name, name, 28);
        s_listed[me].id = p->id;
        if (peer_line_ok())
            fprintf(stderr, "[NET] t=%.1f peer #%d: its game goes to the Join list (to-do 387)\n", run_s(), pi);
    }
    if (me >= 0) {
        s_listed[me].ip = from->sin_addr.s_addr;
        s_listed[me].at = t;
    }
    s_rep_passed++;
    return 1;
}

/* on_answer: peer pi answered our hello; its held search reply goes on (checked again). */
static void reply_release(int pi)
{
    Peer *p = &s_peers[pi];
    uint64_t t = now_ms();
    if (!p->rep_held)
        return;
    p->rep_held = 0;
    if (t - p->rep_at <= REPLY_HOLD_MS && reply_pass(pi, &p->rep_from, p->rep_sport, p->rep, t))
        deliver_now(pi, p->rep_sport, 1001, p->rep, REPLY_LEN);
}

static void host_told(int pi, uint32_t extra);   /* to-do 467 */

static void drain(void)
{
    uint8_t buf[2048];
    for (;;) {
        struct sockaddr_in from;
        int fl = sizeof from, n, pi, kind, plen, tagged, proof;
        uint16_t sport, dport;
        uint32_t id, extra;
        const uint8_t *pay, *tagp;
        uint64_t t;
        Peer *p;

        if (s_udp == INVALID_SOCKET)
            return;
        n = recvfrom(s_udp, (char *)buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
        if (n < 0) {
            int e = WSAGetLastError();
            if (e == WSAECONNRESET || e == WSAEMSGSIZE)
                continue;
            return;                     /* WSAEWOULDBLOCK: nothing more */
        }
        if (s_cut) {                    /* MP-6 test cut */
            s_imp_cut_in++;
            s_cut_in_all++;
            continue;
        }
        if (!rate_ok(&from)) {
            s_drop_rate++;
            continue;
        }
        if (guess_locked(from.sin_addr.s_addr, now_ms())) {
            s_drop_locked++;            /* to-do 381: too many wrong room codes lately */
            continue;
        }
        if (s_gstun_state && gstun_answer(buf, n, &from))
            continue;                   /* the reply code's STUN answer */
        if (n < HDR_SIZE || buf[0] != 'C' || buf[1] != 'K') {
            s_drop_bad++;
            continue;
        }
        if (buf[2] != NET_VERSION) {
            if (!s_badver++)
                fprintf(stderr, "[NET] t=%.1f a datagram of protocol version %u dropped "
                        "(another build of the game; this one speaks %u)\n", run_s(),
                        buf[2], NET_VERSION);
            continue;
        }
        kind = buf[3] & 0x7F;
        tagged = (buf[3] & KIND_TAGGED) != 0;
        sport = (uint16_t)(buf[4] | buf[5] << 8);
        dport = (uint16_t)(buf[6] | buf[7] << 8);
        id = (uint32_t)buf[8] | (uint32_t)buf[9] << 8 | (uint32_t)buf[10] << 16
             | (uint32_t)buf[11] << 24;
        extra = (uint32_t)buf[12] | (uint32_t)buf[13] << 8 | (uint32_t)buf[14] << 16
                | (uint32_t)buf[15] << 24;
        /* to-do 382: the payload ends before the tag(s); a relay request carries two (the receiver's, ours) */
        pay = buf + HDR_SIZE;
        plen = n - HDR_SIZE - (!tagged ? 0 : kind == KIND_RELAY && extra != s_id ? 2 : 1) * TAG_SIZE;
        if (kind > KIND_LAST || !id || plen < 0 || plen > MAX_GAME_BYTES || (tagged && kind == KIND_BCAST)) {
            s_drop_bad++;
            continue;
        }
        if (kind == KIND_PING || kind == KIND_PONG) {   /* to-do 367: a Servers page's ping (before any peer) */
            if (kind == KIND_PING && !tagged)
                ping_answer(&from, extra, pay, plen);
            continue;
        }
        if (id == s_id)
            continue;                   /* our own search back from the network */
        if (s_nout) {                   /* to-do 385: players put out for the session, and (the host) their address */
            int k;
            if ((k = out_find_id(id)) >= 0) {
                /* (to-do 430: one just voted out is still watched: his game data goes on to watch_game_data) */
                if (!s_out[k].until || watch_find(id) < 0 || (kind != KIND_DATA && kind != KIND_RELAY)) {
                    if (s_out[k].until)
                        out_turn_away(k, id, &from, kind);
                    else
                        s_drop_out++;
                    continue;
                }
            }
            if (s_hosting && (k = out_find_ip(from.sin_addr.s_addr)) >= 0 && !game_machine(id)
                && (watch_find(id) < 0 || (kind != KIND_DATA && kind != KIND_RELAY))) {
                out_refuse_new(k, id, &from, kind);
                continue;
            }
        }
        t = now_ms();
        if (kind == KIND_BCAST) {
            if (dport != 1001) {        /* only the game's broadcast socket */
                s_drop_bad++;
                continue;
            }
            if (seen_before(id, extra)) {
                s_drop_dup++;           /* the same search by loopback, LAN and unicast */
                continue;
            }
        }
        if (kind == KIND_RELAY && extra == s_id) {
            relayed_in(&from, buf, n, id, sport, dport);
            continue;
        }
        /* To-do 382, the proof: before anything else (the route, "heard", the kinds below). A keyed peer's datagram
         * must carry its tag; a search carries none (and moves no keyed peer's route below). */
        pi = find_peer(id);
        proof = 0;
        tagp = NULL;
        if (pi >= 0 && s_peers[pi].key_src && kind != KIND_BCAST) {
            if (tagged && tag_ok(&s_peers[pi], buf, n - TAG_SIZE)) {
                n -= TAG_SIZE;          /* ours checked; a relay request keeps the receiver's (relay_forward) */
                proof = 1;
                s_peers[pi].proven = 1;
            } else if (!((kind == KIND_HELLO || kind == KIND_ANSWER)
                         && hello_may_rekey(&s_peers[pi], &from, pay, plen, t))) {
                tag_dropped(pi, kind, tagged);
                continue;
            }                           /* else a first contact again: another key's tag is not ours to check */
        } else if (tagged && kind == KIND_RELAY) {
            s_drop_tag++;               /* no key with its sender: a relay forwards only proven senders */
            continue;
        } else if (tagged) {
            tagp = pay + plen;          /* a key this copy has not got yet: kept with held game data */
        }
        /* To-do 385: game data from a player whose machine the host dropped; only with its proof (a player is keyed),
         * so nobody else can get a player who left as asked put out with its id */
        if (proof && (kind == KIND_DATA || (kind == KIND_RELAY && extra != s_id)) && s_hosting
            && watch_game_data(id, t))
            continue;
        if (pi < 0)
            pi = add_peer_from(id, "first datagram", &from);
        if (pi < 0)
            continue;
        p = &s_peers[pi];
        if (kind == KIND_BCAST && p->key_src) {
            /* to-do 382: a search proves nothing: it keeps a route heard from that address alive, no more */
            if (p->route_src == 3 && same_addr(&from, &p->route))
                p->last_heard = t;
        } else {
            heard_from(pi, &from, t);
        }
        if (s_have_join && !s_join_host && from.sin_addr.s_addr == s_join.sin_addr.s_addr
            && from.sin_port == s_join.sin_port) {
            s_join_host = id;           /* to-do 66: the code box's host answered */
            fprintf(stderr, "[NET] t=%.1f the address joined answered: peer #%d\n", run_s(), pi);
        }
        switch (kind) {
        case KIND_HELLO:
            on_hello(pi, pay, plen, &from, extra);
            continue;
        case KIND_ANSWER:
            on_answer(pi, pay, plen, &from, extra);
            continue;
        case KIND_REFUSE:
            on_refuse(pi, pay, plen);
            continue;
        case KIND_TABLE:
            if (!host_order_ok(pi, kind)) {
                /* to-do 380: only the host's */
            }
            else if (p->hello_ok && p->in_session)
                apply_table(pay, plen, pi);
            else
                s_drop_bad++;
            break;
        case KIND_RELAY:
            if (proof)                  /* to-do 382: our tag checked (drain), the receiver's still on it */
                relay_forward(pi, buf, n, extra);
            else
                s_drop_tag++;
            break;
        case KIND_BCAST:
            note_searcher(id, &from);
            break;
        case KIND_KEEP:
            if (proof) {
                host_told(pi, extra);   /* to-do 467 */
                will_told(pi, extra);   /* to-do 536 */
            }
            break;
        case KIND_LEAVE:                /* to-do 362: the host puts this copy out (Max# Players lowered) */
            if (!host_order_ok(pi, kind)) {
                /* to-do 380: only the host's */
            }
            else if (!game_machine(p->id)) {
                /* To-do 385: only while this copy is in that host's lobby or match. The host asks again every 250 ms
                 * (now for 5 s after the drop: the watch); asks that came after this copy left were kept and put it
                 * out of the next lobby it joined (seen: k385_honest2, an ask 0.3 s after it left) */
            }
            else if (p->hello_ok && p->in_session && !p->refused && plen >= 1) {
                static int said_ignored;
                if (s_ignore_leave) {   /* to-do 385's test: as a modified copy */
                    if (!said_ignored++)
                        fprintf(stderr, "[NET] t=%.1f peer #%d asks this copy to leave (reason %u): ignored "
                                "(RECOMP_NET_IGNORE_LEAVE)\n", run_s(), pi, pay[0]);
                } else {
                    if (!s_leave_reason)
                        fprintf(stderr, "[NET] t=%.1f peer #%d asks this copy to leave (reason %u)\n", run_s(), pi,
                                pay[0]);
                    s_leave_reason = pay[0] ? pay[0] : 1;
                }
            } else
                s_drop_bad++;
            continue;
        case KIND_DROP:                 /* to-do 385: the host put a player out for the session */
            if (!host_order_ok(pi, kind)) {
                /* to-do 380: only the host's */
            }
            else if (p->hello_ok && p->in_session && !p->refused && plen >= 6 && pay[0] == 1u) {
                uint32_t who = (uint32_t)pay[1] | (uint32_t)pay[2] << 8 | (uint32_t)pay[3] << 16
                               | (uint32_t)pay[4] << 24;
                if (who && who != s_id && who != p->id && out_find_id(who) < 0) {
                    int wi = find_peer(who);
                    out_add(who, 0, 0);
                    if (wi >= 0)
                        out_peer(wi);
                    fprintf(stderr, "[NET] t=%.1f the host (peer #%d) put peer #%d out for this session: nothing "
                            "to or from it now (to-do 385)\n", run_s(), pi, wi);
                }
            } else
                s_drop_bad++;
            continue;
        case KIND_RULES:                /* to-do 378: the host's settings (a joiner) */
            if (!host_order_ok(pi, kind)) {
                /* to-do 380: only the host's (this copy hosting: nobody's) */
            }
            else if (p->hello_ok && !p->refused && plen >= 2 && pay[0] == 1u) {
                if (!s_hosting)         /* a host gets here only with RECOMP_NET_ANY_HOST */
                {
                    aim_assist_rules_heard(pay[1] & 1u);
                    net_rules_heard(pay[1]);        /* to-do 404 / 405: Allow MP Unlocks, Debug */
                    if (plen >= 4)                  /* to-do 427: the game mode and Kill Limit (older hosts: none) */
                        gm_rules_heard(pay[2], pay[3]);
                    if (plen > 4)                   /* to-do 427: the match's state */
                        gm_rules_heard_ext(pay + 4, plen - 4);
                }
            } else
                s_drop_bad++;
            continue;
        case KIND_VOTE:                 /* to-do 430: to the host a player's ask or vote, from it how the vote stands */
            if (s_hosting) {
                if (proof && p->hello_ok && !p->refused && game_machine(id))
                    votes_ask_heard(id, pay, plen);     /* the voter is the sender, never what the message says */
                else
                    s_drop_bad++;
            } else if (!host_order_ok(pi, kind)) {
                /* to-do 380: only the host's */
            } else if (p->hello_ok && p->in_session && !p->refused)
                votes_state_heard(id, pay, plen);
            else
                s_drop_bad++;
            continue;
        case KIND_AWARDS:               /* to-do 510: the host's match awards */
            if (!host_order_ok(pi, kind)) {
                /* to-do 380: only the host's */
            }
            else if (p->hello_ok && p->in_session && !p->refused) {
                if (!s_hosting)
                    match_awards_heard(pay, plen);
            } else
                s_drop_bad++;
            continue;
        case KIND_BOTS:                 /* online bots: kept for the game thread's next frame */
            if (!host_order_ok(pi, kind)) {
                /* to-do 380: only the host's */
            }
            else if (p->hello_ok && p->in_session && !p->refused)
                net_bots_on_datagram(id, pay, plen);
            else
                s_drop_bad++;
            continue;
        default:
            break;
        }
        if ((kind == KIND_DATA || kind == KIND_BCAST) && pw_owed(p)) {
            fprintf(stderr, "[NET] t=%.1f peer #%d: known from before the password: asked for it\n", run_s(), pi);
            p->hello_ok = p->vouched = 0;
            p->hello_at = 0;
            p->pw_gen = s_pw_gen;       /* (asked once: from here its hello decides) */
        }
        /* (to-do 382: a keyed peer's search from another address, which anyone can send with its id, brings no
         * hello there) */
        if (!p->hello_ok && !p->refused && (proof || !p->key_src)
            && (!p->hello_at || t - p->hello_at >= HELLO_EVERY))
            send_hello(p, &from);
        if (kind != KIND_DATA && kind != KIND_BCAST)
            continue;
        if (p->refused) {
            s_drop_bad++;
            continue;
        }
        /* To-do 367: a game with a password answers no search before the searcher's hello passed (it has the
         * password): else the game showed in the joiner's list and the refusal came only at the join, with the
         * page's "Wrong password" hidden under the row (seen 2026-12-05, _work\sb\run1). The searcher repeats
         * its search every 2 s, so the right password lists the game a moment after the hello. */
        if (kind == KIND_BCAST && s_hosting && s_host_pw[0] && !p->hello_ok && !p->vouched)
            continue;
        /* To-do 382: until its key; to-do 467 (find 4): and until its hello passed (or the host's table vouches for
         * it). A hello refused for its password leaves a key behind (on_hello), and a lock-out's end clears
         * `refused`: its game data then reached the host's game, password or not. */
        if (kind == KIND_DATA && (!p->key_src || !(p->hello_ok || p->vouched))) {
            pend_add(p, sport, dport, pay, plen, buf, proof ? pay + plen : tagp);
            continue;
        }
        if (s_find_check && kind == KIND_BCAST && is_reply(dport, pay, plen)) {
            if (reply_pass(pi, &from, sport, pay, t))           /* to-do 387 */
                deliver_now(pi, sport, dport, pay, plen);
            continue;
        }
        deliver(pi, sport, dport, pay, plen);
    }
}

/* To-do 467 (find 8; 1.0.0 has it too): "this one hosts" was said in a hello alone, and two copies that both sat on
 * the Join page have greeted each other already, when neither hosted. The one that then hosted never said so: the
 * other joined it and dropped its orders ("a player who is not the host"), and the game gave up after 8 s. Now a
 * copy that starts to host says it at once to everyone it knows, and every KEEP_MS while they are not in its game
 * (one lost datagram changes nothing); one that stops says that too, three times, or the next host of the same
 * network would meet the old one's word at its joiners. In a keepalive, not a new hello: a hello is checked for the
 * room code again, and a copy in another room would refuse this one, or count its key as a wrong code. Only to a
 * peer that answered our hello or proved its key (to-do 383: never to an address somebody made up). */
#define KEEP_SAYS_HOST  2u              /* the keepalive's extra: bit 0 = this copy hosts */
#define HOST_TELL_N     3

static void host_tell_all(void)
{
    int i;
    for (i = 0; i < MAX_PEERS; i++) {
        s_peers[i].host_told_at = 0;
        s_peers[i].host_tell = HOST_TELL_N;
    }
}

static void host_tell_tick(Peer *q, uint64_t t)
{
    if (q->route_src != 3 || !q->hello_ok || !(q->answered || q->proven) || t - q->last_heard >= KEEP_FOR_MS
        || (q->host_told_at && t - q->host_told_at < KEEP_MS))
        return;
    if (s_hosting ? game_machine(q->id) : !q->host_tell)
        return;
    send_raw(q, &q->route, 0, 0, KIND_KEEP, KEEP_SAYS_HOST | (s_hosting ? 1u : 0u), NULL, 0);
    q->host_told_at = q->last_sent = t;
    if (!s_hosting)
        q->host_tell--;
}

static void host_told(int pi, uint32_t extra)
{
    Peer *p = &s_peers[pi];
    const int on = (int)(extra & 1u);
    if (!p->hello_ok || !(extra & KEEP_SAYS_HOST) || p->says_host == on)
        return;
    p->says_host = on;
    if (peer_line_ok())
        fprintf(stderr, "[NET] t=%.1f peer #%d says it %s (to-do 467)\n", run_s(), pi,
                on ? "hosts now" : "no longer hosts");
}

/* Every thunk call: punching rounds, relay decisions, keepalives, hello
 * retries, held data that waited too long. */
static volatile LONG s_rules_now;       /* to-do 523: asked for by the game thread */

void net_xnet_rules_now(void)
{
    InterlockedExchange(&s_rules_now, 1);
}

static void peer_tick(void)
{
    static uint64_t rules_at, awards_at;
    uint64_t t = now_ms();
    int i, k;
    if (s_udp == INVALID_SOCKET)
        return;
    out_tick();                         /* to-do 385 */
    watch_tick(t);
    reply_tick(t);
    will_tick(t);                       /* to-do 536 */
    /* To-do 378: the host's own settings to every peer it has a hello with, every RULES_MS. */
    if (s_hosting && (t - rules_at >= RULES_MS || s_rules_now)) {
        uint8_t r[4 + GM_RULES_EXT_MAX] = { 1u, (uint8_t)((aim_assist_host_allows() ? 1u : 0u) | net_rules_flags()), 0u, 0u };
        int rn = 4;
        gm_rules_fill(&r[2], &r[3]);    /* to-do 427: the game mode and Free for All's Kill Limit (older copies read 2) */
        rn += gm_rules_fill_ext(&r[4], GM_RULES_EXT_MAX);    /* to-do 427: the match's state (showdown, winner, spawns; older
                                                   copies read 4) */
        rules_at = t;
        InterlockedExchange(&s_rules_now, 0);
        backup_pick();                  /* to-do 536: the one named left, or stopped being Public */
        for (i = 0; i < MAX_PEERS; i++) {
            Peer *q = &s_peers[i];
            if (q->used && q->id != s_id && !q->refused && q->hello_ok && q->have_route)
                send_raw(q, &q->route, 0, 0, KIND_RULES, 0, r, rn);
        }
    }
    /* To-do 510: the match's awards, for a while after its end (the session is in the lobby's state by then). */
    if (s_hosting && t - awards_at >= RULES_MS) {
        uint8_t a[MATCH_AWARDS_MSG];
        const int an = match_awards_fill(a, sizeof a);
        for (i = 0; an > 0 && i < MAX_PEERS; i++) {
            Peer *q = &s_peers[i];
            if (q->used && q->id != s_id && !q->refused && q->hello_ok && q->have_route)
                send_raw(q, &q->route, 0, 0, KIND_AWARDS, 0, a, an);
        }
        if (an > 0)
            awards_at = t;
    }
    for (i = 0; i < MAX_PEERS; i++) {
        Peer *q = &s_peers[i];
        if (q->used && q->refused && q->out_until && t >= q->out_until) {
            q->refused = 0;             /* to-do 385: a host's "put out" held its time (on_refuse) */
            q->out_until = 0;
            q->hello_ok = 0;
            q->hello_at = 0;
        }
        if (!q->used || q->id == s_id || q->refused)
            continue;
        if (q->npend && t - q->pend_at > PENDING_MS) {
            s_drop_hello += (uint32_t)q->npend;
            q->npend = 0;
        }
        if (q->punching) {
            if (t >= q->punch_until) {
                q->punching = 0;
                punch_failed(i);
            } else if (!q->hello_at || t - q->hello_at >= PUNCH_EVERY) {
                int sent = 0;
                for (k = 0; k < 3; k++)
                    if (cand_ok(q, k)) {
                        send_hello(q, &q->cand[k]);
                        sent |= same_addr(&q->cand[k], &q->route);
                    }
                if (q->have_route && !sent && (q->route_src != 1 || s_lanaddr))
                    send_hello(q, &q->route);
            }
            continue;
        }
        if (q->route_src != 3 && q->in_session
            && t - q->punch_start > (q->relay_id ? 10000u : 8000u))
            punch_start(i, "again");
        /* To-do 383: keepalives only to a peer that answered our hello (its address is real) or that the game or
         * the host's table put in the session: before, one datagram with a made-up address and id brought 15
         * keepalives to that address over 30 s (a stranger could aim them at someone else). */
        if (q->route_src == 3 && (q->answered || q->in_session || q->vouched)
            && t - q->last_heard < KEEP_FOR_MS && t - q->last_sent >= KEEP_MS) {
            send_raw(q, &q->route, 0, 0, KIND_KEEP, 0, NULL, 0);
            q->last_sent = t;
        }
        host_tell_tick(q, t);           /* to-do 467 */
        if (q->route_src == 3 && !q->hello_ok && (q->in_session || q->game_ref)
            && t - q->hello_at >= HELLO_EVERY && t - q->last_heard < KEEP_FOR_MS)
            send_hello(q, &q->route);
    }
}

/* ---- the thunks ------------------------------------------------------------ */

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))

static int do_socket(void)
{
    int i;
    net_start();
    for (i = 0; i < MAX_SOCKS; i++) {
        if (!s_socks[i].used) {
            memset(&s_socks[i], 0, sizeof s_socks[i]);
            s_socks[i].used = 1;
            fprintf(stderr, "[NET] t=%.1f socket %u: type %u protocol 0x%X\n",
                    run_s(), SOCK_BASE + (unsigned)i, ARG(1), ARG(2));
            return (int)(SOCK_BASE + (unsigned)i);
        }
    }
    s_err = XE_NOTSOCK;
    return -1;
}

static int do_bind(void)
{
    TitleSock *ts = sock_of(ARG(0));
    uint32_t name = ARG(1);
    uint16_t port;
    if (!ts || !name) {
        s_err = !ts ? XE_NOTSOCK : XE_INVAL;
        return -1;
    }
    port = (uint16_t)(MEM8(name + 2) << 8 | MEM8(name + 3));
    if (sock_on_port(port)) {
        s_err = XE_ADDRINUSE;
        return -1;
    }
    ts->title_port = port;
    if (port == 1001)
        lan_rebind();                   /* the broadcast socket = System Link picked */
    fprintf(stderr, "[NET] t=%.1f socket %u bound to title port %u\n", run_s(),
            ARG(0), port);
    return 0;
}

static int do_recvfrom(void)
{
    TitleSock *ts = sock_of(ARG(0));
    uint32_t bufs = ARG(1), nbufs = ARG(2), recvd = ARG(3), flags = ARG(4);
    uint32_t from = ARG(5), fromlen = ARG(6), i, off = 0, room = 0;
    Datagram *d;

    if (!ts) {
        s_err = XE_NOTSOCK;
        return -1;
    }
    drain();
    for (;;) {
        if (!ts->count) {
            s_err = XE_WOULDBLOCK;
            return -1;
        }
        d = &ts->q[ts->head];
        ts->head = (ts->head + 1) % QUEUE_LEN;
        ts->count--;
        if (d->peer < 0)
            continue;                   /* to-do 388: its slot went to a new sender (slot_give) */
        if (ts->title_port == 1001 || !conn_hold(d->peer))
            break;                      /* to-do 388: else a new sender waits while strangers hold CONN_CAP */
    }
    for (i = 0; i < nbufs && i < 8; i++)
        room += MEM32(bufs + 8 * i);
    for (i = 0; i < nbufs && i < 8 && off < d->len; i++) {
        uint32_t n = MEM32(bufs + 8 * i), b = MEM32(bufs + 8 * i + 4);
        if (n > d->len - off)
            n = d->len - off;
        if (b && n)
            memcpy((void *)XBOX_PTR(b), d->data + off, n);
        off += n;
    }
    if (recvd)
        MEM32(recvd) = off;
    if (flags)
        MEM32(flags) = 0;
    if (ts->title_port != 1001)         /* to-do 383: a search is read on the broadcast connection, never at the */
        s_peers[d->peer].game_ref = 1;  /* sender's IN_ADDR, so it no longer marks (and keeps) the slot */
    s_rx_peer = d->peer;                /* to-do 383: whose datagram the game reads next */
    s_rx_port = ts->title_port;
    if (from && (!fromlen || MEM32(fromlen) >= 16)) {
        uint32_t ina = peer_inaddr(d->peer);
        MEM16(from) = AF_INET;
        MEM8(from + 2) = (uint8_t)(d->src_port >> 8);
        MEM8(from + 3) = (uint8_t)d->src_port;
        MEM32(from + 4) = ina;
        MEM32(from + 8) = 0;
        MEM32(from + 12) = 0;
        if (fromlen)
            MEM32(fromlen) = 16;
    }
    if (d->len > room) {
        s_err = XE_MSGSIZE;
        return -1;
    }
    return 0;
}

static int do_sendto(void)
{
    TitleSock *ts = sock_of(ARG(0));
    uint32_t bufs = ARG(1), nbufs = ARG(2), sent = ARG(3), to = ARG(5), i;
    uint8_t data[MAX_PAYLOAD];
    int len = 0, err = 0;
    uint32_t ina;
    uint16_t dport;

    if (!ts) {
        s_err = XE_NOTSOCK;
        return -1;
    }
    if (s_udp == INVALID_SOCKET) {
        s_err = XE_NETDOWN;
        return -1;
    }
    for (i = 0; i < nbufs && i < 8; i++) {
        uint32_t n = MEM32(bufs + 8 * i), b = MEM32(bufs + 8 * i + 4);
        if ((uint32_t)len + n > MAX_GAME_BYTES) {
            s_err = XE_MSGSIZE;
            return -1;
        }
        if (n)
            memcpy(data + len, (const void *)XBOX_PTR(b), n);
        len += (int)n;
    }
    if (!to) {
        s_err = XE_INVAL;
        return -1;
    }
    ina = MEM32(to + 4);
    dport = (uint16_t)(MEM8(to + 2) << 8 | MEM8(to + 3));
    if (ina == 0xFFFFFFFFu) {
        /* The session search: every other copy on this PC by loopback, and
         * with LAN every network this PC is on by directed broadcast. A copy
         * that gets both drops the second (kind 1 + sequence). Our own port
         * too on the networks (to-do 561): the other PC's copy has the same
         * one, 3074, as a rule; what comes back to us has our id (drain). */
        int k, b;
        uint16_t port;
        uint32_t seq = ++s_bseq;
        static int noloop = -1;         /* RECOMP_NET_NOLOOP=1: LAN broadcast only (tests) */
        if (noloop < 0)
            noloop = env_on("RECOMP_NET_NOLOOP");
        uint64_t t = now_ms();
        if (s_have_join)                /* MP-4: the address given (--join) */
            send_raw(NULL, &s_join, ts->title_port, dport, KIND_BCAST, seq, data, len);
        for (k = 0; k < 8; k++) {       /* searchers heard by unicast (a host on the internet) */
            if (!s_searchers[k].id || s_searchers[k].until < t)
                continue;
            if (!searcher_greeted(k)) { /* to-do 433: only after its hello */
                s_search_wait++;
                continue;
            }
            send_raw(NULL, &s_searchers[k].a, ts->title_port, dport, KIND_BCAST, seq, data, len);
        }
        for (k = 0; !s_nofanout && scan_port(k, &port); k++) {
            struct sockaddr_in a = { 0 };
            if (!port)
                continue;
            a.sin_family = AF_INET;
            a.sin_port = htons(port);
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (port != s_port && (!noloop || !s_lan_bound))
                send_raw(NULL, &a, ts->title_port, dport, KIND_BCAST, seq, data, len);
            for (b = 0; s_lan_bound && b < s_nbcast; b++) {
                a.sin_addr.s_addr = s_bcast[b];
                send_raw(NULL, &a, ts->title_port, dport, KIND_BCAST, seq, data, len);
            }
        }
        s_pk_out++;
        s_pk_bcast++;
        s_by_out += (uint64_t)len;
        if (s_log >= 2)
            fprintf(stderr, "[NET] t=%.3f out broadcast %u -> %u, %d bytes\n",
                    run_s(), ts->title_port, dport, len);
    } else {
        int pi = peer_from_inaddr(ina), ri = -1;
        Peer *q;
        if (pi < 0) {
            s_send_fail++;
            s_err = XE_HOSTUNREACH;
            return -1;
        }
        q = &s_peers[pi];
        if (s_nout && out_find_id(q->id) >= 0) {
            s_drop_out++;               /* to-do 385: nothing to a player put out (as sent: the game drops it itself) */
            if (sent)
                MEM32(sent) = (uint32_t)len;
            return 0;
        }
        if (!q->in_session && q->id != s_id) {
            /* The host answers a joiner at the IN_ADDR its datagrams came
             * from, never converting its XNADDR: the game sending to a peer
             * puts it in the session (the table lists it) as well. */
            q->in_session = 1;
            s_table_due |= s_hosting;
        }
        if (q->route_src != 3 && q->relay_id) {
            ri = find_peer(q->relay_id);
            if (ri >= 0 && (s_peers[ri].route_src != 3 || s_peers[ri].lost))
                ri = -1;
        }
        if (ri >= 0) {                  /* MP-4: through the relay */
            err = send_relay(&s_peers[ri], q, ts->title_port, dport, data, len);   /* to-do 382: two tags */
            s_peers[ri].last_sent = now_ms();
            s_relay_out++;
        } else {
            if (!q->have_route || (q->route_src == 1 && !s_lanaddr)) {
                punch_start(pi, "the game sends to it");
                s_send_fail++;
                s_err = XE_HOSTUNREACH;
                return -1;
            }
            if (q->route_src != 3)
                punch_start(pi, "the game sends to it");
            err = send_raw(q, &q->route, ts->title_port, dport, KIND_DATA, 0, data, len);
        }
        q->last_sent = now_ms();
        if (err) {
            s_err = err == WSAEWOULDBLOCK ? XE_WOULDBLOCK : XE_HOSTUNREACH;
            return -1;
        }
        s_peers[pi].pk_out++;
        s_peers[pi].tot_out++;
        s_peers[pi].by_out += (uint64_t)len;
        s_pk_out++;
        s_by_out += (uint64_t)len;
        if (s_log >= 2)
            fprintf(stderr, "[NET] t=%.3f out peer #%d %u -> %u, %d bytes\n",
                    run_s(), pi, ts->title_port, dport, len);
    }
    if (sent)
        MEM32(sent) = (uint32_t)len;
    return 0;
}

static int do_xnaddr_to_inaddr(void)
{
    uint32_t xn = ARG(0), kid = ARG(1), out = ARG(2);
    uint8_t x[0x24];
    uint32_t id;
    int pi;
    Peer *p;

    if (!xn || !out)
        return XE_INVAL;
    net_start();
    memcpy(x, (const void *)XBOX_PTR(xn), sizeof x);
    id = xnaddr_id(x);
    pi = add_peer(id, "its address converted");
    if (pi < 0)
        return XE_INVAL;
    p = &s_peers[pi];
    memcpy(p->xnaddr, x, sizeof x);
    p->have_xnaddr = 1;
    if (kid) {
        memcpy(p->kid, (const void *)XBOX_PTR(kid), 8);
        p->have_kid = 1;
    }
    /* To-do 384: an XNADDR names a peer by its id only (make_xnaddr); its address part, once our LAN address or
     * the route the converting copy had, is no longer read or written: the game hands XNADDRs from player to player,
     * so any address in one reached every player (the search's reply carried the host's LAN address to anyone who
     * searched). Addresses come from the host's table and from datagrams heard. */
    if (p->id != s_id) {
        if (!p->in_session)
            s_table_due |= s_hosting;
        p->in_session = 1;
        p->game_ref = 1;
        if (p->route_src != 3)
            punch_start(pi, "its address converted");
    }
    MEM32(out) = peer_inaddr(pi);
    return 0;
}

static int do_inaddr_to_xnaddr(void)
{
    uint32_t ina = ARG(0), xn = ARG(1), kid = ARG(2);
    int pi = peer_from_inaddr(ina);
    Peer *p;
    if (pi < 0)
        return XE_INVAL;
    p = &s_peers[pi];
    if (xn) {                           /* to-do 384: as the game gave it, else the id only (do_xnaddr_to_inaddr) */
        if (p->have_xnaddr)
            memcpy((void *)XBOX_PTR(xn), p->xnaddr, 0x24);
        else
            make_xnaddr((uint8_t *)XBOX_PTR(xn), p->id, 0, 0);
    }
    if (kid) {
        if (p->have_kid)
            memcpy((void *)XBOX_PTR(kid), p->kid, 8);
        else if (s_have_last_kid)
            memcpy((void *)XBOX_PTR(kid), s_last_kid, 8);
        else
            memset((void *)XBOX_PTR(kid), 0, 8);
    }
    return 0;
}

/* To-do 386 (the match goes on when the host leaves; the user 2026-12-09: "Keep the match going"). At the game's host
 * handover each player moves its connections to the new session key: the joiners open a connection to every machine
 * under the new key (msg_plrlist_apply 0x002869F0, "PlrList: reconnect NON OWNER"), the new host takes the one each
 * joiner's reconnect arrived on (msg_reconnect_apply 0x0025EE20), and the old one goes in the entry's +0x9E0, which
 * the network tick (0x0025BB80) closes. Real XNet gives a key's connection its own IN_ADDR; ours is the player's
 * whatever the key, so the game's open (0x00418320) hands back the connection it already has and +0x9E0 = +0x9DC:
 * the tick closed the one connection there was (seen: the joiner silent from its rejoin on, both ending alone on
 * "Stale Mate"). A connection that is still the entry's current one is not an old one: +0x9E0 cleared. The game asks
 * every machine's status (0x00264560 -> 0x004189C0) after its message applies and before that close, every tick. */
static uint32_t s_rekey_kept;           /* how many (the summary) */
static void keep_rekeyed_connections(void)
{
    uint32_t st = MEM32(GAME_SESSION);
    int k, n = (int8_t)MEM8(GAME_MACHINE_N);
    if (st != 2u && st != 3u)
        return;
    for (k = 0; k < n && k < 15; k++) {
        uint32_t e = GAME_MACHINES + 0xA50u * (uint32_t)k, old = MEM32(e + 0x9E0u);
        if (old != 0xFFFFFFFFu && old == MEM32(e + 0x9DCu)) {
            MEM32(e + 0x9E0u) = 0xFFFFFFFFu;
            s_rekey_kept++;
            fprintf(stderr, "[NET] t=%.1f machine %d: its connection %u kept through the new session key (the old "
                    "and the new one are the same here; to-do 386)\n", run_s(), k, old);
        }
    }
}

static int do_connect_status(void)
{
    int pi = peer_from_inaddr(ARG(0));
    uint64_t t = now_ms();
    Peer *p;
    int st;
    keep_rekeyed_connections();         /* to-do 386: before the tick's close of old connections */
    if (pi < 0)
        return 0;                       /* XNET_CONNECT_STATUS_IDLE */
    p = &s_peers[pi];
    if (p->id == s_id)
        return 2;
    if (p->last_heard)
        st = t - p->last_heard > LOST_MS ? 3 : 2;
    else if (p->connect_at)
        st = t - p->connect_at > LOST_MS ? 3 : 1;
    else
        st = 1;
    if (st == 3 && !p->lost) {
        p->lost = 1;
        fprintf(stderr, "[NET] t=%.1f w=%llu peer #%d: LOST (%s for %.1f s)\n", run_s(),
                wall_ms(), pi, p->last_heard ? "quiet" : "nothing since XNetConnect",
                (double)(t - (p->last_heard ? p->last_heard : p->connect_at)) / 1000.0);
    }
    return st;
}

static int find_key(const uint8_t *kid)
{
    int i;
    for (i = 0; i < MAX_KEYS; i++)
        if (s_keys[i].used && !memcmp(s_keys[i].kid, kid, 8))
            return i;
    return -1;
}

static int keys_held(void)
{
    int i, n = 0;
    for (i = 0; i < MAX_KEYS; i++)
        n += s_keys[i].used;
    return n;
}

static uint32_t call(int id)
{
    switch (id) {
    case NETX_SOCKET:
        return (uint32_t)do_socket();
    case NETX_IOCTLSOCKET: {
        TitleSock *ts = sock_of(ARG(0));
        if (!ts) {
            s_err = XE_NOTSOCK;
            return 0xFFFFFFFFu;
        }
        if (ARG(1) == XFIONREAD && ARG(2)) {
            drain();
            MEM32(ARG(2)) = ts->count ? ts->q[ts->head].len : 0;
        }
        return 0;
    }
    case NETX_SETSOCKOPT: {
        TitleSock *ts = sock_of(ARG(0));
        if (!ts) {
            s_err = XE_NOTSOCK;
            return 0xFFFFFFFFu;
        }
        if (ARG(1) == 0xFFFF && ARG(2) == 0x20)      /* SO_BROADCAST */
            ts->broadcast = 1;
        return 0;
    }
    case NETX_BIND:
        return (uint32_t)do_bind();
    case NETX_RECVFROM:
        return (uint32_t)do_recvfrom();
    case NETX_SENDTO:
        return (uint32_t)do_sendto();
    case NETX_GETLASTERROR:
        return (uint32_t)s_err;
    case NETX_WSASTARTUP:
        net_start();
        if (ARG(1)) {
            MEM16(ARG(1)) = 0x0202;     /* wVersion */
            MEM16(ARG(1) + 2) = 0x0202; /* wHighVersion */
        }
        return 0;
    case NETX_XNETSTARTUP:
        net_start();
        if (ARG(0))
            fprintf(stderr, "[NET] XNetStartup: flags 0x%02X (bypass security "
                    "%s; ours is always the secure path)\n", MEM8(ARG(0) + 1),
                    MEM8(ARG(0) + 1) & 1 ? "asked" : "off");
        return 0;
    case NETX_RANDOM:
        if (ARG(0))
            rnd_fill((uint8_t *)XBOX_PTR(ARG(0)), ARG(1));
        return 0;
    case NETX_CREATEKEY:
        if (ARG(0)) {
            uint8_t *k = (uint8_t *)XBOX_PTR(ARG(0));
            rnd_fill(k, 8);
            k[0] &= 0x1F;               /* XNET_XNKID_SYSTEM_LINK */
            memcpy(s_host_kid, k, 8);
            s_hosting = 1;              /* the host (also after a migration) */
            s_table_due = 1;
            host_tell_all();            /* to-do 467: everyone known hears it */
            s_host_pin = 0;             /* to-do 380 */
        }
        if (ARG(1))
            rnd_fill((uint8_t *)XBOX_PTR(ARG(1)), 16);
        fprintf(stderr, "[NET] t=%.1f session key made: hosting\n", run_s());
        /* MP-5: the router's port while hosting for the internet (system_link_upnp, on by
         * default since 2026-12-02: only RECOMP_NET_UPNP=0 turns it off; settings.c sets no
         * variable for the default value, so "unset" must mean on here; net_router.c asks in
         * a thread). The user's first host found no code: this read env_on (unset = off). */
        if (s_test_outside && !s_router_on) {   /* to-do 367's tests: a code without the router */
            s_router_on = 2;
            if (!s_room_key)
                s_room_key = 1u + rnd32() % ROOM_KEY_MAX;
        }
        if (s_lan_bound && !env_off("RECOMP_NET_UPNP") && !s_router_on) {
            s_router_on = 1;
            if (!s_room_key)            /* the room code's key: players with another are refused */
                s_room_key = 1u + rnd32() % ROOM_KEY_MAX;   /* 1..8191 (13 bits) */
            net_router_host_start(s_port);
        }
        return 0;
    case NETX_REGISTERKEY: {
        uint8_t kid[8];
        int i;
        if (!ARG(0))
            return XE_INVAL;
        memcpy(kid, (const void *)XBOX_PTR(ARG(0)), 8);
        memcpy(s_last_kid, kid, 8);
        s_have_last_kid = 1;
        if (find_key(kid) >= 0)
            return 0;
        s_host_pin = 0;                 /* to-do 380: a new session's host is found again */
        InterlockedExchange(&s_leave_reason, 0);    /* to-do 385: an old host's ask to leave is not this session's */
        for (i = 0; i < MAX_KEYS; i++) {
            if (!s_keys[i].used) {
                s_keys[i].used = 1;
                memcpy(s_keys[i].kid, kid, 8);
                if (ARG(1))
                    memcpy(s_keys[i].key, (const void *)XBOX_PTR(ARG(1)), 16);
                break;
            }
        }
        fprintf(stderr, "[NET] t=%.1f session key registered (%d held)\n", run_s(),
                keys_held());
        return 0;
    }
    case NETX_UNREGISTERKEY: {
        int i = ARG(0) ? find_key((const uint8_t *)XBOX_PTR(ARG(0))) : -1;
        if (ARG(0) && s_hosting && !memcmp(s_host_kid, (const void *)XBOX_PTR(ARG(0)), 8)) {
            s_hosting = 0;
            host_tell_all();            /* to-do 467 */
            if (s_router_on == 2)       /* to-do 367's test address: no router to tell */
                s_router_on = 0;
            if (s_router_on) {          /* MP-5: the router's port closed again */
                s_router_on = 0;
                net_router_host_stop();
            }
        }
        if (i >= 0)
            s_keys[i].used = 0;
        s_host_pin = 0;                 /* to-do 380 */
        fprintf(stderr, "[NET] t=%.1f session key unregistered (%d held)\n", run_s(),
                keys_held());
        return 0;
    }
    case NETX_XNADDR_TO_INADDR:
        return (uint32_t)do_xnaddr_to_inaddr();
    case NETX_INADDR_TO_XNADDR:
        return (uint32_t)do_inaddr_to_xnaddr();
    case NETX_GETTITLEXNADDR:
        net_start();
        if (ARG(0))                     /* to-do 384: the id only, no address (do_xnaddr_to_inaddr) */
            make_xnaddr((uint8_t *)XBOX_PTR(ARG(0)), s_id, 0, 0);
        return 0x02 | 0x04;             /* XNET_GET_XNADDR_ETHERNET | STATIC */
    case NETX_CONNECT: {
        int pi = peer_from_inaddr(ARG(0));
        if (pi < 0)
            return XE_INVAL;
        s_peers[pi].connect_at = now_ms();
        if (s_peers[pi].id != s_id) {
            s_peers[pi].in_session = 1;
            if (s_peers[pi].route_src != 3)
                punch_start(pi, "XNetConnect");
        }
        return 0;
    }
    case NETX_GETCONNECTSTATUS:
        return (uint32_t)do_connect_status();
    case NETX_UNREGISTERINADDR: {
        int pi = peer_from_inaddr(ARG(0));
        if (pi < 0)
            return XE_INVAL;
        /* The game connects again next: the peer keeps its slot and so its
         * IN_ADDR. */
        s_peers[pi].last_heard = 0;
        s_peers[pi].connect_at = 0;
        fprintf(stderr, "[NET] t=%.1f peer #%d: unregistered by the game\n", run_s(),
                pi);
        return 0;
    }
    case NETX_QOSLISTEN:
    case NETX_QOSRELEASE:
        return 0;
    case NETX_QOSLOOKUP:
        if (ARG(11))
            MEM32(ARG(11)) = 0;
        return XE_INVAL;
    case NETX_SERVERTOINADDR:
    default:
        return XE_INVAL;
    }
}

/* ---- for net_watch.c (the lock held) --------------------------------------- */

uint32_t net_xnet_my_id(void)
{
    return s_id;
}

uint32_t net_xnet_id_of_inaddr(uint32_t ina)
{
    int i = peer_from_inaddr(ina);
    return i >= 0 ? s_peers[i].id : 0;
}

/* MP-5: this host's room code (the router's or STUN's outside address, our
 * port, the room key). 1 with the code; 0 with a reason. Never logged. */
int net_xnet_room_code(char *out, size_t n, const char **why)
{
    NetRouterStatus st;
    int ok = 0;
    AcquireSRWLockExclusive(&s_lock);
    if (!s_hosting)
        *why = "host a System Link game first";
    else if (!s_router_on)
        *why = "internet hosting is off (system_link_upnp)";
    else if (s_router_on == 2)          /* to-do 367's tests */
        ok = room_code_make(s_test_outside, s_port, s_room_key, out, n) == 0;
    else if (!net_router_status(&st) || st.state != NET_ROUTER_DONE)
        *why = "still asking the router";
    else if (!st.external_ip)
        *why = "no outside address found (no router answer, STUN off or no answer)";
    else if (st.cgnat)
        *why = "this connection cannot host (CGNAT): join a friend's game, or use Tailscale / ZeroTier";
    else if (room_code_make(st.external_ip, s_port, s_room_key, out, n) != 0)
        *why = "the code could not be made";
    else
        ok = 1;
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

/* To-do 66 (the lobby's line): where this host's room code stands, any thread. */
int net_xnet_room_status(void)
{
    NetRouterStatus st;
    int r;
    AcquireSRWLockExclusive(&s_lock);
    if (!s_hosting)
        r = NET_ROOM_NOT_HOSTING;
    else if (!s_router_on)
        r = NET_ROOM_OFF;
    else if (s_router_on == 2)          /* to-do 367's tests */
        r = NET_ROOM_READY;
    else if (!net_router_status(&st) || st.state != NET_ROUTER_DONE)
        r = NET_ROOM_ASKING;
    else if (st.cgnat)
        r = NET_ROOM_CGNAT;
    else if (!st.external_ip)
        r = NET_ROOM_NO_ADDRESS;
    else if (!st.mapped)
        r = NET_ROOM_NOT_OPENED;
    else
        r = NET_ROOM_READY;
    ReleaseSRWLockExclusive(&s_lock);
    return r;
}

unsigned net_xnet_host_port(void)
{
    return s_port;
}

/* A player was heard directly from a public address (not ip_private's: 10/8, 172.16/12, 192.168/16,
 * 127/8, 169.254/16 or 100.64/10): the way in from the internet works, whatever opened it (a port forwarded by hand: the
 * user 2026-12-03, whose router has no UPnP). */
int net_xnet_heard_from_outside(void)
{
    int i, r = 0;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < MAX_PEERS && !r; i++) {
        const Peer *p = &s_peers[i];
        uint32_t ip;
        if (!p->used || !p->last_heard || !p->have_route || p->route_src != 3 || p->relay_id)
            continue;
        ip = p->route.sin_addr.s_addr;
        r = !ip_private(ip);
    }
    ReleaseSRWLockExclusive(&s_lock);
    return r;
}

/* To-do 66 (the online menus' Join, game thread): the search also goes to this address from now
 * on, and the hello carries the code's room key (0 for a plain address: any host takes it).
 * Never logs the address. */
void net_xnet_join_set(uint32_t ip_be, uint16_t port, uint32_t key)
{
    struct sockaddr_in stun;
    int have_stun = 0;
    /* A room code (never a plain address): ask STUN from the game's port for the reply code. The
     * server is looked up here, before the lock (a name lookup can take a moment). */
    memset(&stun, 0, sizeof stun);
    if (key && net_router_stun_allowed()) {
        char host[256], portstr[16] = "3478";
        const char *srv = net_router_stun_server(), *c = strrchr(srv, ':');
        size_t hl = c ? (size_t)(c - srv) : strlen(srv);
        struct addrinfo hints, *res = NULL;
        if (hl && hl < sizeof host) {
            memcpy(host, srv, hl);
            host[hl] = 0;
            if (c && c[1] && strlen(c + 1) < sizeof portstr)
                strcpy_s(portstr, sizeof portstr, c + 1);
            memset(&hints, 0, sizeof hints);
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            if (!getaddrinfo(host, portstr, &hints, &res) && res) {
                memcpy(&stun, res->ai_addr, sizeof stun);
                have_stun = 1;
            }
            if (res)
                freeaddrinfo(res);
        }
        if (!have_stun)
            fprintf(stderr, "[NET] reply code: the STUN server could not be found: no reply code\n");
    }
    memset(&s_join, 0, sizeof s_join);
    AcquireSRWLockExclusive(&s_lock);
    s_gstun_state = 0;
    if (have_stun && s_udp != INVALID_SOCKET) {
        s_gstun_srv = stun;
        s_gstun_state = 1;
        s_gstun_tries = 0;
        s_gstun_ip = 0;
        s_gstun_port = 0;
        gstun_send();
    }
    s_join.sin_family = AF_INET;
    s_join.sin_addr.s_addr = ip_be;
    s_join.sin_port = htons(port ? port : SCAN_FIRST);
    s_have_join = 1;
    s_join_host = 0;
    s_join_refused = 0;
    s_room_key = key ? key : s_env_key;
    {
        int i;                          /* another try: refusals of the last key are forgotten */
        for (i = 0; i < MAX_PEERS; i++)
            if (s_peers[i].used && s_peers[i].refused) {
                s_peers[i].refused = 0;
                s_peers[i].hello_ok = 0;
                s_peers[i].hello_at = 0;
                /* A peer that refused us drops all we send but a hello, and we only answer
                 * what we hear: greet it now with the new key, or neither side ever talks
                 * again (seen 2026-12-02, _work\mp6\join2: a wrong code, then the address). */
                if (s_peers[i].have_route)
                    send_hello(&s_peers[i], &s_peers[i].route);
            }
    }
    fprintf(stderr, "[NET] t=%.1f join by %s: the search also goes there%s\n", run_s(),
            key ? "room code" : "address", port && port != SCAN_FIRST ? " (its own port)" : "");
    ReleaseSRWLockExclusive(&s_lock);
}

/* Back to the start's join target (none, or --join's) and key. */
void net_xnet_join_clear(void)
{
    AcquireSRWLockExclusive(&s_lock);
    s_gstun_state = 0;                  /* the reply code goes with the code's join */
    if (s_have_join || s_join_host) {
        s_have_join = 0;
        s_join_host = 0;
        s_join_refused = 0;
        s_room_key = s_env_key;
        join_init();                    /* --join / system_link_join, if any */
    }
    ReleaseSRWLockExclusive(&s_lock);
}

/* To-do 367: the host's password (while it hosts; "" / NULL = none) and the one a joiner typed for the game it
 * joins next (the Servers page; "" = none, as for a room code typed on the keypad). Any thread. */
void net_xnet_host_password(const char *pw)
{
    AcquireSRWLockExclusive(&s_lock);
    if (pw && *pw && strcmp(pw, s_host_pw))
        s_pw_gen++;                     /* a new one: who passed without it, or with another, is asked (pw_owed) */
    strncpy_s(s_host_pw, sizeof s_host_pw, pw ? pw : "", _TRUNCATE);
    ReleaseSRWLockExclusive(&s_lock);
}

void net_xnet_join_password(const char *pw)
{
    AcquireSRWLockExclusive(&s_lock);
    strncpy_s(s_join_pw, sizeof s_join_pw, pw ? pw : "", _TRUNCATE);
    ReleaseSRWLockExclusive(&s_lock);
}

/* The game version the hello carries (the lobby lists games by it; RECOMP_NET_VERSION_TEST in tests). */
const char *net_xnet_version(void)
{
    return s_version[0] ? s_version : CONKER_VERSION_STR;
}

uint32_t net_xnet_join_host(void)
{
    uint32_t id;
    AcquireSRWLockExclusive(&s_lock);
    id = s_have_join ? s_join_host : 0;
    ReleaseSRWLockExclusive(&s_lock);
    return id;
}

int net_xnet_join_refused(void)
{
    int r;
    AcquireSRWLockExclusive(&s_lock);
    r = s_have_join ? s_join_refused : 0;
    ReleaseSRWLockExclusive(&s_lock);
    return r;
}

/* The reply code (to-do 66): the joiner's, once STUN answered the game's port (its outside address
 * and port, and the room key of the code it entered). 1 with it. Never logs it. */
int net_xnet_reply_code(char *out, size_t n)
{
    int ok;
    AcquireSRWLockExclusive(&s_lock);
    ok = s_have_join && s_room_key && s_gstun_state == 2
         && room_code_make(s_gstun_ip, s_gstun_port, s_room_key, out, n) == 0;
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

/* The host takes a reply code (pasted in the lobby, the console's `reply`): keepalives to the
 * joiner's outside address every 250 ms for 60 s, which open this side's router for the joiner's
 * search (it has been sending to us all along, so its router lets ours in). */
int net_xnet_reply_take(const char *text)
{
    uint32_t ip, key;
    uint16_t port;
    const char *why = "";
    NetRouterStatus st;
    int i, slot = -1, r;
    uint64_t t = now_ms();
    if (!text || room_code_read(text, &ip, &port, &key, &why) != 0) {
        fprintf(stderr, "[NET] reply code: not one (%s)\n", why);
        return NET_REPLY_BAD;
    }
    AcquireSRWLockExclusive(&s_lock);
    if (!s_hosting || s_udp == INVALID_SOCKET) {
        r = NET_REPLY_NOT_HOSTING;
    } else if (key != s_room_key) {
        r = NET_REPLY_OTHER_ROOM;
    } else if (net_router_status(&st) == NET_ROUTER_DONE && st.external_ip == ip && port == s_port) {
        r = NET_REPLY_OWN_CODE;         /* our own room code pasted back */
    } else {
        for (i = 0; i < MAX_REPLY; i++)         /* the same address again: a new 60 s */
            if (s_reply[i].used && s_reply[i].a.sin_addr.s_addr == ip
                && s_reply[i].a.sin_port == htons(port))
                slot = i;
        for (i = 0; i < MAX_REPLY && slot < 0; i++)
            if (!s_reply[i].used || s_reply[i].state != NET_REPLY_CONNECTING)
                slot = i;
        if (slot < 0)
            slot = 0;
        memset(&s_reply[slot], 0, sizeof s_reply[slot]);
        s_reply[slot].used = 1;
        s_reply[slot].state = NET_REPLY_CONNECTING;
        s_reply[slot].a.sin_family = AF_INET;
        s_reply[slot].a.sin_addr.s_addr = ip;
        s_reply[slot].a.sin_port = htons(port);
        s_reply[slot].from = t;
        s_reply[slot].until = t + REPLY_FOR_MS;
        s_reply_last = slot;
        send_raw(NULL, &s_reply[slot].a, 0, 0, KIND_KEEP, 0, NULL, 0);
        s_reply[slot].last = t;
        r = NET_REPLY_TAKEN;
    }
    ReleaseSRWLockExclusive(&s_lock);
    fprintf(stderr, "[NET] t=%.1f reply code: %s\n", run_s(),
            r == NET_REPLY_TAKEN ? "taken: keepalives to the player for 60 s"
            : r == NET_REPLY_OTHER_ROOM ? "for another room (not this room's key)"
            : r == NET_REPLY_OWN_CODE ? "this host's own room code" : "not hosting");
    return r;
}

/* The latest reply code the host took: NET_REPLY_NONE / CONNECTING / IN / NO_ANSWER, and how long
 * ago it was taken (ms). */
int net_xnet_reply_status(unsigned *age_ms)
{
    int r = NET_REPLY_NONE;
    AcquireSRWLockExclusive(&s_lock);
    if (s_reply_last >= 0 && s_reply[s_reply_last].used) {
        r = s_reply[s_reply_last].state;
        if (age_ms)
            *age_ms = (unsigned)(now_ms() - s_reply[s_reply_last].from);
    }
    if (!s_hosting)
        r = NET_REPLY_NONE;
    ReleaseSRWLockExclusive(&s_lock);
    return r;
}

/* To-do 383: which messages the game may read from the datagram it took last (the reader guard in
 * recomp_manual.c asks for each one; 0 = the rest of the datagram is dropped). Rare applies a message from any
 * connection it has: before this, a stranger who passed our hello could send player updates (PlrTick, type 12)
 * for the game to move characters with, hits, kills, the match's end... (net_fuzz.py: mangled ones froze a host
 * in its movement code). The broadcast socket carries only the search family (37 SysFind, 38 SysFindR,
 * 45 SysSlacker, 63 SysFindR2). On the game socket, a sender that is no player in this copy's lobby or match
 * (the game's machine table) nor the session's host may send only the join's handshake: what real joiners sent
 * before the host took them in (route lan2 and join_c, a join into a running match, with RECOMP_NET_SENDER_CHECK=0
 * logging every other type: none). The game thread, outside net_xnet_call. */
static int handshake_type(uint32_t t)
{
    /* the join (3 JoinG, 4 JoinA, 5 JoinD, 6 PlrList, 7 PlrAck, 36 JoinCOK), receipts (0, 1), leaving (8, 9),
     * link upkeep (10 Ping, 13 Reconnect, 27 TimeSync, 39 WaitRmPng, 44 QOSMsg, 75 FcRecon), 65 VoiceState */
    switch (t) {
    case 0: case 1: case 3: case 4: case 5: case 6: case 7: case 8: case 9: case 10: case 13: case 27: case 36:
    case 39: case 44: case 65: case 75:
        return 1;
    }
    return 0;
}

/* ---- the host's checks on what players claim (to-do 389; src/net_claims.c, docs/research/mp/net-security-plan.md
 * "389") ---------------------------------------------------------------------------------------------------------
 * Rare's game applies what each player's machine sends about itself and others (scores, kills, hits, events, the
 * match's end) with almost no checks: a player who joined a game (anyone can join a public one) and runs a modified
 * copy could give itself any score, end the match or kill anyone. Each copy now drops what no real copy sends: here,
 * the host's own messages from anyone but the session's host (in the reader, below); in net_claims.c, impossible
 * contents (the apply wrappers in recomp_manual.c). Each drop is logged; on the host each counts against its sender,
 * and CLAIM_STRIKES within CLAIM_WINDOW_MS put the sender out (to-do 385's put_out, its machine removed by the game's
 * own state 4). One odd message (lag) never does. RECOMP_NET_CLAIM_CHECK=0: checked and logged, nothing dropped or
 * counted (tests). */
#define CLAIM_STRIKES   4
#define CLAIM_WINDOW_MS 30000u
#define CLAIM_SLOTS     8
static struct { uint32_t id; int n; uint64_t at[CLAIM_STRIKES]; } s_claim[CLAIM_SLOTS];

/* Types only the session's host sends (the census of real matches, RECOMP_NET_MSG_CENSUS=1, and their senders in
 * the game's code, conker-notes 2026-12-08): 4 JoinA, 5 JoinD, 6 PlrList, 26 EndG, 34 SCountDwn, 50 HitZone,
 * 58 TermState, 59 TaskSync, 66 ChangeLevel (to-do 400: its one sender 0x0028DF50 is the host's map pick, the lobby
 * menu's state 7 in 0x0028CAF0, sent to every machine of the table: "the host is picking the map" (+0x34 = 0) and
 * "picked" (1); its apply 0x00293040 sets [0x00849EA5]; no joiner sent it in any census), 68 (sent by 0x00266170 on
 * the host), 71 GoAway, 74 EndGStat. Not here: 49 KickPlr, 67, 72 (clients send them too). */
static int claim_host_only(uint32_t t)
{
    switch (t) {
    case 4: case 5: case 6: case 26: case 34: case 50: case 58: case 59: case 66: case 68: case 71: case 74:
        return 1;
    }
    return 0;
}

/* The game's machine entry of player id (0 = none). */
static uint32_t game_machine_entry(uint32_t id)
{
    uint32_t off = s_mach_xn >= 0 ? (uint32_t)s_mach_xn : 0x4Bu, e;
    int k, n = (int8_t)MEM8(GAME_MACHINE_N);
    for (k = 0; id && k < n && k < 15; k++) {
        e = GAME_MACHINES + 0xA50u * (uint32_t)k;
        if (MEM8(e + off) == 0x02u && MEM8(e + off + 1u) == 0x4Bu && mach_id_at(e + off) == id)
            return e;
    }
    return 0;
}

/* An impossible claim from player id (s_lock held). Only the host counts them. */
static void claim_strike_locked(uint32_t id, const char *why)
{
    int k, slot = -1, oldest = 0, i;
    uint64_t t = now_ms();
    uint32_t e;
    s_claim_drops++;
    if (!s_claim_check || !id || id == s_id || !MEM8(0x00862C5Cu) || out_find_id(id) >= 0)
        return;
    for (k = 0; k < CLAIM_SLOTS; k++) {
        if (s_claim[k].id == id) {
            slot = k;
            break;
        }
        if (!s_claim[k].id && slot < 0)
            slot = k;
        else if (s_claim[k].id && s_claim[k].n && s_claim[oldest].n
                 && s_claim[k].at[s_claim[k].n - 1] < s_claim[oldest].at[s_claim[oldest].n - 1])
            oldest = k;
    }
    if (slot < 0)
        slot = oldest;
    if (s_claim[slot].id != id) {
        memset(&s_claim[slot], 0, sizeof s_claim[slot]);
        s_claim[slot].id = id;
    }
    for (i = 0; i < s_claim[slot].n; )     /* strikes older than the window go */
        if (t - s_claim[slot].at[i] >= CLAIM_WINDOW_MS) {
            memmove(&s_claim[slot].at[i], &s_claim[slot].at[i + 1], sizeof(uint64_t) * (size_t)(CLAIM_STRIKES - 1 - i));
            s_claim[slot].n--;
        } else
            i++;
    s_claim[slot].at[s_claim[slot].n++] = t;
    i = find_peer(id);
    if (s_claim[slot].n < CLAIM_STRIKES) {
        fprintf(stderr, "[NET] t=%.1f peer #%d: an impossible claim (%s), %d of %d within %u s put a player out "
                "(to-do 389)\n", run_s(), i, why, s_claim[slot].n, CLAIM_STRIKES, CLAIM_WINDOW_MS / 1000u);
        return;
    }
    e = game_machine_entry(id);
    if (e && MEM32(e + 0x754u) != 4u)
        MEM32(e + 0x754u) = 4u;         /* the game removes its machine, as its own kick does */
    {
        char line[160];
        snprintf(line, sizeof line, "sent %d impossible claims within %u s (the last: %s)", CLAIM_STRIKES,
                 CLAIM_WINDOW_MS / 1000u, why);
        put_out(id, 2, line);
    }
    memset(&s_claim[slot], 0, sizeof s_claim[slot]);
    s_claim_outs++;
}

/* net_claims.c (the game thread): RECOMP_NET_CLAIM_CHECK; the peer id of a machine entry of the game's table (0 =
 * none); an impossible claim from that player (dropped by the caller; the host counts it). */
int net_xnet_claim_check_on(void)
{
    return s_claim_check;
}

uint32_t net_xnet_machine_id(uint32_t entry)
{
    uint32_t off = s_mach_xn >= 0 ? (uint32_t)s_mach_xn : 0x4Bu;
    if (!entry || MEM8(entry + off) != 0x02u || MEM8(entry + off + 1u) != 0x4Bu)
        return 0;
    return mach_id_at(entry + off);
}

void net_xnet_claim_strike(uint32_t id, const char *why)
{
    AcquireSRWLockExclusive(&s_lock);
    claim_strike_locked(id, why);
    ReleaseSRWLockExclusive(&s_lock);
}

int net_xnet_rx_type_ok(uint32_t type)
{
    static uint8_t said[256], said_host[256];
    static uint64_t said_at, said_host_at;
    int ok, pi = s_rx_peer, not_host = 0;
    uint32_t id;
    if (s_sender_check < 0) {
        const char *e = getenv("RECOMP_NET_SENDER_CHECK");
        s_sender_check = !(e && *e == '0');
        if (!s_sender_check)
            fprintf(stderr, "[NET] test switch: messages from senders outside the game are only logged (as before "
                    "to-do 383)\n");
    }
    if (s_rx_port == 1001)
        return type == 37 || type == 38 || type == 45 || type == 63;
    if (pi < 0 || pi >= MAX_PEERS || type > 255)
        return 1;
    AcquireSRWLockExclusive(&s_lock);
    id = s_peers[pi].id;
    {
        const char *how;
        uint32_t hid = host_id(&how);
        int from_host = id && id == hid && id != s_id;
        /* the session's host as to-do 380 knows it: a joiner hears the host's lobby (countdown 34, player
         * states 11) before the game's machine table has the host (seen: route lan2) */
        ok = handshake_type(type) || game_machine(id) || from_host;
        not_host = ok && claim_host_only(type) && !from_host;   /* to-do 389 */
    }
    if (not_host) {
        char why[64];
        snprintf(why, sizeof why, "the host's message type %u from a player who is not the host", type);
        if (!said_host[type] || now_ms() - said_host_at >= 5000u) {
            said_host[type] = 1;
            said_host_at = now_ms();
            fprintf(stderr, "[NET] t=%.1f peer #%d sent %s: %s (to-do 389)\n", run_s(), pi, why,
                    s_claim_check ? "the rest of that datagram dropped" : "let through (test switch)");
        }
        claim_strike_locked(id, why);
        if (s_claim_check) {
            ReleaseSRWLockExclusive(&s_lock);
            return 0;
        }
    }
    if (s_census && (ok || !s_sender_check) && type < CENSUS_TYPES)
        s_census_n[pi][type]++;
    if (s_msg_log && (s_msg_log >= 2 || (type != 12u && type > 1u)))   /* to-do 386's research */
        fprintf(stderr, "[NETMSG] t=%.3f from peer #%d: type %u%s (session state %u, %s)\n", run_s(), pi, type,
                ok || !s_sender_check ? "" : ", dropped", MEM32(GAME_SESSION),
                MEM8(0x00862C5Cu) ? "this copy hosts" : "a player");
    if (!ok && (!said[type] || now_ms() - said_at >= 5000u)) {
        said[type] = 1;
        said_at = now_ms();
        fprintf(stderr, "[NET] t=%.1f peer #%d, no player in this game (session state %u), sent message type %u: "
                "%s\n", run_s(), pi, MEM32(GAME_SESSION), type,
                s_sender_check ? "the rest of that datagram dropped" : "let through (test switch)");
    }
    ReleaseSRWLockExclusive(&s_lock);
    return ok || !s_sender_check;
}

/* To-do 383: the game's reader stopped in the datagram it took last (a message type it does not know; the
 * reader guard in recomp_manual.c). The game thread, outside net_xnet_call. One line at most every 5 s. */
void net_xnet_msg_dropped(uint32_t type, int left)
{
    static uint64_t said_at;
    static uint32_t total;
    uint64_t t = now_ms();
    AcquireSRWLockExclusive(&s_lock);
    s_drop_msg++;
    total++;
    if (type >= 0x200u) {
        ;                               /* a sender outside the game: net_xnet_rx_type_ok said why */
    } else if (!said_at || t - said_at >= 5000u) {
        said_at = t;
        if (type >= 0x100u)
            fprintf(stderr, "[NET] t=%.1f peer #%d sent game data whose messages read past its end: the rest of "
                    "that datagram dropped (%u message(s) read before it freed; %u such datagrams so far)\n",
                    run_s(), s_rx_peer, (unsigned)left, total);
        else
            fprintf(stderr, "[NET] t=%.1f peer #%d sent game data with a message type the game does not know (%u): "
                    "the rest of that datagram dropped (%u message(s) read before it freed; %u such datagrams so "
                    "far)\n", run_s(), s_rx_peer, type, (unsigned)left, total);
    }
    ReleaseSRWLockExclusive(&s_lock);
}

/* To-do 384: listed (public) games: while on, this host's table gives its joiners no address of each other (only a
 * LAN address between players behind one internet address) and their game data goes through the host. online_menus.c
 * (host_only_frame) turns it on for a Public game, until its session ends (a copy that takes such a game over goes on
 * by itself: s_pub_heard, to-do 536); RECOMP_NET_HOST_ONLY=1 keeps it on
 * (tests). Any thread. */
void net_xnet_set_host_only(int on)
{
    AcquireSRWLockExclusive(&s_lock);
    on = on || s_host_only_env;
    if (on != s_host_only) {
        s_host_only = on;
        s_table_due = 1;
        fprintf(stderr, "[NET] t=%.1f joiners reach each other only through the host: %s\n", run_s(),
                on ? "on (a listed game)" : "off");
    }
    ReleaseSRWLockExclusive(&s_lock);
}

int net_xnet_is_peer(uint32_t id)
{
    return id && id != s_id && find_peer(id) >= 0;
}

/* To-do 362: the host asks one player's copy to leave (Max# Players lowered); 1 = sent. */
int net_xnet_send_leave(uint32_t id, int reason)
{
    int i, ok = 0;
    uint8_t r = (uint8_t)(reason ? reason : 1);
    AcquireSRWLockExclusive(&s_lock);
    i = id && id != s_id ? find_peer(id) : -1;
    if (i >= 0 && s_udp != INVALID_SOCKET && s_peers[i].have_route && !s_peers[i].refused)
        ok = send_raw(&s_peers[i], &s_peers[i].route, 0, 0, KIND_LEAVE, 0, &r, 1) == 0;
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

/* To-do 385: the host dropped the machine of a player it asked to leave: watched for OUT_WATCH_MS and asked again;
 * game data from it after OUT_GRACE_MS puts it out for the rest of the session ("players put out" above). 1 = watched
 * (this copy hosts and the id is a peer's). */
int net_xnet_leave_watch(uint32_t id)
{
    int w, i, k, ok = 0;
    AcquireSRWLockExclusive(&s_lock);
    i = id && id != s_id ? find_peer(id) : -1;
    if (s_hosting && i >= 0 && out_find_id(id) < 0) {
        w = watch_find(id);
        for (k = 0; k < MAX_WATCH && w < 0; k++)
            if (!s_watch[k].id)
                w = k;
        if (w < 0)
            w = 0;                      /* four at once: the oldest gives way */
        s_watch[w].id = id;
        s_watch[w].since = s_watch[w].asked = now_ms();
        fprintf(stderr, "[NET] t=%.1f peer #%d: its machine dropped; game data from it after %.1f s puts it out "
                "(watched %.0f s, to-do 385)\n", run_s(), i, OUT_GRACE_MS / 1000.0, OUT_WATCH_MS / 1000.0);
        ok = 1;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

/* The joiner: the reason of the host's ask to leave (0 none), taken once (the game thread). */
int net_xnet_leave_asked(void)
{
    return (int)InterlockedExchange(&s_leave_reason, 0);
}

/* Online bots (net_bots.c): the host's bot records to every peer in the session (direct: the host
 * hears everyone). Returns the peers sent to. */
int net_xnet_send_bots(const uint8_t *data, int len)
{
    int i, n = 0;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; s_udp != INVALID_SOCKET && i < MAX_PEERS; i++) {
        Peer *q = &s_peers[i];
        if (!q->used || q->id == s_id || q->refused || !q->hello_ok || !q->in_session
            || !q->have_route)
            continue;
        if (send_raw(q, &q->route, 0, 0, KIND_BOTS, 0, data, len) == 0)
            n++;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return n;
}

/* To-do 428 (text_chat.c): a chat datagram to one player, as the game's own data goes (do_sendto): straight, or through
 * the relay (the host, the only way between a Public game's joiners). 1 = sent, 0 = no way to him at this moment (asked
 * again later), -1 = never again: he is not in our lobby or match, or this copy was asked to leave it (a line after that
 * is game data from a player put out: watch_game_data would refuse us for the session). Outside net_xnet_call. */
int net_xnet_send_chat(uint32_t id, const uint8_t *data, int len)
{
    int i, ri = -1, r = 0;
    Peer *q;
    AcquireSRWLockExclusive(&s_lock);
    i = id && id != s_id ? find_peer(id) : -1;
    if (s_udp == INVALID_SOCKET || i < 0 || s_peers[i].refused || s_leave_reason || !game_machine(id)
        || (s_nout && out_find_id(id) >= 0)) {
        ReleaseSRWLockExclusive(&s_lock);
        return -1;
    }
    q = &s_peers[i];
    if (q->route_src != 3 && q->relay_id) {
        ri = find_peer(q->relay_id);
        if (ri >= 0 && (s_peers[ri].route_src != 3 || s_peers[ri].lost))
            ri = -1;
    }
    if (ri >= 0) {
        r = send_relay(&s_peers[ri], q, TEXT_CHAT_PORT, TEXT_CHAT_PORT, data, len) == 0;
        s_peers[ri].last_sent = now_ms();
        s_relay_out++;
    } else if (q->have_route && q->key_src && (q->route_src != 1 || s_lanaddr))
        r = send_raw(q, &q->route, TEXT_CHAT_PORT, TEXT_CHAT_PORT, KIND_DATA, 0, data, len) == 0;
    if (r) {
        q->last_sent = now_ms();
        q->pk_out++;
        q->tot_out++;
        q->by_out += (uint64_t)len;
        s_pk_out++;
        s_by_out += (uint64_t)len;
    }
    ReleaseSRWLockExclusive(&s_lock);
    return r;
}

/* To-do 430 (votes.c): a vote message to one player of our game (the host's) or to the host (a joiner's); 1 = sent. The
 * game thread, outside net_xnet_call. */
int net_xnet_send_vote(uint32_t id, const uint8_t *data, int len)
{
    int i, ok = 0;
    AcquireSRWLockExclusive(&s_lock);
    i = id && id != s_id ? find_peer(id) : -1;
    if (i >= 0 && s_udp != INVALID_SOCKET && s_peers[i].have_route && s_peers[i].hello_ok && !s_peers[i].refused)
        ok = send_raw(&s_peers[i], &s_peers[i].route, 0, 0, KIND_VOTE, 0, data, len) == 0;
    ReleaseSRWLockExclusive(&s_lock);
    return ok;
}

/* The host: a player voted out has been dropped (he was asked to leave before): his id and address are refused for ms.
 * Watched as every player dropped (to-do 385): one whose copy ignored the ask is put out for the whole session instead. The
 * other players are not told to drop him: he left, and they would go on refusing him when he may come back. */
void net_xnet_put_out_for(uint32_t id, unsigned ms)
{
    int i, k;
    net_xnet_leave_watch(id);
    AcquireSRWLockExclusive(&s_lock);
    if (s_hosting && id && id != s_id && out_find_id(id) < 0) {
        i = find_peer(id);
        out_add(id, i >= 0 && s_peers[i].route_src == 3 ? s_peers[i].route.sin_addr.s_addr : 0u, 0);
        k = out_find_id(id);
        s_out[k].reason = 4;
        s_out[k].until = now_ms() + ms;
        fprintf(stderr, "[NET] t=%.1f peer #%d voted out: its id%s refused for %u s (to-do 430)\n", run_s(), i,
                s_out[k].ip ? " and its address" : "", ms / 1000u);
    }
    ReleaseSRWLockExclusive(&s_lock);
}

/* --debug tests of to-do 380 (the console's `netforge`): this copy sends one of the host's orders as
 * a modified copy would; a receiver takes it only from its host. what: leave (reason 1), rules (Allow
 * Aim Assist off), table (one made-up player at 127.0.0.1:9, the discard port: a receiver that takes
 * it adds the peer, sends hellos there and would use this copy as its relay), bots (a records datagram
 * with no records), drop (to-do 385: put the made-up id 0x7E57AB1E out for the session: a receiver that takes
 * it logs "put peer #-1 out"). to: "all", "nothost" (every peer but this copy's host) or a peer number.
 * Returns the peers sent to; -1 for a word it does not know. */
int net_xnet_forge(const char *what, const char *to)
{
    uint8_t d[1 + TABLE_ENTRY];
    int kind, len, i, n = 0, slot = -1, mode;
    const char *how = "";
    uint32_t h;
    memset(d, 0, sizeof d);
    if (!_stricmp(what, "leave")) {
        kind = KIND_LEAVE;
        d[0] = 1;
        len = 1;
    } else if (!_stricmp(what, "rules")) {
        kind = KIND_RULES;
        d[0] = 1;                       /* version 1, flags 0: Allow Aim Assist off */
        len = 2;
    } else if (!_stricmp(what, "table")) {
        kind = KIND_TABLE;
        d[0] = 1;                       /* one entry: id 0x7E57AB1E, seen 127.0.0.1:9, no LAN address */
        d[1] = 0x1E;
        d[2] = 0xAB;
        d[3] = 0x57;
        d[4] = 0x7E;
        d[5] = 127;
        d[8] = 1;
        d[10] = 9;
        d[17] = 1;
        len = 1 + TABLE_ENTRY;
    } else if (!_stricmp(what, "bots")) {
        kind = KIND_BOTS;
        d[0] = 'B';                     /* records, count 0 */
        d[1] = 1;
        len = 4;
    } else if (!_stricmp(what, "awards")) {
        kind = KIND_AWARDS;             /* to-do 510: version 1, one award: most kills, the host's player, 999 */
        d[0] = 1;
        d[1] = 1;
        d[3] = d[4] = 0xFF;
        d[6] = 999 & 0xFF;
        d[7] = 999 >> 8;
        len = 8;
    } else if (!_stricmp(what, "vote")) {
        kind = KIND_VOTE;               /* to-do 430: "a vote to kick player 0 runs, 1 of 2, 20 s left" */
        d[0] = 1;
        d[1] = 3;
        d[3] = 99;
        d[8] = 1;
        d[9] = 1;
        d[10] = 2;
        d[11] = 20;
        d[15] = 0xFF;
        len = VOTE_STATE_LEN;
    } else if (!_stricmp(what, "drop")) {
        kind = KIND_DROP;
        d[0] = 1;                       /* version 1, id 0x7E57AB1E, reason 1 */
        d[1] = 0x1E;
        d[2] = 0xAB;
        d[3] = 0x57;
        d[4] = 0x7E;
        d[5] = 1;
        len = 6;
    } else {
        return -1;
    }
    if (!_stricmp(to, "all")) {
        mode = 0;
    } else if (!_stricmp(to, "nothost")) {
        mode = 1;
    } else {
        char *e = NULL;
        long v = strtol(to, &e, 10);
        if (!*to || *e || v < 0 || v >= MAX_PEERS)
            return -1;
        mode = 2;
        slot = (int)v;
    }
    AcquireSRWLockExclusive(&s_lock);
    h = host_id(&how);
    for (i = 0; s_udp != INVALID_SOCKET && i < MAX_PEERS; i++) {
        Peer *q = &s_peers[i];
        if (!q->used || q->id == s_id || !q->have_route || (mode == 1 && q->id == h)
            || (mode == 2 && i != slot))
            continue;
        if (send_raw(q, &q->route, 0, 0, kind, 0, d, len) == 0) {   /* to-do 382: as itself, tagged */
            n++;
            fprintf(stderr, "[NET] t=%.1f test: the host's %s sent to peer #%d as a modified copy would\n",
                    run_s(), order_name(kind), i);
        }
    }
    ReleaseSRWLockExclusive(&s_lock);
    return n;
}

void net_xnet_log_peers(const char *prefix)
{
    int i;
    for (i = 0; i < MAX_PEERS; i++) {
        Peer *p = &s_peers[i];
        if (p->used && p->id != s_id)
            fprintf(stderr, "%s peer #%d id=%08X in=%llu out=%llu lost=%d route=%d\n", prefix, i,
                    p->id, (unsigned long long)p->tot_in, (unsigned long long)p->tot_out, p->lost,
                    p->route_src);
    }
}

/* Each (thunk, caller) pair once: the game's whole network surface. */
static void log_first(int id, uint32_t ret)
{
    static struct { int id; uint32_t ret; } seen[256];
    static int n;
    int i;
    for (i = 0; i < n; i++)
        if (seen[i].id == id && seen[i].ret == ret)
            return;
    if (n < 256) {
        seen[n].id = id;
        seen[n].ret = ret;
        n++;
    }
    fprintf(stderr, "[NET] t=%.1f first %s from 0x%08X\n", run_s(), s_names[id], ret);
}

int net_xnet_call(int id)
{
    uint32_t ret, r;

    if (!net_system_link() || id < 0 || id >= NETX_COUNT)
        return 0;
    AcquireSRWLockExclusive(&s_lock);
    ret = MEM32(g_esp);
    log_first(id, ret);
    cut_check();
    held_flush();
    r = call(id);
    tree_check_point("net call", (uint32_t)id);    /* the online crash at 120 fps (RECOMP_TREE_CHECK) */
    peer_tick();
    if (s_log >= 1 && id != NETX_RECVFROM && id != NETX_GETLASTERROR
        && (id != NETX_SENDTO || s_log >= 2)
        && (id != NETX_GETCONNECTSTATUS || s_log >= 2))
        fprintf(stderr, "[NET] t=%.3f %s from 0x%08X -> %d\n", run_s(), s_names[id],
                ret, (int)r);
    if (s_hosting && s_udp != INVALID_SOCKET) {
        uint32_t sig = machines_sig();  /* to-do 384: a player in or out of the game: a new table now */
        if (sig != s_mach_sig) {
            s_mach_sig = sig;
            s_table_due = 1;
        }
        if (s_table_due) {              /* to-do 382: again 1 and 3 s later (a lost table: a pair without its key) */
            s_table_rep = 2;
            s_table_rep_at = now_ms() + 1000u;
            send_table();
        } else if (s_table_rep && now_ms() >= s_table_rep_at) {
            s_table_rep--;
            s_table_rep_at = now_ms() + 2000u;
            send_table();
        } else if (now_ms() - s_table_at >= TABLE_MS) {
            send_table();
        }
    }
    net_watch_tick();
    summary(0);
    ReleaseSRWLockExclusive(&s_lock);
    g_eax = r;
    g_esp += 4u + 4u * s_args[id];
    return 1;
}
