/* Multiplayer controls (to-do 63; mp_keys.c): keys 1-5 per class, G (tap
 * throws, hold switches the kind), the mouse wheel for the next / previous
 * weapon, Long Ranger hold-to-prone (keyboard and controller). The keys are
 * controls.h's CONTROLS_MPK_* rows. */
#ifndef MP_KEYS_H
#define MP_KEYS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void mp_keys_poll(int set);             /* game thread, each frame (controls_poll) */
void mp_keys_notch(int notches);        /* any thread: + next, - previous */
/* From the weapon step 0x0032E550's wrapper (g_eax = the inventory, g_esp at
 * its return address): 1 = done here (our request, the ret included), 0 = run
 * the game's own step. */
int mp_keys_step(void (*gen)(void));
/* The controller on port 0 (pad_filter, before the keyboard is merged): its
 * B for hold-to-prone; b = the analog B byte, changed in place while the
 * prone presses are ours. */
void mp_keys_pad_b(unsigned char *b);
/* To-do 368, the keys whatever the profile's scheme: the keys or the mouse used
 * (the window hook, a key or button down with no menu of ours up), a port's
 * controller used (pad_filter, before the keyboard is merged); and the scheme
 * 0x0004D1F0 hands the game for player p (its wrapper, recomp_manual.c): Emily
 * (1) for the keyboard's player while its keys were used last, else scheme. */
void mp_keys_kbm_seen(void);
void mp_keys_pad_seen(int port, int used);
int  mp_keys_scheme(int player, int scheme);

/* To-do 416: G held = our grenade-kind picker (grenade_picker.cpp draws it). The kinds open to the
 * class's grenade slot (B kinds 0x5D-0x63), the one pointed at and the one in effect, and the fade in. */
#define MP_GPICK_MAX 8
typedef struct {
    int n, hot, cur;
    unsigned kind[MP_GPICK_MAX];
    float fade;
} MpGrenadePick;
int  mp_keys_gpick_view(MpGrenadePick *v);      /* overlay thread: 1 = up */
const char *mp_keys_gpick_name(unsigned kind);  /* its English name (N_: translate with gp_tr) */
/* The look code (game thread), with the mouse's movement this frame: 1 = the picker took it (the
 * camera holds still). */
int  mp_keys_gpick_mouse(long dx, long dy);
void grenade_picker_draw(void *dev, unsigned w, unsigned h);   /* grenade_picker.cpp, overlay thread */

/* To-do 415, walking while the weapon or ability wheel is open (the keyboard's player; game thread, recomp_manual.c's
 * hooks): the inventory update 0x0032E6F0's entry with its pad record: the mouse's point into the record's copy of
 * the stick the wheels read; around the weapon walk 0x00311100 (begin 1, then 0): the open wheel left out of its
 * "may move" test. */
void mp_keys_wheel_stick(uint32_t pad);
void mp_keys_wheel_walk(uint32_t chr, int begin);
/* Around the pad record's clear 0x0004DAE0 (edx = the record) when the character update found the player busy
 * (return 0x002D66BE; begin 1, then 0): the left stick's fields kept while one of the keyboard player's wheels is up. */
void mp_keys_wheel_pad(uint32_t rec, int begin);

/* To-do 416, G's picker drawn as the game's own grenade wheel (game thread, recomp_manual.c's hooks): around the
 * match HUD's draw 0x001C7C60 (begin 1 with its HUD object [esp+4], then 0) the grenade-kind wheel's record shows
 * open while the picker is up; at that wheel's text look-up 0x0003C2E0 returning to 0x001C8F7F (esp = the HUD
 * draw's own, the call's return popped) its list becomes the grenade slot's kinds. */
void mp_keys_gpick_hud(uint32_t hud, int begin);
void mp_keys_gpick_list(uint32_t esp);

#ifdef __cplusplus
}
#endif

#endif
