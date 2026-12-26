/**
 * settings.ini in the save folder (settings.c), for main.c and the F2
 * overlay (overlay.cpp). Options are named by their key alone ("widescreen",
 * "mix"); keys are unique across sections.
 */
#ifndef CONKER_SETTINGS_H
#define CONKER_SETTINGS_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Read <save_dir>\settings.ini, creating it if missing, and set the runtime
 * switches it holds. Must run before anything reads them. */
void settings_load(const char *save_dir);

/* paths.game_dir, or NULL when the file leaves it empty. */
const char *settings_game_dir(void);

/* The save folder settings_load was given (settings.ini, Photos\). */
const char *settings_save_dir(void);

/* An option's value in the file now (its default when absent), and the
 * value the game started with: when the two differ, the change applies at
 * the next start. NULL for an unknown key. */
const char *settings_get(const char *key);
/* The value in effect for code that reads a setting live (overnight 2026-12-22): the environment's when its variable
 * was set before the start (settings_env_override: F2 then says the file's value is not used), else the setting's.
 * settings_get alone misses a test kit's RECOMP_... switch. */
const char *settings_live(const char *key);
const char *settings_started(const char *key);
/* The value now counts as the one the game started with (a start-only key
 * set while the first-time setup holds the boot takes effect at this start,
 * so F2 has no "applies when started again" note for it; to-do 320). */
void settings_mark_started(const char *key);

/* The value a new file gets: what "back to the default" sets. */
const char *settings_default(const char *key);

/* The environment variable that overrides the option, when it was set
 * before the file was read (run.ps1 -Env): the file's value is then not
 * used. NULL when the file's value is the one in effect. */
const char *settings_env_override(const char *key);

/* Check a value, store it and write the whole file back. 1 on success;
 * 0 for a value the option does not take or a file that could not be
 * written (logged either way). */
int settings_set(const char *key, const char *value);

/* render_resolution's value as a size in pixels, by the same rules as at
 * start-up (auto, auto-4:3, native, WxH). 0 x 0 for 640x480, the title's
 * own size (RECOMP_RENDER_RES unset). 1 on success; 0 when there is no
 * monitor size or the value is not a size. For the F2 menu, which applies
 * it at once with xbox_SetRenderRes. */
int settings_render_size(const char *value, unsigned *w, unsigned *h);

/* --dump-settings (SPEC 9.2): every option at its default, as if a new
 * file had been written, without reading or writing one or setting any
 * runtime switch. */
void settings_use_defaults(const char *save_dir);

/* The "options" member of the dump: every option's section, key, kind,
 * default, choices or range and its settings.ini comment, as JSON. */
void settings_dump_options(FILE *f);

/* s as a JSON string, quotes included. */
void settings_json_string(FILE *f, const char *s);

/* Quality presets (to-do 202): Low, Medium, High (= the defaults), Ultra,
 * each a value for the same few costly options. current: the preset every
 * one of them matches now, -1 = none ("Custom"; settings_preset_name(-1)).
 * apply: sets them all and writes the file once (1 on success); the caller
 * then applies each key to the running game as F2 does. */
#define SETTINGS_PRESETS 4
const char *settings_preset_name(int p);
int settings_preset_key_count(void);
const char *settings_preset_key(int k);
const char *settings_preset_value(int p, int k);
int settings_preset_current(void);
int settings_preset_apply(int p);
void settings_dump_presets(FILE *f);

/* To-do 203: the preset a first start (no settings.ini yet) takes on this
 * PC, -1 = the defaults; why: the threads and graphics card it went by. */
int settings_first_start_preset(char *why, size_t n);

/* --debug on the command line: debug-only choices are shown. */
void settings_set_debug(int on);
/* To-do 405: 0 in a System Link / online game whose host's Debug does not let this copy (net_rules.c). */
int settings_debug(void);
/* --debug as started, whatever the game (the host's Debug row in X Configure). */
int settings_debug_launch(void);
/* 1: settings_debug() says 0 on the calling thread until 0 again (F2's rows
 * for the game-style pages leave the --debug ones out). */
void settings_hide_debug(int on);
/* The new menus (to-dos 320-322, 243; docs/menus-1.0.0.md): their rows and pages
 * ask this, which (unlike settings_debug) the game pages' rows don't hide. Built
 * behind --debug; 1 for everyone since 0.9.0 (the release switch, user 2026-12-03).
 * Kept as the one switch should they ever need hiding again. */
int settings_preview(void);

/* Key binds (the console's bind, to-do 157): settings.ini's [binds] section,
 * "<key> = <command>". Executor thread for the writes. */
int settings_bind_count(void);
const char *settings_bind_key(int i);
const char *settings_bind_command(int i);
int settings_bind_set(const char *key, const char *command);   /* NULL = unbind */
int settings_binds_reset(void);

/* Texture packs (to-do 288): settings.ini's [texture_packs], one line a
 * pack in the list's order, the top one first: "on = <folder name>" or
 * "off = <folder name>". The names as written (tex_packs.c checks them).
 * settings_packs_set replaces the whole list (names[i], on[i] nonzero = on)
 * and writes the file: 1 on success. Executor thread for the writes. */
int settings_pack_count(void);
const char *settings_pack_name(int i);
int settings_pack_on(int i);
int settings_packs_set(int n, const char *const *names, const int *on);

#ifdef __cplusplus
}
#endif

#endif
