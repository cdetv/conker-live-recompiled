/* A custom map's own sky, fog and music ("sky", "fog", "music", "noise" lines): map_look.c. */
#ifndef MAP_LOOK_H
#define MAP_LOOK_H

#include <stdint.h>

/* The map's text. */
void map_look_reset(void);
int  map_look_line(const char *kw, const char *line);       /* 1 = one of ours */
/* At the game's start, before the game runs: the skies the found maps name, made from the player's own packages when they aren't there. */
void map_look_start(const char *game_dir, const char *save_dir);
/* During a level's load, on the game's thread, in this order: */
void map_look_ready(void);                      /* the text is read: this map's sky is there (made now when it is new) */
void map_look_own_sky(const char *level);
void map_look_sky(uint32_t rec);                /* the level's sky record just before the sky box loads */
void map_look_zones(uint32_t rec, uint32_t n);  /* the level's zones just before they are set up: its own sounds */
void map_look_fog(void);                        /* the lighting setup just before it is applied */
/* Round the rules map's script command 0x003674B0 (cmd, its arguments): 1 = the game's own function must not run. Then always _end. */
int  map_music_cmd_begin(uint32_t cmd, uint32_t args);
void map_music_cmd_end(void);

#endif
