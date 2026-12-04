/**
 * Any number of story saves (to-do 322; docs/menus-1.0.0.md, report
 * docs/research/menus-1.0.0/d-saves-boards.md): save_list.c.
 *
 * Host code only (no guest memory, no window; builds on Linux too): reads
 * <save dir>\saves\* for story saves (a SaveMeta.xbx name "Game N", or the
 * game's own "Spiel N", "Jeu N", "Juego N", "Partita N" for N 1-3; any N),
 * each save's conker.bin through edit_save.c's reader, cached by the file's
 * time. Saves 1-3 are the game's three slots; 4 and up are played through
 * menu_layout.c's extra slot record. Any thread: the calls take a lock and
 * hand out copies.
 */
#ifndef CONKER_SAVE_LIST_H
#define CONKER_SAVE_LIST_H

#include <stddef.h>
#include <stdint.h>

#include "edit_save.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SL_MAX_SAVES 256        /* story saves read; more are left out (logged) */
#define SL_MAX_NUMBER 999       /* Game 999 at most */

/* Progress bits read by name (the task table's rows, report d section 5). */
#define SL_BIT_NO_SUIT   181    /* FightTheAlienNoSuit */
#define SL_BIT_FINAL     182    /* FightTheAlien: reached the final fight (the game's own
                                   "completed save" test, 0x00352320) */
#define SL_BIT_ENDING    199    /* EndGameCutscene: never saved in practice */

typedef struct {
    int number;                 /* Game N */
    char folder[64];            /* its folder in saves\ (UTF-8) */
    char name[64];              /* the name in its SaveMeta.xbx (UTF-8): "Game 2", "Spiel 2" */
    int ok;                     /* conker.bin read; the values below are 0 otherwise */
    int money;                  /* "$%i" on the frame */
    int lives;                  /* Lives as saved; the frame shows lives - 1 (tails) */
    int tails;                  /* lives - 1, as the frame shows it */
    int chocolate;              /* StartingEnergy */
    uint32_t time_ms;           /* play time */
    int level, spawn;
    int shown;                  /* the part the frame's picture shows (from 1); 0 = unknown */
    int progress;               /* progress bits set (the slot record's +0x2CC): most advanced */
    int last_bit;               /* the last one set, -1 none */
    int final_fight, no_suit, ending;   /* bits 182, 181, 199 */
    int64_t written;            /* conker.bin's write time (seconds since 1970), 0 none */
} SaveInfo;

/* The save folder (settings_save_dir()) and a reader of the game's tables
 * (progress bit names, the chapters' parts) for the progress count and the
 * frame's part: guest memory in the game, default.xbe in tests; NULL = only
 * the bits named above, no part. Again with other values to switch. */
void save_list_init(const char *save_dir, EsRead rd, void *ctx);

/* Reads saves\ again (unchanged files from the cache). The number of story saves. */
int save_list_scan(void);

/* Since the last scan, no rescan: */
int save_list_count(void);
int save_list_get(int i, SaveInfo *out);        /* by index, lowest number first; 0 = none */
int save_list_find(int number, SaveInfo *out);  /* 0 = no Game <number> */

/* The save written last (the one played last), its number; 0 = none. */
int save_list_last_played(void);
/* The lowest number no save has (D3: a deleted Game 2 is filled first). */
int save_list_next_free(void);
/* The most advanced save (most progress bits; Chapters follows it), its number; 0 = none. */
int save_list_best(void);

/* Story name -> its number ("Game 12" 12, "Spiel 2" 2), 0 = not a story save's
 * name. UTF-8. Numbers above 3 only as "Game N". */
int save_list_name_number(const char *name);

/* Deletes Game <number>'s folder after copying it to <save dir>\backups\
 * ("<date> <time> deleted Game N"). 0 = done; otherwise err says why and
 * nothing was deleted. Not for a save being played (the caller checks). */
int save_list_delete(int number, char *err, size_t errn);
/* Only the copy to backups\ (the game's own erase deletes Game 1-3). 0 = done,
 * err = where the copy went; otherwise err says why. */
int save_list_backup(int number, char *err, size_t errn);

/* Boss Rush's lock (report d, D1; user 2026-12-02): unlocked when any save
 * reached the final fight (bit 182) or the marker says the ending was seen;
 * a delete never locks it again (the marker is written the first time
 * either is found). */
int save_list_story_finished(void);
/* Writes the marker (<save dir>\story_finished.txt) with why; once. */
void save_list_mark_finished(const char *why);

#ifdef __cplusplus
}
#endif

#endif
