/**
 * First-person view (to-do 244, first_person.c): the story seen from Conker's
 * eyes while he walks. The console's `firstperson` only, for now.
 */
#ifndef CONKER_FIRST_PERSON_H
#define CONKER_FIRST_PERSON_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- any thread ---- */
void first_person_set(int on);
/* The eye goes up and down with his steps (off by default). */
void first_person_bob_set(int on);
int  first_person_wanted(void);
/* The picture on the screen is from his eyes. */
int  first_person_up(void);
/* Up, or why not now; where he looks. */
void first_person_state(char *out, int size);
/* The right stick as the game gets it (the pad's thread; -32768..32767, up and right positive). */
void first_person_stick(int x, int y);

/* ---- the game thread's, called by recomp_manual.c ---- */

/* From the view matrix (0x00046490) of camera cam: 1 = its eye and look-at for this frame, to be lent for the call. */
int  first_person_view(uint32_t cam, float eye[3], float at[3]);
/* The mouse's (or the gyro's) turn: degrees right and up. */
void first_person_look(float right, float up);
/* Right before his movement (0x002D6570): the stick's directions go by our view, and standing he turns to it. */
/* The way the stick's straight ahead goes, as the camera's heading (degrees); 0 = the view is not ours. */
int first_person_heading(float *deg);
void first_person_move(uint32_t c);
/* After the aim camera's update (cam_aim_update 0x00039B40): with a weapon out its distance goes to nothing, so the game's own
 * aim view, its sight and its shots are his eyes'. */
void first_person_aim(uint32_t cam);
/* This character's draw in this pass (0x0007FB00) is left out. */
int  first_person_hides(uint32_t index, uint32_t pass);
/* This attachment's draw (0x000780E0) is left out: his tail, hat, glasses, what an idle move puts in his hands. */
int  first_person_hides_att(uint32_t rec);
/* The view at the freeze was his eyes': photo mode starts behind him then. */
int  first_person_last_view(void);

/* ---- recomp_manual.c's, for this file (the characters' joints) ---- */

/* His head joint's place in the world; 0: none (the head-cam's zero matrices). */
int conker_HeadPoint(uint32_t c, float p[3]);
/* The joint is his head or hangs from it. */
int conker_JointInHead(uint32_t c, uint32_t joint);

#ifdef __cplusplus
}
#endif

#endif
