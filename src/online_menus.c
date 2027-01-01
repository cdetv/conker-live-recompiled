/* Online play in the game's own menus (to-do 66, the user's flow 2026-12-03 / answers 2026-12-02;
 * plan docs/research/mp/66-online-menus-plan.md). Only while System Link is on (net_system_link()).
 *
 * Names (plan section 1): the multiplayer Welcome menu's "System Link" item, the System Link menu's
 * title and its "Join Game" / "Create" items read Online / Join / Host. The game has those words in
 * all six languages already (Menus keys XBLTEXT_MAINMENU_ONLINE 0x1AC, XBLTEXT_AFRIEND_Join 0x1C1,
 * FT_Misc_Host 0x2FB), so no text of ours: the menus copy their words from the text table
 * [0x00849800] (one pointer a key, built at boot in the player's language) by key, and we point the
 * old keys' entries at the new words: 0xC8 (Welcome item) and 0x118 (menu title, the Join page's
 * band) <- 0x1AC, 0x11A <- 0x1C1, 0x119 <- 0x2FB. The item tables keep their keys, so the Welcome
 * menu's Xbox Live cut (sub_00236030_enter checks 0xC9 / 0xC8) is unchanged.
 *
 * Join by room code or address (plan sections 2-3; the user: Join "allows you to enter room code";
 * joins straight away, 2026-12-02): on the Join page (state 0x10, no session) X, the game's "Create"
 * plate, reads "Enter Code" and opens our keypad page (online_overlay.cpp: a phone layout with . and -,
 * the user 2026-12-02, replacing the game's New Profile keyboard of the first build). What it enters
 * reaches the game thread (online_menus_code_entered) and is read with room_join_parse(); the
 * network's search then also goes to that address (net_xnet_join_set); once the host there has
 * answered (net_xnet_join_host), its row in the found table (the XNADDR's abEnet holds 02 4B + its
 * id) is selected and A pressed for the player, so the game's own join runs. The page's title
 * ("No matches found" otherwise) says what is going on: looking, not found after 10 s, refused.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>                     /* getenv: without it C takes it for an int and cuts the
                                           64-bit pointer (a crash at boot, 2026-12-02) */
#include <string.h>
#ifndef _WIN32
#include <intrin.h>                     /* _InterlockedExchange (src/compat/posix) */
#include "game_window_posix.h"          /* the clipboard and the window's focus (to-do 390) */
#endif

#include "recomp_types.h"
#include "custom_maps.h"                /* to-do 444 */
#include "menu_page.h"
#include "net_xnet.h"
#include "room_code.h"
#include "ui_text.h"
#include "online_menus.h"
#include "online_dumbots.h"
#include "lobby_client.h"
#include "server_browser.h"
#include "net_bots.h"
#include "quick_options.h"
#include "aim_assist.h"                 /* to-do 378: Allow Aim Assist, the lobby's X panel line */
#include "net_rules.h"                  /* to-dos 404 / 405: Allow MP Unlocks, Debug */
#include "game_modes.h"                 /* to-do 427: Free for All in the Gamemode row */
#include "auto_balance.h"               /* to-do 434 */
#include "votes.h"                      /* to-do 430: the voted map */
#include "mp_presets.h"                 /* to-do 512 */
#include "mp_shared_config.h"
#include "settings.h"                   /* settings_debug_launch: the Debug row only for a --debug host */

#define TEXT_TABLE    0x00849800u       /* -> one guest pointer per text key */
#define MP_STATE      0x00849B84u       /* the multiplayer front end's state */
#define ST_WELCOME    0x00u
#define ST_ONLINE     0x0Fu             /* the System Link (Online) menu */
#define ST_JOIN       0x10u             /* the Join page, then the lobby */
#define SESSION       0x00863D08u       /* 0 none, 1 joining, 2 lobby, 3 match, 4 leaving, 5 Create */
#define MENU_BITS     0x00776238u       /* this frame's menu presses (+ 0x0077623C, 0x00776240) */
#define BIT_A         0x10u
#define BIT_B         0x20u
#define BIT_X         0x1000u
#define BITS_UPDOWN   0x3u              /* up 1, down 2 */
#define FOUND_ROWS    0x00863D40u       /* 12 rows of 0x68: +0x0C host name, +0x44 host XNADDR */
#define FOUND_ROW     0x68u
#define FOUND_SEL     0x00862C58u       /* the selected row (byte) */
#define GAME_LANGUAGE 0x007FA1DCu       /* 0/1 English, 2 ja, 3 de, 4 fr, 5 es, 6 it */
#define KEY_HOST      0x005F887Cu       /* L"XBLTEXT_HOST": the Join page's X plate ("Create") */
#define RET_PLATE     0x0020151Eu       /* the plate's text look-up returns here */
#define FIND_MS       10000u            /* no answer from the address in this long: not found */
#define GAME_TYPE_ADDR 0x00863D04u      /* 1 local, 2 System Link, 3 Live (GAME_TYPE below) */
#define HOST_FLAG_ADDR 0x00862C5Cu      /* this copy hosts the session (HOST_FLAG below) */
#define DUMBOTS_FLAG  0x00862998u       /* the Dumbots flag (solo Dumbots' map list) */
#define KEY_CFG_HINT  0x005FA614u       /* L"ARENA_Configure": the map list's hint line (0x0023FF70) */

static const struct { uint16_t to, from; } k_names[] = {
    { 0x0C8, 0x1AC },                   /* Welcome "System Link" -> "Online" */
    { 0x118, 0x1AC },                   /* the System Link menu's title / Join page band */
    { 0x11A, 0x1C1 },                   /* "Join Game" -> "Join" */
    { 0x119, 0x2FB },                   /* "Create" -> "Host" */
};

/* Our words, translated in lang\*.txt (check_lang.py finds the N_). */
enum { W_ENTER_CODE, W_BOX_TITLE, W_LOOKING, W_NOT_FOUND, W_BAD, W_ROOM, W_VERSION,
       W_COPY_CODE, W_COPIED, W_ROOM_CODE, W_NO_ANSWER, W_GAMEMODE, W_MAP, W_KICKED, W_SWAP_VICTORY,
       W_SERVERS, W_PW_WRONG, W_PW_NEEDED, W_PASSWORD, W_OFF, W_ON,
       W_QUICK_OPTIONS, W_ALLOW_AIM, W_AIM_LINE, W_NEED_CODE, W_BLOCKED, W_ALLOW_UNLOCKS, W_DEBUG, W_DEBUG_NONE,
       W_DEBUG_HOST, W_DEBUG_ALL, W_FFA, W_KILL_LIMIT, W_GG, W_GG_ORDER, W_NORMAL, W_REVERSE, W_ABILITIES,
       W_SERVER, W_PUBLIC, W_SERVER_NAME, W_PUBLIC_GAME, W_CFG_HINT, W_QUICK_MATCH,
       W_AUTO_BALANCE, W_STREAMER, W_HIDE_NAME,
       W_MUT_HEADS, W_MUT_GRAVITY, W_MUT_ONE_SHOT, W_MUT_VAMPIRE,       /* in GM_MUT_*'s order */
       W_INFECTION, W_INF_START, W_INF_ONE, W_INF_QUARTER, W_INF_THIRD, W_INF_HALF,     /* to-do 439 */
       W_JUGGERNAUT, W_JUG_POINTS,                                                      /* to-do 523 */
       W_SET, W_SET_SNIPERS, W_SET_MELEE, W_SET_EXPLOSIVES, W_SET_PISTOLS, W_SET_AUTOMATICS,    /* in GM_SET_*'s order */
       W_PRESETS, W_PS_SAVE, W_PS_DELETE, W_PS_LOADED, W_PS_SAVED, W_PS_ASK_DELETE, W_PS_ASK_REPLACE, W_PS_FULL, W_PS_FAILED,
       W_VOTE_MAP, W_VOTE_SKIP, W_VOTE_KICK, W_KICKED_VOTE, W_MUTATORS, W_INF_INSTANT, W_FRIENDLY,
       W_CTF, W_ONE_FLAG, W_TOWER_HOLD, W_FRONT_LINE, W_THREE_TOWERS, W_ATTACK,         /* a custom map's Gamemode row */
       W_QUIT_LOBBY, W_QUIT_MENU, W_QL_TITLE, W_QL_MSG,                                 /* to-do 576 */
       W_COUNT };
static const char *const k_words[W_COUNT] = {
    N_("Enter Code"),
    N_("Room code or address"),
    N_("Looking for the game..."),
    N_("No game found at that code"),
    N_("That is not a room code or an address"),
    N_("That game has another room code"),
    N_("That game runs another version"),
    N_("Copy Room Code"),
    N_("Copied"),
    N_("Room code"),
    N_("No answer yet: send the host your reply code"),
    N_("Gamemode"),                     /* to-do 363: X Configure's row in Team Deathmatch's place */
    N_("Map"),                          /* ... its value for the map's own game */
    N_("The host lowered the player limit"),   /* to-do 362: a player put out of the lobby */
    N_("Swap After Victory"),           /* the game's "Swap After VC" (Configure, the map list's Details) */
    N_("Servers"),                      /* to-do 367: the Online menu's row above Join / Host */
    N_("Wrong password"),               /* ... the Join page's title when the host refused the password */
    N_("That game has a password"),     /* ... refused with no password (a room code typed on the keypad) */
    N_("Password"),                     /* ... X Configure's row for a Public game's password (the user 2026-12-05) */
    N_("Off"),                          /* ... its values */
    N_("On"),
    N_("Quick Options"),                /* to-do 376: the multiplayer pause's "Controller" */
    N_("Allow Aim Assist"),             /* to-do 378: the host's X Configure row */
    N_("Aim Assist"),                   /* to-do 378: the lobby's X panel line (the host's choice) */
    N_("That game needs its room code"),   /* to-do 381: an address with no code, from outside its network */
    N_("That game has blocked this connection"),   /* to-do 385: put out for that session (or a player on this
                                                      internet connection was); no apostrophe: the band's font has
                                                      none ("game's" showed "game s") */
    N_("Allow MP Unlocks"),             /* to-do 404: the host's X Configure row */
    N_("Debug"),                        /* to-do 405: the host's X Configure row (a --debug host) */
    N_("None"),                         /* ... its values: nobody, */
    N_("Host"),                         /* ... the host's own game, */
    N_("All"),                          /* ... every player's */
    N_("Free for All"),                 /* to-do 427: the Gamemode row's third value */
    N_("Kill Limit"),                   /* ... its row (shown with Free for All) */
    N_("Gun Game"),                     /* to-do 425: the Gamemode row's fourth value */
    N_("Weapon Order"),                 /* ... its rows (shown with Gun Game): the order of the weapons */
    N_("Normal"),                       /* ... its values */
    N_("Reverse"),
    N_("Abilities"),                    /* ... the Med Gun and the Hacker for everyone (On / Off) */
    N_("Server"),                       /* to-do 367 round 3: Configure Game's two parts, "Server" and "Map" */
    N_("Public"),                       /* ... the Server part's rows (the Host Game page's words) */
    N_("Server Name"),
    N_("Public Game"),                  /* ... the name a Public game with none gets */
    N_("X Configure Game"),             /* ... the map list's hint (the game's "X Configure"): keep the X first, the
                                           button's picture goes over it */
    N_("Quick Match"),                  /* to-do 240: the Online menu's first row (joins the best public game) */
    N_("Auto Balance"),                 /* to-do 434: Configure Game's row (even teams) */
    N_("Streamer Mode"),                /* to-do 486: Configure Game's Server part (F2's setting) */
    N_("Hide Server Name"),             /* ... its second row, shown while that is on */
    N_("Big Heads"),                    /* to-do 511: Configure Game's party mutators (Map part), each Off / On */
    N_("Low Gravity"),
    N_("One Shot"),                     /* ... every hit kills */
    N_("Vampire"),                      /* ... a kill heals */
    N_("Infection"),                    /* to-do 439: a value of the Gamemode row */
    N_("Infected at Start"),            /* ... its row: how many begin as Tediz */
    N_("One player"),                   /* ... its values */
    N_("One in four"),
    N_("One in three"),
    N_("Half"),
    N_("Juggernaut"),                   /* to-do 523: a value of the Gamemode row */
    N_("Points to Win"),                /* ... its row (Off, 5-50) */
    N_("Weapon Set"),                   /* to-do 438: Configure Game's row with Free for All and Team Deathmatch */
    N_("Snipers"),                      /* ... its values after "Normal" */
    N_("Melee"),
    N_("Explosives"),
    N_("Pistols"),
    N_("Automatics"),
    [W_VOTE_MAP] = N_("Map Vote"),
    [W_VOTE_SKIP] = N_("Vote Skip"),
    [W_VOTE_KICK] = N_("Vote Kick"),    /* to-do 430: Configure Game's Server part */
    [W_KICKED_VOTE] = N_("The players voted you out"),  /* ... the lobby's message box for him */
    [W_PRESETS] = N_("Presets"),        /* to-do 512: Configure Game's third part, its rows and what they say */
    [W_PS_SAVE] = N_("Save Current Settings"),
    [W_PS_DELETE] = N_("Delete a Preset"),
    [W_PS_LOADED] = N_("Loaded"),
    [W_PS_SAVED] = N_("Saved"),
    [W_PS_ASK_DELETE] = N_("Delete? Press again"),      /* (in the preset's own row, for a few seconds) */
    [W_PS_ASK_REPLACE] = N_("Replace? Press again"),
    [W_PS_FULL] = N_("16 presets at most"),
    [W_PS_FAILED] = N_("Could not be saved"),
    [W_INF_INSTANT] = N_("Instant Infection"),  /* to-do 439: Infection's second row, Off / On */
    [W_FRIENDLY] = N_("Friendly Fire"),         /* to-do 550: a row with every mode that has friends in it, Off / On */
    [W_MUTATORS] = N_("Mutators"),      /* to-do 511: the Map part's button to the four switches' own page */
    [W_CTF] = N_("Capture the Flag"),             /* a custom map's Gamemode row, for the original maps' "Map" */
    [W_ONE_FLAG] = N_("One Flag"),                     /* ... T.M.S. Spamono's rules: one flag, both teams want it */
    [W_FRONT_LINE] = N_("Front Line"),  /* ... Castle Von Tedistein's: four pads in a row, then the enemy base */
    [W_THREE_TOWERS] = N_("Three Towers"),      /* ... Three Towers': the towers in a row, then the enemy's core */
    [W_ATTACK] = N_("Attack and Defend"),       /* ... a mode of ours for custom maps with goals (attack.c) */
    [W_TOWER_HOLD] = N_("Tower Hold"),                   /* ... The Ditch's: one flag, brought to four towers */
    [W_QUIT_LOBBY] = N_("Quit to Lobby"),   /* to-do 576: the host's row in the multiplayer pause, above ... */
    [W_QUIT_MENU] = N_("Quit to Menu"),     /* ... the game's "Quit", for everyone */
    [W_QL_TITLE] = N_("Quit to Lobby?"),    /* ... its question */
    [W_QL_MSG] = N_("The match ends for everyone"),
};

#define WORD_UNITS 96u                  /* wide characters a word may take, with its end */
#define OFF_WORDS  128u
#define OFF_TDM    (OFF_WORDS + 2u * WORD_UNITS * W_COUNT)  /* the game's "Team Deathmatch", copied */
#define OFF_GM     (OFF_TDM + 2u * WORD_UNITS)              /* our Gamemode picker (0x1C bytes) */
#define OFF_REF    (OFF_GM + 0x20u)                         /* "Special Ordnance" (the Details panel's widest) */
#define OFF_MEAS   (OFF_REF + 2u * 32u)                     /* the measure's width and height */
#define OFF_AA_OBJ (OFF_MEAS + 8u)                          /* to-do 378: Allow Aim Assist's checkbox (0x10) */
#define OFF_AA_ROW (OFF_AA_OBJ + 0x10u)                     /* ... its row {object, key, callback, flags} */
#define OFF_AA_KEY (OFF_AA_ROW + 0x10u)                     /* ... its key: a wide string no game text has */
#define OFF_AA_VAL (OFF_AA_KEY + 0x40u)                     /* ... the checkbox's byte */
#define OFF_AA_AT  (OFF_AA_VAL + 4u)                        /* the X panel line's place (x, y) */
#define OFF_MU_OBJ (OFF_AA_AT + 8u)                         /* to-do 404: Allow MP Unlocks' checkbox (0x10) */
#define OFF_MU_ROW (OFF_MU_OBJ + 0x10u)                     /* ... its row */
#define OFF_MU_KEY (OFF_MU_ROW + 0x10u)                     /* ... its key */
#define OFF_MU_VAL (OFF_MU_KEY + 0x40u)                     /* ... the checkbox's byte */
#define OFF_DB_OBJ (OFF_MU_VAL + 4u)                        /* to-do 405: Debug's picker (0x1C) */
#define OFF_DB_ROW (OFF_DB_OBJ + 0x20u)                     /* ... its row */
#define OFF_DB_KEY (OFF_DB_ROW + 0x10u)                     /* ... its key */
#define OFF_DB_VAL (OFF_DB_KEY + 0x40u)                     /* ... the picker's byte (NET_DEBUG_*) */
#define OFF_GS_ROW (OFF_DB_VAL + 4u)                        /* to-do 424: solo Dumbots' Gamemode row */
#define OFF_GS_VAL (OFF_GS_ROW + 0x10u)                     /* ... its picker's byte (1 = Team Deathmatch) */
#define OFF_TABLE  (OFF_GS_VAL + 4u)                        /* to-do 367: the Online menu's rows, ours */
#define OFF_PWPICK (OFF_TABLE + 0x40u)                      /* ... X Configure's Password picker (0x1C bytes) */
#define OFF_PWROW  (OFF_PWPICK + 0x20u)                     /* ... its row {object, key, may change, flags} */
#define OFF_PWKEY  (OFF_PWROW + 0x10u)                      /* ... its key, a wide string of ours */
#define OFF_PWVAL  (OFF_PWKEY + 0x40u)                      /* ... its value byte (0 Off, 1 On) */
#define OFF_GMV    (OFF_PWVAL + 0x10u)                      /* to-do 427: the Gamemode picker's own byte (0 Map, 1 Team
                                                               Deathmatch, 2 Free for All) */
#define OFF_KL_OBJ (OFF_GMV + 4u)                           /* ... Kill Limit's picker (0x1C bytes) */
#define OFF_KL_ROW (OFF_KL_OBJ + 0x20u)                     /* ... its row */
#define OFF_KL_KEY (OFF_KL_ROW + 0x10u)                     /* ... its key */
#define OFF_KL_VAL (OFF_KL_KEY + 0x40u)                     /* ... its byte (0 Off, 5-50) */
#define OFF_GO_OBJ (OFF_KL_VAL + 4u)                        /* to-do 425: Gun Game's Weapon Order picker (0x1C) */
#define OFF_GO_ROW (OFF_GO_OBJ + 0x20u)                     /* ... its row */
#define OFF_GO_KEY (OFF_GO_ROW + 0x10u)                     /* ... its key */
#define OFF_GO_VAL (OFF_GO_KEY + 0x40u)                     /* ... its byte (0 Normal, 1 Reverse) */
#define OFF_AB_OBJ (OFF_GO_VAL + 4u)                        /* ... Abilities' picker (0x1C) */
#define OFF_AB_ROW (OFF_AB_OBJ + 0x20u)                     /* ... its row */
#define OFF_AB_KEY (OFF_AB_ROW + 0x10u)                     /* ... its key */
#define OFF_AB_VAL (OFF_AB_KEY + 0x40u)                     /* ... its byte (0 Off, 1 On) */
#define OFF_CS_OBJ (OFF_AB_VAL + 4u)                        /* to-do 367 round 3: Configure Game's "Server" (button) */
#define OFF_CS_ROW (OFF_CS_OBJ + 0x10u)                     /* ... its row */
#define OFF_CS_KEY (OFF_CS_ROW + 0x10u)                     /* ... its key */
#define OFF_CM_OBJ (OFF_CS_KEY + 0x40u)                     /* ... its "Map" (button) */
#define OFF_CM_ROW (OFF_CM_OBJ + 0x10u)
#define OFF_CM_KEY (OFF_CM_ROW + 0x10u)
#define OFF_PU_OBJ (OFF_CM_KEY + 0x40u)                     /* ... the Server part's Public (checkbox, 0x10) */
#define OFF_PU_ROW (OFF_PU_OBJ + 0x10u)
#define OFF_PU_KEY (OFF_PU_ROW + 0x10u)
#define OFF_PU_VAL (OFF_PU_KEY + 0x40u)
#define OFF_NM_OBJ (OFF_PU_VAL + 4u)                        /* ... its Server Name (a picker that never moves, 0x1C) */
#define OFF_NM_ROW (OFF_NM_OBJ + 0x20u)
#define OFF_NM_KEY (OFF_NM_ROW + 0x10u)
#define OFF_NM_VAL (OFF_NM_KEY + 0x40u)
#define OFF_BL_OBJ (OFF_NM_VAL + 4u)                        /* to-do 434: Auto Balance's checkbox (0x10) */
#define OFF_BL_ROW (OFF_BL_OBJ + 0x10u)
#define OFF_BL_KEY (OFF_BL_ROW + 0x10u)
#define OFF_BL_VAL (OFF_BL_KEY + 0x40u)
#define OFF_SM_OBJ (OFF_BL_VAL + 4u)                        /* to-do 486: Streamer Mode's checkbox (0x10) */
#define OFF_SM_ROW (OFF_SM_OBJ + 0x10u)
#define OFF_SM_KEY (OFF_SM_ROW + 0x10u)
#define OFF_SM_VAL (OFF_SM_KEY + 0x40u)
#define OFF_HN_OBJ (OFF_SM_VAL + 4u)                        /* ... Hide Server Name's */
#define OFF_HN_ROW (OFF_HN_OBJ + 0x10u)
#define OFF_HN_KEY (OFF_HN_ROW + 0x10u)
#define OFF_HN_VAL (OFF_HN_KEY + 0x40u)
#define OFF_MT     (OFF_HN_VAL + 4u)                        /* to-do 511: the four mutators' pickers, OFF_MT_SIZE each: */
#define OFF_MT_SIZE 0x74u
#define OFF_MT_OBJ(i) (OFF_MT + OFF_MT_SIZE * (uint32_t)(i))    /* ... the picker (0x1C) */
#define OFF_MT_ROW(i) (OFF_MT_OBJ(i) + 0x20u)               /* ... its row */
#define OFF_MT_KEY(i) (OFF_MT_ROW(i) + 0x10u)               /* ... its key */
#define OFF_MT_VAL(i) (OFF_MT_KEY(i) + 0x40u)               /* ... its byte (0 Off, 1 On) */
#define OFF_END_511 OFF_MT_OBJ(GM_MUTS)
#define OFF_WS_OBJ OFF_END_511                              /* to-do 438: Weapon Set's picker (0x1C) */
#define OFF_WS_ROW (OFF_WS_OBJ + 0x20u)                     /* ... its row */
#define OFF_WS_KEY (OFF_WS_ROW + 0x10u)                     /* ... its key */
#define OFF_WS_VAL (OFF_WS_KEY + 0x40u)                     /* ... its byte (GM_SET_*) */
#define OFF_IS_OBJ (OFF_WS_VAL + 4u)                        /* to-do 439: Infected at Start's picker (0x1C) */
#define OFF_IS_ROW (OFF_IS_OBJ + 0x20u)                     /* ... its row */
#define OFF_IS_KEY (OFF_IS_ROW + 0x10u)                     /* ... its key */
#define OFF_IS_VAL (OFF_IS_KEY + 0x40u)                     /* ... its byte (0 one player .. 3 half) */
#define OFF_JP_OBJ (OFF_IS_VAL + 4u)                        /* to-do 523: Points to Win's picker (0x1C) */
#define OFF_JP_ROW (OFF_JP_OBJ + 0x20u)                     /* ... its row */
#define OFF_JP_KEY (OFF_JP_ROW + 0x10u)                     /* ... its key */
#define OFF_JP_VAL (OFF_JP_KEY + 0x40u)                     /* ... its byte (0 Off, 5-50) */
#define OFF_TK_OBJ (OFF_JP_VAL + 4u)                        /* Team Deathmatch's Kill Limit: its picker (0x1C) */
#define OFF_TK_ROW (OFF_TK_OBJ + 0x20u)                     /* ... its row */
#define OFF_TK_KEY (OFF_TK_ROW + 0x10u)                     /* ... its key */
#define OFF_TK_VAL (OFF_TK_KEY + 0x40u)                     /* ... its byte (0 Off, 5-100) */
#define OFF_END_438 (OFF_TK_VAL + 4u)
#define OFF_PS     OFF_END_438                              /* to-do 512: the presets' buttons, OFF_PS_SIZE each: */
#define OFF_PS_SIZE 0xA0u
#define OFF_PS_OBJ(k) (OFF_PS + OFF_PS_SIZE * (uint32_t)(k))    /* ... the button (0x10) */
#define OFF_PS_ROW(k) (OFF_PS_OBJ(k) + 0x10u)               /* ... its row */
#define OFF_PS_KEY(k) (OFF_PS_ROW(k) + 0x10u)               /* ... its key */
#define OFF_PS_NAME(k) (OFF_PS_KEY(k) + 0x40u)              /* ... a preset's name (32 wide characters) */
enum { PS_PART, PS_SAVE, PS_DELETE, PS_FIRST };             /* "Presets", the two actions, then the presets */
#define OFF_END_512 OFF_PS_OBJ(PS_FIRST + MP_PRESETS_MAX)
#define OFF_VT     OFF_END_512                              /* to-do 430: the votes' checkboxes (0 map, 1 skip, 2 kick): */
#define OFF_VT_OBJ(i) (OFF_VT + 0x64u * (uint32_t)(i))      /* ... the checkbox (0x10) */
#define OFF_VT_ROW(i) (OFF_VT_OBJ(i) + 0x10u)
#define OFF_VT_KEY(i) (OFF_VT_ROW(i) + 0x10u)
#define OFF_VT_VAL(i) (OFF_VT_KEY(i) + 0x40u)
#define OFF_END_430 OFF_VT_OBJ(3)
#define OFF_MB_OBJ OFF_END_430                              /* to-do 511: the Mutators button (0x10) */
#define OFF_MB_ROW (OFF_MB_OBJ + 0x10u)
#define OFF_MB_KEY (OFF_MB_ROW + 0x10u)
#define OFF_II_OBJ (OFF_MB_KEY + 0x40u)                     /* to-do 439: Instant Infection's picker (0x1C) */
#define OFF_II_ROW (OFF_II_OBJ + 0x20u)
#define OFF_II_KEY (OFF_II_ROW + 0x10u)
#define OFF_II_VAL (OFF_II_KEY + 0x40u)
#define OFF_FF_OBJ (OFF_II_VAL + 4u)                        /* to-do 550: Friendly Fire's picker (0x1C) */
#define OFF_FF_ROW (OFF_FF_OBJ + 0x20u)
#define OFF_FF_KEY (OFF_FF_ROW + 0x10u)
#define OFF_FF_VAL (OFF_FF_KEY + 0x40u)
#define OFF_QL_KEY (OFF_FF_VAL + 4u)                        /* to-do 576: the pause's Quit to Lobby row, its key */
#define BLOCK      (OFF_QL_KEY + 0x40u)

static uint32_t s_block;                /* our guest block (the game's allocator) */
static int s_word_lang[W_COUNT];        /* the language each word was last written in (+1) */
static int s_join_on;                   /* a code's address is being looked for / joined */
static int s_was_in;                    /* the join under way got into the host's lobby (join_frame) */
static DWORD s_join_at;                 /* when it was entered */
static int s_pressed;                   /* A pressed for its row (how often: 3 at most) */
static DWORD s_pressed_at;              /* ... the last time */
static DWORD s_row_at;                  /* when the host's row first showed (0 = not yet) */
static int s_status = -1;               /* the band's word (W_...), -1 none */
static uint32_t s_last_state = 0xFFFFFFFFu;
static char s_code[ROOM_CODE_MAX_LEN];  /* the room code this player joined with ("" = none) */
static DWORD s_copied_at;               /* when Copy Room Code last copied */
/* The reply code (to-do 66; docs/research/mp/66-reply-code-plan.md): the joiner's shows on the Join
 * page once the host has not answered for REPLY_AFTER_MS; the host's paste and how it went. */
#define REPLY_AFTER_MS   3000u
#define REPLY_FIND_MS    180000u        /* with a reply code up, "not found" only after 3 minutes */
#define REPLY_MSG_MS     6000u          /* a wrong paste's line stays this long */
static int s_reply_on;                  /* the joiner's reply code is up */
static DWORD s_reply_copied_at;
static int s_paste_result = -1;         /* NET_REPLY_TAKEN etc. of the host's last paste, -1 none */
static DWORD s_paste_at;
static void lobby_frame(void);
static void kick_frame(void);
static void join_reply_frame(void);
static void clip_set(const char *text);
static void online_frame(void);         /* to-do 367 (the server browser, at the end) */
static void password_row(uint32_t may);
static void servers_text_back(void);
/* To-do 367 round 3: Configure Game's parts (the section after the Password row's). */
enum { PART_CHOOSE, PART_SERVER, PART_MAP, PART_PRESETS, PART_PS_DELETE,       /* (these two: to-do 512) */
       PART_MUTATORS };                 /* to-do 511: opened from the Map part, B goes back there */
static uint32_t s_mut_cursor;           /* the Mutators button's place in the Map part */
static int s_cfg_part;                  /* the part shown: PART_CHOOSE as Configure opens */
static int s_cfg_now = -1;              /* this row's build: the part (-1: the one list, Configure Game not here) */
static DWORD s_cfg_at;                  /* the list last built under Configure Game */
static volatile long s_nm_keys;         /* the Server Name keyboard asked */
static void put_wide(uint32_t dst, const char *s, uint32_t max);
static int cfg_part(void);
static void cfg_choose_rows(void);
static void cfg_button(uint32_t obj, uint32_t row, uint32_t key);
static void server_top_rows(void);
static void cfg_back_frame(void);
static int password_configure(void);
static void presets_frame(void);        /* to-do 512 */
static void vote_rows(void);            /* to-do 430 */
static void preset_rows(void);
static void preset_pick(int k, uint32_t curp);
static uint32_t preset_label(int k);
static uint32_t s_menu_frames, s_cfg_frame; /* the menus' frames; the one Configure's list was last built in */
static int s_ps_hold;                   /* the preset name keyboard is up over the list: the part stays */

/* Guest addresses we may read as a table: not null. The game's heap sits high in its address space
 * (the text table at 0x740CD8D0 live), so no upper bound but the runtime's. */
static int guest_ok(uint32_t a)
{
    return a >= 0x00010000u && a < 0x84000000u;
}

/* ---- calls into the game (its registers kept) ------------------------------------------------- */

typedef struct { uint32_t eax, ecx, edx, ebx, esi, edi, ebp, esp; } GRegs;

static void g_save(GRegs *r)
{
    r->eax = g_eax; r->ecx = g_ecx; r->edx = g_edx; r->ebx = g_ebx;
    r->esi = g_esi; r->edi = g_edi; r->ebp = g_ebp; r->esp = g_esp;
}

static void g_restore(const GRegs *r)
{
    g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx;
    g_esi = r->esi; g_edi = r->edi; g_ebp = r->ebp; g_esp = r->esp;
}

static void g_push(uint32_t v)
{
    g_esp -= 4;
    MEM32(g_esp) = v;
}

extern void sub_0024EDF0(void);         /* the game's malloc (cdecl size) */

static uint32_t block(void)
{
    GRegs r;
    if (s_block)
        return s_block;
    g_save(&r);
    g_push(BLOCK);
    g_push(0);                          /* return address */
    sub_0024EDF0();
    s_block = guest_ok(g_eax) ? g_eax : 0;
    g_restore(&r);
    if (s_block) {
        static const char key[] = "RECOMP_ALLOW_AIM_ASSIST", key_mu[] = "RECOMP_ALLOW_MP_UNLOCKS",
                          key_db[] = "RECOMP_HOST_DEBUG", key_kl[] = "RECOMP_KILL_LIMIT",
                          key_go[] = "RECOMP_GG_ORDER", key_ab[] = "RECOMP_GG_ABILITIES";
        uint32_t i;
        memset((void *)XBOX_PTR(s_block), 0, BLOCK);
        put_wide(s_block + OFF_CS_KEY, "RECOMP_CFG_SERVER", 32u);   /* to-do 367 round 3 */
        put_wide(s_block + OFF_CM_KEY, "RECOMP_CFG_MAP", 32u);
        put_wide(s_block + OFF_PU_KEY, "RECOMP_CFG_PUBLIC", 32u);
        put_wide(s_block + OFF_NM_KEY, "RECOMP_CFG_NAME", 32u);
        put_wide(s_block + OFF_BL_KEY, "RECOMP_AUTO_BALANCE", 32u);     /* to-do 434 */
        put_wide(s_block + OFF_SM_KEY, "RECOMP_STREAMER", 32u);         /* to-do 486 */
        put_wide(s_block + OFF_HN_KEY, "RECOMP_HIDE_NAME", 32u);
        put_wide(s_block + OFF_MB_KEY, "RECOMP_MUTATORS_PAGE", 32u);    /* to-do 511 */
        put_wide(s_block + OFF_MT_KEY(0), "RECOMP_MUT_HEADS", 32u);
        put_wide(s_block + OFF_MT_KEY(1), "RECOMP_MUT_GRAVITY", 32u);
        put_wide(s_block + OFF_MT_KEY(2), "RECOMP_MUT_ONE_SHOT", 32u);
        put_wide(s_block + OFF_MT_KEY(3), "RECOMP_MUT_VAMPIRE", 32u);
        put_wide(s_block + OFF_WS_KEY, "RECOMP_WEAPON_SET", 32u);       /* to-do 438 */
        put_wide(s_block + OFF_IS_KEY, "RECOMP_INFECTION_START", 32u);  /* to-do 439 */
        put_wide(s_block + OFF_II_KEY, "RECOMP_INFECTION_INSTANT", 32u);
        put_wide(s_block + OFF_FF_KEY, "RECOMP_FRIENDLY_FIRE", 32u);
        put_wide(s_block + OFF_JP_KEY, "RECOMP_JUGG_POINTS", 32u);      /* to-do 523 */
        put_wide(s_block + OFF_TK_KEY, "RECOMP_TEAM_KILLS", 32u);
        put_wide(s_block + OFF_VT_KEY(0), "RECOMP_VOTE_MAP", 32u);      /* to-do 430 */
        put_wide(s_block + OFF_VT_KEY(1), "RECOMP_VOTE_SKIP", 32u);
        put_wide(s_block + OFF_VT_KEY(2), "RECOMP_VOTE_KICK", 32u);
        put_wide(s_block + OFF_QL_KEY, "RECOMP_QUIT_LOBBY", 32u);       /* to-do 576 */
        for (i = 0; i < PS_FIRST + MP_PRESETS_MAX; i++) {
            char ps[32];
            snprintf(ps, sizeof ps, "RECOMP_PRESET_%u", (unsigned)i);   /* to-do 512 */
            put_wide(s_block + OFF_PS_KEY(i), ps, 32u);
        }
        for (i = 0; key[i]; i++)
            MEM16(s_block + OFF_AA_KEY + 2u * i) = (uint16_t)key[i];
        for (i = 0; key_mu[i]; i++)
            MEM16(s_block + OFF_MU_KEY + 2u * i) = (uint16_t)key_mu[i];
        for (i = 0; key_db[i]; i++)
            MEM16(s_block + OFF_DB_KEY + 2u * i) = (uint16_t)key_db[i];
        for (i = 0; key_kl[i]; i++)
            MEM16(s_block + OFF_KL_KEY + 2u * i) = (uint16_t)key_kl[i];
        for (i = 0; key_go[i]; i++)
            MEM16(s_block + OFF_GO_KEY + 2u * i) = (uint16_t)key_go[i];
        for (i = 0; key_ab[i]; i++)
            MEM16(s_block + OFF_AB_KEY + 2u * i) = (uint16_t)key_ab[i];
    }
    fprintf(stderr, "[ONLINE] our block %08X\n", s_block);
    return s_block;
}

/* ---- words ------------------------------------------------------------------------------------ */

/* UTF-8 to guest UTF-16 at dst, at most max units with the end. */
static void put_wide(uint32_t dst, const char *s, uint32_t max)
{
    const unsigned char *p = (const unsigned char *)s;
    uint32_t n = 0;
    while (*p && n + 1 < max) {
        unsigned c = *p++, more = 0;
        if (c >= 0xF0) { c &= 0x07; more = 3; }
        else if (c >= 0xE0) { c &= 0x0F; more = 2; }
        else if (c >= 0xC0) { c &= 0x1F; more = 1; }
        for (; more && (*p & 0xC0) == 0x80; more--)
            c = (c << 6) | (*p++ & 0x3Fu);
        MEM16(dst + 2u * n++) = (uint16_t)(c > 0xFFFF ? '?' : c);
    }
    MEM16(dst + 2u * n) = 0;
}

/* Our word w in the game's language, as a guest wide string; 0 = no block yet. */
static uint32_t word(int w)
{
    static const char *const codes[7] = { "", "", "ja", "de", "fr", "es", "it" };
    uint32_t lang = MEM32(GAME_LANGUAGE), at;
    if (w < 0 || w >= W_COUNT || !block())
        return 0;
    at = s_block + OFF_WORDS + 2u * WORD_UNITS * (uint32_t)w;
    if (s_word_lang[w] != (int)lang + 1) {
        put_wide(at, ui_text_in(lang < 7 ? codes[lang] : "", k_words[w]), WORD_UNITS);
        s_word_lang[w] = (int)lang + 1;
    }
    return at;
}

/* ---- names ------------------------------------------------------------------------------------ */

static void names_frame(void)
{
    uint32_t t = MEM32(TEXT_TABLE);
    unsigned i;
    if (!guest_ok(t))
        return;
    for (i = 0; i < sizeof k_names / sizeof k_names[0]; i++) {
        uint32_t from = MEM32(t + 4u * k_names[i].from);
        if (guest_ok(from) && MEM32(t + 4u * k_names[i].to) != from)
            MEM32(t + 4u * k_names[i].to) = from;
    }
}

/* ---- the code (entered on the keypad page, online_overlay.cpp) -------------------------------- */

/* The keypad page (overlay thread) hands what was entered to the game thread here. */
static SRWLOCK s_entry_lock = SRWLOCK_INIT;
static char s_entry[64];
static char s_entry_pw[64];             /* to-do 367: the password typed for a browser's pick ("" none) */
static volatile long s_entry_ready;
static int s_join_pw_given;             /* the join under way carries a password */
static volatile long s_attempt, s_attempt_taken;    /* to-do 367: the Servers page's joins (asked / taken) */
static volatile long s_abort;           /* ... its "back": the Join page's B for the player */
static int s_cursor_servers;            /* ... then the Online menu's cursor on Servers (2: on Quick Match) */
static volatile long s_go;              /* the pages' choice for the game thread: GO_* */
enum { GO_NONE, GO_HOST, GO_JOIN };
/* To-do 367 round 4: the Servers page on the game's Join page. */
#define SERVERS_SETTLE_MS 450u          /* the Join page's panes in place before the list draws on them */
static DWORD s_servers_join_at;         /* Servers chosen: Join pressed for it then (0 none) */
static int s_servers_quick;             /* ... by Quick Match (to-do 240) */
static volatile long s_join_stop;       /* the page gave its join up: forget it, stay on the Join page */
/* The user 2026-12-17: "make it so leaving brings you back to the server list if you joined via server list": 1 = the
 * join under way came from the Servers page (or Quick Match), 2 = that game was joined; back on the Join page out of it,
 * the list opens there again (as Servers does), not the game's own Join list. */
static volatile long s_from_servers;

/* RECOMP_SERVERS_ON_JOIN=0: the Servers page over the Online menu as before round 4. */
static int servers_join_way(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_SERVERS_ON_JOIN");
        on = !(e && *e == '0');
    }
    return on;
}

void online_menus_join_stop(void)
{
    _InterlockedExchange(&s_join_stop, 1);
}

int online_menus_servers_on_join(void)
{
    return server_browser_on_join() && MEM32(MP_STATE) == ST_JOIN;
}

void online_menus_code_entered(const char *text)
{
    AcquireSRWLockExclusive(&s_entry_lock);
    strncpy_s(s_entry, sizeof s_entry, text ? text : "", _TRUNCATE);
    s_entry_pw[0] = 0;
    ReleaseSRWLockExclusive(&s_entry_lock);
    _InterlockedExchange(&s_entry_ready, 1);
}

int online_menus_code_char(uint32_t c)
{
    return (c >= '0' && c <= '9') || c == '.' || c == ':' || c == '-';
}

/* Game thread: what the keypad entered (a room code or a.b.c.d[:port]). */
static void entry_frame(void)
{
    char text[64], pw[64];
    uint32_t ip, key;
    uint16_t port;
    const char *why = "";
    if (!_InterlockedExchange(&s_entry_ready, 0))
        return;
    AcquireSRWLockExclusive(&s_entry_lock);
    strncpy_s(text, sizeof text, s_entry, _TRUNCATE);
    strncpy_s(pw, sizeof pw, s_entry_pw, _TRUNCATE);
    ReleaseSRWLockExclusive(&s_entry_lock);
    net_xnet_join_password(pw);         /* to-do 367: before the hellos go out */
    s_join_pw_given = pw[0] != 0;
    s_attempt_taken = s_attempt;        /* to-do 367: the Servers page's join is under way */
    if (!text[0]) {
        fprintf(stderr, "[ONLINE] keypad: nothing entered\n");
    } else if (room_join_parse(text, &ip, &port, &key, &why) != 0) {
        fprintf(stderr, "[ONLINE] keypad: not a code or an address (%s)\n", why);
        s_status = W_BAD;
        s_join_on = 0;
        net_xnet_join_clear();
    } else {
        fprintf(stderr, "[ONLINE] %s: a %s; looking for the game%s\n", s_join_pw_given ? "Servers" : "keypad",
                key ? "room code" : "plain address", s_join_pw_given ? " (with a password)" : "");
        net_xnet_join_set(ip, port, key);
        s_reply_on = 0;
        s_code[0] = 0;
        if (key)                        /* a code (never a plain address) is shown and copied later */
            room_code_make(ip, port, key, s_code, sizeof s_code);
        s_was_in = 0;                   /* to-do 467 (find 2): an own lobby before counted as this join's: the first
                                           join after hosting was dropped without a word */
        s_join_on = 1;
        s_join_at = GetTickCount();
        s_pressed = 0;
        s_row_at = 0;
        s_status = W_LOOKING;
    }
    fflush(stderr);
}

/* ---- the Join page ---------------------------------------------------------------------------- */

/* The found row whose host is our peer id (the XNADDR's abEnet 02 4B id); -1 none. */
static int row_of(uint32_t id)
{
    int i;
    for (i = 0; i < 12; i++) {
        uint32_t row = FOUND_ROWS + FOUND_ROW * (uint32_t)i, xn = row + 0x44u;
        if (MEM8(row + 0x0Cu) && MEM8(xn + 10u) == 0x02 && MEM8(xn + 11u) == 0x4B
            && MEM32(xn + 12u) == id)
            return i;
    }
    return -1;
}

static void join_frame(uint32_t session)
{
    uint32_t host;
    int row, refused;

    if (session == 0 && (MEM32(MENU_BITS) & BIT_X)) {
        MEM32(MENU_BITS) &= ~BIT_X;     /* no Create: Host is in the Online menu */
        if (!online_keypad_open())
            fprintf(stderr, "[ONLINE] the keypad could not open (another menu of ours is up)\n");
        return;
    }
    if (session >= 2u)
        s_was_in = 1;                   /* in that game's lobby: the code has done its work */
    if (!s_join_on || session != 0)
        return;
    if (s_was_in) {
        /* Left again: the code is forgotten. Before 2026-12-15 the second press below was still armed and took the
         * player back in by itself, up to twice. */
        s_was_in = 0;
        s_join_on = 0;
        s_status = -1;
        s_code[0] = 0;
        net_xnet_join_clear();
        fprintf(stderr, "[ONLINE] left the game joined: its code forgotten\n");
        fflush(stderr);
        return;
    }
    refused = net_xnet_join_refused();
    if (refused) {
        s_status = refused == 2 ? W_VERSION : refused == 4 ? (s_join_pw_given ? W_PW_WRONG : W_PW_NEEDED)
                 : refused == 5 ? W_NEED_CODE : refused == 6 ? W_BLOCKED : W_ROOM;
        s_join_on = 0;
        fprintf(stderr, "[ONLINE] the host refused us (%d)\n", refused);
        return;
    }
    host = net_xnet_join_host();
    row = host ? row_of(host) : -1;
    /* The first press waits 0.5 s after the row appears: a press in the very frame the row came started no join
     * (seen after Servers picks, 2026-12-05: the press 3 s later did). One that still started nothing (no session
     * 2 s later, the row there, no refusal) is pressed again, three times at most. */
    if (row < 0)
        s_row_at = 0;
    else if (!s_row_at)
        s_row_at = GetTickCount();
    if (row >= 0 && GetTickCount() - s_row_at >= 500u
        && (!s_pressed || (s_pressed < 3 && GetTickCount() - s_pressed_at > 2000u))) {
        MEM8(FOUND_SEL) = (uint8_t)row;
        /* the game's own join, for the player; no up / down this frame (the menus' mouse may move the
         * selection in the same frame) */
        MEM32(MENU_BITS) = (MEM32(MENU_BITS) & ~BITS_UPDOWN) | BIT_A;
        s_pressed++;
        s_pressed_at = GetTickCount();
        fprintf(stderr, "[ONLINE] the host's game is row %d: joining%s\n", row, s_pressed > 1 ? " (pressed again)" : "");
        return;
    }
    /* No answer for a while: the host's router may have let nothing in (no port opened). The reply
     * code (this side's outside address, as STUN saw the game's port) goes up; the host pastes it and
     * its keepalives open its side, so the search here gets through (the user 2026-12-03: "Start
     * with reply code first as an alternative"). The search keeps going meanwhile. */
    if (!s_pressed && !host && !s_reply_on && GetTickCount() - s_join_at > REPLY_AFTER_MS
        && (s_status == W_LOOKING || s_status == W_NOT_FOUND)) {
        char code[ROOM_CODE_MAX_LEN];
        if (net_xnet_reply_code(code, sizeof code)) {
            s_reply_on = 1;
            s_status = W_NO_ANSWER;
            fprintf(stderr, "[ONLINE] no answer in %u s: the reply code shows\n", REPLY_AFTER_MS / 1000u);
        }
    }
    if (!s_pressed && GetTickCount() - s_join_at > (s_reply_on ? REPLY_FIND_MS : FIND_MS)
        && (s_status == W_LOOKING || s_status == W_NO_ANSWER)) {
        s_status = W_NOT_FOUND;
        fprintf(stderr, "[ONLINE] no answer from that address in %u s\n",
                (s_reply_on ? REPLY_FIND_MS : FIND_MS) / 1000u);
    }
    if (s_reply_on)
        join_reply_frame();
}

/* To-do 372 (the user, 2026-12-05 night): a host who cancels the match before it starts ("back out to the main
 * menu/cancel the match") lands on the online join screen; "Can we make it so it instead bring you to the
 * Join/Host screen?" A joiner who backs out stays on the Join page (the user's answer 5). The lobby (state 0x10,
 * session 2) ends in sl_play_state (0x0023A6C0): the session goes to 4 / 0 and the state stays 0x10, the Join page.
 * For a copy that hosted that session our dispatcher wrapper presses the Join page's B for the player until the
 * state is the Online menu (0x0F): the game's own way back, its panes and clean-up (0x0023A6C0's B branch). The
 * press is held while the game's 0.5 s menu guard (0x0087B37C) runs out. RECOMP_HOST_BACK_ONLINE=0: as before. */
#define HOST_BACK_MS  3000u
static int s_hosted;                    /* this copy hosted the lobby it was in */
static DWORD s_host_back_at;            /* the session ended: B held since then (0 none) */

static void host_back_frame(uint32_t state, uint32_t session)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_HOST_BACK_ONLINE");
        on = !(e && *e == '0');
    }
    if (state != ST_JOIN) {
        if (s_host_back_at && state == ST_ONLINE)
            fprintf(stderr, "[ONLINE] the host left its lobby: back on the Online menu (Join / Host) after %u ms\n",
                    (unsigned)(GetTickCount() - s_host_back_at));
        s_hosted = 0;
        s_host_back_at = 0;
        return;
    }
    if (session == 2u || session == 3u) {
        s_hosted = MEM32(GAME_TYPE_ADDR) == 2u && MEM8(HOST_FLAG_ADDR) != 0;
        s_host_back_at = 0;
        return;
    }
    if (!on || !s_hosted || session != 0u)
        return;
    if (!s_host_back_at) {
        s_host_back_at = GetTickCount();
        fprintf(stderr, "[ONLINE] the host left its lobby: Back pressed for the player (to Join / Host)\n");
        fflush(stderr);
    }
    if (GetTickCount() - s_host_back_at > HOST_BACK_MS) {
        fprintf(stderr, "[ONLINE] the host's Back did not reach the Online menu in %u ms: left on the Join page\n",
                HOST_BACK_MS);
        s_hosted = 0;
        s_host_back_at = 0;
        return;
    }
    MEM32(MENU_BITS) |= BIT_B;
}

/* A match runs or its results board is still up: the game's session state reads 2 (the lobby) from the board's first
 * frame on (front-end state 0xE), the lobby's own pages are state 3 (seen 2026-12-16). */
int online_menus_in_match(void)
{
    const uint32_t s = MEM32(SESSION);
    return s == 3u || s == 4u || (s == 2u && MEM32(0x00776574u) != 3u);
}

void online_menus_frame(void)
{
    static int said;
    uint32_t state, session;
    cfg_back_frame();                   /* to-do 367 round 3: B in a part of Configure Game (solo Dumbots too) */
    if (!net_system_link())
        return;
    if (!said) {
        const char *e = getenv("RECOMP_ONLINE_NOCLIP");
        char buf[8] = "";
        said = 1;
#ifdef _WIN32
        GetEnvironmentVariableA("RECOMP_ONLINE_NOCLIP", buf, sizeof buf);
#endif
        fprintf(stderr, "[ONLINE] multiplayer menus; Copy Room Code %s (getenv %s, Win32 %s)\n",
                e && *e == '1' ? "leaves the clipboard alone (test switch)" : "uses the clipboard",
                e ? e : "-", buf[0] ? buf : "-");
        fflush(stderr);
    }
    names_frame();
    kick_frame();                       /* to-do 362: players over a lowered Max# Players leave */
    votes_menu_frame();                 /* to-do 430: the map the players voted for */
    /* to-do 378: hosting, the host's Allow Aim Assist from its profile; out of a session, the heard one forgotten */
    aim_assist_session_frame(MEM8(HOST_FLAG_ADDR) && MEM32(GAME_TYPE_ADDR) == 2u && MEM32(SESSION) != 0u,
                             MEM32(SESSION) != 0u);
    /* to-dos 404 / 405: the host's Allow MP Unlocks and Debug the same way */
    net_rules_session_frame(MEM8(HOST_FLAG_ADDR) && MEM32(GAME_TYPE_ADDR) == 2u && MEM32(SESSION) != 0u,
                            MEM32(SESSION) != 0u, online_menus_in_match());
    gm_session_frame(online_menus_in_match());  /* to-do 467: a taken-over match's mode forgotten */
    state = MEM32(MP_STATE);
    session = MEM32(SESSION);
    if (state != s_last_state) {
        if (state == ST_ONLINE || state == ST_WELCOME) {
            if (s_join_on || s_status >= 0)
                fprintf(stderr, "[ONLINE] left the Join page: the code's address forgotten\n");
            _InterlockedExchange(&s_from_servers, 0);
            s_join_on = 0;
            s_status = -1;
            s_code[0] = 0;
            net_xnet_join_clear();
        }
        s_last_state = state;
    }
    /* to-do 444: not on the host's map list (0x11) or its Configure (0x12): there a map is only looked at */
    if (session == 2u && MEM8(HOST_FLAG_ADDR) && MEM32(GAME_TYPE_ADDR) == 2u && state != 0x11u && state != 0x12u
        && !online_menus_in_match())
        gm_lobby_frame();
    if (state == ST_ONLINE)
        online_frame();                 /* to-do 367: Servers / Host open our pages */
    if (s_servers_join_at) {            /* round 4: the Servers page on the Join page, its panes in place */
        const DWORD since = GetTickCount() - s_servers_join_at;
        if (state == ST_JOIN && session == 0 && since >= SERVERS_SETTLE_MS) {
            s_servers_join_at = 0;
            if (server_browser_open_list_join(s_servers_quick))
                fprintf(stderr, "[ONLINE] Servers: the list on the Join page (%u ms after Join)\n", (unsigned)since);
            else
                fprintf(stderr, "[ONLINE] the Servers page could not open (another menu of ours is up)\n");
        } else if (since > 4000u) {
            s_servers_join_at = 0;
            fprintf(stderr, "[ONLINE] Servers: the Join page did not come (state 0x%X): no list\n", (unsigned)state);
        }
        fflush(stderr);
    }
    if (s_from_servers == 1 && session == 2u)
        _InterlockedExchange(&s_from_servers, 2);   /* in the game picked from the list */
    /* (not after hosting: a copy that took the game over goes to the Online menu as every host does, host_back_frame) */
    if (s_from_servers == 2 && state == ST_JOIN && session == 0 && !s_hosted && !s_servers_join_at
        && !server_browser_on_join()) {
        _InterlockedExchange(&s_from_servers, 0);
        s_servers_quick = 0;            /* the list itself, also after Quick Match (not another quick join) */
        s_servers_join_at = GetTickCount();
        if (!s_servers_join_at)
            s_servers_join_at = 1;
        fprintf(stderr, "[ONLINE] Servers: out of the game joined from the list: the list again\n");
    }
    if (state == ST_JOIN && session == 0 && _InterlockedExchange(&s_join_stop, 0)) {
        _InterlockedExchange(&s_from_servers, 0);
        s_join_on = 0;
        s_status = -1;
        s_code[0] = 0;
        s_pressed = 0;
        s_row_at = 0;
        net_xnet_join_clear();
        fprintf(stderr, "[ONLINE] Servers: the join given up, the list stays on the Join page\n");
        fflush(stderr);
    }
    if (state == ST_JOIN && _InterlockedExchange(&s_abort, 0) && session == 0) {
        MEM32(MENU_BITS) = (MEM32(MENU_BITS) & ~(BITS_UPDOWN | BIT_A)) | BIT_B;    /* to the Online menu */
        s_cursor_servers = s_servers_quick ? 2 : 1;
        fprintf(stderr, "[ONLINE] Servers: back from the Join page (the join given up)\n");
        fflush(stderr);
    }
    if (state == ST_JOIN && session == 0 && s_go == GO_JOIN) {
        /* a Servers pick while the game is still on the Join page (a "back" that did not take): taken here */
        _InterlockedExchange(&s_go, GO_NONE);
        _InterlockedExchange(&s_entry_ready, 1);
        fprintf(stderr, "[ONLINE] Servers: a game picked on the Join page\n");
    }
    host_back_frame(state, session);
    if (state == ST_JOIN) {
        entry_frame();
        join_frame(session);
    }
    if (state == ST_JOIN && session == 2u)
        lobby_frame();
}

/* The Join page's title says "No matches found" (key 0x223) while no game is listed: while a code is
 * looked for, it says what is going on instead (the table entry points at our word; put back after). */
#define KEY_NO_MATCHES 0x223u
static uint32_t s_nomatch_orig;         /* the game's own entry, while ours is in */

static void status_title(void)
{
    uint32_t t = MEM32(TEXT_TABLE), at, w = 0;
    if (!guest_ok(t))
        return;
    at = t + 4u * KEY_NO_MATCHES;
    if (s_status >= 0 && MEM32(MP_STATE) == ST_JOIN && MEM32(SESSION) == 0)
        w = word(s_status);
    if (w) {
        if (!s_nomatch_orig)
            s_nomatch_orig = MEM32(at);
        MEM32(at) = w;
    } else if (s_nomatch_orig) {
        MEM32(at) = s_nomatch_orig;
        s_nomatch_orig = 0;
    }
}

void online_menus_after(void)
{
    if (net_system_link())
        status_title();
    servers_text_back();                /* to-do 367: the borrowed text entry back */
    online_menus_password_frame();      /* to-do 367: X Configure's password keyboard, when asked */
}

/* ---- the room code in the pause menu (slice 4) ------------------------------------------------ */

#define PAUSE_BAND    0x0084C318u       /* the pause cylinder's top band text (64 wide characters) */
#define PAUSE_REFRESH 0x00849930u
#define KEY_PT_LIVE   0x005F74CCu       /* L"PT_XBOXLIVE": the pause list's item 2 */
#define KEY_PT_CONTROLLER 0x005F74B0u   /* L"PT_CONTROLLER": item 3 (to-do 376: Quick Options) */
#define RET_PAUSE_TXT 0x0020C2A7u       /* the pause list's item words are looked up from here */
#define COPIED_MS     2000u

/* This game's room code: the host's (router / STUN answered), else the one this player joined with. */
static int current_code(char *out, size_t n)
{
    const char *why = "";
    if (!net_system_link())
        return 0;
    if (net_xnet_room_code(out, n, &why))
        return 1;
    if (s_code[0] && MEM32(SESSION) >= 2u && MEM32(SESSION) <= 3u) {
        strncpy_s(out, n, s_code, _TRUNCATE);
        return 1;
    }
    return 0;
}

/* To-do 486, streamer mode (settings.ini [display] streamer_mode, F2's Multiplayer rows; RECOMP_STREAMER_MODE): a room
 * code holds the host's address, so a player who streams shows codes as stars on screen (the lobby's line, the Join
 * page's reply code, the keypad's field, the match's pause band). Copy, Paste Reply and Ctrl+V keep the real code.
 * The user 2026-12-22: the password keyboards too, and "Hide Server Name" (streamer_hide_name) for the host's own
 * server name and the one being joined. One setting each, shown in three places: F2, the game's Options >
 * Multiplayer and Configure Game's Server part (streamer_rows). Read again every half second. */
static volatile long s_streamer_at;     /* GetTickCount of the last read, 0 = read again now */
static volatile long s_streamer_bits;   /* 1 streamer mode, 2 its Hide Server Name */

static int streamer_bits(void)
{
    const DWORD now = GetTickCount();
    if (!s_streamer_at || now - (DWORD)s_streamer_at > 500u) {
        const char *v = settings_live("streamer_mode");    /* RECOMP_STREAMER_MODE wins, as F2 says */
        const char *h = settings_live("streamer_hide_name");
        _InterlockedExchange(&s_streamer_bits, !(v && *v == '1') ? 0 : h && *h == '1' ? 3 : 1);
        _InterlockedExchange(&s_streamer_at, (long)(now | 1u));
    }
    return (int)s_streamer_bits;
}

int online_menus_streamer(void)
{
    return streamer_bits() & 1;
}

int online_menus_streamer_name(void)
{
    return (streamer_bits() & 2) != 0;
}

/* The code as streamer mode shows it: every character a star, the dashes between its groups kept. */
void online_menus_hide_code(const char *in, char *out, size_t n)
{
    size_t i;
    if (!n)
        return;
    for (i = 0; in && in[i] && i + 1 < n; i++)
        out[i] = in[i] == '-' ? '-' : '*';
    out[i] = 0;
}

static void clip_set(const char *text)
{
    size_t len = strlen(text) + 1;
    const char *e = getenv("RECOMP_ONLINE_NOCLIP");     /* test copies: the PC's clipboard is the user's */
#ifdef _WIN32
    HGLOBAL h;
#endif
    if (e && *e == '1') {
        fprintf(stderr, "[ONLINE] clipboard left alone (RECOMP_ONLINE_NOCLIP): %u characters\n",
                (unsigned)(len - 1));
        return;
    }
#ifdef _WIN32
    if (!OpenClipboard(NULL))
        return;
    EmptyClipboard();
    h = GlobalAlloc(GMEM_MOVEABLE, len);
    if (h) {
        memcpy(GlobalLock(h), text, len);
        GlobalUnlock(h);
        if (!SetClipboardData(CF_TEXT, h))
            GlobalFree(h);
    }
    CloseClipboard();
#else
    xbox_FramebufferWindowSetClipboard(text);
#endif
}

/* The pause menu is being drawn (sub_0020C200 from 0x001F8DA8): 1 = show item 2 as Copy Room Code
 * (a code exists), and the top band says "Room code: ...". */
int online_menus_pause_item(void)
{
    char code[ROOM_CODE_MAX_LEN];
    uint32_t w, i;
    if (!current_code(code, sizeof code) || !(w = word(W_ROOM_CODE)))
        return 0;
    if (online_menus_streamer())        /* to-do 486: the band as stars (item 2 still copies the code) */
        online_menus_hide_code(code, code, sizeof code);
    {
        uint16_t want[64];
        uint32_t k = 0, j;
        for (i = 0; MEM16(w + 2u * i) && k < 30; i++)     /* the word as the game's wide text */
            want[k++] = MEM16(w + 2u * i);
        want[k++] = ':';
        want[k++] = ' ';
        for (j = 0; code[j] && k < 62; j++)
            want[k++] = (uint16_t)code[j];
        want[k] = 0;
        for (j = 0; j <= k; j++)
            if (MEM16(PAUSE_BAND + 2u * j) != want[j])
                break;
        if (j <= k) {                   /* only when the band holds something else */
            for (j = 0; j <= k; j++)
                MEM16(PAUSE_BAND + 2u * j) = want[j];
            MEM8(PAUSE_REFRESH) = 1;
        }
    }
    return 1;
}

/* A on item 2 (sub_0026AB20 called from 0x001F8E17): 1 = the code went to the clipboard. */
int online_menus_pause_copy(void)
{
    char code[ROOM_CODE_MAX_LEN];
    if (!current_code(code, sizeof code))
        return 0;
    clip_set(code);
    s_copied_at = GetTickCount();
    /* No menu sound: 0x002431E0 is the front end's and crashed a match's pause (2026-12-02,
     * _work\mp6\pause1: fault inside it, called from here); the item's word says "Copied". */
    fprintf(stderr, "[ONLINE] room code copied to the clipboard (pause)\n");
    fflush(stderr);
    return 1;
}

/* ---- the host's "Quit to Lobby" in the multiplayer pause (to-do 576) ---------------------------
 * The user (2026-12-31): "Can we also add a "Quit to lobby" option, for the host only, that allows you to end the game
 * early and send you and everyone else to the pregame lobby", then "Put it above the normal quit, and make the normal quit
 * say "Quit to Menu". I think I'd prefer keeping the results board."
 * The pause goes by the row's number (1 = Quit: its question is the cursor with 0x40), so a real row in between would move
 * every row after it. Ours is drawn only (recomp_manual.c, pause_list): on it the game's cursor stands on Quit and s_ql
 * says which of the two it is. A then opens the game's own Quit question, here with our words; its Yes ends the match
 * (gm_host_end_match) in place of leaving it, and closes the pause as Start does. */
#define PAUSE_CURSOR  0x00849874u       /* the row; 0x40 = the Quit question */
#define PAUSE_MOVING  0x008498A8u       /* u8: not 0 while the pause comes or goes (no presses taken) */
#define PAUSE_LOCKED  0x00862D08u       /* u8: no presses taken */
#define PAUSE_WAIT    0x00776148u       /* float: > 0 = no presses taken */
#define PAD_WORD      0x007761F0u       /* the pause's presses: A 0x100, B 0x200, Start 0x10 */
#define KEY_PT_QUIT   0x005F74E4u       /* L"PT_QUIT": item 1 */
#define KEY_PT_QUIT_Q 0x005F7524u       /* L"PT_QUIT?": the question's title */
#define KEY_QUIT_MESS 0x005F73FCu       /* L"PT_QUIT_MESS_SYS": its message in a networked match, */
#define KEY_QUIT_MES2 0x005F7420u       /* L"PT_QUIT_MESS": ... or on Live */

static int s_ql;                        /* the cursor on Quit means our row */

/* The row's key while it shows (this PC hosts a networked match that is still going), else 0. */
uint32_t online_menus_lobby_row(void)
{
    return MEM32(GAME_TYPE_ADDR) == 2u && gm_host_can_end() && block() ? s_block + OFF_QL_KEY : 0u;
}

/* The list's draw: the cursor is on our row (1) or not (0); -1 = only asks. Our question leaves it as it was. */
int online_menus_lobby_on(int on)
{
    if (on >= 0)
        s_ql = on;
    return s_ql;
}

/* From the pause each frame, just after it read its pad: our question's Yes. */
void online_menus_pause_input(void)
{
    const uint32_t w = MEM32(PAD_WORD);
    if (!s_ql || !(MEM32(PAUSE_CURSOR) & 0x40u) || (MEM32(PAUSE_CURSOR) & ~0x41u))
        return;
    if (!online_menus_lobby_row()) {    /* decided meanwhile: never the game's Quit in its place */
        s_ql = 0;
        MEM32(PAUSE_CURSOR) = 0;
        MEM32(PAD_WORD) = w & ~0x300u;
        fprintf(stderr, "[ONLINE] Quit to Lobby: the match is over already, the question closed\n");
        return;
    }
    if (!(w & 0x100u))
        return;
    MEM32(PAD_WORD) = w & ~0x300u;
    if (MEM8(PAUSE_MOVING) || MEM8(PAUSE_LOCKED) || MEMF(PAUSE_WAIT) > 0.0f)
        return;                         /* the game takes no press now either */
    s_ql = 0;
    MEM32(PAUSE_CURSOR) = 0;
    MEM32(PAD_WORD) |= 0x10u;           /* Start: the pause closes the game's own way */
    gm_host_end_match();
    fprintf(stderr, "[ONLINE] Quit to Lobby: the host ends the match\n");
    fflush(stderr);
}

static uint32_t quit_text(uint32_t ret, uint32_t key)
{
    if (ret == RET_PAUSE_TXT && key == KEY_PT_QUIT)
        return word(W_QUIT_MENU);
    if (ret == RET_PAUSE_TXT && s_block && key == s_block + OFF_QL_KEY)
        return word(W_QUIT_LOBBY);
    if (s_ql && (MEM32(PAUSE_CURSOR) & 0x40u)) {
        if (key == KEY_PT_QUIT_Q)
            return word(W_QL_TITLE);
        if (key == KEY_QUIT_MESS || key == KEY_QUIT_MES2)
            return word(W_QL_MSG);
    }
    return 0;
}

static uint32_t gamemode_text(uint32_t ret, uint32_t key, uint32_t game_text);
static uint32_t allow_aim_text(uint32_t ret, uint32_t key);     /* to-do 378 */
static uint32_t kicked_text(uint32_t key);

/* The user (2026-12-05, through a side chat): "Can we change this to read "Swap After Victory" instead?": the
 * game's "Swap After VC" (key FT_Adv_VictorySwap 0x005F7FE4, text index 0x13A; abbreviated in every language but
 * German: "Inv. ap. vict.", "Camb. tras VC", "Inv. dopo VT") is looked up by its key both for X Configure's row
 * (0x00245FAD) and the map list's Details panel (its line draw 0x002018F0 looks it up at 0x00201955): our words in
 * every mode. The panel's line has room for the game's widest English label ("Special Ordnance") before its
 * checkbox; longer words would run under it, so for that line the letters are narrowed (the text scale
 * [0x0080765C], measured with the game's own 0x003D4F60) and the scale put back after its draw (0x003D3E60's
 * return 0x002019E1: online_menus_panel_label_drawn). RECOMP_SWAP_AFTER_VICTORY=0: the game's words. */
#define KEY_VICTORY_SWAP 0x005F7FE4u
#define RET_PANEL_LABEL  0x00201955u
#define TEXT_SCALE_X     0x0080765Cu

extern void sub_003D4F60(void);         /* a text's size at the current scale (eax = text; cdecl max, &w, &h, tail) */
static float s_panel_keep;
static int s_panel_squeezed;

static float measure(uint32_t text)
{
    GRegs r;
    float w;
    const uint32_t m = s_block + OFF_MEAS;
    MEMF(m) = 0.0f;
    MEMF(m + 4u) = 0.0f;
    g_save(&r);
    g_eax = text;
    g_push(0x005F59F0u);                /* as the panel's own call */
    g_push(m + 4u);
    g_push(m);
    g_push(0x7FFFFFFFu);
    g_push(0);                          /* return address */
    sub_003D4F60();
    w = MEMF(m);
    g_restore(&r);
    return w;
}

#define KEY_BRIEF     0x006050D8u       /* L"FT_Menu_Brief" (Configure's Mission Brief) */
#define KEY_EVEN_TEAMS 0x005F80B8u      /* L"FT_Adv_EvenTeams" (Configure's Advanced page, the Details panel) */

static uint32_t swap_victory_text(uint32_t ret, uint32_t key)
{
    static int on = -1;
    uint32_t t;
    if (key != KEY_VICTORY_SWAP)
        return 0;
    if (on < 0) {
        const char *e = getenv("RECOMP_SWAP_AFTER_VICTORY");
        on = !(e && *e == '0');
    }
    if (!on || !(t = word(W_SWAP_VICTORY)))
        return 0;
    if (ret == RET_PANEL_LABEL && !s_panel_squeezed) {
        /* The measure comes out short of the drawn line (English: 8 % over the room by it, 22 % on screen;
         * the letters' spacing doesn't shrink with the scale), so its width counts k times. */
        static int logged;
        static float k = 0.0f;
        float wr, wt, r = 1.0f;
        if (k <= 0.0f) {
            const char *e = getenv("RECOMP_PANEL_SQUEEZE_K");
            k = e && *e ? (float)atof(e) : 1.35f;
            if (k < 1.0f || k > 3.0f)
                k = 1.35f;
        }
        if (!MEM16(s_block + OFF_REF))
            put_wide(s_block + OFF_REF, "Special Ordnance", 32u);
        wr = measure(s_block + OFF_REF) * 0.98f;
        wt = measure(t) * k;
        if (wt > 0.0f && wr > 0.0f && wt > wr) {
            r = wr / wt;
            s_panel_keep = MEMF(TEXT_SCALE_X);
            MEMF(TEXT_SCALE_X) = s_panel_keep * r;
            s_panel_squeezed = 1;
        }
        if (!logged) {
            logged = 1;
            fprintf(stderr, "[ONLINE] Details panel: \"Swap After Victory\" %.1f wide (x %.2f), room %.1f: %s %.2f\n",
                    (double)wt, (double)k, (double)wr, s_panel_squeezed ? "letters narrowed to" : "fits,", (double)r);
        }
    }
    return t;
}

/* sub_003D3E60 drew the Details panel's line (return 0x002019E1): the text scale back. */
void online_menus_panel_label_drawn(void)
{
    if (s_panel_squeezed) {
        MEMF(TEXT_SCALE_X) = s_panel_keep;
        s_panel_squeezed = 0;
    }
}

uint32_t online_menus_text(uint32_t ret, uint32_t key, uint32_t game_text)
{
    uint32_t t;
    if (ret == 0x00245FADu && s_block && key == s_block + OFF_PWKEY)  /* to-do 367: X Configure's Password row */
        return word(W_PASSWORD);
    if (key == KEY_CFG_HINT && online_menus_servers_on()
        && (MEM8(DUMBOTS_FLAG) || (net_system_link() && MEM32(GAME_TYPE_ADDR) == 2u)))
        return word(W_CFG_HINT);        /* to-do 367 round 3: "X Configure Game" over the map list */
    if ((t = swap_victory_text(ret, key)) != 0)
        return t;
    if (key == KEY_EVEN_TEAMS && ret == RET_PANEL_LABEL)
        return word(W_AUTO_BALANCE);    /* to-do 434: the Details panel's "Even Teams" line (the record follows it) */
    if ((t = gamemode_text(ret, key, game_text)) != 0 || (t = kicked_text(key)) != 0
        || (t = online_dumbots_label(ret, key)) != 0 || (t = allow_aim_text(ret, key)) != 0)
        return t;
    if (ret == RET_PLATE && key == KEY_HOST && net_system_link() && MEM32(MP_STATE) == ST_JOIN)
        return word(W_ENTER_CODE);
    if (ret == RET_PAUSE_TXT && key == KEY_PT_LIVE && net_system_link())
        return word(GetTickCount() - s_copied_at < COPIED_MS ? W_COPIED : W_COPY_CODE);
    if (ret == RET_PAUSE_TXT && key == KEY_PT_CONTROLLER && quick_options_on())
        return word(W_QUICK_OPTIONS);   /* to-do 376: the pause's "Controller" reads "Quick Options" */
    return quit_text(ret, key);         /* to-do 576 */
}

/* ---- the lobby and Configure (slices 3 and 5) ------------------------------------------------- */

#define BRIEF_MOVIE   0x00849C4Cu       /* the Mission Brief movie plays: the roster is not drawn */
#define PAD_REC       0x008470FCu       /* -> the pad's record: +8 pressed this frame (Back 0x20) */

static volatile DWORD s_roster_at;      /* GetTickCount when the roster was last drawn */

void online_menus_roster_drawn(void)
{
    if (!s_roster_at) {
        fprintf(stderr, "[ONLINE] the lobby roster is drawn (first time)\n");
        fflush(stderr);
    }
    s_roster_at = GetTickCount();
}

int online_menus_lobby_code(char *out, size_t n, int *copied)
{
    static int why_last = -1;
    int why = !net_system_link() ? 1 : GetTickCount() - s_roster_at > 150u ? 2
            : MEM32(MP_STATE) != ST_JOIN ? 3 : MEM32(SESSION) != 2u ? 4 : MEM32(BRIEF_MOVIE) ? 5
            : !current_code(out, n) ? 6 : 0;
    if (why != why_last && net_system_link() && MEM32(MP_STATE) == ST_JOIN) {
        fprintf(stderr, "[ONLINE] lobby line %s (%d)\n", why ? "hidden" : "shown", why);
        fflush(stderr);
        why_last = why;
    }
    if (why == 6) {                     /* no code: the host says why (the user's first host showed nothing) */
        switch (net_xnet_room_status()) {
        case NET_ROOM_ASKING:     return ONLINE_LOBBY_ASKING;
        case NET_ROOM_CGNAT:      return ONLINE_LOBBY_CGNAT;
        case NET_ROOM_NO_ADDRESS: return ONLINE_LOBBY_NO_ADDRESS;
        default:                  return ONLINE_LOBBY_NONE;
        }
    }
    if (why)
        return ONLINE_LOBBY_NONE;
    if (copied)
        *copied = GetTickCount() - s_copied_at < COPIED_MS;
    /* A code from STUN alone: the router opened no port by itself, so a friend's join is dropped
     * there unless the port was forwarded by hand (the user's first test over the internet,
     * 2026-12-03: "no room found at that code" both ways). The game cannot see a forward made by hand
     * (the user's next try: "it says my port isn't open, despite it being open"), so the code stays
     * with an "if friends can't join" line, gone once a player has come in from the internet. */
    if (net_xnet_room_status() == NET_ROOM_NOT_OPENED) {
        static int warned, cleared;
        if (net_xnet_heard_from_outside()) {
            if (!cleared) {
                cleared = 1;
                fprintf(stderr, "[ONLINE] lobby: a player came in from the internet: the port works, "
                        "the warning goes\n");
                fflush(stderr);
            }
            return ONLINE_LOBBY_CODE;
        }
        if (!warned) {
            warned = 1;
            fprintf(stderr, "[ONLINE] lobby: the router opened no port by itself (no UPnP / NAT-PMP "
                    "answer): the code shows with a warning (port %u)\n", net_xnet_host_port());
            fflush(stderr);
        }
        return ONLINE_LOBBY_CODE_CLOSED;
    }
    return ONLINE_LOBBY_CODE;
}

void online_menus_lobby_copy(const char *how)
{
    char code[ROOM_CODE_MAX_LEN];
    int what = online_menus_lobby_code(code, sizeof code, NULL);
    if (what != ONLINE_LOBBY_CODE && what != ONLINE_LOBBY_CODE_CLOSED)
        return;
    clip_set(code);
    s_copied_at = GetTickCount();
    fprintf(stderr, "[ONLINE] room code copied to the clipboard (lobby, %s)\n", how);
    fflush(stderr);
}

/* Ctrl + key went down this frame in our window (once a press). */
static int ctrl_key_down(int vk, int *was)
{
#ifdef _WIN32
    DWORD pid = 0;
    int now;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    now = pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_CONTROL) & 0x8000)
          && (GetAsyncKeyState(vk) & 0x8000);
#else
    /* Linux: the game window itself has the focus (no other process's window is ours) */
    void *w = xbox_FramebufferWindowHandle();
    int now = w && xbox_FramebufferWindowFocus(w) && (GetAsyncKeyState(VK_CONTROL) & 0x8000)
              && (GetAsyncKeyState(vk) & 0x8000);
#endif
    if (now && !*was) {
        *was = now;
        return 1;
    }
    *was = now;
    return 0;
}

/* The first pad's record: pressed this frame (+8) has bit b. */
static int pad_pressed(uint32_t b)
{
    uint32_t rec = guest_ok(MEM32(PAD_REC)) ? MEM32(MEM32(PAD_REC) + 8u) : 0;
    return rec && guest_ok(rec) && (MEM32(rec + 8u) & b);
}

static int back_pressed(void)
{
    return pad_pressed(0x20u);
}

/* To-do 377 (the user 2026-12-05 night: "Can we add "LB" as a way to copy room codes"): LB is the
 * pad's Black (0x1000 in the record; the menus' 0x20000), which neither the lobby (its roster reads B,
 * X, Y) nor the Join page looks at. */
static int lb_pressed(void)
{
    return pad_pressed(0x1000u);
}

/* To-do 401 (the user 2026-12-08: "Can we add a controller bind for the past code as well? Make it RB. If its not
 * already on PC, make it ctrl+V"; Ctrl+V already pasted): RB is the pad's White (0x2000 in the record), which the
 * lobby does not read either. */
static int rb_pressed(void)
{
    return pad_pressed(0x2000u);
}

/* Each frame of the lobby (the dispatcher's wrapper): LB or Back on the pad or Ctrl+C copies the code,
 * RB or Ctrl+V pastes a reply code (the host). */
static void lobby_frame(void)
{
    static int c_was, v_was;
    if (lb_pressed())
        online_menus_lobby_copy("LB");
    else if (back_pressed())
        online_menus_lobby_copy("Back");
    if (ctrl_key_down('C', &c_was))
        online_menus_lobby_copy("Ctrl+C");
    if (ctrl_key_down('V', &v_was) && online_menus_hosting())
        online_menus_reply_paste("Ctrl+V");
    if (rb_pressed() && online_menus_hosting())
        online_menus_reply_paste("RB");
}

/* ---- the reply code (to-do 66) ------------------------------------------------------------------- */

/* The Join page (any thread): the joiner's reply code while it is up (1; copied: "Copied" shows). */
int online_menus_join_reply(char *out, size_t n, int *copied)
{
    if (!net_system_link() || !s_reply_on || !s_join_on || s_pressed || MEM32(MP_STATE) != ST_JOIN
        || MEM32(SESSION) != 0u || online_keypad_up() || !net_xnet_reply_code(out, n))
        return 0;
    if (copied)
        *copied = GetTickCount() - s_reply_copied_at < COPIED_MS;
    return 1;
}

void online_menus_join_reply_copy(const char *how)
{
    char code[ROOM_CODE_MAX_LEN];
    if (!online_menus_join_reply(code, sizeof code, NULL))
        return;
    clip_set(code);
    s_reply_copied_at = GetTickCount();
    fprintf(stderr, "[ONLINE] reply code copied to the clipboard (Join page, %s)\n", how);
    fflush(stderr);
}

/* Each frame of the Join page while the reply code is up: LB or Back on the pad or Ctrl+C copies it. */
static void join_reply_frame(void)
{
    static int c_was;
    if (lb_pressed())
        online_menus_join_reply_copy("LB");
    else if (back_pressed())
        online_menus_join_reply_copy("Back");
    if (ctrl_key_down('C', &c_was))
        online_menus_join_reply_copy("Ctrl+C");
}

/* The host takes a reply code: the clipboard's text (text NULL) or the console's. */
void online_menus_reply_take(const char *text, const char *how)
{
    char buf[64] = "";
#ifdef _WIN32
    HANDLE h;
#endif
    if (!text) {
        const char *e = getenv("RECOMP_ONLINE_NOCLIP");     /* test copies: the PC's clipboard is the user's */
        if (e && *e == '1') {
            /* to-do 401's test: RECOMP_ONLINE_CLIPTEXT stands in for the clipboard's text */
            const char *t = getenv("RECOMP_ONLINE_CLIPTEXT");
            fprintf(stderr, "[ONLINE] clipboard left alone (RECOMP_ONLINE_NOCLIP): %s (%s)\n",
                    t ? "RECOMP_ONLINE_CLIPTEXT pasted instead" : "no paste", how);
            if (!t)
                return;
            snprintf(buf, sizeof buf, "%s", t);
            text = buf;
        }
    }
    if (!text) {
#ifdef _WIN32
        if (!OpenClipboard(NULL))
            return;
        h = GetClipboardData(CF_TEXT);
        if (h) {
            const char *p = (const char *)GlobalLock(h);
            if (p) {
                strncpy_s(buf, sizeof buf, p, _TRUNCATE);
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
#else
        if (!xbox_FramebufferWindowHandle())    /* no window, no clipboard (as OpenClipboard failing) */
            return;
        xbox_FramebufferWindowGetClipboard(buf, sizeof buf);    /* empty: "" goes on, as on Windows */
#endif
        text = buf;
    }
    s_paste_result = net_xnet_reply_take(text);
    s_paste_at = GetTickCount();
    fprintf(stderr, "[ONLINE] reply code pasted (lobby, %s): %d\n", how, s_paste_result);
    fflush(stderr);
}

void online_menus_reply_paste(const char *how)
{
    online_menus_reply_take(NULL, how);
}

int online_menus_hosting(void)
{
    return net_system_link() && net_xnet_room_status() != NET_ROOM_NOT_HOSTING;
}

/* The lobby's reply line (any thread): ONLINE_REPLY_*. */
int online_menus_lobby_reply(void)
{
    unsigned age = 0;
    int st;
    if (s_paste_result < 0)
        return ONLINE_REPLY_NONE;
    if (s_paste_result != NET_REPLY_TAKEN)
        return GetTickCount() - s_paste_at > REPLY_MSG_MS ? ONLINE_REPLY_NONE
             : s_paste_result == NET_REPLY_OTHER_ROOM ? ONLINE_REPLY_OTHER_ROOM
             : s_paste_result == NET_REPLY_OWN_CODE ? ONLINE_REPLY_OWN_CODE
             : s_paste_result == NET_REPLY_NOT_HOSTING ? ONLINE_REPLY_NONE : ONLINE_REPLY_BAD;
    st = net_xnet_reply_status(&age);
    return st == NET_REPLY_CONNECTING ? ONLINE_REPLY_CONNECTING
         : st == NET_REPLY_NO_ANSWER ? ONLINE_REPLY_NO_ANSWER : ONLINE_REPLY_NONE;
}

/* ---- X Configure: Gamemode instead of the Team Deathmatch checkbox (to-do 363) -----------------
 *
 * The user (2026-12-05): "By default it's "Map", the maps default gamemode, and you can switch it to the
 * Team Deathmatch gamemode with left and right similar to the lives/timer selector". Configure
 * (mp_configure_menu 0x00290F60) builds its rows every frame through 0x00244870 (ecx = the row {object,
 * key, callback, flags}); the Team Deathmatch row (return 0x0029188C) is a checkbox (vtable 0x005FA138,
 * 0x10 bytes: +8 the value's address = the settings block's +0x18). Its object is swapped for our own
 * picker (vtable 0x005FA124, the lives / timer rows' class, 0x1C bytes: +8 the value, +0xC min 0, +0xD
 * max 1, +0xE step 1, +0xF no wrap, +0x10 no "Unlimited", +0x14 no suffix) on the same byte, so left /
 * right, the mouse's arrows (a picker row: the item's +0x108) and the game's rules after the list (team
 * deathmatch = flag rest and victory swap off) work as for the lives / timer rows. The picker lives in
 * our block with a reference count that never reaches 0 (the list's copies add and take one; the game's
 * checkbox, no longer in the list, is freed by its own code after the call). Its value's words: the
 * picker's draw (0x00233F80, wrapped: online_menus_picker_drawn) writes the number into the row's item
 * +0x80; we write "Map" (0) or the game's own "Team Deathmatch" (1: the row's label text, copied when the
 * list looks it up at 0x00245FAD) there instead, and the label reads "Gamemode".
 * RECOMP_GAMEMODE_ROW=0: the game's checkbox. */
#define GS_INDEX      0x0077627Cu       /* s8: the map picked (8 on = a custom map, custom_maps.c) */
#define RET_TDM_ROW   0x0029188Cu       /* the Team Deathmatch row's 0x00244870 returns here */
#define RET_PLAYERS_ROW 0x00291A4Fu     /* ... Max# Players' (to-do 367 round 3: Configure Game's Server part) */
#define RET_ROW_LABEL 0x00245FADu       /* the Configure list (0x00245E80) looks up each row's label here */
#define KEY_TDM       0x0060506Cu       /* L"FT_Adv_TeamDeathMatch" */
#define VT_PICKER     0x005FA124u
#define VT_CHECKBOX   0x005FA138u
#define PICKER_REFS   0x10000000u

static DWORD s_gm_at;                   /* when our picker last went into the row */
static int s_tdm_ok;                    /* the game's "Team Deathmatch" is copied at OFF_TDM */
static int s_gmo_shown = -1;            /* to-do 427: our byte (OFF_GMV) as we last put or saw it */
static DWORD s_gmo_at;

static int gamemode_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_GAMEMODE_ROW");
        on = !(e && *e == '0');
        fprintf(stderr, "[ONLINE] X Configure: %s\n", on ? "Gamemode (Map / Team Deathmatch)"
                : "the game's Team Deathmatch checkbox (RECOMP_GAMEMODE_ROW=0)");
    }
    return on;
}

/* The Gamemode row's values: game_modes.c, k_gm_row. */
#define GM_VALUES ((uint32_t)gm_rows())

static int gm_of_value(uint32_t v)
{
    return gm_of_row((int)v);
}

/* A custom map's row has two more, both the Map mode for the game: One Flag and Tower Hold (custom_maps.c, cm_rules_rows). */
static int value_dm(uint32_t v)
{
    return gm_of_value(v) != GM_MAP;
}

static void choose_value(uint32_t v)
{
    gm_choose(gm_of_value(v), -1);
    cmap_rules_want(value_dm(v) ? 0 : (int)v);
}

/* The row's last value: on a custom map the last mode its file names. */
static uint8_t gm_last_value(void)
{
    return (uint8_t)cmap_mode_top((int8_t)MEM8(GS_INDEX));
}

/* Our Gamemode byte for this copy's pick when the game's own byte says a deathmatch. */
static uint8_t gm_value_of_pick(void)
{
    const int v = gm_row_of(gm_chosen());
    return v >= 2 ? (uint8_t)v : 1u;
}

/* Just before the Gamemode row goes into the list: Team Deathmatch hides Swap After Victory above it (0x002916A4:
 * Task Aware 0 skips that row), Map brings it back, and Gun Game hides Number of Lives (gun_game_lives_row): the row
 * moves up or down one and the cursor, on it a moment ago, would be left on the row next to it (`_work\mp6\gm424_3`
 * c02). It follows the row (the rows so far = this row's place: the vector esi {+4 begin, +8 end}, 16 bytes a row). */
static int gamemode_top_on(void);

static void gamemode_row_follow(void)
{
    static int was_idx = -1;
    static DWORD was_at;
    const int idx = guest_ok(g_esi) && guest_ok(MEM32(g_esi + 4u))
        ? (int)((MEM32(g_esi + 8u) - MEM32(g_esi + 4u)) >> 4) : -1;
    MenuCylSnap snap;
    if (gamemode_top_on())
        return;                         /* to-do 472: the row is first in the list, its place never changes */
    if (GetTickCount() - was_at > 1000u)
        was_idx = -1;                   /* a new visit */
    if (idx >= 0 && was_idx >= 0 && idx != was_idx && conker_MenuCylSnap(&snap) && snap.sel == was_idx) {
        conker_MenuCylGo(idx, 0);
        fprintf(stderr, "[ONLINE] X Configure: the Gamemode row moved %d -> %d, the cursor with it\n", was_idx, idx);
    }
    was_idx = idx;
    was_at = GetTickCount();
}

static void gamemode_row(void)
{
    static int logged;
    uint32_t row = g_ecx, cb, val, gm, own;
    if (!gamemode_on() || !guest_ok(row) || MEM32(row + 4u) != KEY_TDM)
        return;
    cb = MEM32(row);
    if (!guest_ok(cb) || MEM32(cb) != VT_CHECKBOX || !guest_ok(MEM32(cb + 8u)) || !block())
        return;
    val = MEM32(cb + 8u);
    if (MEM8(val) > 1u)
        MEM8(val) = 1u;
    /* To-do 427: the picker moves our own byte (0 Map, 1 Team Deathmatch, 2 Free for All: the game's Team Deathmatch
     * byte is 1 bit in PlrList, so 2 never goes there); the game's byte follows it (1 for both deathmatches), and
     * Free for All is this copy's pick (game_modes.c), sent to joiners with the host's rules. */
    own = s_block + OFF_GMV;
    if (GetTickCount() - s_gmo_at > 1000u)
        s_gmo_shown = -1;               /* a new visit: the game's byte, with Free for All if that was the pick */
    if (s_gmo_shown >= 0 && (int)MEM8(own) != s_gmo_shown)  /* to-do 444: a custom map's own modes only */
        MEM8(own) = (uint8_t)cmap_mode_fit((int8_t)MEM8(GS_INDEX), MEM8(own), (int)MEM8(own) - s_gmo_shown);
    if (s_gmo_shown >= 0 && (int)MEM8(own) != s_gmo_shown) {
        MEM8(val) = value_dm(MEM8(own)) ? 1u : 0u;
        choose_value(MEM8(own));
        fprintf(stderr, "[ONLINE] X Configure: Gamemode %s\n", gm_mode_name(gm_of_value(MEM8(own))));
    } else if (s_gmo_shown < 0) {
        MEM8(own) = (uint8_t)cmap_mode_fit((int8_t)MEM8(GS_INDEX), !MEM8(val) ? cmap_rules_wanted() : gm_value_of_pick(), 1);
        MEM8(val) = value_dm(MEM8(own)) ? 1u : 0u;
        choose_value(MEM8(own));
    } else if (value_dm(MEM8(own)) != (MEM8(val) != 0u)) {
        MEM8(own) = (uint8_t)cmap_mode_fit((int8_t)MEM8(GS_INDEX), MEM8(val) ? 1 : 0, 1);  /* the game changed its byte */
        MEM8(val) = value_dm(MEM8(own)) ? 1u : 0u;                                                  /* (Reset to Default) */
        choose_value(MEM8(own));
    }
    s_gmo_shown = MEM8(own);
    s_gmo_at = GetTickCount();
    gm = s_block + OFF_GM;
    MEM32(gm) = VT_PICKER;
    if (MEM32(gm + 4u) < PICKER_REFS)
        MEM32(gm + 4u) = PICKER_REFS;
    MEM32(gm + 8u) = own;
    MEM8(gm + 0xCu) = 0u;
    MEM8(gm + 0xDu) = gm_last_value();
    MEM8(gm + 0xEu) = 1u;
    MEM8(gm + 0xFu) = 0u;
    MEM8(gm + 0x10u) = 0u;
    MEM32(gm + 0x14u) = 0u;
    MEM32(row) = gm;
    s_gm_at = GetTickCount();
    gamemode_row_follow();
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: Gamemode picker in the Team Deathmatch row (value %08X = %u)\n",
                val, MEM8(val));
        fflush(stderr);
    }
}

static int gamemode_live(void)
{
    return s_block && MEM32(s_block + OFF_GM) == VT_PICKER && GetTickCount() - s_gm_at < 1000u;
}

/* ---- X Configure: the Gamemode row first (to-do 472) ----------------------------------------------------------------
 * The user (2026-12-17): "Move the game mode selector to the top of the x configure list". The rows are built anew every
 * frame (0x00244870 into the vector at esi) and handed to the Configure list (0x00245E80, [esp+4] -> the vector {+4
 * begin, +8 end}, 16 bytes a row); at the list's entry our Gamemode row (the picker at OFF_GM: the host's / a local
 * game's row of [363] and solo Dumbots' of [424]) is moved to the front, the rows above it one down. The cursor
 * [0x00875898] is an index into the list, so it stays on whatever row is at its place: every frame the same order. A new
 * visit starts on the first row, now Gamemode. RECOMP_GAMEMODE_TOP=0: the game's order (Gamemode where it was built). */
static int gamemode_top_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_GAMEMODE_TOP");
        on = !(e && *e == '0');
    }
    return on;
}

static void gamemode_to_top(uint32_t rows)
{
    static int logged;
    uint32_t b, n, i, k, keep[4];
    if (!gamemode_top_on() || !gamemode_live() || !guest_ok(rows) || !guest_ok(b = MEM32(rows + 4u)))
        return;
    n = (MEM32(rows + 8u) - b) >> 4;
    for (i = 0; i < n && i < 64u; i++)
        if (MEM32(b + 16u * i) == s_block + OFF_GM)
            break;
    if (i == 0 || i >= n || i >= 64u)
        return;
    for (k = 0; k < 4u; k++)
        keep[k] = MEM32(b + 16u * i + 4u * k);
    for (; i > 0; i--)
        for (k = 0; k < 4u; k++)
            MEM32(b + 16u * i + 4u * k) = MEM32(b + 16u * (i - 1u) + 4u * k);
    for (k = 0; k < 4u; k++)
        MEM32(b + 4u * k) = keep[k];
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Gamemode row first (to-do 472; %u rows)\n", n);
        fflush(stderr);
    }
}

/* The row's label (the list's look-up at 0x00245FAD of the Team Deathmatch key): "Gamemode"; the
 * game's own words are kept for the value. */
static uint32_t gamemode_text(uint32_t ret, uint32_t key, uint32_t game_text)
{
    uint32_t i;
    if (ret != RET_ROW_LABEL || key != KEY_TDM || !gamemode_live())
        return 0;
    if (guest_ok(game_text)) {
        for (i = 0; i + 1u < WORD_UNITS && MEM16(game_text + 2u * i); i++)
            MEM16(s_block + OFF_TDM + 2u * i) = MEM16(game_text + 2u * i);
        MEM16(s_block + OFF_TDM + 2u * i) = 0;
        s_tdm_ok = i > 0;
    }
    return word(W_GAMEMODE);
}

/* sub_00233F80 (the picker's draw: ecx = the picker, [esp+4] = the row's item) has run: our Gamemode
 * picker's value as words in the item's +0x80 (0x40 wide characters with the end). */
void online_menus_picker_drawn(uint32_t self, uint32_t item)
{
    uint32_t w, i, v;
    if (s_block && (self == s_block + OFF_JP_OBJ || self == s_block + OFF_TK_OBJ) && guest_ok(item)) {
        /* to-do 523: Points to Win, and Team Deathmatch's Kill Limit: 0 = Off */
        if (MEM8(s_block + (self == s_block + OFF_JP_OBJ ? OFF_JP_VAL : OFF_TK_VAL)))
            return;                     /* the game's own number */
        w = word(W_OFF);
        for (i = 0; w && i + 1u < 0x40u && MEM16(w + 2u * i); i++)
            MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
        if (w)
            MEM16(item + 0x80u + 2u * i) = 0;
        return;
    }
    if (s_block && self == s_block + OFF_IS_OBJ && guest_ok(item)) {     /* to-do 439: Infected at Start */
        w = word(W_INF_ONE + (MEM8(s_block + OFF_IS_VAL) & 3));
        for (i = 0; w && i + 1u < 0x40u && MEM16(w + 2u * i); i++)
            MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
        if (w)
            MEM16(item + 0x80u + 2u * i) = 0;
        return;
    }
    if (s_block && self >= s_block + OFF_MT && self < s_block + OFF_END_438 && guest_ok(item)) {    /* to-do 511 */
        if (self == s_block + OFF_WS_OBJ) {     /* to-do 438 */
            v = MEM8(s_block + OFF_WS_VAL);
            w = word(v > 0u && v < GM_SETS ? W_SET + (int)v : W_NORMAL);
        } else
            w = word(MEM8(s_block + OFF_MT_VAL((self - s_block - OFF_MT) / OFF_MT_SIZE)) ? W_ON : W_OFF);
        for (i = 0; w && i + 1u < 0x40u && MEM16(w + 2u * i); i++)
            MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
        if (w)
            MEM16(item + 0x80u + 2u * i) = 0;
        return;
    }
    if (s_block && self == s_block + OFF_PWPICK && guest_ok(item)) {   /* to-do 367: Password Off / On */
        w = word(MEM8(s_block + OFF_PWVAL) ? W_ON : W_OFF);
        for (i = 0; w && i + 1u < 0x40u && MEM16(w + 2u * i); i++)
            MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
        if (w)
            MEM16(item + 0x80u + 2u * i) = 0;
        return;
    }
    if (s_block && (self == s_block + OFF_GO_OBJ || self == s_block + OFF_AB_OBJ || self == s_block + OFF_II_OBJ
                    || self == s_block + OFF_FF_OBJ) && guest_ok(item)) {
        if (self == s_block + OFF_GO_OBJ)   /* to-do 425: Weapon Order Normal / Reverse, Abilities Off / On */
            w = word(MEM8(s_block + OFF_GO_VAL) ? W_REVERSE : W_NORMAL);
        else                            /* ... Infection's Instant Infection, Friendly Fire */
            w = word(MEM8(MEM32(self + 8u)) ? W_ON : W_OFF);
        for (i = 0; w && i + 1u < 0x40u && MEM16(w + 2u * i); i++)
            MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
        if (w)
            MEM16(item + 0x80u + 2u * i) = 0;
        return;
    }
    if (s_block && self == s_block + OFF_NM_OBJ && guest_ok(item)) {   /* to-do 367 round 3: the Server Name */
        char nm[32];
        online_menus_host_name(nm, sizeof nm);
        if (nm[0]) {
            const int stars = online_menus_streamer_name();     /* to-do 486 */
            for (i = 0; nm[i] && i + 1u < 0x40u; i++)
                MEM16(item + 0x80u + 2u * i) = stars ? (uint8_t)'*' : (uint8_t)nm[i];
            MEM16(item + 0x80u + 2u * i) = 0;
            return;
        }
        w = word(W_PUBLIC_GAME);
        for (i = 0; w && i + 1u < 0x40u && MEM16(w + 2u * i); i++)
            MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
        if (w)
            MEM16(item + 0x80u + 2u * i) = 0;
        return;
    }
    if (s_block && self == s_block + OFF_KL_OBJ && guest_ok(item)) {   /* to-do 427: Kill Limit 0 = Off */
        if (MEM8(s_block + OFF_KL_VAL))
            return;                     /* the game's own number */
        w = word(W_OFF);
        for (i = 0; w && i + 1u < 0x40u && MEM16(w + 2u * i); i++)
            MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
        if (w)
            MEM16(item + 0x80u + 2u * i) = 0;
        return;
    }
    if (!s_block || (self != s_block + OFF_GM && self != s_block + OFF_DB_OBJ) || !guest_ok(item)
        || !guest_ok(MEM32(self + 8u)))
        return;
    v = MEM8(MEM32(self + 8u));
    if (self == s_block + OFF_DB_OBJ)   /* to-do 405: Debug None / Host / All */
        w = word(v >= NET_DEBUG_ALL ? W_DEBUG_ALL : v == NET_DEBUG_HOST ? W_DEBUG_HOST : W_DEBUG_NONE);
    else if (v == 2u)
        w = word(W_FFA);                /* to-do 427 */
    else if (v == 3u)
        w = word(W_GG);                 /* to-do 425 */
    else if (gm_of_value(v) == GM_INF)
        w = word(W_INFECTION);          /* to-do 439 */
    else if (gm_of_value(v) == GM_JUG)
        w = word(W_JUGGERNAUT);         /* to-do 523 */
    else if (gm_of_value(v) == GM_ATTACK)
        w = word(W_ATTACK);
    else
        w = v == CMAP_ONEFLAG ? word(W_ONE_FLAG) : v == CMAP_TOWER ? word(W_TOWER_HOLD) : v == CMAP_PADS ? word(W_FRONT_LINE) : v == CMAP_THREE ? word(W_THREE_TOWERS) : v ? (s_tdm_ok ? s_block + OFF_TDM : 0u)
            : word(cmap_map_name((int8_t)MEM8(GS_INDEX)) ? W_CTF : W_MAP);     /* (the user: a custom map's first is "Capture the Flag") */
    if (!w)
        return;
    for (i = 0; i + 1u < 0x40u && MEM16(w + 2u * i); i++)
        MEM16(item + 0x80u + 2u * i) = MEM16(w + 2u * i);
    MEM16(item + 0x80u + 2u * i) = 0;
}

/* ---- X Configure: Allow Aim Assist (to-do 378) --------------------------------------------------
 *
 * The user (2026-12-06): "when hosting a game, add an "Allow Aim Assist" toggle to the X configure menu, off by
 * default, that allows game host to decided whether or not aim assist is allowed in their game. If off, aim assist
 * does not work for that game regardless of client settings." Only in the host's System Link / online Configure
 * (System Link's Configure, state 0x12, or the lobby's for the host; not Dumbots): a checkbox row of the game's own
 * kind (vtable 0x005FA138, +8 the value's byte, as Team Deathmatch's) on a byte of ours, put in before Reset to
 * Default (where the online Dumbots row goes: the row built with return 0x00291C2B), its label our words. Its value
 * is this copy's own choice as host (aim_assist.c: remembered in player 1's profile, sent to the joiners). */
#define RET_RESET_AA  0x00291C2Bu
#define CB_ALWAYS_AA  0x001E32A0u       /* a row's "may change": yes */
#define DUMBOTS_AA    0x00862998u       /* the Dumbots flag */
#define ST_CONFIG_AA  0x12u             /* System Link's Configure */

extern void sub_00244870(void);         /* a Configure row into the list (ecx = row, esi = the rows' vector) */

static DWORD s_aa_at;                   /* our row last built */
static int s_aa_shown = -1;             /* the checkbox's byte as we last put or saw it */

static int allow_aim_row_on(void)
{
    const uint32_t st = MEM32(MP_STATE);
    return net_system_link() && MEM32(GAME_TYPE_ADDR) == 2u && !MEM8(DUMBOTS_AA)
        && (st == ST_CONFIG_AA || (st == ST_JOIN && MEM8(HOST_FLAG_ADDR)));
}

static void allow_aim_row(void)
{
    static int logged;
    uint32_t obj, row, val;
    GRegs r;
    if (!allow_aim_row_on() || !block())
        return;
    obj = s_block + OFF_AA_OBJ;
    row = s_block + OFF_AA_ROW;
    val = s_block + OFF_AA_VAL;
    if (GetTickCount() - s_aa_at > 1000u)
        s_aa_shown = -1;                /* a new visit: the remembered choice */
    if (s_aa_shown < 0) {
        MEM8(val) = (uint8_t)(aim_assist_host_remembered() ? 1u : 0u);
        s_aa_shown = MEM8(val);
    } else if ((int)MEM8(val) != s_aa_shown) {
        s_aa_shown = MEM8(val);         /* the checkbox changed it (the list's A / left / right) */
        fprintf(stderr, "[ONLINE] X Configure: Allow Aim Assist %s\n", s_aa_shown ? "on" : "off");
        aim_assist_host_choose(s_aa_shown);
    }
    s_aa_at = GetTickCount();
    MEM32(obj) = VT_CHECKBOX;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_AA_KEY;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Allow Aim Assist row (state 0x%X, %s)\n", MEM32(MP_STATE),
                MEM8(val) ? "on" : "off");
    }
}

static uint32_t allow_aim_text(uint32_t ret, uint32_t key)
{
    int i;
    if (ret != RET_ROW_LABEL || !s_block)
        return 0;
    for (i = 0; i < GM_MUTS; i++)
        if (key == s_block + OFF_MT_KEY(i))
            return word(W_MUT_HEADS + i);       /* to-do 511 */
    if (key == s_block + OFF_MB_KEY)
        return word(W_MUTATORS);
    if (key == s_block + OFF_WS_KEY)
        return word(W_SET);             /* to-do 438 */
    if (key == s_block + OFF_IS_KEY)
        return word(W_INF_START);       /* to-do 439 */
    if (key == s_block + OFF_II_KEY)
        return word(W_INF_INSTANT);
    if (key == s_block + OFF_FF_KEY)
        return word(W_FRIENDLY);
    if (key == s_block + OFF_JP_KEY)
        return word(W_JUG_POINTS);      /* to-do 523 */
    if (key == s_block + OFF_VT_KEY(0))
        return word(W_VOTE_MAP);
    if (key == s_block + OFF_VT_KEY(1))
        return word(W_VOTE_SKIP);
    if (key == s_block + OFF_VT_KEY(2))
        return word(W_VOTE_KICK);       /* to-do 430 */
    if (key >= s_block + OFF_PS && key < s_block + OFF_END_512)
        return preset_label((int)((key - s_block - OFF_PS) / OFF_PS_SIZE));     /* to-do 512 */
    if (key == s_block + OFF_AA_KEY)
        return word(W_ALLOW_AIM);
    if (key == s_block + OFF_MU_KEY)
        return word(W_ALLOW_UNLOCKS);   /* to-do 404 */
    if (key == s_block + OFF_DB_KEY)
        return word(W_DEBUG);           /* to-do 405 */
    if (key == s_block + OFF_TK_KEY)
        return word(W_KILL_LIMIT);
    if (key == s_block + OFF_KL_KEY)
        return word(W_KILL_LIMIT);      /* to-do 427 */
    if (key == s_block + OFF_GO_KEY)
        return word(W_GG_ORDER);        /* to-do 425 */
    if (key == s_block + OFF_AB_KEY)
        return word(W_ABILITIES);
    if (key == s_block + OFF_CS_KEY)
        return word(W_SERVER);          /* to-do 367 round 3: Configure Game's parts and the Server part's rows */
    if (key == s_block + OFF_CM_KEY)
        return word(W_MAP);
    if (key == s_block + OFF_PU_KEY)
        return word(W_PUBLIC);
    if (key == s_block + OFF_NM_KEY)
        return word(W_SERVER_NAME);
    if (key == s_block + OFF_BL_KEY)
        return word(W_AUTO_BALANCE);    /* to-do 434 */
    if (key == s_block + OFF_SM_KEY)
        return word(W_STREAMER);        /* to-do 486 */
    if (key == s_block + OFF_HN_KEY)
        return word(W_HIDE_NAME);
    return 0;
}

/* ---- X Configure: Allow MP Unlocks (to-do 404) and Debug (to-do 405) ------------------------------
 *
 * Right after Allow Aim Assist, the same way (our rows on our bytes, put in before Reset to Default, in the host's
 * System Link / online Configure): "Allow MP Unlocks", a checkbox (the user: "add 'Allow MP Unlocks' option to host X
 * Configure regardless"; remembered in player 1's profile as Allow Aim Assist, default off), and for a host that runs
 * --debug "Debug", a picker None / Host / All (the lives / timer rows' class, as Gamemode; never remembered). Both go
 * to the joiners with the host's rules (net_rules.c, net_xnet KIND_RULES). After 1.0.0 the server browser's
 * Configure Game puts them in its Server part (Claude's pick, to-do 367 round 3). */
static DWORD s_mu_at, s_db_at;
static int s_mu_shown = -1, s_db_shown = -1;

static void add_row(uint32_t row)
{
    GRegs r;
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
}

/* To-do 434: "Auto Balance", a checkbox: the host's, right after Allow Aim Assist; in solo Dumbots before Reset to
 * Default. Not with Free for All or Gun Game (no teams). The setting is ours (auto_balance.c); the game's own Even
 * Teams row (Advanced) is left out: the same byte follows this one. */
static DWORD s_bl_at;
static int s_bl_shown = -1;

static void auto_balance_row(void)
{
    static int logged;
    uint32_t obj, row, val;
    if (!block() || gm_chosen() > GM_TDM)       /* Infection makes its own sides */
        return;
    obj = s_block + OFF_BL_OBJ;
    row = s_block + OFF_BL_ROW;
    val = s_block + OFF_BL_VAL;
    if (GetTickCount() - s_bl_at > 1000u)
        s_bl_shown = -1;                /* a new visit: the setting */
    if (s_bl_shown < 0)
        MEM8(val) = (uint8_t)auto_balance_chosen();
    else if ((int)MEM8(val) != s_bl_shown)
        auto_balance_choose(MEM8(val) != 0);
    s_bl_shown = MEM8(val);
    s_bl_at = GetTickCount();
    MEM32(obj) = VT_CHECKBOX;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_BL_KEY;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    add_row(row);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Auto Balance row (%s)\n", MEM8(val) ? "on" : "off");
    }
}

static void unlocks_row(void)
{
    static int logged;
    uint32_t obj, row, val;
    if (!allow_aim_row_on() || !block())
        return;
    obj = s_block + OFF_MU_OBJ;
    row = s_block + OFF_MU_ROW;
    val = s_block + OFF_MU_VAL;
    if (GetTickCount() - s_mu_at > 1000u)
        s_mu_shown = -1;                /* a new visit: the remembered choice */
    if (s_mu_shown < 0) {
        MEM8(val) = (uint8_t)(net_rules_host_unlocks_remembered() ? 1u : 0u);
        s_mu_shown = MEM8(val);
    } else if ((int)MEM8(val) != s_mu_shown) {
        s_mu_shown = MEM8(val);
        fprintf(stderr, "[ONLINE] X Configure: Allow MP Unlocks %s\n", s_mu_shown ? "on" : "off");
        net_rules_host_unlocks_choose(s_mu_shown);
    }
    s_mu_at = GetTickCount();
    MEM32(obj) = VT_CHECKBOX;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_MU_KEY;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    add_row(row);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Allow MP Unlocks row (%s)\n", MEM8(val) ? "on" : "off");
    }
}

static void debug_row(void)
{
    static int logged;
    uint32_t obj, row, val;
    if (!allow_aim_row_on() || !settings_debug_launch() || !block())
        return;
    obj = s_block + OFF_DB_OBJ;
    row = s_block + OFF_DB_ROW;
    val = s_block + OFF_DB_VAL;
    if (GetTickCount() - s_db_at > 1000u)
        s_db_shown = -1;                /* a new visit: the choice in force */
    if (s_db_shown < 0) {
        MEM8(val) = (uint8_t)net_rules_host_debug();
        s_db_shown = MEM8(val);
    } else if ((int)MEM8(val) != s_db_shown) {
        if (MEM8(val) > NET_DEBUG_ALL)
            MEM8(val) = NET_DEBUG_ALL;
        s_db_shown = MEM8(val);
        fprintf(stderr, "[ONLINE] X Configure: Debug %s\n",
                s_db_shown == NET_DEBUG_ALL ? "All" : s_db_shown == NET_DEBUG_HOST ? "Host" : "None");
        net_rules_host_debug_set(s_db_shown);
    }
    s_db_at = GetTickCount();
    MEM32(obj) = VT_PICKER;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0u;              /* None */
    MEM8(obj + 0xDu) = NET_DEBUG_ALL;   /* All */
    MEM8(obj + 0xEu) = 1u;
    MEM8(obj + 0xFu) = 0u;
    MEM8(obj + 0x10u) = 0u;
    MEM32(obj + 0x14u) = 0u;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_DB_KEY;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    add_row(row);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Debug row (%u)\n", MEM8(val));
    }
}

/* ---- the lobby's X panel: the host's Aim Assist (to-do 378) --------------------------------------
 *
 * The user (2026-12-06), asked whether joiners see the host's choice: "Add it to the "X" mission brief that appears
 * when pressing X at the pre-game player lobby." That brief is the map details panel mp_map_details_draw 0x00220290
 * with the settings in use (its argument 1, from 0x00223B90): label lines 0x002018F0 (thiscall: ecx = the text or a
 * key, [esp+4] = 1 for a text, eax = an x / y pair, esi = the panel) each with a checkbox 0x002019F0 (eax = the
 * panel, [esp+4] = ticked; the panel's +8 x moved by [0x0075E118] for it, then +0xC y += +0x10 and x = -98), the
 * scale 0x00218BC0 (cdecl, three floats) before each. Just before its end (0x00201560 at 0x002210E7, return
 * 0x002210EC; esi = the panel) one more line of that kind: "Aim Assist" and the game's choice, for everyone in a
 * System Link / online lobby. */
#define RET_PANEL_END 0x002210ECu
#define RET_PANEL_TOP 0x002203B5u       /* mp_map_details_draw's call of the panel's start 0x00200DB0 */
#define PANEL_DOWN    0x0064908Cu       /* 20.0: how much lower the lobby's brief starts (its argument 1) */
#define PANEL_TICK_DX 0x0075E118u

static int panel_line_wanted(uint32_t ebp)
{
    return MEM8(ebp + 8u) && net_system_link() && MEM32(GAME_TYPE_ADDR) == 2u && MEM32(SESSION) == 2u;
}

/* The panel's start (0x00200DB0's wrapper, after its body; edi = the panel): the lobby's brief starts 20 units
 * lower than the map list's panel, which left our extra line half under the frame; with our line coming, the lines
 * start 4 units higher (10 or 20 put the first line into the panel's title) and our line comes a quarter of a
 * step closer to the one above (online_menus_panel_end). */
static uint32_t s_panel_lives_at;       /* the details' Number of Lives read as none while they are drawn */
static uint8_t s_panel_lives;
#define PANEL_AWARE   0x00862990u       /* u8: Dumbots' Task Aware, the panel's "Mission Aware" (TASK_AWARE below) */
static int s_panel_aware = -1;          /* ... as it was, while the panel draws what the map can play */

/* mp_map_details_draw was called by the map list (return 0x0022161C), not by the lobby's X. ebp is another by now: its frame is found from the panel, which stands
 * 0xD0 below the frame's end, rounded down to 16. */
static int panel_in_list(uint32_t panel)
{
    uint32_t at;
    for (at = panel + 0xD0u; at < panel + 0xE0u; at += 4u)
        if (MEM32(at + 4u) == 0x0022161Cu)
            return 1;
    return 0;
}

static int s_info;                      /* lines of a custom map's own on the panel, 0 = the settings */
static uint32_t s_info_text[11];
static float s_info_y;

void online_menus_panel_start(uint32_t ret, uint32_t panel)
{
    /* The Details panel's settings (mp_map_details_draw keeps their address at its esp + 0xCC, the panel at + 0x20):
     * with Gun Game picked its "No# Lives" says Unlimited (the user 2026-12-15: no lives with Gun Game). */
    if (ret == RET_PANEL_TOP && guest_ok(panel)) {
        const uint32_t set = MEM32(panel + 0xACu);
        s_panel_lives_at = 0;
        if (guest_ok(set) && MEM8(set + 0x12u) && gm_no_lives_next(MEM8(set + 0x18u))) {
            s_panel_lives_at = set + 0x12u;
            s_panel_lives = MEM8(set + 0x12u);
            MEM8(set + 0x12u) = 0;
        }
    }
    /* Dumbots' map list: "Mission Aware" = the mode is Map (Capture the Flag...). A custom map (to-do 444) may offer other
     * modes only: X Configure and the match then go by the nearest it does (cmap_mode_fit), and so does this line. Until
     * 2026-12-20 it showed a tick there while X Configure showed a cross. */
    s_panel_aware = -1;
    if (ret == RET_PANEL_TOP && MEM8(0x00862998u) && MEM32(0x00776BE0u)) {
        const int index = (int8_t)MEM8(0x0077627Cu);
        {
            const int had = MEM8(PANEL_AWARE) ? cmap_rules_wanted() : (int)gm_value_of_pick();
            const int fit = cmap_mode_fit(index, had, 1);
            if (value_dm((uint32_t)fit) != value_dm((uint32_t)had)) {
                s_panel_aware = MEM8(PANEL_AWARE);
                MEM8(PANEL_AWARE) = !value_dm((uint32_t)fit);
            }
        }
    }
    /* The map list on a custom map with an author or a description: its panel tells of the map instead of the settings (docs/berri-editor.md 8: "an info
     * panel"; X Configure and the lobby's X keep those). The game's lines go far below the panel, ours are drawn at its end. */
    s_info = 0;
    if (ret == RET_PANEL_TOP && guest_ok(panel) && panel_in_list(panel) && (s_info = cmap_info_lines((int8_t)MEM8(0x0077627Cu), s_info_text, 11)) > 0) {
        s_info_y = MEMF(panel + 0xCu);
        MEMF(panel + 0xCu) += 4000.0f;
    }
    if (ret == RET_PANEL_TOP && guest_ok(panel) && panel_line_wanted(g_ebp))
        MEMF(panel + 0xCu) -= 0.2f * MEMF(PANEL_DOWN);
}

extern void sub_00218BC0(void);         /* the text scale (cdecl x, y, size) */
extern void sub_002018F0(void);
extern void sub_002019F0(void);

void online_menus_panel_end(void)
{
    static int logged;
    const uint32_t panel = g_esi, at = s_block + OFF_AA_AT;
    uint32_t text;
    GRegs r;
    if (MEM32(g_esp) == RET_PANEL_END && s_panel_lives_at) {
        MEM8(s_panel_lives_at) = s_panel_lives;
        s_panel_lives_at = 0;
    }
    if (MEM32(g_esp) == RET_PANEL_END && s_panel_aware >= 0) {
        MEM8(PANEL_AWARE) = (uint8_t)s_panel_aware;
        s_panel_aware = -1;
    }
    if (MEM32(g_esp) == RET_PANEL_END && s_info > 0 && guest_ok(panel) && block()) {
        int i;
        float y = s_info_y;
        for (i = 0; i < s_info; i++) {
            g_save(&r);
            g_push(0x3EB851ECu);        /* (1.25, 1.4, 0.36): the settings lines' look, smaller */
            g_push(0x3FB33333u);
            g_push(0x3FA00000u);
            g_push(0);
            sub_00218BC0();
            g_restore(&r);
            MEMF(at) = -98.0f;
            MEMF(at + 4u) = y;
            g_save(&r);
            g_ecx = s_info_text[i];
            g_eax = at;
            g_esi = panel;
            g_push(1);                  /* the text itself, not a key */
            g_push(0);
            sub_002018F0();
            g_restore(&r);
            y += MEMF(panel + 0x10u) * (i == 1 ? 1.25f : 0.85f);
        }
        s_info = 0;
    }
    if (MEM32(g_esp) != RET_PANEL_END || !panel_line_wanted(g_ebp) || !guest_ok(panel)
        || !(text = word(W_AIM_LINE)))
        return;
    g_save(&r);
    g_push(0x3EE66666u);                /* the checkbox lines' scale (1.25, 1.4, 0.45) */
    g_push(0x3FB33333u);
    g_push(0x3FA00000u);
    g_push(0);
    sub_00218BC0();
    g_restore(&r);
    MEMF(panel + 0xCu) -= 0.25f * MEMF(panel + 0x10u);    /* a little closer to the line above: room below */
    MEMF(at) = MEMF(panel + 8u);
    MEMF(at + 4u) = MEMF(panel + 0xCu);
    g_save(&r);
    g_ecx = text;
    g_eax = at;
    g_esi = panel;
    g_push(1);                          /* the text itself, not a key */
    g_push(0);
    sub_002018F0();
    g_restore(&r);
    MEMF(panel + 8u) += MEMF(PANEL_TICK_DX);
    g_save(&r);
    g_eax = panel;
    g_push((uint32_t)(aim_assist_game_allows() ? 1 : 0));
    g_push(0);
    sub_002019F0();
    g_restore(&r);
    MEMF(panel + 0xCu) += MEMF(panel + 0x10u);
    MEMF(panel + 8u) = -98.0f;
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] the lobby's X panel: the Aim Assist line (%s)\n",
                aim_assist_game_allows() ? "on" : "off");
    }
}

/* ---- Max# Players after the map pick (to-do 362) -----------------------------------------------
 *
 * The user (2026-12-05): "if you go back to the map selector screen you can change the player number
 * again? If the current number of players is higher than the new player number, players get kicked
 * starting at the latest joining player and moving up" [bots go first, then the latest joiners].
 * The game greys the row once a session exists (its "may change" callback 0x00290930 answers "no
 * session"); for the host of a System Link session it answers yes (online_menus_players_row_open).
 * The number takes effect where the game takes the block anyway, at the map pick (mp_settings_load
 * 0x00292990: the block 0x00862C84 and the advert's / player list's most [0x00862C64]); after it, for an
 * open session, the host's join check ([0x00862CB0] public slots, 0x0025F339) and the session's size
 * [0x006BED9C] follow (online_menus_settings_loaded). Bots need nothing: the host's bots fill the match
 * up to Max# Players less the humans when it starts (net_bots.c), so fewer places mean fewer bots first.
 * Humans over the number: the host counts them as the game does (0x00289250: its signed-in local
 * players and each machine's players, machines being joined / timed out / leaving left out) and asks
 * the last machine in its table (the latest joiner) to leave (net_xnet's KIND_LEAVE, again every
 * 250 ms); after 1.5 s it drops that machine itself (state 4 at +0x754: the game's own removal next
 * frame, "... has left", the player list to the others; an honest copy left at the first ask, but the game's
 * exit below never tells the host), then the next if still too many. To-do 385: from the drop the host watches
 * that copy's game data (net_xnet_leave_watch): still sending after a second, it ignored the ask (a modified
 * copy does) and is put out for the rest of the session (its id and address refused, the others told to drop
 * it); one that left when asked may come back. The joiner's
 * copy leaves the lobby the game's own way for a joiner who lacks the host's map (0x0028CAF0's start,
 * map index 0xFF: FUN_002955D0(1) and a message box), our words in the message. */
#define GAME_TYPE     0x00863D04u       /* 1 local, 2 System Link, 3 Live */
#define HOST_FLAG     0x00862C5Cu
#define MOST_PLAYERS  0x00862C64u       /* s8: the session's most (advert, player list) */
#define PUBLIC_SLOTS  0x00862CB0u       /* s32: the host's join check */
#define PRIVATE_SLOTS 0x00862CB4u
#define SESSION_SIZE  0x006BED9Cu
#define LOCAL_MASK    0x0086E980u       /* u8: this machine's players signed in */
#define MACHINES      0x00864EC8u       /* the remote machines, 0xA50 each: +0x754 state, +0x758 players */
#define MACHINE_COUNT 0x00864EC1u
#define MAP_INDEX     0x0077627Cu
#define KEY_NO_LEVEL  0x00602544u       /* L"FT_Msg_GI_ErrorHaventGotLevel" */
#define KICK_EVERY_MS 250u
#define KICK_DROP_MS  1500u
#define KICKED_MSG_MS 15000u

static uint32_t s_kick_id;              /* the machine asked to leave (our network id), 0 none */
static DWORD s_kick_at, s_kick_sent_at;
static int s_xn_off = -1;               /* where a machine entry holds its XNADDR's abEnet (02 4B id) */
static DWORD s_kicked_at;               /* the joiner: when this copy was put out (its message's words) */
static int s_kicked_old_map = -1;
static int s_kicked_reason;             /* ... why (the host's ask): 1 the player limit, 4 voted out (to-do 430; 2 and 3 are
                                           the dedicated server's: kick, ban) */
static DWORD s_match_kicked_at;         /* ... out of a match (match_kick_frame) */

static int hosting_session(void)
{
    return net_system_link() && MEM32(GAME_TYPE) == 2u && MEM8(HOST_FLAG) && MEM32(SESSION) == 2u;
}

/* 0x00290930 (Max# Players' "may change") answered no: yes for the host of an open System Link lobby. */
int online_menus_players_row_open(void)
{
    static int logged;
    if (!hosting_session())
        return 0;
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] Max# Players: changeable in the open session (host)\n");
    }
    return 1;
}

/* mp_settings_load (0x00292990) has run: an open session's join check and size follow the new most. */
void online_menus_settings_loaded(void)
{
    int most;
    if (!hosting_session())
        return;
    most = (int8_t)MEM8(MOST_PLAYERS);
    if (most < 2 || most > 16)
        return;
    if ((int)MEM32(PUBLIC_SLOTS) != most - (int)MEM32(PRIVATE_SLOTS) || (int)MEM32(SESSION_SIZE) != most)
        fprintf(stderr, "[ONLINE] Max# Players %d: the open session's limit (was %d)\n", most,
                (int)MEM32(SESSION_SIZE));
    MEM32(PUBLIC_SLOTS) = (uint32_t)(most - (int)MEM32(PRIVATE_SLOTS));
    MEM32(SESSION_SIZE) = (uint32_t)most;
}

/* A machine entry's network id (its XNADDR's abEnet 02 4B <id>), 0 = not found. */
static uint32_t machine_net_id(uint32_t e)
{
    int off;
    if (s_xn_off < 0) {
        for (off = 0; off + 6 <= 0xA50; off++)
            if (MEM8(e + (uint32_t)off) == 0x02u && MEM8(e + (uint32_t)off + 1u) == 0x4Bu
                && MEM32(e + (uint32_t)off + 2u)) {
                s_xn_off = off;
                fprintf(stderr, "[ONLINE] a machine entry's XNADDR abEnet at +0x%X\n", off);
                break;
            }
        if (s_xn_off < 0)
            return 0;
    }
    if (MEM8(e + (uint32_t)s_xn_off) != 0x02u || MEM8(e + (uint32_t)s_xn_off + 1u) != 0x4Bu)
        return 0;
    return MEM32(e + (uint32_t)s_xn_off + 2u);
}

static int machine_counted(uint32_t e)
{
    uint32_t st = MEM32(e + 0x754u);
    return st != 1u && st != 3u && st != 4u;
}

static int bits2(uint32_t m)
{
    return (int)(m & 1u) + (int)(m >> 1 & 1u);
}

/* The humans in this host's session (as the game counts them, 0x00289250: its signed-in local players and each
 * remote machine's, machines joining / timed out / leaving left out); the latest joiner's machine into *last. */
static int session_humans(int *last)
{
    int n = (int8_t)MEM8(MACHINE_COUNT), humans = bits2(MEM8(LOCAL_MASK)), m;
    if (last)
        *last = -1;
    if (n > 15)
        n = 15;
    for (m = 0; m < n; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
        if (!machine_counted(e))
            continue;
        humans += bits2(MEM8(e + 0x758u));
        if (last && (MEM8(e + 0x758u) & 3u))
            *last = m;
    }
    return humans;
}

/* The host, each frame of the multiplayer menus: players over the most leave, the latest joiner first. */
static void kick_frame(void)
{
    int most, humans, n, m, last = -1;
    DWORD now = GetTickCount();
    if (!hosting_session()) {
        s_kick_id = 0;
        return;
    }
    most = (int8_t)MEM8(MOST_PLAYERS);
    if (most < 2 || most > 16)
        return;
    n = (int8_t)MEM8(MACHINE_COUNT);
    if (n > 15)
        n = 15;
    humans = bits2(MEM8(LOCAL_MASK));
    for (m = 0; m < n; m++) {
        uint32_t e = MACHINES + 0xA50u * (uint32_t)m;
        if (!machine_counted(e))
            continue;
        humans += bits2(MEM8(e + 0x758u));
        if (MEM8(e + 0x758u) & 3u)
            last = m;
    }
    if (s_kick_id) {
        int at = -1;
        for (m = 0; m < n; m++)
            if (machine_net_id(MACHINES + 0xA50u * (uint32_t)m) == s_kick_id)
                at = m;
        if (at < 0 || !machine_counted(MACHINES + 0xA50u * (uint32_t)at)) {
            fprintf(stderr, "[ONLINE] the player put out has left (%d players, most %d)\n", humans, most);
            s_kick_id = 0;
        } else if (now - s_kick_at >= KICK_DROP_MS) {
            MEM32(MACHINES + 0xA50u * (uint32_t)at + 0x754u) = 4u;  /* the game removes it next frame */
            fprintf(stderr, "[ONLINE] machine %d dropped by the host (it did not leave in %u ms)\n", at,
                    KICK_DROP_MS);
            net_xnet_leave_watch(s_kick_id);    /* to-do 385: still sending, it is put out for the session */
            s_kick_id = 0;
        } else if (now - s_kick_sent_at >= KICK_EVERY_MS) {
            net_xnet_send_leave(s_kick_id, 1);
            s_kick_sent_at = now;
        }
        return;
    }
    if (humans <= most || last < 0)
        return;
    s_kick_id = machine_net_id(MACHINES + 0xA50u * (uint32_t)last);
    s_kick_at = s_kick_sent_at = now;
    fprintf(stderr, "[ONLINE] %d players, most %d: the latest joiner (machine %d, id %08X) is asked to leave\n",
            humans, most, last, s_kick_id);
    if (!s_kick_id || !net_xnet_send_leave(s_kick_id, 1)) {
        MEM32(MACHINES + 0xA50u * (uint32_t)last + 0x754u) = 4u;
        fprintf(stderr, "[ONLINE] no way to ask it: machine %d dropped by the host\n", last);
        s_kick_id = 0;
    }
    fflush(stderr);
}

/* The waiting room / lobby (0x0028CAF0) is about to run: a joiner the host asked to leave goes out the
 * way the game puts out a joiner without the host's map (map index 0xFF at its start). 1 = so for this
 * call (online_menus_lobby_after puts the map index back). */
int online_menus_lobby_before(void)
{
    int r;
    if (!net_system_link() || MEM8(HOST_FLAG) || MEM32(SESSION) != 2u)
        return 0;
    if (!(r = net_xnet_leave_asked()))
        return 0;
    s_kicked_old_map = MEM8(MAP_INDEX);
    MEM8(MAP_INDEX) = 0xFFu;
    s_kicked_at = GetTickCount();
    s_kicked_reason = r;
    fprintf(stderr, "[ONLINE] the host put this player out (reason %d): leaving the lobby\n", r);
    fflush(stderr);
    return 1;
}

void online_menus_lobby_after(int put_out)
{
    if (put_out && s_kicked_old_map >= 0) {
        MEM8(MAP_INDEX) = (uint8_t)s_kicked_old_map;
        s_kicked_old_map = -1;
    }
}

/* Its message box asks for the "haven't got the level" words: ours while this copy was just put out. */
static uint32_t kicked_text(uint32_t key)
{
    if (key != KEY_NO_LEVEL || !s_kicked_at || GetTickCount() - s_kicked_at > KICKED_MSG_MS)
        return 0;
    return word(s_kicked_reason == 4 ? W_KICKED_VOTE : W_KICKED);
}

/* To-do 430: put out in the middle of a match (the host's ask, as in the lobby): the game's own way out of a networked
 * match, 0x002955D0(1), the multiplayer pause's Quit (0x001F9B20): the session left, back to the multiplayer menus. Taken
 * from the dedicated server's branch (to-do 371), where it was seen working; votes_draw.cpp says why. */
extern void sub_002955D0(void);

static void match_kick_frame(void)
{
    GRegs keep;
    int r;
    if (MEM8(HOST_FLAG))
        return;
    /* In no session: an ask still arriving from the game this copy left (the host repeats it until it drops the player) is
     * let go, or the next game joined would be left at once. */
    if (MEM32(SESSION) == 0u) {
        if ((r = net_xnet_leave_asked()) != 0)
            fprintf(stderr, "[ONLINE] an ask to leave (reason %d) from a game this copy is no longer in: dropped\n", r);
        return;
    }
    if (MEM32(GAME_TYPE) != 2u || MEM32(SESSION) != 3u || MEM32(0x007FA1F8u) < 0x4Bu || !(r = net_xnet_leave_asked()))
        return;                         /* (levels below 0x4B: a load, the menus) */
    s_kicked_reason = r;
    s_match_kicked_at = GetTickCount();
    fprintf(stderr, "[ONLINE] the host put this player out of the match (reason %d): leaving the match\n", r);
    fflush(stderr);
    g_save(&keep);
    g_push(1);                          /* cdecl: the argument */
    g_push(0);                          /* return address */
    sub_002955D0();
    g_restore(&keep);
}

/* 1 = this copy was voted out of a match in the last ms (votes.c; the lobby's way has the game's message box). */
int online_menus_voted_out(unsigned ms)
{
    return s_match_kicked_at && s_kicked_reason == 4 && GetTickCount() - s_match_kicked_at < ms;
}

/* ---- X Configure: Gamemode in solo Dumbots (to-do 424) ------------------------------------------------------------
 * The user (2026-12-10 (day)): "Add the game-mode option to the solo/bot x config menu"; asked how it goes with the
 * Dumbot Configure page's Task Aware, which decides it in Dumbots (mp_match_start 0x0025B1B8: with the Dumbots flag
 * [0x00862998] set the match is a team game when Task Aware [0x00862990] is 0, else when the Team Deathmatch byte
 * [0x00862C9C] is 1): "Same as task aware". Dumbots' Configure (context [0x00776BE0] set) skips the Team Deathmatch
 * row (0x002917B5 jumps to Reset to Default), so the row goes in before Reset to Default (its row build returns to
 * 0x00291C2B): the Gamemode picker of [363] (label and words the same) on a byte of ours, 1 = Team Deathmatch =
 * Task Aware off, 0 = Map = Task Aware on. Both ways: Task Aware changed on its page shows here at the next visit; a
 * change here writes Task Aware (its "on" value as it was, 1 if never seen) into the setup in use and saves the
 * setup (dumbots_setup_save of the map in the list, in memory; the profile as the game saves it). RECOMP_GAMEMODE_ROW=0
 * leaves it out too. */
#define DUMBOTS_CTX   0x00776BE0u
#define TASK_AWARE    0x00862990u
#define GS_MAP        0x0077627Bu       /* s8: the map list's map */
extern void sub_0023B5D0(void);         /* dumbots_setup_save (cdecl map) */

static int s_gs_shown = -1;             /* the picker's byte as we last put or saw it */
static uint8_t s_gs_on = 1;             /* Task Aware's "on" value last seen */
static DWORD s_gs_at;

static void gamemode_solo_row(void)
{
    static int logged;
    uint32_t gm, row, val;
    GRegs r;
    /* the game's own test for Dumbots' Configure (0x002917B5; not net_system_link: that is the setting) */
    if (MEM32(g_esp) != RET_RESET_AA || !MEM8(DUMBOTS_AA) || !MEM32(DUMBOTS_CTX) || !gamemode_on() || !block())
        return;
    gm = s_block + OFF_GM;
    row = s_block + OFF_GS_ROW;
    val = s_block + OFF_GS_VAL;
    if (MEM8(TASK_AWARE))
        s_gs_on = MEM8(TASK_AWARE);
    if (GetTickCount() - s_gs_at > 1000u)
        s_gs_shown = -1;                /* a new visit: Task Aware's */
    if (s_gs_shown >= 0 && (int)MEM8(val) != s_gs_shown)    /* to-do 444: a custom map's own modes only */
        MEM8(val) = (uint8_t)cmap_mode_fit((int8_t)MEM8(GS_INDEX), MEM8(val), (int)MEM8(val) - s_gs_shown);
    if (s_gs_shown >= 0 && (int)MEM8(val) != s_gs_shown) {
        const int map = (int8_t)MEM8(GS_MAP);
        MEM8(TASK_AWARE) = value_dm(MEM8(val)) ? 0u : s_gs_on;
        choose_value(MEM8(val));  /* to-do 427: 2 = Free for All (Task Aware off, as Team Deathmatch) */
        fprintf(stderr, "[ONLINE] X Configure (Dumbots): Gamemode %s, Task Aware %u (to-do 424)\n",
                gm_mode_name(gm_of_value(MEM8(val))), MEM8(TASK_AWARE));
        if (map >= 0 && map < 32) {
            g_save(&r);
            g_push((uint32_t)map);
            g_push(0);                  /* return address (cdecl: the caller pops the map) */
            sub_0023B5D0();
            g_restore(&r);
        }
    } else {
        const uint8_t had = MEM8(TASK_AWARE) ? (uint8_t)cmap_rules_wanted() : gm_value_of_pick();
        const uint8_t want = (uint8_t)cmap_mode_fit((int8_t)MEM8(GS_INDEX), had, 1);
        if (want != had) {
            MEM8(TASK_AWARE) = value_dm(want) ? 0u : s_gs_on;
            choose_value(want);
        }
        if (s_gs_shown < 0)
            choose_value(want);   /* a new visit: the pick follows what the row shows */
        MEM8(val) = want;
    }
    s_gs_shown = MEM8(val);
    s_gs_at = GetTickCount();
    MEM32(gm) = VT_PICKER;
    if (MEM32(gm + 4u) < PICKER_REFS)
        MEM32(gm + 4u) = PICKER_REFS;
    MEM32(gm + 8u) = val;
    MEM8(gm + 0xCu) = 0u;
    MEM8(gm + 0xDu) = gm_last_value();
    MEM8(gm + 0xEu) = 1u;
    MEM8(gm + 0xFu) = 0u;
    MEM8(gm + 0x10u) = 0u;
    MEM32(gm + 0x14u) = 0u;
    MEM32(row) = gm;
    MEM32(row + 4u) = KEY_TDM;          /* the label "Gamemode", the value's "Team Deathmatch": [363]'s look-ups */
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    s_gm_at = GetTickCount();
    gamemode_row_follow();              /* Swap After Victory or Number of Lives above came or went */
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure (Dumbots): the Gamemode row (Task Aware %u = %s)\n", MEM8(TASK_AWARE),
                MEM8(val) ? "Team Deathmatch" : "Map");
    }
}

/* ---- X Configure: Kill Limit (to-do 427, Free for All) -----------------------------------------------------------
 * Shown while the Gamemode row says Free for All (Dumbots' row, built just before it, or the host's / a local game's
 * row earlier in the list): a picker of the lives / timer rows' class on a byte of ours, Off (0) and 5 to 50 in steps
 * of 5 (the user's pick: "Off, 5-50 by 5, default 20"), put in before Reset to Default; this copy's own choice
 * (game_modes.c), sent to joiners with the host's rules. */
static int s_kl_shown = -1;
static DWORD s_kl_at;

static void kill_limit_row(void)
{
    uint32_t obj, row, val, mode;
    const DWORD now = GetTickCount();
    GRegs r;
    if (MEM32(g_esp) != RET_RESET_AA || !gamemode_on() || !block())
        return;
    if (MEM8(DUMBOTS_AA) && MEM32(DUMBOTS_CTX))
        mode = now - s_gs_at < 1000u ? MEM8(s_block + OFF_GS_VAL) : 0u;
    else
        mode = now - s_gmo_at < 1000u ? MEM8(s_block + OFF_GMV) : 0u;
    if (mode != 2u)
        return;
    obj = s_block + OFF_KL_OBJ;
    row = s_block + OFF_KL_ROW;
    val = s_block + OFF_KL_VAL;
    if (now - s_kl_at > 1000u)
        s_kl_shown = -1;                /* a new visit: the remembered pick */
    if (s_kl_shown < 0)
        MEM8(val) = (uint8_t)gm_kill_limit_chosen();
    else if ((int)MEM8(val) != s_kl_shown)
        gm_choose(-1, MEM8(val));
    s_kl_shown = MEM8(val);
    s_kl_at = now;
    MEM32(obj) = VT_PICKER;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0u;
    MEM8(obj + 0xDu) = 50u;
    MEM8(obj + 0xEu) = 5u;
    MEM8(obj + 0xFu) = 0u;
    MEM8(obj + 0x10u) = 0u;
    MEM32(obj + 0x14u) = 0u;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_KL_KEY;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
}

/* ---- X Configure: Gun Game's Weapon Order and Abilities (to-do 425) ------------------------------------------------
 * Shown while the Gamemode row says Gun Game, as Kill Limit with Free for All: two pickers on bytes of ours, Weapon
 * Order Normal / Reverse and Abilities Off / On (the user's plan: "Weapon Order", "Abilities: On/Off toggle selecting
 * whether players can use the med-gun/hacker"); this copy's own choice (game_modes.c), sent to joiners with the
 * host's rules. Gun Game + (to-do 426) comes later. */
static int s_go_shown = -1, s_ab_shown = -1;
static DWORD s_go_at;

static void gg_picker_row(uint32_t obj, uint32_t row, uint32_t val, uint32_t key)
{
    GRegs r;
    MEM32(obj) = VT_PICKER;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0u;
    MEM8(obj + 0xDu) = 1u;
    MEM8(obj + 0xEu) = 1u;
    MEM8(obj + 0xFu) = 0u;
    MEM8(obj + 0x10u) = 0u;
    MEM32(obj + 0x14u) = 0u;
    MEM32(row) = obj;
    MEM32(row + 4u) = key;
    MEM32(row + 8u) = CB_ALWAYS_AA;
    MEM32(row + 0xCu) = 3u;
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
}

static void gun_game_rows(void)
{
    uint32_t mode;
    const DWORD now = GetTickCount();
    if (MEM32(g_esp) != RET_RESET_AA || !gamemode_on() || !block())
        return;
    if (MEM8(DUMBOTS_AA) && MEM32(DUMBOTS_CTX))
        mode = now - s_gs_at < 1000u ? MEM8(s_block + OFF_GS_VAL) : 0u;
    else
        mode = now - s_gmo_at < 1000u ? MEM8(s_block + OFF_GMV) : 0u;
    if (mode != 3u)
        return;
    if (now - s_go_at > 1000u)
        s_go_shown = s_ab_shown = -1;   /* a new visit: the remembered picks */
    if (s_go_shown < 0)
        MEM8(s_block + OFF_GO_VAL) = (uint8_t)gm_gg_reverse_chosen();
    else if ((int)MEM8(s_block + OFF_GO_VAL) != s_go_shown)
        gm_gg_choose(MEM8(s_block + OFF_GO_VAL) ? 1 : 0, -1);
    if (s_ab_shown < 0)
        MEM8(s_block + OFF_AB_VAL) = (uint8_t)gm_gg_abilities_chosen();
    else if ((int)MEM8(s_block + OFF_AB_VAL) != s_ab_shown)
        gm_gg_choose(-1, MEM8(s_block + OFF_AB_VAL) ? 1 : 0);
    s_go_shown = MEM8(s_block + OFF_GO_VAL);
    s_ab_shown = MEM8(s_block + OFF_AB_VAL);
    s_go_at = now;
    gg_picker_row(s_block + OFF_GO_OBJ, s_block + OFF_GO_ROW, s_block + OFF_GO_VAL, s_block + OFF_GO_KEY);
    gg_picker_row(s_block + OFF_AB_OBJ, s_block + OFF_AB_ROW, s_block + OFF_AB_VAL, s_block + OFF_AB_KEY);
}

/* ---- X Configure: Weapon Set (to-do 438) ---------------------------------------------------------------------------
 * Shown while the Gamemode row says Team Deathmatch or Free for All (the user's pick; the maps' own games lean on the
 * class tools, Gun Game has its own weapons): Normal and the five sets of game_modes.c; this copy's own choice, sent to
 * joiners with the host's rules. */
static int s_ws_shown = -1;
static DWORD s_ws_at;

static void weapon_set_row(void)
{
    const uint32_t val = s_block + OFF_WS_VAL;
    const DWORD now = GetTickCount();
    uint32_t mode;
    if (MEM32(g_esp) != RET_RESET_AA || !gamemode_on() || !s_block)
        return;
    if (MEM8(DUMBOTS_AA) && MEM32(DUMBOTS_CTX))
        mode = now - s_gs_at < 1000u ? MEM8(s_block + OFF_GS_VAL) : 0u;
    else
        mode = now - s_gmo_at < 1000u ? MEM8(s_block + OFF_GMV) : 0u;
    if (mode != 1u && mode != 2u)
        return;
    if (now - s_ws_at > 1000u)
        s_ws_shown = -1;                /* a new visit: the remembered pick */
    if (s_ws_shown < 0)
        MEM8(val) = (uint8_t)gm_set_chosen();
    else if ((int)MEM8(val) != s_ws_shown)
        gm_set_choose(MEM8(val));
    s_ws_shown = MEM8(val);
    s_ws_at = now;
    gg_picker_row(s_block + OFF_WS_OBJ, s_block + OFF_WS_ROW, val, s_block + OFF_WS_KEY);
    MEM8(s_block + OFF_WS_OBJ + 0xDu) = GM_SETS - 1;    /* the most: not Off / On (the list keeps a pointer to it) */
}

/* ---- X Configure: Infected at Start (to-do 439) --------------------------------------------------------------------
 * Shown while the Gamemode row says Infection: how many players begin as Tediz, one, one in four, one in three or half (the
 * user 2026-12-25: "A row in Configure Game"); then Instant Infection, Off / On: the infected's Dagger kills with one hit (the
 * user 2026-12-26). This copy's own choices, sent to joiners with the host's rules. */
static int s_is_shown = -1, s_ii_shown = -1;
static DWORD s_is_at;

/* The Gamemode row's value as it stands in the list being built, 0 = no such row. */
static uint32_t gamemode_value_now(void)
{
    const DWORD now = GetTickCount();
    if (MEM8(DUMBOTS_AA) && MEM32(DUMBOTS_CTX))
        return now - s_gs_at < 1000u ? MEM8(s_block + OFF_GS_VAL) : 0u;
    return now - s_gmo_at < 1000u ? MEM8(s_block + OFF_GMV) : 0u;
}

static void infection_row(void)
{
    const uint32_t val = s_block + OFF_IS_VAL, vi = s_block + OFF_II_VAL;
    const DWORD now = GetTickCount();
    if (MEM32(g_esp) != RET_RESET_AA || !gamemode_on() || !s_block || gm_of_value(gamemode_value_now()) != GM_INF)
        return;
    if (now - s_is_at > 1000u)
        s_is_shown = s_ii_shown = -1;   /* a new visit: the remembered picks */
    if (s_is_shown < 0)
        MEM8(val) = (uint8_t)gm_inf_start_chosen();
    else if ((int)MEM8(val) != s_is_shown)
        gm_inf_choose(MEM8(val));
    s_is_shown = MEM8(val);
    if (s_ii_shown < 0)
        MEM8(vi) = (uint8_t)gm_inf_instant_chosen();
    else if ((int)MEM8(vi) != s_ii_shown)
        gm_inf_instant_choose(MEM8(vi));
    s_ii_shown = MEM8(vi);
    s_is_at = now;
    gg_picker_row(s_block + OFF_IS_OBJ, s_block + OFF_IS_ROW, val, s_block + OFF_IS_KEY);
    MEM8(s_block + OFF_IS_OBJ + 0xDu) = 3u;     /* the most (the list keeps a pointer to it) */
    gg_picker_row(s_block + OFF_II_OBJ, s_block + OFF_II_ROW, vi, s_block + OFF_II_KEY);
}

/* ---- X Configure: Points to Win (to-do 523) ------------------------------------------------------------------------
 * Shown while the Gamemode row says Juggernaut: Off and 5 to 50 in steps of 5, as Free for All's Kill Limit, 20 by default
 * (the user 2026-12-25: "first to 20"); this copy's own choice, sent to joiners with the host's rules. */
static int s_jp_shown = -1;
static DWORD s_jp_at;

static void jug_points_row(void)
{
    const uint32_t val = s_block + OFF_JP_VAL;
    const DWORD now = GetTickCount();
    if (MEM32(g_esp) != RET_RESET_AA || !gamemode_on() || !s_block || gm_of_value(gamemode_value_now()) != GM_JUG)
        return;
    if (now - s_jp_at > 1000u)
        s_jp_shown = -1;                /* a new visit: the remembered pick */
    if (s_jp_shown < 0)
        MEM8(val) = (uint8_t)gm_jug_points_chosen();
    else if ((int)MEM8(val) != s_jp_shown)
        gm_jug_choose(MEM8(val));
    s_jp_shown = MEM8(val);
    s_jp_at = now;
    gg_picker_row(s_block + OFF_JP_OBJ, s_block + OFF_JP_ROW, val, s_block + OFF_JP_KEY);
    MEM8(s_block + OFF_JP_OBJ + 0xDu) = 50u;    /* the most, the step (the list keeps a pointer to it) */
    MEM8(s_block + OFF_JP_OBJ + 0xEu) = 5u;
}

/* ---- X Configure: Team Deathmatch's Kill Limit ---------------------------------------------------------------------
 * The user (2026-12-31): "For team death match, add a kill limit selector above "Number of Lives" on the map configure, off by
 * default. You can move it up in increments of 5, from off to 100 ... When a kill limit is set, the number of lives option
 * disappears from the menu." Put in as the game adds its Number of Lives row, which gun_game_lives_row then leaves out. */
#define KEY_LIVES     0x006050B4u       /* L"FT_Adv_LivesLimit" */
static uint32_t mode_shown(void);
static int s_tk_shown = -1;
static DWORD s_tk_at;

static void team_limit_row(void)
{
    const DWORD now = GetTickCount();
    if (!guest_ok(g_ecx) || MEM32(g_ecx + 4u) != KEY_LIVES || !gamemode_on() || !block() || gm_of_value(mode_shown()) != GM_TDM)
        return;
    if (now - s_tk_at > 1000u)
        s_tk_shown = -1;                /* a new visit: the remembered pick */
    if (s_tk_shown < 0)
        MEM8(s_block + OFF_TK_VAL) = (uint8_t)gm_team_limit_chosen();
    else if ((int)MEM8(s_block + OFF_TK_VAL) != s_tk_shown)
        gm_team_limit_choose(MEM8(s_block + OFF_TK_VAL));
    s_tk_shown = MEM8(s_block + OFF_TK_VAL);
    s_tk_at = now;
    gg_picker_row(s_block + OFF_TK_OBJ, s_block + OFF_TK_ROW, s_block + OFF_TK_VAL, s_block + OFF_TK_KEY);
    MEM8(s_block + OFF_TK_OBJ + 0xDu) = 100u;   /* the most, the step (the list keeps a pointer to it) */
    MEM8(s_block + OFF_TK_OBJ + 0xEu) = 5u;
}

/* ---- X Configure: Friendly Fire (to-do 550) ------------------------------------------------------------------------
 * The user (2026-12-27): "The vanilla game has friendly fire at all times. We can add a "Friendly Fire" toggle to map settings."
 * Off / On, On by default, with every Gamemode that has friends in it: Map, Team Deathmatch, Infection and Juggernaut (whose normal
 * players are friends), not Free for All and Gun Game. */
static int s_ff_shown = -1;
static DWORD s_ff_at;

static void friendly_fire_row(void)
{
    const uint32_t val = s_block + OFF_FF_VAL;
    const DWORD now = GetTickCount();
    int mode;
    if (MEM32(g_esp) != RET_RESET_AA || !gamemode_on() || !s_block || !gamemode_live())
        return;
    mode = gm_of_value(gamemode_value_now());
    if (mode == GM_FFA || mode == GM_GG)
        return;
    if (now - s_ff_at > 1000u)
        s_ff_shown = -1;                /* a new visit: the remembered pick */
    if (s_ff_shown < 0)
        MEM8(val) = (uint8_t)gm_ff_chosen();
    else if ((int)MEM8(val) != s_ff_shown)
        gm_ff_choose(MEM8(val));
    s_ff_shown = MEM8(val);
    s_ff_at = now;
    gg_picker_row(s_block + OFF_FF_OBJ, s_block + OFF_FF_ROW, val, s_block + OFF_FF_KEY);
}

/* ---- X Configure: the party mutators (to-do 511) -------------------------------------------------------------------
 * Big Heads, Low Gravity, One Shot and Vampire, each Off / On, with every Gamemode (the user 2026-12-25: "All, off by
 * default"), on a page of their own behind a "Mutators" button, last before Reset to Default in Configure Game's Map part
 * and in solo Dumbots (the user 2026-12-26: "add these to a new "Mutators" button in the map configure menu that opens the
 * Mutator menu"). Without Configure Game's parts (RECOMP_SERVERS_ROW=0) the four rows stand in the one list.
 * This copy's own choice (game_modes.c), sent to joiners with the host's rules. */
static int s_mt_shown = -1;
static DWORD s_mt_at;

static void mutator_rows(void)
{
    const DWORD now = GetTickCount();
    int i, bits = 0;
    if (now - s_mt_at > 1000u)
        s_mt_shown = -1;                /* a new visit: the remembered picks */
    for (i = 0; i < GM_MUTS; i++)
        bits |= (MEM8(s_block + OFF_MT_VAL(i)) ? 1 : 0) << i;
    if (s_mt_shown < 0) {
        bits = gm_mut_chosen();
        for (i = 0; i < GM_MUTS; i++)
            MEM8(s_block + OFF_MT_VAL(i)) = (uint8_t)(bits >> i & 1);
    } else if (bits != s_mt_shown)
        gm_mut_choose(bits);
    s_mt_shown = bits;
    s_mt_at = now;
    for (i = 0; i < GM_MUTS; i++)
        gg_picker_row(s_block + OFF_MT_OBJ(i), s_block + OFF_MT_ROW(i), s_block + OFF_MT_VAL(i),
                      s_block + OFF_MT_KEY(i));
}

/* The Map part (or the one list), before Reset to Default. */
static void mutators_in_list(int part)
{
    if (MEM32(g_esp) != RET_RESET_AA || !gamemode_on() || !block() || !gamemode_live())
        return;
    if (part == PART_MAP)
        cfg_button(s_block + OFF_MB_OBJ, s_block + OFF_MB_ROW, s_block + OFF_MB_KEY);
    else
        mutator_rows();
}

/* Their own page, at the list's first row (every game row stays out: online_menus_row_skip). */
static void mutators_page(void)
{
    const uint32_t b = MEM32(g_esi + 4u);
    if (!block() || (guest_ok(b) && MEM32(g_esi + 8u) != b))
        return;
    mutator_rows();
}

/* sub_00244870 builds one Configure row (ecx = {object, key, callback, flags}); called from
 * 0x00291A4F it is Max# Players, a picker (vtable 0x005FA124): min 4, step 2 in the game. The user
 * (2026-12-02): every number 2-16. From 0x0029188C it is Team Deathmatch (to-do 363, above). */
void online_menus_row_built(void)
{
    static int logged;
    uint32_t obj;
    const uint32_t ret = MEM32(g_esp);
    int part;
    if (!ret)                           /* one of our own rows going in (ours return to 0): s_cfg_now stays the game
                                           row's, whose wrapper asks online_menus_row_skip after ours are in */
        return;
    /* To-do 367 round 3: Configure Game's parts. PART_CHOOSE: "Server" and "Map" alone; Server: Public, Server Name,
     * Password, Max# Players, Dumbots, Allow Aim Assist, Allow MP Unlocks, Debug; Map: the game's match rows,
     * Gamemode and its rows, Reset to Default; -1: the one list, as before. */
    part = cfg_part();
    s_cfg_now = part;
    if (part == PART_CHOOSE) {
        cfg_choose_rows();
        return;
    }
    if (part == PART_MUTATORS) {
        mutators_page();                /* to-do 511 */
        return;
    }
    if (part >= PART_PRESETS) {
        preset_rows();                  /* to-do 512: rows of ours only */
        return;
    }
    if (ret == RET_TDM_ROW) {
        if (part != PART_SERVER)
            gamemode_row();
        return;
    }
    if (part == PART_SERVER && ret == RET_PLAYERS_ROW)
        server_top_rows();              /* Public, Server Name, Password before Max# Players */
    if (part != PART_MAP)
        online_dumbots_before_reset_row();  /* to-do 364: our Dumbots row before Reset to Default */
    if (part != PART_SERVER) {
        team_limit_row();               /* before the game's Number of Lives */
        gamemode_solo_row();            /* to-do 424: solo Dumbots' Gamemode row before it */
        kill_limit_row();               /* to-do 427: Free for All's Kill Limit */
        gun_game_rows();                /* to-do 425: Gun Game's Weapon Order and Abilities */
        infection_row();                /* to-do 439: Infection's Infected at Start */
        jug_points_row();               /* to-do 523: Juggernaut's Points to Win */
        weapon_set_row();               /* to-do 438: Free for All's and Team Deathmatch's Weapon Set */
        friendly_fire_row();            /* to-do 550 */
        mutators_in_list(part);         /* to-do 511: the party mutators */
    }
    if (ret == RET_RESET_AA && MEM8(DUMBOTS_AA) && MEM32(DUMBOTS_CTX))
        auto_balance_row();             /* to-do 434: solo Dumbots (Server part or not, it has one list) */
    if (part < 0 && ret == RET_RESET_AA && password_configure())
        password_row(CB_ALWAYS_AA);     /* to-do 367: a Public game's Password row, before Reset to Default */
    if (ret == RET_RESET_AA && part != PART_MAP) {
        allow_aim_row();                /* to-do 378: Allow Aim Assist after it */
        if (allow_aim_row_on())
            auto_balance_row();         /* to-do 434 */
        unlocks_row();                  /* to-do 404: Allow MP Unlocks */
        if (allow_aim_row_on())
            vote_rows();                /* to-do 430: the host's votes */
        debug_row();                    /* to-do 405: Debug (a --debug host) */
    }
    if (!net_system_link() || MEM32(g_esp) != 0x00291A4Fu || !guest_ok(g_ecx))
        return;
    obj = MEM32(g_ecx);
    if (guest_ok(obj))
        online_dumbots_players_row(MEM32(obj + 8u));   /* to-do 364: Max# Players' value */
    if (!guest_ok(obj) || MEM32(obj) != 0x005FA124u)
        return;
    /* +8 the value's address, bytes +0xC min, +0xD max (the map's), +0xE step (seen live: 4, 16, 2) */
    if (MEM8(obj + 0xCu) == 4u && MEM8(obj + 0xEu) == 2u) {
        MEM8(obj + 0xCu) = 2u;
        MEM8(obj + 0xEu) = 1u;
        if (!logged) {
            logged = 1;
            fprintf(stderr, "[ONLINE] Max# Players: 2..%u by one\n", MEM8(obj + 0xDu));
            fflush(stderr);
        }
    }
}

/* ---- the server browser (to-do 367) ------------------------------------------------------------
 *
 * The user (2026-12-05, approved): "When creating a server, there should be a "Name" field, "Password" field and
 * a "Public" checkbox ... Above the current Join/Host buttons, there should be a "Servers" browser that brings
 * you to the server browser." The Online menu is the game's fixed list (0x002401F0, the table 0x0075E578 of {text,
 * handler, 0} rows ending at a 0 text: Join, Host); its call is given our table (in our block) with a Servers row
 * first (sub_002401F0_enter: online_menus_list_built). The row's words come from the text table by number like any
 * row: the entry of 0xC9 (Welcome's "Xbox Live", hidden under System Link) points at our "Servers" only while the
 * Online menu runs (put back after the dispatcher, servers_text_back). A on Servers or Host never reaches the game
 * (cleared before the list runs): Servers opens the Servers page, Host the Host Game page (server_browser.cpp).
 * Their choices come back here (online_menus_go_*): Host's Continue = the cursor on Host and A for the player (the
 * map list as before); a pick on Servers = its room code (and the password typed) into the code join, the cursor
 * on Join and A, so the Join page joins it as a code typed on the keypad. The Servers row's handler is Join's (the
 * game would only run it if our A check missed). On for everyone since 1.1.0 (the user's release OK, 2026-12-18);
 * RECOMP_SERVERS_ROW=0: the game's two rows, Host straight to the map list (the test kits without -ServersRow: their
 * routes expect those). Not with the game's "ShortCutGame". */
#define SL_TABLE      0x0075E578u       /* the Online menu's rows: Join, Host */
#define SL_CURSOR     0x008757EAu       /* its cursor (byte) */
#define SHORTCUT_GAME 0x0086422Cu       /* the game's own join-a-friend walk: our table stays out */
#define KEY_BORROWED  0x0C9u            /* Welcome's "Xbox Live": our "Servers" while the Online menu runs */
#define KEY_BORROWED2 0x0C7u            /* Welcome's "Dumbots": our "Quick Match" (to-do 240) the same way */
#define ROW_QUICK     0
#define ROW_SERVERS   1
#define ROW_JOIN      2
#define ROW_HOST      3
#define TDM_FLAG      0x00862C9Cu       /* the session's Team Deathmatch (the Gamemode row, to-do 363) */

static DWORD s_table_at;                /* when the Online menu last ran with our table */
static uint32_t s_borrowed_orig;        /* KEY_BORROWED's own entry while ours is in */
static uint32_t s_borrowed2_orig;       /* ... KEY_BORROWED2's */
static SRWLOCK s_pub_lock = SRWLOCK_INIT;
static struct {
    int  on;                            /* the next game hosted is Public */
    char name[32];
    char pw[64];                        /* the password in use ("" = none) */
    char kept[64];                      /* the last one typed (X Configure's On brings it back) */
} s_pub;
static int s_joined;                    /* to-do 467 (find 6): this copy joined the session it is in */

int online_menus_servers_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_SERVERS_ROW");
        on = !(e && *e == '0');
        fprintf(stderr, "[ONLINE] Servers row %s\n", on ? "on" : "off (RECOMP_SERVERS_ROW=0)");
    }
    return on;
}

/* sub_002401F0's entry ([esp+4] = the rows): the Online menu gets our rows. */
void online_menus_list_built(void)
{
    static int logged;
    uint32_t t, w, q, tab;
    if (MEM32(g_esp + 4u) != SL_TABLE || !net_system_link() || !online_menus_servers_on() || MEM32(SHORTCUT_GAME)
        || !block())
        return;
    t = MEM32(TEXT_TABLE);
    w = word(W_SERVERS);
    q = word(W_QUICK_MATCH);
    if (!guest_ok(t) || !w || !q || !MEM32(SL_TABLE) || !MEM32(SL_TABLE + 12u))
        return;
    tab = s_block + OFF_TABLE;
    MEM32(tab) = KEY_BORROWED2;         /* to-do 240: Quick Match above Servers */
    MEM32(tab + 4u) = MEM32(SL_TABLE + 4u);
    MEM32(tab + 8u) = 0;
    MEM32(tab + 12u) = KEY_BORROWED;
    MEM32(tab + 16u) = MEM32(SL_TABLE + 4u);
    MEM32(tab + 20u) = 0;
    memcpy((void *)XBOX_PTR(tab + 24u), (const void *)XBOX_PTR(SL_TABLE), 24u);
    MEM32(tab + 48u) = 0;
    MEM32(tab + 52u) = 0;
    MEM32(tab + 56u) = 0;
    if (!s_borrowed_orig)
        s_borrowed_orig = MEM32(t + 4u * KEY_BORROWED);
    if (!s_borrowed2_orig)
        s_borrowed2_orig = MEM32(t + 4u * KEY_BORROWED2);
    MEM32(t + 4u * KEY_BORROWED) = w;
    MEM32(t + 4u * KEY_BORROWED2) = q;
    MEM32(g_esp + 4u) = tab;
    s_table_at = GetTickCount();
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] the Online menu: Quick Match, Servers, Join, Host\n");
        fflush(stderr);
    }
}

static void servers_text_back(void)
{
    uint32_t t = MEM32(TEXT_TABLE);
    if (s_borrowed_orig && guest_ok(t))
        MEM32(t + 4u * KEY_BORROWED) = s_borrowed_orig;
    if (s_borrowed2_orig && guest_ok(t))
        MEM32(t + 4u * KEY_BORROWED2) = s_borrowed2_orig;
    s_borrowed_orig = s_borrowed2_orig = 0;
}

/* Host (to-do 367 round 3: straight to the map list again, the Host Game page went): the next game's Public and name
 * as last saved (settings.ini server_public, server_name), the password this run's (Off until set again: a new game
 * starts with none, as the page's first build). Configure Game's Server part changes them. */
static int name_ok(const char *in, char *out, size_t n);

static void pub_load(void)
{
    const char *v = settings_get("server_public");
    char nm[32];
    const int on = lobby_supported() && v && *v == '1';
    v = settings_get("server_name");
    if (!v || !name_ok(v, nm, sizeof nm))
        nm[0] = 0;
    AcquireSRWLockExclusive(&s_pub_lock);
    s_pub.on = on;
    strcpy_s(s_pub.name, sizeof s_pub.name, nm);
    s_pub.pw[0] = 0;
    ReleaseSRWLockExclusive(&s_pub_lock);
    net_xnet_host_password("");
    fprintf(stderr, "[ONLINE] Host: %s\n", on ? "Public (the last choice; Configure Game's Server part changes it)"
            : "not public");
}

/* A Servers pick (overlay thread): the game's room code and the password typed ("" none). */
void online_menus_go_join(const char *code, const char *pw)
{
    _InterlockedExchange(&s_from_servers, 1);
    _InterlockedIncrement(&s_attempt);
    _InterlockedExchange(&s_abort, 0);
    AcquireSRWLockExclusive(&s_entry_lock);
    strncpy_s(s_entry, sizeof s_entry, code ? code : "", _TRUNCATE);
    strncpy_s(s_entry_pw, sizeof s_entry_pw, pw ? pw : "", _TRUNCATE);
    ReleaseSRWLockExclusive(&s_entry_lock);
    _InterlockedExchange(&s_go, GO_JOIN);
}

/* Each frame of the Online menu, before the game's list runs. */
static void online_frame(void)
{
    int go = _InterlockedExchange(&s_go, GO_NONE);
    uint32_t cur;
    if (s_cursor_servers && GetTickCount() - s_table_at < 500u) {
        MEM8(SL_CURSOR) = s_cursor_servers == 2 ? ROW_QUICK : ROW_SERVERS;
        s_cursor_servers = 0;
    }
    if (go == GO_JOIN) {
        _InterlockedExchange(&s_entry_ready, 1);    /* the Join page takes it next frame */
        MEM8(SL_CURSOR) = ROW_JOIN;
        MEM32(MENU_BITS) = (MEM32(MENU_BITS) & ~BITS_UPDOWN) | BIT_A;
        fprintf(stderr, "[ONLINE] Servers: a game picked, to the Join page\n");
        fflush(stderr);
        return;
    }
    if (!(MEM32(MENU_BITS) & BIT_A) || GetTickCount() - s_table_at > 500u)
        return;
    cur = MEM8(SL_CURSOR);
    s_servers_quick = cur == ROW_QUICK;
    if ((cur == ROW_SERVERS || cur == ROW_QUICK) && servers_join_way()) {
        /* round 4: the game's own Join page first (its wide pane is the list's backdrop); the page opens on it
         * once its panes settle (online_menus_frame); the A stays, now on Join */
        MEM8(SL_CURSOR) = ROW_JOIN;
        MEM32(MENU_BITS) &= ~BITS_UPDOWN;
        s_servers_join_at = GetTickCount();
        if (!s_servers_join_at)
            s_servers_join_at = 1;
        fprintf(stderr, "[ONLINE] %s: to the Join page, the list on its pane\n", s_servers_quick ? "Quick Match" : "Servers");
    } else if (cur == ROW_SERVERS || cur == ROW_QUICK) {
        MEM32(MENU_BITS) &= ~BIT_A;
        if (!server_browser_open_list(s_servers_quick))
            fprintf(stderr, "[ONLINE] the Servers page could not open (another menu of ours is up)\n");
    } else if (cur == ROW_HOST)
        pub_load();                     /* the game's own Host: the map list (round 3: no Host Game page) */
    fflush(stderr);
}

/* The maps as the game's map list names them (the map index's order; console.c's level_name). */
static const char *const k_maps[8] = {
    "Beach Dead", "Fortress Deux", "Castle Von Tedistein", "A Bridge Too Narrow",
    "Three Towers", "Doon", "T.M.S Spamono", "The Ditch",
};

/* To-do 467 (find 6): the game's session as this copy got into it: joined, or its own. A copy that had hosted a Public
 * game and then joined a friend's private one kept "Public", its server's name and its password; when the friend quit
 * and the game made it the host, the private match went on the public list under that name, without a word on its
 * screen. Now joining ends the own Public game (the choice in settings.ini stays: Host reads it again, pub_load), and a
 * copy that joined a session never lists it, whoever hosts it later: Public is greyed in Configure Game there. */
static void joined_frame(uint32_t session)
{
    const int was = s_joined;
    if (session == 0u || session == 5u)
        s_joined = 0;
    else if (MEM32(GAME_TYPE) == 2u && !MEM8(HOST_FLAG) && session <= 3u)
        s_joined = 1;
    if (!s_joined || was)
        return;
    AcquireSRWLockExclusive(&s_pub_lock);
    s_pub.on = 0;
    s_pub.pw[0] = 0;
    ReleaseSRWLockExclusive(&s_pub_lock);
    net_xnet_host_password("");         /* else it would keep the friends out once this copy hosts */
    fprintf(stderr, "[ONLINE] joined a game: never listed by this copy, its own password dropped\n");
    fflush(stderr);
}

/* To-do 384 (the user 2026-12-06: "Yes, host only."; 2026-12-25: "Put it in 1.2.0"): a Public game's joiners get no
 * address of each other and talk through this host. On from the first frame this copy hosts a Public game, before the
 * listing goes out, and kept on until that session ends: turned to Private later, the strangers who joined from the
 * Servers page are still in it. A game that was never Public stays direct (its room code is the gate). */
static void host_only_frame(int hosts_public, uint32_t session)
{
    static int on;
    const int want = hosts_public || (on && session != 0u && session != 5u);
    if (want != on) {
        on = want;
        net_xnet_set_host_only(on);
    }
}

/* Every frame (the frame timer, also in a match): a Public game's listing on the lobby server. */
void online_menus_tick(void)
{
    static LobbyHost last;
    static int said = -1;
    LobbyHost h;
    uint32_t session;
    int pub;
    char name[32], pw[64];
    memset(&h, 0, sizeof h);
    if (!net_system_link())
        return;
    match_kick_frame();                 /* to-do 430 (with any Servers row setting) */
    if (!online_menus_servers_on())
        return;
    server_browser_tick();              /* the list stops being fetched once its page is gone */
    session = MEM32(SESSION);
    joined_frame(session);
    AcquireSRWLockShared(&s_pub_lock);
    pub = s_pub.on;
    strcpy_s(name, sizeof name, s_pub.name);
    strcpy_s(pw, sizeof pw, s_pub.pw);
    ReleaseSRWLockShared(&s_pub_lock);
    pub = pub && !s_joined && MEM32(GAME_TYPE) == 2u && MEM8(HOST_FLAG) && (session == 2u || session == 3u);
    host_only_frame(pub, session);
    if (pub) {
        const char *why = "";
        unsigned map = MEM8(MAP_INDEX);
        const char *map_name = map < 8u ? k_maps[map] : cmap_map_name((int)map);  /* to-do 444 */
        int most = (int8_t)MEM8(MOST_PLAYERS), humans = session_humans(NULL);
        if (net_xnet_room_code(h.code, sizeof h.code, &why) && map_name && most >= 2 && most <= 16) {
            h.on = 1;
            strcpy_s(h.name, sizeof h.name, name[0] ? name : "Public Game");
            snprintf(h.map, sizeof h.map, "%s", map_name);
            strcpy_s(h.mode, sizeof h.mode, !MEM8(TDM_FLAG) ? "Objectives"
                     : gm_chosen() > GM_TDM ? gm_mode_name(gm_chosen())
                     : "Team Deathmatch");   /* to-dos 427, 425 */
            /* To-do 438: "Team Deathmatch (Automatics)". The lobby server takes a mode of at most 32 letters and no
             * comma (MAP_RE, server/lobby/src/index.js), else the game is not listed at all. */
            if (MEM8(TDM_FLAG) && gm_chosen() <= GM_FFA && gm_set_chosen()) {
                const size_t len = strlen(h.mode);
                snprintf(h.mode + len, sizeof h.mode - len, " (%s)", gm_set_name(gm_set_chosen()));
            }
            h.max = most;
            h.players = humans < 1 ? 1 : humans > most ? most : humans;
            h.bots = net_bots_on();
            h.password = pw[0] != 0;
            /* To-do 367 round 4: in the lobby or in a match, and a match's seconds left (the clock [0x00849C30]
             * against the Time Limit [0x00862C95] minutes, below 1 = 20 as the game; to 10 s, so the listing
             * changes rarely: the lobby counts down from the check-in) */
            h.state = session == 3u ? LOBBY_STATE_MATCH : LOBBY_STATE_LOBBY;
            h.left = -1;
            if (session == 3u) {
                const float limit = (float)(MEM8(0x00862C95u) < 1u ? 20u : MEM8(0x00862C95u)) * 60.0f;
                const float now = MEMF(0x00849C30u);
                if (now >= 0.0f && now <= limit)
                    h.left = (int)(limit - now) / 10 * 10;
            }
        }
    }
    if (h.on != said) {
        fprintf(stderr, "[ONLINE] public listing %s\n", h.on ? "on (the lobby server checks in)" : "off");
        fflush(stderr);
        said = h.on;
    }
    if (memcmp(&h, &last, sizeof h)) {
        last = h;
        lobby_host_set(&h);
    }
}

/* The lobby's line (overlay, any thread): ONLINE_PUBLIC_* for this host's listing; why = the server's reason. */
int online_menus_public_status(char *why, size_t n)
{
    int st;
    if (why && n)
        why[0] = 0;
    if (!net_system_link() || !online_menus_servers_on() || !s_pub.on || !MEM8(HOST_FLAG))
        return ONLINE_PUBLIC_NONE;
    st = lobby_host_status(why, n);
    return st == LOBBY_OK ? ONLINE_PUBLIC_LISTED : st == LOBBY_BUSY ? ONLINE_PUBLIC_ASKING
         : st == LOBBY_ERROR ? ONLINE_PUBLIC_REFUSED : st == LOBBY_UNSUPPORTED ? ONLINE_PUBLIC_UNSUPPORTED
         : ONLINE_PUBLIC_WAITING;
}

/* ---- X Configure: a Public game's Password (to-do 367; the user 2026-12-05) ------------------------------
 *
 * The user: "Can we make it so you can enable/disable/change the password from the X configure menu on the map
 * screen when hosting?"; their picks: "Left/right turns the password Off or On (On keeps the last one, or opens the
 * keyboard if there is none); A opens the keyboard to type a new one", the row "Only for Public games". The host's
 * Configure (state 0x12, and the lobby's for the host) gets a Password row before Reset to Default (after the
 * online Dumbots row): a picker of the lives / timer rows' class (as Gamemode's, to-do 363) on a byte of ours,
 * 0 Off / 1 On, its words written after the picker's draw. Left / right are the picker's own; a change is read at
 * the next build: On with no password yet opens the keyboard (Back there: Off again). A is taken off our row at the
 * list's entry (0x00245E80: [esp+4] the rows {object, key, may change, flags}, [esp+0xC] -> the cursor, [esp+0x10]
 * the presses, A 0x10) and opens the keyboard (server_browser.cpp); Done with letters = that password, On; Done
 * empty = Off. The game in use follows at once (the host's hello check) and the listing within 6 s (Pass.). */
#define RET_RESET_ROW 0x00291C2Bu       /* Reset to Default's 0x00244870 returns here */
#define CB_ALWAYS     0x001E32A0u       /* a row's "may change": yes */
#define ST_CONFIGURE  0x12u

extern void sub_00244870(void);         /* a Configure row into the list (ecx = the row, esi = the rows' vector) */

static int s_pw_shown = -1;             /* the value our byte had at the last build (-1: not built yet) */
static volatile long s_pw_keys;         /* the keyboard asked (1: by A, 2: by On with no password) */
static DWORD s_pw_row_at;

static int password_configure(void)
{
    uint32_t st = MEM32(MP_STATE);
    return net_system_link() && online_menus_servers_on() && s_pub.on && MEM32(GAME_TYPE) == 2u
           && (st == ST_CONFIGURE || (st == ST_JOIN && MEM8(HOST_FLAG)));
}

static void password_set(const char *pw, const char *why)
{
    AcquireSRWLockExclusive(&s_pub_lock);
    strncpy_s(s_pub.pw, sizeof s_pub.pw, pw, _TRUNCATE);
    if (*pw)
        strncpy_s(s_pub.kept, sizeof s_pub.kept, pw, _TRUNCATE);
    ReleaseSRWLockExclusive(&s_pub_lock);
    net_xnet_host_password(pw);
    fprintf(stderr, "[ONLINE] X Configure: the password %s (%s)\n", *pw ? "on" : "off", why);
    fflush(stderr);
}

/* may: the row's "may change" (CB_ALWAYS, or CB_NEVER: greyed, Configure Game's Server part while not Public). */
static void password_row(uint32_t may)
{
    static int logged;
    uint32_t pick, row, key, val;
    GRegs r;
    if (!block())
        return;
    pick = s_block + OFF_PWPICK;
    row = s_block + OFF_PWROW;
    key = s_block + OFF_PWKEY;
    val = s_block + OFF_PWVAL;
    if (!MEM16(key))
        put_wide(key, "RECOMP_SB_PASSWORD", 32u);
    /* the byte as the player left it since the last build (left / right): what they asked */
    if (s_pw_shown >= 0 && GetTickCount() - s_pw_row_at <= 1000u && MEM8(val) != (uint8_t)s_pw_shown) {
        if (!MEM8(val))
            password_set("", "Off");
        else if (s_pub.kept[0])
            password_set(s_pub.kept, "On: the last one");
        else
            _InterlockedExchange(&s_pw_keys, 2);    /* On once one is typed */
    }
    MEM8(val) = s_pub.pw[0] ? 1u : 0u;  /* the row shows what is in use */
    s_pw_shown = MEM8(val);
    s_pw_row_at = GetTickCount();
    MEM32(pick) = VT_PICKER;
    if (MEM32(pick + 4u) < PICKER_REFS)
        MEM32(pick + 4u) = PICKER_REFS;
    MEM32(pick + 8u) = val;
    MEM8(pick + 0xCu) = 0u;
    MEM8(pick + 0xDu) = 1u;
    MEM8(pick + 0xEu) = 1u;
    MEM8(pick + 0xFu) = 0u;
    MEM8(pick + 0x10u) = 0u;
    MEM32(pick + 0x14u) = 0u;
    MEM32(row) = pick;
    MEM32(row + 4u) = key;
    MEM32(row + 8u) = may;
    MEM32(row + 0xCu) = 0xFu;           /* no sound of the list's for A (ours opens the keyboard) */
    g_save(&r);
    g_ecx = row;                        /* esi: the rows' vector, as the game's own call has it */
    g_push(0);
    sub_00244870();
    g_restore(&r);
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] X Configure: the Password row (state 0x%X)\n", MEM32(MP_STATE));
        fflush(stderr);
    }
}

/* The Configure list's entry (sub_00245E80_enter): A on our row opens the keyboard instead. */
void online_menus_list_input(void)
{
    uint32_t rows = MEM32(g_esp + 4u), curp = MEM32(g_esp + 0xCu), bits = MEM32(g_esp + 0x10u), b, cur, obj;
    gamemode_to_top(rows);              /* to-do 472: before anything reads a row by the cursor */
    if (!(bits & BIT_A) || !s_block || !guest_ok(rows) || !guest_ok(curp))
        return;
    b = MEM32(rows + 4u);
    cur = MEM32(curp);
    if (!guest_ok(b) || cur >= (MEM32(rows + 8u) - b) >> 4)
        return;
    obj = MEM32(b + 16u * cur);
    if ((obj == s_block + OFF_CS_OBJ || obj == s_block + OFF_CM_OBJ) && GetTickCount() - s_cfg_at <= 500u) {
        /* to-do 367 round 3: a part of Configure Game picked; its rows from the next build, the cursor on the first */
        MEM32(g_esp + 0x10u) = bits & ~BIT_A;
        s_cfg_part = obj == s_block + OFF_CS_OBJ ? PART_SERVER : PART_MAP;
        MEM32(curp) = 0;
        fprintf(stderr, "[ONLINE] Configure Game: %s\n", s_cfg_part == PART_SERVER ? "Server" : "Map");
        fflush(stderr);
        return;
    }
    if (obj == s_block + OFF_MB_OBJ && GetTickCount() - s_cfg_at <= 500u) {
        MEM32(g_esp + 0x10u) = bits & ~BIT_A;
        s_mut_cursor = cur;
        s_cfg_part = PART_MUTATORS;     /* to-do 511 */
        MEM32(curp) = 0;
        fprintf(stderr, "[ONLINE] Configure Game: Mutators\n");
        fflush(stderr);
        return;
    }
    if (obj >= s_block + OFF_PS && obj < s_block + OFF_END_512 && GetTickCount() - s_cfg_at <= 500u) {
        MEM32(g_esp + 0x10u) = bits & ~BIT_A;
        preset_pick((int)((obj - s_block - OFF_PS) / OFF_PS_SIZE), curp);       /* to-do 512 */
        return;
    }
    if (obj == s_block + OFF_NM_OBJ && GetTickCount() - s_cfg_at <= 500u) {
        MEM32(g_esp + 0x10u) = bits & ~BIT_A;
        if (s_pub.on)
            _InterlockedExchange(&s_nm_keys, 1);
        return;
    }
    if (obj != s_block + OFF_PWPICK || GetTickCount() - s_pw_row_at > 500u)
        return;
    MEM32(g_esp + 0x10u) = bits & ~BIT_A;
    if (s_pub.on)                       /* (greyed while not Public in Configure Game's Server part) */
        _InterlockedExchange(&s_pw_keys, 1);
}

/* After the dispatcher: the keyboard asked by our row opens (server_browser.cpp). */
void online_menus_password_frame(void)
{
    long why = _InterlockedExchange(&s_pw_keys, 0);
    if (_InterlockedExchange(&s_nm_keys, 0)) {  /* to-do 367 round 3: Configure Game's Server Name */
        fprintf(stderr, "[ONLINE] Configure Game: the Server Name keyboard%s\n",
                server_browser_open_name() ? "" : " could not open (another menu of ours is up)");
        fflush(stderr);
    }
    if (!why)
        return;
    if (!server_browser_open_password())
        fprintf(stderr, "[ONLINE] X Configure: the password keyboard could not open (another menu of ours is up)\n");
    else
        fprintf(stderr, "[ONLINE] X Configure: the password keyboard (%s)\n", why == 1 ? "A" : "On with none yet");
    fflush(stderr);
}

/* The keyboard's Done (overlay thread): letters = that password, On; empty = Off. */
void online_menus_password_typed(const char *pw)
{
    password_set(pw ? pw : "", pw && *pw ? "typed" : "Done empty");
}

/* The password in use (any thread; "" = none): the keyboard opens with it. */
void online_menus_host_password(char *out, size_t n)
{
    AcquireSRWLockShared(&s_pub_lock);
    strncpy_s(out, n, s_pub.pw, _TRUNCATE);
    ReleaseSRWLockShared(&s_pub_lock);
}

/* ---- Configure Game: the Server and Map parts (to-do 367 round 3) --------------------------------------------------
 * The user (2026-12-08): "Change X to "Configure Game" and add a "Server" and "Map" option in there to set up
 * server/maps settings separately."; their picks (2026-12-13): Server = Public, Server Name, Password, Max# Players,
 * Dumbots ("Both in Server"), Allow Aim Assist ("Server"), Allow MP Unlocks, Debug; Map = Gamemode (with Kill Limit
 * and Gun Game's rows) and the game's own match rows; the Host Game page goes ("Remove the page"); solo Dumbots'
 * list: "Configure Game, Map only" (the same page with the Map part alone). Goes with the server browser's switch
 * (RECOMP_SERVERS_ROW=0: the one list as before; Claude's call: it changes the same hosting flow).
 * The Configure list (mp_configure_menu 0x00290F60) puts its rows in every frame through 0x00244870 (our wrapper):
 * as Configure opens (PART_CHOOSE) the list holds our two buttons of the game's class, "Server" and "Map"; A on one
 * (taken at the list's entry, online_menus_list_input) shows that part from the next build, the cursor on its top;
 * online_menus_row_skip leaves out every game row of the other part (the game frees its own row object after the
 * call either way); B in a part goes back to the two buttons (taken off the menu bits before the game's state code
 * sees it, cfg_back_frame); the list not built for a second = the two buttons again at the next X. Public is a
 * checkbox of the game's kind; Server Name a picker that never moves, its words the name (A: the name keyboard);
 * both of them and Password greyed (a "may change" that says no: 0x0037DE00, xor al, al; ret) until Public is ticked,
 * Public itself where the lobby can't work (native Linux). */
#define VT_BUTTON     0x005FA188u       /* the game's button row class (0x10 bytes: +8 its A callback) */
#define CB_NEVER      0x0037DE00u       /* a row's "may change": no (the row greyed) */
#define CFG_CURSOR    0x00875898u       /* the Configure list's cursor (s32) */
#define CFG_SEEN_MS   1000u             /* not built for this long: Configure closed (the two buttons next time) */
#define KEY_FRIEND_SLOTS 0x0060501Cu    /* L"FT_Adv_NumFriendSlots" (Xbox Live's; with Max# Players) */

static int s_pu_shown = -1;             /* Public's byte as we last put or saw it */
static DWORD s_pu_at;

/* The lobby's rule for names (server/lobby/src/index.js NAME_RE; server_browser.cpp clean_name): A-Z a-z 0-9 space
 * _ . ' & ( ) ! ? # , : + -, a letter or a digit in it, no space at the ends or two in a row, 24 at most. */
static int name_ok(const char *in, char *out, size_t n)
{
    static const char ok[] = " _.'&()!?#,:+-";
    size_t k = 0;
    int alnum = 0;
    for (; *in && k + 1 < n && k < 24u; in++) {
        const char c = *in;
        const int an = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!an && !strchr(ok, c))
            continue;
        if (c == ' ' && (k == 0 || out[k - 1] == ' '))
            continue;
        out[k++] = c;
        alnum |= an;
    }
    while (k && out[k - 1] == ' ')
        k--;
    out[k] = 0;
    return alnum;
}

enum { CFG_NONE, CFG_SPLIT, CFG_SOLO };

static int cfg_mode(void)
{
    uint32_t st;
    if (!online_menus_servers_on())
        return CFG_NONE;
    st = MEM32(MP_STATE);
    if (MEM8(DUMBOTS_AA) && MEM32(DUMBOTS_CTX))     /* solo Dumbots' Configure: the Map part alone (its own page only:
                                                       on Dumbot Configure this took the first B, 2026-12-15) */
        return st == 0x1Du ? CFG_SOLO : CFG_NONE;
    if (net_system_link() && MEM32(GAME_TYPE_ADDR) == 2u
        && (st == ST_CONFIG_AA || (st == ST_JOIN && MEM8(HOST_FLAG_ADDR))))
        return CFG_SPLIT;               /* the host's System Link / online Configure (the map list's, the lobby's) */
    return CFG_NONE;
}

/* The part this build of the list shows, -1 = the one list (Configure Game is not used here). */
static int cfg_part(void)
{
    const int m = cfg_mode();
    const DWORD now = GetTickCount();
    if (m == CFG_NONE)
        return -1;
    if (s_ps_hold) {                    /* to-do 512: back from the preset name keyboard, however long that took */
        s_ps_hold = server_browser_up();
        s_cfg_at = now;
    }
    if (now - s_cfg_at > CFG_SEEN_MS && s_cfg_part != PART_CHOOSE) {
        s_cfg_part = PART_CHOOSE;       /* Configure was closed: it opens on the two buttons */
        fprintf(stderr, "[ONLINE] Configure Game: the parts again (the list was closed)\n");
    }
    if (m == CFG_SOLO && s_cfg_part == PART_SERVER)
        s_cfg_part = PART_MAP;
    s_cfg_at = now;
    s_cfg_frame = s_menu_frames;
    return s_cfg_part;
}

static void cfg_button(uint32_t obj, uint32_t row, uint32_t key)
{
    MEM32(obj) = VT_BUTTON;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = CB_ALWAYS;        /* never called: A on our buttons is taken at the list's entry */
    MEM8(obj + 0xCu) = 0;
    MEM32(row) = obj;
    MEM32(row + 4u) = key;
    MEM32(row + 8u) = CB_ALWAYS;
    MEM32(row + 0xCu) = 0xFu;
    add_row(row);
}

/* PART_CHOOSE: "Server" and "Map" go in at the list's first row (the rows' vector empty); every game row stays out. */
static void cfg_choose_rows(void)
{
    static int logged;
    const uint32_t b = MEM32(g_esi + 4u);
    if (!block() || (guest_ok(b) && MEM32(g_esi + 8u) != b))
        return;
    if (cfg_mode() == CFG_SPLIT)
        cfg_button(s_block + OFF_CS_OBJ, s_block + OFF_CS_ROW, s_block + OFF_CS_KEY);
    cfg_button(s_block + OFF_CM_OBJ, s_block + OFF_CM_ROW, s_block + OFF_CM_KEY);
    cfg_button(s_block + OFF_PS_OBJ(PS_PART), s_block + OFF_PS_ROW(PS_PART), s_block + OFF_PS_KEY(PS_PART));
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] Configure Game: the parts (%s)\n", cfg_mode() == CFG_SPLIT ? "Server, Map"
                : "Map: solo Dumbots");
        fflush(stderr);
    }
}

static void public_set(int on)
{
    AcquireSRWLockExclusive(&s_pub_lock);
    s_pub.on = on;
    if (!on)
        s_pub.pw[0] = 0;                /* a game that isn't Public has no password (the user's design) */
    ReleaseSRWLockExclusive(&s_pub_lock);
    if (!on)
        net_xnet_host_password("");
    settings_set("server_public", on ? "1" : "0");
    fprintf(stderr, "[ONLINE] Configure Game: Public %s\n", on ? "on" : "off");
    fflush(stderr);
}

static void public_row(void)
{
    uint32_t obj, row, val;
    const int can = lobby_supported() && !s_joined;     /* to-do 467: not a game this copy joined */
    if (!block())
        return;
    obj = s_block + OFF_PU_OBJ;
    row = s_block + OFF_PU_ROW;
    val = s_block + OFF_PU_VAL;
    if (s_pu_shown >= 0 && GetTickCount() - s_pu_at <= CFG_SEEN_MS && (int)MEM8(val) != s_pu_shown && can)
        public_set(MEM8(val) != 0);     /* the checkbox changed it (A / left / right) */
    MEM8(val) = s_pub.on ? 1u : 0u;
    s_pu_shown = MEM8(val);
    s_pu_at = GetTickCount();
    MEM32(obj) = VT_CHECKBOX;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_PU_KEY;
    MEM32(row + 8u) = can ? CB_ALWAYS : CB_NEVER;
    MEM32(row + 0xCu) = 3u;
    add_row(row);
}

static void name_row(void)
{
    uint32_t obj, row;
    if (!block())
        return;
    obj = s_block + OFF_NM_OBJ;
    row = s_block + OFF_NM_ROW;
    MEM8(s_block + OFF_NM_VAL) = 0;
    MEM32(obj) = VT_PICKER;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = s_block + OFF_NM_VAL;
    MEM8(obj + 0xCu) = 0u;              /* min = max: left / right move nothing */
    MEM8(obj + 0xDu) = 0u;
    MEM8(obj + 0xEu) = 1u;
    MEM8(obj + 0xFu) = 0u;
    MEM8(obj + 0x10u) = 0u;
    MEM32(obj + 0x14u) = 0u;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + OFF_NM_KEY;
    MEM32(row + 8u) = s_pub.on ? CB_ALWAYS : CB_NEVER;
    MEM32(row + 0xCu) = 0xFu;           /* no sound of the list's for A (ours opens the keyboard) */
    add_row(row);
}

/* To-do 486 (the user 2026-12-22): Streamer Mode and, while it is on, Hide Server Name: checkboxes on F2's own
 * settings, so a change in any of the three places shows in the others. */
static void setting_box(uint32_t off_obj, uint32_t off_row, uint32_t off_key, uint32_t off_val, const char *name,
                        int now_on, int *shown, DWORD *at)
{
    const uint32_t obj = s_block + off_obj, row = s_block + off_row, val = s_block + off_val;
    if (*shown >= 0 && GetTickCount() - *at <= CFG_SEEN_MS && (int)MEM8(val) != *shown) {
        now_on = MEM8(val) != 0;        /* the checkbox changed it (A / left / right) */
        settings_set(name, now_on ? "1" : "0");
        _InterlockedExchange(&s_streamer_at, 0);
        fprintf(stderr, "[ONLINE] Configure Game: %s %s\n", name, now_on ? "on" : "off");
        fflush(stderr);
        now_on = !strcmp(settings_live(name), "1");     /* the environment wins, as F2 says */
    }
    MEM8(val) = now_on ? 1u : 0u;
    *shown = MEM8(val);
    *at = GetTickCount();
    MEM32(obj) = VT_CHECKBOX;
    if (MEM32(obj + 4u) < PICKER_REFS)
        MEM32(obj + 4u) = PICKER_REFS;
    MEM32(obj + 8u) = val;
    MEM8(obj + 0xCu) = 0;
    MEM32(row) = obj;
    MEM32(row + 4u) = s_block + off_key;
    MEM32(row + 8u) = CB_ALWAYS;
    MEM32(row + 0xCu) = 3u;
    add_row(row);
}

static void streamer_rows(void)
{
    static int sm_shown = -1, hn_shown = -1;
    static DWORD sm_at, hn_at;
    if (!block())
        return;
    setting_box(OFF_SM_OBJ, OFF_SM_ROW, OFF_SM_KEY, OFF_SM_VAL, "streamer_mode",
                !strcmp(settings_live("streamer_mode"), "1"), &sm_shown, &sm_at);
    if (sm_shown == 1)
        setting_box(OFF_HN_OBJ, OFF_HN_ROW, OFF_HN_KEY, OFF_HN_VAL, "streamer_hide_name",
                    !strcmp(settings_live("streamer_hide_name"), "1"), &hn_shown, &hn_at);
}

/* To-do 430: which votes the players of this host's games may hold, each its own checkbox ("all toggleable in server
 * settings"), off for a new server (the user 2026-12-25); sent to the joiners with the host's rules (net_rules.c). */
static void vote_box(int i, const char *name)
{
    static int shown[3] = { -1, -1, -1 };
    static DWORD at[3];
    setting_box(OFF_VT_OBJ(i), OFF_VT_ROW(i), OFF_VT_KEY(i), OFF_VT_VAL(i), name, !strcmp(settings_live(name), "1"), &shown[i],
                &at[i]);
}

static void vote_rows(void)
{
    if (!block())
        return;
    vote_box(0, "vote_map");
    vote_box(1, "vote_skip");
    vote_box(2, "vote_kick");
}

/* The Server part, at Max# Players' row: Public, Server Name and Password before it (with the server browser), then
 * Streamer Mode. */
static void server_top_rows(void)
{
    static int logged;
    if (!online_menus_servers_on())
        return;
    public_row();
    name_row();
    password_row(s_pub.on ? CB_ALWAYS : CB_NEVER);
    streamer_rows();
    if (!logged) {
        logged = 1;
        fprintf(stderr, "[ONLINE] Configure Game: Server (Public %s)\n", s_pub.on ? "on" : "off");
        fflush(stderr);
    }
}

/* Number of Lives (key FT_Adv_LivesLimit) with Gun Game picked: the row is left out (the user 2026-12-15: "Remove the
 * "number of lives" option from the configure screen when gun game is active. Gun game always has unlimited lives").
 * It is built before the Gamemode row, so what that row showed last says it; on the first build of a visit the pick
 * itself. The match's side: game_modes.c gg_lives_off. */
static int gun_game_lives_row(void)
{
    const DWORD now = GetTickCount();
    if (!guest_ok(g_ecx) || MEM32(g_ecx + 4u) != KEY_LIVES || !gamemode_on() || !s_block)
        return 0;
    if (gm_team_limit_chosen() > 0 && gm_of_value(mode_shown()) == GM_TDM)
        return 1;                       /* Team Deathmatch with a Kill Limit (team_limit_row) */
    if (MEM8(DUMBOTS_AA) && MEM32(DUMBOTS_CTX))
        return now - s_gs_at < 1000u ? gm_unlimited_lives(gm_of_value(MEM8(s_block + OFF_GS_VAL)))
                                     : !MEM8(TASK_AWARE) && gm_unlimited_lives(gm_chosen());
    return now - s_gmo_at < 1000u ? gm_unlimited_lives(gm_of_value(MEM8(s_block + OFF_GMV)))    /* Infection too (439) */
                                  : MEM8(TDM_FLAG) && gm_unlimited_lives(gm_chosen());
}

/* Flag Reset On VC (key FT_Gen_FlagRest) with a mode without flags picked: left out (the user 2026-12-31: "our custom
 * game modes have a "flags reset on VC" toggle that does nothing for these game modes"). The game adds it for every map
 * that has flags, whatever the mode. What the Gamemode row shows says it, as above; on the first build of a visit what it
 * is about to show (a custom map may not offer the last pick). */
#define KEY_FLAG_RESET 0x005F800Cu      /* L"FT_Gen_FlagRest" */

/* The Gamemode row's value, also while its row is not built yet in this pass (the rows above it in the game's order). */
static uint32_t mode_shown(void)
{
    const int solo = MEM8(DUMBOTS_AA) && MEM32(DUMBOTS_CTX);
    if (GetTickCount() - (solo ? s_gs_at : s_gmo_at) < 1000u)
        return MEM8(s_block + (solo ? OFF_GS_VAL : OFF_GMV));
    return (uint32_t)cmap_mode_fit((int8_t)MEM8(GS_INDEX), (solo ? !MEM8(TASK_AWARE) : MEM8(TDM_FLAG) != 0)
                                   ? gm_value_of_pick() : cmap_rules_wanted(), 1);
}

static int flag_reset_row(void)
{
    if (!guest_ok(g_ecx) || MEM32(g_ecx + 4u) != KEY_FLAG_RESET || !gamemode_on() || !s_block)
        return 0;
    return value_dm(mode_shown());
}

/* Timer (key FT_Adv_TimeLimit): the game's picker goes from 10 to 60 minutes by 10; ours from 5 by 5 (the user 2026-12-31:
 * "make it so you can adjust the time amount per game by increments of 5, starting at 5 minutes ... Keep the selectable
 * range the same as vanilla"). The picker (0x005FA124): +0xC the least, +0xD the most, +0xE the step, set at 0x00291500
 * at every build of the rows. */
#define KEY_TIME_LIMIT 0x005F8168u      /* L"FT_Adv_TimeLimit" */

static void time_limit_steps(void)
{
    uint32_t obj;
    if (!guest_ok(g_ecx) || MEM32(g_ecx + 4u) != KEY_TIME_LIMIT || !guest_ok(obj = MEM32(g_ecx)) || MEM32(obj) != VT_PICKER)
        return;
    if (MEM8(obj + 0xCu) == 10u && MEM8(obj + 0xDu) == 60u && MEM8(obj + 0xEu) == 10u)
        MEM8(obj + 0xCu) = MEM8(obj + 0xEu) = 5u;
}

/* sub_00244870's wrapper, after online_menus_row_built (which set s_cfg_now for this call): 1 = leave this game row
 * out. Max# Players (and Xbox Live's friend slots) are the Server part's; every other game row the Map part's. */
int online_menus_row_skip(void)
{
    const uint32_t ret = MEM32(g_esp);
    const int part = s_cfg_now;
    int server_row;
    time_limit_steps();
    if (ret && guest_ok(g_ecx) && MEM32(g_ecx + 4u) == KEY_EVEN_TEAMS)
        return 1;                       /* to-do 434: Auto Balance is this row now */
    if (ret && guest_ok(g_ecx) && MEM32(g_ecx + 4u) == KEY_BRIEF && cmap_no_brief())
        return 1;                       /* to-do 444: a custom map has no briefing movie */
    if (ret && (gun_game_lives_row() || flag_reset_row()))
        return 1;
    if (!ret || part < 0)
        return 0;                       /* ours, or the one list */
    if (part == PART_CHOOSE || part >= PART_PRESETS)
        return 1;
    server_row = ret == RET_PLAYERS_ROW || (guest_ok(g_ecx) && MEM32(g_ecx + 4u) == KEY_FRIEND_SLOTS);
    return part == PART_SERVER ? !server_row : server_row;
}

/* Every frame of the multiplayer menus, before the game's state code: B in a part of Configure Game goes back to the
 * two buttons (the cursor on that part's), instead of closing Configure. */
static void cfg_back_frame(void)
{
    const int was = s_cfg_part;
    s_menu_frames++;
    presets_frame();                    /* to-do 512 */
    gm_lives_back();                    /* Gun Game's last match is over: Number of Lives as picked again */
    /* Solo Dumbots' own pages opened from the list (Dumbot Configure, its questions) don't close it: back from them
     * to the rows, not to the lone "Map" row (seen 2026-12-15). */
    if (was != PART_CHOOSE && MEM8(DUMBOTS_AA) && (MEM32(MP_STATE) == 0x1Au || MEM32(MP_STATE) == 0x26u))
        s_cfg_at = GetTickCount();
    /* Closed = not built for a while, in time and in frames: by time alone, B after a stall of the game (0.25 s) went to
     * the game, which closed all of Configure (2026-12-31, presets_back.py stall). */
    if (was == PART_CHOOSE || (GetTickCount() - s_cfg_at > 250u && s_menu_frames - s_cfg_frame > 3u)
        || !(MEM32(MENU_BITS) & BIT_B) || cfg_mode() == CFG_NONE)
        return;
    MEM32(MENU_BITS) &= ~BIT_B;
    if (was == PART_PS_DELETE) {        /* to-do 512: back to the presets, on "Delete a Preset" */
        s_cfg_part = PART_PRESETS;
        MEM32(CFG_CURSOR) = (uint32_t)mp_presets_count() + 1u;
        return;
    }
    if (was == PART_MUTATORS) {         /* to-do 511: back to the Map part, on the button */
        s_cfg_part = PART_MAP;
        MEM32(CFG_CURSOR) = s_mut_cursor;
        return;
    }
    s_cfg_part = PART_CHOOSE;
    MEM32(CFG_CURSOR) = was - PART_SERVER > 0 ? (uint32_t)(was - PART_SERVER - (cfg_mode() == CFG_SOLO)) : 0u;
    fprintf(stderr, "[ONLINE] Configure Game: back to the parts\n");
    fflush(stderr);
}

/* The map list's hint line (recomp_manual.c, sub_002162C0): 1 = its text is our "X Configure Game" (the player's
 * language), which may need smaller letters to fit. */
int online_menus_is_cfg_hint(uint32_t text)
{
    const uint32_t w = s_block ? word(W_CFG_HINT) : 0u;
    uint32_t i;
    if (!w || !guest_ok(text))
        return 0;
    for (i = 0; i < WORD_UNITS; i++) {
        if (MEM16(text + 2u * i) != MEM16(w + 2u * i))
            return 0;
        if (!MEM16(w + 2u * i))
            return 1;
    }
    return 0;
}

/* ---- Configure Game: Presets (to-do 512) ---------------------------------------------------------------------------
 * The host saves the whole setup under a name and loads it again. The user's answers (2026-12-25): "The whole PC" (one
 * presets.ini beside settings.ini, mp_presets.c), "The game rules plus Aim Assist and MP Unlocks" (never the password,
 * Public, the server's name or Max# Players), "None" ready-made, solo Dumbots' bots and teams "Not at first".
 * A third button beside Server and Map (solo Dumbots too). Its part: one row a preset (A loads it, the row says "Loaded"),
 * then Save Current Settings (A: the name keyboard; a name there already: its own row asks, the next press on it
 * replaces) and Delete a Preset (the presets alone; the first press asks, the next deletes). All of it on the game
 * thread but preset_typed (the keyboard's Done, overlay thread) and the console's preset_ask.
 * A load is done at the start of the next frame, before Configure runs: its body reads Swap After Victory before the list
 * and sets 40 minutes when it came on inside it, over the preset's own Time Limit. */
#define PS_PROFILE    0x0084B11Cu       /* -> the profile whose map records Configure edits */
#define PS_SAY_MS     2000u
#define PS_ASK_MS     8000u

static int s_ps_say_k = -1, s_ps_say_w; /* a row that says something for a moment: its button, the word */
static DWORD s_ps_say_at;
static int s_ps_ask_k = -1, s_ps_ask_w; /* a row that asks ("Delete? Press again") */
static DWORD s_ps_ask_at;
static char s_ps_last[MP_PRESET_NAME];  /* the preset loaded or saved last: the keyboard opens with it */
static int s_ps_open;                   /* the keyboard is to open */
static int s_ps_load = -1;              /* the preset to load at the next frame */
static int s_ps_replace;                /* ... or to save over (its place + 1) */
static volatile long s_ps_typed;        /* a name typed (s_ps_name, under s_pub_lock) */
static char s_ps_name[MP_PRESET_NAME];
static volatile long s_ps_cmd;          /* the console's: 1 save, 2 load, 3 delete (s_ps_cmd_name) */
static char s_ps_cmd_name[MP_PRESET_NAME];
static volatile DWORD s_ps_frame_at;    /* the multiplayer menus' last frame */

static void preset_say(int k, int w)
{
    s_ps_say_k = k;
    s_ps_say_w = w;
    s_ps_say_at = GetTickCount();
}

static void preset_ask_row(int k, int w)
{
    s_ps_ask_k = k;
    s_ps_ask_w = w;
    s_ps_ask_at = GetTickCount();
}

static int preset_map(void)
{
    return (int8_t)MEM8(MAP_INDEX);
}

/* The setup as Configure shows it now; 0 = no profile's record (nothing to save). */
static int preset_collect(int v[MPP_COUNT])
{
    static const uint8_t at[][2] = {    /* the checkbox rows' bytes in the block */
        { MPP_FLAG_REST, 0x16 }, { MPP_SWAP, 0x14 }, { MPP_UPGRADES, 0x13 }, { MPP_NO_VEHICLES, 8 }, { MPP_TERMINALS, 0x17 },
        { MPP_RADAR, 3 }, { MPP_CLASS_LIMIT, 5 }, { MPP_NO_SNIPERS, 9 }, { MPP_NO_DEMOLISHERS, 0xA }, { MPP_NO_POISONERS, 0xB },
        { MPP_NO_GRUNTS, 0xC }, { MPP_NO_JOCKEYS, 0xD }, { MPP_NO_SNEEKERS, 0xE },
    };
    uint8_t b[26];
    unsigned i;
    int none;
    if (!guest_ok(MEM32(PS_PROFILE)) || !mpcfg_block_read(MEM32(PS_PROFILE), preset_map(), b))
        return 0;
    for (i = 0; i < sizeof at / sizeof at[0]; i++)
        v[at[i][0]] = b[at[i][1]] != 0;
    none = cfg_mode() == CFG_SOLO ? MEM8(TASK_AWARE) != 0 : !b[0x18];   /* the map's own game */
    v[MPP_MODE] = none ? GM_MAP : gm_of_value(gm_value_of_pick());
    v[MPP_KILL_LIMIT] = gm_kill_limit_chosen();
    v[MPP_TEAM_LIMIT] = gm_team_limit_chosen();
    v[MPP_GG_REVERSE] = gm_gg_reverse_chosen();
    v[MPP_GG_ABILITIES] = gm_gg_abilities_chosen();
    v[MPP_JUG_POINTS] = gm_jug_points_chosen();
    v[MPP_INF_START] = gm_inf_start_chosen();
    v[MPP_INF_INSTANT] = gm_inf_instant_chosen();
    v[MPP_FRIENDLY_FIRE] = gm_ff_chosen();
    v[MPP_WEAPON_SET] = gm_set_chosen();
    v[MPP_MUTATORS] = gm_mut_chosen();
    v[MPP_LIVES] = !b[7] || (int8_t)b[0x12] < 0 ? 0 : b[0x12] > 12 ? 12 : b[0x12];
    v[MPP_TIME] = b[0x11] < 5 ? -1 : b[0x11] > 60 ? 60 : b[0x11];
    v[MPP_AUTO_BALANCE] = auto_balance_chosen() != 0;
    v[MPP_ALLOW_AIM] = aim_assist_host_remembered() != 0;
    v[MPP_ALLOW_UNLOCKS] = net_rules_host_unlocks_remembered() != 0;
    return 1;
}

/* A preset's values put where the rows keep them (a value of -1 leaves its setting alone). */
static int preset_apply(const int v[MPP_COUNT])
{
    static const uint8_t at[][2] = {
        { MPP_FLAG_REST, 0x16 }, { MPP_SWAP, 0x14 }, { MPP_UPGRADES, 0x13 }, { MPP_NO_VEHICLES, 8 }, { MPP_TERMINALS, 0x17 },
        { MPP_RADAR, 3 }, { MPP_CLASS_LIMIT, 5 }, { MPP_NO_SNIPERS, 9 }, { MPP_NO_DEMOLISHERS, 0xA }, { MPP_NO_POISONERS, 0xB },
        { MPP_NO_GRUNTS, 0xC }, { MPP_NO_JOCKEYS, 0xD }, { MPP_NO_SNEEKERS, 0xE },
    };
    const uint32_t prof = MEM32(PS_PROFILE);
    const int solo = cfg_mode() == CFG_SOLO, map = preset_map();
    uint8_t b[26];
    unsigned i;
    if (!guest_ok(prof) || !mpcfg_block_read(prof, map, b))
        return 0;
    for (i = 0; i < sizeof at / sizeof at[0]; i++)
        if (v[at[i][0]] >= 0)
            b[at[i][1]] = (uint8_t)v[at[i][0]];
    if (v[MPP_LIVES] >= 0) {
        b[0x12] = (uint8_t)v[MPP_LIVES];
        b[7] = v[MPP_LIVES] > 0;
    }
    if (v[MPP_TIME] >= 0)
        b[0x11] = (uint8_t)v[MPP_TIME];
    if (v[MPP_MODE] >= 0)
        b[0x18] = v[MPP_MODE] != GM_MAP;
    /* what Configure itself never leaves together (0x00290F60's end, the Advanced page's start) */
    if (b[0x18])
        b[0x16] = 0;
    if (b[0x18] || b[0x12])
        b[0x14] = 0;
    if (b[0x14] && b[0x11] < 40)
        b[0x11] = 40;
    if (b[9] && b[0xA] && b[0xB] && b[0xC] && b[0xD] && b[0xE])
        b[0xA] = 0;                     /* every class banned: the Demolisher, as the game does */
    b[0x15] = 2;                        /* saved: the Details panel shows the record, not the map's defaults */
    gm_choose(v[MPP_MODE], v[MPP_KILL_LIMIT]);
    if (v[MPP_TEAM_LIMIT] >= 0)
        gm_team_limit_choose(v[MPP_TEAM_LIMIT]);
    gm_gg_choose(v[MPP_GG_REVERSE], v[MPP_GG_ABILITIES]);
    if (v[MPP_JUG_POINTS] >= 0)
        gm_jug_choose(v[MPP_JUG_POINTS]);
    if (v[MPP_INF_START] >= 0)
        gm_inf_choose(v[MPP_INF_START]);
    if (v[MPP_INF_INSTANT] >= 0)
        gm_inf_instant_choose(v[MPP_INF_INSTANT]);
    if (v[MPP_FRIENDLY_FIRE] >= 0)
        gm_ff_choose(v[MPP_FRIENDLY_FIRE]);
    if (v[MPP_WEAPON_SET] >= 0)
        gm_set_choose(v[MPP_WEAPON_SET]);
    if (v[MPP_MUTATORS] >= 0)
        gm_mut_choose(v[MPP_MUTATORS]);
    if (v[MPP_AUTO_BALANCE] >= 0)
        auto_balance_choose(v[MPP_AUTO_BALANCE]);
    if (!solo && v[MPP_ALLOW_AIM] >= 0) /* (solo Dumbots has no such rows: nothing changed behind the player's back) */
        aim_assist_host_choose(v[MPP_ALLOW_AIM]);
    if (!solo && v[MPP_ALLOW_UNLOCKS] >= 0)
        net_rules_host_unlocks_choose(v[MPP_ALLOW_UNLOCKS]);
    /* the block's bytes above, and not Max# Players (0), Auto Balance's own (4) and Xbox Live's friend slots (0x10) */
    mpcfg_block_write(prof, map, b, 0x01FE7FA8u);
    if (solo && v[MPP_MODE] >= 0 && (int8_t)MEM8(GS_MAP) >= 0 && MEM8(GS_MAP) < 32u) {
        GRegs r;                        /* Dumbots keeps the mode as Task Aware (as gamemode_solo_row, to-do 424) */
        MEM8(TASK_AWARE) = v[MPP_MODE] == GM_MAP ? s_gs_on : 0u;
        g_save(&r);
        g_push(MEM8(GS_MAP));
        g_push(0);                      /* return address (cdecl: the caller pops the map) */
        sub_0023B5D0();
        g_restore(&r);
    }
    /* every row reads its setting again instead of taking its old byte for a change of the player's */
    s_gmo_shown = s_gs_shown = s_kl_shown = s_tk_shown = s_go_shown = s_ab_shown = s_ws_shown = s_mt_shown = s_is_shown = s_ii_shown = s_jp_shown = s_ff_shown = -1;
    s_bl_shown = s_aa_shown = s_mu_shown = -1;
    return 1;
}

static int preset_load(int i)
{
    int v[MPP_COUNT], ok;
    char nm[MP_PRESET_NAME];
    if (!mp_presets_values(i, v) || !mp_presets_name(i, nm, sizeof nm))
        return 0;
    ok = preset_apply(v);
    if (ok)
        snprintf(s_ps_last, sizeof s_ps_last, "%s", nm);
    fprintf(stderr, "[PRESET] \"%s\" %s\n", nm, ok ? "loaded" : "not loaded (no profile's settings here)");
    fflush(stderr);
    return ok;
}

/* The preset's place, or MP_PRESETS_FULL / _FAILED. */
static int preset_save(const char *name)
{
    int v[MPP_COUNT], i = MP_PRESETS_FAILED;
    if (preset_collect(v))
        i = mp_presets_save(name, v);
    if (i >= 0)
        mp_presets_name(i, s_ps_last, sizeof s_ps_last);
    return i;
}

/* Before the game's menu code, every frame of the multiplayer menus. */
static void presets_frame(void)
{
    const DWORD now = GetTickCount();
    const int shown = now - s_cfg_at <= 500u && s_cfg_part == PART_PRESETS;
    char nm[MP_PRESET_NAME];
    long cmd;
    int i;
    s_ps_frame_at = now;
    if ((s_ps_ask_k >= 0 && now - s_ps_ask_at > PS_ASK_MS) || (s_cfg_part != PART_PRESETS && s_cfg_part != PART_PS_DELETE))
        s_ps_ask_k = -1;
    if (s_ps_open) {
        s_ps_open = 0;
        if (!server_browser_open_preset()) {
            s_ps_hold = 0;
            fprintf(stderr, "[PRESET] the name keyboard could not open (another menu of ours is up)\n");
        }
    }
    if (_InterlockedExchange(&s_ps_typed, 0)) {
        AcquireSRWLockShared(&s_pub_lock);
        snprintf(nm, sizeof nm, "%s", s_ps_name);
        ReleaseSRWLockShared(&s_pub_lock);
        i = mp_presets_find(nm);
        if (i >= 0) {                   /* there already: its own row asks */
            preset_ask_row(PS_FIRST + i, W_PS_ASK_REPLACE);
            MEM32(CFG_CURSOR) = (uint32_t)i;
        } else {
            i = preset_save(nm);
            preset_say(i >= 0 ? PS_FIRST + i : PS_SAVE, i >= 0 ? W_PS_SAVED : i == MP_PRESETS_FULL ? W_PS_FULL : W_PS_FAILED);
            MEM32(CFG_CURSOR) = (uint32_t)(i >= 0 ? i : mp_presets_count());
        }
    }
    if (s_ps_replace) {
        i = s_ps_replace - 1;
        s_ps_replace = 0;
        if (mp_presets_name(i, nm, sizeof nm))
            preset_say(PS_FIRST + i, preset_save(nm) >= 0 ? W_PS_SAVED : W_PS_FAILED);
    }
    if (s_ps_load >= 0) {
        i = s_ps_load;
        s_ps_load = -1;
        if (preset_load(i))
            preset_say(PS_FIRST + i, W_PS_LOADED);
    }
    if ((cmd = _InterlockedExchange(&s_ps_cmd, 0)) != 0) {
        AcquireSRWLockShared(&s_pub_lock);
        snprintf(nm, sizeof nm, "%s", s_ps_cmd_name);
        ReleaseSRWLockShared(&s_pub_lock);
        i = mp_presets_find(nm);
        if (cmd == 1)
            i = preset_save(nm);
        else if (i < 0)
            fprintf(stderr, "[PRESET] there is no preset \"%s\"\n", nm);
        else if (cmd == 2)
            i = preset_load(i) ? i : -1;
        else
            mp_presets_delete(i);
        s_ps_ask_k = -1;
        if (shown && i >= 0 && cmd != 3)
            preset_say(PS_FIRST + i, cmd == 1 ? W_PS_SAVED : W_PS_LOADED);
    }
}

/* The part's rows, at the list's first row (every game row stays out: online_menus_row_skip). */
static void preset_rows(void)
{
    const uint32_t b = MEM32(g_esi + 4u);
    char nm[MP_PRESET_NAME];
    int i, n;
    if (!block() || (guest_ok(b) && MEM32(g_esi + 8u) != b))
        return;
    n = mp_presets_count();
    if (!n && s_cfg_part == PART_PS_DELETE)
        s_cfg_part = PART_PRESETS;      /* the last one went: never a list without a row (its cursor would be -1) */
    if (s_ps_ask_k >= 0 && (int)MEM32(CFG_CURSOR) != s_ps_ask_k - PS_FIRST)
        s_ps_ask_k = -1;                /* the cursor went on: not asked any more */
    for (i = 0; i < n; i++) {
        mp_presets_name(i, nm, sizeof nm);
        put_wide(s_block + OFF_PS_NAME(PS_FIRST + i), nm, 32u);
        cfg_button(s_block + OFF_PS_OBJ(PS_FIRST + i), s_block + OFF_PS_ROW(PS_FIRST + i), s_block + OFF_PS_KEY(PS_FIRST + i));
    }
    if (s_cfg_part != PART_PRESETS)
        return;
    cfg_button(s_block + OFF_PS_OBJ(PS_SAVE), s_block + OFF_PS_ROW(PS_SAVE), s_block + OFF_PS_KEY(PS_SAVE));
    if (n)
        cfg_button(s_block + OFF_PS_OBJ(PS_DELETE), s_block + OFF_PS_ROW(PS_DELETE), s_block + OFF_PS_KEY(PS_DELETE));
}

static uint32_t preset_label(int k)
{
    if (k == s_ps_ask_k)
        return word(s_ps_ask_w);
    if (k == s_ps_say_k && GetTickCount() - s_ps_say_at < PS_SAY_MS)
        return word(s_ps_say_w);
    return k == PS_PART ? word(W_PRESETS) : k == PS_SAVE ? word(W_PS_SAVE) : k == PS_DELETE ? word(W_PS_DELETE)
         : s_block + OFF_PS_NAME(k);
}

/* A on one of the buttons (the Configure list's entry; curp -> its cursor). */
static void preset_pick(int k, uint32_t curp)
{
    const int asked = k == s_ps_ask_k;
    s_ps_ask_k = -1;
    s_ps_say_k = -1;
    if (k == PS_PART || k == PS_DELETE) {
        s_cfg_part = k == PS_PART ? PART_PRESETS : PART_PS_DELETE;
        MEM32(curp) = 0;
        fprintf(stderr, "[ONLINE] Configure Game: %s\n", k == PS_PART ? "Presets" : "Presets, delete one");
    } else if (k == PS_SAVE) {
        s_ps_open = s_ps_hold = 1;
    } else if (s_cfg_part == PART_PS_DELETE) {
        if (!asked)
            preset_ask_row(k, W_PS_ASK_DELETE);
        else if (mp_presets_delete(k - PS_FIRST))
            preset_say(k, W_PS_FAILED);
        else if (!mp_presets_count()) {
            s_cfg_part = PART_PRESETS;
            MEM32(curp) = 0;
        }
    } else if (asked)
        s_ps_replace = k - PS_FIRST + 1;
    else
        s_ps_load = k - PS_FIRST;
    fflush(stderr);
}

/* The name keyboard (server_browser.cpp, overlay thread): the text it opens with, and its Done. */
void online_menus_preset_name(char *out, size_t n)
{
    snprintf(out, n, "%s", s_ps_last);
}

int online_menus_preset_typed(const char *name)
{
    char nm[MP_PRESET_NAME];
    if (!mp_presets_clean(name, nm, sizeof nm))
        return 0;
    AcquireSRWLockExclusive(&s_pub_lock);
    snprintf(s_ps_name, sizeof s_ps_name, "%s", nm);
    ReleaseSRWLockExclusive(&s_pub_lock);
    _InterlockedExchange(&s_ps_typed, 1);
    return 1;
}

/* The console's `preset save|load|delete <name>` (any thread): done by the game thread at its next frame of the
 * multiplayer menus; 0 = they are not up, or the name is no good. */
int online_menus_preset_ask(int what, const char *name)
{
    char nm[MP_PRESET_NAME];
    if (what < 1 || what > 3 || GetTickCount() - s_ps_frame_at > 1000u || online_menus_in_match()
        || !mp_presets_clean(name, nm, sizeof nm))
        return 0;
    AcquireSRWLockExclusive(&s_pub_lock);
    snprintf(s_ps_cmd_name, sizeof s_ps_cmd_name, "%s", nm);
    ReleaseSRWLockExclusive(&s_pub_lock);
    _InterlockedExchange(&s_ps_cmd, what);
    return 1;
}

/* The Server Name keyboard's Done (overlay thread): "" = none. */
void online_menus_name_typed(const char *name)
{
    char nm[32];
    if (!name || !name_ok(name, nm, sizeof nm))
        nm[0] = 0;
    AcquireSRWLockExclusive(&s_pub_lock);
    strcpy_s(s_pub.name, sizeof s_pub.name, nm);
    ReleaseSRWLockExclusive(&s_pub_lock);
    settings_set("server_name", nm);
    fprintf(stderr, "[ONLINE] Configure Game: Server Name \"%s\"\n", nm);
    fflush(stderr);
}

void online_menus_host_name(char *out, size_t n)
{
    AcquireSRWLockShared(&s_pub_lock);
    strncpy_s(out, n, s_pub.name, _TRUNCATE);
    ReleaseSRWLockShared(&s_pub_lock);
}

/* ---- the Servers page's join (to-do 367; the user 2026-12-05: "when you enter a incorrect password instead of it
 * kicking you back to the join screen, it shows a wrong password pop up with an "Ok" button to close it, and it
 * returns you to the server browser") -------------------------------------------------------------------------
 * The Servers page stays up while the Online menu's Join joins its pick underneath, and asks here how it goes:
 * a refusal (the password, another version or room) shows as its pop-up, then online_menus_join_back puts the game
 * back on the Online menu (the Join page's B, the cursor on Servers); a join under way closes the page. */
int online_menus_join_progress(unsigned *ms)
{
    uint32_t session = MEM32(SESSION), state = MEM32(MP_STATE);
    int st = s_status;
    if (ms)
        *ms = GetTickCount() - s_join_at;
    if (s_attempt_taken != s_attempt) {
        if (ms)
            *ms = 0;
        return ONLINE_JP_LOOKING;       /* the Join page has not taken it yet */
    }
    if (state == ST_JOIN && session >= 1u && session <= 3u)
        return ONLINE_JP_JOINING;
    if (st == W_PW_WRONG)
        return ONLINE_JP_PW_WRONG;
    if (st == W_PW_NEEDED)
        return ONLINE_JP_PW_NEEDED;
    if (st == W_VERSION)
        return ONLINE_JP_VERSION;
    if (st == W_ROOM || st == W_BAD)
        return ONLINE_JP_ROOM;
    if (st == W_NOT_FOUND)
        return ONLINE_JP_NOT_FOUND;
    if (state != ST_JOIN && state != ST_ONLINE)
        return ONLINE_JP_NONE;
    return s_join_on && net_xnet_join_host() ? ONLINE_JP_ANSWERED : ONLINE_JP_LOOKING;
}

void online_menus_join_back(void)
{
    _InterlockedExchange(&s_abort, 1);
}
