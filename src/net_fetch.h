/* One HTTPS GET to memory or to a file (net_fetch.c). Blocking: for a worker
 * thread. */
#ifndef NET_FETCH_H
#define NET_FETCH_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    volatile long      cancel;  /* set to 1 from another thread: the call ends soon */
    volatile long long done;    /* the body's bytes so far */
} NetFetch;

/* The body as text (malloc'd, NUL-ended), at most max bytes. 1 on a 200
 * answer; else 0 and a short reason in why (never an address). */
int net_fetch_text(const char *url, char **text, size_t max, NetFetch *nf, char *why, size_t nwhy);

/* The body written to path (made new). 1 on a 200 answer written whole. */
int net_fetch_file(const char *url, const char *path, NetFetch *nf, char *why, size_t nwhy);

#ifdef __cplusplus
}
#endif
#endif
