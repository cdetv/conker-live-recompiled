/*
 * One HTTPS GET to memory or to a file, following redirects (a GitHub
 * release download answers with one to another host): the context pads'
 * download in the first-time setup (pads_download.c).
 *
 * Windows: WinHTTP, the system's own (its proxy settings, its certificates).
 * Native Linux: the PC's own libcurl, loaded with dlopen as the server
 * browser's is (lobby_client.c; no headers, nothing shipped). The lobby
 * client keeps its own small code: it speaks to one host, with a body and
 * without redirects.
 *
 * Nothing about the player goes out: a plain GET with a fixed User-Agent.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_fetch.h"

#define FETCH_AGENT "conker-recomp"

typedef struct {
    FILE     *file;             /* or */
    char     *mem;
    size_t    len, max;
    NetFetch *nf;
    int       failed;           /* too big, or the disk is full */
} Sink;

static int sink_add(Sink *s, const void *p, size_t n)
{
    if (s->nf && s->nf->cancel)
        return 0;
    if (s->file) {
        if (fwrite(p, 1, n, s->file) != n) {
            s->failed = 1;
            return 0;
        }
    } else {
        char *q;
        if (s->len + n > s->max || !(q = (char *)realloc(s->mem, s->len + n + 1))) {
            s->failed = 1;
            return 0;
        }
        s->mem = q;
        memcpy(s->mem + s->len, p, n);
        s->mem[s->len + n] = 0;
    }
    s->len += n;
    if (s->nf)
        s->nf->done = (long long)s->len;
    return 1;
}

#ifdef _WIN32

#include <windows.h>
#include <winhttp.h>

static int fetch(const char *url, Sink *s, char *why, size_t nwhy)
{
    WCHAR wurl[2048], host[256], path[2048], extra[1024];
    URL_COMPONENTS uc;
    HINTERNET ses = NULL, con = NULL, req = NULL;
    DWORD status = 0, n = sizeof status, got;
    static char buf[1 << 16];   /* one fetch at a time uses it: see fetch_lock */
    int ok = 0;

    memset(&uc, 0, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = 1024;
    if (!MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 2048) || !WinHttpCrackUrl(wurl, 0, 0, &uc)
        || wcslen(path) + wcslen(extra) >= 2048) {
        snprintf(why, nwhy, "not an address");
        return 0;
    }
    wcscat(path, extra);
    snprintf(why, nwhy, "no connection");
    ses = WinHttpOpen(L"" FETCH_AGENT, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                      WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses)                   /* before Windows 8.1 */
        ses = WinHttpOpen(L"" FETCH_AGENT, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
    if (ses) {
        WinHttpSetTimeouts(ses, 15000, 15000, 30000, 30000);
        con = WinHttpConnect(ses, host, uc.nPort, 0);
    }
    if (con)
        req = WinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (req && WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        && WinHttpReceiveResponse(req, NULL)
        && WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                               &status, &n, WINHTTP_NO_HEADER_INDEX)) {
        if (status != 200) {
            snprintf(why, nwhy, "the server answered %lu", (unsigned long)status);
        } else {
            ok = 1;
            for (;;) {
                got = 0;
                if (!WinHttpReadData(req, buf, sizeof buf, &got)) {
                    snprintf(why, nwhy, "the connection broke off");
                    ok = 0;
                    break;
                }
                if (!got)
                    break;
                if (!sink_add(s, buf, got)) {
                    ok = 0;
                    break;
                }
            }
        }
    } else if (req) {
        fprintf(stderr, "[FETCH] WinHTTP error %lu\n", (unsigned long)GetLastError());
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
    return ok;
}

static SRWLOCK s_fetch_lock = SRWLOCK_INIT;
#define FETCH_LOCK()   AcquireSRWLockExclusive(&s_fetch_lock)
#define FETCH_UNLOCK() ReleaseSRWLockExclusive(&s_fetch_lock)

#else   /* native Linux: the PC's libcurl */

#include <dlfcn.h>
#include <pthread.h>

/* libcurl's numbers (its ABI since 7.x; no headers here, as lobby_client.c). */
#define C_URL               10002
#define C_USERAGENT         10018
#define C_ERRORBUFFER       10010
#define C_WRITEFUNCTION     20011
#define C_WRITEDATA         10001
#define C_NOSIGNAL          99
#define C_FOLLOWLOCATION    52
#define C_MAXREDIRS         68
#define C_CONNECTTIMEOUT_MS 156
#define C_LOW_SPEED_LIMIT   19
#define C_LOW_SPEED_TIME    20
#define C_INFO_RESPONSE     0x200002
#define C_ERROR_SIZE        256

static struct {
    int tried, ok;
    void *lib;
    void *(*easy_init)(void);
    int (*easy_setopt)(void *, int, ...);
    int (*easy_perform)(void *);
    int (*easy_getinfo)(void *, int, ...);
    void (*easy_cleanup)(void *);
} s_curl;
static pthread_mutex_t s_fetch_lock = PTHREAD_MUTEX_INITIALIZER;
#define FETCH_LOCK()   pthread_mutex_lock(&s_fetch_lock)
#define FETCH_UNLOCK() pthread_mutex_unlock(&s_fetch_lock)

/* Under the lock. curl_global_init is the lobby client's or libcurl's own at the first easy_init. */
static int curl_load(void)
{
    static const char *const names[] = { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" };
    int i;
    if (!s_curl.tried) {
        s_curl.tried = 1;
        for (i = 0; i < 3 && !s_curl.lib; i++)
            s_curl.lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
        if (s_curl.lib) {
            *(void **)&s_curl.easy_init = dlsym(s_curl.lib, "curl_easy_init");
            *(void **)&s_curl.easy_setopt = dlsym(s_curl.lib, "curl_easy_setopt");
            *(void **)&s_curl.easy_perform = dlsym(s_curl.lib, "curl_easy_perform");
            *(void **)&s_curl.easy_getinfo = dlsym(s_curl.lib, "curl_easy_getinfo");
            *(void **)&s_curl.easy_cleanup = dlsym(s_curl.lib, "curl_easy_cleanup");
            s_curl.ok = s_curl.easy_init && s_curl.easy_setopt && s_curl.easy_perform && s_curl.easy_getinfo
                     && s_curl.easy_cleanup;
        }
        fprintf(stderr, "[FETCH] libcurl %s\n", s_curl.ok ? "loaded" : "not found: no downloads");
    }
    return s_curl.ok;
}

static size_t curl_got(char *p, size_t size, size_t n, void *ud)
{
    return sink_add((Sink *)ud, p, size * n) ? size * n : 0;    /* 0: libcurl ends the call */
}

static int fetch(const char *url, Sink *s, char *why, size_t nwhy)
{
    char err[C_ERROR_SIZE] = "";
    long status = 0;
    void *c;
    int rc, ok = 0;

    if (!curl_load() || !(c = s_curl.easy_init())) {
        snprintf(why, nwhy, "no libcurl on this PC");
        return 0;
    }
    s_curl.easy_setopt(c, C_URL, url);
    s_curl.easy_setopt(c, C_USERAGENT, FETCH_AGENT);
    s_curl.easy_setopt(c, C_NOSIGNAL, 1L);
    s_curl.easy_setopt(c, C_FOLLOWLOCATION, 1L);
    s_curl.easy_setopt(c, C_MAXREDIRS, 8L);
    s_curl.easy_setopt(c, C_CONNECTTIMEOUT_MS, 15000L);
    s_curl.easy_setopt(c, C_LOW_SPEED_LIMIT, 1L);       /* nothing for 30 s: given up */
    s_curl.easy_setopt(c, C_LOW_SPEED_TIME, 30L);
    s_curl.easy_setopt(c, C_ERRORBUFFER, err);
    s_curl.easy_setopt(c, C_WRITEFUNCTION, curl_got);
    s_curl.easy_setopt(c, C_WRITEDATA, s);
    rc = s_curl.easy_perform(c);
    if (rc != 0) {
        snprintf(why, nwhy, rc == 6 ? "no connection (name lookup)" : rc == 7 ? "no connection"
                 : rc == 28 ? "the connection broke off" : rc == 35 || rc == 60 ? "no connection (TLS)" : "no answer");
        fprintf(stderr, "[FETCH] libcurl: error %d (%s)\n", rc, err);
    } else if (s_curl.easy_getinfo(c, C_INFO_RESPONSE, &status) != 0 || status != 200) {
        snprintf(why, nwhy, "the server answered %ld", status);
    } else {
        ok = 1;
    }
    s_curl.easy_cleanup(c);
    return ok;
}

#endif

static int run(const char *url, Sink *s, char *why, size_t nwhy)
{
    int ok;

    if (nwhy)
        why[0] = 0;
    if (s->nf)
        s->nf->done = 0;
    FETCH_LOCK();
    ok = fetch(url, s, why, nwhy);
    FETCH_UNLOCK();
    if (s->nf && s->nf->cancel) {
        snprintf(why, nwhy, "cancelled");
        ok = 0;
    } else if (s->failed) {
        snprintf(why, nwhy, s->file ? "the disk is full" : "the answer is too long");
        ok = 0;
    }
    return ok;
}

int net_fetch_text(const char *url, char **text, size_t max, NetFetch *nf, char *why, size_t nwhy)
{
    Sink s;

    memset(&s, 0, sizeof s);
    s.max = max;
    s.nf = nf;
    *text = NULL;
    if (!run(url, &s, why, nwhy) || !s.mem) {
        free(s.mem);
        return 0;
    }
    *text = s.mem;
    return 1;
}

int net_fetch_file(const char *url, const char *path, NetFetch *nf, char *why, size_t nwhy)
{
    Sink s;
    int ok;

    memset(&s, 0, sizeof s);
    s.nf = nf;
    if (!(s.file = fopen(path, "wb"))) {
        snprintf(why, nwhy, "the file can't be written");
        return 0;
    }
    ok = run(url, &s, why, nwhy);
    if (fclose(s.file) != 0 && ok) {
        snprintf(why, nwhy, "the disk is full");
        ok = 0;
    }
    if (!ok)
        remove(path);
    return ok;
}
