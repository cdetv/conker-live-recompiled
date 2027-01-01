/* disk_full.h -- a message when the save folder's drive is full (disk_full.c, to-do 560). */
#ifndef DISK_FULL_H
#define DISK_FULL_H

/* Before the game's first file. save_dir: UTF-8. */
void disk_full_init(const char *save_dir);

#endif
