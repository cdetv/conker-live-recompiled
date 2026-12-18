/**
 * Level warp (--debug; to-do 15, SPEC 10.3). In recomp_manual.c, section "level
 * warp"; the console's warp command and the Debug menu use it. The lists only
 * read the game's tables; a warp asked for here runs on the game thread at the
 * end of its frame.
 */
#ifndef CONKER_WARP_H
#define CONKER_WARP_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WARP_LEVELS 75
#define WARP_CHECKPOINTS 238

/* A level's name; NULL when the list leaves it out (unused, multiplayer only, the
 * menus). */
const char *conker_WarpLevelName(int level);

/* A checkpoint's level, -1 if it isn't listed; its name as ASCII when name is
 * given. */
int conker_WarpCheckpoint(int cp, char *name, int size);

/* Why a warp can't happen now, or NULL. */
const char *conker_WarpRefused(void);

/* A level is loading, or a warp waits to start (waitload). */
int conker_LevelLoading(void);

void conker_WarpToCheckpoint(int cp);
void conker_WarpToLevel(int level);

/* A level's first listed checkpoint, -1 if it has none. */
int conker_WarpFirstCheckpoint(int level);

/* The level as the soak test loads it: nothing started, nothing done, its first spawn. */
void conker_WarpSoak(int level);

/* The level at this place in the list by name, -1 past the end; it may have no name to
 * show (conker_WarpLevelName and conker_CutsceneLevelName say). */
int conker_LevelSorted(int pos);

/* A warp happened and the main menu hasn't come since: nothing saves. */
int conker_Warped(void);

/* The Pub Menu's controller prompt (round 5): the game's X button picture to draw while
 * he stands at a press spot and a controller was used last: its middle x, y in the
 * picture's half heights from the middle (x right, y up; it drifts as the title's
 * letters do), r its half width in the same units, alpha (the title's fade). 0 = none.
 * Any thread. */
int conker_PubPromptX(float *x, float *y, float *r, float *alpha);

/* The Pub Menu's walk is on screen and his to move (no page, no load, no scene):
 * Start / Esc there ask the quit question instead of pausing. Any thread. */
int conker_PubWalk(void);

/* The Pub Menu's walk in any of its states (a page up, a load): the hooks that
 * count it as the menu (the speedrun timer, cheats, Edit Save). Any thread. */
int conker_PubWalkMode(void);

/* The quit question as a game page (to-do 298): the main menu page's own question box
 * (the "reboot to the Dashboard?" box, group 0x17) with our words in the game's language,
 * over the boards or the Pub Menu walk. The overlay owns the question (input, answer);
 * the game draws it. Any thread.
 * Set, every overlay frame while it asks: up 1 = shown (fading in), 0 = fading out;
 * yes = the cursor on Yes (else No). */
void conker_QuitPageSet(int up, int yes);
/* Milliseconds since the game last drew it (or prepared it for the boards' draw);
 * a large number = never. */
unsigned conker_QuitPageAge(void);
/* Its Yes and No words on the screen (normalised: x -1 left .. 1 right, y -1 bottom ..
 * 1 top; x0 y0 x1 y1), as last drawn; 0 = not drawn lately. */
int conker_QuitPageBoxes(float yes[4], float no[4]);

/* The Pub Menu's board titles in the room (to-do 296; console pubtitle): what 1 = put
 * board's title at x y z (size > 0: times its size), 2 = show board's title wherever he
 * is (board -1: none). 0 = bad board. Get: its place and size. */
int conker_PubTitle(int board, int what, float x, float y, float z, float size);
void conker_PubTitleGet(int board, float *x, float *y, float *z, float *size);

/* The cutscene viewer (to-do 99). Bit n of a level's scenes = its scene n; 0 = it
 * has none. */
unsigned long long conker_CutsceneScenes(int level);
const char *conker_CutsceneLevelName(int level);
int conker_CutsceneCurrentLevel(void);

/* Why a scene can't start now, or NULL; warp = it stays there. */
const char *conker_CutsceneRefused(int level, int warp);

/* Plays it, then back to where the player was: the same level with Conker at his
 * spot, or the main menu. */
void conker_CutsceneWatch(int level, int scene);

/* A warp to the level with the scene at the end of its load; it stays there. */
void conker_WarpToCutscene(int level, int scene);

/* Wireframe (to-do 34): 0 off, 1 characters and objects, 2 all of the 3D scene. */
int conker_Wireframe(void);
void conker_SetWireframe(int mode);

/* Ambient occlusion (to-do 52): mode 0 off, 1 on, 2 the AO term alone (grey,
 * for tuning); strength 0-100 %, radius 10-100 world units. A value out of
 * range keeps the current one. Get: the values in effect. */
void conker_SetAo(int mode, float strength, float radius);
void conker_GetAo(int *mode, float *strength, float *radius);

/* Timescale (to-do 21): 0-300 %; 0 = the pause key's freeze. Last: what it was before. */
int conker_Timescale(void);
int conker_TimescaleLast(void);
void conker_SetTimescale(int percent);

/* Noclip (to-do 24). */
int conker_Noclip(void);
const char *conker_NoclipRefused(void);
void conker_SetNoclip(int on);
/* `spawns` put the player somewhere: the camera keeps its wall test until they fly (a spot with its back to a wall shows
 * as a spawn there does, not the wall's inside). */
void conker_NoclipStill(void);
/* `spawns` (spawn_tour.c): into the multiplayer menus from the main menu, the game's own way; their Welcome page is up;
 * an empty match on map 0-7 from there or from a match (the game thread). */
void conker_MpEnterAsk(int on);      /* 0 = no more */
int conker_MpWelcomeUp(void);
int conker_MpEmptyMatch(int map);
void conker_NoclipKey(void);     /* Z / RB + A: swaps it; in a multiplayer match only while `spawns` runs or it is on */

/* Edit Save (to-do 147): Game 1-3 to a chapter's part (edit_save.h numbers:
 * chapter from 0, part from 1). Why not, NULL when it may; msg says what was
 * done or why not. Returns 0 when done. */
const char *conker_EditSaveRefused(int slot);
int conker_EditSave(int slot, int chapter, int part, char *msg, size_t n);

#ifdef __cplusplus
}
#endif

#endif
