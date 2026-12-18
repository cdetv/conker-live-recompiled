/* The server browser's link to the lobby server (to-do 367; the server: server/lobby, docs/lobby-server.md).
 *
 * One worker thread does every call, so the game and the overlay never wait on the network: a public host's
 * check-ins (POST /v1/host every `checkin` s while its game is listed, POST /v1/leave when it ends), the
 * Servers page's list (GET /v1/games?version=<ours> every `refresh` s while the page is open) and a pick's
 * room code (POST /v1/join). Calls go over IPv4 only (the server checks that a room code points at the
 * address that lists it, and the server also answers over IPv6, which Windows prefers): our own socket
 * and Windows' TLS (Schannel, part of Windows), no new library. The address: settings.ini [network]
 * lobby_url (RECOMP_LOBBY_URL), default https://api.berri.live (to-do 410; the same Worker
 * also answers at conker-live.berri-net.workers.dev); an http:// address (a
 * local test server) goes without TLS. Never logs a room code or an address.
 *
 * Native Linux: the same calls through the PC's own libcurl (libcurl.so.4), loaded at run time the first time the
 * browser is asked for (the user's pick, 2026-12-08); nothing ships with the game. Without it every call answers
 * LOBBY_UNSUPPORTED and the pages say the browser needs libcurl. */
#ifndef LOBBY_CLIENT_H
#define LOBBY_CLIENT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LOBBY_GAMES_MAX 64

typedef struct {
    char id[16];
    char name[32];                      /* "" when the host sent none */
    char map[40];
    char mode[40];                      /* "Objectives" / "Team Deathmatch" from this game; "" none */
    int  players, max;
    int  bots, password;                /* 1 = on / has one */
    /* Round 4 (the lobby's fields; an older lobby sends none: "" / -1 / 0): */
    char version[24];                   /* the host's game version */
    int  ping;                          /* estimated round trip in ms from the two rough places, -1 unknown */
    char region[4];                     /* the host's country ("NL"), "" unknown */
    int  state;                         /* LOBBY_STATE_* */
    int  left;                          /* a match's seconds left, -1 unknown */
    char srv[16];                       /* the server's own tag, the same every time it is hosted ("" none):
                                           favourites and recently played (2026-12-15) */
    int  measured;                      /* the Servers page's own: ping is the real one (net_ping.h) */
} LobbyGame;

enum { LOBBY_STATE_UNKNOWN = 0, LOBBY_STATE_LOBBY, LOBBY_STATE_MATCH };

enum { LOBBY_NONE = 0, LOBBY_BUSY, LOBBY_OK, LOBBY_ERROR, LOBBY_UNSUPPORTED, LOBBY_GONE };

/* 1 = the browser can work here (Windows). */
int lobby_supported(void);

/* The Servers page (any thread): watch the list while it is open (fetched now, then every `refresh` s);
 * ask again now (at most every 2 s); the latest list. Returns LOBBY_NONE (nothing asked yet), LOBBY_BUSY
 * (the first answer is on its way), LOBBY_OK (games / count / total as last fetched; age_ms since),
 * LOBBY_ERROR (no answer: why = a short English reason, may be NULL) or LOBBY_UNSUPPORTED. */
void lobby_list_watch(int on);
void lobby_list_refresh(void);
int  lobby_list_get(LobbyGame *games, int max, int *count, int *total, unsigned *age_ms, char *why, size_t nwhy);

/* A pick (any thread): ask for that game's room code; then LOBBY_BUSY, LOBBY_OK (code), LOBBY_GONE (off
 * the list), LOBBY_ERROR or LOBBY_UNSUPPORTED; LOBBY_NONE after lobby_join_cancel. */
void lobby_join_ask(const char *id);
int  lobby_join_result(char *code, size_t n);
void lobby_join_cancel(void);

/* A game's room code for its real ping (net_ping.h), beside a pick (any thread): asks the lobby once per game and
 * remembers it; at most LOBBY_CODES_PER_MIN a minute, so a pick always has room under the lobby's 10. A pick of a game
 * whose code is here needs no ask. LOBBY_BUSY (asked, or waiting its turn), LOBBY_OK (code), LOBBY_GONE / LOBBY_ERROR
 * (not asked again for 60 s), LOBBY_UNSUPPORTED. */
#define LOBBY_CODES_PER_MIN 6
int  lobby_code_for(const char *id, char *code, size_t n);

/* The host (game thread, every frame while hosting): what to list (on 0 = not listed: a leave goes out if it
 * was). Checked in at once when it turns on, then every `checkin` s (sooner when the players change, not
 * more than once a 6 s). */
typedef struct {
    int  on;
    char code[32];                      /* the room code */
    char name[32], map[40], mode[40];
    int  players, max, bots, password;
    int  state;                         /* LOBBY_STATE_*: in the lobby or in a match (round 4) */
    int  left;                          /* a match's seconds left, -1 unknown (not a reason to check in) */
} LobbyHost;
void lobby_host_set(const LobbyHost *h);
/* Where the listing stands (any thread): LOBBY_NONE (not public), LOBBY_BUSY (asking), LOBBY_OK (listed),
 * LOBBY_ERROR (refused or no answer: why = the server's error word or a short reason), LOBBY_UNSUPPORTED. */
int  lobby_host_status(char *why, size_t nwhy);

/* The lobby address in use (for the log: no secrets in it). */
const char *lobby_url(void);

#ifdef __cplusplus
}
#endif

#endif
