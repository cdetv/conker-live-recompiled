/* The host's checks on what players claim (to-do 389, network safety; src/net_claims.c). */
#ifndef NET_CLAIMS_H
#define NET_CLAIMS_H

#include <stdint.h>

/* The apply wrappers in recomp_manual.c (the game thread, from the game's queue of received messages
 * 0x0025D330): 1 = message msg (of this type) claims something no real copy sends: not applied. */
int net_claim_drop(uint32_t type, uint32_t msg);

/* netclaim (the console, tests): this copy sends claims no real copy makes, as a modified copy would:
 * stats <kills> <score> | team <a> <b> | death | steal | event <n> | hit <kind> | flood <kind> | end <a> <b> | assign,
 * n rounds a second apart. 0 = no such kind. Any thread. */
int net_claim_forge_ask(const char *what, int a, int b, int n);

/* The game thread, from the receive drain's wrapper (recomp_manual.c): a forge round when one is due. */
void net_claims_tick(void);

#endif
