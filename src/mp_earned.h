/* Earning the Multiplayer unlocks by play (to-do 407; mp_earned.c). */
#ifndef MP_EARNED_H
#define MP_EARNED_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* An InformKiller (62) this copy took (net_claims.c, the game thread, after its checks passed): killer machine km
 * (this copy's uid when its local player kj killed), the dead player's machine dm and player dj, the kill event. */
void mp_earned_informkiller(uint16_t km, int kj, uint16_t dm, int dj, uint32_t ev);
/* 0x00352320's wrapper (recomp_manual.c, the game thread) after the game's own: profile prof's earned bytes set by the
 * online kills its folder holds (+0x143B Flame Fire, +0x143D Purple Streak). */
void mp_earned_apply(uint32_t prof);
/* 1 once after a count crossed a mark: the unlocks are worked out again (recomp_manual.c's cheats frame). */
int mp_earned_take_changed(void);

#ifdef __cplusplus
}
#endif

#endif
