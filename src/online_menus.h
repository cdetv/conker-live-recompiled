/* Online play in the game's own menus (to-do 66; plan docs/research/mp/66-online-menus-plan.md). */
#ifndef ONLINE_MENUS_H
#define ONLINE_MENUS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* From the multiplayer menus' dispatcher wrapper (sub_00235450), each frame: before the game's body
 * and after it. */
void online_menus_frame(void);
/* A System Link / online match runs, or its results board is still up (not the lobby). */
int online_menus_in_match(void);
/* To-do 378: the details panel's end (0x00201560's wrapper, before its body): in a System Link / online lobby's X
 * panel one more line, the host's Aim Assist. */
void online_menus_panel_end(void);
/* ... and its start (0x00200DB0's wrapper, after its body: the return address and edi as they were at the call):
 * the lobby's brief starts higher to make room for that line. */
void online_menus_panel_start(uint32_t ret, uint32_t panel);
void online_menus_after(void);

/* The text look-up wrapper (sub_003F9CB0): our word for (return address, key, the game's text or 0),
 * a guest wide string; 0 = the game's own. */
uint32_t online_menus_text(uint32_t ret, uint32_t key, uint32_t game_text);

/* The code entry: the keypad page (online_overlay.cpp, opened by X on the Join page, any thread;
 * 0 = another menu of ours is up) hands what was entered to the game thread (any thread); the
 * characters it takes; the console's `type` while it is up (1 = it was). */
int online_keypad_open(void);
int online_keypad_up(void);
int online_keypad_type(const char *text);
int online_keypad_enter(void);
void online_menus_code_entered(const char *text);
int online_menus_code_char(uint32_t c);

/* The multiplayer pause menu: item 2 (the hidden Xbox Live) shows as Copy Room Code when this game
 * has a code (1; the top band then shows it), and A on it copies the code (1 = done). */
int online_menus_pause_item(void);
/* To-do 486, streamer mode: 1 = room and reply codes shown as stars (settings.ini streamer_mode). */
int online_menus_streamer(void);
/* 1 = its "Hide Server Name" too (streamer_hide_name, only while streamer mode is on). */
int online_menus_streamer_name(void);
/* ... the code as shown then: each character a star, its dashes kept (in and out may be the same). */
void online_menus_hide_code(const char *in, char *out, size_t n);
int online_menus_pause_copy(void);
/* To-do 576, its Quit to Lobby row (the host's, above Quit): its key while it shows (0 = no row); the cursor is on it (1 / 0,
 * -1 only asks); the pause's presses (the question's Yes ends the match). */
uint32_t online_menus_lobby_row(void);
int online_menus_lobby_on(int on);
void online_menus_pause_input(void);

/* The lobby roster was drawn this frame (sub_00218F60_enter). */
void online_menus_roster_drawn(void);

/* Any thread (the overlay's lobby line, online_overlay.cpp): while the lobby's roster is on screen,
 * the game's room code (CODE: out; copied: "Copied" is showing) or why a host has none yet; copy it
 * (how: for the log). CODE_CLOSED: the code, and a warning that the router opened no port. */
enum { ONLINE_LOBBY_NONE, ONLINE_LOBBY_CODE, ONLINE_LOBBY_ASKING, ONLINE_LOBBY_CGNAT,
       ONLINE_LOBBY_NO_ADDRESS, ONLINE_LOBBY_CODE_CLOSED };
int online_menus_lobby_code(char *out, size_t n, int *copied);
void online_menus_lobby_copy(const char *how);

/* The reply code (to-do 66; docs/research/mp/66-reply-code-plan.md). The Join page (any thread): the
 * joiner's code while it is up (1; copied: "Copied" shows), copy it (how: for the log). The host's
 * lobby: take a reply code (text NULL = the clipboard; the console passes its own), paste = take the
 * clipboard's, and what the reply line under the roster says (ONLINE_REPLY_*). */
enum { ONLINE_REPLY_NONE, ONLINE_REPLY_CONNECTING, ONLINE_REPLY_NO_ANSWER, ONLINE_REPLY_BAD,
       ONLINE_REPLY_OTHER_ROOM, ONLINE_REPLY_OWN_CODE };
int online_menus_join_reply(char *out, size_t n, int *copied);
void online_menus_join_reply_copy(const char *how);
void online_menus_reply_take(const char *text, const char *how);
void online_menus_reply_paste(const char *how);
int online_menus_lobby_reply(void);
int online_menus_hosting(void);         /* this copy hosts a session */

/* The overlay (overlay.cpp): the lobby's room code line wants drawing; its frame (no menu of ours up). */
int online_overlay_wanted(void);
void online_overlay_frame(void *dev, unsigned w, unsigned h);
int online_overlay_click(int x, int y);     /* window thread: a left click (picture pixels) */

/* Configure's row builder (sub_00244870_enter): Max# Players 2..16 by one; Gamemode in Team
 * Deathmatch's place (to-do 363) and its value's words after the picker's draw (sub_00233F80: the
 * picker, the row's item). */
void online_menus_row_built(void);
void online_menus_picker_drawn(uint32_t self, uint32_t item);
/* sub_003D3E60 drew the map list Details panel's line (return 0x002019E1): "Swap After Victory"'s narrowed
 * letters back to the panel's scale. */
void online_menus_panel_label_drawn(void);

/* To-do 362: Max# Players' "may change" (sub_00290930 said no: 1 = yes, the host of an open session);
 * after mp_settings_load (sub_00292990); the waiting room / lobby (sub_0028CAF0) before (1 = this copy
 * was put out by the host: leaving now) and after. */
int online_menus_players_row_open(void);
void online_menus_settings_loaded(void);
int online_menus_lobby_before(void);
void online_menus_lobby_after(int put_out);
int online_menus_voted_out(unsigned ms);        /* to-do 430: out of a match by a vote, in the last ms */

/* To-do 367, the server browser (server_browser.cpp, lobby_client.c). The Servers row's switch
 * (on since 1.1.0; RECOMP_SERVERS_ROW=0: off); the fixed-list builder's entry (sub_002401F0_enter: the
 * Online menu gets Servers, Join, Host); a Servers pick (overlay thread: its room code and the password typed);
 * every frame (the frame timer: a Public game's listing); the lobby's line about the listing (any thread). */
int online_menus_servers_on(void);
void online_menus_list_built(void);
void online_menus_go_join(const char *code, const char *pw);
void online_menus_tick(void);
enum { ONLINE_PUBLIC_NONE, ONLINE_PUBLIC_WAITING, ONLINE_PUBLIC_ASKING, ONLINE_PUBLIC_LISTED,
       ONLINE_PUBLIC_REFUSED, ONLINE_PUBLIC_UNSUPPORTED };
int online_menus_public_status(char *why, size_t n);

/* To-do 367, the Servers page's join (overlay thread): how the pick's join goes underneath (ms: since the Join page
 * took it) and "back" (the game back on the Online menu, the cursor on Servers). */
enum { ONLINE_JP_NONE, ONLINE_JP_LOOKING, ONLINE_JP_ANSWERED, ONLINE_JP_JOINING, ONLINE_JP_PW_WRONG,
       ONLINE_JP_PW_NEEDED, ONLINE_JP_VERSION, ONLINE_JP_ROOM, ONLINE_JP_NOT_FOUND };
int online_menus_join_progress(unsigned *ms);
void online_menus_join_back(void);
/* To-do 367 round 4 (overlay thread): the Servers page on the Join page gave the join up (a refusal's OK, B while
 * joining): the join forgotten, the game left on its Join page under the page. */
void online_menus_join_stop(void);
/* Game thread (sub_0021B700, the Join page's cards): the Servers page sits on the Join page (draw none of them). */
int online_menus_servers_on_join(void);

/* To-do 367, X Configure's Password row (a Public game's host): the Configure list's entry (sub_00245E80_enter: A
 * on our row opens the keyboard); after the dispatcher (the keyboard asked); the keyboard's Done (overlay thread:
 * letters = on, empty = off); the password in use (any thread, "" none). */
void online_menus_list_input(void);
void online_menus_password_frame(void);
void online_menus_password_typed(const char *pw);
void online_menus_host_password(char *out, size_t n);
/* To-do 367 round 3, Configure Game's Server part: the Server Name keyboard's Done (overlay thread; "" = none: the
 * list shows "Public Game") and the name in use (any thread). */
void online_menus_name_typed(const char *name);
/* To-do 512, Configure Game's Presets: the name keyboard's first text and its Done (overlay thread; 0 = no letter or digit
 * in it); the console's save (1) / load (2) / delete (3) of a preset (any thread; 0 = the multiplayer menus aren't up). */
void online_menus_preset_name(char *out, size_t n);
int online_menus_preset_typed(const char *name);
int online_menus_preset_ask(int what, const char *name);
void online_menus_host_name(char *out, size_t n);
/* The Configure list's row builder 0x00244870 (its wrapper in recomp_manual.c): online_menus_row_built first (rows
 * of ours before this one), then 1 = leave this game row out (it belongs to the other part of Configure Game). */
int online_menus_row_skip(void);
/* The map list's hint line: 1 = the text is our "X Configure Game" (drawn smaller when it doesn't fit). */
int online_menus_is_cfg_hint(uint32_t text);

#ifdef __cplusplus
}
#endif

#endif
