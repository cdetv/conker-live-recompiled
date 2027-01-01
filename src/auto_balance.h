/* Auto Balance (to-do 434; auto_balance.c): even teams in matches with teams. */
#ifndef AUTO_BALANCE_H
#define AUTO_BALANCE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The setting (settings.ini auto_balance, Configure Game's "Auto Balance" row; off by default). */
int  auto_balance_chosen(void);
void auto_balance_choose(int on);
/* To-do 470 (net_rules.c): the old host's setting in force on the copy that took its game over; -1 = the own again. */
void auto_balance_keep(int on);

/* mp_settings_load 0x00292990 and the lobby's frames: the game's own Even Teams byte follows the setting. */
void auto_balance_apply(void);
/* ... and a map's record in this profile (+4), which the Details panel reads (0x00352A50, after it). */
void auto_balance_record(uint32_t rec);
/* The lobby's line after this machine's player was moved there: the side he is on now (0 / 1), -1 none (any thread). */
int  auto_balance_lobby_note(void);

/* mp_match_start 0x0025B170, before it: solo Dumbots' teams evened with the player counted. */
void auto_balance_match_start(void);

/* The host's online bots (net_bots.c plan_bots): the setup's bots a side (want) evened with the humans a side counted.
 * 1 = changed. */
int  auto_balance_plan(const int humans[2], int want[2], const int setup[2]);

/* Infection (to-do 439, infection.c), all on the game thread of the host or of a local game: everybody on the SHC side
 * (gm_match_setup: the slots are dealt, no character is made yet); a player or bot to `side` as the same kind of class, a
 * living one falls uncounted and comes back changed (1 = done or there already); he is dead and waits to respawn; the
 * last player who has joined, by the game's own order; one who joined after `order` to the Tediz. */
void auto_balance_all_shc(void);
int  auto_balance_move(int slot, int side);
int  auto_balance_waits(int slot);
int  auto_balance_last_joined(void);
void auto_balance_late_joiner(int order);

/* The game thread: every frame of a match (task_mp_update), and of the multiplayer menus. */
void auto_balance_frame(void);
void auto_balance_lobby_frame(void);

#ifdef __cplusplus
}
#endif

#endif
