/* Votes on servers (to-do 430; votes.c): a majority of the players in an online or System Link game can put a player out,
 * skip the map, and pick the next one. Each its own switch of the host's (Configure Game, Server part), all off. */
#ifndef VOTES_H
#define VOTES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { VOTE_KICK, VOTE_SKIP, VOTE_MAP, VOTE_TYPES };

/* ---- the game thread ---- */
void votes_frame(void);                 /* every frame, beside text_chat_frame */
void votes_menu_frame(void);            /* the multiplayer menus, before the game's code: the voted map loaded (the host) */
int  votes_can_ask(int type);           /* in a match whose host allows it */
void votes_ask(int type, uint32_t target);      /* a player asks for a vote (Quick Options, the console) */
/* The players a vote could put out: this copy's own machine and the host left out; the count. */
typedef struct { uint32_t id; char name[36]; } VoteTarget;      /* UTF-8, the name filter applied */
int  votes_targets(VoteTarget *out, int max);

/* ---- from the network (net_xnet.c drain, its lock held: these only note what came) ---- */
#define VOTE_ASK_LEN    12
#define VOTE_STATE_LEN  25
void votes_ask_heard(uint32_t id, const uint8_t *p, int n);     /* the host: a player's ask or vote (his proof checked) */
void votes_state_heard(uint32_t host, const uint8_t *p, int n); /* a joiner: the host's word (host_order_ok) */

/* ---- any thread ---- */
enum { VR_NONE, VR_OFF, VR_BUSY, VR_WAIT, VR_EARLY, VR_FEW, VR_AGAIN, VR_GONE, VR_OVER, VR_SILENT, VR_COUNT };
typedef struct {
    int  running, result;               /* a vote runs; or it just ended: 1 passed, 2 not enough votes */
    int  type, yes, no, needed, left_s;
    int  voted;                         /* this copy voted: 1 yes, 2 no */
    int  about_me;                      /* the vote would put this copy out */
    char name[36];                      /* the player it is about */
    int  refused;                       /* VR_*: why this copy's ask was refused, for a few seconds */
    int  kicked;                        /* this copy was voted out of the match a moment ago */
    char map[4][64];                    /* the map vote: the names (the game's), the votes, this copy's pick (-1 none), the */
    int  count[4], pick, won;           /* winner once it is over (-1 while it runs) */
    int  waiting;                       /* over, and the host has not loaded the map yet */
} VotesView;
int  votes_view(VotesView *v);          /* 0 = nothing to show */
int  votes_key_down(int vk);            /* 7, 8, 9, 0: 1 = it answered a vote, the game does not get the key */
unsigned votes_pad(int port, unsigned dirs, int lb);    /* LB + a direction; the ones the game does not get (LB = 0x10) */

/* The console's `vote` (--debug, tests). */
void votes_text(char *out, size_t n);
void votes_console_ask(int type, uint32_t target);      /* asked for by the game thread's next frame */
int  votes_answer(int yes);             /* this copy votes yes or no; 0 = no vote it could vote in */
int  votes_pick(int k);                 /* ... for map 0-3 */
int  votes_map_open(void);              /* the host: a map vote now (tests); 0 = not the host of a game */

/* ---- votes_draw.cpp (the overlay's thread) ---- */
int  votes_draw_up(void);
void votes_draw(void *dev, unsigned w, unsigned h);

#ifdef __cplusplus
}
#endif

#endif
