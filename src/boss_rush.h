/*
 * The boss rush (to-do 243; docs/research/r5-big-cheats-checks.md "Second
 * round", docs/menus-1.0.0.md): the eight bosses back to back, each in its own
 * level through the warp's own code (debug_start_checkpoint 0x0009EEE0: the
 * save slot cleared, so a rush never writes the player's save; warp_frame reads
 * the player's options first), Conker's energy carried over, a death ends it.
 * Started from the Boss Rush board of Menu Layout Updated (to-do 322) through a
 * start page in the game's style, or the console's `bossrush`. Behind
 * settings_preview (on since 0.9.0).
 *
 * Switches: RECOMP_BOSSRUSH_LOG=1 ([BOSSRUSH] status lines: step, boss,
 * energy, bit; the steps themselves are always logged), RECOMP_BOSSRUSH_FROM=<n>
 * (a rush started without a number starts at boss n, 1-8: tests),
 * RECOMP_BOSSRUSH_HAND=x:y:z:angle (the Grim Reaper's hand puts him down there
 * at every boss, in place of each boss's own spot: tests; "off" = no hand).
 */
#ifndef CONKER_BOSS_RUSH_H
#define CONKER_BOSS_RUSH_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BOSS_RUSH_BOSSES 8

/* The start page ("Boss Rush": the Cutscenes toggle, Start, B back) over the
 * main menu: A on the unlocked Boss Rush board or Pub Crawl's window door
 * (menu_layout.c). Any thread. 1 = opened. */
int  boss_rush_open_page(void);

/* A rush is running (asked, in a fight, or on its way back to the menu). Any thread. */
int  boss_rush_running(void);

/* The console's `bossrush [start [<n>] | stop | state]`; msg = the reply.
 * Nonzero = a complaint. Any thread (the work is done on the game thread). */
int  boss_rush_command(const char *line, char *msg, size_t n);

/* ---- recomp_manual.c's hooks (game thread) ---- */

/* Once a frame, in cheats_frame before warp_frame (its warps start there). */
void boss_rush_frame(void);
/* At the frame's start, before world_update (next to Bat mode's swap): a fight's arrival removes
 * the characters its boss doesn't want there (to-do 338: the Big Big Guy's Clang). */
void boss_rush_frame_start(void);
/* To-do 341, any thread: the rush's time ("m:ss", no hundredths: the user's) while its timer shows,
 * 1; else 0 (the kit's HUD, game_page_hud, draws it at the bottom right). The leaderboard and the
 * result line keep m:ss.cc. */
int boss_rush_timer_text(char *buf, size_t n);
/* After every level load (0x002AADC0, the level loaded): a load runs whole
 * between two of boss_rush_frame's calls, so its count tells a warp's arrival. */
void boss_rush_level_loaded(uint32_t level);
/* The Grim Reaper's hand at a fight's arrival (the game's respawn scene, started
 * by us): at the level start's last steps (its call of 0x0012B1D0), or after a
 * scene that opens the level (never the game's own respawn path; the "skipped"
 * flag kept through it, to-do 331). */
void boss_rush_level_started(void);
/* cutscene_can_skip 0x0004FF00: 1 = skip the scene now with the game's own skip
 * (Cutscenes off during a rush; never the hand). */
int  boss_rush_skip_scene(void);
/* player_died 0x002CCD90 for the story player (eax 0): 1 = the rush ends here
 * (or a beaten boss hands over): the caller leaves out the game's death (no
 * life lost, no reload; the rush goes back to the main menu). */
int  boss_rush_player_died(void);

/* In recomp_manual.c (level warp): a warp to the checkpoint without the
 * "Warped" note. Game thread. */
void conker_WarpToCheckpointQuiet(int cp);

#ifdef __cplusplus
}
#endif

#endif /* CONKER_BOSS_RUSH_H */
