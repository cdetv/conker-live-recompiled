/* The collision and trigger wireframe (to-do 58, --debug only; src/wireframe.cpp): the console's
 * `wireframe collide|triggers|on|off` sets what is drawn, overlay.cpp draws it each frame. */
#ifndef CONKER_WIREFRAME_H
#define CONKER_WIREFRAME_H

#ifdef __cplusplus
extern "C" {
#endif

#define WIREFRAME_COLLIDE  1            /* the level's collision triangles, coloured by surface */
#define WIREFRAME_TRIGGERS 2            /* its trigger zones, coloured by kind, labelled */

int  wireframe_overlay_get(void);       /* the bits above (0 = nothing drawn) */
void wireframe_overlay_set(int bits);
void wireframe_overlay_draw(float w, float h);

#ifdef __cplusplus
}
#endif

#endif
