/* The context pads' letter (to-do 464; context_pad.c): which of the 59 names
 * the story levels' B pads show for the player's context bind. */
#ifndef CONTEXT_PAD_H
#define CONTEXT_PAD_H

#ifdef __cplusplus
extern "C" {
#endif

/* The name for the bind in use now: one of the 59 ("E", "SHIFT", "M4",
 * "TRIANGLE", "BULB" ...; the folders of the pads project's finished\<pad>\),
 * or "" for the game's own B. The device used last decides: with the
 * keyboard and mouse the first key of the context action (Modern's
 * story_context, Classic's story_weapon); with a controller the context
 * action's button, named as that controller names it (Xbox, PlayStation,
 * Switch). A combo, no bind or a bind without a shape is the lightbulb.
 * A fixed string; any thread. */
/* aimed: a pad that gives a weapon to aim, which Modern draws while Aim is held. */
const char *context_pad_name(int aimed);

/* The console's pad3d: a name of the 59 shown whatever the bind, "off" for
 * the game's own B, "auto" for the bind again. 0 for a word that is none. */
int context_pad_force(const char *word);

/* What the console's pad3d says: "auto" / "off" / the forced name. */
const char *context_pad_forced(void);

#ifdef __cplusplus
}
#endif

#endif
