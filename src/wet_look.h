/**
 * Wet fur (to-do 526, wet_look.c): characters come out of the water darker
 * and shiny, and dry in a few seconds.
 */
#ifndef CONKER_WET_LOOK_H
#define CONKER_WET_LOOK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the game thread's, called by recomp_manual.c ---- */

/* At the start of each view's world draw: every character's wetness, once
 * per game frame, on the game's clock. */
void wet_look_frame(void);

/* The character (his number, or his record's address) whose draws follow;
 * gives back what was set before, for wet_look_restore after them (a
 * character's draw also draws what hangs on him). */
int wet_look_char(uint32_t number);
int wet_look_owner(uint32_t record);
void wet_look_restore(int before);

/* What the light sent for these draws is multiplied by; 1 = dry. */
float wet_look_light(void);

/* NV_HOST_FX_CHAR_LOOK's two parameters for these draws, as float bits
 * (the shine, its sharpness); 0, 0 = dry. */
#define WET_LOOK_PARAMS 2
void wet_look_shine(uint32_t prm[WET_LOOK_PARAMS]);

/* What the fur's length of the character at this record is multiplied by
 * (flat fur, to compare); 1 = as the game's. */
float wet_look_fur(uint32_t record);

/* ---- any thread ---- */

/* F2 "Wet fur"; off = the original. */
void conker_SetWetFur(int on);
int conker_GetWetFur(void);

/* The console's `wet`, for this run: flatter fur as well (off by default:
 * for the user to compare), and the values. */
enum { WET_DARK, WET_SHINE, WET_SHARP, WET_TIME, WET_FLAT_BY, WET_VALUES };
void conker_SetWetFlat(int on);
int conker_GetWetFlat(void);
/* Percent darker (0-90), shine in percent (0-300), the shine's sharpness
 * (1-200), seconds to dry (0.5-120), percent shorter fur when flat (0-95);
 * anything else (-1) = our own value again. */
void conker_SetWetValue(int i, float v);
void conker_GetWetValues(float out[WET_VALUES]);

/* Every character this wet now (0-100 percent); hold: and kept so until it
 * is let go (percent < 0). */
void conker_WetAll(float percent, int hold);
/* The player's own wetness in percent (the character the first view's
 * camera follows); *held: the hold's percent, or -1. */
float conker_GetWet(float *held);

#ifdef __cplusplus
}
#endif

#endif
