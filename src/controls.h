/**
 * Keyboard and mouse controls (controls.c): what each key does in single
 * player and in multiplayer, for the F3 menu (overlay.cpp) and settings.ini
 * (settings.c), handed to the toolkit's keyboard-and-mouse pad.
 */
#ifndef CONKER_CONTROLS_H
#define CONKER_CONTROLS_H

#ifdef __cplusplus
extern "C" {
#endif

/* The sets, also the toolkit's profile slots: the two the player sets up,
 * then the fixed keys for the front ends' menus, the single player pause
 * screen, menus inside a level (the multiplayer pause menu) and cutscenes,
 * then single player's keys swimming at the surface and underwater (the
 * single player set with the swimming keys in charge), then single player's
 * keys on the beehive gun (forward and back swapped), then multiplayer's
 * keys in the Mule 52's gunner seat (forward and back swapped too), then
 * single player's keys in The Vault's suit (Crouch and Mouse 2 block), then
 * the same while holding the alien's tail (Move left / right spin the left
 * stick round; the mouse is the right stick), then single player's keys as
 * the bat in Count Batula, on the ground and flying (the bat keys in
 * charge, like swimming). */
#define CONTROLS_STORY        0
#define CONTROLS_MP           1
#define CONTROLS_MENU         2
#define CONTROLS_PAUSE        3
#define CONTROLS_MENU_GAME    4
#define CONTROLS_CUTSCENE     5
#define CONTROLS_SWIM_SURFACE 6
#define CONTROLS_SWIM_UNDER   7
#define CONTROLS_BEE_GUN      8
#define CONTROLS_MULE_GUN     9
#define CONTROLS_VAULT_SUIT   10
#define CONTROLS_VAULT_TAIL   11
#define CONTROLS_BAT_GROUND   12
#define CONTROLS_BAT_AIR      13
/* Photo mode (photo_mode.c): an empty profile, so no key reaches the game
 * while the photo camera flies; its keys are read with xbox_KbmHeld. Also
 * the F3 "Photo mode" table, rows in the PHOTO_ order below. */
#define CONTROLS_PHOTO        14

/* The photo table's rows. The first four work everywhere (the window's
 * message hook acts on them; PHOTO_REPORT opens Report Bug, to-do 12;
 * PHOTO_MENU the Debug menu with --debug, to-do 14, and later the cheat menu,
 * SPEC 10.3: shown in F3 only with --debug for now); the rest only in photo
 * mode. Every row up to PHOTO_ANYWHERE_LAST works everywhere (PHOTO_NOCLIP
 * and PHOTO_MARK with --debug; PHOTO_BULLET and PHOTO_BAT while their cheat is on;
 * PHOTO_OUTFIT, the Outfits menu, in single player play, to-do 59; PHOTO_LIST,
 * the Back + Start list, to-do 354). Hide HUD
 * had a key here too (hud_key, to-do 152) until to-do 188 left it to F2's checkbox. */
enum {
    PHOTO_TOGGLE, PHOTO_PAUSE, PHOTO_REPORT, PHOTO_MENU, PHOTO_NOCLIP,
    PHOTO_BULLET, PHOTO_BAT, PHOTO_OUTFIT, PHOTO_LIST, PHOTO_MARK,
    PHOTO_FORWARD, PHOTO_BACK, PHOTO_LEFT, PHOTO_RIGHT, PHOTO_UP, PHOTO_DOWN,
    PHOTO_ROLL_LEFT, PHOTO_ROLL_RIGHT, PHOTO_SLOW, PHOTO_FAST,
    PHOTO_ZOOM_IN, PHOTO_ZOOM_OUT, PHOTO_TAKE, PHOTO_LEAVE, PHOTO_RESET,
    PHOTO_HUD, PHOTO_CONKER, PHOTO_STEP, PHOTO_RESUME, PHOTO_PANEL,
    PHOTO_CUT_BLUR, PHOTO_FREECAM_SWAP, PHOTO_ROWS
};
#define PHOTO_ANYWHERE_LAST PHOTO_MARK

/* One action: its settings.ini key ("story_jump"), what the menu calls it,
 * and the Xbox button it presses, for the menu ("A", "Right trigger").
 * section: the F3 menu's heading for a group of actions (NULL: the set's
 * main list); a key may be in two sections without a clash. */
typedef struct {
    const char *key;
    const char *label;
    const char *button;
    const char *section;
} ControlAction;

int controls_count(int set);
const ControlAction *controls_action(int set, int i);
/* Action i's controller button as the menus show it: its "button", but a
 * photo table row driven by a chord shows that chord now (chords.c). */
const char *controls_button(int set, int i);
/* Action i's controller bind (pad_binds.h PADB_*; single player's rows,
 * to-do 39), -1 when it has none (the sticks, Back, the D-pad: fixed).
 * table_pad: the same for row i of the set's whole table (controls_table_row). */
int controls_pad_action(int set, int i);
int controls_table_pad(int set, int i);
/* Action i's first key now (an input as below, 0 = none): the fixed sets'
 * one key; a player set's row may have more (controls_keys). */
int controls_key(int set, int i);

/* An action's keys (to-do 38, SPEC 10.1): up to CONTROLS_MAX_KEYS, packed
 * into one value any thread may copy: 20 bits a key, first to last with no
 * gaps; 0 = none. One key (a "bind"): its input in the low 9 bits, a
 * combo's hold key (down first: Shift in Shift + E) in the next 9, and
 * CONTROLS_KEEP for a held combo (once on, the input alone keeps it on). */
#define CONTROLS_MAX_KEYS 3
#define CONTROLS_INPUT(b)         ((b) & 0x1FF)
#define CONTROLS_HOLD(b)          (((b) >> 9) & 0x1FF)
#define CONTROLS_KEEP             (1 << 18)
#define CONTROLS_COMBO(hold, in)  (((hold) << 9) | (in))
typedef long long ControlKeys;
ControlKeys controls_keys(int set, int i);
int controls_keys_count(ControlKeys k);
/* Key j whole (0 past the last). */
int controls_keys_get(ControlKeys k, int j);
/* Is this key one of them (a combo the same combo; held or not)? */
int controls_keys_has(ControlKeys k, int bind);
/* Is any of them held now, by the combo rules (a combo: its hold key down
 * first; a plain key: not taken by a combo of set's table that is on)? */
int controls_keys_held(int set, ControlKeys k);
/* Does a key-down of input press one of them (the window's hotkeys): a
 * plain key not taken by a combo of set's table, or a combo whose hold
 * key is down? */
int controls_keys_pressed(int set, ControlKeys k, int input);
/* Is one of them Alt + input? With Alt down Windows sends WM_SYSKEYDOWN,
 * which the hotkeys otherwise leave alone (Alt+F4 closes the window). */
int controls_keys_alt_pressed(ControlKeys k, int input);
/* bind added last (unchanged when already there or full) / taken out. */
ControlKeys controls_keys_add(ControlKeys k, int bind);
ControlKeys controls_keys_remove(ControlKeys k, int bind);
/* Can this be a key: not two of the same, not the wheel as a hold key, not
 * Alt+Tab or Alt+F4 (Windows'), keep only on a combo. */
int controls_bind_ok(int bind);
/* A settings.ini value ("space, mouse4, shift+e"; one name; "none" or "" =
 * none) to keys: 0 when every one is a key (repeats dropped, past the
 * third ignored), -1 when one is not. A held combo: "shift+c keep". */
int controls_parse_keys(const char *value, ControlKeys *out);
/* Keys as settings.ini writes them ("space, shift+e", "none") and as the
 * menus show them ("Space / Shift + E", "-"); one key as the menus show it.
 * A few static buffers in turn. */
const char *controls_keys_name(ControlKeys k);
const char *controls_keys_label(ControlKeys k);
const char *controls_bind_label(int bind);
/* The keys an F3 row has now, as the menus write them ("B", "Shift+E"; "none"), by its settings name in whichever set
 * holds it; NULL = no such row. */
const char *controls_row_label(const char *key);
/* Row i of a set's whole table, single player's rows of both schemes (for
 * --dump-settings and resetting a set); NULL past the end. *scheme: 0 for
 * both schemes, else the one it belongs to (CONTROLS_CLASSIC, _MODERN). */
#define CONTROLS_CLASSIC 1
#define CONTROLS_MODERN  2
const ControlAction *controls_table_row(int set, int i, int *scheme);

/* Key names. An input is a Windows virtual-key code (mouse buttons too) or
 * the wheel (256 up, 257 down), 0 = none. parse: a settings.ini name to an
 * input, -1 for a name that is not one. name: the settings.ini name.
 * label: what the menu shows. Both "" for an input that has none. */
int controls_parse_key(const char *name);
const char *controls_key_name(int input);
const char *controls_key_label(int input);

/* settings.ini to the toolkit, both sets; at start and after each change in
 * the F3 menu. */
void controls_apply(void);

/* Each port's rumble and stick dead zone (to-do 29): port -1 = all from
 * settings.ini (controls_apply does that); else one port, a live slider
 * value (>= 0) in place of the saved one. */
void controls_apply_pad_feel(int port, float strength, float dead_zone);

/* Controller ports 0-3 (the game's players 1-4), from settings.ini: which
 * controller drives one (a host pad: 0-3 = Windows' (XInput) controller
 * 1-4, 4-7 = PlayStation / Switch controller 1-4; -2 = any, -1 = none), the port
 * the keyboard and mouse drive, whether a host pad is connected, and which
 * one drives a port now (-1 none). Changed by saving controller_slot<n> /
 * keyboard_slot and calling controls_apply. */
#define CONTROLS_XINPUT_PADS 4
#define CONTROLS_HOST_PADS   8
int controls_port_source(int port);
int controls_keyboard_port(void);
/* Local player p plays on the keyboard and mouse now (keyboard and mouse on, p on the keyboard's port, keys or the
 * mouse used after the first port's controller); any thread. Quick Options' Aim Sensitivity, the aim assist. */
int controls_player_kbm(int player);
/* The menus' first key for a controller button ("A", "B", "X", "Y"): "E", "Q", "Tab", "B"; NULL when none. */
const char *controls_menu_button_key(const char *button);
int controls_pad_connected(int pad);
int controls_pad_of_port(int port);
/* A connected controller's name as Windows lists it (USB game
 * controllers; SDL's name for a PlayStation / Switch pad), UTF-8; 0 and "" when it
 * has none. */
int controls_pad_name(int pad, char *out, int size);

/* The keys of the photo table's rows that work everywhere (PHOTO_TOGGLE to
 * PHOTO_ANYWHERE_LAST: photo mode, pause, Report Bug, the Debug / cheat menu,
 * noclip, bullet time, mark), for the window's message hook: copies made by
 * controls_apply, so any thread may read them; 0 for another row. */
ControlKeys controls_hotkeys(int row);
/* Is this Windows key one the set in use presses Start with (the game's
 * pause: Esc, story_pause / mp_pause)? For the window's message hook, which
 * keeps it from the game while a menu of ours is up (to-do 181). */
int controls_start_key(int vk);

/* Which set the game is in (recomp_manual.c, from the level), and which it
 * last said. */
void controls_set_mode(int set);
/* A player set's mouse sensitivity (1 = 100 %) and invert, for mouse look
 * done by the game's camera (recomp_manual.c). */
void controls_mouse(int set, float *sx, float *sy, int *invert);
/* A slot's (port 0-3) gyro aiming (to-do 35): 1 when on for single player
 * (mp 0) or multiplayer (mp 1), with its speeds (1 = the hand's turn) and
 * up / down invert; copies made by controls_apply / controls_apply_gyro
 * (that alone after a gyro setting changes), so the game thread may read
 * them. */
int controls_gyro(int port, int mp, float *sx, float *sy, int *invert);
void controls_apply_gyro(void);
/* A slot's right-stick camera speed, a factor (1 = 100 %): single player
 * (mp 0; slot 1's story_camera_speed1, 1 for the others) or multiplayer
 * (mp 1; mp_camera_speedN); applied with the gyro's settings; any thread. */
float controls_camera_speed(int port, int mp);
/* The slot's controller's gyro now, for F3's meter: speeds (degrees a
 * second; right, up) and flags (0 = no gyro; 1 has one, 2 calibrating,
 * 4 held still); a hand calibration (~2 s, the controller lies still). */
#define CONTROLS_GYRO_HAS         1
#define CONTROLS_GYRO_CALIBRATING 2
#define CONTROLS_GYRO_STILL       4
int controls_gyro_rate(int port, float *yaw, float *pitch);
void controls_gyro_calibrate(int port);
int controls_mode(void);
/* Single player's Modern scheme (story_scheme): 1 when chosen, with its
 * context, aim and attack keys; the game thread drives those from the
 * game's state (recomp_manual.c). Any pointer may be NULL. */
int controls_modern(ControlKeys *context, ControlKeys *aim, ControlKeys *attack);
/* The keys of single player's context action in the scheme chosen (Modern's
 * story_context, Classic's story_weapon), as last applied; any thread (the
 * context pads' letter, context_pad.c). */
ControlKeys controls_context_keys(void);
/* Modern: the keys that take the weapon out and put it away on a press (story_weapon, as Classic's); 0 in Classic. */
ControlKeys controls_modern_weapon(void);
/* The controller's own scheme (story_pad_scheme, to-do 369; apart from the
 * keys' above): 1 for Modern, as last applied; any thread. */
int controls_pad_modern(void);
/* Multiplayer's zoom held (mp_zoom_mode = hold): 1 when chosen, with the
 * zoom keys; the game thread zooms by the game's state (recomp_manual.c). */
int controls_zoom_hold(ControlKeys *zoom);
/* Multiplayer's weapon keys (to-do 63; mp_keys.c): rows with no pad output of
 * their own, read by the game thread (and the wheel by the window hook).
 * The crouch key is here too: in the multiplayer set mp_keys.c presses its B. */
enum {
    CONTROLS_MPK_SLOT1, CONTROLS_MPK_SLOT2, CONTROLS_MPK_SLOT3, CONTROLS_MPK_SLOT4,
    CONTROLS_MPK_SLOT5, CONTROLS_MPK_GRENADE, CONTROLS_MPK_NEXT,
    CONTROLS_MPK_PREV, CONTROLS_MPK_PRONE, CONTROLS_MPK_CROUCH,
    CONTROLS_MPK_ABILITY,   /* to-do 356: the Abilities key, only while Ability Wheel (Hold)
                               has a key of its own (else 0: the profile's X does both) */
    CONTROLS_MPK_VOICE_TEAM, CONTROLS_MPK_VOICE_WORLD,  /* to-do 429 (voice_chat.c) */
    CONTROLS_MPK_CHAT,      /* to-do 428 (text_chat.c) */
    CONTROLS_MPK_SCORES,    /* to-do 544 (tab_board.c) */
    CONTROLS_MPK_COUNT
};
ControlKeys controls_mp_keys(int which);
/* The bat's aim keys: *toggle (each press turns the aim on or off) and
 * *hold (aimed while held); story_bat_aim is Classic's toggle and Modern's
 * hold, story_bat_aim_alt the other. Returns 1 for Modern. The game thread
 * taps the left trigger by the game's aim state (recomp_manual.c). */
int controls_bat_aim(ControlKeys *toggle, ControlKeys *hold);
/* Unlocked Camera's zoom keys (story_cam_zoom_in / _out); returns 1 while
 * single player's on-foot keys are on. For the window thread (overlay.cpp). */
int controls_cam_zoom(ControlKeys *in, ControlKeys *out);
/* The Pub Menu's Interact keys (story_interact; to-do 296). */
ControlKeys controls_interact(void);
int controls_apart(const char *key_a, const char *key_b);  /* a key they share is no clash */
/* The Weapon Selector's wheel keys, held (story_weapon_wheel; to-do 192). */
ControlKeys controls_weapon_wheel(void);
/* Single player's Crouch keys (story_crouch): Open Hand's punch (W-16, recomp_manual.c)
 * keeps the right trigger they make while Classic's Attack key is its punch. */
ControlKeys controls_crouch(void);
ControlKeys controls_walk(void);        /* story_walk */

#ifdef __cplusplus
}
#endif

#endif
