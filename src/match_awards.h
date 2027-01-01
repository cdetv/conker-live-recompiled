/* Match awards and streaks (to-do 510): match_awards.c counts and decides, match_awards_draw.cpp draws. */
#ifndef MATCH_AWARDS_H
#define MATCH_AWARDS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The awards' numbers in the host's message: fixed, a new one goes at the end. */
enum { MA_KILLS = 0, MA_DEATHS = 1, MA_LIFE = 2, MA_STREAK = 3, MA_COUNT };

/* The game thread. */
void match_awards_frame(void);          /* task_mp_update's wrapper, every frame */
void match_awards_reset(void);          /* gm_match_setup: a new match */

/* Any thread. */
#define MATCH_AWARDS_MSG 64             /* room for the host's message (2 + 6 an award) */
int  match_awards_fill(uint8_t *out, int cap);              /* the host's message (net_xnet.c); 0 = nothing to say */
void match_awards_heard(const uint8_t *p, int len);         /* ... on a joiner */

typedef struct { int kind, value; char name[64]; } MatchAward;  /* value: a count, or MA_LIFE's seconds */
int  match_awards_board(MatchAward out[MA_COUNT]);          /* the results screen's lines, 0 = not up */
/* A view's big message: 0 = none; *spree 1 Killing spree, 2 Unstoppable; *age seconds since. */
int  match_awards_big(int view, int *views, int *spree, float *age);
#define MATCH_AWARDS_BIG_S 2.5f

int  match_awards_line(int n, char *out, size_t size);      /* the console's `awards`, line by line; 0 = no more */

/* match_awards_draw.cpp, the overlay thread. */
int  match_awards_up(void);
void match_awards_draw(void *dev, unsigned w, unsigned h);

#ifdef __cplusplus
}
#endif

#endif
