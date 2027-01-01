/* Saved Configure Game presets (to-do 512; mp_presets.c): <save dir>\presets.ini, one section a preset, named keys. The
 * rows and what a value does in the game: online_menus.c "Presets". */
#ifndef MP_PRESETS_H
#define MP_PRESETS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MP_PRESETS_MAX  16
#define MP_PRESET_NAME  25              /* 24 letters (the on-screen keyboard's most) and the end */

/* What a preset holds: the game rules, Allow Aim Assist and Allow MP Unlocks (the user 2026-12-25). Never the password,
 * Public, the server's name or Max# Players. A NEW ROW OF CONFIGURE GAME'S MAP PART belongs here too: a value, its line in
 * mp_presets.c k_keys (in this order), and both sides in online_menus.c preset_collect / preset_apply. */
enum {
    MPP_MODE,                           /* GM_* */
    MPP_KILL_LIMIT, MPP_TEAM_LIMIT, MPP_GG_REVERSE, MPP_GG_ABILITIES, MPP_JUG_POINTS, MPP_INF_START, MPP_INF_INSTANT, MPP_FRIENDLY_FIRE, MPP_WEAPON_SET, MPP_MUTATORS,
    MPP_LIVES, MPP_TIME, MPP_FLAG_REST, MPP_SWAP, MPP_UPGRADES, MPP_NO_VEHICLES, MPP_TERMINALS, MPP_RADAR,
    MPP_CLASS_LIMIT, MPP_NO_SNIPERS, MPP_NO_DEMOLISHERS, MPP_NO_POISONERS, MPP_NO_GRUNTS, MPP_NO_JOCKEYS,
    MPP_NO_SNEEKERS,
    MPP_AUTO_BALANCE, MPP_ALLOW_AIM, MPP_ALLOW_UNLOCKS,
    MPP_COUNT
};

/* A name as a preset may have it (letters, digits, a few signs; at most 24): 1 = something is left. */
int mp_presets_clean(const char *in, char *out, size_t n);

/* Any thread. */
int mp_presets_count(void);
int mp_presets_name(int i, char *out, size_t n);        /* 0 = there is no preset i */
int mp_presets_find(const char *name);                  /* its place, any case; -1 = none */
int mp_presets_values(int i, int v[MPP_COUNT]);         /* -1 = not in the file (or no good): leave it as it is */
int mp_presets_text(int i, char *out, size_t n);        /* its keys in one line (the console) */

/* Written at once. >= 0 the preset's place, or: */
enum { MP_PRESETS_FULL = -1, MP_PRESETS_FAILED = -2 };
int mp_presets_save(const char *name, const int v[MPP_COUNT]);
int mp_presets_delete(int i);                           /* 0 = done */

#ifdef __cplusplus
}
#endif

#endif
