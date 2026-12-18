/* The host's rules for its System Link / online game beyond Allow Aim Assist (net_rules.c): Allow MP Unlocks
 * (to-do 404) and Debug None / Host / All (to-do 405); and what happens to them when the host leaves (to-do 470). */
#ifndef NET_RULES_H
#define NET_RULES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { NET_DEBUG_NONE, NET_DEBUG_HOST, NET_DEBUG_ALL };

/* The rules' bits in net_xnet's KIND_RULES flags byte (bit 0 is Allow Aim Assist): bit 1 Allow MP Unlocks,
 * bits 2-3 Debug, bit 4 Auto Balance (for a copy that takes the game over). An older copy reads bit 0 only. */
#define NET_RULES_UNLOCKS   0x02u
#define NET_RULES_DEBUG_SH  2u
#define NET_RULES_BALANCE   0x10u

/* 1 = this copy is in a System Link / online game now (a session joined, hosted or being made). Any thread. */
int net_rules_networked(void);

/* This copy's own choices when it hosts: Allow MP Unlocks (remembered in player 1's profile, default off) and
 * Debug (only offered by a host that runs --debug; never remembered: None at each new hosting). */
void net_rules_host_unlocks_set(int on);
int net_rules_host_unlocks(void);
/* X Configure's row changed it (game thread): kept in player 1's profile too; ..._remembered: read again from
 * player 1's profile (the row on a new visit). */
void net_rules_host_unlocks_choose(int on);
int net_rules_host_unlocks_remembered(void);
void net_rules_host_debug_set(int level);
int net_rules_host_debug(void);
/* The flags this host sends with its rules (net_xnet, any thread): NET_RULES_UNLOCKS, the Debug level. */
uint8_t net_rules_flags(void);
/* A joiner heard the host's flags byte (any thread). */
void net_rules_heard(uint8_t flags);
/* The front end each frame (online_menus.c, game thread): hosting = this copy hosts a System Link / online
 * session (its choice read from player 1's profile once a session), in_session = any session (out of it the
 * heard rules are forgotten). */
void net_rules_session_frame(int hosting, int in_session, int in_match);
/* To-do 470: net_host_migrate 0x0025DD40, before and after it, on every copy: the copy that takes the game over keeps
 * the old host's Allow Aim Assist, Allow MP Unlocks and Auto Balance while that match lasts (in_match: the match or its
 * results board); then its own choices count. Debug starts at None there. */
void net_rules_host_moving(int in_match);
void net_rules_host_moved(void);

/* What this copy may use now (any thread): the Multiplayer unlocks cheat (to-do 404; a local match, or the host
 * allows it), the --debug tools (to-do 405; a local game, or the host's Debug lets this copy: Host = the host's
 * own copy, All = every copy). A joiner that has not heard the host yet: neither. */
int net_rules_unlocks_ok(void);
int net_rules_debug_ok(void);

#ifdef __cplusplus
}
#endif

#endif
