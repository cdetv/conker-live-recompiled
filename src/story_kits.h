/* Characters of other levels for single-player maps (story_kits.c). */
#ifndef STORY_KITS_H
#define STORY_KITS_H
#include <stdint.h>

/* A map (or a level with a Story Edit) begins, with nothing brought yet; it is over: what was brought for it is no longer served, the game's own levels and
 * matches find missing what always was. Both forget the sounds below. */
void story_kits_begin(void);
void story_kits_loading(void);          /* the level before it is gone: what the last map brought isn't served any more */
void story_kits_end(void);

/* What the character of that type needs (held = his record's attachment type, 0 none) cut out of Level\<level>'s package, once, and served as loose
 * files while the map is on: how many, 0 = it can't be had (the log says why). The game's thread, no level load under way. */
int story_kit(const char *level, unsigned type, unsigned held);
/* A character of the level that is played: what its own package hasn't of him (a night's worm, the Tank Factory's movements) out of the one that has it. */
void story_kit_own(const char *level, unsigned type, unsigned held);
/* The same for one model of that level, `rel` its path below aid\ ("bfdmodel\levelbits\World1\windmill_POO_LAN\default.rbm"), with the pictures it names. */
int story_kit_model(const char *level, const char *rel);

/* Point k of n of the path of a character that gets no places to walk to: his own place `p`, but for the two that guard a round (the armoured clang, the evil
 * doll): theirs is a small one, 100 about it. With all points in one spot they arrive over and over and rattle and shout without end. */
void story_path_point(uint32_t rec, const float p[3], uint32_t k, uint32_t n, float out[3]);

/* Their sounds. Speech and most effects are in wave banks every level has; what one chapter alone has (It's War's guns, the Great Mighty Poo's hands) is in a
 * bank only its own levels ask for, and a sound whose bank isn't there is silent. begin: forget the last map's, the program's own data as it was; of: that level's
 * characters come; end: `level` asks for their chapters' banks too, from its next load on (the load itself lets them go again when the next level doesn't). */
void story_kit_sounds_begin(void);
void story_kit_sounds_of(int level);
void story_kit_sounds_end(int level);
void story_kit_sounds_weapon(const char *pad);          /* and of: what a B pad's weapon needs ("smg": what Conker says as he draws it) */

#endif
