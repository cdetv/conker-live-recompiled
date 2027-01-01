/* Diving in a custom map's water "To swim in" (dive.c). All on the game thread; c = a character. */
#ifndef DIVE_H
#define DIVE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int   dive_line(uint32_t c, int *kept);         /* before the water line is worked out: 1 = the surface over him was put in, ... */
void  dive_line_back(uint32_t c, int kept);     /* ... after it */
float diver_step_begin(uint32_t c);                  /* round the swim's step: his height */
int   diver_step_end(uint32_t c, float y0);         /* 1 = he is under water, his height is ours */
int   dive_air(int view, float *part, int *views);   /* any thread: the air of this PC's player in that view, 0 = nothing to show */
void  divers_remote(void);                      /* once a frame: people at other PCs who dive */
extern int (*dive_map_air)(float *air, float *drain);     /* a single-player map's air times (story_map.c), NULL without those maps */
void  dive_story_air(uint32_t c);               /* after the swim's step: a single-player map's own air */
int   dive_is_under(uint32_t c);                /* this PC's player dives */
uint32_t dive_camera(uint32_t ctl);             /* the camera's byte that keeps it over the water cleared: write 1 back at the result + 0x198 (0 = nothing done) */
void  dive_no_guns(uint32_t inv, uint32_t rec);
void dive_blade_hide(uint32_t c);                /* round the animation step 0x002F3B70: the blade in his hand while a stroke in the water lasts */
void dive_blade_show(uint32_t c);

#ifdef __cplusplus
}
#endif

#endif
