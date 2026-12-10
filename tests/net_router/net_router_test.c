/* net_router test (to-do 66 MP-5): src/net_router.c with miniupnpc + libnatpmp, no game.
 *   net_router_test <udp port> [--stop]
 * Starts the router job for that port, waits for the answer, prints one line on
 * stdout:
 *   RESULT state=2 method=<none|upnp|natpmp|stun> mapped=<0|1> cgnat=<0|1> ip=<a.b.c.d|->
 * and with --stop then calls net_router_host_stop() and waits: "STOPPED".
 * The log lines of the module go to stderr; the runner checks they hold no address.
 * Safety: it REFUSES to run unless the overrides keep every request on loopback
 * (RECOMP_NET_UPNP=0 or RECOMP_NET_UPNP_URL=http://127.x, RECOMP_NET_NATPMP_GW=127.x
 * or RECOMP_NET_NATPMP=0, RECOMP_NET_STUN=0 or RECOMP_NET_STUN_SERVER=127.x:port).
 * Runner: scripts/test/multiplayer/net_router_selftest.py. */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "net_router.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <unistd.h>
#endif

static int starts_with(const char *v, const char *p) { return v && strncmp(v, p, strlen(p)) == 0; }

static int loopback_only(void)
{
    const char *u = getenv("RECOMP_NET_UPNP");
    const char *uu = getenv("RECOMP_NET_UPNP_URL");
    const char *g = getenv("RECOMP_NET_NATPMP_GW");
    const char *pm = getenv("RECOMP_NET_NATPMP");
    const char *s = getenv("RECOMP_NET_STUN");
    const char *ss = getenv("RECOMP_NET_STUN_SERVER");
    int ok_upnp = (u && u[0] == '0') || starts_with(uu, "http://127.");
    int ok_pmp = (pm && pm[0] == '0') || starts_with(g, "127.");
    int ok_stun = (s && s[0] == '0') || starts_with(ss, "127.");
    return ok_upnp && ok_pmp && ok_stun;
}

int main(int argc, char **argv)
{
    NetRouterStatus st;
    static const char *names[] = { "none", "upnp", "natpmp", "stun" };
    char ip[64] = "-";
    int i, stop = 0;

    if (argc < 2) {
        fprintf(stderr, "usage: net_router_test <udp port> [--stop]\n");
        return 2;
    }
    for (i = 2; i < argc; i++) if (strcmp(argv[i], "--stop") == 0) stop = 1;
    if (!loopback_only()) {
        fprintf(stderr, "net_router_test: refusing to run: the RECOMP_NET_* overrides do not keep "
                        "everything on loopback\n");
        return 3;
    }

    net_router_host_start((uint16_t)atoi(argv[1]));
    for (i = 0; i < 1500; i++) { /* 15 s */
        if (net_router_status(&st) == NET_ROUTER_DONE) break;
#ifdef _WIN32
        Sleep(10);
#else
        usleep(10000);
#endif
    }
    if (st.state != NET_ROUTER_DONE) {
        printf("RESULT timeout\n");
        return 1;
    }
    if (st.external_ip) {
        struct in_addr a;
        a.s_addr = st.external_ip;
        inet_ntop(AF_INET, &a, ip, sizeof ip);
    }
    printf("RESULT state=%d method=%s mapped=%d cgnat=%d ip=%s\n", st.state, names[st.method & 3],
           st.mapped, st.cgnat, ip);
    fflush(stdout);
    if (stop) {
        net_router_host_stop();
        if (!net_router_wait_idle(15000)) { printf("STOPPED timeout\n"); return 1; }
        net_router_status(&st);
        printf("STOPPED state=%d mapped=%d\n", st.state, st.mapped);
    }
    return 0;
}
