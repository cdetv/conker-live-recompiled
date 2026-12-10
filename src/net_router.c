/* Router ports and public address for online play (to-do 66 MP-5).
 * See net_router.h for the API and the RECOMP_NET_* overrides.
 *
 * Order: UPnP IGD (miniupnpc) -> NAT-PMP (libnatpmp) -> STUN (address only).
 * Everything runs in worker threads that are chained one after another, so the
 * game thread never waits and a stop always runs after the start it follows.
 * Logs never contain an address. */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef _WINSOCK_DEPRECATED_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#endif

#include "net_router.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>
typedef SOCKET nr_sock;
#define NR_BADSOCK INVALID_SOCKET
#define nr_closesock closesocket
typedef HANDLE nr_thread;
typedef SRWLOCK nr_lock;
#define NR_LOCK_INIT SRWLOCK_INIT
#define nr_lock_acq(l) AcquireSRWLockExclusive(l)
#define nr_lock_rel(l) ReleaseSRWLockExclusive(l)
static void nr_sleep_ms(unsigned ms) { Sleep(ms); }
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
typedef int nr_sock;
#define NR_BADSOCK (-1)
#define nr_closesock close
typedef pthread_t nr_thread;
typedef pthread_mutex_t nr_lock;
#define NR_LOCK_INIT PTHREAD_MUTEX_INITIALIZER
#define nr_lock_acq(l) pthread_mutex_lock(l)
#define nr_lock_rel(l) pthread_mutex_unlock(l)
static void nr_sleep_ms(unsigned ms) {
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}
#endif

#ifdef _MSC_VER
#pragma warning(disable : 4200) /* zero-sized array in miniupnpc's upnpdev.h */
#endif
#include "miniupnpc.h"
#include "upnpcommands.h"
#include "natpmp.h"

#define NR_DESC "Conker LR System Link"
#define NR_LEASE_S 3600
#define NR_STUN_DEFAULT "stun.cloudflare.com:3478"

#define NRLOG(...) do { fprintf(stderr, "[NET] router: " __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } while (0)

/* ---- shared state ------------------------------------------------------- */

static nr_lock g_lock = NR_LOCK_INIT;
static NetRouterStatus g_status;      /* guarded by g_lock */
static int g_pending;                 /* jobs started, not finished; g_lock */
static int g_have_last;               /* g_lock */
static nr_thread g_last;              /* newest job's thread; g_lock */
static volatile unsigned g_gen;       /* a stop bumps it: older start jobs give up */
static volatile int g_stun_enabled = 1;

/* What is currently mapped (worker threads only; they run one at a time). */
static struct {
    int method;               /* NetRouterMethod, NONE = nothing mapped */
    uint16_t port;
    struct UPNPUrls urls;
    struct IGDdatas data;
    uint32_t gw;              /* NAT-PMP gateway, network order */
} g_map;

static void set_status(int state, int method, uint32_t ip, int mapped, int cgnat)
{
    nr_lock_acq(&g_lock);
    g_status.state = state;
    g_status.method = method;
    g_status.external_ip = ip;
    g_status.mapped = mapped;
    g_status.cgnat = cgnat;
    nr_lock_rel(&g_lock);
}

/* ---- helpers ------------------------------------------------------------ */

static int env_is_zero(const char *name)
{
    const char *v = getenv(name);
    return v && v[0] == '0';
}

/* Is this IPv4 address (network order) one that cannot be reached from outside:
 * 10/8, 172.16/12, 192.168/16, 100.64/10 (CGNAT)? */
static int ip_is_not_public(uint32_t ip_net)
{
    uint32_t a = ntohl(ip_net);
    if ((a >> 24) == 10) return 1;
    if ((a >> 20) == 0xAC1) return 1;       /* 172.16.0.0/12 */
    if ((a >> 16) == 0xC0A8) return 1;      /* 192.168.0.0/16 */
    if ((a >> 22) == (100u << 2 | 1u)) return 1; /* 100.64.0.0/10 */
    return 0;
}

static int parse_ipv4(const char *s, uint32_t *out_net)
{
    struct in_addr a;
    if (!s || !s[0]) return 0;
    if (inet_pton(AF_INET, s, &a) != 1) return 0;
    if (a.s_addr == 0) return 0;
    *out_net = (uint32_t)a.s_addr;
    return 1;
}

static void net_init(void)
{
#ifdef _WIN32
    WSADATA wd;
    WSAStartup(MAKEWORD(2, 2), &wd);
#endif
}

#define CANCELLED(gen) ((gen) != g_gen)

/* ---- UPnP --------------------------------------------------------------- */

/* Returns 1 when an IGD answered. *router_ext = its outside address (0 if not
 * learned). *mapped = 1 when UDP port->port is now mapped (kept in g_map). */
static int upnp_try(uint16_t port, unsigned gen, uint32_t *router_ext, int *mapped)
{
    struct UPNPUrls urls;
    struct IGDdatas data;
    char lan[64] = "", wan[64] = "", ext[64] = "";
    const char *url;
    int found = 0, r;
    uint32_t ip = 0;
    char ep[16];

    memset(&urls, 0, sizeof urls);
    memset(&data, 0, sizeof data);
    *mapped = 0;

    if (env_is_zero("RECOMP_NET_UPNP")) {
        NRLOG("UPnP off: no request");
        return 0;
    }
    url = getenv("RECOMP_NET_UPNP_URL");
    if (url && url[0]) {
        found = UPNP_GetIGDFromUrl(url, &urls, &data, lan, (int)sizeof lan);
        if (found && !(urls.controlURL && data.first.servicetype[0])) found = 0;
    } else {
        int err = 0;
        struct UPNPDev *dl = upnpDiscover(2000, NULL, NULL, 0, 0, 2, &err);
        if (dl) {
            r = UPNP_GetValidIGD(dl, &urls, &data, lan, (int)sizeof lan, wan, (int)sizeof wan);
            freeUPNPDevlist(dl);
            found = (r == UPNP_CONNECTED_IGD || r == UPNP_PRIVATEIP_IGD);
        }
    }
    if (!found) {
        FreeUPNPUrls(&urls);
        return 0;
    }
    if (CANCELLED(gen)) { FreeUPNPUrls(&urls); return 1; }

    if (UPNP_GetExternalIPAddress(urls.controlURL, data.first.servicetype, ext) != UPNPCOMMAND_SUCCESS
        || !parse_ipv4(ext, &ip)) {
        NRLOG("UPnP: the router has no outside address");
        FreeUPNPUrls(&urls);
        return 0;
    }
    *router_ext = ip;

    snprintf(ep, sizeof ep, "%u", (unsigned)port);

    /* A stale mapping of ours (same description, this PC) on this port: remove it. */
    {
        char icl[64] = "", iport[16] = "", desc[128] = "", en[16] = "", lease[16] = "";
        if (UPNP_GetSpecificPortMappingEntry(urls.controlURL, data.first.servicetype, ep, "UDP",
                                             NULL, icl, iport, desc, en, lease) == UPNPCOMMAND_SUCCESS
            && strcmp(desc, NR_DESC) == 0 && strcmp(icl, lan) == 0) {
            UPNP_DeletePortMapping(urls.controlURL, data.first.servicetype, ep, "UDP", NULL);
            NRLOG("UPnP: removed an old mapping of ours");
        }
    }

    r = UPNP_AddPortMapping(urls.controlURL, data.first.servicetype, ep, ep, lan, NR_DESC,
                            "UDP", NULL, "3600");
    if (r == 725) /* only permanent leases supported */
        r = UPNP_AddPortMapping(urls.controlURL, data.first.servicetype, ep, ep, lan, NR_DESC,
                                "UDP", NULL, "0");
    if (r != UPNPCOMMAND_SUCCESS) {
        NRLOG("UPnP: the router refused the mapping (error %d)", r);
        FreeUPNPUrls(&urls);
        return 1;
    }

    g_map.method = NET_ROUTER_METHOD_UPNP;
    g_map.port = port;
    g_map.urls = urls;
    g_map.data = data;
    *mapped = 1;
    NRLOG("UPnP: UDP %u mapped for %d h", (unsigned)port, NR_LEASE_S / 3600);
    return 1;
}

/* ---- NAT-PMP ------------------------------------------------------------ */

/* Waits for the answer to the pending request, at most total_ms. */
static int pmp_wait(natpmp_t *p, natpmpresp_t *resp, unsigned total_ms)
{
    unsigned waited = 0;
    int r;
    do {
        fd_set fds;
        struct timeval to;
        FD_ZERO(&fds);
        FD_SET(p->s, &fds);
        if (getnatpmprequesttimeout(p, &to) != 0) { to.tv_sec = 0; to.tv_usec = 250000; }
        if (to.tv_sec > 0) { to.tv_sec = 0; to.tv_usec = 500000; }
        select((int)p->s + 1, &fds, NULL, NULL, &to);
        r = readnatpmpresponseorretry(p, resp);
        if (r != NATPMP_TRYAGAIN) return r;
        waited += (unsigned)(to.tv_usec / 1000) + 1;
    } while (waited < total_ms);
    return NATPMP_TRYAGAIN;
}

static int pmp_open(natpmp_t *p, uint32_t *gw)
{
    const char *g = getenv("RECOMP_NET_NATPMP_GW");
    uint32_t forced = 0;
    int r;
    if (g && g[0]) {
        if (!parse_ipv4(g, &forced)) return -1;
        r = initnatpmp(p, 1, (in_addr_t)forced);
    } else {
        r = initnatpmp(p, 0, 0);
    }
    if (r != 0) return r;
    *gw = (uint32_t)p->gateway;
    return 0;
}

static int natpmp_try(uint16_t port, unsigned gen, uint32_t *router_ext, int *mapped)
{
    natpmp_t p;
    natpmpresp_t resp;
    uint32_t gw = 0;
    int r;

    *mapped = 0;
    if (env_is_zero("RECOMP_NET_NATPMP")) return 0;
    if (pmp_open(&p, &gw) != 0) return 0;

    r = sendpublicaddressrequest(&p);
    if (r < 0 || pmp_wait(&p, &resp, 1500) != 0 || resp.type != NATPMP_RESPTYPE_PUBLICADDRESS) {
        closenatpmp(&p);
        return 0;
    }
    *router_ext = (uint32_t)resp.pnu.publicaddress.addr.s_addr;
    if (CANCELLED(gen)) { closenatpmp(&p); return 1; }

    r = sendnewportmappingrequest(&p, NATPMP_PROTOCOL_UDP, port, port, NR_LEASE_S);
    if (r < 0 || pmp_wait(&p, &resp, 1500) != 0 || resp.type != NATPMP_RESPTYPE_UDPPORTMAPPING) {
        NRLOG("NAT-PMP: the router refused the mapping");
        closenatpmp(&p);
        return 1;
    }
    if (resp.pnu.newportmapping.mappedpublicport != port) {
        /* the room code carries only the address, so another outside port is no use */
        sendnewportmappingrequest(&p, NATPMP_PROTOCOL_UDP, port, 0, 0);
        pmp_wait(&p, &resp, 500);
        NRLOG("NAT-PMP: the router gave another outside port; not used");
        closenatpmp(&p);
        return 1;
    }
    closenatpmp(&p);
    g_map.method = NET_ROUTER_METHOD_NATPMP;
    g_map.port = port;
    g_map.gw = gw;
    *mapped = 1;
    NRLOG("NAT-PMP: UDP %u mapped for %d h", (unsigned)port, NR_LEASE_S / 3600);
    return 1;
}

/* ---- STUN (RFC 5389 binding request, address only) ----------------------- */

static uint32_t rnd_state;

static uint32_t rnd32(void)
{
    if (!rnd_state) {
#ifdef _WIN32
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        rnd_state = (uint32_t)q.LowPart ^ (uint32_t)GetCurrentThreadId() * 2654435761u ^ GetTickCount();
#else
        rnd_state = (uint32_t)time(NULL) ^ (uint32_t)(size_t)&rnd_state;
#endif
        if (!rnd_state) rnd_state = 0x9E3779B9u;
    }
    rnd_state ^= rnd_state << 13;
    rnd_state ^= rnd_state >> 17;
    rnd_state ^= rnd_state << 5;
    return rnd_state;
}

/* Parses a STUN response; returns 1 and the address (network order) on success. */
static int stun_parse(const unsigned char *b, int n, const unsigned char *txid, uint32_t *ip)
{
    int len, off;
    uint32_t cookie_be;
    unsigned char ck[4] = { 0x21, 0x12, 0xA4, 0x42 };
    if (n < 20 || b[0] != 0x01 || b[1] != 0x01) return 0;
    if (memcmp(b + 4, ck, 4) != 0 || memcmp(b + 8, txid, 12) != 0) return 0;
    len = (b[2] << 8) | b[3];
    if (20 + len > n) len = n - 20;
    memcpy(&cookie_be, ck, 4);
    for (off = 20; off + 4 <= 20 + len;) {
        int type = (b[off] << 8) | b[off + 1];
        int alen = (b[off + 2] << 8) | b[off + 3];
        const unsigned char *v = b + off + 4;
        if (off + 4 + alen > 20 + len) break;
        if ((type == 0x0020 || type == 0x0001) && alen >= 8 && v[1] == 0x01) {
            uint32_t a;
            memcpy(&a, v + 4, 4);
            if (type == 0x0020) a ^= cookie_be; /* both in network order */
            *ip = a;
            return a != 0;
        }
        off += 4 + ((alen + 3) & ~3);
    }
    return 0;
}

static int stun_try(uint32_t *ip)
{
    const char *srv = getenv("RECOMP_NET_STUN_SERVER");
    char host[256], portstr[16] = "3478";
    struct addrinfo hints, *res = NULL;
    nr_sock s;
    int tries, got = 0, loop = 0;
    struct sockaddr_in to;

    if (!srv || !srv[0]) srv = NR_STUN_DEFAULT;
    {
        const char *c = strrchr(srv, ':');
        size_t hl = c ? (size_t)(c - srv) : strlen(srv);
        if (hl == 0 || hl >= sizeof host) return 0;
        memcpy(host, srv, hl);
        host[hl] = 0;
        if (c && c[1] && strlen(c + 1) < sizeof portstr) strcpy(portstr, c + 1);
    }
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, portstr, &hints, &res) != 0 || !res) return 0;
    memcpy(&to, res->ai_addr, sizeof to);
    freeaddrinfo(res);

    s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == NR_BADSOCK) return 0;
    /* A loopback server (tests): bind loopback too, so nothing listens on any
     * other address (no firewall question). */
    loop = ((ntohl(to.sin_addr.s_addr) >> 24) == 127);
    if (loop) {
        struct sockaddr_in lb;
        memset(&lb, 0, sizeof lb);
        lb.sin_family = AF_INET;
        lb.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(s, (struct sockaddr *)&lb, sizeof lb) != 0) { nr_closesock(s); return 0; }
    }

    for (tries = 0; tries < 2 && !got; tries++) {
        unsigned char req[20], rsp[512];
        fd_set fds;
        struct timeval tv;
        int i, n;
        req[0] = 0x00; req[1] = 0x01; req[2] = 0; req[3] = 0;
        req[4] = 0x21; req[5] = 0x12; req[6] = 0xA4; req[7] = 0x42;
        for (i = 0; i < 12; i += 4) {
            uint32_t r = rnd32();
            memcpy(req + 8 + i, &r, 4);
        }
        if (sendto(s, (const char *)req, 20, 0, (struct sockaddr *)&to, sizeof to) != 20) continue;
        FD_ZERO(&fds);
        FD_SET(s, &fds);
        tv.tv_sec = 1; tv.tv_usec = 500000;
        while (select((int)s + 1, &fds, NULL, NULL, &tv) > 0) {
            n = recv(s, (char *)rsp, sizeof rsp, 0);
            if (n < 0) break;
            if (stun_parse(rsp, n, req + 8, ip)) { got = 1; break; }
            FD_ZERO(&fds);
            FD_SET(s, &fds); /* a stray packet: keep waiting (tv holds the rest on Linux) */
        }
    }
    nr_closesock(s);
    return got;
}

/* ---- jobs --------------------------------------------------------------- */

static void remove_mapping(void)
{
    if (g_map.method == NET_ROUTER_METHOD_UPNP) {
        char ep[16];
        snprintf(ep, sizeof ep, "%u", (unsigned)g_map.port);
        if (UPNP_DeletePortMapping(g_map.urls.controlURL, g_map.data.first.servicetype, ep, "UDP",
                                   NULL) == UPNPCOMMAND_SUCCESS)
            NRLOG("UPnP: mapping removed");
        else
            NRLOG("UPnP: could not remove the mapping (it expires by itself)");
        FreeUPNPUrls(&g_map.urls);
    } else if (g_map.method == NET_ROUTER_METHOD_NATPMP) {
        natpmp_t p;
        natpmpresp_t resp;
        uint32_t gw = 0;
        if (pmp_open(&p, &gw) == 0) {
            if (sendnewportmappingrequest(&p, NATPMP_PROTOCOL_UDP, g_map.port, 0, 0) >= 0
                && pmp_wait(&p, &resp, 1500) == 0)
                NRLOG("NAT-PMP: mapping removed");
            else
                NRLOG("NAT-PMP: could not remove the mapping (it expires by itself)");
            closenatpmp(&p);
        }
    }
    memset(&g_map, 0, sizeof g_map);
}

static void run_start(uint16_t port, unsigned gen)
{
    uint32_t router_ext = 0, ext = 0;
    int mapped = 0, method = NET_ROUTER_METHOD_NONE, cgnat = 0;

    net_init();
    if (g_map.method != NET_ROUTER_METHOD_NONE) remove_mapping(); /* start without a stop */

    if (upnp_try(port, gen, &router_ext, &mapped) && mapped) {
        method = NET_ROUTER_METHOD_UPNP;
    } else if (!CANCELLED(gen) && natpmp_try(port, gen, &router_ext, &mapped) && mapped) {
        method = NET_ROUTER_METHOD_NATPMP;
    }
    if (mapped) {
        ext = router_ext;
        cgnat = ip_is_not_public(ext);
    } else if (!CANCELLED(gen)) {
        if (!g_stun_enabled || env_is_zero("RECOMP_NET_STUN")) {
            NRLOG("STUN off: no request");
            ext = router_ext; /* maybe the router told us the address though it refused the port */
        } else {
            uint32_t sip = 0;
            if (stun_try(&sip)) {
                NRLOG("no UPnP or NAT-PMP answer; STUN: an outside address seen");
                method = NET_ROUTER_METHOD_STUN;
                ext = sip;
                if (router_ext && router_ext != sip) cgnat = 1;
            } else {
                NRLOG("no UPnP, NAT-PMP or STUN answer: no outside address known");
                ext = router_ext;
            }
        }
        if (router_ext && ip_is_not_public(router_ext)) cgnat = 1;
    }
    if (cgnat)
        NRLOG("CGNAT: the router's outside address is not a public one: hosting from this PC "
              "cannot work; join a friend's game, or use Tailscale / ZeroTier and join by its address");

    if (CANCELLED(gen)) return; /* a stop follows and clears the state */
    set_status(NET_ROUTER_DONE, method, ext, mapped, cgnat);
}

typedef struct {
    int stop;
    uint16_t port;
    unsigned gen;
    int have_prev;
    nr_thread prev;
} NrJob;

static void join_thread(nr_thread t)
{
#ifdef _WIN32
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
#else
    pthread_join(t, NULL);
#endif
}

static void job_body(NrJob *j)
{
    if (j->have_prev) join_thread(j->prev);
    if (j->stop) {
        net_init();
        remove_mapping();
        if (j->gen == g_gen) set_status(NET_ROUTER_IDLE, NET_ROUTER_METHOD_NONE, 0, 0, 0);
    } else {
        run_start(j->port, j->gen);
    }
    nr_lock_acq(&g_lock);
    g_pending--;
    nr_lock_rel(&g_lock);
    free(j);
}

#ifdef _WIN32
static unsigned __stdcall job_main(void *arg) { job_body((NrJob *)arg); return 0; }
#else
static void *job_main(void *arg) { job_body((NrJob *)arg); return NULL; }
#endif

static void launch(int stop, uint16_t port)
{
    NrJob *j = (NrJob *)calloc(1, sizeof *j);
    nr_thread t;
    int ok;
    if (!j) return;
    j->stop = stop;
    j->port = port;
    nr_lock_acq(&g_lock);
    if (stop) g_gen++;
    j->gen = g_gen;
    j->have_prev = g_have_last;
    j->prev = g_last;
    g_pending++;
    if (!stop) {
        g_status.state = NET_ROUTER_WORKING;
        g_status.method = NET_ROUTER_METHOD_NONE;
        g_status.external_ip = 0;
        g_status.mapped = 0;
        g_status.cgnat = 0;
    }
#ifdef _WIN32
    {
        uintptr_t h = _beginthreadex(NULL, 0, job_main, j, 0, NULL);
        ok = h != 0;
        t = (nr_thread)h;
    }
#else
    ok = pthread_create(&t, NULL, job_main, j) == 0;
#endif
    if (ok) {
        g_have_last = 1;
        g_last = t;
    } else {
        g_pending--;
        if (!stop) g_status.state = NET_ROUTER_IDLE;
    }
    nr_lock_rel(&g_lock);
    if (!ok) free(j);
}

/* ---- API ---------------------------------------------------------------- */

void net_router_set_stun_enabled(int on) { g_stun_enabled = on ? 1 : 0; }

int net_router_stun_allowed(void) { return g_stun_enabled && !env_is_zero("RECOMP_NET_STUN"); }

const char *net_router_stun_server(void)
{
    const char *srv = getenv("RECOMP_NET_STUN_SERVER");
    return srv && srv[0] ? srv : NR_STUN_DEFAULT;
}

void net_router_host_start(uint16_t port) { launch(0, port); }

void net_router_host_stop(void) { launch(1, 0); }

int net_router_status(NetRouterStatus *s)
{
    int st;
    nr_lock_acq(&g_lock);
    if (s) *s = g_status;
    st = g_status.state;
    nr_lock_rel(&g_lock);
    return st;
}

int net_router_wait_idle(unsigned timeout_ms)
{
    unsigned waited = 0;
    for (;;) {
        int p;
        nr_lock_acq(&g_lock);
        p = g_pending;
        nr_lock_rel(&g_lock);
        if (p == 0) return 1;
        if (waited >= timeout_ms) return 0;
        nr_sleep_ms(10);
        waited += 10;
    }
}
