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
int online_menus_pause_copy(void);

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

#ifdef __cplusplus
}
#endif

#endif
