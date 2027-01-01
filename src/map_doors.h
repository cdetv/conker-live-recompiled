/* Story objects that move out of the way on custom maps (map_doors.c). The game's thread. */
#ifndef MAP_DOORS_H
#define MAP_DOORS_H

enum { DOOR_NONE, DOOR_NEAR, DOOR_GOAL, DOOR_ZONE, DOOR_BEAT, DOOR_COLLECT };
typedef struct { int how; float n, by[3], secs; char zone[32]; } MapDoor;       /* n: how near, which goal */

int  door_words(char *line, MapDoor *d);        /* takes " opens ..." off the line's end; 1 = it had it */
void doors_reset(void);
void doors_add(int rec, const MapDoor *d);      /* our record number rec of the level's database is one */
void doors_swing_range(int first, int n);       /* the swing doors among these records of ours: unlocked, they open for who comes, and shut again (0 = none) */
void doors_frame(int (*story)(const MapDoor *d));       /* story: a single-player map's answer for zone, beat, collect; NULL in a match */

#endif
