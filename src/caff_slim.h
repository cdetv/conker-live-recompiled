/* A level package with some of its resources left out, for a custom multiplayer map (to-do 444): see caff_slim.c. */
#ifndef CAFF_SLIM_H
#define CAFF_SLIM_H

#include <stddef.h>
#include <stdint.h>

#include "caff.h"

/* The zpackage `pkg` without the directory entries whose names start with one of `drop` (case ignored, ended by
 * NULL; the first that fits decides, "+..." = stays) and without every file only those reach. *out is malloc'd. CAFF_OK or CAFF_E_*. */
int caff_write_slim(const CaffPkg *pkg, const char *const *drop, uint8_t **out, size_t *n_out);

/* The drop list of a level's package: a story level's ("Level\Windmill"), the rules' map's ("Level\MPFortress");
 * NULL = none (the other multiplayer levels). */
const char *const *caff_slim_list(const char *package);
int caff_slim_is_story(const char *package);
/* ... and for a story level every name these other packages have too. */
const char **caff_slim_shared(const CaffPkg *pkg, const char *const *base, const CaffPkg *const *others, int n);
/* Those packages, by name ("General\\Multiplayer"): what is loaded beside the world and stays from match to match. */
#define CAFF_SLIM_BESIDE 4
extern const char *const caff_slim_beside[CAFF_SLIM_BESIDE];
#define CAFF_SLIM_RULES "general 2"     /* in the cache's stamp: change it when a world's slimming changes */

/* Where the slimmed copy of Level\<name> lives below aid\ in the asset cache. The disc has no such path, so the
 * game never asks for one by itself (src/caff_redirect.c serves them during a custom map's match). */
#define CAFF_SLIM_PATH "recomp\\slim\\%s.rbm"
/* ... and of a multiplayer map as the rules (its script and icons without its world): One Flag is T.M.S. Spamono's, Tower Hold The Ditch's.
 * Fortress Deux's keeps CAFF_SLIM_PATH. The same package may be a world as well: another file. */
#define CAFF_RULES_PATH "recomp\\slim\\rules_%s.rbm"
/* ... and of one that shares names with the story's General\\Singleplayer, as the world of a single-player map. */
#define CAFF_STORY_PATH "recomp\\slim\\story_%s.rbm"
/* A world under those two rules: Fortress Deux isn't loaded then, so what the world shares with it (the rain) stays in; what it shares with the
 * rules' map goes. %s = "oneflag" / "tower", then the world. */
#define CAFF_WORLD_PATH "recomp\\slim\\%s_%s.rbm"
/* Which package stands beside the world in place of Level\MPFortress, by the recipe's resource; NULL = that one. */
const char *caff_slim_other(const char *resource);
extern const char *const caff_slim_as[4][2];
/* The list for a recipe: its resource (the file's name in the cache) says which of the two it makes. */
const char *const *caff_slim_drops(const char *package, const char *resource, int *world);

#endif
