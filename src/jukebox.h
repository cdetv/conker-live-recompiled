/* The Jukebox (to-do 518): the story's music as a small box of ours (jukebox_menu.cpp), each tune open once
 * a save has reached the part it plays in, or once it was heard in play. The playing itself:
 * juke_play.c. */
#ifndef CONKER_JUKEBOX_H
#define CONKER_JUKEBOX_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    short tune;                 /* the music manager's number (conker_TuneName) */
    signed char chapter;        /* edit_save.h's chapter, -1 = the menus' music */
    signed char part;           /* its part from 1 (0 with -1): open from there on */
    const char *title;          /* English, N_ */
} JukeboxTune;

/* Any thread. The table, in the page's order. */
int jukebox_count(void);
const JukeboxTune *jukebox_tune(int i);
/* Any thread: 1 = tune i of the table may be played. */
int jukebox_open(int i);
/* The table's title for a tune's number (English), NULL = not in the table. */
const char *jukebox_title(int tune);

/* Overlay thread: how far the saves are, read again (the page opening). */
void jukebox_from_saves(void);
/* Game thread, once a frame: the tunes heard in the story open. viewer = the cutscene viewer runs. */
void jukebox_heard_frame(int viewer);

/* Any thread: why no tune may start now (translated), NULL = it may. */
const char *jukebox_refused(void);
/* Tune i of the table from its beginning (0 = refused); the next open one after (1) or before (-1) what plays, in
 * category cat (-2 all, else a chapter), round and round. cat is also where the next track after a finished one comes from. */
int jukebox_play(int i, int cat);
int jukebox_step(int by, int cat);
/* Game thread, once a frame: the volume, the next track, a level change or a scene ends it. */
void jukebox_frame(void);

/* The strip while the box is closed (jukebox_menu.cpp, overlay thread): name and progress. */
int jukebox_strip_up(void);
void jukebox_strip_draw(void *dev, unsigned w, unsigned h);

/* The page (jukebox_menu.cpp). ok: offered here (not in a multiplayer match). Overlay thread. */
int jukebox_menu_ok(void);
/* From the Back + Start list's page: it gives way to the Jukebox. */
int jukebox_menu_open_over(const char *from);
/* Inside another page (the Advanced menu's Jukebox): start, then once a frame; 0 = B, go back. */
void jukebox_menu_start(void);
int jukebox_menu_page(void);

#ifdef __cplusplus
}
#endif

#endif
