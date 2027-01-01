/* The Jukebox's own player (to-do 518; juke_play.c): the tunes read from the player's own game folder and played beside the
 * game's sound, so a tune can be paused, moved through and looped. Any thread unless it says otherwise. */
#ifndef CONKER_JUKE_PLAY_H
#define CONKER_JUKE_PLAY_H

#ifdef __cplusplus
extern "C" {
#endif

int   juke_play_start(int tune);        /* the music manager's number; from its beginning. 0 = no such tune here */
void  juke_play_stop(void);
int   juke_play_tune(void);             /* the tune on (playing, paused or being read), 0 = none */
void  juke_play_pause(int on);
int   juke_play_paused(void);
void  juke_play_loop(int on);           /* the track again and again, as the game loops it */
int   juke_play_looped(void);
void  juke_play_seek(float seconds);
/* Where it is and how long it is, in seconds; 0 = nothing on or still being read. */
int   juke_play_at(float *seconds, float *length);
int   juke_play_ended(void);            /* 1 once after a tune played out (loop off) */
int   juke_play_hushes(void);           /* the game's own music is to be silent now */
/* Game thread, once a frame: the volume, the device let go. gain 0..1. */
void  juke_play_frame(float gain);

#ifdef __cplusplus
}
#endif

#endif
