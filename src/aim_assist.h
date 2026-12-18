/* The multiplayer aim assist on / off (to-do 378; aim_assist.c; docs/game-style-menus.md 18, conker-notes "the
 * multiplayer aim assist"). */
#ifndef AIM_ASSIST_H
#define AIM_ASSIST_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Game thread, the assist's wrapper (recomp_manual.c, 0x002F9FC0): the look record's character (rec +0x84). 1 = the
 * game's assist runs for it this frame, 0 = off (the wrapper skips it and zeroes its outputs). */
int aim_assist_frame(uint32_t chr);
/* ... and after the game's assist ran (esi = a): its pull's strength (+0x38 from a) scaled to the Xbox's 30 fps. */
void aim_assist_pull_xbox(uint32_t a);

/* The host's Allow Aim Assist for the game in progress (System Link / online; a local match ignores it).
 * host_set / host_allows: this copy's own choice when it hosts (sent to the peers by net_xnet); game_allows: what
 * this game uses (the host's own, or what a joiner heard; Off until heard); rules_heard: a joiner hears the host's
 * (any thread); session_frame: the front end each frame (hosting: the choice read from player 1's profile once a
 * session; out of any session: the heard one forgotten); host_choose: X Configure's row changed (kept in the
 * profile). */
void aim_assist_host_set(int allows);
int aim_assist_host_allows(void);
int aim_assist_game_allows(void);
void aim_assist_rules_heard(int on);
void aim_assist_session_frame(int hosting, int in_session);
void aim_assist_host_choose(int on);
/* This copy's choice as host, read again from player 1's profile (X Configure's row on a new visit). */
int aim_assist_host_remembered(void);
/* To-do 470 (net_rules.c): 1 = the choice heard from the host that leaves counts as this copy's for the rest of the
 * match; 0 = its own again. */
void aim_assist_host_keep(int on);
/* The folder of local player p's profile ("" none; game thread): net_rules.c keeps the host's other choices there. */
const char *aim_assist_profile_folder(int p);

/* Whether local player p's assist works now, and why not (game thread; the Quick Options row greys on 0 with
 * *host_off set). */
int aim_assist_state(int player, int *host_off);

/* The profile's two values (game thread): local player p's value for keyboard and mouse (kbm 1) or the controller
 * (*saved: the player has a profile to keep it in); a change written into that profile (-1 = no profile). */
int aim_assist_player_value(int player, int kbm, int *saved);
int aim_assist_player_set(int player, int kbm, int on);
/* A profile's values were written elsewhere (the Controls page, any thread): read them again. */
void aim_assist_profiles_changed(void);

/* The console's aimassist (tests): -1 = our own decision, 0 = off, 1 = on for every player (as
 * RECOMP_AIM_ASSIST=0 / 1); and a line per local player of what it is now and why. */
void aim_assist_force(int f);
void aim_assist_status(char *out, int n);

#ifdef __cplusplus
}
#endif

#endif
