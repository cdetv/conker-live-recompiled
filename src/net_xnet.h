/* System Link over one host UDP port (MP-2 of online play, to-do 66;
 * docs/research/r-mp-2-systemlink.md, r5-online-mp2.md). The game's network
 * thunks (0x0048D66F-0x0048DAE6) are replaced in recomp_manual.c by calls
 * into net_xnet_call. */
#ifndef NET_XNET_H
#define NET_XNET_H

#include <stdint.h>

/* Which thunk is being called (the guest's arguments are on g_esp). */
enum {
    NETX_SOCKET, NETX_IOCTLSOCKET, NETX_SETSOCKOPT, NETX_BIND,
    NETX_RECVFROM, NETX_SENDTO, NETX_GETLASTERROR, NETX_WSASTARTUP,
    NETX_XNETSTARTUP, NETX_RANDOM, NETX_CREATEKEY, NETX_REGISTERKEY,
    NETX_UNREGISTERKEY, NETX_XNADDR_TO_INADDR, NETX_INADDR_TO_XNADDR,
    NETX_GETTITLEXNADDR, NETX_CONNECT, NETX_GETCONNECTSTATUS,
    NETX_UNREGISTERINADDR, NETX_QOSLISTEN, NETX_QOSLOOKUP, NETX_QOSRELEASE,
    NETX_SERVERTOINADDR, NETX_COUNT
};

/* 1 = handled here (g_eax set, arguments popped), 0 = run the original:
 * the System Link switch is off. */
int net_xnet_call(int id);

/* The System Link switch (no --debug needed since MP-3): system_link = 1 (settings.ini; the default
 * since 1.0.0) or RECOMP_SYSTEM_LINK=1. The Welcome menu then keeps System Link (read as Online) and
 * every way into Xbox Live stays hidden. */
int net_system_link(void);

/* For net_watch.c, from inside net_xnet_call only (its lock held): our
 * network id; the peer id behind an IN_ADDR we gave the game (0 = none);
 * one line per peer with its datagrams in / out since the start. */
uint32_t net_xnet_my_id(void);
uint32_t net_xnet_id_of_inaddr(uint32_t ina);
int net_xnet_is_peer(uint32_t id);
void net_xnet_log_peers(const char *prefix);

/* To-do 383 (garbage packets): the game's reader stopped in the datagram it took last at a message type
 * it does not know (type; left = messages read before it, freed). The game thread, outside net_xnet_call. */
void net_xnet_msg_dropped(uint32_t type, int left);

/* To-do 389 (the host's checks on what players claim; src/net_claims.c). The game thread, outside net_xnet_call:
 * RECOMP_NET_CLAIM_CHECK (0 = impossible claims logged, not dropped); the peer id of an entry of the game's machine
 * table (0 = none); an impossible claim from player id was dropped (the host counts them and puts the player out at
 * four within 30 s). */
int net_xnet_claim_check_on(void);
uint32_t net_xnet_machine_id(uint32_t entry);
void net_xnet_claim_strike(uint32_t id, const char *why);
/* To-do 395 (fake players from replayed join requests kept out): the host's apply of a join request (the game
 * thread): 1 = refused (its machine entry already set to state 4). */
int net_xnet_join_request(uint32_t msg);
/* To-do 399 (fakes kept out of the team pick): the join request the host's game is taking (0 after it), and the
 * team for a new player (-1 = the game's own pick). The game thread. */
void net_xnet_team_join(uint32_t msg);
int net_xnet_team_pick(void);
/* To-do 383: 1 = the game may read a message of this type from the datagram it took last (its sender is a player
 * in this game, or the type belongs to the join's handshake; the broadcast socket: the search family only). */
int net_xnet_rx_type_ok(uint32_t type);

/* MP-5: this host's room code; 1 with it, 0 with a reason (any thread). */
int net_xnet_room_code(char *out, size_t n, const char **why);

/* To-do 66, the lobby's line (any thread): where this host's room code stands. NOT_OPENED: a code
 * (STUN's outside address) but the router opened no port (no UPnP / NAT-PMP answer): friends reach it
 * only through a port forwarded by hand (the user's first online test, 2026-12-03). */
enum { NET_ROOM_READY, NET_ROOM_NOT_HOSTING, NET_ROOM_OFF, NET_ROOM_ASKING, NET_ROOM_CGNAT,
       NET_ROOM_NO_ADDRESS, NET_ROOM_NOT_OPENED };
int net_xnet_room_status(void);
/* The host's rules (KIND_RULES) go out at the next chance instead of up to 0.5 s later (to-do 523). Any thread. */
void net_xnet_rules_now(void);
/* The UDP port this copy hosts on (0 = none). */
unsigned net_xnet_host_port(void);
/* 1 once a player was heard directly from a public address: the way in works (any thread). */
int net_xnet_heard_from_outside(void);

/* To-do 66, the online menus' Join (outside net_xnet_call): search this address too, with the
 * code's room key (0 = a plain address); back to the start's target; the id of the peer first heard
 * from it (0 = not yet); its refusal (0 none, 2 another version, 3 another room, 5 the game needs its room
 * code: an address with no code from outside the host's network, to-do 381; 1 other). */
void net_xnet_join_set(uint32_t ip_be, uint16_t port, uint32_t key);
void net_xnet_join_clear(void);
uint32_t net_xnet_join_host(void);
int net_xnet_join_refused(void);        /* ... 4 = the host's password (to-do 367) */

/* To-do 367 (the server browser): a public game's password, never sent anywhere (the hello carries a check of
 * it). The host's own while it hosts ("" = none); the one a joiner typed for the game it joins next ("" = none).
 * The game version the hello carries (what the lobby lists games by). Any thread. */
void net_xnet_host_password(const char *pw);
void net_xnet_join_password(const char *pw);
const char *net_xnet_version(void);

/* To-do 367, the Servers page's real ping (net_ping.c): the datagram that asks a host with that room key (its length,
 * 0 = n too small), and 1 with the nonce when buf is a host's answer. No state, any thread. */
int net_xnet_ping_fill(uint8_t *buf, int n, uint32_t nonce, uint32_t key);
int net_xnet_pong_read(const uint8_t *buf, int n, uint32_t *nonce);

/* The reply code (to-do 66; docs/research/mp/66-reply-code-plan.md), any thread outside
 * net_xnet_call. The joiner's (its outside address as STUN saw the game's port, and the code's room
 * key; 1 with it); the host takes one (NET_REPLY_TAKEN or why not), and where the latest stands
 * (NET_REPLY_NONE / CONNECTING / IN / NO_ANSWER; age_ms may be NULL). */
enum { NET_REPLY_NONE, NET_REPLY_CONNECTING, NET_REPLY_IN, NET_REPLY_NO_ANSWER };
enum { NET_REPLY_TAKEN, NET_REPLY_BAD, NET_REPLY_OTHER_ROOM, NET_REPLY_OWN_CODE, NET_REPLY_NOT_HOSTING };
int net_xnet_reply_code(char *out, size_t n);
int net_xnet_reply_take(const char *text);
int net_xnet_reply_status(unsigned *age_ms);
/* Online bots (net_bots.c): the host sends its bots' records to every peer in the session (outside
 * net_xnet_call; returns the peers sent to); a peer's datagram of them reaches net_bots_on_datagram
 * (from inside net_xnet_call, the game thread). */
int net_xnet_send_bots(const uint8_t *data, int len);
void net_bots_on_datagram(uint32_t from_id, const uint8_t *data, int len);
/* To-do 428 (text_chat.c): a chat datagram to one player of our lobby or match, straight or through the relay: 1 sent, 0
 * no way to him now, -1 he is not there (any more). The game thread or the console, outside net_xnet_call. */
int net_xnet_send_chat(uint32_t id, const uint8_t *data, int len);
/* To-do 362 (Max# Players lowered with players over it): the host asks one player's copy to leave
 * (1 = sent; reason 1 = the player limit went down); the joiner takes the reason once (0 = none). */
int net_xnet_send_leave(uint32_t id, int reason);
int net_xnet_leave_asked(void);
/* To-do 385: the host dropped the machine of the player it asked to leave: watched a few seconds and asked again;
 * game data from it after a second puts it out for the rest of the session (its id and address refused, the other
 * players told to drop it). 1 = watched. */
int net_xnet_leave_watch(uint32_t id);
/* To-do 430 (votes.c): a vote message to a player of our game, or to its host (1 = sent); a player voted out and dropped:
 * his id and address refused for ms (the host). */
int net_xnet_send_vote(uint32_t id, const uint8_t *data, int len);
void net_xnet_put_out_for(uint32_t id, unsigned ms);
/* To-do 380's --debug test (the console's netforge, outside net_xnet_call): one of the host's orders
 * (leave / rules / table / bots / drop) sent as a modified copy would, to "all", "nothost" or a peer number;
 * the peers sent to, -1 for an unknown word. A receiver takes such orders only from its host. */
int net_xnet_forge(const char *what, const char *to);
/* To-do 384: a listed game's joiners reach each other only through this host (no address of each other in its
 * table); the server browser turns it on while it lists the game (RECOMP_NET_HOST_ONLY=1: always, tests). */
void net_xnet_set_host_only(int on);
/* To-do 536 (Take Over as Host): around the game's handover net_host_migrate 0x0025DD40, on every copy it runs on: the
 * player a Public game's host named becomes the new host. The game thread, outside net_xnet_call. */
void net_xnet_host_moving(void);
void net_xnet_host_moved(void);
/* To-do 388: the host's game connections of senders who are no players: with 8 open, new senders from an address
 * holding 2 of them wait (from any address at 12); each gone after 15 s (the busiest address's after 5 s while a
 * sender from an address holding fewer waits). Called before the game's receive drain (the game thread, outside
 * net_xnet_call); returns how many connection numbers it put in close[] for the game's own close 0x00418A60 (a
 * stranger's connection with a machine entry goes by the game's removal of that machine instead). */
int net_xnet_conn_tick(int *close, int most);

/* MP-6 desync lines (net_watch.c, RECOMP_NET_WATCH=1): [NETPOS] each second
 * in a match, [NETSTAT] every 10 s in a session. */
void net_watch_tick(void);

#endif
