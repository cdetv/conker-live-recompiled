/* The server browser's link to the lobby server (to-do 367): see lobby_client.h. */
#define _CRT_RAND_S                     /* rand_s: the server's own key */
#include "lobby_client.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "name_filter.h"
#include "settings.h"

#define LOBBY_DEFAULT_URL "https://api.berri.live"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#else
#include <ctype.h>
#include <dlfcn.h>
#include <windows.h>                    /* the toolkit's Win32 layer: threads, events, SRW locks, GetTickCount64 */
#endif

extern const char *net_xnet_version(void);  /* the game version the hello carries (net_xnet.c) */

#define CALL_TIMEOUT_MS 10000
#define RESP_MAX        (512 * 1024)
#define MIN_CHANGE_MS   6000u           /* a check-in for a change, at most this often (the server: 5 s) */

const char *lobby_url(void)
{
    static char url[256];
    const char *e = getenv("RECOMP_LOBBY_URL");
    const char *s = e && *e ? e : settings_get("lobby_url");
    if (!s || !*s)
        s = LOBBY_DEFAULT_URL;
    if (strcmp(url, s))
        strncpy_s(url, sizeof url, s, _TRUNCATE);
    return url;
}

typedef struct {
    char *p;
    int   len, cap;
} Buf;

static int buf_add(Buf *b, const char *data, int n)
{
    if (b->len + n + 1 > b->cap) {
        int cap = b->cap ? b->cap : 4096;
        char *q;
        while (cap < b->len + n + 1)
            cap *= 2;
        if (cap > RESP_MAX + 1)
            return -1;
        q = (char *)realloc(b->p, (size_t)cap);
        if (!q)
            return -1;
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->len, data, (size_t)n);
    b->len += n;
    b->p[b->len] = 0;
    return 0;
}

#ifndef _WIN32
/* ---- native Linux: HTTPS through the PC's own libcurl (to-do 367 round 3; the user 2026-12-08: "Add native linux
 * HTTPS. Go with your recommendation"), loaded at run time the first time the browser is asked for (the Servers
 * page, a Public game), so nothing ships with the game and a PC without it still starts: the pages then say the
 * browser needs libcurl. No curl headers either: the few option numbers below are libcurl's fixed ABI (curl.h's
 * CURLOPT_* = type base 0 / 10000 / 20000 + number; checked against the box's libcurl by curl_easy_option_by_name).
 * IPv4 only, as the Windows side (the server checks that a room code points at the address that lists it). */

typedef void CURL;
struct curl_slist;
enum {
    C_WRITEDATA = 10001, C_URL = 10002, C_ERRORBUFFER = 10010, C_WRITEFUNCTION = 20011, C_POSTFIELDS = 10015,
    C_USERAGENT = 10018, C_HTTPHEADER = 10023, C_CUSTOMREQUEST = 10036, C_POSTFIELDSIZE = 60, C_HTTPGET = 80,
    C_NOSIGNAL = 99, C_IPRESOLVE = 113, C_TIMEOUT_MS = 155, C_CONNECTTIMEOUT_MS = 156,
    C_INFO_RESPONSE_CODE = 0x200002, C_IPRESOLVE_V4 = 1, C_GLOBAL_ALL = 3, C_ERROR_SIZE = 256
};

static struct {
    int tried, ok;
    void *lib;
    int (*global_init)(long);
    CURL *(*easy_init)(void);
    int (*easy_setopt)(CURL *, int, ...);
    int (*easy_perform)(CURL *);
    int (*easy_getinfo)(CURL *, int, ...);
    void (*easy_cleanup)(CURL *);
    struct curl_slist *(*slist_append)(struct curl_slist *, const char *);
    void (*slist_free_all)(struct curl_slist *);
} s_curl;
static SRWLOCK s_curl_lock = SRWLOCK_INIT;

static int curl_load(void)
{
    static const char *const names[] = { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" };
    int i, ok;
    AcquireSRWLockExclusive(&s_curl_lock);
    if (!s_curl.tried) {
        s_curl.tried = 1;
        for (i = 0; i < 3 && !s_curl.lib; i++)
            s_curl.lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
        if (s_curl.lib) {
            *(void **)&s_curl.global_init = dlsym(s_curl.lib, "curl_global_init");
            *(void **)&s_curl.easy_init = dlsym(s_curl.lib, "curl_easy_init");
            *(void **)&s_curl.easy_setopt = dlsym(s_curl.lib, "curl_easy_setopt");
            *(void **)&s_curl.easy_perform = dlsym(s_curl.lib, "curl_easy_perform");
            *(void **)&s_curl.easy_getinfo = dlsym(s_curl.lib, "curl_easy_getinfo");
            *(void **)&s_curl.easy_cleanup = dlsym(s_curl.lib, "curl_easy_cleanup");
            *(void **)&s_curl.slist_append = dlsym(s_curl.lib, "curl_slist_append");
            *(void **)&s_curl.slist_free_all = dlsym(s_curl.lib, "curl_slist_free_all");
            s_curl.ok = s_curl.global_init && s_curl.easy_init && s_curl.easy_setopt && s_curl.easy_perform
                     && s_curl.easy_getinfo && s_curl.easy_cleanup && s_curl.slist_append && s_curl.slist_free_all
                     && s_curl.global_init(C_GLOBAL_ALL) == 0;
        }
        fprintf(stderr, "[LOBBY] libcurl %s\n", s_curl.ok ? "loaded (the server browser's HTTPS)"
                : s_curl.lib ? "found but unusable: the server browser is off" : "not found: the server browser is off");
        fflush(stderr);
    }
    ok = s_curl.ok;
    ReleaseSRWLockExclusive(&s_curl_lock);
    return ok;
}

int lobby_supported(void)
{
    return curl_load();
}

static size_t curl_got(char *p, size_t size, size_t n, void *ud)
{
    const size_t len = size * n;
    if (len > RESP_MAX || buf_add((Buf *)ud, p, (int)len))
        return 0;                       /* too big: libcurl ends the call */
    return len;
}

/* One call: status (0 = no answer) and the reply's body (malloc'd, NUL-ended; NULL with no answer). */
static int http_call(const char *method, const char *path, const char *json, char **body_out, char *why, size_t nwhy)
{
    const char *base = lobby_url();
    const char *test_ip = getenv("RECOMP_LOBBY_TEST_IP");  /* tests: the local server's X-Test-IP (127.0.0.1 only) */
    char url[512], line[128], err[C_ERROR_SIZE] = "";
    struct curl_slist *hdr = NULL;
    Buf resp = { 0 };
    long status = 0;
    size_t bl;
    CURL *c;
    int rc;

    *body_out = NULL;
    if (_strnicmp(base, "https://", 8) && _strnicmp(base, "http://", 7)) {
        snprintf(why, nwhy, "lobby_url is not http:// or https://");
        return 0;
    }
    if (!curl_load() || !(c = s_curl.easy_init())) {
        snprintf(why, nwhy, "no libcurl");
        return 0;
    }
    bl = strlen(base);
    while (bl && base[bl - 1] == '/')
        bl--;
    snprintf(url, sizeof url, "%.*s%s", (int)bl, base, path);
    s_curl.easy_setopt(c, C_URL, url);
    s_curl.easy_setopt(c, C_USERAGENT, "conker-recomp");
    s_curl.easy_setopt(c, C_NOSIGNAL, 1L);
    s_curl.easy_setopt(c, C_IPRESOLVE, (long)C_IPRESOLVE_V4);
    s_curl.easy_setopt(c, C_TIMEOUT_MS, (long)CALL_TIMEOUT_MS);
    s_curl.easy_setopt(c, C_CONNECTTIMEOUT_MS, (long)CALL_TIMEOUT_MS);
    s_curl.easy_setopt(c, C_ERRORBUFFER, err);
    s_curl.easy_setopt(c, C_WRITEFUNCTION, curl_got);
    s_curl.easy_setopt(c, C_WRITEDATA, &resp);
    hdr = s_curl.slist_append(hdr, "Accept: application/json");
    if (test_ip && *test_ip) {
        snprintf(line, sizeof line, "X-Test-IP: %s", test_ip);
        hdr = s_curl.slist_append(hdr, line);
    }
    if (json) {
        hdr = s_curl.slist_append(hdr, "Content-Type: application/json");
        s_curl.easy_setopt(c, C_POSTFIELDS, json);
        s_curl.easy_setopt(c, C_POSTFIELDSIZE, (long)strlen(json));
    } else if (!strcmp(method, "POST")) {
        s_curl.easy_setopt(c, C_POSTFIELDS, "");
        s_curl.easy_setopt(c, C_POSTFIELDSIZE, 0L);
    } else
        s_curl.easy_setopt(c, C_HTTPGET, 1L);
    if (strcmp(method, "GET") && strcmp(method, "POST"))
        s_curl.easy_setopt(c, C_CUSTOMREQUEST, method);
    s_curl.easy_setopt(c, C_HTTPHEADER, hdr);
    rc = s_curl.easy_perform(c);
    if (rc != 0) {
        /* libcurl's own words name the lobby's host at most (never the player's address) */
        snprintf(why, nwhy, rc == 6 ? "no connection (name lookup)" : rc == 7 ? "no connection"
                 : rc == 28 ? "no answer (timed out)" : rc == 35 || rc == 60 ? "no connection (TLS)" : "no answer");
        fprintf(stderr, "[LOBBY] libcurl: error %d (%s)\n", rc, err);
    } else if (s_curl.easy_getinfo(c, C_INFO_RESPONSE_CODE, &status) != 0 || status <= 0) {
        snprintf(why, nwhy, "not an HTTP answer");
        status = 0;
    } else {
        *body_out = (char *)malloc((size_t)resp.len + 1);
        if (*body_out) {
            if (resp.len)
                memcpy(*body_out, resp.p, (size_t)resp.len);
            (*body_out)[resp.len] = 0;
        }
    }
    s_curl.slist_free_all(hdr);
    s_curl.easy_cleanup(c);
    free(resp.p);
    return (int)status;
}

#else /* _WIN32 */

int lobby_supported(void)
{
    return 1;
}

/* ---- the address ------------------------------------------------------------------------------------ */

typedef struct {
    int  tls;
    char host[128];
    char port[8];
    char base[128];                     /* a path before /v1 ("" for the Worker) */
} Url;

static int url_parse(const char *u, Url *o)
{
    const char *p, *h, *end, *colon;
    size_t hl;
    memset(o, 0, sizeof *o);
    if (!_strnicmp(u, "https://", 8)) {
        o->tls = 1;
        p = u + 8;
        strcpy_s(o->port, sizeof o->port, "443");
    } else if (!_strnicmp(u, "http://", 7)) {
        p = u + 7;
        strcpy_s(o->port, sizeof o->port, "80");
    } else
        return -1;
    h = p;
    end = strchr(h, '/');
    if (!end)
        end = h + strlen(h);
    colon = memchr(h, ':', (size_t)(end - h));
    hl = (size_t)((colon ? colon : end) - h);
    if (!hl || hl >= sizeof o->host)
        return -1;
    memcpy(o->host, h, hl);
    if (colon) {
        size_t pl = (size_t)(end - colon - 1);
        if (!pl || pl >= sizeof o->port)
            return -1;
        memcpy(o->port, colon + 1, pl);
        o->port[pl] = 0;
    }
    strncpy_s(o->base, sizeof o->base, end, _TRUNCATE);
    hl = strlen(o->base);
    while (hl && o->base[hl - 1] == '/')
        o->base[--hl] = 0;
    return 0;
}

/* ---- a connection: our own IPv4 socket, Schannel for https ------------------------------------------- */

typedef struct {
    SOCKET s;
    int    tls;
    CredHandle cred;
    CtxtHandle ctx;
    int    have_cred, have_ctx;
    SecPkgContext_StreamSizes sizes;
    char  *in;                          /* raw bytes received, not used yet */
    int    in_len, in_cap;
} Conn;

static int send_all(SOCKET s, const char *p, int n)
{
    while (n > 0) {
        int r = send(s, p, n, 0);
        if (r <= 0)
            return -1;
        p += r;
        n -= r;
    }
    return 0;
}

/* Room for more raw bytes in c->in. */
static int in_room(Conn *c)
{
    if (c->in_cap - c->in_len < 4096) {
        int cap = c->in_cap ? c->in_cap * 2 : 32768;
        char *q = (char *)realloc(c->in, (size_t)cap);
        if (!q)
            return -1;
        c->in = q;
        c->in_cap = cap;
    }
    return 0;
}

static int recv_more(Conn *c)
{
    int r;
    if (in_room(c))
        return -1;
    r = recv(c->s, c->in + c->in_len, c->in_cap - c->in_len, 0);
    if (r > 0)
        c->in_len += r;
    return r;
}

static void conn_close(Conn *c)
{
    if (c->have_ctx)
        DeleteSecurityContext(&c->ctx);
    if (c->have_cred)
        FreeCredentialsHandle(&c->cred);
    if (c->s != INVALID_SOCKET)
        closesocket(c->s);
    free(c->in);
    memset(c, 0, sizeof *c);
    c->s = INVALID_SOCKET;
}

static int tls_handshake(Conn *c, const char *host, char *why, size_t nwhy)
{
    SCHANNEL_CRED sc;
    SECURITY_STATUS st;
    DWORD req = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY
                | ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
    DWORD attr = 0;
    SecBuffer ob, ib[2];
    SecBufferDesc od, idd;
    int need = 1;

    memset(&sc, 0, sizeof sc);
    sc.dwVersion = SCHANNEL_CRED_VERSION;
    /* Windows checks the certificate and that it is the server's name (SNI and check: `host`). */
    sc.dwFlags = SCH_CRED_AUTO_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS | SCH_USE_STRONG_CRYPTO;
    st = AcquireCredentialsHandleA(NULL, (SEC_CHAR *)UNISP_NAME_A, SECPKG_CRED_OUTBOUND, NULL, &sc, NULL, NULL,
                                   &c->cred, NULL);
    if (st != SEC_E_OK) {
        snprintf(why, nwhy, "TLS credentials (0x%08lX)", (unsigned long)st);
        return -1;
    }
    c->have_cred = 1;

    ob.cbBuffer = 0; ob.BufferType = SECBUFFER_TOKEN; ob.pvBuffer = NULL;
    od.ulVersion = SECBUFFER_VERSION; od.cBuffers = 1; od.pBuffers = &ob;
    st = InitializeSecurityContextA(&c->cred, NULL, (SEC_CHAR *)host, req, 0, 0, NULL, 0, &c->ctx, &od, &attr,
                                    NULL);
    if (st != SEC_I_CONTINUE_NEEDED) {
        snprintf(why, nwhy, "TLS start (0x%08lX)", (unsigned long)st);
        return -1;
    }
    c->have_ctx = 1;
    if (ob.cbBuffer && ob.pvBuffer) {
        int bad = send_all(c->s, (const char *)ob.pvBuffer, (int)ob.cbBuffer);
        FreeContextBuffer(ob.pvBuffer);
        if (bad) {
            snprintf(why, nwhy, "no connection (send)");
            return -1;
        }
    }
    c->in_len = 0;
    for (;;) {
        if (need) {
            int r = recv_more(c);
            if (r <= 0) {
                snprintf(why, nwhy, r == 0 ? "the server closed the connection" : "no answer");
                return -1;
            }
        }
        ib[0].cbBuffer = (unsigned long)c->in_len; ib[0].BufferType = SECBUFFER_TOKEN; ib[0].pvBuffer = c->in;
        ib[1].cbBuffer = 0; ib[1].BufferType = SECBUFFER_EMPTY; ib[1].pvBuffer = NULL;
        idd.ulVersion = SECBUFFER_VERSION; idd.cBuffers = 2; idd.pBuffers = ib;
        ob.cbBuffer = 0; ob.BufferType = SECBUFFER_TOKEN; ob.pvBuffer = NULL;
        st = InitializeSecurityContextA(&c->cred, &c->ctx, (SEC_CHAR *)host, req, 0, 0, &idd, 0, NULL, &od,
                                        &attr, NULL);
        if (st == SEC_E_INCOMPLETE_MESSAGE) {
            need = 1;
            continue;
        }
        if (ob.cbBuffer && ob.pvBuffer) {
            int bad = send_all(c->s, (const char *)ob.pvBuffer, (int)ob.cbBuffer);
            FreeContextBuffer(ob.pvBuffer);
            if (bad) {
                snprintf(why, nwhy, "no connection (send)");
                return -1;
            }
        }
        if (st == SEC_E_OK || st == SEC_I_CONTINUE_NEEDED) {
            if (ib[1].BufferType == SECBUFFER_EXTRA && ib[1].cbBuffer) {
                memmove(c->in, c->in + c->in_len - (int)ib[1].cbBuffer, ib[1].cbBuffer);
                c->in_len = (int)ib[1].cbBuffer;
                need = 0;
            } else {
                c->in_len = 0;
                need = 1;
            }
            if (st == SEC_E_OK)
                break;
            continue;
        }
        snprintf(why, nwhy, st == (SECURITY_STATUS)SEC_E_UNTRUSTED_ROOT ? "the server's certificate is not trusted"
                 : st == (SECURITY_STATUS)SEC_E_WRONG_PRINCIPAL ? "the certificate is for another name"
                 : "TLS handshake (0x%08lX)", (unsigned long)st);
        return -1;
    }
    st = QueryContextAttributesA(&c->ctx, SECPKG_ATTR_STREAM_SIZES, &c->sizes);
    if (st != SEC_E_OK) {
        snprintf(why, nwhy, "TLS sizes (0x%08lX)", (unsigned long)st);
        return -1;
    }
    return 0;
}

static int conn_open(Conn *c, const Url *u, char *why, size_t nwhy)
{
    struct addrinfo hints, *res = NULL, *a;
    DWORD to = CALL_TIMEOUT_MS;
    int err;
    memset(c, 0, sizeof *c);
    c->s = INVALID_SOCKET;
    c->tls = u->tls;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;          /* IPv4 only: the server's room-code check (docs/lobby-server.md) */
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    err = getaddrinfo(u->host, u->port, &hints, &res);
    if (err || !res) {
        snprintf(why, nwhy, "the server's name was not found");
        return -1;
    }
    for (a = res; a; a = a->ai_next) {
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        u_long nb = 1;
        fd_set w, e;
        struct timeval tv;
        if (s == INVALID_SOCKET)
            continue;
        ioctlsocket(s, FIONBIO, &nb);   /* a connect that gives up after the timeout */
        if (connect(s, a->ai_addr, (int)a->ai_addrlen) != 0 && WSAGetLastError() != WSAEWOULDBLOCK) {
            closesocket(s);
            continue;
        }
        FD_ZERO(&w); FD_SET(s, &w);
        FD_ZERO(&e); FD_SET(s, &e);
        tv.tv_sec = CALL_TIMEOUT_MS / 1000;
        tv.tv_usec = 0;
        if (select(0, NULL, &w, &e, &tv) != 1 || !FD_ISSET(s, &w)) {
            closesocket(s);
            continue;
        }
        nb = 0;
        ioctlsocket(s, FIONBIO, &nb);
        c->s = s;
        break;
    }
    freeaddrinfo(res);
    if (c->s == INVALID_SOCKET) {
        snprintf(why, nwhy, "no connection to the server");
        return -1;
    }
    setsockopt(c->s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof to);
    setsockopt(c->s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&to, sizeof to);
    if (c->tls && tls_handshake(c, u->host, why, nwhy))
        return -1;
    return 0;
}

static int conn_send(Conn *c, const char *p, int n)
{
    if (!c->tls)
        return send_all(c->s, p, n);
    while (n > 0) {
        int k = n < (int)c->sizes.cbMaximumMessage ? n : (int)c->sizes.cbMaximumMessage;
        int hdr = (int)c->sizes.cbHeader, trl = (int)c->sizes.cbTrailer, bad;
        char *b = (char *)malloc((size_t)(hdr + k + trl));
        SecBuffer sb[4];
        SecBufferDesc d;
        if (!b)
            return -1;
        memcpy(b + hdr, p, (size_t)k);
        sb[0].cbBuffer = (unsigned long)hdr; sb[0].BufferType = SECBUFFER_STREAM_HEADER; sb[0].pvBuffer = b;
        sb[1].cbBuffer = (unsigned long)k; sb[1].BufferType = SECBUFFER_DATA; sb[1].pvBuffer = b + hdr;
        sb[2].cbBuffer = (unsigned long)trl; sb[2].BufferType = SECBUFFER_STREAM_TRAILER; sb[2].pvBuffer = b + hdr + k;
        sb[3].cbBuffer = 0; sb[3].BufferType = SECBUFFER_EMPTY; sb[3].pvBuffer = NULL;
        d.ulVersion = SECBUFFER_VERSION; d.cBuffers = 4; d.pBuffers = sb;
        if (EncryptMessage(&c->ctx, 0, &d, 0) != SEC_E_OK) {
            free(b);
            return -1;
        }
        bad = send_all(c->s, b, (int)(sb[0].cbBuffer + sb[1].cbBuffer + sb[2].cbBuffer));
        free(b);
        if (bad)
            return -1;
        p += k;
        n -= k;
    }
    return 0;
}

/* Everything the server sends until it closes (the request said Connection: close). 0 = fine. */
static int conn_read_all(Conn *c, Buf *out)
{
    if (!c->tls) {
        for (;;) {
            int r;
            if (in_room(c))
                return -1;
            r = recv(c->s, c->in, c->in_cap, 0);
            if (r == 0)
                return 0;
            if (r < 0 || buf_add(out, c->in, r))
                return out->len ? 0 : -1;   /* a reset after the reply (some servers) still counts */
        }
    }
    for (;;) {
        if (c->in_len > 0) {
            SecBuffer sb[4];
            SecBufferDesc d;
            SECURITY_STATUS st;
            int i;
            sb[0].cbBuffer = (unsigned long)c->in_len; sb[0].BufferType = SECBUFFER_DATA; sb[0].pvBuffer = c->in;
            for (i = 1; i < 4; i++) {
                sb[i].cbBuffer = 0; sb[i].BufferType = SECBUFFER_EMPTY; sb[i].pvBuffer = NULL;
            }
            d.ulVersion = SECBUFFER_VERSION; d.cBuffers = 4; d.pBuffers = sb;
            st = DecryptMessage(&c->ctx, &d, 0, NULL);
            if (st == SEC_E_OK || st == SEC_I_RENEGOTIATE) {
                SecBuffer *extra = NULL;
                for (i = 1; i < 4; i++) {
                    if (sb[i].BufferType == SECBUFFER_DATA && sb[i].cbBuffer
                        && buf_add(out, (const char *)sb[i].pvBuffer, (int)sb[i].cbBuffer))
                        return -1;
                    if (sb[i].BufferType == SECBUFFER_EXTRA && sb[i].cbBuffer)
                        extra = &sb[i];
                }
                if (extra) {
                    memmove(c->in, c->in + c->in_len - (int)extra->cbBuffer, extra->cbBuffer);
                    c->in_len = (int)extra->cbBuffer;
                } else
                    c->in_len = 0;
                if (st == SEC_I_RENEGOTIATE)
                    return out->len ? 0 : -1;   /* (TLS 1.3's after-handshake tickets: not met with SCHANNEL_CRED) */
                continue;
            }
            if (st == SEC_I_CONTEXT_EXPIRED)
                return 0;               /* the server's close_notify */
            if (st != SEC_E_INCOMPLETE_MESSAGE)
                return out->len ? 0 : -1;
        }
        {
            int r = recv_more(c);
            if (r == 0)
                return 0;
            if (r < 0)
                return out->len ? 0 : -1;
        }
    }
}

/* ---- HTTP ------------------------------------------------------------------------------------------- */

/* Chunked to plain, in place; 0 = fine. */
static int dechunk(char *body, int *len)
{
    char *src = body, *dst = body, *end = body + *len;
    for (;;) {
        char *nl;
        unsigned long n;
        nl = strstr(src, "\r\n");
        if (!nl || nl >= end)
            return -1;
        n = strtoul(src, NULL, 16);
        src = nl + 2;
        if (n == 0)
            break;
        if (src + n > end)
            return -1;
        memmove(dst, src, n);
        dst += n;
        src += n + 2;
        if (src > end)
            return -1;
    }
    *len = (int)(dst - body);
    body[*len] = 0;
    return 0;
}

/* One call: status (0 = no answer) and the reply's body (malloc'd, NUL-ended; NULL with no answer). */
static int http_call(const char *method, const char *path, const char *json, char **body_out, char *why, size_t nwhy)
{
    Url u;
    Conn c;
    Buf req = { 0 }, resp = { 0 };
    char line[512];
    const char *test_ip = getenv("RECOMP_LOBBY_TEST_IP");  /* tests: the local server's X-Test-IP (127.0.0.1 only) */
    char *hdr_end, *p;
    int status = 0, blen;

    *body_out = NULL;
    if (url_parse(lobby_url(), &u)) {
        snprintf(why, nwhy, "lobby_url is not http:// or https://");
        return 0;
    }
    if (conn_open(&c, &u, why, nwhy)) {
        conn_close(&c);
        return 0;
    }
    snprintf(line, sizeof line, "%s %s%s HTTP/1.1\r\nHost: %s\r\nUser-Agent: conker-recomp\r\n"
             "Accept: application/json\r\nConnection: close\r\n", method, u.base, path, u.host);
    buf_add(&req, line, (int)strlen(line));
    if (test_ip && *test_ip) {
        snprintf(line, sizeof line, "X-Test-IP: %s\r\n", test_ip);
        buf_add(&req, line, (int)strlen(line));
    }
    if (json) {
        snprintf(line, sizeof line, "Content-Type: application/json\r\nContent-Length: %u\r\n", (unsigned)strlen(json));
        buf_add(&req, line, (int)strlen(line));
    }
    buf_add(&req, "\r\n", 2);
    if (json)
        buf_add(&req, json, (int)strlen(json));
    if (!req.p || conn_send(&c, req.p, req.len)) {
        snprintf(why, nwhy, "no connection (send)");
        goto done;
    }
    if (conn_read_all(&c, &resp) || !resp.p) {
        snprintf(why, nwhy, "no answer");
        goto done;
    }
    if (strncmp(resp.p, "HTTP/1.", 7) || !(p = strchr(resp.p, ' '))) {
        snprintf(why, nwhy, "not an HTTP answer");
        goto done;
    }
    status = atoi(p + 1);
    hdr_end = strstr(resp.p, "\r\n\r\n");
    if (!hdr_end) {
        snprintf(why, nwhy, "a cut answer");
        status = 0;
        goto done;
    }
    *hdr_end = 0;
    blen = resp.len - (int)(hdr_end + 4 - resp.p);
    {
        char *h;                        /* chunked? (header names in any case) */
        for (h = resp.p; *h; h++)
            *h = (char)tolower((unsigned char)*h);
        if (strstr(resp.p, "\r\ntransfer-encoding: chunked") && dechunk(hdr_end + 4, &blen)) {
            snprintf(why, nwhy, "a cut answer");
            status = 0;
            goto done;
        }
    }
    *body_out = (char *)malloc((size_t)blen + 1);
    if (*body_out) {
        memcpy(*body_out, hdr_end + 4, (size_t)blen);
        (*body_out)[blen] = 0;
    }
done:
    free(req.p);
    free(resp.p);
    conn_close(&c);
    return status;
}

#endif /* _WIN32 */

/* ---- a small JSON reader (the server's replies only) ------------------------------------------------- */

enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };
typedef struct J {
    int    t;
    double n;
    char  *s;
    int    count;
    struct J *items;
    char **keys;
} J;

static const char *jws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}

static void put_utf8(Buf *b, unsigned c)
{
    char u[4];
    int n;
    if (c < 0x80) { u[0] = (char)c; n = 1; }
    else if (c < 0x800) { u[0] = (char)(0xC0 | c >> 6); u[1] = (char)(0x80 | (c & 0x3F)); n = 2; }
    else { u[0] = (char)(0xE0 | c >> 12); u[1] = (char)(0x80 | (c >> 6 & 0x3F)); u[2] = (char)(0x80 | (c & 0x3F)); n = 3; }
    buf_add(b, u, n);
}

static const char *jstr(const char *p, char **out)
{
    Buf b = { 0 };
    if (*p != '"')
        return NULL;
    p++;
    buf_add(&b, "", 0);
    while (*p && *p != '"') {
        if (*p == '\\') {
            p++;
            switch (*p) {
            case 'n': put_utf8(&b, '\n'); break;
            case 't': put_utf8(&b, '\t'); break;
            case 'r': put_utf8(&b, '\r'); break;
            case 'b': put_utf8(&b, '\b'); break;
            case 'f': put_utf8(&b, '\f'); break;
            case 'u': {
                unsigned c = 0;
                int i;
                for (i = 1; i <= 4; i++) {
                    char h = p[i];
                    c = c * 16 + (unsigned)(h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10
                                            : h >= 'A' && h <= 'F' ? h - 'A' + 10 : 0);
                    if (!h) { free(b.p); return NULL; }
                }
                put_utf8(&b, c);
                p += 4;
                break;
            }
            case 0: free(b.p); return NULL;
            default: buf_add(&b, p, 1); break;
            }
            p++;
        } else
            buf_add(&b, p++, 1);
    }
    if (*p != '"') {
        free(b.p);
        return NULL;
    }
    *out = b.p;
    return p + 1;
}

static void jfree(J *v)
{
    int i;
    if (!v)
        return;
    free(v->s);
    for (i = 0; i < v->count; i++) {
        jfree(&v->items[i]);
        if (v->keys)
            free(v->keys[i]);
    }
    free(v->items);
    free(v->keys);
    memset(v, 0, sizeof *v);
}

static const char *jval(const char *p, J *v, int depth)
{
    memset(v, 0, sizeof *v);
    p = jws(p);
    if (depth > 8)
        return NULL;
    if (*p == '"') {
        v->t = J_STR;
        return jstr(p, &v->s);
    }
    if (*p == '{' || *p == '[') {
        int obj = *p == '{', cap = 0;
        v->t = obj ? J_OBJ : J_ARR;
        p = jws(p + 1);
        if (*p == (obj ? '}' : ']'))
            return p + 1;
        for (;;) {
            char *key = NULL;
            if (v->count == cap) {
                J *ni;
                cap = cap ? cap * 2 : 8;
                ni = (J *)realloc(v->items, sizeof(J) * (size_t)cap);
                if (!ni)
                    return NULL;
                v->items = ni;
                if (obj) {
                    char **nk = (char **)realloc(v->keys, sizeof(char *) * (size_t)cap);
                    if (!nk)
                        return NULL;
                    v->keys = nk;
                }
            }
            if (obj) {
                p = jstr(jws(p), &key);
                if (!p)
                    return NULL;
                p = jws(p);
                if (*p != ':') {
                    free(key);
                    return NULL;
                }
                p++;
                v->keys[v->count] = key;
            }
            p = jval(p, &v->items[v->count], depth + 1);
            v->count++;
            if (!p)
                return NULL;
            p = jws(p);
            if (*p == ',') {
                p++;
                continue;
            }
            if (*p == (obj ? '}' : ']'))
                return p + 1;
            return NULL;
        }
    }
    if (!strncmp(p, "true", 4)) { v->t = J_BOOL; v->n = 1; return p + 4; }
    if (!strncmp(p, "false", 5)) { v->t = J_BOOL; return p + 5; }
    if (!strncmp(p, "null", 4)) { v->t = J_NULL; return p + 4; }
    if (*p == '-' || (*p >= '0' && *p <= '9')) {
        char *e;
        v->t = J_NUM;
        v->n = strtod(p, &e);
        return e;
    }
    return NULL;
}

static const J *jget(const J *o, const char *key)
{
    int i;
    if (!o || o->t != J_OBJ)
        return NULL;
    for (i = 0; i < o->count; i++)
        if (!strcmp(o->keys[i], key))
            return &o->items[i];
    return NULL;
}

static int jnum(const J *o, const char *key, int dflt)
{
    const J *v = jget(o, key);
    return v && v->t == J_NUM ? (int)v->n : dflt;
}

static int jbool(const J *o, const char *key)
{
    const J *v = jget(o, key);
    return v && v->t == J_BOOL && v->n != 0.0;
}

static void jcopy(const J *o, const char *key, char *dst, size_t n)
{
    const J *v = jget(o, key);
    strncpy_s(dst, n, v && v->t == J_STR && v->s ? v->s : "", _TRUNCATE);
}

/* A reply's body as JSON (0 = it is one). */
static int jparse(const char *body, J *root)
{
    const char *e;
    if (!body)
        return -1;
    e = jval(body, root, 0);
    if (!e || root->t != J_OBJ) {
        jfree(root);
        return -1;
    }
    return 0;
}

/* JSON string body for our own words (they only hold the name's safe letters, but quotes are escaped anyway). */
static void jesc(char *dst, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 3 < n; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch < 0x20)
            continue;
        if (ch == '"' || ch == '\\')
            dst[k++] = '\\';
        dst[k++] = (char)ch;
    }
    dst[k] = 0;
}

/* ---- the worker ------------------------------------------------------------------------------------- */

static SRWLOCK s_lock = SRWLOCK_INIT;
static HANDLE s_wake;
static volatile LONG s_started;

/* the list */
static int s_watch, s_refresh_asked, s_list_state = LOBBY_NONE, s_count, s_total, s_refresh_s = 15;
static LobbyGame s_games[LOBBY_GAMES_MAX];
static ULONGLONG s_list_at, s_list_next, s_list_called;
static char s_list_why[64];
/* a pick */
static char s_join_id[16], s_join_code[32];
static int s_join_state = LOBBY_NONE, s_join_asked;
/* room codes for the pings (lobby_code_for) */
#define CODE_SLOTS 32
static struct { char id[16], code[32]; int state, asked; ULONGLONG at; } s_codes[CODE_SLOTS];
static ULONGLONG s_code_calls[LOBBY_CODES_PER_MIN];     /* when the last few were asked */
/* the host */
static LobbyHost s_hostinfo, s_host_sent;
static int s_host_state = LOBBY_NONE, s_host_listed, s_checkin_s = 30;
static ULONGLONG s_host_next, s_host_called;
static char s_host_why[48];

static void log_line(const char *fmt, const char *a, const char *b)
{
    fprintf(stderr, fmt, a ? a : "", b ? b : "");
    fflush(stderr);
}

static void do_list(void)
{
    char path[96], ver[48], why[64] = "", *body = NULL;
    const char *v = net_xnet_version();
    size_t k = 0;
    int status;
    J root;
    for (; *v && k + 4 < sizeof ver; v++) {     /* the version in the query (letters, digits . _ - stay) */
        unsigned char ch = (unsigned char)*v;
        if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '.' || ch == '_'
            || ch == '-')
            ver[k++] = (char)ch;
        else
            k += (size_t)snprintf(ver + k, sizeof ver - k, "%%%02X", ch);
    }
    ver[k] = 0;
    /* all=1 (round 4): every supported version, other versions shown greyed (an older lobby ignores it) */
    snprintf(path, sizeof path, "/v1/games?version=%s&all=1", ver);
    status = http_call("GET", path, NULL, &body, why, sizeof why);
    AcquireSRWLockExclusive(&s_lock);
    s_list_called = GetTickCount64();
    s_list_next = s_list_called + (ULONGLONG)s_refresh_s * 1000u;
    if (status == 200 && !jparse(body, &root)) {
        const J *g = jget(&root, "games");
        int i, n = 0;
        for (i = 0; g && g->t == J_ARR && i < g->count && n < LOBBY_GAMES_MAX; i++) {
            const J *o = &g->items[i];
            LobbyGame *x = &s_games[n];
            if (o->t != J_OBJ)
                continue;
            memset(x, 0, sizeof *x);
            jcopy(o, "id", x->id, sizeof x->id);
            jcopy(o, "name", x->name, sizeof x->name);
            jcopy(o, "map", x->map, sizeof x->map);
            jcopy(o, "mode", x->mode, sizeof x->mode);
            x->players = jnum(o, "players", 0);
            x->max = jnum(o, "max", 0);
            x->bots = jbool(o, "bots");
            x->password = jbool(o, "password");
            {
                char st[12] = "";       /* round 4's fields (an older lobby sends none) */
                jcopy(o, "version", x->version, sizeof x->version);
                jcopy(o, "region", x->region, sizeof x->region);
                jcopy(o, "state", st, sizeof st);
                x->ping = jnum(o, "ping", -1);
                x->left = jnum(o, "left", -1);
                jcopy(o, "srv", x->srv, sizeof x->srv);
                if (strspn(x->srv, "0123456789abcdef") != strlen(x->srv))
                    x->srv[0] = 0;      /* it goes into settings.ini */
                x->state = !strcmp(st, "match") ? LOBBY_STATE_MATCH : !strcmp(st, "lobby") ? LOBBY_STATE_LOBBY
                                                                                          : LOBBY_STATE_UNKNOWN;
            }
            if (x->id[0])
                n++;
        }
        if (s_list_state != LOBBY_OK || s_count != n)
            fprintf(stderr, "[LOBBY] list: %d game(s), %d player(s)\n", n, jnum(&root, "total", 0));
        s_count = n;
        s_total = jnum(&root, "total", 0);
        s_refresh_s = jnum(&root, "refresh", 15);
        if (s_refresh_s < 5 || s_refresh_s > 120)
            s_refresh_s = 15;
        s_list_next = s_list_called + (ULONGLONG)s_refresh_s * 1000u;
        s_list_state = LOBBY_OK;
        s_list_why[0] = 0;
        s_list_at = s_list_called;
        jfree(&root);
    } else {
        if (status == 429 && !jparse(body, &root)) {
            int retry = jnum(&root, "retry", 10);
            s_list_next = s_list_called + (ULONGLONG)(retry > 0 && retry < 120 ? retry : 10) * 1000u;
            strcpy_s(why, sizeof why, "too many asks: waiting");
            jfree(&root);
        } else if (status)
            snprintf(why, sizeof why, "the server answered %d", status);
        if (strcmp(s_list_why, why))
            log_line("[LOBBY] list: no list (%s)%s\n", why, "");
        strncpy_s(s_list_why, sizeof s_list_why, why, _TRUNCATE);
        s_list_state = LOBBY_ERROR;
    }
    ReleaseSRWLockExclusive(&s_lock);
    free(body);
}

static void do_join(const char *id)
{
    char json[64], why[64] = "", *body = NULL;
    int status, state = LOBBY_ERROR;
    J root;
    char code[32] = "";
    snprintf(json, sizeof json, "{\"id\":\"%s\"}", id);
    status = http_call("POST", "/v1/join", json, &body, why, sizeof why);
    if (status == 200 && !jparse(body, &root)) {
        jcopy(&root, "code", code, sizeof code);
        state = code[0] ? LOBBY_OK : LOBBY_ERROR;
        jfree(&root);
    } else if (status == 404)
        state = LOBBY_GONE;
    fprintf(stderr, "[LOBBY] join: %s\n", state == LOBBY_OK ? "the game's room code came" : state == LOBBY_GONE
            ? "that game is off the list" : why[0] ? why : "refused");
    fflush(stderr);
    AcquireSRWLockExclusive(&s_lock);
    if (!strcmp(s_join_id, id) && s_join_state == LOBBY_BUSY) {
        s_join_state = state;
        strcpy_s(s_join_code, sizeof s_join_code, code);
    }
    ReleaseSRWLockExclusive(&s_lock);
    free(body);
}

/* lobby_code_for's ask. */
static void do_code(const char *id)
{
    char json[64], why[64] = "", *body = NULL;
    int status, state = LOBBY_ERROR, i;
    J root;
    char code[32] = "";
    snprintf(json, sizeof json, "{\"id\":\"%s\"}", id);
    status = http_call("POST", "/v1/join", json, &body, why, sizeof why);
    if (status == 200 && !jparse(body, &root)) {
        jcopy(&root, "code", code, sizeof code);
        state = code[0] ? LOBBY_OK : LOBBY_ERROR;
        jfree(&root);
    } else if (status == 404)
        state = LOBBY_GONE;
    if (state != LOBBY_OK) {
        fprintf(stderr, "[LOBBY] a ping's room code: %s (%d)\n", state == LOBBY_GONE ? "that game is off the list"
                : why[0] ? why : "refused", status);
        fflush(stderr);
    }
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < CODE_SLOTS; i++)
        if (!strcmp(s_codes[i].id, id)) {
            s_codes[i].state = state;
            s_codes[i].at = GetTickCount64();
            strcpy_s(s_codes[i].code, sizeof s_codes[i].code, code);
        }
    ReleaseSRWLockExclusive(&s_lock);
    free(body);
}

/* The server's own key (the lobby shows a tag made from it: favourites): made once, kept in settings.ini. Game
 * thread (lobby_host_set), before the first check-in. */
static char s_server_key[33];

static void server_key_load(void)
{
    const char *v;
    char key[33];
    int i;
    if (s_server_key[0])
        return;
    v = settings_get("server_key");
    if (v && strlen(v) == 32 && strspn(v, "0123456789abcdef") == 32) {
        strcpy_s(s_server_key, sizeof s_server_key, v);
        return;
    }
    for (i = 0; i < 4; i++) {
        unsigned r = 0;
        if (rand_s(&r))
            return;                     /* no random numbers: the game is listed without a tag */
        snprintf(key + 8 * i, sizeof key - 8 * (size_t)i, "%08x", r);
    }
    strcpy_s(s_server_key, sizeof s_server_key, key);
    settings_set("server_key", key);
}

static void do_host(const LobbyHost *h)
{
    char json[512], name[64], map[80], mode[80], extra[128] = "", why[64] = "", *body = NULL;
    const char *key = s_server_key;
    int status, state, wait_s;
    J root;
    jesc(name, sizeof name, h->name);
    jesc(map, sizeof map, h->map);
    jesc(mode, sizeof mode, h->mode);
    if (h->state == LOBBY_STATE_LOBBY || h->state == LOBBY_STATE_MATCH) {  /* round 4 (an older lobby ignores them) */
        if (h->state == LOBBY_STATE_MATCH && h->left >= 0 && h->left <= 86400)
            snprintf(extra, sizeof extra, ",\"state\":\"match\",\"left\":%d", h->left);
        else
            snprintf(extra, sizeof extra, ",\"state\":\"%s\"", h->state == LOBBY_STATE_MATCH ? "match" : "lobby");
    }
    if (key[0])
        snprintf(extra + strlen(extra), sizeof extra - strlen(extra), ",\"key\":\"%s\"", key);
    snprintf(json, sizeof json, "{\"code\":\"%s\",\"map\":\"%s\",\"players\":%d,\"max\":%d,\"version\":\"%s\","
             "\"name\":\"%s\",\"mode\":\"%s\",\"bots\":%s,\"password\":%s%s}", h->code, map, h->players, h->max,
             net_xnet_version(), name, mode, h->bots ? "true" : "false", h->password ? "true" : "false", extra);
    status = http_call("POST", "/v1/host", json, &body, why, sizeof why);
    state = LOBBY_ERROR;
    wait_s = 15;
    if (!jparse(body, &root)) {
        if (status == 200) {
            state = LOBBY_OK;
            wait_s = jnum(&root, "checkin", 30);
            if (wait_s < 5 || wait_s > 120)
                wait_s = 30;
        } else {
            jcopy(&root, "error", why, sizeof why);
            if (status == 429)
                wait_s = jnum(&root, "retry", 5) + 1;
            else if (status == 409)
                wait_s = 60;                /* another version: no use asking often */
            else
                wait_s = 30;
        }
        jfree(&root);
    } else if (status)
        snprintf(why, sizeof why, "the server answered %d", status);
    AcquireSRWLockExclusive(&s_lock);
    s_host_called = GetTickCount64();
    if (status == 429 && s_host_listed) {
        state = LOBBY_OK;               /* too soon after the last: still listed, ask again shortly */
    } else {
        if (state != s_host_state || (state == LOBBY_ERROR && strcmp(why, s_host_why)))
            fprintf(stderr, "[LOBBY] host: %s%s%s\n", state == LOBBY_OK ? "listed on Servers" : "not listed (",
                    state == LOBBY_OK ? "" : why, state == LOBBY_OK ? "" : ")");
        s_host_state = state;
        s_host_listed = state == LOBBY_OK;
        strncpy_s(s_host_why, sizeof s_host_why, state == LOBBY_OK ? "" : why, _TRUNCATE);
        if (state == LOBBY_OK)
            s_checkin_s = wait_s;
        s_host_sent = *h;
    }
    s_host_next = s_host_called + (ULONGLONG)wait_s * 1000u;
    ReleaseSRWLockExclusive(&s_lock);
    fflush(stderr);
    free(body);
}

static void do_leave(void)
{
    char why[64] = "", *body = NULL;
    int status = http_call("POST", "/v1/leave", NULL, &body, why, sizeof why);
    fprintf(stderr, "[LOBBY] host: off the list (%s)\n", status == 200 ? "left" : why[0] ? why : "no answer");
    fflush(stderr);
    free(body);
}

static int host_changed(const LobbyHost *a, const LobbyHost *b)
{
    return a->players != b->players || a->max != b->max || a->bots != b->bots || a->password != b->password
           || a->state != b->state     /* (the time left is not: the lobby counts it down from the check-in) */
           || strcmp(a->name, b->name) || strcmp(a->map, b->map) || strcmp(a->mode, b->mode) || strcmp(a->code, b->code);
}

static DWORD WINAPI worker(LPVOID arg)
{
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    (void)arg;
    for (;;) {
        LobbyHost h;
        char join_id[16] = "", code_id[16] = "";
        int host_call = 0, leave = 0, list = 0, i;
        ULONGLONG now;
        WaitForSingleObject(s_wake, 250);
        now = GetTickCount64();
        AcquireSRWLockExclusive(&s_lock);
        h = s_hostinfo;
        if (h.on) {
            if (now >= s_host_next
                || (s_host_listed && host_changed(&h, &s_host_sent) && now - s_host_called >= MIN_CHANGE_MS))
                host_call = 1;
        } else if (s_host_listed) {
            leave = 1;
            s_host_listed = 0;
            s_host_state = LOBBY_NONE;
            s_host_why[0] = 0;
        }
        if (s_join_asked) {
            s_join_asked = 0;
            strcpy_s(join_id, sizeof join_id, s_join_id);
        }
        for (i = 0; i < CODE_SLOTS && !code_id[0] && !join_id[0]; i++)
            if (s_codes[i].asked && (!s_code_calls[0] || now - s_code_calls[0] >= 60000u)) {
                s_codes[i].asked = 0;
                strcpy_s(code_id, sizeof code_id, s_codes[i].id);
                memmove(s_code_calls, s_code_calls + 1, sizeof s_code_calls - sizeof s_code_calls[0]);
                s_code_calls[LOBBY_CODES_PER_MIN - 1] = now;
            }
        if (s_watch && (now >= s_list_next || (s_refresh_asked && now - s_list_called >= 2000u))) {
            list = 1;
            s_refresh_asked = 0;
        }
        ReleaseSRWLockExclusive(&s_lock);
        if (leave)
            do_leave();
        if (host_call)
            do_host(&h);
        if (join_id[0])
            do_join(join_id);
        if (code_id[0])
            do_code(code_id);
        if (list)
            do_list();
    }
}

static void start(void)
{
    if (!lobby_supported() || InterlockedCompareExchange(&s_started, 1, 0))
        return;
    s_wake = CreateEventA(NULL, FALSE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, worker, NULL, 0, NULL));
    fprintf(stderr, "[LOBBY] the lobby client started (%s)\n", lobby_url());
    fflush(stderr);
}

static void wake(void)
{
    if (s_wake)
        SetEvent(s_wake);
}

void lobby_list_watch(int on)
{
    if (on)
        start();
    AcquireSRWLockExclusive(&s_lock);
    if (on && !s_watch) {
        s_list_next = 0;                /* fetch now */
        if (s_list_state == LOBBY_NONE || s_list_state == LOBBY_ERROR)
            s_list_state = LOBBY_BUSY;
    }
    s_watch = on;
    ReleaseSRWLockExclusive(&s_lock);
    wake();
}

void lobby_list_refresh(void)
{
    start();
    AcquireSRWLockExclusive(&s_lock);
    s_refresh_asked = 1;
    ReleaseSRWLockExclusive(&s_lock);
    wake();
}

int lobby_list_get(LobbyGame *games, int max, int *count, int *total, unsigned *age_ms, char *why, size_t nwhy)
{
    int n, st;
    if (!lobby_supported()) {           /* native Linux without libcurl */
        if (count) *count = 0;
        if (total) *total = 0;
        if (age_ms) *age_ms = 0;
        if (why && nwhy) why[0] = 0;
        return LOBBY_UNSUPPORTED;
    }
    AcquireSRWLockExclusive(&s_lock);
    n = s_count < max ? s_count : max;
    if (games && n > 0)
        memcpy(games, s_games, sizeof(LobbyGame) * (size_t)n);
    /* To-do 367 round 3 (the user 2026-12-08: the name filter, to-do 406, on server names too): every name the
     * Servers page shows, the "Joining ..." line and the console's list come from here; the player's own F2 switch
     * decides, as for player names. */
    if (games && n > 0 && name_filter_on()) {
        int i;
        for (i = 0; i < n; i++) {
            char out[sizeof games[i].name];
            if (name_filter_censor(games[i].name, out, sizeof out))
                memcpy(games[i].name, out, sizeof out);
        }
    }
    if (count) *count = n;
    if (total) *total = s_total;
    if (age_ms) *age_ms = s_list_at ? (unsigned)(GetTickCount64() - s_list_at) : 0;
    if (why && nwhy) strncpy_s(why, nwhy, s_list_why, _TRUNCATE);
    st = s_list_state;
    ReleaseSRWLockExclusive(&s_lock);
    return st;
}

int lobby_code_for(const char *id, char *code, size_t n)
{
    int i, old = 0, st;
    ULONGLONG now = GetTickCount64();
    if (code && n)
        code[0] = 0;
    if (!lobby_supported())
        return LOBBY_UNSUPPORTED;
    if (!id || !id[0])
        return LOBBY_ERROR;
    start();
    AcquireSRWLockExclusive(&s_lock);
    for (i = 0; i < CODE_SLOTS && strcmp(s_codes[i].id, id); i++)
        if (s_codes[i].at < s_codes[old].at)
            old = i;
    if (i == CODE_SLOTS) {
        i = old;
        memset(&s_codes[i], 0, sizeof s_codes[i]);
        strncpy_s(s_codes[i].id, sizeof s_codes[i].id, id, _TRUNCATE);
    }
    st = s_codes[i].state;
    if (st == LOBBY_NONE || ((st == LOBBY_GONE || st == LOBBY_ERROR) && now - s_codes[i].at >= 60000u)) {
        s_codes[i].state = st = LOBBY_BUSY;
        s_codes[i].asked = 1;
        s_codes[i].at = now;
    }
    if (st == LOBBY_OK && code && n)
        strncpy_s(code, n, s_codes[i].code, _TRUNCATE);
    ReleaseSRWLockExclusive(&s_lock);
    if (st == LOBBY_BUSY)
        wake();
    return st;
}

void lobby_join_ask(const char *id)
{
    int i;
    start();
    AcquireSRWLockExclusive(&s_lock);
    strncpy_s(s_join_id, sizeof s_join_id, id ? id : "", _TRUNCATE);
    s_join_code[0] = 0;
    s_join_state = LOBBY_BUSY;
    s_join_asked = 1;
    for (i = 0; i < CODE_SLOTS; i++)    /* its code is here already (a ping's, at most 60 s old): no ask */
        if (id && id[0] && !strcmp(s_codes[i].id, id) && s_codes[i].state == LOBBY_OK
            && GetTickCount64() - s_codes[i].at < 60000u) {
            strcpy_s(s_join_code, sizeof s_join_code, s_codes[i].code);
            s_join_state = LOBBY_OK;
            s_join_asked = 0;
        }
    ReleaseSRWLockExclusive(&s_lock);
    wake();
}

int lobby_join_result(char *code, size_t n)
{
    int st;
    if (!lobby_supported()) {
        if (code && n) code[0] = 0;
        return LOBBY_UNSUPPORTED;
    }
    AcquireSRWLockExclusive(&s_lock);
    st = s_join_state;
    if (code && n)
        strncpy_s(code, n, st == LOBBY_OK ? s_join_code : "", _TRUNCATE);
    ReleaseSRWLockExclusive(&s_lock);
    return st;
}

void lobby_join_cancel(void)
{
    AcquireSRWLockExclusive(&s_lock);
    s_join_state = LOBBY_NONE;
    s_join_id[0] = 0;
    s_join_code[0] = 0;
    s_join_asked = 0;
    ReleaseSRWLockExclusive(&s_lock);
}

void lobby_host_set(const LobbyHost *h)
{
    int woke = 0;
    if (h->on) {
        server_key_load();
        start();
    }
    AcquireSRWLockExclusive(&s_lock);
    if (h->on && !s_hostinfo.on) {
        s_host_next = 0;                /* list it now */
        s_host_state = LOBBY_BUSY;
        s_host_why[0] = 0;
        woke = 1;
    }
    if (!h->on && s_hostinfo.on)
        woke = 1;
    s_hostinfo = *h;
    ReleaseSRWLockExclusive(&s_lock);
    if (woke)
        wake();
}

int lobby_host_status(char *why, size_t nwhy)
{
    int st;
    AcquireSRWLockExclusive(&s_lock);
    st = !s_hostinfo.on ? LOBBY_NONE : lobby_supported() ? s_host_state : LOBBY_UNSUPPORTED;
    if (why && nwhy)
        strncpy_s(why, nwhy, s_host_why, _TRUNCATE);
    ReleaseSRWLockExclusive(&s_lock);
    return st;
}
