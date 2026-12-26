/*
 * Automatic save backups (to-do 487, 1.1.1): the last few copies of each save, kept by themselves in
 * <save dir>\backups\auto\<save folder>\<YYYY-MM-DD HHMMSS>\. See save_backups.c.
 */
#ifndef CONKER_SAVE_BACKUPS_H
#define CONKER_SAVE_BACKUPS_H

#include "host_path.h"

#ifdef __cplusplus
extern "C" {
#endif

/* save_root: <save dir>; saves: <save dir>\saves (save_names.c's). */
void save_backups_init(const HOST_CHAR *save_root, const HOST_CHAR *saves);
/* The game is about to open something in saves\<folder> (save_names.c's redirect, any thread): copy the folder as it
 * is now, unless that state is copied already or this save was copied less than a few minutes ago. */
void save_backups_before_open(const HOST_CHAR *folder);

#ifdef __cplusplus
}
#endif

#endif
