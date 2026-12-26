/**
 * The Weapon Selector cheat (to-do 192, docs/weapon-selector.md; weapon_select.c):
 * any of the story's hand weapons in any level, picked from a wheel (or the
 * console's `weapon`), drawn at once.
 *
 * Threads: weapon_select_pick on the executor (it writes settings.ini: the
 * console, the overlay's wheel); _get and the names from any thread;
 * weapon_select_frame on the game thread at the frame's start; _state reads
 * guest memory (the console's thread, as `peek` does).
 */
#ifndef CONKER_WEAPON_SELECT_H
#define CONKER_WEAPON_SELECT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The wheel's order: the user's six (2026-12-07), the story's other weapons
 * (the user's second list, the same day) beside their kin. */
enum {
    WSEL_PAN,
    WSEL_BAT,
    WSEL_SLINGSHOT,
    WSEL_FLAMING,           /* the flaming slingshot */
    WSEL_KNIVES,
    WSEL_TOILET,            /* the bog roll ("Toilet Paper", the user's name) */
    WSEL_SHOTGUN,
    WSEL_SMG,
    WSEL_CROSSBOW,          /* Van Helsing's */
    WSEL_BAZOOKA,           /* the one carried on foot */
    WSEL_PEE,
    /* The Vault suit was here until W-1 (the user 2026-12-07): an outfit now (outfit_suit.c). */
    WSEL_OPEN,              /* Open Hand: no weapon (W-2; the field's before the frying pan) */
    WSEL_COUNT
};
#define WSEL_GAME (-1)          /* no pick: the level's own weapon (the game's B) */

/* The menu's name ("Frying Pan", N_ text: translate with T()) and the console's
 * word ("pan"); NULL past the last. parse: a word (or a name, any case) to a
 * weapon, WSEL_GAME for "off" / "game", -2 for none. */
const char *weapon_select_name(int w);
const char *weapon_select_word(int w);
int weapon_select_parse(const char *word);

/* The pick (WSEL_GAME = the level's own). A weapon out is swapped for it (out
 * and aimed as the old one was, W-4); with nothing out B takes it out. With
 * draw (the console's) it comes out even from nothing out, at the next safe
 * frame. Kept until changed, through loads and deaths. */
void weapon_select_pick(int w, int draw);
int weapon_select_get(void);

/* A swap under way (the old weapon away, the pick drawn next): Modern's aim key
 * presses no B meanwhile (recomp_manual.c modern_poll). */
int weapon_select_swapping(void);

/* Open Hand picked (W-2) and chr is the player in a story level: B's fallback to the bat
 * or the frying pan is held off (recomp_manual.c's player_b_kind_update wrapper). */
int weapon_select_open_hand(uint32_t chr);

/* To-do 396: 1 = chr is the player standing with the cheat's own bat, pan or crossbow pick as
 * B's weapon (nothing out, no context pad): recomp_manual.c's 0x002D5A60 wrapper then answers
 * "no holstered stance", so the idle (Rock Solid's dance) plays as with the game's fallback bat. */
int weapon_select_idle_plain(uint32_t chr);

/* W-12: 1 = drop this hit (recomp_manual.c's char_take_hit wrapper, game thread): the field's
 * gargoyle before his Scene 12 (task 6 TrainingTheBaddieIntro still running). After it, a hit
 * on him notes whether a picked weapon was out (W-13). */
int weapon_select_hit_ignored(uint32_t victim);

/* The game's put-away at once (0x0031AB10) plus what the weapon's own put-away would have
 * cleaned up (the knife in his hand, the pee's "peeing" flag); game thread. c = the character. */
void weapon_select_put_away(uint32_t c);

/* W-13 (cutscene_edits.c, game thread): at a scene's start, the picked weapon whose hit started
 * the field's Scene 11 (the gargoyle's fall) just now, else 0; taken once. _give: the scene's
 * "now the bat" step with that kind instead (the player; drawn later by the scene's own draw). */
uint32_t weapon_select_scene_kind(uint32_t level, uint32_t scene);
void weapon_select_scene_give(uint32_t kind);

/* Stage 3 (recomp_manual.c's wrappers, game thread): the kind of a picked slingshot, flaming
 * slingshot, knives or toilet paper fully out in chr's hands (the player), else 0: the weapon
 * walk 0x00311100 lets him walk with it. _anim: after the weapon walk's clip pick 0x003120D0
 * (its out words: the clip, its rate, its blend), the walking clip while he moves. */
uint32_t weapon_select_walk_kind(uint32_t chr);
void weapon_select_walk_anim(uint32_t chr, uint32_t anim_p, uint32_t speed_p, uint32_t blend_p);
/* The legs' layer under a full-body action clip (a throw) while he moves (recomp_manual.c's
 * sub_002F1BD0_enter, from 0x003118C0): 1 = use this walking clip and rate. */
int weapon_select_walk_layer(uint32_t chr, uint32_t *clip, float *rate);

/* Every kit file that halts the game when missing is in this level or the
 * carved cache (the menu greys a weapon that isn't). Reads guest memory. */
int weapon_select_ready(int w);

/* Once a frame at its start (recomp_manual.c's sub_002A7B60_enter). */
void weapon_select_frame(void);

/* One line for the console: the pick, what B does now, the kits. */
void weapon_select_state(char *out, size_t n);

/* Once per present on the executor (overlay.cpp, next to cheats_poll): writes
 * settings.ini's cheat_weapon when a pick came from another thread. */
void weapon_select_poll(void);

/* ---- The wheel (docs/weapon-selector.md) -------------------------------------
 * Held open by D-pad left on the controller (the game doesn't get it) or the
 * story_weapon_wheel keys (Tab); the right stick or the mouse points at a
 * weapon (the camera holds still meanwhile), letting go takes it out. */

/* Player 1's pad as the game is about to get it (recomp_manual.c pad_filter,
 * the thread reading the pad): the wheel's D-pad left and right stick are
 * taken out of it while it is open. sticks: rx, ry as the pad has them. */
void weapon_wheel_pad(unsigned short *buttons, short *rx, short *ry);
/* The mouse's movement this frame while the keyboard holds the wheel open
 * (game thread, the mouse look): 1 = the wheel took it, the camera gets none. */
int weapon_wheel_mouse(long dx, long dy);
/* 1 while the wheel is open (by the pad or the keyboard); any thread (Flick Stick, to-do 498). */
int weapon_wheel_open(void);
/* For the overlay's draw (executor): 1 while the wheel shows; the weapon
 * pointed at (-1 none), the pick in effect, and how far it has faded in (0..1). */
int weapon_wheel_view(int *hot, int *pick, float *fade);
/* overlay.cpp: draw it (src/weapon_wheel.cpp). */
void weapon_wheel_draw(void *dev, unsigned w, unsigned h);

/* ---- Stage 4: the slots' spinning models (src/weapon_models.c) ---------------- */

/* Game thread, the frame's start (weapon_select_frame): our records made while the
 * wheel is open, looked after, taken off with the cheat off. */
void weapon_models_frame(int cheat, int wheel_open);
/* recomp_manual.c's world-draw layer 2: 1 = draw them now (inside NV_HOST_FX_OFFSCREEN). */
int weapon_models_wanted(void);
void weapon_models_draw(uint32_t view);
/* The overlay (executor): slot w's middle on the frame (-1..1, y up) and its radius
 * (in the frame's -1..1 height); _ready: slot w has its model (else its name). */
void weapon_models_layout(int w, float x, float y, float r);
int weapon_models_ready(int w);
/* The console's `weapon model`: slot w's size, middle or turn live (out: a line). */
void weapon_models_tune(int w, const char *what, const float *v, char *out, size_t n);
/* ... and `weapon model spin|tilt <deg>|off`, `weapon model dump <file>` (measuring). */
void weapon_models_debug(const char *what, const char *arg, char *out, size_t n);

#ifdef __cplusplus
}
#endif

#endif
