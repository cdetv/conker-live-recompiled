/**
 * The spawn menu (to-do 61, SPEC 10.3): puts one of the level's own characters
 * in front of Conker, moves the last one, takes them away again. Story only,
 * gone at the next load; --debug only for now. spawn.c.
 */
#ifndef CONKER_SPAWN_H
#define CONKER_SPAWN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- the game thread's, called by recomp_manual.c ---- */

/* Round the game's characters_level_init (0x002B52E0): the level's own tables
 * lent to it with our spare records on the end, then put back. */
void spawn_level_begin(uint32_t level);
void spawn_level_end(void);
/* At a frame's start, before world_update (beside boss_rush_frame_start):
 * does what the page and the console asked for. */
void spawn_frame_start(void);

/* ---- any thread: they only ask, or read what the game thread left ---- */

/* The list (the types looked at one by one; spawn.c's table). */
int spawn_count(void);
/* Its English name (N_), or NULL past the end. */
const char *spawn_name(int i);
/* What it does (N_). */
const char *spawn_what(int i);
/* 1: watched in the game, so the page shows it; 0: the console's only. */
int spawn_listed(int i);
/* 1: the level you are in has it and its model. */
int spawn_here(int i);
/* The list's row for a name ("Queen Bee", "queenbee", the game's "QueenBee")
 * or a type number; -1 none. */
int spawn_find(const char *name);
/* Any character type by the game's name or its number (console `spawn try`). */
int spawn_find_type(const char *name);

/* NULL: characters can be spawned now; else why not (N_). */
const char *spawn_why_not(void);
/* How many of ours stand in the level, and how many can. */
int spawn_used(void);
int spawn_room(void);

/* Asks (0: too many waiting). at: x y z, or NULL = in front of Conker. */
int spawn_ask(int row, const float *at);
int spawn_ask_type(int type, const float *at);
int spawn_ask_place(const float *at);   /* the last one; NULL = where Conker stands */
int spawn_ask_clear(void);

/* How many at once (1 .. SPAWN_MOST), from the next load; saved. Executor. */
#define SPAWN_MOST 32
int  spawn_max(void);
void spawn_set_max(int n);

/* The last thing asked for and how it went (the console's `spawn`). */
void spawn_state(char *out, int size);

#ifdef __cplusplus
}
#endif

#endif
