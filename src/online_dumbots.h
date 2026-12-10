/* The online "Dumbots" page in X Configure (to-do 364; online_dumbots.c). */
#ifndef ONLINE_DUMBOTS_H
#define ONLINE_DUMBOTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Configure's row builder (online_menus_row_built): Max# Players' value (its picker's +8) and, at the Reset
 * Defaults row's build (the rows' vector in esi), our Dumbots row first. */
void online_dumbots_players_row(uint32_t value);
void online_dumbots_before_reset_row(void);
/* The text look-up (online_menus_text): our row's label, the Welcome menu's "Dumbots" (0 = not ours). */
uint32_t online_dumbots_label(uint32_t ret, uint32_t key);

/* sub_00290A40 (the Dumbot Configure row's A: queues the page by name): 1 = our row's, the page is opened by
 * online_dumbots_after (the game's own queue is not used). */
int online_dumbots_pressed(void);

/* After the multiplayer menus' dispatcher (sub_00235450), each frame: opens the page, brings Configure back. */
void online_dumbots_after(void);

/* sub_0023E5D0 (a new setup's default teams, from dumbots_setup_load): 1 = the online setup was made here (a
 * copy of the solo setup, or bots of our own), skip the game's. */
int online_dumbots_defaults(void);

/* The host's online bots (net_bots.c, any time on the game thread): the online setup, if one was saved:
 * its bots per team (team 0 / team 1, at most 15 each, class kinds 1-6) and intelligence. 0 = none (the bots
 * fill every free place, as before). */
typedef struct {
    int n[2];
    uint8_t kind[2][15];
    int intelligence;
} OnlineBotsSetup;
int online_dumbots_setup(OnlineBotsSetup *out);

#ifdef __cplusplus
}
#endif

#endif
