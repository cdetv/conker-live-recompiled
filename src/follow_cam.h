/* The follow cam (to-do 241; follow_cam.c): after the death countdown, a dead
 * player watches living teammates instead of being sent to the respawn-point
 * pane. Game thread only. */
#ifndef FOLLOW_CAM_H
#define FOLLOW_CAM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Around the player state machine 0x002CB8A0: players held in the follow cam
 * are skipped for the call (begin returns them, end puts them back and runs
 * the frame: inputs, whom each follows, the hint line). */
uint32_t follow_hold_begin(void);
void follow_hold_end(uint32_t held);

/* camera_update_view_matrix's wrapper (0x00046490): 1 = this camera shows a
 * followed player this frame (its controller's own fixed view is set). */
int follow_camera(uint32_t cam);

/* game_draw's entry / the frame's end: a view whose player is out of the
 * match draws the world while it follows someone (the out bit cleared for the
 * draw only). */
void follow_draw_begin(void);
void follow_frame_end(void);

/* The pause's "may this character pause" (0x00220190, alive only): 1 = the
 * follow cam's Y / C asks the pause (its class list) for this dead player. */
int follow_pause_wanted(uint32_t ch);

/* The game's spectator overlay 0x001CCF80 (ecx = the view's character): 1 = left out, our follow cam shows that
 * spectator someone (to-do 475). */
int follow_spectator_hud_off(uint32_t ch);

/* The mouse turns and tilts player 1's follow cam (the user 2026-12-05): 1 =
 * it is showing someone and nothing else has the input (mouse_look then takes
 * the mouse directly and hands it over). follow_mouse_look: degrees, right =
 * turn right, up = tilt up (the mouse's own sensitivity and invert applied). */
int follow_mouse_wanted(void);
void follow_mouse_look(float right, float up);

/* The console's `kill` in a multiplayer match: local player 0 dies the game's
 * own way. 1 = done, 0 = not in a match where the state machine runs, -1 = not
 * alive. */
int follow_kill_local(void);

/* The character a view's follow cam shows now (held), else -1 (to-do 314's research). */
int follow_target(int view);
/* The console's `follow`: one status line per local player into out. */
int follow_status(char *out, int size);

#ifdef __cplusplus
}
#endif

#endif
