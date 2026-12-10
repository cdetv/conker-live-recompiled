/* Room codes for online play (to-do 66, MP-5): a host's public address as a number.
 *
 * Format (version 2, numbers: user 2026-12-02; version 1 was six words). The payload is one big
 * integer, most significant field first:
 *   ip      32 bits  the host's IPv4 address XOR mask(key), so the code does not plainly show it
 *   portflg  1 bit   0 = the default port 3074, 1 = a 16-bit port follows
 *   port    16 bits  only when portflg = 1
 *   key     13 bits  the room key, random per hosting (1..8191); the game gets it as
 *                    settings.ini system_link_key (decimal)
 *   check    7 bits  hash of all the other fields and the format version
 * No port = 53 bits = 16 decimal digits, with a port = 69 bits = 21 digits, leading zeros kept.
 * Written in groups of four joined by "-": 4821-0937-5516-2048 (with a port the last group has 5).
 * mask(key) = mix32(key ^ 0xA5C3E1F7); check = bits 9..15 of a mix32 chain over the fields
 * (see room_code.c).
 *
 * Reading (room_join_parse) takes what a player types or pastes into the Join box:
 *   - a room code: its 16 or 21 digits, with any spaces or dashes between them;
 *   - or a plain address: a.b.c.d or a.b.c.d:port (Tailscale, ZeroTier, a forwarded port); no key.
 * Returns 0 on success, -1 on error with a short reason in *why (English, for the log; the menu
 * shows its own translated line).
 */
#ifndef ROOM_CODE_H
#define ROOM_CODE_H

#include <stddef.h>
#include <stdint.h>

#define ROOM_CODE_DEFAULT_PORT 3074
#define ROOM_KEY_MAX 8191u          /* keys are 1..ROOM_KEY_MAX (13 bits) */
#define ROOM_CODE_MAX_LEN 26        /* "dddd-dddd-dddd-dddd-ddddd" + NUL */

/* ip_be: the address as stored in sockaddr_in.sin_addr.s_addr (bytes a,b,c,d in memory order).
 * port: 0 or 3074 = the default (no port in the code), else 1..65535. key: 1..ROOM_KEY_MAX.
 * out gets the code, e.g. "4821-0937-5516-2048"; 0 on success, -1 if the arguments or n are bad. */
int room_code_make(uint32_t ip_be, uint16_t port, uint32_t key, char *out, size_t n);

/* A room code only. port is always filled in (3074 when the code has none). why may be NULL. */
int room_code_read(const char *code, uint32_t *ip_be, uint16_t *port, uint32_t *key,
                   const char **why);

/* What the Join box holds: a room code, or a plain IPv4 address with an optional :port (key 0 =
 * none, port 3074 when not given). */
int room_join_parse(const char *text, uint32_t *ip_be, uint16_t *port, uint32_t *key,
                    const char **why);

#endif
