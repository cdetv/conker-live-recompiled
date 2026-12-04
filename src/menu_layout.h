/**
 * Menu Layout Updated (to-do 322; docs/menus-1.0.0.md section 1, report
 * docs/research/menus-1.0.0/d-saves-boards.md): menu_layout.c, the engine
 * side. Game 1-3's boards become Exit / Boss Rush / Play; any number of story
 * saves (save_list.h) are played, made and deleted through the game's own
 * slot code, saves 4 and up through one extra slot record of ours. Behind
 * settings_preview() (on since 0.9.0) and menu_layout = updated.
 *
 * Threads: the menu_layout_* calls marked "game thread" come from
 * recomp_manual.c's hooks; the rest (the Play page's API) from any thread,
 * the work itself done on the game thread at its next frame.
 */
#ifndef CONKER_MENU_LAYOUT_H
#define CONKER_MENU_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

#include "save_list.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --debug and menu_layout = updated (settings.ini, F2 > Extras; the
 * RECOMP_MENU_LAYOUT override). Any thread. */
int menu_layout_on(void);

/* ---- the Play page's API (any thread) ---- */

/* The story saves, lowest number first (save_list.h's values: money, tails,
 * chocolate, play time, the frame's part ...). A fresh look at saves\ when
 * rescan is nonzero (cached by file time; cheap). */
int menu_layout_saves(int rescan);
int menu_layout_save(int i, SaveInfo *out);
/* The save the cursor starts on (the one played last), its number; 0 none. */
int menu_layout_save_start(void);
/* The number New Game takes (the lowest free). */
int menu_layout_new_number(void);
/* A save's label in the game's Text language: the game's own slot words for
 * 1-3 ("Spiel 2"), "Game N" in that language's word for 4 and up (UTF-8). */
void menu_layout_save_label(int number, char *out, size_t n);

/* Asks the game thread to: play Game <number> at once (M2: A on a save),
 * start a new game (New Game: the lowest free number), delete Game
 * <number> (after the question; a copy goes to backups\ first, D4), or
 * show Game <number>'s values in the game's own slot frame (the Play
 * board's page; 0 = the game's own values again). Only at the main menu;
 * 1 = asked, 0 = refused (msg says why). The outcome: menu_layout_result. */
enum { ML_PLAY = 1, ML_NEW, ML_DELETE, ML_FRAME };
int menu_layout_ask(int what, int number, char *msg, size_t n);
/* The last request's outcome: 0 = still waiting, 1 = done, -1 = failed;
 * msg the line logged. */
int menu_layout_result(char *msg, size_t n);

/* Boss Rush's lock (D1, D5): 1 = unlocked (any save reached the final fight,
 * or the ending was seen; stays unlocked after a delete). */
int menu_layout_boss_unlocked(void);
/* The Debug menu's checkbox (overlay thread; not saved: off at every start):
 * Boss Rush unlocked for this run whatever the saves say. */
void menu_layout_boss_force_set(int on);
int  menu_layout_boss_force(void);

/* ---- the Play page (play_page.cpp; overlay thread unless said) ---- */

/* The save the game's frame shows under the Play page: a save's number, -1 the
 * empty frame (New Game highlighted), 0 Game 3's own. Taken at the game's next
 * frame; no result (unlike ML_FRAME). */
void menu_layout_frame_want(int number);
/* Each frame the page is up: the game side lays the frame out for it and
 * doesn't open it again. */
void menu_layout_page_alive(void);
/* The page closed with B: the board zooms out as after the game's own B. */
void menu_layout_page_back(void);
/* Any thread: 1 while the game is where the page belongs (Menu Layout Updated,
 * the Play board zoomed into); 0 = the page closes (a save started, the menu
 * left, the layout turned Original). */
int menu_layout_page_place(void);
/* The game's own "New Game" text (its slot page's, in its language; UTF-8),
 * "" until the page was seen. */
void menu_layout_new_game_word(char *out, size_t n);
/* play_page.cpp: opens the page (any thread); 0 when another menu is up. */
int play_page_open(void);

/* A command line for tests and the console ("saves list | play N | new |
 * delete N | frame N | finished"); the reply in msg. 0 = done or asked. */
int menu_layout_command(const char *line, char *msg, size_t n);

/* ---- hooks (recomp_manual.c, game thread) ---- */

/* game_title (to-do 290) after the game's callback for slot 0-2: dst the
 * guest UTF-16 text buffer (31 units), rgb the guest colour (3 floats). */
void menu_layout_title(uint32_t slot, uint32_t dst, uint32_t rgb);
/* The boards' camera update (sub_001FD0F0), before the game's: A on Exit
 * opens the quit question, A on a locked Boss Rush is refused with the
 * game's "can't" sound. */
void menu_layout_boards(void);
/* The main menu's update (sub_001FA7D0): before and after the game's. */
void menu_layout_menu_update(int after);
/* Pub Crawl's door for a board (pub_page_open): 1 = handled here (Exit,
 * Boss Rush), 0 = open the board's page as before. */
int menu_layout_pub_door(int board);
/* Once a frame (cheats_frame): requests, the story-finished marker. */
void menu_layout_frame(void);
/* The slot page's count / picture callbacks on the Play board: the guest
 * record they should read in place of Game 3's, 0 = Game 3's own. */
uint32_t menu_layout_frame_record(void);
/* 1 = the frame is the empty one (New Game highlighted): the play time
 * callback writes nothing. */
int menu_layout_frame_blank(void);
/* The front end's page draw (sub_00205340), just before it draws: the Play
 * page's layout of the game's frame and counts. */
void menu_layout_page_draw(uint32_t page);
/* The text draw's measure (sub_003D4F60) first after the money's callback:
 * the money figure's width (the Play page draws it centred so its right end
 * stays put by the chocolate). Ignored unless the Play page asked for it. */
void menu_layout_money_width(float w);

#ifdef __cplusplus
}
#endif

#endif
