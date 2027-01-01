/* Text chat in online play (to-do 428; text_chat.c, text_chat_draw.cpp; docs/research/plans-after-1.2.0/428-text-chat.md). */
#ifndef TEXT_CHAT_H
#define TEXT_CHAT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The title port our chat datagrams name, beside the game's two (1000 the game, 1001 the search): net_xnet.c's deliver
 * hands them here, the game never sees them. */
#define TEXT_CHAT_PORT     1002
#define TEXT_CHAT_LETTERS  100                          /* letters in a line, whatever the sender's copy allows */
#define TEXT_CHAT_BYTES    (4 * TEXT_CHAT_LETTERS + 1)  /* ... as UTF-8, with the end */
#define TEXT_CHAT_NAME     36                           /* 16 letters as UTF-8 (VOICE_NAME) */
#define TEXT_CHAT_SHOW_S   10.0f                        /* a line stays this long (the user 2026-12-25) */
#define TEXT_CHAT_SHOWN    5                            /* ... this many at once */
#define TEXT_CHAT_OLD      10                           /* the open box shows the last ten */

/* ---- the game thread ---- */
void text_chat_frame(void);             /* every frame (beside voice_frame): where we are, resending, "got it" */
/* A datagram for our port from player `id` (his key's proof checked, a player in our lobby or match: net_xnet.c);
 * entry = his machine entry. Inside net_xnet_call, its lock held: calls nothing of net_xnet.h that takes it. */
void text_chat_on_datagram(uint32_t id, uint32_t entry, const uint8_t *data, int len);

/* ---- any thread ---- */
/* A line out: TEXT_CHAT_SENT, or why not (nothing sent then). team = only to our team. */
enum { TEXT_CHAT_SENT, TEXT_CHAT_EMPTY, TEXT_CHAT_TOO_FAST, TEXT_CHAT_NOT_HERE, TEXT_CHAT_NO_TEAM };
int  text_chat_send(const char *utf8, int team);
int  text_chat_online(void);            /* 0 not in an online lobby or match (or switched off), 1 the lobby, 2 a match */
int  text_chat_teams(void);             /* 1 = there is a team to write to (a match with teams) */

typedef struct {
    uint32_t serial;                    /* counts up; never 0 */
    char  name[TEXT_CHAT_NAME];         /* the sender's as this PC shows it, "" = this player's is not known */
    char  text[TEXT_CHAT_BYTES];        /* filtered, room codes as stars, by this PC's switches at this moment */
    int   team;                         /* the sender's: 0 SHC, 1 Tediz, -1 none */
    int   team_only, own;
    float age;                          /* seconds */
} TextChatLine;
/* The newest lines (at most max), oldest first; younger than max_age seconds when that is > 0. Muted players' are
 * left out. */
int  text_chat_lines(TextChatLine *out, int max, float max_age);

/* One character of UTF-8 at *p (moved on), 0 at the end or at a broken one. */
uint32_t text_chat_next(const char **p);
/* 1 = this character may be in a line (no control, invisible, right-to-left or combining ones). */
int  text_chat_char_ok(uint32_t c);
void text_chat_hide_codes(char *s);     /* room and reply codes in it as stars, when streamer mode is on */

/* The window thread: 1 = this key (going down) opens the box now: the Text Chat key, and Enter in a match (not in the
 * lobby, a menu, the pause or a box of the game's; not when Enter is another multiplayer key). */
int  text_chat_key(int vk);

/* ---- the overlay's thread, inside the ImGui frame (text_chat_draw.cpp) ---- */
int  text_chat_up(void);                /* lines to show without the box (any thread) */
void text_chat_draw(void *dev, unsigned w, unsigned h);
int  text_chat_box(void *dev, unsigned w, unsigned h);      /* the open box; 0 = close it */
void text_chat_cancel(void);            /* any thread: Esc, the text being written is dropped */

/* ---- the console (--debug) ---- */
void text_chat_stats(char *out, size_t n);
/* A modified copy's chat (tests): flood, long, broken, control, team, length, format. The datagrams sent, -1 unknown. */
int  text_chat_forge(const char *what);

#ifdef __cplusplus
}
#endif

#endif
