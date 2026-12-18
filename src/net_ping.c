/* The real ping of a public game (to-do 367): see net_ping.h. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define _CRT_RAND_S
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <windows.h>            /* the toolkit's Win32 layer (src/compat/posix) */
#include "winsock_posix.h"
#include <sys/select.h>
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_ping.h"
#include "net_xnet.h"
#include "room_code.h"

#define SLOTS     32
#define TRIES     6                     /* datagrams sent to one host */
#define GAP_MS    70u                   /* ... this far apart (not a frame's length: they meet its frames anywhere) */
#define WAIT_MS   900u                  /* ... and the last one's answer waited for this long */
#define KEEP_MS   30000u                /* a result is not measured again sooner */

typedef struct {
    char id[16];
    struct sockaddr_in to;
    uint32_t key, nonce;                /* try k carries nonce + k */
    int state, sent, got, best_us;
    LONGLONG at[TRIES];                 /* when each went out (the performance counter) */
    ULONGLONG next, done;
} Slot;

static SRWLOCK s_lock = SRWLOCK_INIT;
static Slot s_slot[SLOTS];
static HANDLE s_wake;
static volatile LONG s_started;

static uint32_t rnd(void)
{
    unsigned v = 0;
    if (rand_s(&v))
        v = (unsigned)(GetTickCount64() * 2654435761u);
    return v | 1u;
}

static LONGLONG qpc(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

/* An answer: whose it is by its nonce and its sender. */
static void take(const uint8_t *buf, int n, const struct sockaddr_in *from, LONGLONG now, LONGLONG freq)
{
    uint32_t nonce;
    int i;
    if (!net_xnet_pong_read(buf, n, &nonce))
        return;
    for (i = 0; i < SLOTS; i++) {
        Slot *s = &s_slot[i];
        uint32_t k = nonce - s->nonce;
        int us;
        if (s->state != NET_PING_BUSY || k >= (uint32_t)s->sent || s->to.sin_addr.s_addr != from->sin_addr.s_addr
            || s->to.sin_port != from->sin_port)
            continue;
        us = (int)((now - s->at[k]) * 1000000 / freq);
        if (!s->got || us < s->best_us)
            s->best_us = us;
        s->got++;
        return;
    }
}

static DWORD WINAPI worker(LPVOID arg)
{
    SOCKET u = INVALID_SOCKET;
    LARGE_INTEGER f;
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    (void)arg;
    QueryPerformanceFrequency(&f);
    for (;;) {
        struct { uint8_t b[32]; int n; struct sockaddr_in to; } out[SLOTS];
        int i, nout = 0, busy = 0, loop = 0;
        ULONGLONG t = GetTickCount64();
        AcquireSRWLockExclusive(&s_lock);
        for (i = 0; i < SLOTS; i++) {
            Slot *s = &s_slot[i];
            if (s->state != NET_PING_BUSY)
                continue;
            if (s->got == TRIES || (s->sent == TRIES && t >= s->next)) {
                s->state = s->got ? NET_PING_OK : NET_PING_NO_ANSWER;
                s->done = t;
                fprintf(stderr, "[PING] game %s: ", s->id);
                if (s->got)
                    fprintf(stderr, "%.1f ms (%d of %d answers)\n", s->best_us / 1000.0, s->got, TRIES);
                else
                    fprintf(stderr, "no answer\n");
                fflush(stderr);
                continue;
            }
            busy = 1;
            loop |= (ntohl(s->to.sin_addr.s_addr) >> 24) == 127u;
            if (s->sent < TRIES && t >= s->next) {
                out[nout].n = net_xnet_ping_fill(out[nout].b, sizeof out[nout].b, s->nonce + (uint32_t)s->sent, s->key);
                out[nout].to = s->to;
                nout++;
                s->at[s->sent++] = qpc();
                s->next = t + (s->sent == TRIES ? WAIT_MS : GAP_MS);
            }
        }
        ReleaseSRWLockExclusive(&s_lock);
        if (!busy) {
            if (u != INVALID_SOCKET)
                closesocket(u);
            u = INVALID_SOCKET;
            WaitForSingleObject(s_wake, INFINITE);
            continue;
        }
        if (u == INVALID_SOCKET) {
            u_long on = 1;
            u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (u == INVALID_SOCKET) {
                Sleep(50);
                continue;
            }
            ioctlsocket(u, FIONBIO, &on);
            if (loop) {                 /* test copies on this PC: nothing for a firewall to ask about */
                struct sockaddr_in a;
                memset(&a, 0, sizeof a);
                a.sin_family = AF_INET;
                a.sin_addr.s_addr = htonl(0x7F000001u);
                bind(u, (struct sockaddr *)&a, sizeof a);
            }
        }
        for (i = 0; i < nout; i++)
            sendto(u, (const char *)out[i].b, out[i].n, 0, (const struct sockaddr *)&out[i].to, sizeof out[i].to);
        {
            fd_set rd;
            struct timeval tv = { 0, 5000 };
            FD_ZERO(&rd);
            FD_SET(u, &rd);
            if (select((int)u + 1, &rd, NULL, NULL, &tv) > 0) {
                const LONGLONG now = qpc();
                int k;
                for (k = 0; k < 64; k++) {
                    uint8_t buf[64];
                    struct sockaddr_in from;
                    int fl = (int)sizeof from;
                    int n = recvfrom(u, (char *)buf, sizeof buf, 0, (struct sockaddr *)&from, &fl);
                    if (n < 0)
                        break;
                    AcquireSRWLockExclusive(&s_lock);
                    take(buf, n, &from, now, f.QuadPart);
                    ReleaseSRWLockExclusive(&s_lock);
                }
            }
        }
    }
}

void net_ping_ask(const char *id, const char *room_code)
{
    uint32_t ip, key;
    uint16_t port;
    ULONGLONG t = GetTickCount64();
    int i, old = -1;
    if (!id || !id[0] || room_code_read(room_code, &ip, &port, &key, NULL) != 0)
        return;
    if (!InterlockedCompareExchange(&s_started, 1, 0)) {
        s_wake = CreateEventA(NULL, FALSE, FALSE, NULL);
        CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
    }
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < SLOTS && strcmp(s_slot[i].id, id); i++)
        if (s_slot[i].state != NET_PING_BUSY && (old < 0 || s_slot[i].done < s_slot[old].done))
            old = i;                    /* the oldest one, never one still being measured */
    if (i == SLOTS && old < 0) {
        ReleaseSRWLockExclusive(&s_lock);
        return;                         /* all busy: asked again next time */
    }
    if (i == SLOTS)
        i = old;
    else if (s_slot[i].state == NET_PING_BUSY || t - s_slot[i].done < KEEP_MS) {
        ReleaseSRWLockExclusive(&s_lock);
        return;
    }
    {
        Slot *s = &s_slot[i];
        memset(s, 0, sizeof *s);
        strncpy_s(s->id, sizeof s->id, id, _TRUNCATE);
        s->to.sin_family = AF_INET;
        s->to.sin_addr.s_addr = ip;
        s->to.sin_port = htons(port);
        s->key = key;
        s->nonce = rnd();
        s->state = NET_PING_BUSY;
    }
    ReleaseSRWLockExclusive(&s_lock);
    SetEvent(s_wake);
}

int net_ping_get(const char *id, int *ms)
{
    int i, st = NET_PING_NONE;
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; id && id[0] && i < SLOTS; i++)
        if (!strcmp(s_slot[i].id, id)) {
            st = s_slot[i].state;
            if (st == NET_PING_OK && ms)
                *ms = (s_slot[i].best_us + 500) / 1000;
        }
    ReleaseSRWLockExclusive(&s_lock);
    return st;
}
