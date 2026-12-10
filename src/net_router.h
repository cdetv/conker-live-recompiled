/* Router ports and public address for online play (to-do 66 MP-5).
 *
 * net_router_host_start(port) runs, in its own thread (the game thread never
 * waits): UPnP IGD (miniupnpc), else NAT-PMP (libnatpmp), else - unless turned
 * off - a STUN binding request for the public address only. net_router_status()
 * can be polled any time. Logs go to stderr with the tag "[NET] router:" and never
 * contain an IP address (the address is only in NetRouterStatus).
 *
 * Environment overrides (tests set them so nothing reaches the real network):
 *   RECOMP_NET_UPNP=0            no UPnP at all (also ignores RECOMP_NET_UPNP_URL)
 *   RECOMP_NET_UPNP_URL=<url>    root description URL of the IGD: no SSDP discovery
 *   RECOMP_NET_NATPMP=0          no NAT-PMP
 *   RECOMP_NET_NATPMP_GW=<ipv4>  NAT-PMP gateway instead of the default route (port is
 *                                always 5351: libnatpmp cannot change it)
 *   RECOMP_NET_STUN=0            no STUN (also net_router_set_stun_enabled(0))
 *   RECOMP_NET_STUN_SERVER=<host:port>  default stun.cloudflare.com:3478
 */
#ifndef NET_ROUTER_H
#define NET_ROUTER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NET_ROUTER_IDLE = 0,    /* nothing started (or stopped) */
    NET_ROUTER_WORKING = 1, /* the thread is still asking */
    NET_ROUTER_DONE = 2     /* the answer in the other fields is final */
} NetRouterState;

typedef enum {
    NET_ROUTER_METHOD_NONE = 0,
    NET_ROUTER_METHOD_UPNP = 1,
    NET_ROUTER_METHOD_NATPMP = 2,
    NET_ROUTER_METHOD_STUN = 3
} NetRouterMethod;

typedef struct {
    int state;            /* NetRouterState */
    int method;           /* NetRouterMethod that gave the result */
    uint32_t external_ip; /* IPv4, network byte order; 0 = unknown. Never log it. */
    int mapped;           /* 1 = UDP port -> port is mapped on the router */
    int cgnat;            /* 1 = hosting from this PC cannot work (see .c) */
} NetRouterStatus;

/* The STUN fallback setting (default on). RECOMP_NET_STUN=0 turns it off as well. */
void net_router_set_stun_enabled(int on);
/* STUN may be asked (the setting, RECOMP_NET_STUN); the server's "host:port" (the reply code's STUN
 * from the game's own port, net_xnet.c). */
int net_router_stun_allowed(void);
const char *net_router_stun_server(void);
/* Hosting began on UDP `port`. Starts the thread and returns at once. */
void net_router_host_start(uint16_t port);
/* Hosting ended: removes the mapping (in the thread). */
void net_router_host_stop(void);
/* Copies the current status into *s (may be NULL) and returns its state. */
int net_router_status(NetRouterStatus *s);
/* Waits until no router job is running or pending (game exit, tests).
 * Returns 1 when idle, 0 on timeout. */
int net_router_wait_idle(unsigned timeout_ms);

#ifdef __cplusplus
}
#endif

#endif
