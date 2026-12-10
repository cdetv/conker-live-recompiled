/* Collision tree check (the online crash at 120 fps; branch mp2-systemlink, progress item 42).
 * Off unless RECOMP_TREE_CHECK=1. Reads guest memory only. src/tree_check.c says what it checks. */
#ifndef TREE_CHECK_H
#define TREE_CHECK_H

#include <stdint.h>

enum { TC_INSERT = 1, TC_MOVE, TC_REMOVE, TC_FLUSH };

/* The tree functions' wrappers (recomp_manual.c): enter returns a token for leave (-1 = not checked).
 * sphere: the new sphere's address (insert: eax, move: edi), else 0. */
int tree_check_enter(int fn, uint32_t tree, uint32_t ret, uint32_t a, uint32_t sphere);
void tree_check_leave(int token, uint32_t result);
/* A check at a fixed point of the frame (where: a short fixed text; arg: shown in the log). */
void tree_check_point(const char *where, uint32_t arg);
/* char_free 0x002F50C0's entry: the character and the caller. */
void tree_check_char_free(uint32_t ch, uint32_t ret);

/* Any tree's move 0x00356170 (always on, RECOMP_TREE_GUARD=0 = off): 1 = skip it, the new sphere at
 * `sphere` is outside every map (NaN, infinite or past 1e6); logged. cell = eax (the object's cell). */
int tree_guard_move(uint32_t tree, uint32_t cell, uint32_t sphere, uint32_t ret);

#endif
