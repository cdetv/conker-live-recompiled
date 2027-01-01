/* What a photo mode pose holds, and his fingers (to-do 515; photo_pose_props.c). Game thread. */
#ifndef PHOTO_POSE_PROPS_H
#define PHOTO_POSE_PROPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void pose_props_on(uint32_t chr, const char *clip);     /* a new pose: its own things made, the rest hidden */
void pose_props_place(uint32_t chr, float at);          /* his bones changed: at = the body clip's moment, 0..1 */
void pose_props_off(uint32_t chr);

#ifdef __cplusplus
}
#endif

#endif
