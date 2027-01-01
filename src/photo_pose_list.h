/* Photo mode's short list of poses (to-do 515; photo_pose_list.c). */
#ifndef CONKER_PHOTO_POSE_LIST_H
#define CONKER_PHOTO_POSE_LIST_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name;           /* English, N_ */
    const char *clip;           /* photo_pose_ask's */
    float at;                   /* the moment it starts at, percent */
} PhotoPose;

/* Any thread. pose i, NULL past the end; and whether this level has its clip (or the asset cache). */
const PhotoPose *photo_pose_at(int i);
int photo_pose_here(int i);
/* Game thread, each frame in photo mode: which clips are here, looked up now and then. */
void photo_pose_list_frame(void);

#ifdef __cplusplus
}
#endif

#endif
