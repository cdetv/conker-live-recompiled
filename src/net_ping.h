/* The real ping of a public game (to-do 367, the Servers page; the user 2026-12-12: an estimated ping on every row
 * "plus a real ping of the picked row"). Asks that game's host a few small datagrams from a socket of our own (never
 * the game's: nothing of the game's search or join is touched) and times the answers; the host answers from
 * net_xnet.c (KIND_PING / KIND_PONG) only to its room code's key. The quickest answer counts: the host reads its
 * socket once a frame, so a single one is up to a frame late. */
#ifndef NET_PING_H
#define NET_PING_H

#ifdef __cplusplus
extern "C" {
#endif

enum { NET_PING_NONE, NET_PING_BUSY, NET_PING_OK, NET_PING_NO_ANSWER };

/* Measure the game `id` (the lobby's id, only a name for the result) at that room code. Any thread; asking again
 * while it runs or within 30 s of its result does nothing. */
void net_ping_ask(const char *id, const char *room_code);

/* Where that game's ping stands: NET_PING_*; *ms with NET_PING_OK. Any thread. */
int net_ping_get(const char *id, int *ms);

#ifdef __cplusplus
}
#endif

#endif
