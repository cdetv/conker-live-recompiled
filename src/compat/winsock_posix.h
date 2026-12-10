/* Native Linux (to-do 390): the Winsock names src/net_xnet.c uses, on BSD
 * sockets, so its Windows code stays as it is (System Link, MP-2, was written
 * on Winsock before native Linux existed). Only what that file needs; the
 * network-card list (GetAdaptersAddresses) has a POSIX body of its own there
 * (getifaddrs). src/net_router.c was written for both from the start (its
 * nr_* names) and does not use this. POSIX only; Windows never sees it.
 *
 * Behaviour kept the same as Winsock's where the file depends on it:
 * - errors: WSAGetLastError() gives Winsock's numbers for errno (the file
 *   compares with WSAEWOULDBLOCK, WSAECONNRESET, WSAEMSGSIZE and logs them);
 * - a datagram bigger than the buffer: Winsock fails with WSAEMSGSIZE (the
 *   datagram gone), Linux would cut it silently: recvfrom asks with MSG_TRUNC
 *   and fails the same way (to-do 383: a cut datagram must never reach the
 *   game's reader looking whole);
 * - SO_EXCLUSIVEADDRUSE: Linux's bind is already exclusive without
 *   SO_REUSEADDR (127.0.0.1:N and 0.0.0.0:N keep each other out), so it is
 *   accepted and does nothing;
 * - SIO_UDP_CONNRESET (no WSAECONNRESET after sending to a closed port): an
 *   unconnected UDP socket on Linux reports no ICMP errors anyway. */
#ifndef CONKER_WINSOCK_POSIX_H
#define CONKER_WINSOCK_POSIX_H
#if !defined(_WIN32)

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR   (-1)

/* Winsock's error numbers (winerror.h; the Xbox's are the same). */
#define WSAEACCES       10013
#define WSAEINVAL       10022
#define WSAEWOULDBLOCK  10035
#define WSAEMSGSIZE     10040
#define WSAEADDRINUSE   10048
#define WSAEADDRNOTAVAIL 10049
#define WSAENETDOWN     10050
#define WSAENETUNREACH  10051
#define WSAECONNRESET   10054
#define WSAENOBUFS      10055
#define WSAEHOSTUNREACH 10065

/* errno as Winsock's number; one Winsock has no match for stays as it is
 * (small numbers, never mistaken for Winsock's 10000s in a log). */
static inline int compat_wsa_error(int e)
{
    switch (e) {
    case 0:            return 0;
    case EAGAIN:       return WSAEWOULDBLOCK;     /* = EWOULDBLOCK on Linux */
    case EMSGSIZE:     return WSAEMSGSIZE;
    case EADDRINUSE:   return WSAEADDRINUSE;
    case EADDRNOTAVAIL: return WSAEADDRNOTAVAIL;
    case ENETDOWN:     return WSAENETDOWN;
    case ENETUNREACH:  return WSAENETUNREACH;
    case ECONNREFUSED:
    case ECONNRESET:   return WSAECONNRESET;
    case EHOSTUNREACH: return WSAEHOSTUNREACH;
    case EACCES:
    case EPERM:        return WSAEACCES;          /* a broadcast without SO_BROADCAST; a firewall rule */
    case ENOBUFS:
    case ENOMEM:       return WSAENOBUFS;
    case EINVAL:       return WSAEINVAL;
    default:           return e;
    }
}
#define WSAGetLastError() compat_wsa_error(errno)

/* No start-up on POSIX. */
typedef struct { int unused; } WSADATA;
static inline int WSAStartup(unsigned short version, WSADATA *data)
{
    (void)version;
    if (data)
        data->unused = 0;
    return 0;
}

static inline int closesocket(SOCKET s)
{
    return close(s);
}

/* FIONBIO only (the file's one use): O_NONBLOCK. */
static inline int ioctlsocket(SOCKET s, long cmd, u_long *arg)
{
    int fl;
    if (cmd != (long)FIONBIO || !arg) {
        errno = EINVAL;
        return SOCKET_ERROR;
    }
    fl = fcntl(s, F_GETFL, 0);
    if (fl < 0)
        return SOCKET_ERROR;
    return fcntl(s, F_SETFL, *arg ? fl | O_NONBLOCK : fl & ~O_NONBLOCK) < 0 ? SOCKET_ERROR : 0;
}

/* SIO_UDP_CONNRESET is the file's only WSAIoctl: nothing to do here. */
#define IOC_VENDOR        0x18000000u
#define SIO_UDP_CONNRESET (0x80000000u | IOC_VENDOR | 12u)
static inline int WSAIoctl(SOCKET s, DWORD code, void *in, DWORD in_len, void *out, DWORD out_len,
                           DWORD *got, void *overlapped, void *done)
{
    (void)s; (void)in; (void)in_len; (void)out; (void)out_len; (void)overlapped; (void)done;
    if (got)
        *got = 0;
    if (code == SIO_UDP_CONNRESET)
        return 0;
    errno = EINVAL;
    return SOCKET_ERROR;
}

/* Winsock's exclusive bind (~SO_REUSEADDR there): accepted, nothing to set. */
#define SO_EXCLUSIVEADDRUSE ((int)(~SO_REUSEADDR))
static inline int compat_setsockopt(SOCKET s, int level, int name, const void *value, socklen_t len)
{
    if (level == SOL_SOCKET && name == SO_EXCLUSIVEADDRUSE)
        return 0;
    return setsockopt(s, level, name, value, len);
}
#define setsockopt(s, level, name, value, len) \
    compat_setsockopt((s), (level), (name), (value), (socklen_t)(len))

/* Winsock's int lengths; a datagram bigger than the buffer fails with
 * WSAEMSGSIZE, as on Windows (MSG_TRUNC: the datagram's real length). */
static inline int compat_recvfrom(SOCKET s, char *buf, int len, int flags, struct sockaddr *from,
                                  int *from_len)
{
    socklen_t fl = from_len ? (socklen_t)*from_len : 0;
    ssize_t n = recvfrom(s, buf, (size_t)len, flags | MSG_TRUNC, from, from_len ? &fl : NULL);
    if (from_len)
        *from_len = (int)fl;
    if (n > (ssize_t)len) {
        errno = EMSGSIZE;
        return SOCKET_ERROR;
    }
    return (int)n;
}
#define recvfrom(s, buf, len, flags, from, from_len) \
    compat_recvfrom((s), (char *)(buf), (int)(len), (flags), (from), (from_len))

static inline int compat_getsockname(SOCKET s, struct sockaddr *a, int *len)
{
    socklen_t l = (socklen_t)*len;
    int r = getsockname(s, a, &l);
    *len = (int)l;
    return r;
}
#define getsockname(s, a, len) compat_getsockname((s), (a), (len))

#endif
#endif
