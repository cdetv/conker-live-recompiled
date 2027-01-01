/* Poses in photo mode (to-do 515): Conker held in one moment of any of his animations (photo_pose.c). */
#ifndef CONKER_PHOTO_POSE_H
#define CONKER_PHOTO_POSE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Any thread: ask for a clip of characters\conker\Single (or a path under characters\conker with a
 * backslash in it) at 0..100 %; NULL or "" = his own pose again. Done by the game thread in photo mode. */
void photo_pose_ask(const char *clip, float percent);
/* Any thread: the animation plays on from where it stands, at its own speed and again and again (1), or holds (0). It goes
 * on while the world is held, runs or is stepped, and ends with the pose (the user 2026-12-26). _moment: where it is now, %. */
void photo_pose_play(int on);
int  photo_pose_playing(void);
float photo_pose_moment(void);
/* Any thread: what the last ask came to, one line. 1 = a pose is on. */
int  photo_pose_status(char *out, size_t size);

/* Game thread, photo_mode.c: each frame it draws from its own camera; and as it leaves. */
void photo_pose_frame(void);
void photo_pose_leave(void);

#ifdef __cplusplus
}
#endif

#endif
